/*****************************************************************************
* Tests a flight without simulator: A small server on the local computer sends the aircraft like Little Navconnect does.
*
* Uses the scenery library which is created by run_guitest.py for the scenario "flight".
*****************************************************************************/

#include "testhelp.h"

#include "app/navapp.h"
#include "geo/aircrafttrail.h"
#include "common/htmlinfobuilder.h"
#include "common/htmlinfobuilderflags.h"
#include "common/maptypes.h"
#include "common/textpointer.h"
#include "connect/connectclient.h"
#include "connect/connectdialog.h"
#include "fs/perf/aircraftperf.h"
#include "fs/sc/simconnectdata.h"
#include "fs/sc/simconnectreply.h"
#include "fs/userdata/logdatamanager.h"
#include "gui/mainwindow.h"
#include "info/infocontroller.h"
#include "logbook/logdatacontroller.h"
#include "mapgui/mapscreenindex.h"
#include "options/optiondata.h"
#include "perf/aircraftperfcontroller.h"
#include "profile/profilewidget.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "ui_connectdialog.h"
#include "ui_mainwindow.h"
#include "util/htmlbuilder.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <marble/MarbleModel.h>

using namespace testhelp;
using atools::geo::Pos;
using atools::fs::sc::SimConnectAircraft;
using atools::fs::sc::SimConnectData;
using atools::fs::sc::SimConnectReply;
using atools::fs::sc::SimConnectUserAircraft;
using atools::sql::SqlQuery;

