/*****************************************************************************
* Copyright 2015-2026 Alexander Barthel alex@littlenavmap.org
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*****************************************************************************/

#include "common/textplacement.h"

#include "common/mapinvalid.h"
#include "geo/calculations.h"
#include "geo/coordinateconverter.h"
#include "geo/line.h"
#include "geo/linestring.h"
#include "textpointer.h"

#ifdef DEBUG_TEXPLACEMENT_PAINT
#include "util/paintercontextsaver.h"
#endif

#include <QPainter>
#include <QStringBuilder>

using atools::geo::Line;
using atools::geo::LineString;
using atools::geo::Pos;

// Need a bigger buffer here
const static QSize TEXT_PLACEMENT_WTOS_SIZE(10000, 10000);

TextPlacement::TextPlacement(QPainter *painterParam, const CoordinateConverter *coordinateConverter, const QRect& screenRectParam)
  : painter(painterParam), converter(coordinateConverter)
{
  arrowRight = tr(" %1").arg(TextPointer::getPointerRight());
  arrowLeft = tr("%1 ").arg(TextPointer::getPointerLeft());
  sectionSeparator = tr(" / ");
  screenRect = screenRectParam;
}

void TextPlacement::calculateTextPositions(const atools::geo::LineString& points)
{
  visibleStartPoints.resize(points.size() + 1);

  for(int i = 0; i < points.size(); i++)
  {
    int x1 = 0, y1 = 0;
    bool hidden = false;
    bool visibleStart = points.at(i).isValid() ? converter->wToS(points.at(i), x1, y1, TEXT_PLACEMENT_WTOS_SIZE, &hidden) : false;

    if(!visibleStart && !screenRect.isNull() && !hidden)
      // Not visible - try the (extended) screen rectangle if not hidden behind the globe
      visibleStart = screenRect.contains(x1, y1);

    visibleStartPoints.setBit(i, visibleStart);
    startPoints.append(QPointF(x1, y1));
  }

#ifdef DEBUG_TEXPLACEMENT_PAINT
  qDebug() << Q_FUNC_INFO << "startPoints" << startPoints;
#endif
}

void TextPlacement::calculateTextAlongLines(const QList<atools::geo::Line>& lines, const QStringList& lineTexts)
{
  visibleStartPoints.resize(lines.size() + 1);

  QFontMetricsF metrics(painter->font());
  if(!fast)
  {
    for(int i = 0; i < lines.size(); i++)
    {
      const Line& line = lines.at(i);

      if(!line.isValid())
        continue;

      // Get a safe properly ordered list of points to avoid issues with Mercator projection
      // Split lines to avoid issues when crossing Anti-Meridian or wrapping > 180 deg
      QList<QPolygonF *> polylines = converter->createPolylines(LineString(line.getPos1(), line.getPos2()), screenRect,
                                                                true /* splitLongLines */);

      if(polylines.isEmpty())
        continue;

      // Get full line lengths for all split segments
      float lineLength = converter->polylinesLength(polylines);

      converter->releasePolylines(polylines);

      if(lineLength > minLengthForText)
      {
        // Build temporary elided text to get the right length - use any arrow
        QString text = elideText(lineTexts.at(i), arrowLeft, metrics, lineLength);

#ifdef DEBUG_TEXPLACEMENT_PAINT
        qDebug() << Q_FUNC_INFO << "text" << text << "lineLength" << lineLength;
#endif

        float xt, yt, brg;
        if(findTextPos(lines.at(i), lines.at(i).lengthMeter(), horizontalAdvance(text, metrics),
                       static_cast<float>(metrics.height()), maximumPoints, xt, yt, &brg))
        {
          textCoords.append(QPointF(xt, yt));
          textBearings.append(brg);
          texts.append(text);
          textLineLengths.append(lineLength);
          if(!colors.isEmpty())
            colors2.append(colors.at(i));
        }
      }
      else
      {
        // No text - append all dummy values
        textCoords.append(QPointF());
        textBearings.append(0.f);
        texts.append(QString());
        textLineLengths.append(0.f);
        if(!colors.isEmpty())
          colors2.append(QColor());
      }
    }
  }

  if(!lines.isEmpty() && !colors.isEmpty())
    colors2.append(colors.at(lines.size() - 1));
}

void TextPlacement::calculateTextAlongLine(const atools::geo::Line& line, const QString& lineText)
{
  calculateTextAlongLines({line}, {lineText});
}

float TextPlacement::horizontalAdvance(const QString& text, const QFontMetricsF& metrics) const
{
  double maxAdvance = 0.;
  const QStringList txts = text.split('\n');
  for(const QString& txt : txts)
    maxAdvance = std::max(maxAdvance, metrics.horizontalAdvance(txt));
  return static_cast<float>(maxAdvance);
}

