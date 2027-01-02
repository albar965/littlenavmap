// geo: positions, great circle and rhumb line calculations against own vector formulas
#include "basetest.h"
#include "geo/calculations.h"
#include "geo/pos.h"
#include "geo/line.h"
#include "geo/linestring.h"
#include "geo/rect.h"
#include "geo/point3d.h"
#include "geo/spatialindex.h"
#include <QRandomGenerator>
using namespace atools::geo;

static const double R = 6371000., D2R = M_PI / 180.;
// distanceMeterTo() uses 6371 km but endpoint() 1852.216 m * 60 * 180 / pi = 6367.5 km. Both differ by 0.055 %
static const double EARTH_TOLERANCE = 0.0006;
struct Vec { double x, y, z; };
static Vec vec(double lon, double lat) { return {cos(lat * D2R) * cos(lon * D2R), cos(lat * D2R) * sin(lon * D2R), sin(lat * D2R)}; }
static Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static double len(Vec a) { return sqrt(dot(a, a)); }
// Distance by angle between vectors
static double myDist(const Pos& a, const Pos& b)
{
  Vec v = vec(a.getLonX(), a.getLatY()), w = vec(b.getLonX(), b.getLatY());
  return atan2(len(cross(v, w)), dot(v, w)) * R;
}
// Course from projection onto local north and east
static double myCourse(const Pos& a, const Pos& b)
{
  double lo = a.getLonX() * D2R, la = a.getLatY() * D2R;
  Vec w = vec(b.getLonX(), b.getLatY()), east = {-sin(lo), cos(lo), 0.}, north = {-sin(la) * cos(lo), -sin(la) * sin(lo), cos(la)};
  double c = atan2(dot(w, east), dot(w, north)) / D2R;
  return c < 0. ? c + 360. : c;
}
static double angDiff(double a, double b) { return std::abs(std::remainder(a - b, 360.)); }

class GeoTest : public QObject
{
  Q_OBJECT
  QList<std::pair<Pos, Pos>> pairs;
private slots:
  void initTestCase()
  {
    QRandomGenerator r(4711);
    for(int i = 0; i < 2000; i++)
      pairs.append({Pos(float(r.bounded(360.) - 180.), float(r.bounded(170.) - 85.)), Pos(float(r.bounded(360.) - 180.), float(r.bounded(170.) - 85.))});
    // Across date line, near poles, along meridian and equator, short
    pairs.append({Pos(179.f, 10.f), Pos(-179.f, 12.f)});
    pairs.append({Pos(-179.5f, -60.f), Pos(178.f, -61.f)});
    pairs.append({Pos(10.f, 89.f), Pos(-170.f, 89.f)});
    pairs.append({Pos(10.f, 10.f), Pos(10.f, 50.f)});
    pairs.append({Pos(10.f, 0.f), Pos(50.f, 0.f)});
    pairs.append({Pos(10.f, 48.f), Pos(10.01f, 48.01f)});
  }

  void distanceAndCourse()
  {
    for(const auto& p : std::as_const(pairs))
    {
      double d = myDist(p.first, p.second);
      NEAR(p.first.distanceMeterTo(p.second), d, std::max(2., d * 2e-6));
      if(d < 1.9e7)
      {
        QVERIFY(angDiff(p.first.angleDegTo(p.second), myCourse(p.first, p.second)) < 0.02);
        QVERIFY(angDiff(p.first.initialBearing(p.second), myCourse(p.first, p.second)) < 0.02);
        QVERIFY(angDiff(p.first.finalBearing(p.second), myCourse(p.second, p.first) + 180.) < 0.02);
      }
      PosD a(p.first), b(p.second);
      NEAR(a.distanceMeterTo(b), d, std::max(1., d * 1e-6));
    }
  }

  void endpoint()
  {
    QRandomGenerator r(1);
    for(const auto& p : std::as_const(pairs))
    {
      float dist = float(r.bounded(5000000.) + 100.), course = float(r.bounded(360.));
      Pos e = p.first.endpoint(dist, course);
      QVERIFY(e.isValidRange());
      NEAR(myDist(p.first, e), dist, 5. + dist * EARTH_TOLERANCE);
      QVERIFY(angDiff(myCourse(p.first, e), course) < 0.2 + 20000. / dist);
      QVERIFY(myDist(e, p.first.endpointDouble(dist, course)) < 5.);
    }
  }

