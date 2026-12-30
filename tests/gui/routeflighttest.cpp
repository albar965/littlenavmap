/*****************************************************************************
* Tests following a flight plan having procedures, alternates and altitude restrictions: Active leg, distances, vertical path,
* fuel and time.
*
* Aircraft position is passed directly to the flight plan. Procedures are created by testdata.py.
*****************************************************************************/

#include "testhelp.h"

#include "common/proctypes.h"
#include "fs/perf/aircraftperf.h"
#include "perf/aircraftperfcontroller.h"
#include "query/airportquery.h"
#include "query/procedurequery.h"
#include "query/querymanager.h"
#include "route/route.h"
#include "route/routealtitude.h"
#include "ui_mainwindow.h"

#include <marble/MarbleModel.h>

using namespace testhelp;
using atools::geo::Pos;
using proc::MapProcedureLegs;

namespace {

/* As in testdata.py */
const Pos EDDF(8.57f, 50.03f), EDDS(9.22f, 48.69f), EDDN(11.08f, 49.50f), EDDM(11.79f, 48.35f), EDDM09(11.77f, 48.35f);
const Pos WAYBB(9.3f, 49.8f), WAYDD(9.9f, 49.6f), LVO(11.f, 48.05f), MSTCC(11.1f, 48.5f);
const Pos MIAFA(11.2f, 48.5f), MCFAA(11.4f, 48.35f), MFAFA(11.55f, 48.35f), MISAA(12.1f, 48.35f);
const double PI = 3.14159265, EDDF_ALTITUDE = 364., EDDM_ALTITUDE = 1486., CRUISE = 10000.;

/* Feet for one NM on a path of three degrees */
const double PATH = 1852. / 0.3048 * std::tan(3. * RAD);

double lineLength(const QList<Pos>& positions)
{
  double distance = 0.;
  for(int i = 1; i < positions.size(); i++)
    distance += distanceNm(positions.at(i - 1), positions.at(i));
  return distance;
}

MapProcedureLegs procedure(int id, int transition = -1)
{
  const Queries *queries = QueryManager::instance()->getQueriesGui();
  const map::MapAirport eddm = queries->getAirportQueryNav()->getAirportByIdent(QStringLiteral("EDDM"));
  const MapProcedureLegs *legs = transition == -1 ? queries->getProcedureQuery()->getProcedureLegs(eddm, id) :
                                 queries->getProcedureQuery()->getTransitionLegs(eddm, transition);
  return legs != nullptr ? *legs : MapProcedureLegs();
}

} // namespace