QString TextPlacement::elideText(const QString& text, const QString& arrow, const QFontMetricsF& metrics, float lineLength) const
{
  QStringList txts = text.split('\n');
  for(QString& txt : txts)
    txt = metrics.elidedText(txt, Qt::ElideRight, lineLength - metrics.horizontalAdvance(arrow) - metrics.height() * 2);
  return txts.join('\n');
}

void TextPlacement::drawTextAlongOneLine(QString text, float bearing, const QPointF& textCoord, float textLineLength, TextSide side,
                                         float offset) const
{
  if(!text.isEmpty() || arrowForEmpty)
  {
    // Cut text right or left depending on direction
    float rotate;
    QString arrow;
    if(bearing < 180.f)
    {
      arrow = arrowRight;
      rotate = bearing - 90.f;
    }
    else
    {
      // Text is flipped upside down for readability
      arrow = arrowLeft;
      rotate = bearing + 90.f;
    }

    // Draw text
    QFontMetricsF metrics(painter->font());

    // Elide each line in text - considers \n and returns them too
    text = elideText(text, arrow, metrics, textLineLength);

    // Split separated text into lines
    QStringList txts = text.split('\n');

    // Swap sections if needed ============================================================
    if(bearing >= 180.f)
    {
      // Need to swap all sections separated by backslash due to rotation
      for(QString& txt : txts)
      {
        if(txt.contains('\\'))
          txt = txt.section('\\', 1, 1).trimmed() % sectionSeparator % txt.section('\\', 0, 0).trimmed();
      }
    }
    else
    {
      // No swap needed - replace backslash with separator
      for(QString& txt : txts)
        txt.replace('\\', sectionSeparator);
    }

    // Add arrow to center line ================================
    int mid = txts.size() / 2;
    if(rotateText)
    {
      if(bearing < 180.)
        txts[mid].append(arrow);
      else
        txts[mid].prepend(arrow);
    }

    // Remove all too short texts which contain only "..." but keep arrows
    txts.erase(std::remove_if(txts.begin(), txts.end(), [&arrow](const QString& txt) -> bool {
      return txt.trimmed().size() <= 1 && txt != arrow;
    }), txts.end());

    if(!txts.isEmpty())
    {
      // Calculate offset ======================================
      // Text allowed below line
      double yoffsetBelow = lineWidth / 2. + offset + metrics.ascent();
      // Keep all texts north - positive moves down
      double yoffsetAbove = -(lineWidth / 2. + offset + metrics.height() * txts.size() - metrics.ascent());
      double yoffset = 0.; // Negative moves up

      if(side == CENTER_SIDE || textPosition == ON_LINE)
        yoffset = -metrics.height() * txts.size() / 2. + metrics.ascent();
      else if(side != NO_SIDE)
        yoffset = (side == LEFT_SIDE && bearing >= 180.) || (side == RIGHT_SIDE && bearing < 180.) ? yoffsetBelow : yoffsetAbove;
      else if(textPosition == ABOVE_LINE)
        yoffset = yoffsetAbove;
      else if(textPosition == BELOW_LINE)
        yoffset = yoffsetBelow;

      painter->translate(textCoord.x(), textCoord.y());
      if(rotateText)
        painter->rotate(rotate);

      for(int i = 0; i < txts.size(); i++)
      {
        // Add space at start and end to avoid letters touching the border
        QString txt = ' ' % txts.at(i) % ' ';
        painter->drawText(QPointF(-horizontalAdvance(txt, metrics) / 2.f, yoffset + i * metrics.height()), txt);
      }

      // Bug in resetTransform() doubles the viewport size - therefore, use the inverse here
      if(rotateText)
        painter->rotate(-rotate);
      painter->translate(-textCoord.x(), -textCoord.y());
    }
  }
}

void TextPlacement::drawTextAlongLines()
{
  if(!fast)
  {
    // Draw text with direction arrow along lines
    int i = 0;
    for(const QPointF& textCoord : std::as_const(textCoords))
    {
      if(!colors2.isEmpty() && colors2.at(i).isValid())
        painter->setPen(colors2.at(i));

      drawTextAlongOneLine(texts.at(i), textBearings.at(i), textCoord, textLineLengths.at(i));
      i++;
    }
  }
}

bool TextPlacement::findTextPos(const Line& line, float distanceMeter, float textWidth, float textHeight, int maxPoints,
                                float& x, float& y, float *bearing) const
{
  float brg = 0.f;

  // Try with three points first and do not allow partial visibility. Finds only the center point.
  bool retval = findTextPosInternal(line, distanceMeter, textWidth, textHeight, 3, false /* allowPartial */, x, y, brg);

  if(!retval)
    // Nothing found for the center line try again
    retval = findTextPosInternal(line, distanceMeter, textWidth, textHeight, maxPoints, true /* allowPartial */, x, y, brg);

  if(bearing != nullptr)
    *bearing = brg;

#ifdef DEBUG_TEXPLACEMENT_PAINT
  qDebug() << Q_FUNC_INFO << "brg" << brg;
#endif
  return retval;
}

