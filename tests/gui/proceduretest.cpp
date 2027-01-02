/*****************************************************************************
* Tests geometry, drawing and texts of departure, arrival and approach procedures as well as adding them to the flight plan.
*
* Procedures are created by testdata.py for the scenario "procedures". Expected positions are calculated here.
*****************************************************************************/

#include "testhelp.h"

#include "common/htmlinfobuilder.h"
#include "common/mapcolors.h"
#include "common/mapresult.h"
#include "common/proctypes.h"
#include <marble/MarbleModel.h>

#include "gui/mainwindow.h"
#include "gui/runwaytable.h"
#include "query/airportquery.h"
#include "query/procedurequery.h"
#include "query/querymanager.h"
#include "route/customproceduredialog.h"
#include "route/runwayselectiondialog.h"
#include "ui_customproceduredialog.h"
#include "ui_mainwindow.h"
#include "ui_runwayselectiondialog.h"
#include "util/htmlbuilder.h"

#include <QUndoStack>

using namespace testhelp;
using atools::geo::Pos;
using proc::MapProcedureLeg;
using proc::MapProcedureLegs;

namespace {

/* As in testdata.py */
const Pos LEGAA(11.f, 48.f), LEGBB(11.3f, 48.f), LEGDD(11.3f, 48.4f), LVO(11.f, 48.05f);
const Pos ARCAA = endPoint(LVO, 5., 0.), ARCBB = endPoint(LVO, 5., 90.);
const Pos MSTTT(10.4f, 48.9f), MSTAA(10.8f, 48.7f), MSTBB(11.f, 48.6f), MSTCC(11.1f, 48.5f);
const Pos MIAFA(11.2f, 48.5f), MCFAA(11.4f, 48.35f), MFAFA(11.55f, 48.35f), MISAA(12.1f, 48.35f);
const Pos EDDM(11.79f, 48.35f), EDDM09(11.77f, 48.35f), EDDM27(11.81f, 48.35f);
const float EDDM_ALTITUDE = 1486.f;

QueryManager *queryManager()
{
  return QueryManager::instance();
}

ProcedureQuery *procedureQuery()
{
  return queryManager()->getQueriesGui()->getProcedureQuery();
}

map::MapAirport airport(const QString& ident)
{
  return queryManager()->getQueriesGui()->getAirportQuerySim()->getAirportByIdent(ident);
}

/* Procedure by number. A copy. */
MapProcedureLegs procedure(int id, int transition = -1)
{
  const map::MapAirport eddm = queryManager()->getQueriesGui()->getAirportQueryNav()->getAirportByIdent(QStringLiteral("EDDM"));
  const MapProcedureLegs *legs = transition == -1 ? procedureQuery()->getProcedureLegs(eddm, id) :
                                 procedureQuery()->getTransitionLegs(eddm, transition);
  return legs != nullptr ? *legs : MapProcedureLegs();
}

/* Type and fix of all legs */
QString legText(const MapProcedureLegs& legs)
{
  static const QHash<proc::ProcedureLegType, QString> SHORT({
    {proc::ARC_TO_FIX, "AF"}, {proc::COURSE_TO_ALTITUDE, "CA"}, {proc::COURSE_TO_FIX, "CF"}, {proc::DIRECT_TO_FIX, "DF"},
    {proc::FROM_FIX_TO_MANUAL_TERMINATION, "FM"}, {proc::HOLD_TO_MANUAL_TERMINATION, "HM"}, {proc::INITIAL_FIX, "IF"},
    {proc::TRACK_TO_FIX, "TF"}, {proc::DIRECT_TO_RUNWAY, "runway"}, {proc::CIRCLE_TO_LAND, "circle"}, {proc::STRAIGHT_IN, "straight"},
    {proc::START_OF_PROCEDURE, "start"}, {proc::VECTORS, "vectors"}, {proc::CUSTOM_APP_START, "appstart"},
    {proc::CUSTOM_APP_RUNWAY, "apprunway"}, {proc::CUSTOM_DEP_END, "depend"}, {proc::CUSTOM_DEP_RUNWAY, "deprunway"}});

  QStringList result;
  for(int i = 0; i < legs.size(); i++)
  {
    const MapProcedureLeg& leg = legs.at(i);
    QString text = SHORT.value(leg.type, QString::number(leg.type));
    if(leg.isMissed())
      text.prepend(QStringLiteral("missed "));
    if(leg.isAnyTransition())
      text.prepend(QStringLiteral("trans "));
    result.append(leg.fixIdent.isEmpty() ? text : text % QLatin1Char(' ') % leg.fixIdent);
  }
  return result.join(QStringLiteral(", "));
}

/* Idents of all plan legs. Missed approach in parentheses. */
QString routeText()
{
  QStringList result;
  for(int i = 0; i < route().size(); i++)
  {
    const RouteLeg& leg = route().value(i);
    result.append(leg.isAnyProcedure() && leg.getProcedureLeg().isMissed() ? QStringLiteral("(%1)").arg(leg.getIdent()) : leg.getIdent());
  }
  return result.join(QLatin1Char(' '));
}

/* Selects row having the runway name and returns names of all runways */
QStringList selectRunway(QTableWidget *table, const QString& name)
{
  static const QRegularExpression RUNWAY(QStringLiteral("^\\d\\d$"));
  QStringList names;
  for(int row = 0; row < table->rowCount(); row++)
  {
    for(int column = 0; column < table->columnCount(); column++)
    {
      const QString text = table->item(row, column) != nullptr ? table->item(row, column)->text().trimmed() : QString();
      if(RUNWAY.match(text).hasMatch())
      {
        names.append(text);
        if(text == name)
          table->selectRow(row);
        break;
      }
    }
  }
  return names;
}

/* Shows also if distances are lost between legs */
double lineLength(const QList<Pos>& positions)
{
  double distance = 0.;
  for(int i = 1; i < positions.size(); i++)
    distance += distanceNm(positions.at(i - 1), positions.at(i));
  return distance;
}

} // namespace