  /* Nearest point of the index compared with a simple loop */
  void spatialIndex()
  {
    struct Entry { Pos pos; const Pos& getPosition() const { return pos; } };
    QRandomGenerator r(2);
    SpatialIndex<Entry> index;
    for(int i = 0; i < 1000; i++)
      index.append({Pos(float(r.bounded(20.)), float(r.bounded(20.) + 40.))});
    index.updateIndex();
    int wrongNearest = 0, wrongRadius = 0;
    double worst = 0.;
    for(int i = 0; i < 1000; i++)
    {
      const Pos pos(float(r.bounded(20.)), float(r.bounded(20.) + 40.));
      double nearest = 1.e10;
      int numRadius = 0;
      for(const Entry& e : std::as_const(index))
      {
        nearest = std::min(nearest, myDist(pos, e.pos));
        numRadius += myDist(pos, e.pos) < 200000.;
      }
      const double found = myDist(pos, index.getNearest(pos).pos);
      wrongNearest += found > nearest + 100.;
      worst = std::max(worst, found / std::max(nearest, 1.));
      QList<Entry> inRadius;
      index.getRadius(inRadius, pos, 200000.f);
      wrongRadius += std::abs(inRadius.size() - numRadius) > 1;
    }
    KNOWN_BUG("SpatialIndex uses the L1 distance, sum of all axes - nearest point is not the nearest one");
    QVERIFY2(wrongNearest == 0, qPrintable(QStringLiteral("%1 of 1000 wrong, factor up to %2").arg(wrongNearest).arg(worst)));
    KNOWN_BUG("SpatialIndex uses the L1 distance - points inside of the radius are missing");
    QVERIFY2(wrongRadius == 0, qPrintable(QStringLiteral("%1 of 1000 wrong").arg(wrongRadius)));
  }

  void poles()
  {
    // 10 degrees north from 80 degrees is the pole
    Pos e = Pos(20.f, 80.f).endpoint(float(10. * D2R * R), 0.f);
    NEAR(std::abs(e.getLatY()), 90., 0.05);
    Pos n = Pos(20.f, 90.f).normalized();
    KNOWN_BUG("normalizeLatYDeg() wraps 90 to -90 - North Pole becomes South Pole");
    QCOMPARE(n.getLatY(), 90.f);
    QCOMPARE(Pos(20.f, -90.f).normalized().getLatY(), -90.f);
    KNOWN_BUG("normalizeLatYDeg() wraps 90 to -90 - North Pole becomes South Pole");
    QCOMPARE(Rect(-10.f, 90.f, 10.f, 80.f).normalized().getNorth(), 90.f);
    // Interpolate over the pole
    Pos mid = Pos(0.f, 80.f).interpolate(Pos(180.f, 80.f), 0.5f);
    NEAR(std::abs(mid.getLatY()), 90., 0.05);
    KNOWN_BUG("normalizeLatYDeg() - midpoint of route across North Pole is at the South Pole");
    QVERIFY2(mid.getLatY() > 0.f, "Midpoint must be at the North Pole");
    QVERIFY(Pos(0.f, 89.5f).isPole());
    QVERIFY(!Pos(0.f, 88.f).isPole());
    QVERIFY(Pos(0.f, -89.5f).isPole());
  }