float TextPlacement::getArrowWidth() const
{
  QFontMetricsF metrics(painter->font());
  return static_cast<float>(std::max(metrics.horizontalAdvance(arrowLeft), metrics.horizontalAdvance(arrowRight)) +
                            metrics.horizontalAdvance(' '));
}

int TextPlacement::findClosestInternal(const QList<int>& fullyVisibleValid, const QList<int>& pointsIdxValid, const QPolygonF& points,
                                       const QList<QPointF>& neighbors) const
{
  int closestIndex = -1;
  double closestDist = map::INVALID_DISTANCE_VALUE;
  for(const QPointF& close : neighbors)
  {
    for(int i : fullyVisibleValid)
    {
      QPointF pt = points.at(pointsIdxValid.at(i));
      double dist = QLineF(pt, close).length();
      if(dist < closestDist)
      {
        closestDist = dist;
        closestIndex = i;
      }
    }
  }
  if(closestIndex != -1)
    return closestIndex;
  else
    return -1;
}

bool TextPlacement::findTextPosInternal(const Line& line, float distanceMeter, float textWidth, float textHeight, int numPoints,
                                        bool allowPartial, float& x, float& y, float& bearing) const
{
#ifdef DEBUG_TEXPLACEMENT_PAINT
  atools::util::PainterContextSaver saver(painter);

  painter->setPen(QPen(Qt::blue, 0.5));
#endif

  if(!line.isValid())
    return false;

  // Split line into a number of positions ============================================
  LineString positions;
  line.interpolatePoints(distanceMeter, numPoints - 1, positions);
  positions.append(line.getPos2());

  // Get a safe properly ordered list of points to avoid issues with Mercator projection
  QList<QPolygonF *> polylines = converter->createPolylines(positions, screenRect, false /* splitLongLines */);
  if(polylines.isEmpty())
    return false;

  // Collect positions which are not hidden ============================================
  QPolygonF points;
  for(const QPolygonF *polyline : std::as_const(polylines))
    points.append(*polyline);
  converter->releasePolylines(polylines);

  // Remove duplicates which can appear at the antimeridian
  points.erase(std::unique(points.begin(), points.end(), [](QPointF& point1, QPointF& point2) -> bool {
    return point1 == point2;
  }), points.end());

  double lineLength = 0.;
  for(int i = 1; i < points.size(); i++)
    lineLength += QLineF(points.at(i - 1), points.at(i)).length();

  float xt, yt;
  bool firstVisible = converter->wToS(line.getPos1(), xt, yt, TEXT_PLACEMENT_WTOS_SIZE);
  bool lastVisible = converter->wToS(line.getPos2(), xt, yt, TEXT_PLACEMENT_WTOS_SIZE);

#ifdef DEBUG_TEXPLACEMENT_PAINT
  qDebug() << Q_FUNC_INFO << "points" << points << "firstVisible" << firstVisible << "lastVisible" << lastVisible;
#endif

  if(!points.isEmpty())
  {
    double textWidth2 = textWidth / 2., textHeight2 = textHeight / 2.; // Half width and height
    double square2 = std::max(textWidth2, textHeight2);
    const QPointF square(square2, square2);
    double fromStart = 0., toEnd = lineLength;
    QRectF screenRectF = screenRect;

    // Calculate bearing and do some first rough filtering ============================================
    QList<int> pointsIdxValid; // Index into "points" of fully or partially visible points
    QList<double> bearingsValid; // Same size list as above
    for(int i = 0; i < points.size(); i++)
    {
      const QPointF& pt = points.at(i);

      if(i > 0)
      {
        // Adjust distance to endpoints
        double l = QLineF(points.at(i - 1), pt).length();
        fromStart += l;
        toEnd -= l;
      }

      // Check if text is getting too close to the line ends to avoid overshoot
      bool touchingStart = fromStart < textWidth / 2.f + textHeight;
      bool touchingEnd = toEnd < textWidth / 2.f + textHeight;

      // Text fits if not too close to the ends and if roughly visible by checking the squared rectangle
      if((!touchingStart && !touchingEnd) && !pt.isNull() &&
         screenRectF.intersects(CoordinateConverter::correctBounding(QRectF(pt - square, pt + square))))
      {
        QLineF textLine;
        if(i == 0)
          // Use first and second point for bearing calculation
          textLine.setPoints(pt, points.at(1));
        else if(i == points.size() - 1)
          // Use second last and last point for bearing calculation
          textLine.setPoints(points.at(points.size() - 2), pt);
        else
          // Use previous and next point for bearing calculation
          textLine.setPoints(points.at(i - 1), points.at(i + 1));

        bearingsValid.append(atools::geo::normalizeCourse(-textLine.angle()));
        pointsIdxValid.append(i);
      }
    }

#ifdef DEBUG_TEXPLACEMENT_PAINT
    qDebug() << Q_FUNC_INFO << "bearingsValid" << bearingsValid;
#endif

    if(!pointsIdxValid.isEmpty())
    {
      // Now to precise filtering using the rotated text polygons ============================================
      double margin = textHeight * 2.;
      QRectF screenRectSmall = screenRectF.marginsRemoved(QMarginsF(margin, margin, margin, margin));
      QPolygonF screenPolygon({screenRect.topLeft(), screenRect.topRight(), screenRect.bottomRight(), screenRect.bottomLeft(),
                               screenRect.topLeft()});

      QList<int> fullyVisibleValid /* Index into "pointsIdxValid". Fully within screen rect */,
                 partiallyVisibleValid /* Index into "pointsIdxValid". Only touching screen rect */;
      QTransform transform;
      for(int i = 0; i < pointsIdxValid.size(); i++)
      {
        const QPointF& pt = points.at(pointsIdxValid.at(i));

        // Build the text rectangle as polygon ===================================
        QPolygonF textPolygon({QPointF(pt.x() - textWidth2, pt.y() - textHeight2), QPointF(pt.x() + textWidth2, pt.y() - textHeight2),
                               QPointF(pt.x() + textWidth2, pt.y() + textHeight2),
                               QPointF(pt.x() - textWidth2, pt.y() + textHeight2), QPointF(pt.x() - textWidth2, pt.y() - textHeight2)});

        // Translate, rotate and translate text rectangle back ======================================
        transform.translate(pt.x(), pt.y()).rotate(bearingsValid.at(i)).translate(-pt.x(), -pt.y());
        textPolygon = transform.map(textPolygon);
        transform.reset();

        // Check full visibility ================
        if(screenRectSmall.contains(CoordinateConverter::correctBounding(textPolygon.boundingRect())))
        {
          fullyVisibleValid.append(i);
#ifdef DEBUG_TEXPLACEMENT_PAINT
          painter->setPen(QPen(Qt::red, 0.8));
          painter->drawPolyline(textPolygon);
          painter->drawText(textPolygon.constFirst(), QStringLiteral("ptIdx %1 i %2").arg(pointsIdxValid.at(i)).arg(i));
#endif
        }
        // Check partial visibility ================
        else if(screenPolygon.intersects(textPolygon) && allowPartial)
        {
          partiallyVisibleValid.append(i);
#ifdef DEBUG_TEXPLACEMENT_PAINT
          painter->setPen(QPen(Qt::blue, 0.8, Qt::DotLine));
          painter->drawPolyline(textPolygon);
          painter->drawText(textPolygon.constFirst(), QStringLiteral("ptIdx %1 i %2").arg(pointsIdxValid.at(i)).arg(i));
#endif
        }
      }

      // Select best points from full or partial visible lists ============================================
      int foundIndexValid = -1;
      if(!fullyVisibleValid.isEmpty())
        // There are fully visible points - get one closest to the center point
        foundIndexValid = findClosestInternal(fullyVisibleValid, pointsIdxValid, points, {points.at(points.size() / 2)});
      else if(!partiallyVisibleValid.isEmpty())
      {
        // There are only partially visible points ====================================
        if(!firstVisible && !lastVisible)
          // Neither first nor last are visible - get one closest to the center point
          foundIndexValid = findClosestInternal(partiallyVisibleValid, pointsIdxValid, points, {points.at(points.size() / 2)});
        else
        {
          // Get one point closest to either last or first
          QList<QPointF> nearest;
          if(firstVisible)
            nearest.append(points.constFirst());
          if(lastVisible)
            nearest.append(points.constLast());
          foundIndexValid = findClosestInternal(partiallyVisibleValid, pointsIdxValid, points, nearest);
        }
      }

      if(foundIndexValid != -1)
      {
        // Calculate line heading - NOT text rotation
        bearing = static_cast<float>(atools::geo::normalizeCourse(bearingsValid.at(foundIndexValid) + 90.));

        const QPointF& pt = points.at(pointsIdxValid.at(foundIndexValid));
        x = static_cast<float>(pt.x());
        y = static_cast<float>(pt.y());
        return true;
      }
    } // if(!pointsIdxValid.isEmpty())
  } // if(!points.isEmpty())

  return false;
}

void TextPlacement::clearLineTextData()
{
  textCoords.clear();
  textBearings.clear();
  texts.clear();
  textLineLengths.clear();
  startPoints.clear();
  visibleStartPoints.clear();
  colors2.clear();
}