// ==============================================================================================
class RouteFlightTest :
  public QObject
{
  Q_OBJECT

private:
  Ui::MainWindow *ui = nullptr;

  static bool loadRoute(const QString& text, int procedureId = -1, int transition = -1)
  {
    routeController()->newFlightplan();
    routeController()->loadFlightplanRouteStrCmdOrDataExchange(text);
    if(procedureId != -1)
      routeController()->routeAddProcedure(procedure(procedureId, transition), true);
    setCruise(static_cast<int>(CRUISE));
    return route().size() >= text.count(QLatin1Char(' ')) + 1;
  }

  static void setCruise(int feet)
  {
    NavApp::getMainUi()->spinBoxRouteAlt->setValue(feet);
    routeController()->route.setCruiseAltitudeFt(feet);
    routeController()->aircraftPerformanceChanged();
  }

  static void move(const Pos& pos, double course)
  {
    routeController()->route.updateActiveLegAndPos(map::PosCourse(pos, static_cast<float>(course)));
  }

  /* Type and name of active leg */
  static QString active()
  {
    const RouteLeg *leg = route().getActiveLeg();
    if(leg == nullptr)
      return QStringLiteral("none");
    return (leg->getProcedureLeg().isMissed() ? QStringLiteral("missed ") : QString()) %
           (leg->getProcedureLeg().isHold() ? QStringLiteral("hold ") : QString()) % leg->getIdent();
  }

  static int indexOf(const QString& ident, bool last = false)
  {
    int index = -1;
    for(int i = 0; i < route().size(); i++)
    {
      if(route().value(i).getIdent() == ident && (index == -1 || last))
        index = i;
    }
    return index;
  }

  struct Distances
  {
    float start = -1.f, destination = -1.f, next = -1.f, cross = -1.f, projection = -1.f;
  };

  static Distances distances()
  {
    Distances d;
    route().getRouteDistances(&d.start, &d.destination, &d.next, &d.cross, &d.projection);
    return d;
  }

  static FuelTimeResult fuelTime(double toDestination, double toNext, int leg)
  {
    FuelTimeResult result;
    route().getAltitudeLegs().calculateFuelAndTimeTo(result, static_cast<float>(toDestination), static_cast<float>(toNext),
                                                     *NavApp::getAircraftPerfController()->perf, 60.f, 10.f, 100.f, leg);
    return result;
  }

private slots:
  void initTestCase()
  {
    ui = NavApp::getMainUi();
    mapWidget()->model()->setWorkOffline(true);
    ui->actionMapShowWindDisabled->trigger();
    ui->actionInfoApproachShowMissedAppr->setChecked(true);
    mapWidget()->updateMapObjectsShown();

    // Climb 500 feet per NM, descent 300 feet per NM. Fuel in lbs.
    atools::fs::perf::AircraftPerf *perf = NavApp::getAircraftPerfController()->perf;
    perf->resetToDefault(QString());
    perf->setClimbVertSpeed(1000.f);
    perf->setClimbSpeed(120.f);
    perf->setClimbFuelFlow(30.f);
    perf->setCruiseSpeed(200.f);
    perf->setCruiseFuelFlow(20.f);
    perf->setDescentVertSpeed(500.f);
    perf->setDescentSpeed(100.f);
    perf->setDescentFuelFlow(10.f);
    perf->setAlternateSpeed(150.f);
    perf->setAlternateFuelFlow(25.f);
  }

  // ---------------------------------------------------------------------
  /* Fly an approach with transition and missed approach */
  void approachSequence()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM", 110, 110));
    const double approach = lineLength({MCFAA, MFAFA, EDDM09});

    move(WAYDD.interpolate(MIAFA, 0.5f), initialCourse(WAYDD, MIAFA));
    QCOMPARE(active(), QStringLiteral("MIAFA"));
    Distances d = distances();
    COMPARE_NEAR(d.next, distanceNm(WAYDD.interpolate(MIAFA, 0.5f), MIAFA), 0.1);
    COMPARE_NEAR(d.destination, d.next + distanceNm(MIAFA, MCFAA) + approach, 0.2);

    move(MIAFA.interpolate(MCFAA, 0.5f), initialCourse(MIAFA, MCFAA));
    QCOMPARE(active(), QStringLiteral("MCFAA"));
    COMPARE_NEAR(distances().destination, distanceNm(MIAFA, MCFAA) / 2. + approach, 0.2);

    // Two legs with same end. Point is not a separate step.
    move(MCFAA.interpolate(MFAFA, 0.5f), 90.);
    QCOMPARE(active(), QStringLiteral("MFAFA"));
    move(MFAFA.interpolate(EDDM09, 0.5f), 90.);
    QCOMPARE(active(), QStringLiteral("RW09"));
    d = distances();
    COMPARE_NEAR(d.destination, distanceNm(MFAFA, EDDM09) / 2., 0.1);
    COMPARE_NEAR(d.start + d.destination, route().getTotalDistance(), 0.1);
    COMPARE_NEAR(d.projection, d.start, 0.1);
    QVERIFY(!route().isActiveMissed());

    // Climbs two NM or less, then direct to fix. Distance contains legs of missed approach.
    move(endPoint(EDDM09, 0.8, 90.), 90.);
    QVERIFY2(route().isActiveMissed(), qPrintable(active()));
    move(endPoint(EDDM09, 6., 90.), 90.);
    QCOMPARE(active(), QStringLiteral("missed MISAA"));
    d = distances();
    const double toFix = distanceNm(endPoint(EDDM09, 6., 90.), MISAA);
    COMPARE_NEAR(d.next, toFix, 0.1);
    COMPARE_NEAR(d.destination, toFix, 0.3);
    QVERIFY(!(d.projection < map::INVALID_DISTANCE_VALUE)); // Not shown in elevation profile

    // Fuel and time from the aircraft: 100 kts and 60 lbs per hour
    const FuelTimeResult result = fuelTime(toFix, toFix, route().getActiveLegIndex());
    COMPARE_NEAR(result.timeToDest, toFix / 100., 0.001);
    COMPARE_NEAR(result.fuelLbsToDest, toFix / 100. * 60., 0.01);
    COMPARE_NEAR(result.timeToNext, toFix / 100., 0.001);

    // Last hold
    move(MISAA, 90.);
    QCOMPARE(active(), QStringLiteral("missed hold MISAA"));
    move(endPoint(MISAA, 2., 90.), 270.);
    QCOMPARE(active(), QStringLiteral("missed hold MISAA"));
  }

  /* Missed approach is not used if hidden on map */
  void hiddenMissed()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM", 110));
    ui->actionInfoApproachShowMissedAppr->setChecked(false);
    mapWidget()->updateMapObjectsShown();
    move(MFAFA.interpolate(EDDM09, 0.5f), 90.);
    const QString before = active();
    move(endPoint(EDDM09, 0.8, 90.), 90.);
    const QString after = active();
    ui->actionInfoApproachShowMissedAppr->setChecked(true);
    mapWidget()->updateMapObjectsShown();
    QCOMPARE(before, QStringLiteral("RW09"));
    QCOMPARE(after, QStringLiteral("RW09"));
  }

  /* Leg after hold is active after leaving it on course */
  void hold()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM", 110, 111));
    const double course = initialCourse(MIAFA, MCFAA);
    move(MSTCC.interpolate(MIAFA, 0.5f), 90.);
    QCOMPARE(active(), QStringLiteral("MIAFA"));
    move(endPoint(MIAFA, 0.3, 270.), 90.);
    QCOMPARE(active(), QStringLiteral("hold MIAFA"));

    // Around in the hold. Right turns are on the south west side.
    const Pos side = endPoint(MIAFA, 1.5, course + 90.);
    move(side, course + 180.);
    QCOMPARE(active(), QStringLiteral("hold MIAFA"));
    move(endPoint(side, 4., course + 180.), course + 180.);
    QCOMPARE(active(), QStringLiteral("hold MIAFA"));
    move(endPoint(MIAFA, 2., course + 180.), course);
    QCOMPARE(active(), QStringLiteral("hold MIAFA"));
    move(endPoint(MIAFA, 0.5, course), course);
    QCOMPARE(active(), QStringLiteral("hold MIAFA"));
    move(endPoint(MIAFA, 1., course), course);
    QCOMPARE(active(), QStringLiteral("MCFAA"));
  }

  /* Distance is measured along the arc */
  void arc()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM", 213));
    const Pos start = endPoint(LVO, 5., 0.);
    move(endPoint(start, 1., 270.), 90.);
    const int index = indexOf(QStringLiteral("ARCBB"));
    QVERIFY(index > 0);
    routeController()->route.setActiveLeg(index);
    for(double radius : {6., 4.})
    {
      move(endPoint(LVO, radius, 45.), 135.);
      QCOMPARE(active(), QStringLiteral("ARCBB"));
      const Distances d = distances();
      COMPARE_NEAR(std::abs(d.cross), 1., 0.1);
      COMPARE_NEAR(d.next, 5. * PI / 4., 0.15);
    }
    // Side is the same all the way. Outside of clockwise arc is on the left as in a straight leg.
    int outsideWrong = 0, insideWrong = 0, total = 0;
    for(double angle = 10.; angle <= 80.; angle += 0.5)
    {
      move(endPoint(LVO, 6., angle), angle + 90.);
      outsideWrong += distances().cross >= 0.f;
      move(endPoint(LVO, 4., angle), angle + 90.);
      insideWrong += distances().cross <= 0.f;
      total++;
    }
    QCOMPARE(active(), QStringLiteral("ARCBB"));
    routeController()->route.setActiveLeg(1);
    move(endPoint(EDDF.interpolate(WAYDD, 0.5f), 1., initialCourse(EDDF, WAYDD) - 90.), initialCourse(EDDF, WAYDD));
    QVERIFY(distances().cross < 0.f);
    print(QStringLiteral("Wrong side outside %1 and inside %2 of %3").arg(outsideWrong).arg(insideWrong).arg(total));
    QCOMPARE(insideWrong, 0);
    KNOWN_BUG("Cross track distance has wrong side near points of an arc");
    QCOMPARE(outsideWrong, 0);
  }

  // ---------------------------------------------------------------------
  void alternate()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    const map::MapAirport eddn = QueryManager::instance()->getQueriesGui()->getAirportQuerySim()->
                                 getAirportByIdent(QStringLiteral("EDDN"));
    routeController()->routeAddAlternate(eddn);
    QCOMPARE(route().size(), 4);
    const double total = lineLength({EDDF, WAYDD, EDDM});
    COMPARE_NEAR(route().getTotalDistance(), total, 0.2);

    // Does not switch to alternate
    move(WAYDD.interpolate(EDDM, 0.9f), initialCourse(WAYDD, EDDM));
    move(WAYDD.interpolate(EDDM, 0.9f), initialCourse(WAYDD, EDDM));
    QCOMPARE(active(), QStringLiteral("EDDM"));
    move(EDDM.interpolate(EDDN, 0.05f), initialCourse(EDDM, EDDN));
    QCOMPARE(active(), QStringLiteral("EDDM"));
    QVERIFY(!route().isActiveAlternate());

    // Select it
    routeController()->activateLegManually(3);
    const Pos middle = EDDM.interpolate(EDDN, 0.5f);
    move(middle, initialCourse(EDDM, EDDN));
    QCOMPARE(active(), QStringLiteral("EDDN"));
    QVERIFY(route().isActiveAlternate());
    const Distances d = distances();
    const double remaining = distanceNm(middle, EDDN);
    COMPARE_NEAR(d.next, remaining, 0.1);
    COMPARE_NEAR(d.destination, remaining, 0.1);
    const FuelTimeResult result = fuelTime(remaining, remaining, 3);
    COMPARE_NEAR(result.timeToDest, remaining / 150., 0.005);
    COMPARE_NEAR(result.fuelLbsToDest, remaining / 150. * 25., 0.1);
  }

  /* Plan has one airport only */
  void singleAirport()
  {
    routeController()->newFlightplan();
    routeController()->routeSetDeparture(QueryManager::instance()->getQueriesGui()->getAirportQuerySim()->
                                         getAirportByIdent(QStringLiteral("EDDF")));
    QCOMPARE(route().size(), 1);
    const Pos pos = endPoint(EDDF, 20., 45.);
    move(pos, 0.);
    const Distances d = distances();
    COMPARE_NEAR(d.destination, 20., 0.1);
    COMPARE_NEAR(d.next, 20., 0.1);
    move(endPoint(EDDF, 120., 45.), 0.);
    QCOMPARE(active(), QStringLiteral("none"));
  }

  /* Leaving the plan and returning to another leg */
  void nearestLeg()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    move(endPoint(EDDF, 120., 0.), 0.);
    QCOMPARE(active(), QStringLiteral("none"));
    move(WAYDD.interpolate(EDDM, 0.5f), 0.);
    QCOMPARE(active(), QStringLiteral("EDDM"));
    // Never goes back to a passed leg
    move(WAYBB.interpolate(WAYDD, 0.5f), 120.);
    QCOMPARE(active(), QStringLiteral("EDDM"));
    // Before start and after end
    routeController()->route.setActiveLeg(1);
    move(endPoint(EDDF, 5., initialCourse(EDDF, WAYBB) + 180.), 120.);
    QCOMPARE(active(), QStringLiteral("WAYBB"));
    COMPARE_NEAR(distances().projection, -5., 0.2);
    routeController()->route.setActiveLeg(3);
    move(endPoint(EDDM, 5., initialCourse(EDDM, WAYDD) + 180.), 120.);
    COMPARE_NEAR(distances().projection, lineLength({EDDF, WAYBB, WAYDD, EDDM}) + 5., 0.3);
  }

  // ---------------------------------------------------------------------
  /* Climb with 500 and descent with 300 feet per NM */
  void altitudes()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    const Route& plan = route();
    const double total = lineLength({EDDF, WAYBB, WAYDD, EDDM});
    const double toc = (CRUISE - EDDF_ALTITUDE) / 500., tod = (CRUISE - EDDM_ALTITUDE) / 300.;
    COMPARE_NEAR(plan.getTopOfClimbDistance(), toc, 0.1);
    COMPARE_NEAR(plan.getTopOfDescentDistance(), total - tod, 0.2);
    const auto altitude = [&plan](double fromStart) -> double {
                            return plan.getAltitudeForDistance(plan.getTotalDistance() - static_cast<float>(fromStart));
                          };
    COMPARE_NEAR(altitude(5.), EDDF_ALTITUDE + 2500., 5.);
    COMPARE_NEAR(altitude(toc + 5.), CRUISE, 1.);
    COMPARE_NEAR(altitude(total - 10.), EDDM_ALTITUDE + 3000., 60.);
    COMPARE_NEAR(plan.getVerticalAngleAtDistance(10.f), -std::atan(300. * 0.3048 / 1852.) / RAD, 0.02);
    COMPARE_NEAR(plan.getVerticalAngleAtDistance(static_cast<float>(total - 5.)), std::atan(500. * 0.3048 / 1852.) / RAD, 0.02);

    // During climb, ten NM from departure
    const FuelTimeResult result = fuelTime(plan.getTotalDistance() - 10., distanceNm(EDDF, WAYBB) - 10., 1);
    const double tocHours = (toc - 10.) / 120., cruiseHours = (total - toc - tod) / 200., descentHours = tod / 100.;
    COMPARE_NEAR(result.timeToToc, tocHours, 0.003);
    COMPARE_NEAR(result.fuelLbsToToc, tocHours * 30., 0.1);
    COMPARE_NEAR(result.timeToTod, tocHours + cruiseHours, 0.003);
    COMPARE_NEAR(result.fuelLbsToTod, tocHours * 30. + cruiseHours * 20., 0.1);
    COMPARE_NEAR(result.timeToDest, tocHours + cruiseHours + descentHours, 0.003);
    COMPARE_NEAR(result.fuelLbsToDest, tocHours * 30. + cruiseHours * 20. + descentHours * 10., 0.1);
    const double next = distanceNm(EDDF, WAYBB);
    COMPARE_NEAR(result.timeToNext, tocHours + (next - toc) / 200., 0.003);
    COMPARE_NEAR(result.fuelLbsToNext, tocHours * 30. + (next - toc) / 200. * 20., 0.1);
    QVERIFY(!result.estimatedFuel && !result.estimatedTime);
  }

  /* Position exactly at a waypoint */
  void altitudeAtWaypoint()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    const RouteAltitude& legs = route().getAltitudeLegs();
    // Exact departure
    COMPARE_NEAR(route().getAltitudeForDistance(route().getTotalDistance()), EDDF_ALTITUDE, 1.);
    // Same value which is used in the comparison
    QCOMPARE(legs.value(1).geometry.constFirst().x(), 0.);
  }

  /* Vertical path of three degrees in approach */
  void verticalPath()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM", 160));
    const double last = distanceNm(MFAFA, EDDM09), middle = distanceNm(MCFAA, MFAFA);
    const double faf = 1537. + last * PATH;
    bool required = false;
    COMPARE_NEAR(route().getVerticalAngleAtDistance(4.f, &required), -3., 0.001);
    QVERIFY(required);
    COMPARE_NEAR(route().getAltitudeForDistance(4.f), 1537. + 4. * PATH, 15.);
    COMPARE_NEAR(route().getAltitudeForDistance(static_cast<float>(last + middle / 2.)), faf + middle / 2. * 300., 15.);
    COMPARE_NEAR(route().getTotalDistance() - route().getTopOfDescentDistance(), last + (CRUISE - faf) / 300., 0.3);
    route().getVerticalAngleAtDistance(static_cast<float>(last + middle / 2.), &required);
    QVERIFY(!required);
    QVERIFY2(route().getAltitudeLegs().getErrorStrings().isEmpty(),
             qPrintable(route().getAltitudeLegs().getErrorStrings().join(QLatin1Char(' '))));
  }

  /* Restrictions in STAR and approach are kept */
  void restrictions()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM", 100, 100));
    routeController()->routeAddProcedure(procedure(110, 110), true);
    setCruise(20000);
    QStringList errors = route().getAltitudeLegs().getErrorStrings();
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char(' '))));
    const auto altitude = [](const QString& ident) -> double {
                            return route().getAltitudeLegs().value(indexOf(ident, true)).getWaypointAltitude();
                          };
    QVERIFY2(altitude("MSTBB") >= 7000. && altitude("MSTBB") <= 9000., qPrintable(num(altitude("MSTBB"))));
    QVERIFY2(altitude("MSTCC") >= 6000., qPrintable(num(altitude("MSTCC"))));
    COMPARE_NEAR(altitude("MFAFA"), 3000., 1.);
    // At or above 4000. Not more than 300 feet per NM from final approach fix - steps are flattened by program.
    QVERIFY(altitude("MCFAA") >= 4000. && altitude("MCFAA") <= 3000. + distanceNm(MCFAA, MFAFA) * 300. + 30.);
    for(int i = 1; i < route().size(); i++)
    {
      const RouteAltitudeLeg& leg = route().getAltitudeLegs().value(i);
      if(!leg.isMissed() && !leg.isAlternate() && i > route().getAltitudeLegs().getTopOfDescentLegIndex())
        QVERIFY(leg.getWaypointAltitude() <= route().getAltitudeLegs().value(i - 1).getWaypointAltitude() + 0.5f);
    }

    // Cruise altitude is too low for approach
    setCruise(3500);
    errors = route().getAltitudeLegs().getErrorStrings();
    print(errors.join(QStringLiteral(" / ")));
    QVERIFY(errors.join(QLatin1Char(' ')).contains(QStringLiteral("MCFAA")));
    QVERIFY(errors.join(QLatin1Char(' ')).contains(QStringLiteral("violates altitude restriction")));
    // Values of aircraft are used without valid profile
    const FuelTimeResult result = fuelTime(50., 20., 1);
    QVERIFY(result.estimatedFuel && result.estimatedTime);
    COMPARE_NEAR(result.timeToDest, 0.5, 0.001);
    COMPARE_NEAR(result.fuelLbsToDest, 30., 0.01);
    COMPARE_NEAR(result.fuelGalToNext, 2., 0.01);
  }

  /* Departure has to cross a fix above the cruise altitude */
  void departureRestriction()
  {
    QVERIFY(loadRoute("EDDM WAYDD EDDF", 121));
    const int index = indexOf(QStringLiteral("MCFAA"));
    QVERIFY(index > 0);
    setCruise(20000);
    COMPARE_NEAR(route().getAltitudeLegs().value(index).getWaypointAltitude(), 12000., 1.);
    QVERIFY(route().getAltitudeLegs().getErrorStrings().isEmpty());

    setCruise(10000);
    const QStringList errors = route().getAltitudeLegs().getErrorStrings();
    const float altitude = route().getAltitudeLegs().value(index).getWaypointAltitude();
    print(QStringLiteral("Altitude %1 climb %2 descent %3 errors %4").arg(altitude).arg(route().getTopOfClimbDistance()).
          arg(route().getTopOfDescentDistance()).arg(errors.join(QStringLiteral(" / "))));
    QVERIFY2(altitude <= 10000.f, qPrintable(num(altitude)));
    // No valid profile and message
    QVERIFY(!(route().getTopOfClimbDistance() < map::INVALID_DISTANCE_VALUE));
    QVERIFY(errors.join(QLatin1Char(' ')).contains(QStringLiteral("Cruise altitude violates one or more procedure altitude restrictions")));
  }

  void planErrors()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    setCruise(60000);
    print(route().getAltitudeLegs().getErrorStrings().join(QStringLiteral(" / ")));
    QVERIFY(route().getAltitudeLegs().getErrorStrings().join(QLatin1Char(' ')).contains(QStringLiteral("Cannot calculate top of climb")));
    QVERIFY(!(route().getTopOfClimbDistance() < map::INVALID_DISTANCE_VALUE));
    setCruise(static_cast<int>(CRUISE));
    QVERIFY(route().getAltitudeLegs().getErrorStrings().isEmpty());
  }
};

QObject *createRouteFlightTest()
{
  static RouteFlightTest test;
  return &test;
}

#include "routeflighttest.moc"