// ==============================================================================================
class ProcedureTest :
  public QObject
{
  Q_OBJECT

private:
  Ui::MainWindow *ui = nullptr;
  bool answered = false;

  static bool loadRoute(const QString& text)
  {
    routeController()->loadFlightplanRouteStrCmdOrDataExchange(text);
    return routeText() == text;
  }

  /* Draws procedure without and with highlight and returns number of changed pixels at each position */
  static QList<int> drawnPixels(const MapProcedureLegs& legs, const Pos& center, float distanceKm, const QList<Pos>& positions, int radius)
  {
    mapWidget()->changeProcedureHighlight(MapProcedureLegs());
    showMap(center, distanceKm);
    const QImage before = mapImage();
    mapWidget()->changeProcedureHighlight(legs);
    QCoreApplication::processEvents();
    const QImage after = mapImage();
    QList<int> result;
    for(const Pos& pos : positions)
      result.append(changedPixels(before, after, pos, radius));
    mapWidget()->changeProcedureHighlight(MapProcedureLegs());
    return result;
  }

private slots:
  void initTestCase()
  {
    ui = NavApp::getMainUi();
    routeController()->newFlightplan();
    QVERIFY(airport("EDDM").isValid());
    // Background has to be always the same to compare images
    mapWidget()->model()->setWorkOffline(true);
  }

  void init()
  {
    dialogAnswer = nullptr;
    answered = false;
    routeController()->newFlightplan();
    shownDialogTexts.clear();
  }

  void cleanup()
  {
    dialogAnswer = nullptr;
  }

  // ---------------------------------------------------------------------
  void legTypes_data()
  {
    QTest::addColumn<int>("id");
    QTest::addColumn<Pos>("end"); // End of leg
    QTest::addColumn<double>("distance"); // -1 if not tested
    QTest::addColumn<double>("course"); // True course at start or -1

    const double direct = distanceNm(LEGAA, LEGBB), east = initialCourse(LEGAA, LEGBB);
    // Point of line to the east where the VOR LVO is five NM away: Right triangle
    const double north = distanceNm(LEGAA, LVO), dme = std::sqrt(25. - north * north);
    // Intercept with 45 degrees
    const double side = distanceNm(LEGAA, LEGBB);
    const double intercepted = side * std::sqrt(2.) + distanceNm(LEGBB, LEGDD) - side;
    const double pi = 3.14159265;

    int id = 200;
    QTest::newRow("TF") << id++ << LEGBB << direct << east;
    QTest::newRow("DF") << id++ << LEGBB << direct << east;
    QTest::newRow("CF") << id++ << LEGBB << direct << east;
    QTest::newRow("CF intercept") << id++ << LEGDD << intercepted << -1.;
    QTest::newRow("FA") << id++ << endPoint(LEGAA, 2., 90.) << 2. << 90.;
    QTest::newRow("CA") << id++ << endPoint(LEGAA, 2., 45.) << 2. << 45.;
    QTest::newRow("VA") << id++ << endPoint(LEGAA, 2., 45.) << 2. << 45.;
    QTest::newRow("FC") << id++ << endPoint(LEGAA, 8., 45.) << 8. << 45.;
    QTest::newRow("FD") << id++ << endPoint(LEGAA, dme, 90.) << dme << 90.;
    QTest::newRow("CD") << id++ << endPoint(LEGAA, dme, 90.) << dme << 90.;
    QTest::newRow("VD") << id++ << endPoint(LEGAA, dme, 90.) << dme << 90.;
    QTest::newRow("CR") << id++ << endPoint(LEGAA, north, 90.) << north << 90.;
    QTest::newRow("VR") << id++ << endPoint(LEGAA, north, 90.) << north << 90.;
    QTest::newRow("AF right") << id++ << ARCBB << 5. * pi / 2. << -1.;
    QTest::newRow("AF left") << id++ << ARCBB << 5. * pi * 1.5 << -1.;
    QTest::newRow("RF right") << id++ << ARCBB << 5. * pi / 2. << -1.;
    QTest::newRow("PI left") << id++ << endPoint(LEGAA, 6.5 + 1.5, 45.) << 8. << 45.;
    QTest::newRow("PI right") << id++ << endPoint(LEGAA, 6.5 + 1.5, 135.) << 8. << 135.;
    QTest::newRow("HM") << id++ << LEGAA << 0. << 90.;
    QTest::newRow("HA") << id++ << LEGAA << 0. << 90.;
    QTest::newRow("HF") << id++ << LEGAA << 0. << 90.;
    QTest::newRow("FM") << id++ << endPoint(LEGAA, 3., 90.) << 3. << 90.;
    QTest::newRow("VM") << id++ << endPoint(LEGAA, 3., 90.) << 3. << 90.;
  }

  void legTypes()
  {
    QFETCH(int, id);
    QFETCH(Pos, end);
    QFETCH(double, distance);
    QFETCH(double, course);

    const MapProcedureLegs legs = procedure(id);
    QCOMPARE(legs.size(), 2);
    QVERIFY(!legs.hasError && !legs.hasHardError);
    const MapProcedureLeg& leg = legs.at(1);
    COMPARE_POS(leg.line.getPos2(), end, 0.1);
    COMPARE_NEAR(leg.calculatedDistance, distance, 0.1);
    COMPARE_NEAR(legs.procedureDistance, distance, 0.1);
    if(course >= 0.)
      COMPARE_NEAR(courseDiff(leg.calculatedTrueCourse, course), 0., 1.);
  }

  void interceptLeg()
  {
    // Course to the east until meeting leg to the north
    const MapProcedureLegs legs = procedure(250);
    QCOMPARE(legs.size(), 3);
    COMPARE_POS(legs.at(1).line.getPos1(), LEGAA, 0.1);
    COMPARE_POS(legs.at(1).line.getPos2(), LEGBB, 0.1);
    COMPARE_POS(legs.at(2).line.getPos1(), LEGBB, 0.1);
    COMPARE_POS(legs.at(2).line.getPos2(), LEGDD, 0.1);
    COMPARE_NEAR(legs.procedureDistance, lineLength({LEGAA, LEGBB, LEGDD}), 0.2);
  }

  // ---------------------------------------------------------------------
  void legsOfProcedures_data()
  {
    QTest::addColumn<int>("id");
    QTest::addColumn<int>("transition");
    QTest::addColumn<QString>("legs");

    const QString ils("IF MCFAA, CF MFAFA, CF RW09, missed CA, missed DF MISAA, missed HM MISAA");
    QTest::newRow("STAR") << 100 << -1 << "IF MSTAA, TF MSTBB, TF MSTCC";
    QTest::newRow("STAR transition") << 100 << 100 << "trans IF MSTTT, trans TF MSTAA, IF MSTAA, TF MSTBB, TF MSTCC";
    QTest::newRow("ILS") << 110 << -1 << ils;
    QTest::newRow("ILS transition") << 110 << 110 << "trans IF MIAFA, trans TF MCFAA, " + ils;
    QTest::newRow("SID") << 120 << -1 << "runway RW27, CA, CF MCFAA";
    QTest::newRow("Vectors to approach") << 130 << 130 << "trans IF MIAFA, trans FM, vectors, " + ils;
    QTest::newRow("Vectors in missed approach") << 150 << -1 << "IF MCFAA, CF MFAFA, CF RW09, missed CA, missed vectors, missed IF MISAA";
    QTest::newRow("Transition without initial fix") << 130 << 131 << "trans start MSTCC, trans CF MSTCC, trans TF MCFAA, " + ils;
    QTest::newRow("STAR transition without initial fix") << 140 << 140 <<
      "trans start MSTTT, trans CF MSTTT, trans TF MSTAA, IF MSTAA, TF MSTBB, TF MSTCC";
  }

  void legsOfProcedures()
  {
    QFETCH(int, id);
    QFETCH(int, transition);
    QFETCH(QString, legs);
    const QByteArray tag(QTest::currentDataTag());
    if(tag == "Vectors to approach")
      KNOWN_BUG("Vectors are inserted at the wrong position if there is a transition");
    if(tag == "Vectors in missed approach")
      KNOWN_BUG("Vectors in missed approach are part of the approach");
    if(tag == "STAR transition without initial fix")
      KNOWN_BUG("Start is inserted after the STAR transition");
    QCOMPARE(legText(procedure(id, transition)), legs);
  }

  void distances()
  {
    const MapProcedureLegs star = procedure(100, 100);
    COMPARE_NEAR(star.transitionDistance, lineLength({MSTTT, MSTAA}), 0.1);
    COMPARE_NEAR(star.procedureDistance, lineLength({MSTAA, MSTBB, MSTCC}), 0.1);

    const MapProcedureLegs ils = procedure(110, 110);
    COMPARE_NEAR(ils.transitionDistance, lineLength({MIAFA, MCFAA}), 0.1);
    COMPARE_NEAR(ils.procedureDistance, lineLength({MCFAA, EDDM09}), 0.1);
    // Climb is always two NM
    COMPARE_NEAR(ils.missedDistance, lineLength({EDDM09, MISAA}), 0.2);
    QCOMPARE(ils.runwayEnd.name, QStringLiteral("09"));
  }

  void restrictions()
  {
    const auto alt = [](float feet) -> QString {
                       return num(feet) % QStringLiteral(" ft");
                     };
    const auto text = [](const MapProcedureLeg& leg) -> QString {
                        return plain(proc::altRestrictionText(leg.altRestriction));
                      };
    const MapProcedureLegs star = procedure(100), ils = procedure(110);
    QCOMPARE(text(star.at(0)), QString());
    QCOMPARE(text(star.at(1)), QStringLiteral("At or above %1 and at or below %2").arg(alt(7000.f), alt(9000.f)));
    QCOMPARE(text(star.at(2)), QStringLiteral("At or above %1").arg(alt(6000.f)));
    QCOMPARE(plain(proc::speedRestrictionText(star.at(2).speedRestriction)), QStringLiteral("Below 210 kts"));
    QCOMPARE(text(ils.at(1)), QStringLiteral("At %1").arg(alt(3000.f)));
  }

  /* All variants of altitude and speed restrictions in all lengths */
  void restrictionTexts()
  {
    using proc::MapAltRestriction;
    using proc::MapSpeedRestriction;
    const QString a5(num(5000.) + " ft"), a7(num(7000.) + " ft");
    const QList<std::tuple<MapAltRestriction::Descriptor, QString, QString, QString> > altitudes({
      {MapAltRestriction::NO_ALT_RESTR, "", "", ""},
      {MapAltRestriction::AT, "At " + a7, "7000", "7000ft"},
      {MapAltRestriction::AT_OR_ABOVE, "At or above " + a7, "A 7000", "A7000ft"},
      {MapAltRestriction::AT_OR_BELOW, "At or below " + a7, "B 7000", "B7000ft"},
      {MapAltRestriction::BETWEEN, "At or above " + a5 + " and at or below " + a7, "A 5000, B 7000", "A5000B7000ft"},
      {MapAltRestriction::ILS_AT, "ILS GS " + a7, "GS 7000", "GS7000ft"},
      {MapAltRestriction::ILS_AT_OR_ABOVE, "ILS GS " + a7, "GS 7000", "GS7000ft"}});
    static const QRegularExpression SEPARATOR(QStringLiteral("(?<=\\d)[ ,.](?=\\d{3})")); // Depends on system language
    for(const auto& [descriptor, normal, brief, narrow] : altitudes)
    {
      MapAltRestriction restriction;
      restriction.descriptor = descriptor;
      restriction.alt1 = 7000.f;
      restriction.alt2 = 5000.f;
      QCOMPARE(plain(proc::altRestrictionText(restriction)), normal);
      QCOMPARE(plain(proc::altRestrictionTextShort(restriction)).remove(SEPARATOR), brief);
      QCOMPARE(plain(proc::altRestrictionTextNarrow(restriction)).remove(SEPARATOR), narrow);
    }
    const QList<std::tuple<MapSpeedRestriction::Descriptor, QString, QString, QString> > speeds({
      {MapSpeedRestriction::NO_SPD_RESTR, "", "", ""}, {MapSpeedRestriction::AT, "At 210 kts", "210", "210kts"},
      {MapSpeedRestriction::MIN, "Above 210 kts", "A 210", "A210kts"}, {MapSpeedRestriction::MAX, "Below 210 kts", "B 210", "B210kts"}});
    for(const auto& [descriptor, normal, brief, narrow] : speeds)
    {
      MapSpeedRestriction restriction;
      restriction.descriptor = descriptor;
      restriction.speed = 210.f;
      QCOMPARE(plain(proc::speedRestrictionText(restriction)), normal);
      QCOMPARE(plain(proc::speedRestrictionTextShort(restriction)), brief);
      QCOMPARE(plain(proc::speedRestrictionTextNarrow(restriction)), narrow);
    }
  }

  /* Names of procedures, distances, remarks and related navaids */
  void procedureTexts()
  {
    const MapProcedureLegs star = procedure(100, 100), all = procedure(101), ils = procedure(110, 110), sid = procedure(120);
    const auto text = [](const MapProcedureLegs& legs, proc::MapProcedureTypes type, bool narrow, bool runway) -> QString {
                        return proc::procedureLegsText(legs, type, narrow, runway, false, false).simplified();
                      };
    QCOMPARE(text(star, proc::PROCEDURE_STAR_TRANSITION, false, true), QStringLiteral("STAR MSTA1A.MSTTT runway 09"));
    QCOMPARE(text(star, proc::PROCEDURE_STAR, true, true), QStringLiteral("STAR MSTA1A 09"));
    QCOMPARE(text(all, proc::PROCEDURE_STAR, false, true), QStringLiteral("STAR MSTA2A all runways"));
    QCOMPARE(text(sid, proc::PROCEDURE_SID, false, true), QStringLiteral("SID MSID1D runway 27"));
    QCOMPARE(text(ils, proc::PROCEDURE_APPROACH, false, false), QStringLiteral("Approach ILS-Z MFAFA"));
    QCOMPARE(text(ils, proc::PROCEDURE_TRANSITION, false, true), QStringLiteral("Approach ILS-Z MFAFA via MIAFA runway 09"));
    QCOMPARE(text(ils, proc::PROCEDURE_MISSED, false, true), QStringLiteral("Missed ILS-Z MFAFA runway 09"));
    QCOMPARE(proc::procedureLegsText(ils, proc::PROCEDURE_TRANSITION, false, false, false, true), QStringLiteral("Transition MIAFA"));
    QCOMPARE(proc::procedureTextFirstAndLastFix(star, proc::PROCEDURE_STAR_TRANSITION), QStringList({"MSTTT", "MSTCC"}));
    QCOMPARE(proc::procedureTextFirstAndLastFix(star, proc::PROCEDURE_STAR), QStringList({"MSTAA", "MSTCC"}));
    QCOMPARE(proc::procedureTextFirstAndLastFix(ils, proc::PROCEDURE_APPROACH), QStringList({"MCFAA", "RW09"}));

    // Leg to runway has vertical path. Hold has time and no calculated course.
    const MapProcedureLeg& final = ils.at(4), & hold = ils.at(7);
    QCOMPARE(final.fixIdent, QStringLiteral("RW09"));
    QVERIFY2(plain(proc::restrictionText(final).join(QLatin1Char(','))).endsWith(QStringLiteral("-3°")),
             qPrintable(proc::restrictionText(final).join(QLatin1Char(','))));
    QCOMPARE(proc::procedureLegCourse(final), QStringLiteral("90"));
    QCOMPARE(plain(proc::procedureLegDistance(final)), num(distanceNm(MFAFA, EDDM09), 1));
    QVERIFY(proc::procedureLegDistance(hold).endsWith(QStringLiteral("1 min")));
    QVERIFY(proc::procedureLegRemark(hold).contains(QStringLiteral("Turn right")));

    // Arc around VOR LVO: Frequency, distance and radial
    const MapProcedureLeg arc = procedure(213).at(1);
    QCOMPARE(plain(proc::procedureLegRecommended(arc).join(QStringLiteral(", "))),
             QStringLiteral("LVO, %1 MHz, %2 NM, R090").arg(num(113.5, 2), num(5., 1)));
  }

  // ---------------------------------------------------------------------
  /* Map shows lines of legs where they are expected */
  void drawing_data()
  {
    QTest::addColumn<int>("id");
    QTest::addColumn<QList<Pos> >("drawn");
    QTest::addColumn<QList<Pos> >("empty");

    const Pos middle = LEGAA.interpolate(LEGBB, 0.5f);
    const Pos northEast = endPoint(LVO, 5., 45.), southWest = endPoint(LVO, 5., 225.);
    QTest::newRow("TF") << 200 << QList<Pos>({middle}) << QList<Pos>({northEast, southWest});
    QTest::newRow("CF intercept") << 203 << QList<Pos>({endPoint(LEGAA, 6., 45.), LEGBB.interpolate(LEGDD, 0.8f)})
                                  << QList<Pos>({middle, southWest, LEGBB.interpolate(LEGDD, 0.2f)});
    QTest::newRow("FC") << 207 << QList<Pos>({endPoint(LEGAA, 4., 45.)}) << QList<Pos>({middle, southWest});
    QTest::newRow("FD") << 208 << QList<Pos>({endPoint(LEGAA, 2., 90.)}) << QList<Pos>({endPoint(LEGAA, 8., 90.), southWest});
    QTest::newRow("AF right") << 213 << QList<Pos>({northEast}) << QList<Pos>({southWest, endPoint(LVO, 5., 315.)});
    QTest::newRow("AF left") << 214 << QList<Pos>({southWest, endPoint(LVO, 5., 315.)}) << QList<Pos>({northEast});
    QTest::newRow("RF right") << 215 << QList<Pos>({northEast}) << QList<Pos>({southWest});
    QTest::newRow("PI left") << 216 << QList<Pos>({endPoint(LEGAA, 4., 45.)}) << QList<Pos>({endPoint(LEGAA, 5., 135.)});
    QTest::newRow("PI right") << 217 << QList<Pos>({endPoint(LEGAA, 4., 135.)}) << QList<Pos>({endPoint(LEGAA, 5., 45.)});
    // Hold inbound to the east: Right turns are south of the fix and left turns are north. Length 3.5 and 6 NM.
    const Pos south = endPoint(LEGAA, 1.7, 180.), north = endPoint(LEGAA, 1.7, 0.);
    QTest::newRow("HM right") << 218 << QList<Pos>({endPoint(LEGAA, 2.5, 270.), endPoint(south, 3., 270.)})
                              << QList<Pos>({endPoint(north, 4., 270.), endPoint(LEGAA, 7., 270.), endPoint(LEGAA, 6., 90.)});
    QTest::newRow("HA left") << 219 << QList<Pos>({endPoint(LEGAA, 5., 270.)})
                             << QList<Pos>({endPoint(south, 5., 270.), endPoint(LEGAA, 10., 270.), endPoint(LEGAA, 6., 90.)});
    QTest::newRow("FM") << 221 << QList<Pos>({endPoint(LEGAA, 1.5, 90.)}) << QList<Pos>({endPoint(LEGAA, 7., 90.), southWest});
  }

  void drawing()
  {
    QFETCH(int, id);
    QFETCH(QList<Pos>, drawn);
    QFETCH(QList<Pos>, empty);
    const QList<int> pixels = drawnPixels(procedure(id), Pos(11.1f, 48.1f), 40.f, drawn + empty, 5);
    mapWidget()->changeProcedureHighlight(procedure(id));
    QCoreApplication::processEvents();
    mapImage().save(qEnvironmentVariable("GUITEST_OUT") % QStringLiteral("/leg%1.png").arg(id));
    mapWidget()->changeProcedureHighlight(MapProcedureLegs());
    for(int i = 0; i < pixels.size(); i++)
    {
      if(i < drawn.size())
        QVERIFY2(pixels.at(i) > 5, qPrintable(QStringLiteral("Nothing drawn at position %1").arg(i)));
      else
        QVERIFY2(pixels.at(i) == 0, qPrintable(QStringLiteral("Drawn at position %1, %2 pixels").arg(i).arg(pixels.at(i))));
    }
  }

  // ---------------------------------------------------------------------
  void addToPlan()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    QUndoStack *undo = routeController()->undoStack;
    const int undoIndex = undo->index();

    // Arrival with transition
    routeController()->routeAddProcedure(procedure(100, 100), true);
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYBB WAYDD MSTTT MSTAA MSTAA MSTBB MSTCC EDDM"));
    routeController()->routeAddProcedure(procedure(110, 110), true);
    const QString withApproach("EDDF WAYBB WAYDD MSTTT MSTAA MSTAA MSTBB MSTCC MIAFA MCFAA MFAFA RW09 (CA) (MISAA) (MISAA) EDDM");
    print(routeText());
    QVERIFY(route().hasAnyStarProcedure() && route().hasAnyApproachProcedure() && route().hasTransitionProcedure());

    // Distance is calculated without missed approach
    const Pos eddf(8.57f, 50.03f);
    const double distance = lineLength({eddf, Pos(9.3f, 49.8f), Pos(9.9f, 49.6f), MSTTT, MSTAA, MSTBB, MSTCC, MIAFA, MCFAA, EDDM09});
    COMPARE_NEAR(route().getTotalDistance(), distance, 0.5);

    // All steps back and forth
    undo->undo();
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYBB WAYDD MSTTT MSTAA MSTAA MSTBB MSTCC EDDM"));
    undo->undo();
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYBB WAYDD EDDM"));
    QCOMPARE(undo->index(), undoIndex);
    undo->redo();
    undo->redo();
    COMPARE_NEAR(route().getTotalDistance(), distance, 0.5);

    // Approach with other name and without transition replaces the current one
    routeController()->routeAddProcedure(procedure(130), true);
    QVERIFY(!route().hasTransitionProcedure());
    QCOMPARE(route().getApproachLegs().procedureFixIdent, QStringLiteral("VECTA"));
    QCOMPARE(route().getStarLegs().procedureFixIdent, QStringLiteral("MSTA1A"));
  }

  /* Departure and destination are set if procedure is added to an empty plan */
  void addToEmptyPlan()
  {
    routeController()->routeAddProcedure(procedure(110), true);
    QCOMPARE(route().getDestinationAirportLeg().getIdent(), QStringLiteral("EDDM"));
    routeController()->newFlightplan();
    routeController()->routeAddProcedure(procedure(120), true);
    QCOMPARE(route().getDepartureAirportLeg().getIdent(), QStringLiteral("EDDM"));
    QCOMPARE(route().getSidRunwayName(), QStringLiteral("27"));
  }

  void saveAndLoad()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    routeController()->routeAddProcedure(procedure(100, 100), true);
    routeController()->routeAddProcedure(procedure(110, 110), true);
    const QString before = routeText();
    const float distance = route().getTotalDistance();

    QTemporaryDir dir;
    const QString filename = dir.filePath(QStringLiteral("test.lnmpln"));
    QVERIFY(routeController()->saveFlightplanLnmAs(filename));
    routeController()->newFlightplan();
    QVERIFY(route().isEmpty());
    routeController()->loadFlightplan(filename, true, true);
    QCOMPARE(routeText(), before);
    COMPARE_NEAR(route().getTotalDistance(), distance, 0.01);
    QCOMPARE(route().getStarLegs().transitionFixIdent, QStringLiteral("MSTTT"));
    QCOMPARE(route().getApproachLegs().transitionFixIdent, QStringLiteral("MIAFA"));
  }

  /* Procedure for all runways needs a selection */
  void runwaySelection()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    QStringList runways;
    dialogAnswer = [this, &runways](QDialog *dialog) -> bool {
                     RunwaySelectionDialog *selection = qobject_cast<RunwaySelectionDialog *>(dialog);
                     if(selection == nullptr)
                       return false;
                     answered = true;
                     QTableWidget *table = selection->findChild<QTableWidget *>();
                     runways = selectRunway(table, QStringLiteral("27"));
                     selection->accept();
                     return true;
                   };
    routeController()->routeAddProcedure(procedure(101), true);
    QVERIFY(answered);
    QCOMPARE(runways.size(), 2);
    QCOMPARE(route().getStarRunwayName(), QStringLiteral("27"));

    // Selected runway is replaced by the one of the approach without asking
    answered = false;
    routeController()->routeAddProcedure(procedure(110), true);
    QCOMPARE(route().getStarRunwayName(), QStringLiteral("09"));
    QVERIFY(!answered);
  }

  // ---------------------------------------------------------------------
  void customApproach()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    QString angleText, slopeText;
    dialogAnswer = [&, this](QDialog *dialog) -> bool {
                     CustomProcedureDialog *custom = qobject_cast<CustomProcedureDialog *>(dialog);
                     if(custom == nullptr)
                       return false;
                     answered = true;
                     QTableWidget *table = custom->ui->tableWidgetCustomProcRunway;
                     selectRunway(table, QStringLiteral("27"));
                     custom->ui->doubleSpinBoxCustomProcDist->setValue(8.);
                     custom->ui->spinBoxCustomProcAlt->setValue(2500);
                     custom->ui->spinBoxCustomProcAngle->setValue(10);
                     angleText = custom->ui->labelCustomProcAngle->text();
                     slopeText = custom->ui->labelCustomProcSlope->text();
                     custom->ui->buttonBoxCustomProc->button(QDialogButtonBox::Ok)->click();
                     return true;
                   };
    routeController()->showCustomApproach(airport("EDDM"));
    QVERIFY(answered);

    // Course 270 for runway and offset 10
    QVERIFY2(angleText.contains(QStringLiteral("280")), qPrintable(angleText));
    const double slope = std::atan2(2500. * 0.3048, 8. * 1852.) / RAD;
    QVERIFY2(slopeText.contains(num(slope, 1)), qPrintable(slopeText));

    QVERIFY(route().hasCustomApproach());
    const MapProcedureLegs& legs = route().getApproachLegs();
    QCOMPARE(legText(legs), QStringLiteral("appstart RW27+8, apprunway RW27"));
    COMPARE_POS(legs.at(0).fixPos, endPoint(EDDM27, 8., 100.), 0.1);
    COMPARE_POS(legs.at(1).fixPos, EDDM27, 0.05);
    COMPARE_NEAR(legs.at(0).altRestriction.alt1, EDDM_ALTITUDE + 2500., 10.);
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYDD RW27+8 RW27 EDDM"));

    // Kept when saving
    QTemporaryDir dir;
    const QString filename = dir.filePath(QStringLiteral("test.lnmpln"));
    QVERIFY(routeController()->saveFlightplanLnmAs(filename));
    routeController()->newFlightplan();
    routeController()->loadFlightplan(filename, true, true);
    QVERIFY(route().hasCustomApproach());
    COMPARE_POS(route().getApproachLegs().at(0).fixPos, endPoint(EDDM27, 8., 100.), 0.1);

    // Selecting the airport removes the approach
    answered = false;
    dialogAnswer = [this](QDialog *dialog) -> bool {
                     CustomProcedureDialog *custom = qobject_cast<CustomProcedureDialog *>(dialog);
                     if(custom == nullptr)
                       return false;
                     answered = true;
                     custom->ui->tableWidgetCustomProcRunway->selectRow(0);
                     custom->ui->buttonBoxCustomProc->button(QDialogButtonBox::Ok)->click();
                     return true;
                   };
    routeController()->showCustomApproach(airport("EDDM"));
    QVERIFY(answered);
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYDD EDDM"));
  }

  void customDeparture()
  {
    QVERIFY(loadRoute("EDDM WAYDD EDDF"));
    dialogAnswer = [this](QDialog *dialog) -> bool {
                     CustomProcedureDialog *custom = qobject_cast<CustomProcedureDialog *>(dialog);
                     if(custom == nullptr)
                       return false;
                     answered = true;
                     QTableWidget *table = custom->ui->tableWidgetCustomProcRunway;
                     selectRunway(table, QStringLiteral("27"));
                     custom->ui->doubleSpinBoxCustomProcDist->setValue(5.);
                     custom->ui->buttonBoxCustomProc->button(QDialogButtonBox::Ok)->click();
                     return true;
                   };
    routeController()->showCustomDeparture(airport("EDDM"), map::MapParking(), map::MapHelipad(), map::MapRunwayEnd());
    QVERIFY(answered);
    QVERIFY(route().hasCustomDeparture());
    const MapProcedureLegs& legs = route().getSidLegs();
    QCOMPARE(legText(legs), QStringLiteral("deprunway RW27, depend RW27+5"));
    // Distance counts from takeoff position at the east end
    COMPARE_POS(legs.at(1).fixPos, endPoint(EDDM27, 5., 270.), 0.1);
    QCOMPARE(routeText(), QStringLiteral("EDDM RW27 RW27+5 WAYDD EDDF"));
  }

  /* Vectors after a missed approach do not make the flight plan longer */
  void missedVectors()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    routeController()->routeAddProcedure(procedure(150), true);
    const double distance = lineLength({Pos(8.57f, 50.03f), Pos(9.9f, 49.6f), MCFAA, EDDM09});
    KNOWN_BUG("Vectors in missed approach are part of the approach");
    QVERIFY2(std::abs(route().getTotalDistance() - distance) < 0.5,
             qPrintable(QStringLiteral("%1 instead of %2").arg(route().getTotalDistance()).arg(distance)));
  }

  void departureInPlan()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    const map::MapAirport eddf = queryManager()->getQueriesGui()->getAirportQueryNav()->getAirportByIdent(QStringLiteral("EDDF"));
    const MapProcedureLegs *legs = procedureQuery()->getTransitionLegs(eddf, 1);
    QVERIFY(legs != nullptr);
    routeController()->routeAddProcedure(*legs, true);
    QCOMPARE(routeText(), QStringLiteral("EDDF RW09 ONEAA TWOAA TWOAA ENDAA WAYDD EDDM"));
    // From airport to takeoff position at the west end of the runway
    const Pos start(8.55f, 50.03f), end(9.f, 50.03f);
    COMPARE_NEAR(route().getTotalDistance(), lineLength({Pos(8.57f, 50.03f), start, end, Pos(9.9f, 49.6f), EDDM}), 0.5);

    const MapProcedureLegs sid = procedure(120);
    // Climbs 600 ft per NM from runway end to altitude
    COMPARE_POS(sid.at(1).line.getPos2(), endPoint(EDDM09, (2087. - EDDM_ALTITUDE) / 600., 270.), 0.15);
    COMPARE_NEAR(sid.procedureDistance, lineLength({EDDM27, MCFAA}), 0.2);
  }

  // ---------------------------------------------------------------------
  void convertToWaypoints()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    routeController()->routeAddProcedure(procedure(100, 100), true);
    const float distance = route().getTotalDistance();
    routeController()->convertProcedureInternal(proc::PROCEDURE_STAR_ALL);
    QVERIFY(!route().hasAnyProcedure());
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYDD MSTTT MSTAA MSTBB MSTCC EDDM"));
    COMPARE_NEAR(route().getTotalDistance(), distance, 0.1);
    routeController()->undoStack->undo();
    QVERIFY(route().hasAnyStarProcedure());
  }

  /* Removing one leg of a procedure removes all */
  void removeFromPlan()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    routeController()->routeAddProcedure(procedure(100, 100), true);
    routeController()->routeAddProcedure(procedure(110, 110), true);
    routeController()->deleteSelectedLegs({route().size() - 2}, false, true);
    QVERIFY(!route().hasAnyApproachProcedure());
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYDD MSTTT MSTAA MSTAA MSTBB MSTCC EDDM"));
    // Transition only
    routeController()->deleteSelectedLegs({2}, false, true);
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYDD MSTAA MSTBB MSTCC EDDM"));
    routeController()->deleteSelectedLegs({3}, false, true);
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYDD EDDM"));
  }

  /* Map shows the procedures of the plan and missed approach only if enabled */
  void drawPlan()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    routeController()->routeAddProcedure(procedure(100, 100), true);
    routeController()->routeAddProcedure(procedure(110, 110), true);

    const auto image = [](const Pos& center, float distanceKm, bool plan, bool missed) -> QImage {
                         Ui::MainWindow *mainUi = NavApp::getMainUi();
                         mainUi->actionMapShowRoute->setChecked(plan);
                         mainUi->actionInfoApproachShowMissedAppr->setChecked(missed);
                         mapWidget()->updateMapObjectsShown();
                         showMap(center, distanceKm);
                         return mapImage();
                       };
    const Pos center(11.5f, 48.4f);
    const QImage empty = image(center, 90.f, false, true), plan = image(center, 90.f, true, true);
    plan.save(qEnvironmentVariable("GUITEST_OUT") % QStringLiteral("/plan.png"));
    for(const Pos& pos : {MIAFA.interpolate(MCFAA, 0.5f), MCFAA.interpolate(MFAFA, 0.5f), MFAFA.interpolate(EDDM09, 0.4f)})
      QVERIFY(changedPixels(empty, plan, pos, 5) > 5);

    // Hold inbound to the west with right turns is east of the fix
    const QImage hidden = image(MISAA, 20.f, true, false), shown = image(MISAA, 20.f, true, true);
    shown.save(qEnvironmentVariable("GUITEST_OUT") % QStringLiteral("/missed.png"));
    QVERIFY(changedPixels(hidden, shown, endPoint(MISAA, 2.5, 90.), 5) > 5);
    QVERIFY(changedPixels(hidden, shown, endPoint(endPoint(MISAA, 1.7, 0.), 2.5, 90.), 8) > 5);
    QCOMPARE(changedPixels(hidden, shown, endPoint(endPoint(MISAA, 1.7, 180.), 2.5, 90.), 5), 0);
    QVERIFY(changedPixels(hidden, shown, endPoint(MISAA, 3., 270.), 5) > 5);
  }

  void information()
  {
    QVERIFY(loadRoute("EDDF WAYDD EDDM"));
    routeController()->routeAddProcedure(procedure(100, 100), true);
    routeController()->routeAddProcedure(procedure(110, 110), true);
    const HtmlInfoBuilder builder(QueryManager::instance()->getQueriesGui(), true /* info */, false /* print */, false /* web */, true /* verbose */);
    QStringList texts;
    for(int i = 0; i < route().size(); i++)
    {
      if(route().value(i).isAnyProcedure())
      {
        const MapProcedureLeg& leg = route().value(i).getProcedureLeg();
        atools::util::HtmlBuilder html(mapcolors::webTableBackgroundColor, mapcolors::webTableAltBackgroundColor);
        const MapProcedureLegs& legs = leg.isAnyStar() ? route().getStarLegs() : route().getApproachLegs();
        builder.procedurePointText(map::MapProcedurePoint(legs, legs.indexForLeg(leg), i, false, false), html, &route());
        texts.append(plain(html.getHtml()));
        print(texts.constLast());
      }
    }
    QCOMPARE(texts.size(), 13);
    const auto check = [&texts](int index, const QStringList& parts) -> QString {
                         for(const QString& part : parts)
                         {
                           if(!texts.at(index).contains(part))
                             return QStringLiteral("\"%1\" not found in \"%2\"").arg(part, texts.at(index));
                         }
                         return QString();
                       };
    const QString nm(QStringLiteral(" NM")), ft(QStringLiteral(" ft"));
    // Calculated course is the one of the great circle
    QCOMPARE(check(1, {"STAR MSTA1A.MSTTT runway 09", "Fix: MSTAA", "Track to fix", "Distance: " + num(distanceNm(MSTTT, MSTAA), 1) + nm}),
             QString());
    QCOMPARE(check(3, {"Fix: MSTBB", "Distance: " + num(distanceNm(MSTAA, MSTBB), 1) + nm,
                       "At or above " + num(7000) + ft + " and at or below " + num(9000) + ft}), QString());
    QCOMPARE(check(4, {"Fix: MSTCC", "Below 210 kts", "At or above " + num(6000) + ft}), QString());
    QCOMPARE(check(5, {"Approach ILS-Z MFAFA via MIAFA runway 09", "Fix: MIAFA"}), QString());
    QCOMPARE(check(9, {"Approach ILS-Z MFAFA runway 09", "Fix: RW09", "Course: 90°M", "Distance: " + num(distanceNm(MFAFA, EDDM09), 1) + nm}),
             QString());
    QCOMPARE(check(12, {"Missed ILS-Z MFAFA", "Fix: MISAA", "Course: 270°M", "Time: 1 min", "Turn: Right", "At " + num(5000) + ft}),
             QString());
  }
};

QObject *createProcedureTest()
{
  static ProcedureTest test;
  return &test;
}

#include "proceduretest.moc"