  void interpolate()
  {
    for(const auto& p : std::as_const(pairs))
    {
      double d = myDist(p.first, p.second);
      if(d > 1.5e7) // Badly defined close to opposite point
        continue;
      for(float f : {0.25f, 0.5f, 0.9f})
      {
        Pos m = p.first.interpolate(p.second, f);
        if(std::abs(m.getLatY()) > 89.999f) // Pole is tested in poles() - base-1
          continue;
        NEAR(myDist(p.first, m), d * f, 10. + d * EARTH_TOLERANCE);
        NEAR(myDist(m, p.second), d * (1. - f), 10. + d * EARTH_TOLERANCE);
      }
    }
    LineString ls;
    Pos(10.f, 10.f).interpolatePoints(Pos(20.f, 20.f), 5, ls);
    QCOMPARE(ls.size(), 5);
    double step = myDist(Pos(10.f, 10.f), Pos(20.f, 20.f)) / 5.;
    for(int i = 0; i < 5; i++)
      NEAR(myDist(Pos(10.f, 10.f), ls.at(i)), step * i, 10.);
    // Altitude is linear
    LineString la;
    Pos(10.f, 10.f, 1000.f).interpolatePointsAlt(Pos(20.f, 20.f, 6000.f), Pos(10.f, 10.f).distanceMeterTo(Pos(20.f, 20.f)), 5, la);
    QCOMPARE(la.size(), 5);
    for(int i = 0; i < 5; i++)
      NEAR(la.at(i).getAltitude(), 1000. + 1000. * i, 1.);
  }

  void rhumb()
  {
    // Along parallel: distance is cos(lat) * angle, course is 90
    Pos a(10.f, 60.f), b(20.f, 60.f);
    NEAR(a.distanceMeterToRhumb(b), 10. * D2R * R * 0.5, 30.);
    NEAR(a.angleDegToRhumb(b), 90., 0.01);
    // Date line
    NEAR(Pos(175.f, 60.f).distanceMeterToRhumb(Pos(-175.f, 60.f)), 10. * D2R * R * 0.5, 30.);
    NEAR(Pos(175.f, 60.f).angleDegToRhumb(Pos(-175.f, 60.f)), 90., 0.01);
    NEAR(Pos(-175.f, 60.f).angleDegToRhumb(Pos(175.f, 60.f)), 270., 0.01);
    // Mercator formula for diagonal
    Pos c(10.f, 10.f), d(30.f, 45.f);
    double dpsi = log(tan(M_PI / 4 + 22.5 * D2R) / tan(M_PI / 4 + 5. * D2R)), dlon = 20. * D2R;
    double q = 35. * D2R / dpsi;
    NEAR(c.distanceMeterToRhumb(d), sqrt(pow(35. * D2R, 2) + q * q * dlon * dlon) * R, 100.);
    NEAR(c.angleDegToRhumb(d), atan2(dlon, dpsi) / D2R, 0.02);
    Pos e = c.endpointRhumb(c.distanceMeterToRhumb(d), c.angleDegToRhumb(d));
    QVERIFY2(myDist(e, d) < 4500. * EARTH_TOLERANCE * 1000., qPrintable(e.toString()));
  }

  void crossTrack()
  {
    // Equator eastwards: north is left (negative), south is right (positive)
    LineDistance ld;
    Pos(5.f, 1.f).distanceMeterToLine(Pos(0.f, 0.f), Pos(10.f, 0.f), ld);
    QCOMPARE(int(ld.status), int(ALONG_TRACK));
    NEAR(ld.distance, -1. * D2R * R, 50.);
    NEAR(ld.distanceFrom1, 5. * D2R * R, 200.);
    NEAR(ld.distanceFrom2, 5. * D2R * R, 200.);
    Pos(5.f, -1.f).distanceMeterToLine(Pos(0.f, 0.f), Pos(10.f, 0.f), ld);
    NEAR(ld.distance, 1. * D2R * R, 50.);
    Pos(-2.f, 0.f).distanceMeterToLine(Pos(0.f, 0.f), Pos(10.f, 0.f), ld);
    QCOMPARE(int(ld.status), int(BEFORE_START));
    NEAR(std::abs(ld.distance), 2. * D2R * R, 100.);
    Pos(13.f, 0.f).distanceMeterToLine(Pos(0.f, 0.f), Pos(10.f, 0.f), ld);
    QCOMPARE(int(ld.status), int(AFTER_END));
    NEAR(std::abs(ld.distance), 3. * D2R * R, 100.);
    // Across date line
    Pos(180.f, 1.f).distanceMeterToLine(Pos(175.f, 0.f), Pos(-175.f, 0.f), ld);
    QCOMPARE(int(ld.status), int(ALONG_TRACK));
    NEAR(ld.distance, -1. * D2R * R, 50.);

    LineString ls({Pos(0.f, 0.f), Pos(10.f, 0.f), Pos(10.f, 10.f)});
    int idx = -1;
    LineDistance closest;
    ls.distanceMeterToLineString(Pos(11.f, 5.f), ld, &closest, &idx);
    QCOMPARE(idx, 1);
    NEAR(std::abs(ld.distance), cos(5. * D2R) * D2R * R, 300.);
    NEAR(ls.lengthMeter(), 20. * D2R * R, 50.);
  }

