#ifndef TESTHELP_H
#define TESTHELP_H

/* Small functions for tests. Calculations are done here and not by using the program to have independent results. */

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "app/navapp.h"
#include "geo/pos.h"
#include "mapgui/mapwidget.h"
#include "route/routecontroller.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>

#include <cmath>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

#define COMPARE_NEAR(actual, expected, tolerance) \
        do { \
          const double is = (actual), should = (expected); \
          QVERIFY2(std::abs(is - should) <= (tolerance), \
                   qPrintable(QStringLiteral(#actual " is %1 instead of %2").arg(is).arg(should))); \
        } while(false)

#define COMPARE_POS(actual, expected, toleranceNm) \
        do { \
          const atools::geo::Pos isPos = (actual), shouldPos = (expected); \
          QVERIFY2(isPos.isValid() && testhelp::distanceNm(isPos, shouldPos) <= (toleranceNm), \
                   qPrintable(QStringLiteral(#actual " is %1/%2 instead of %3/%4").arg(isPos.getLonX()).arg(isPos.getLatY()). \
                              arg(shouldPos.getLonX()).arg(shouldPos.getLatY()))); \
        } while(false)

namespace testhelp {

const double RAD = 3.14159265358979323846 / 180., EARTH_NM = 6371. / 1.852;

inline double distanceNm(const atools::geo::Pos& p1, const atools::geo::Pos& p2)
{
  const double lat1 = p1.getLatY() * RAD, lat2 = p2.getLatY() * RAD, lon = (p2.getLonX() - p1.getLonX()) * RAD;
  const double a = std::pow(std::sin((lat2 - lat1) / 2.), 2.) + std::cos(lat1) * std::cos(lat2) * std::pow(std::sin(lon / 2.), 2.);
  return 2. * EARTH_NM * std::asin(std::min(1., std::sqrt(a)));
}

inline double initialCourse(const atools::geo::Pos& p1, const atools::geo::Pos& p2)
{
  const double lat1 = p1.getLatY() * RAD, lat2 = p2.getLatY() * RAD, lon = (p2.getLonX() - p1.getLonX()) * RAD;
  const double course = std::atan2(std::sin(lon) * std::cos(lat2),
                                   std::cos(lat1) * std::sin(lat2) - std::sin(lat1) * std::cos(lat2) * std::cos(lon)) / RAD;
  return course < 0. ? course + 360. : course;
}

/* Point in given distance and direction */
inline atools::geo::Pos endPoint(const atools::geo::Pos& pos, double nm, double course)
{
  const double d = nm / EARTH_NM, lat = pos.getLatY() * RAD, c = course * RAD;
  const double lat2 = std::asin(std::sin(lat) * std::cos(d) + std::cos(lat) * std::sin(d) * std::cos(c));
  const double lon2 = pos.getLonX() * RAD + std::atan2(std::sin(c) * std::sin(d) * std::cos(lat),
                                                       std::cos(d) - std::sin(lat) * std::sin(lat2));
  return atools::geo::Pos(lon2 / RAD, lat2 / RAD);
}

/* Difference between two courses, 0 to 180 */
inline double courseDiff(double course1, double course2)
{
  return std::abs(std::remainder(course1 - course2, 360.));
}

inline QString plain(const QString& html)
{
  QTextDocument document;
  document.setHtml(html);
  return document.toPlainText().replace(QChar::Nbsp, QLatin1Char(' ')).replace(QChar(0x202f), QLatin1Char(' ')).simplified();
}

/* Number like displayed by the program */
inline QString num(double value, int precision = 0)
{
  return QLocale().toString(value, 'f', precision).replace(QChar::Nbsp, QLatin1Char(' ')).replace(QChar(0x202f), QLatin1Char(' '));
}

/* Number of messages is limited when using logging functions of Qt in tests */
inline void print(const QString& text)
{
  fprintf(stderr, "TEXT %s\n", text.toUtf8().constData());
  fflush(stderr);
}

inline RouteController *routeController()
{
  return NavApp::getRouteController();
}

inline const Route& route()
{
  return routeController()->getRouteConst();
}

inline MapWidget *mapWidget()
{
  return NavApp::getMapWidgetGui();
}

inline void showMap(const atools::geo::Pos& pos, float distanceKm)
{
  mapWidget()->centerPosOnMap(pos);
  mapWidget()->setDistanceToMap(distanceKm, false);
  QCoreApplication::processEvents();
  mapWidget()->repaint();
  QCoreApplication::processEvents();
}

inline QImage mapImage()
{
  return mapWidget()->grab().toImage().convertToFormat(QImage::Format_RGB32);
}

/* Number of pixels which differ in a square around the position */
inline int changedPixels(const QImage& image1, const QImage& image2, const atools::geo::Pos& pos, int radius)
{
  const double ratio = mapWidget()->devicePixelRatioF();
  const QPoint center = (QPointF(mapWidget()->getScreenPoint(pos)) * ratio).toPoint();
  int changed = 0;
  for(int y = center.y() - radius; y <= center.y() + radius; y++)
  {
    for(int x = center.x() - radius; x <= center.x() + radius; x++)
    {
      if(image1.valid(x, y) && image2.valid(x, y) && image1.pixel(x, y) != image2.pixel(x, y))
        changed++;
    }
  }
  return changed;
}

} // namespace testhelp

#endif // TESTHELP_H