namespace {

const Pos EDDF(8.57f, 50.03f), WAYBB(9.3f, 49.8f), WAYDD(9.9f, 49.6f), EDDM(11.79f, 48.35f);
const float EDDF_ALTITUDE = 364.f, EDDM_ALTITUDE = 1486.f, CRUISE = 10000.f;

Pos withAltitude(const Pos& pos, float feet)
{
  return Pos(pos.getLonX(), pos.getLatY(), feet);
}

/* Point between two others */
Pos between(const Pos& pos1, const Pos& pos2, double fraction)
{
  return endPoint(pos1, distanceNm(pos1, pos2) * fraction, initialCourse(pos1, pos2));
}

/* Hours as in the program: "1 h 20 m" */
QString timeText(double hours)
{
  const int minutes = static_cast<int>(std::lround(hours * 60.));
  return QStringLiteral("%1 h %2 m").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

// ==============================================================================================
class FlightTest :
  public QObject
{
  Q_OBJECT

private:
  Ui::MainWindow *ui = nullptr;
  ConnectClient *client = nullptr;
  QTcpServer server;
  QTcpSocket *connection = nullptr; // Side of simulator
  quint32 packetId = 0;
  int received = 0;
  QDateTime simTime = QDateTime(QDate(2026, 6, 15), QTime(10, 0), QTimeZone::UTC);
  QList<int> replies;
  float fuelLbs = 600.f;
  QList<SimConnectAircraft> traffic;

  void setPerformance()
  {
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
    perf->setUsableFuel(200.f);
    ui->actionMapShowWindDisabled->trigger();
    ui->spinBoxRouteAlt->setValue(static_cast<int>(CRUISE));
    routeController()->route.setCruiseAltitudeFt(CRUISE);
    routeController()->aircraftPerformanceChanged();
  }

  SimConnectData packet(const Pos& pos, float track, float speed, float verticalSpeed, bool ground)
  {
    SimConnectData data;
    data.packetId = ++packetId;
    data.packetTs = QDateTime::currentDateTimeUtc();
    SimConnectUserAircraft& aircraft = data.userAircraft;
    aircraft.position = pos;
    aircraft.headingTrueDeg = aircraft.headingMagDeg = aircraft.trackTrueDeg = aircraft.trackMagDeg = track;
    aircraft.groundSpeedKts = speed;
    aircraft.trueAirspeedKts = speed;
    aircraft.indicatedSpeedKts = speed * 0.8f;
    aircraft.verticalSpeedFeetPerMin = verticalSpeed;
    aircraft.indicatedAltitudeFt = pos.getAltitude();
    aircraft.altitudeAutopilotFt = CRUISE;
    aircraft.groundAltitudeFt = 500.f;
    aircraft.altitudeAboveGroundFt = ground ? 0.f : pos.getAltitude() - 500.f;
    aircraft.airplaneTitle = QStringLiteral("Test aircraft");
    aircraft.airplaneType = QStringLiteral("Testplane");
    aircraft.airplaneModel = QStringLiteral("BE58");
    aircraft.airplaneReg = QStringLiteral("D-TEST");
    aircraft.airplaneFlightnumber = QStringLiteral("T42");
    aircraft.category = atools::fs::sc::AIRPLANE;
    aircraft.engineType = atools::fs::sc::PISTON;
    aircraft.numberOfEngines = 2;
    aircraft.airplaneEmptyWeightLbs = 4000.f;
    aircraft.airplaneTotalWeightLbs = 5000.f;
    aircraft.airplaneMaxGrossWeightLbs = 5500.f;
    aircraft.fuelTotalWeightLbs = fuelLbs;
    aircraft.fuelTotalQuantityGallons = fuelLbs / 6.f; // Avgas
    aircraft.fuelFlowPPH = 120.f;
    aircraft.fuelFlowGPH = 20.f;
    aircraft.seaLevelPressureMbar = 1013.25f;
    aircraft.ambientTemperatureCelsius = 5.f;
    aircraft.totalAirTemperatureCelsius = 7.f;
    aircraft.ambientVisibilityMeter = 10000.f;
    aircraft.windDirectionDegT = 270.f;
    aircraft.windSpeedKts = 20.f;
    aircraft.localDateTime = simTime.toLocalTime();
    aircraft.zuluDateTime = simTime;
    aircraft.flags = atools::fs::sc::IS_USER | atools::fs::sc::SIM_MSFS_2024;
    if(ground)
      aircraft.flags |= atools::fs::sc::ON_GROUND;
    data.aiAircraft = traffic;
    return data;
  }

  /* Sends to program and waits until it was used. Program ignores updates if they are too fast. */
  void send(SimConnectData data)
  {
    const int before = received;
    QTest::qWait(560);
    data.write(connection);
    connection->flush();
    QTRY_VERIFY2(received > before, "Aircraft not received");
    QTest::qWait(20);
  }

  void fly(const Pos& pos, double track, float speed = 150.f, float verticalSpeed = 0.f, bool ground = false)
  {
    send(packet(pos, static_cast<float>(track), speed, verticalSpeed, ground));
  }

  bool loadRoute(const QString& text)
  {
    routeController()->loadFlightplanRouteStrCmdOrDataExchange(text);
    setPerformance();
    return route().size() == text.count(QLatin1Char(' ')) + 1;
  }

  QString activeIdent() const
  {
    const RouteLeg *leg = route().getActiveLeg();
    return leg != nullptr ? leg->getIdent() : QString();
  }

  /* Text of tab "Progress" */
  QString progress()
  {
    NavApp::getMainWindow()->infoController->updateAircraftProgressText();
    return ui->textBrowserAircraftProgressInfo->toPlainText().replace(QChar::Nbsp, QLatin1Char(' ')).
           replace(QChar(0x202f), QLatin1Char(' ')).simplified();
  }

  /* Text with all options. Several are not shown by default. */
  QString allProgress()
  {
    atools::util::HtmlBuilder html(true, false);
    html.setIdBits(QBitArray(200, true));
    NavApp::getMainWindow()->infoController->infoBuilder->aircraftProgressText(NavApp::getUserAircraft(), html, &route());
    return plain(html.getHtml());
  }

  QString checkText(const QString& text, const QStringList& parts) const
  {
    for(const QString& part : parts)
    {
      if(!text.contains(part))
        return QStringLiteral("\"%1\" not found in \"%2\"").arg(part, text);
    }
    return QString();
  }

private slots:
  void initTestCase()
  {
    ui = NavApp::getMainUi();
    client = NavApp::getConnectClient();
    mapWidget()->model()->setWorkOffline(true);
    ui->dockWidgetAircraft->show();
    ui->dockWidgetAircraft->raise();
    connect(client, &ConnectClient::dataPacketReceived, this, [this](const SimConnectData&) {
      received++;
    });

    // Only reachable from this computer
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    connect(&server, &QTcpServer::newConnection, this, [this]() {
      connection = server.nextPendingConnection();
      connect(connection, &QTcpSocket::readyRead, this, [this]() {
        while(connection->bytesAvailable() > 0)
        {
          SimConnectReply reply;
          if(!reply.read(connection))
            break;
          replies.append(reply.getPacketId());
        }
      });
    });
    routeController()->newFlightplan();
  }

  void init()
  {
    traffic.clear();
    shownDialogTexts.clear();
    shownErrorTexts.clear();
  }

  void cleanupTestCase()
  {
    if(client->isConnected())
      client->disconnectClicked();
  }

  // ---------------------------------------------------------------------
  void connectToServer()
  {
    Ui::ConnectDialog *dialog = client->connectDialog->ui;
    dialog->tabWidgetConnect->setCurrentWidget(dialog->tabConnectRemote);
    dialog->comboBoxConnectHostname->setCurrentText(QStringLiteral("127.0.0.1"));
    dialog->spinBoxConnectPort->setValue(server.serverPort());
    QVERIFY(!NavApp::isConnected());
    client->connectToggle(true);
    QTRY_VERIFY(connection != nullptr);
    QTRY_VERIFY(NavApp::isConnectedActive());
    QVERIFY(NavApp::isNetworkConnect());

    // At parking position
    fly(withAltitude(EDDF, EDDF_ALTITUDE), 0., 0.f, 0.f, true);
    QVERIFY(NavApp::isUserAircraftValid());
    COMPARE_POS(NavApp::getUserAircraftPos(), EDDF, 0.01);
    // Program confirms each packet to get the next one
    QTRY_VERIFY(replies.contains(static_cast<int>(packetId)));
    const QString text = progress();
    print(text);
    // Airport is added to empty plan if aircraft is parked there
    QCOMPARE(route().size(), 1);
    QCOMPARE(route().getDepartureAirportLeg().getIdent(), QStringLiteral("EDDF"));
    QVERIFY(text.contains(QStringLiteral("No Active Flight Plan Leg")));
  }

  // ---------------------------------------------------------------------
  void activeLeg()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    QCOMPARE(activeIdent(), QString());
    const QList<Pos> plan({EDDF, WAYBB, WAYDD, EDDM});
    const QStringList idents({"EDDF", "WAYBB", "WAYDD", "EDDM"});
    for(int leg = 1; leg < plan.size(); leg++)
    {
      for(double fraction : {0.2, 0.8})
      {
        const Pos pos = withAltitude(between(plan.at(leg - 1), plan.at(leg), fraction), CRUISE);
        fly(pos, initialCourse(pos, plan.at(leg)));
        QCOMPARE(activeIdent(), idents.at(leg));

        // Distance is sum of remaining legs
        double toDestination = distanceNm(pos, plan.at(leg));
        for(int i = leg + 1; i < plan.size(); i++)
          toDestination += distanceNm(plan.at(i - 1), plan.at(i));
        double total = 0.;
        for(int i = 1; i < plan.size(); i++)
          total += distanceNm(plan.at(i - 1), plan.at(i));

        float fromStart = -1.f, toDest = -1.f, next = -1.f, crossTrack = -1.f;
        QVERIFY(route().getRouteDistances(&fromStart, &toDest, &next, &crossTrack));
        COMPARE_NEAR(next, distanceNm(pos, plan.at(leg)), 0.1);
        COMPARE_NEAR(toDest, toDestination, 0.2);
        COMPARE_NEAR(fromStart, total - toDestination, 0.2);
        COMPARE_NEAR(crossTrack, 0., 0.05);
      }
    }
  }

  void crossTrackAndTooFar()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    const double course = initialCourse(EDDF, WAYBB);
    const Pos middle = between(EDDF, WAYBB, 0.5);
    // Three NM on the left side: Fly right to correct
    fly(withAltitude(endPoint(middle, 3., course - 90.), CRUISE), course);
    float crossTrack = 0.f;
    QVERIFY(route().getRouteDistances(nullptr, nullptr, nullptr, &crossTrack));
    COMPARE_NEAR(std::abs(crossTrack), 3., 0.05);
    const QString left = progress().section(QStringLiteral("Cross Track Distance:"), 1).trimmed().left(12);
    fly(withAltitude(endPoint(middle, 3., course + 90.), CRUISE), course);
    const QString right = progress().section(QStringLiteral("Cross Track Distance:"), 1).trimmed().left(12);
    print(left % QStringLiteral(" / ") % right);
    QVERIFY2(left.startsWith(num(3., 1) + " NM " + TextPointer::getPointerRight()), qPrintable(left));
    QVERIFY2(right.startsWith(num(3., 1) + " NM " + TextPointer::getPointerLeft()), qPrintable(right));

    // More than 100 NM away
    fly(withAltitude(endPoint(middle, 150., 270.), CRUISE), 90.);
    QCOMPARE(activeIdent(), QString());
    QVERIFY(progress().contains(QStringLiteral("Too far from flight plan")));
  }