  void radials()
  {
    Pos p = Pos::intersectingRadials(Pos(0.f, 0.f), 45.f, Pos(10.f, 0.f), 315.f);
    NEAR(p.getLonX(), 5., 0.01);
    QVERIFY(angDiff(myCourse(Pos(0.f, 0.f), p), 45.) < 0.05);
    QVERIFY(angDiff(myCourse(Pos(10.f, 0.f), p), 315.) < 0.05);
    // Date line
    p = Pos::intersectingRadials(Pos(175.f, 0.f), 45.f, Pos(-175.f, 0.f), 315.f);
    NEAR(std::abs(p.getLonX()), 180., 0.01);
    // Circle: line from center northwards
    Line l(Pos(10.f, 48.f), Pos(10.f, 52.f));
    Pos c = l.intersectionWithCircle(Pos(10.f, 48.f), 100000.f, 10.f);
    QVERIFY(c.isValid());
    NEAR(myDist(c, Pos(10.f, 48.f)), 100000., 20.);
    // Parallel and extended line
    Line par = Line(Pos(0.f, 0.f), Pos(10.f, 0.f)).parallel(10000.f);
    NEAR(std::abs(par.getPos1().getLatY()), 10000. / R / D2R, 0.001);
    Line ext = Line(Pos(10.f, 50.f), Pos(10.f, 51.f)).extended(1000.f, 2000.f);
    NEAR(myDist(ext.getPos1(), Pos(10.f, 50.f)), 1000., 5.);
    NEAR(myDist(ext.getPos2(), Pos(10.f, 51.f)), 2000., 5.);
    QVERIFY(ext.getPos1().getLatY() < 50.f && ext.getPos2().getLatY() > 51.f);
  }

  void degMinSec()
  {
    Pos p(10, 20, 30.f, true, 40, 50, 45.f, true, 123.f);
    NEAR(p.getLonX(), -(10. + 20. / 60. + 30. / 3600.), 1e-5);
    NEAR(p.getLatY(), -(40. + 50. / 60. + 45. / 3600.), 1e-5);
    QCOMPARE(p.getLonXDeg(), -10);
    QCOMPARE(std::abs(p.getLonXMin()), 20);
    NEAR(std::abs(p.getLonXSec()), 30., 0.05);
    QCOMPARE(std::abs(p.getLatYMin()), 50);
    NEAR(std::abs(p.getLatYSec()), 45., 0.05);
    // Recombine for many values
    QRandomGenerator r(5);
    for(int i = 0; i < 5000; i++)
    {
      Pos q(float(r.bounded(360.) - 180.), float(r.bounded(180.) - 90.));
      QVERIFY(std::abs(q.getLatYMin()) < 60 && std::abs(q.getLatYSec()) < 60.001f);
      NEAR(std::abs(q.getLatYDeg()) + std::abs(q.getLatYMin()) / 60. + std::abs(q.getLatYSec()) / 3600., std::abs(q.getLatY()), 2e-5);
      NEAR(std::abs(q.getLonXDeg()) + std::abs(q.getLonXMin()) / 60. + std::abs(q.getLonXSec()) / 3600., std::abs(q.getLonX()), 3e-5);
    }
    QVERIFY(!Pos().isValid());
    QVERIFY(!EMPTY_POS.isValid());
    QVERIFY(Pos(0.f, 0.f).isNull());
    double x, y, z;
    Pos(90.f, 0.f).toCartesian(x, y, z);
    NEAR(std::sqrt(x * x + y * y + z * z), std::abs(y), std::abs(y) * 1e-5);
  }

