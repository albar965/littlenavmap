/*****************************************************************************
* Copyright 2015-2025 Alexander Barthel alex@littlenavmap.org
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

#ifndef LITTLENAVMAP_TEXTPLACEMENT_H
#define LITTLENAVMAP_TEXTPLACEMENT_H

#include <QBitArray>
#include <QLineF>
#include <QList>
#include <QPoint>
#include <QCoreApplication>
#include <QColor>
#include <QList>
#include <QRect>

namespace atools {
namespace geo {
class Line;
class LineString;
class Pos;
}
}

class QPainter;
class QFontMetricsF;
class CoordinateConverter;

/* Contains methods for text placement along line strings.
 * Texts can be separated by '\n' which will be considered as line break.
 * A text separator '\\' divides text parts that have to be swapped depending on orientation.
 */
class TextPlacement
{
  Q_DECLARE_TR_FUNCTIONS(TextPlacement)

public:
  TextPlacement(QPainter *painterParam, const CoordinateConverter *coordinateConverter, const QRect& screenRectParam);

  /* Prepare for drawTextAlongLines and also fills data for getVisibleStartPoints and getStartPoints.
   * Lines do not have to form a connected linestring. */
  void calculateTextAlongLines(const QList<atools::geo::Line>& lines, const QStringList& lineTexts);
  void calculateTextAlongLine(const atools::geo::Line& line, const QString& lineText);

  /* Calculate point coordinates and visibility. */
  void calculateTextPositions(const atools::geo::LineString& points);

  /* Draw text after calling calculateTextAlongLines. Text is aligned with lines and kept in an
   * upwards readable position. Arrows are optionally added to end or start.
   * the tree methods drawTextAlongLines, calculateTextAlongScreenLines and clearLineTextData work with a class state */
  void drawTextAlongLines();
  void clearLineTextData();

  /* TextSide overrides all object set values like setTextOnLineCenter().
   * Position when looking from p1 to p2 */
  enum TextSide {NO_SIDE, LEFT_SIDE, RIGHT_SIDE, CENTER_SIDE};

  enum TextPosition {NO_POS, ABOVE_LINE, ON_LINE, BELOW_LINE};

  void drawTextAlongOneLine(QString text, float bearing, const QPointF& textCoord, float textLineLength,
                            TextPlacement::TextSide side = NO_SIDE, float offset = 2.f) const;

  /* Find text position along a great circle route
   *  @param x,y resulting text position
   *  @param line start and end coordinates of the line
   *  @param bearing text bearing at the returned position
   *  @param distanceMeter distance between points
   *  @param maxPoints Maximum number of points to sample
   */
  bool findTextPos(const atools::geo::Line& line, float distanceMeter, float textWidth, float textHeight, int maxPoints, float& x, float& y,
                   float *bearing) const;

  /* Bit array indicating which start point is visible or not.  Filled by calculateTextAlongLines */
  const QBitArray& getVisibleStartPoints() const
  {
    return visibleStartPoints;
  }

  /* Get all screen start points including the last one. Filled by calculateTextAlongLines */
  const QList<QPointF>& getStartPoints() const
  {
    return startPoints;
  }

  /* Arrows are prepended or appendend to the given text depending on direction */
  void setArrowRight(const QString& value)
  {
    arrowRight = value;
  }

  void setArrowLeft(const QString& value)
  {
    arrowLeft = value;
  }

  float getArrowWidth() const;

  void setDrawFast(bool value)
  {
    fast = value;
  }

  /* Line width in pixel used for text placement */
  void setLineWidth(float value)
  {
    lineWidth = value;
  }

  /* Set an array of colors with the same size as lines in calculateTextAlongLines */
  void setColors(const QList<QColor>& value)
  {
    colors = value;
  }

  /* Show direction arrow even if text is empty */
  void setArrowForEmpty(bool value)
  {
    arrowForEmpty = value;
  }

  /* Minimum line length before text is omitted */
  void setMinLengthForText(int value)
  {
    minLengthForText = value;
  }

  /* Maximum number of points along line to search for position */
  void setMaximumPoints(int value)
  {
    maximumPoints = value;
  }

  /* Used to replace backslash in sections */
  void setSectionSeparator(const QString& value)
  {
    sectionSeparator = value;
  }

  /* Place text on line, above or below. Default is above. */
  void setTextPosition(TextPlacement::TextPosition textPositionParam)
  {
    textPosition = textPositionParam;
  }

  void setRotateText(bool rotateTextParam)
  {
    rotateText = rotateTextParam;
  }

private:
  bool findTextPosInternal(const atools::geo::Line& line, float distanceMeter, float textWidth, float textHeight, int numPoints,
                           bool allowPartial,
                           float& x, float& y, float& bearing) const;
  int findClosestInternal(const QList<int>& fullyVisibleValid, const QList<int>& pointsIdxValid, const QPolygonF& points,
                          const QList<QPointF>& neighbors) const;

  /* Elide text with a buffer depending on font height. Elides separate lines in text split with '\n'. */
  QString elideText(const QString& text, const QString& arrow, const QFontMetricsF& metrics, float lineLength) const;

  /* Calculate maximum text width for a text separated with '\n' denoting lines. */
  float horizontalAdvance(const QString& text, const QFontMetricsF& metrics) const;

  QList<QPointF> textCoords;
  QList<float> textBearings;
  QStringList texts;
  QList<float> textLineLengths;

  // Collect start and end points of legs and visibility
  QList<QPointF> startPoints;
  QBitArray visibleStartPoints;

  /* Minimum pixel length for a line to get a text label */
  int minLengthForText = 80;

  int maximumPoints = 50;

  bool fast = false, arrowForEmpty = false, rotateText = true;
  TextPosition textPosition = ABOVE_LINE;

  QPainter *painter = nullptr;
  const CoordinateConverter *converter = nullptr;
  QString arrowRight, arrowLeft, sectionSeparator;
  float lineWidth = 10.f;
  QList<QColor> colors;
  QList<QColor> colors2;

  QRect screenRect;

};

#endif // LITTLENAVMAP_TEXTPLACEMENT_H