  /* Distance, time, fuel and altitude calculated from performance */
  void progressText()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    const Pos pos = withAltitude(between(WAYBB, WAYDD, 0.5), CRUISE);
    fly(pos, initialCourse(pos, WAYDD));
    QCOMPARE(activeIdent(), QStringLiteral("WAYDD"));
    const QString text = progress();
    print(text);

    const double toNext = distanceNm(pos, WAYDD), toDestination = toNext + distanceNm(WAYDD, EDDM);
    const double descentHours = (CRUISE - EDDM_ALTITUDE) / 500. / 60., descentNm = descentHours * 100.;
    // Default performance uses lbs for fuel
    const double todHours = (toDestination - descentNm) / 200., todLbs = todHours * 20.;
    const double hours = todHours + descentHours, usedLbs = todLbs + descentHours * 10.;
    const QString destination = text.section("Destination - EDDM", 1).section("Top of Climb", 0, 0);
    const QString arrival = QLocale().toString(simTime.addSecs(std::lround(hours * 3600.)).time(), QLocale::ShortFormat);
    QCOMPARE(checkText(destination, {num(toDestination) + " NM, " + timeText(hours) + ", " + arrival}), QString());
    const auto fuel = [](double lbs) -> QString {
                        return num(lbs) + " lbs, " + num(lbs / 6.) + " gal";
                      };
    QCOMPARE(checkText(destination, {fuel(fuelLbs - usedLbs)}), QString());
    QVERIFY(allProgress().contains(QStringLiteral("Top of Climb (passed)")));