  void stream()
  {
    QByteArray ba;
    LineString ls({Pos(1.f, 2.f, 3.f), Pos(-4.f, 5.f, 6.f)});
    Rect rect(1.f, 4.f, 3.f, 2.f);
    {
      QDataStream out(&ba, QIODevice::WriteOnly);
      out << Pos(1.f, 2.f, 3.f) << PosD(1.5, 2.5, 3.5) << Line(Pos(1.f, 2.f), Pos(3.f, 4.f)) << ls << rect;
    }
    QDataStream in(ba);
    Pos p; PosD pd; Line l; LineString ls2; Rect r2;
    in >> p >> pd >> l >> ls2 >> r2;
    QCOMPARE(p, Pos(1.f, 2.f, 3.f));
    QCOMPARE(p.getAltitude(), 3.f);
    QCOMPARE(pd.getLonX(), 1.5);
    QCOMPARE(l, Line(Pos(1.f, 2.f), Pos(3.f, 4.f)));
    QCOMPARE(ls2.size(), 2);
    QCOMPARE(ls2.at(1), ls.at(1));
    QCOMPARE(r2, rect);
    QVERIFY(in.atEnd());
  }

  void antiMeridian()
  {
    QVERIFY(crossesAntiMeridian(170.f, -170.f));
    QVERIFY(crossesAntiMeridian(-170.f, 170.f));
    QVERIFY(!crossesAntiMeridian(-10.f, 10.f));
    QVERIFY(!crossesAntiMeridian(100.f, 110.f));
    QVERIFY(isWestCourse(-170.f, 170.f));
    QVERIFY(isEastCourse(170.f, -170.f));
    QVERIFY(isWestCourse(10.f, 5.f));
    QVERIFY(isEastCourse(5.f, 10.f));
    const QList<Line> split = splitAtAntiMeridian(Pos(170.f, 0.f), Pos(-160.f, 0.f));
    QCOMPARE(split.size(), 2);
    double sum = 0.;
    for(const Line& l : split) { QVERIFY(!l.crossesAntiMeridian()); sum += l.lengthMeterDouble(); }
    NEAR(sum, 30. * D2R * R, 100.);
    const QList<LineString> lists = LineString({Pos(170.f, 0.f), Pos(-170.f, 0.f), Pos(-160.f, 10.f)}).splitAtAntiMeridianList();
    QCOMPARE(lists.size(), 2);
  }

  void rectBasic()
  {
    Rect r(10.f, 50.f, 20.f, 40.f);
    QVERIFY(r.contains(Pos(15.f, 45.f)));
    QVERIFY(!r.contains(Pos(25.f, 45.f)));
    NEAR(r.getWidthDegree(), 10., 1e-4);
    NEAR(r.getHeightDegree(), 10., 1e-4);
    NEAR(r.getCenter().getLonX(), 15., 1e-4);
    NEAR(r.getHeightMeter(), 10. * D2R * R, 100.);
    // Across date line 170 to -170
    Rect a(170.f, 10.f, -170.f, -10.f);
    QVERIFY(a.crossesAntiMeridian());
    QVERIFY(a.contains(Pos(175.f, 0.f)));
    QVERIFY(a.contains(Pos(-175.f, 0.f)));
    QVERIFY(!a.contains(Pos(0.f, 0.f)));
    NEAR(a.getWidthDegree(), 20., 1e-4);
    NEAR(std::abs(a.getCenter().getLonX()), 180., 1e-3);
    QCOMPARE(a.splitAtAntiMeridian().size(), 2);
    QVERIFY(a.overlaps(Rect(-175.f, 5.f, -160.f, 0.f)));
    QVERIFY(a.overlaps(Rect(160.f, 5.f, 172.f, 0.f)));
    QVERIFY(!a.overlaps(Rect(-10.f, 5.f, 10.f, 0.f)));
    QVERIFY(r.overlaps(Rect(15.f, 60.f, 16.f, 30.f)));
    QVERIFY(!r.overlaps(Rect(21.f, 60.f, 26.f, 30.f)));

    Rect e(Pos(10.f, 10.f));
    e.extend(Pos(12.f, 14.f)).extend(Pos(8.f, 9.f));
    QCOMPARE(e, Rect(8.f, 14.f, 12.f, 9.f));
    Rect bound = bounding(LineString({Pos(175.f, 0.f), Pos(-175.f, 5.f), Pos(179.f, -5.f)}));
    QCOMPARE(bound, Rect(175.f, 5.f, -175.f, -5.f));

    // Rectangle around point contains the full circle
    for(float lat : {0.f, 45.f, 70.f, -60.f})
      for(bool fast : {false, true})
      {
        Pos c(20.f, lat);
        Rect cr(c, 100000.f, fast);
        for(int i = 0; i < 360; i += 10)
          QVERIFY2(cr.inflated(0.02f, 0.02f).contains(c.endpoint(99000.f, float(i))),
                   qPrintable(QStringLiteral("lat %1 fast %2 course %3").arg(lat).arg(fast).arg(i)));
      }
  }

  void rectWhole()
  {
    Rect w(-180.f, 90.f, 180.f, -90.f);
    KNOWN_BUG("Rect for the whole globe is taken as crossing the anti-meridian - width 720");
    NEAR(w.getWidthDegree(), 360., 1e-3);
    KNOWN_BUG("Rect for the whole globe is taken as crossing the anti-meridian - wrong center");
    NEAR(w.getCenter().getLonX(), 0., 1e-3);
    QVERIFY(w.contains(Pos(0.f, 0.f)));
    QVERIFY(w.contains(Pos(100.f, 80.f)));
  }

  void rectInflateMeter()
  {
    // Same size on all sides is expected: 60 NM (as defined in atools) at 60 N are one degree latitude and two degree longitude
    float m = nmToMeter(60.f);
    Rect r = Rect(10.f, 61.f, 12.f, 59.f).inflatedMeter(m, m);
    NEAR(r.getNorth(), 62., 0.01);
    NEAR(r.getSouth(), 58., 0.01);
    KNOWN_BUG("Rect::inflateMeter() multiplies with cos(lat) instead of dividing");
    NEAR(r.getWest(), 8., 0.05);
    Rect p = Rect(Pos(10.f, 60.f)).inflatedMeter(m, m);
    KNOWN_BUG("Rect::inflateMeter() divides 0/0 for a point and extends to the whole globe");
    NEAR(p.getWidthDegree(), 4., 0.1);
  }

  void circleLineString()
  {
    for(int n : {4, 8, 36, 72, 360})
    {
      LineString ls(Pos(10.f, 50.f), 10000.f, n);
      QCOMPARE(ls.size(), n);
      for(const Pos& p : ls)
        NEAR(myDist(Pos(10.f, 50.f), p), 10000., 8.);
    }
    KNOWN_BUG("LineString() for circle uses integer increment - 8 points instead of 7 (endless loop above 360)");
    QCOMPARE(LineString(Pos(10.f, 50.f), 10000.f, 7).size(), 7);
    // Quarter arc clockwise and counterclockwise
    Pos o(10.f, 0.f);
    LineString cw(o, o.endpoint(10000.f, 350.f), o.endpoint(10000.f, 80.f), true, 36), ccw(o, o.endpoint(10000.f, 80.f), o.endpoint(10000.f, 350.f), false, 36);
    double lc = 0., cc = 0.;
    for(int i = 1; i < cw.size(); i++) lc += myDist(cw.at(i - 1), cw.at(i));
    for(int i = 1; i < ccw.size(); i++) cc += myDist(ccw.at(i - 1), ccw.at(i));
    NEAR(lc, 10000. * M_PI / 2., 400.);
    NEAR(cc, 10000. * M_PI / 2., 400.);
  }