    const QString tod = text.section("Top of Descent", 1).section("Next Waypoint", 0, 0);
    QCOMPARE(checkText(tod, {num(toDestination - descentNm) + " NM, " + timeText(todHours), fuel(fuelLbs - todLbs),
                             "To Destination: " + num(descentNm) + " NM"}), QString());

    const QString next = text.section("Next Waypoint", 1).section("Aircraft", 0, 0);
    QCOMPARE(checkText(next, {"to WAYDD", num(toNext, 1) + " NM, " + timeText(toNext / 200.),
                              fuel(fuelLbs - toNext / 200. * 20.), "Course to waypoint: " + num(initialCourse(pos, WAYDD)) + "°M"}),
             QString());

    // Tail wind from the west
    const double course = initialCourse(pos, WAYDD), head = 20. * std::cos((270. - course) * RAD);
    // Standard atmosphere at 10000 feet: 15 - 10 * 1.98 degrees
    QCOMPARE(checkText(text.section("Environment", 1), {"270°M, 20 kts", num(std::abs(head)) + " kts", "ISA Deviation: +10 °C", "7 °C, 45°F",
                                                        "5 °C, 41°F", num(29.92, 2) + " inHg"}), QString());
    QCOMPARE(checkText(text, {"Ground: 150 kts", "True: 150 kts", "Indicated: 120 kts", "Autopilot Selected: " + num(CRUISE) + " ft",
                              "Above Ground: " + num(CRUISE - 500.) + " ft", "Ground Elevation: 500 ft",
                              "Fuel Flow: 120 pph, 20 gph"}), QString());
  }

  /* Each time can be switched off separately */
  void nextWaypointRealTime()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    const Pos pos = withAltitude(between(WAYBB, WAYDD, 0.5), CRUISE);
    fly(pos, initialCourse(pos, WAYDD));
    const HtmlInfoBuilder *builder = NavApp::getMainWindow()->infoController->infoBuilder;
    const auto text = [&](QBitArray bits) -> QString {
                        atools::util::HtmlBuilder html(true, false);
                        html.setIdBits(bits);
                        const_cast<HtmlInfoBuilder *>(builder)->aircraftProgressText(NavApp::getUserAircraft(), html, &route());
                        return plain(html.getHtml());
                      };
    QBitArray bits(200, true);
    const QString label(QStringLiteral("Arrival Real Local Time:"));
    QCOMPARE(text(bits).section("Next Waypoint", 1).count(label), 1);
    bits.clearBit(pid::TOD_TIME_REAL);
    QCOMPARE(text(bits).section("Top of Descent", 1).section("Next Waypoint", 0, 0).count(label), 0);
    KNOWN_BUG("Time for next waypoint uses the identifier of top of descent");
    QCOMPARE(text(bits).section("Next Waypoint", 1).count(label), 1);
    bits.setBit(pid::TOD_TIME_REAL);
    bits.clearBit(pid::NEXT_TIME_REAL);
    KNOWN_BUG("Time for next waypoint uses the identifier of top of descent");
    QCOMPARE(text(bits).section("Next Waypoint", 1).count(label), 0);
  }

  void descentPath()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    // Descent has 300 feet per NM. Aircraft is 500 feet too high.
    const double toDestination = 15.;
    const Pos pos = endPoint(EDDM, toDestination, initialCourse(EDDM, WAYDD));
    const float altitude = EDDM_ALTITUDE + static_cast<float>(toDestination) * 300.f;
    fly(withAltitude(pos, altitude + 500.f), initialCourse(pos, EDDM), 100.f, -500.f);
    QCOMPARE(activeIdent(), QStringLiteral("EDDM"));
    const QString text = progress().section("Descent Path", 1);
    print(text.left(300));
    const double deviation = text.section("Deviation:", 1).trimmed().section(" ft", 0, 0).remove(' ').toDouble();
    COMPARE_NEAR(deviation, 500., 30.);
    QVERIFY(text.contains(QStringLiteral("above")));
    QVERIFY(progress().contains(QStringLiteral("Top of Descent (passed)")));
    fly(withAltitude(pos, altitude - 500.f), initialCourse(pos, EDDM), 100.f, -500.f);
    QVERIFY(progress().section("Descent Path", 1).contains(QStringLiteral("below")));
  }

  /* Remaining time and distance from fuel, reserve and contingency */
  void endurance()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    atools::fs::perf::AircraftPerf *perf = NavApp::getAircraftPerfController()->perf;
    perf->setReserveFuel(60.f);
    perf->setContingencyFuel(10.f);
    const auto text = [this](float fuel) -> QString {
                        fuelLbs = fuel;
                        for(int i = 0; i < 2; i++)
                        {
                          simTime = simTime.addSecs(20); // Program uses average of ten seconds
                          fly(withAltitude(WAYBB, CRUISE), 117.);
                        }
                        return allProgress().section("Endurance", 1).left(60);
                      };
    const auto expected = [](double fuel) -> QString {
                            const double hours = (fuel - 60.) / (120. * 1.1);
                            return timeText(hours) + ", " + num(hours * 150.) + " NM";
                          };
    const QString full = text(600.f);
    QVERIFY2(full.contains(expected(600.)), qPrintable(full + " expected " + expected(600.)));

    // Warnings without plan only
    routeController()->newFlightplan();
    const QString low = text(150.f), critical = text(100.f);
    fuelLbs = 600.f;
    QVERIFY2(low.startsWith(" (low):") && low.contains(expected(150.)), qPrintable(low + " expected " + expected(150.)));
    QVERIFY2(critical.startsWith(" (critical):") && critical.contains(expected(100.)), qPrintable(critical));
  }

  // ---------------------------------------------------------------------
  /* Elevation profile shows aircraft and its trail at the right position */
  void profile()
  {
    ui->dockWidgetProfile->show();
    ui->dockWidgetProfile->raise();
    ProfileWidget *widget = NavApp::getMainWindow()->profileWidget;
    QTRY_VERIFY(widget->widgetVisible);
    // Has to be high enough to see something
    NavApp::getMainWindow()->resizeDocks({ui->dockWidgetProfile}, {350}, Qt::Vertical);
    QSignalSpy finished(widget, &ProfileWidget::profileAltCalculationFinished);
    widget->fetchRouteElevationsFinished = false; // Update immediately instead of waiting several seconds
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty(), 10000);
    QTest::qWait(500);
    QCOMPARE(widget->waypointX.size(), 4);
    print(QStringLiteral("Profile %1 x %2").arg(widget->width()).arg(widget->height()));
    widget->deleteAircraftTrailPoints();
    const double first = distanceNm(EDDF, WAYBB), second = distanceNm(WAYBB, WAYDD), third = distanceNm(WAYDD, EDDM);
    const double total = first + second + third;

    fly(withAltitude(between(EDDF, WAYBB, 0.5), 5000.f), initialCourse(EDDF, WAYBB));
    QTest::qWait(300);
    const QImage before = widget->grab().toImage();
    // Only one leg is skipped for each update
    for(int i = 0; i < 2; i++)
      fly(withAltitude(between(WAYDD, EDDM, 0.3), 8000.f), initialCourse(WAYDD, EDDM));
    QTest::qWait(300);
    const QImage after = widget->grab().toImage();
    after.save(qEnvironmentVariable("GUITEST_OUT") % QStringLiteral("/profile.png"));

    const double distance = first + second + third * 0.3;
    COMPARE_NEAR(widget->aircraftDistanceFromStart, distance, 0.2);
    QCOMPARE(widget->aircraftTrailPoints.size(), 2);
    COMPARE_NEAR(widget->aircraftTrailPoints.constFirst().x(), first * 0.5, 0.2);
    COMPARE_NEAR(widget->aircraftTrailPoints.constFirst().y(), 5000., 1.);
    COMPARE_NEAR(widget->aircraftTrailPoints.constLast().y(), 8000., 1.);

    // Pixels: Distance is proportional between departure and destination
    const double left = widget->distanceX(0.f), right = widget->distanceX(static_cast<float>(total));
    QVERIFY(right > left + 100.);
    const int x = static_cast<int>(std::lround(left + (right - left) * distance / total)), y = widget->altitudeY(8000.f);
    const double ratio = static_cast<double>(after.width()) / widget->width();
    int changed = 0, changedAbove = 0;
    for(int dx = -8; dx <= 8; dx++)
    {
      for(int dy = -8; dy <= 8; dy++)
      {
        const QPoint point(static_cast<int>((x + dx) * ratio), static_cast<int>((y + dy) * ratio));
        const QPoint above(point.x(), static_cast<int>((widget->altitudeY(12500.f) + dy) * ratio));
        if(before.rect().contains(point) && after.rect().contains(point) && before.pixel(point) != after.pixel(point))
          changed++;
        if(before.rect().contains(above) && after.rect().contains(above) && before.pixel(above) != after.pixel(above))
          changedAbove++;
      }
    }
    QVERIFY2(changed > 30, qPrintable(QStringLiteral("%1 at %2 %3 ratio %4").arg(changed).arg(x).arg(y).arg(ratio)));
    QCOMPARE(changedAbove, 0);

    // Header of window. Remaining distance to destination and top of descent
    const QString header = plain(ui->labelProfileInfo->text());
    print(header);
    const double descentNm = (CRUISE - EDDM_ALTITUDE) / 500. / 60. * 100.;
    const double todHours = (total - distance - descentNm) / 200., hours = todHours + descentNm / 100.;
    QCOMPARE(checkText(header, {"Destination: " + num(total - distance) + " NM (" + timeText(hours) + ")",
                                "Top of Descent: " + num(total - distance - descentNm) + " NM (" + timeText(todHours) + ")"}), QString());
  }

  /* Aircraft turns right with three degrees per second */
  void turnPath()
  {
    routeController()->newFlightplan();
    ui->actionMapShowTurnPath->setChecked(true);
    ui->actionMapAircraftCenter->setChecked(false);
    const Pos pos(9.f, 49.f);
    for(int i = 0; i < 12; i++)
    {
      simTime = simTime.addSecs(1);
      fly(withAltitude(pos, 5000.f), 54. + 3. * (i + 1));
    }
    const auto image = [&](bool shown) -> QImage {
                         ui->actionMapShowTurnPath->setChecked(shown);
                         mapWidget()->updateMapObjectsShown();
                         showMap(pos, 6.f);
                         return mapImage();
                       };
    const QImage hidden = image(false), shown = image(true);
    shown.save(qEnvironmentVariable("GUITEST_OUT") % QStringLiteral("/turn.png"));
    const double radius = 150. / 3600. / (3. * RAD);
    // Quarter of circle on the right side
    QVERIFY(changedPixels(hidden, shown, endPoint(pos, radius * std::sqrt(2.), 90. + 45.), 5) > 3);
    QCOMPARE(changedPixels(hidden, shown, endPoint(pos, radius * std::sqrt(2.), 90. - 45.), 5), 0);
    ui->actionMapShowTurnPath->setChecked(false);
  }

  // ---------------------------------------------------------------------
  /* Departure at EDDF and landing at EDDM create one logbook entry */
  void takeoffAndLanding()
  {
    QVERIFY(loadRoute("EDDF WAYBB WAYDD EDDM"));
    ui->actionLogdataCreateLogbook->setChecked(true);
    NavApp::getLogdataController()->resetTakeoffLandingDetection();
    fly(withAltitude(Pos(8.55f, 50.03f), EDDF_ALTITUDE), 90., 5.f, 0.f, true);
    SqlQuery count(QStringLiteral("select count(1) from logbook"), NavApp::getDatabaseLogbook());
    count.exec();
    count.next();
    const int entries = count.valueInt(0);

    fuelLbs = 600.f;
    fly(withAltitude(Pos(8.58f, 50.03f), EDDF_ALTITUDE + 200.f), 90., 100.f, 1000.f);
    QTest::qWait(2300); // Has to fly for two seconds
    SqlQuery query(NavApp::getDatabaseLogbook());
    query.exec(QStringLiteral("select * from logbook order by logbook_id desc limit 1"));
    QVERIFY(query.next());
    QCOMPARE(query.valueStr("departure_ident"), QStringLiteral("EDDF"));
    QCOMPARE(query.valueStr("departure_runway"), QStringLiteral("09"));
    QCOMPARE(query.valueStr("destination_ident"), QString());
    QCOMPARE(query.valueStr("aircraft_type"), QStringLiteral("BE58"));
    QCOMPARE(query.valueStr("aircraft_registration"), QStringLiteral("D-TEST"));
    QCOMPARE(query.valueInt("flightplan_cruise_altitude"), static_cast<int>(CRUISE));

    // Fly to destination, use 250 lbs
    QList<Pos> flown({Pos(8.58f, 50.03f)});
    for(const Pos& pos : {WAYBB, WAYDD, between(WAYDD, EDDM, 0.5)})
    {
      simTime = simTime.addSecs(600);
      fly(withAltitude(pos, CRUISE), 130.);
      flown.append(pos);
    }
    fuelLbs = 350.f;
    simTime = simTime.addSecs(600);
    const Pos landing(11.78f, 48.35f);
    fly(withAltitude(landing, EDDM_ALTITUDE), 90., 60.f, 0.f, true);
    flown.append(landing);
    QTest::qWait(4300); // Has to be on ground for four seconds

    count.exec();
    count.next();
    QCOMPARE(count.valueInt(0), entries + 1);
    query.exec(QStringLiteral("select * from logbook order by logbook_id desc limit 1"));
    QVERIFY(query.next());
    QCOMPARE(query.valueStr("destination_ident"), QStringLiteral("EDDM"));
    QCOMPARE(query.valueStr("destination_runway"), QStringLiteral("09"));
    COMPARE_NEAR(query.valueFloat("used_fuel"), 250., 1.);
    double distance = 0.;
    for(int i = 1; i < flown.size(); i++)
      distance += distanceNm(flown.at(i - 1), flown.at(i));
    COMPARE_NEAR(query.valueFloat("distance_flown"), distance, 1.5);
    COMPARE_NEAR(query.valueFloat("distance"), distanceNm(EDDF, WAYBB) + distanceNm(WAYBB, WAYDD) + distanceNm(WAYDD, EDDM), 1.);
    QVERIFY(!query.value("aircraft_trail").toByteArray().isEmpty());
    QVERIFY(!query.value("flightplan").toByteArray().isEmpty());
    QCOMPARE(query.valueDateTime("departure_time_sim").secsTo(query.valueDateTime("destination_time_sim")), 2400);
  }

  // ---------------------------------------------------------------------
  void trail()
  {
    MapWidget *map = mapWidget();
    map->deleteAircraftTrail();
    ui->actionMapShowAircraftTrack->setChecked(true);
    ui->actionMapShowAircraft->setChecked(true);
    routeController()->newFlightplan();
    const Pos start(9.f, 49.f), corner(9.3f, 49.f), end(9.3f, 49.2f);
    const auto image = [&](bool shown) -> QImage {
                         ui->actionMapShowAircraftTrack->setChecked(shown);
                         map->updateMapObjectsShown();
                         showMap(Pos(9.15f, 49.1f), 50.f);
                         return mapImage();
                       };
    fly(withAltitude(start, 5000.f), 90.);
    fly(withAltitude(corner, 5000.f), 0.);
    fly(withAltitude(end, 5000.f), 0., 180.f);
    QCOMPARE(map->getAircraftTrail().size(), 3);
    const QImage hidden = image(false), shown = image(true);
    shown.save(qEnvironmentVariable("GUITEST_OUT") % QStringLiteral("/trail.png"));
    QVERIFY(changedPixels(hidden, shown, start.interpolate(corner, 0.5f), 5) > 3);
    QVERIFY(changedPixels(hidden, shown, corner.interpolate(end, 0.5f), 5) > 3);
    QCOMPARE(changedPixels(hidden, shown, start.interpolate(end, 0.5f), 5), 0);

    // Moving to another airport starts a new line
    fly(withAltitude(EDDM, EDDM_ALTITUDE), 0., 0.f, 0.f, true);
    QCOMPARE(map->getAircraftTrail().size(), 5); // Contains empty position
    QCOMPARE(map->getAircraftTrail().getLineStrings().size(), 2);
  }

  void userAircraftOnMap()
  {
    routeController()->newFlightplan();
    mapWidget()->deleteAircraftTrail();
    ui->actionMapAircraftCenter->setChecked(false);
    const Pos pos(9.f, 49.f);
    fly(withAltitude(pos, 5000.f), 90.);
    showMap(Pos(9.1f, 49.05f), 40.f);
    ui->actionMapShowAircraft->setChecked(false);
    mapWidget()->updateMapObjectsShown();
    showMap(Pos(9.1f, 49.05f), 40.f);
    const QImage hidden = mapImage();
    ui->actionMapShowAircraft->setChecked(true);
    mapWidget()->updateMapObjectsShown();
    showMap(Pos(9.1f, 49.05f), 40.f);
    const QImage shown = mapImage();
    shown.save(qEnvironmentVariable("GUITEST_OUT") % QStringLiteral("/aircraft.png"));
    QVERIFY(changedPixels(hidden, shown, pos, 6) > 30);

    // Map follows the aircraft
    ui->actionMapAircraftCenter->setChecked(true);
    const Pos away(12.f, 47.f);
    fly(withAltitude(away, 5000.f), 90.);
    fly(withAltitude(endPoint(away, 0.5, 90.), 5000.f), 90.);
    const QPoint point = mapWidget()->getScreenPoint(away);
    QVERIFY(mapWidget()->rect().contains(point));
    COMPARE_NEAR(point.x(), mapWidget()->width() / 2., mapWidget()->width() / 4.);
    ui->actionMapAircraftCenter->setChecked(false);
  }

  /* Other aircraft are drawn and described */
  void otherAircraft()
  {
    routeController()->newFlightplan();
    const Pos user(9.f, 49.f), other(9.2f, 49.1f), taxi(8.9f, 49.1f);
    SimConnectAircraft aircraft;
    aircraft.objectId = 7;
    aircraft.position = withAltitude(other, 7000.f);
    aircraft.headingTrueDeg = aircraft.headingMagDeg = 180.f;
    aircraft.groundSpeedKts = 250.f;
    aircraft.indicatedSpeedKts = 220.f;
    aircraft.airplaneTitle = QStringLiteral("Other aircraft");
    aircraft.airplaneModel = QStringLiteral("A320");
    aircraft.airplaneReg = QStringLiteral("D-OTHR");
    aircraft.airplaneFlightnumber = QStringLiteral("123");
    aircraft.airplaneAirline = QStringLiteral("Test Airline");
    aircraft.fromIdent = QStringLiteral("EDDF");
    aircraft.toIdent = QStringLiteral("EDDM");
    aircraft.category = atools::fs::sc::AIRPLANE;
    aircraft.engineType = atools::fs::sc::JET;
    aircraft.numberOfEngines = 2;
    // Traffic tools send wrong status for flying aircraft
    SimConnectAircraft wrong(aircraft);
    wrong.objectId = 8;
    wrong.airplaneReg = QStringLiteral("D-GRND");
    wrong.position = withAltitude(taxi, 7000.f);
    wrong.flags = atools::fs::sc::ON_GROUND;

    ui->actionMapShowAircraftAi->setChecked(true);
    mapWidget()->updateMapObjectsShown();
    showMap(Pos(9.1f, 49.05f), 40.f);
    fly(withAltitude(user, 5000.f), 90.);
    QCoreApplication::processEvents();
    mapWidget()->repaint();
    const QImage without = mapImage();
    traffic = {aircraft, wrong};
    fly(withAltitude(user, 5000.f), 90.);
    mapWidget()->repaint();
    const QImage with = mapImage();
    with.save(qEnvironmentVariable("GUITEST_OUT") % QStringLiteral("/traffic.png"));
    QVERIFY(changedPixels(without, with, other, 6) > 30);

    const QList<SimConnectAircraft>& ai = mapWidget()->getAiAircraft();
    QCOMPARE(ai.size(), 2);
    atools::util::HtmlBuilder html(true, false);
    HtmlInfoBuilder *builder = NavApp::getMainWindow()->infoController->infoBuilder;
    builder->aircraftText(ai.constFirst(), html, 1, 2);
    builder->aircraftProgressText(ai.constFirst(), html, &route());
    const QString text = plain(html.getHtml());
    print(text);
    QCOMPARE(checkText(text, {"D-OTHR", "Test Airline", "123", "A320", "180°M", num(7000) + " ft", "250 kts", "Departure: EDDF",
                              "Destination: EDDM"}), QString());

    KNOWN_BUG("Wrong status on ground is not corrected for flying aircraft");
    QVERIFY(!ai.constLast().isOnGround());
  }

  /* Weather of simulator is requested by network */
  void weatherByNetwork()
  {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QString text = QStringLiteral("EDDF %1Z 27010KT 9999 FEW030 15/10 Q1013").arg(now.toString(QStringLiteral("ddhhmm")));
    SimConnectData data;
    data.packetId = 0;
    data.packetTs = now;
    atools::fs::weather::Metar metar(QStringLiteral("EDDF"), EDDF, now, text);
    metar.setMetarForStation(text);
    data.metars.append(metar);
    QVERIFY(!client->requestWeatherFsxP3d(QStringLiteral("EDDF"), EDDF, true).hasAnyMetar());
    data.write(connection);
    connection->flush();
    QTRY_VERIFY(client->metarIdentCache.valueNoTimeout(QStringLiteral("EDDF")) != nullptr);
    const atools::fs::weather::Metar& result = client->requestWeatherFsxP3d(QStringLiteral("EDDF"), EDDF, true);
    QCOMPARE(result.getStationMetar(), text);
    COMPARE_NEAR(std::abs(result.getTimestamp().secsTo(now)), 0., 120.);
  }

  void disconnectFromServer()
  {
    client->connectToggle(false);
    QTRY_VERIFY(!NavApp::isConnected());
    QTRY_VERIFY(!NavApp::isUserAircraftValid());
    NavApp::getMainWindow()->infoController->updateAircraftProgressText();
    QVERIFY(progress().isEmpty());

    // Wrong data stops the connection with a message
    connection = nullptr;
    client->connectToggle(true);
    QTRY_VERIFY(connection != nullptr);
    QTRY_VERIFY(NavApp::isConnectedActive());
    connection->write(QByteArray(100, 'x'));
    connection->flush();
    QTRY_VERIFY(!shownDialogTexts.isEmpty());
    print(shownDialogTexts.join(QStringLiteral(" / ")));
    QTRY_VERIFY(!NavApp::isConnected());
  }
};

QObject *createFlightTest()
{
  static FlightTest test;
  return &test;
}

#include "flighttest.moc"