  void angles()
  {
    for(int i = -1000; i <= 1000; i += 7)
    {
      double e = i % 360 < 0 ? i % 360 + 360 : i % 360;
      NEAR(normalizeCourse(float(i)), e, 1e-3);
      NEAR(opposedCourseDeg(float(i)), std::fmod(e + 180., 360.), 1e-3);
    }
    KNOWN_BUG("normalizeRange<int>() is wrong for negative values");
    QCOMPARE(normalizeRange(-10, 0, 360), 350);
    QCOMPARE(normalizeRange(370, 0, 360), 10);
    NEAR(normalizeLonXDeg(190.f), -170., 1e-3);
    NEAR(normalizeLonXDeg(-190.f), 170., 1e-3);
    NEAR(angleAbsDiff(350.f, 10.f), 20., 1e-3);
    NEAR(angleAbsDiff(10.f, 350.f), 20., 1e-3);
    NEAR(angleAbsDiff(90.f, 180.f), 90., 1e-3);
    NEAR(angleAbsDiffSign(350.f, 10.f), 20., 1e-3);
    NEAR(angleAbsDiffSign(10.f, 350.f), -20., 1e-3);
    NEAR(angleAbsDiffSign(100.f, 90.f), -10., 1e-3);
    NEAR(angleToQt(90.f), 0., 1e-4);
    NEAR(angleFromQt(0.f), 90., 1e-4);
    NEAR(angleFromQt(90.f), 0., 1e-4);
  }

  void wind()
  {
    // Vector triangle: ground = TAS * heading vector + wind blowing from direction
    QRandomGenerator r(3);
    for(int i = 0; i < 500; i++)
    {
      float tas = float(100. + r.bounded(300.)), ws = float(r.bounded(80.)), wd = float(r.bounded(360.)), crs = float(r.bounded(360.)), gs = 0.f;
      float hdg = windCorrectedHeading(gs, ws, wd, crs, tas);
      double e = tas * sin(hdg * D2R) - ws * sin(wd * D2R), n = tas * cos(hdg * D2R) - ws * cos(wd * D2R);
      NEAR(sqrt(e * e + n * n), gs, 0.1);
      QVERIFY(angDiff(atan2(e, n) / D2R, crs) < 0.1);
      NEAR(windCorrectedGroundSpeed(ws, wd, crs, tas), gs, 0.1);
      float head, cross;
      windForCourse(head, cross, ws, wd, crs);
      NEAR(head, ws * cos((wd - crs) * D2R), 0.01);
      NEAR(cross, ws * sin((wd - crs) * D2R), 0.01);
      NEAR(headWindForCourse(ws, wd, crs), head, 0.01);
      float u = windUComponent(ws, wd), v = windVComponent(ws, wd);
      NEAR(windSpeedFromUV(u, v), ws, 0.01);
      if(ws > 1.f)
        QVERIFY(angDiff(windDirectionFromUV(u, v), wd) < 0.05);
    }
  }

  void units()
  {
    NEAR(degCToDegF(100.f), 212., 1e-3);
    NEAR(degFToDegC(-40.f), -40., 1e-3);
    NEAR(mbarToInHg(1013.25f), 29.92, 0.01);
    NEAR(inHgToMbar(29.92f), 1013.2, 0.2);
    NEAR(nmToKm(100.f), 185.2, 0.05);
    NEAR(meterToFeet(1000.f), 3280.84, 0.01);
    NEAR(feetToMeter(1000.f), 304.8, 0.001);
    NEAR(knotsToKmh(100.f), 185.2, 0.01);
    NEAR(kgToLbs(100.f), 220.4622, 0.001);
    NEAR(gallonToLiter(1.f), 3.785411784, 1e-5);
    NEAR(fromKgToLiter(true, fromLiterToKg(true, 1000.f)), 1000., 0.01);
    NEAR(fromLbsToGal(false, fromGalToLbs(false, 50.f)), 50., 0.001);
    NEAR(miToNm(nmToMi(12.f)), 12., 1e-4);
    // Invalid values are kept
    QCOMPARE(nmToMeter(INVALID_FLOAT), INVALID_FLOAT);
    NEAR(isaTemperature(10000.f), 15. - 19.8, 1e-3);
    NEAR(isaTemperature(40000.f), -56.5, 1e-3);
    NEAR(altMeterForPressureMbar(pressureMbarForAltMeter(5000.f)), 5000., 1.);
    NEAR(pressureMbarForAltMeter(5500.f), 505.1, 1.);
  }

  void speeds()
  {
    // Speed of sound in knots at ISA sea level 661.5
    NEAR(tasToMachFromAlt(0.f, 661.5f), 1., 0.005);
    NEAR(machToTasFromAlt(tasToMachFromAlt(30000.f, 400.f) * 0.f + 30000.f, 0.8f), 39. * 0.8 * sqrt(isaTemperature(30000.f) + 273.15), 0.5);
    KNOWN_BUG("machToTasFromSat() has a wrong parenthesis");
    NEAR(machToTasFromSat(15.f, 1.f), 39. * sqrt(288.15), 0.5);
  }

  void sun()
  {
    // Own simple formula: solar noon by equation of time, day length by declination
    int invalid = 0, checked = 0;
    for(int day = 0; day < 365; day += 3)
      for(int lon = -180; lon <= 180; lon += 15)
        for(int lat : {-50, 0, 40, 55})
        {
          QDate date = QDate(2025, 1, 1).addDays(day);
          bool nr, ns;
          QTime rise = calculateSunriseSunset(nr, ns, Pos(float(lon), float(lat)), date, SUNRISE_CIVIL);
          QTime set = calculateSunriseSunset(nr, ns, Pos(float(lon), float(lat)), date, SUNSET_CIVIL);
          if(nr || ns) continue;
          checked++;
          if(!rise.isValid() || !set.isValid()) { invalid++; continue; }
          double b = 2. * M_PI * (day - 80) / 365., decl = asin(sin(23.44 * D2R) * sin(b));
          double w = 2. * M_PI * day / 365.;
          double eot = 229.18 * (0.000075 + 0.001868 * cos(w) - 0.032077 * sin(w) - 0.014615 * cos(2 * w) - 0.040849 * sin(2 * w));
          double half = acos((cos(96. * D2R) - sin(lat * D2R) * sin(decl)) / (cos(lat * D2R) * cos(decl))) / D2R / 15.;
          double noon = 12. - lon / 15. - eot / 60.;
          double dr = std::remainder(rise.msecsSinceStartOfDay() / 3600000. - (noon - half), 24.);
          double ds = std::remainder(set.msecsSinceStartOfDay() / 3600000. - (noon + half), 24.);
          QVERIFY2(std::abs(dr) < 0.25 && std::abs(ds) < 0.25, qPrintable(QStringLiteral("%1 lon %2 lat %3 rise %4 set %5").arg(date.toString()).arg(lon).arg(lat).arg(dr).arg(ds)));
        }
    qInfo() << "sun checked" << checked << "invalid times" << invalid;
    QCOMPARE(invalid, 0);
    bool nr, ns;
    calculateSunriseSunset(nr, ns, Pos(20.f, 80.f), QDate(2025, 6, 21), SUNRISE_CIVIL);
    QVERIFY(ns && !nr);
    calculateSunriseSunset(nr, ns, Pos(20.f, 80.f), QDate(2025, 12, 21), SUNRISE_CIVIL);
    QVERIFY(nr && !ns);
  }

  void misc2d()
  {
    LineDist type;
    NEAR(distanceToLine(5.f, 5.f, 0.f, 0.f, 10.f, 0.f, false, &type), 5., 1e-4);
    QCOMPARE(int(type), int(DIST_TO_LINE));
    NEAR(distanceToLine(-3.f, 4.f, 0.f, 0.f, 10.f, 0.f, false, &type), 5., 1e-4);
    QCOMPARE(int(type), int(DIST_TO_START));
    NEAR(distanceToLine(13.f, 4.f, 0.f, 0.f, 10.f, 0.f, false, &type), 5., 1e-4);
    QCOMPARE(int(type), int(DIST_TO_END));
    QCOMPARE(manhattanDistance(1, 2, 4, 6), 7);
    QCOMPARE(simpleDistance(0, 0, 3, 4), 5);
    QRect sq = rectToSquare(QRect(0, 0, 10, 20));
    QCOMPARE(sq.width(), sq.height());
    // Half circle with radius 1 NM
    Pos c(0.f, 0.f);
    Line l(c.endpoint(1852.f, 270.f), c.endpoint(1852.f, 90.f));
    float length = 0.f;
    LineString arc;
    calcArcLength(l, c, false, &length, &arc);
    NEAR(length, M_PI * 1852., 40.);
    QVERIFY(arc.size() > 3);
  }
};
REGISTER_TEST(GeoTest)
#include "geotest.moc"
