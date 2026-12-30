/*****************************************************************************
* Regression tests for bugs which were found in version 3.2.5. Runs inside of the whole program like guitest.cpp.
*
* Every function covers one bug. The tests call private methods of the dialogs and controllers where a file, a
* network connection or a simulator would be needed otherwise. Therefore, compiled with "-fno-access-control".
*
* Uses the small scenery library which is created by run_guitest.py.
*
* KNOWN_BUG marks bugs which are not fixed yet. These do not fail the test run but are shown as XFAIL.
* Qt Test reports XPASS and fails once such a bug is fixed. Simply remove the line KNOWN_BUG then.
*****************************************************************************/

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "common/constants.h"
#include "common/htmlinfobuilder.h"
#include "common/mapresult.h"
#include "common/unit.h"
#include "db/databasemanager.h"
#include "exception.h"
#include "fs/common/airportindex.h"
#include "fs/common/magdecreader.h"
#include "fs/db/countryupdater.h"
#include "fs/gpx/gpxtypes.h"
#include "fs/navdatabase.h"
#include "fs/navdatabaseerrors.h"
#include "fs/navdatabaseoptions.h"
#include "fs/online/onlinedatamanager.h"
#include "fs/online/whazzuptextparser.h"
#include "fs/perf/aircraftperf.h"
#include "fs/pln/flightplanio.h"
#include "fs/progresshandler.h"
#include "fs/sc/simconnectdata.h"
#include "fs/userdata/airspacereaderopenair.h"
#include "fs/userdata/logdatamanager.h"
#include "fs/weather/metar.h"
#include "fs/weather/metarparser.h"
#include "fs/xp/xpairportreader.h"
#include "geo/aircrafttrail.h"
#include "gui/application.h"
#include "gui/choicedialog.h"
#include "gui/mainwindow.h"
#include "gui/runwaytable.h"
#include "logbook/logdatacontroller.h"
#include "logbook/logdatadialog.h"
#include "logbook/logstatisticsdialog.h"
#include "mapgui/mapairporthandler.h"
#include "mapgui/mapscreenindex.h"
#include "mapgui/mapwidget.h"
#include "marker/patternmarkerdialog.h"
#include "app/navapp.h"
#include "online/onlinedatacontroller.h"
#include "options/optiondata.h"
#include "perf/aircraftperfdialog.h"
#include "print/printsupport.h"
#include "query/airportquery.h"
#include "query/airwaytrackquery.h"
#include "query/querymanager.h"
#include "route/routecontroller.h"
#include "route/routewaypointeditdialog.h"
#include "routeexport/fetchroutedialog.h"
#include "routeexport/routeexport.h"
#include "routeexport/routeexportdata.h"
#include "routeexport/routeexportdialog.h"
#include "routeexport/routeexportformat.h"
#include "routestring/routestringdialog.h"
#include "search/logdatasearch.h"
#include "search/proceduresearch.h"
#include "search/searchcontroller.h"
#include "search/sqlcontroller.h"
#include "search/sqlmodel.h"
#include "settings/settings.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqltransaction.h"
#include "ui_aircraftperfdialog.h"
#include "ui_logdatadialog.h"
#include "ui_logstatisticsdialog.h"
#include "ui_mainwindow.h"
#include "ui_patternmarkerdialog.h"
#include "ui_routeexportdialog.h"
#include "ui_routestringdialog.h"
#include "util/htmlbuilder.h"
#include "util/props.h"
#include "util/version.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>
#include <QPrinter>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::fs::weather::MetarParser;
using atools::fs::weather::MetarParserList;
using atools::geo::Pos;
using atools::settings::Settings;
using atools::sql::SqlDatabase;
using atools::sql::SqlQuery;
using atools::sql::SqlRecord;
using atools::sql::SqlTransaction;

namespace {

/* Installs a function answering dialogs as long as the object exists */
struct Answer
{
  explicit Answer(const std::function<bool(QDialog *)>& function)
  {
    dialogAnswer = function;
  }

  ~Answer()
  {
    dialogAnswer = nullptr;
  }
};

MainWindow *mainWindow()
{
  return NavApp::getMainWindow();
}

RouteController *routeController()
{
  return NavApp::getRouteController();
}

/* Always gallon and lbs */
void setUnits(bool metricDistance, bool metricAltitude)
{
  OptionData& options = OptionData::instanceInternal();
  options.unitDist = metricDistance ? opts::DIST_KM : opts::DIST_NM;
  options.unitAlt = metricAltitude ? opts::ALT_METER : opts::ALT_FT;
  options.unitFuelWeight = opts::FUEL_WEIGHT_GAL_LBS;
  Unit::optionsChanged(optc::OPTION_CHANGE_ALL);
}

int count(SqlDatabase *db, const QString& sql)
{
  SqlQuery query(sql, db);
  query.exec();
  return query.next() ? query.valueInt(0) : -1;
}

/* Add a flight to the logbook and return its id */
int addLogEntry(const std::function<void(SqlRecord&)>& change)
{
  auto *manager = NavApp::getLogdataManager();
  const QDateTime departure(QDate(2026, 1, 1), QTime(10, 0)), destination(QDate(2026, 1, 1), QTime(11, 0));
  SqlRecord record = manager->getEmptyRecord();
  record.setValue("departure_ident", "EDDF");
  record.setValue("destination_ident", "EDDS");
  record.setValue("departure_time", departure);
  record.setValue("departure_time_sim", departure);
  record.setValue("destination_time", destination);
  record.setValue("destination_time_sim", destination);
  change(record);

  SqlTransaction transaction(manager->getDatabase());
  manager->insertOneRecord(record);
  transaction.commit();
  return count(manager->getDatabase(), QStringLiteral("select max(logbook_id) from logbook"));
}

MetarParser parseMetar(const QString& text)
{
  MetarParser parser(text);
  parser.parse();
  return parser;
}

/* Interpolate weather between stations and read resulting text again */
MetarParser mergeMetars(const QStringList& texts)
{
  MetarParserList parsers;
  QList<float> distances;
  for(const QString& text : texts)
  {
    parsers.append(parseMetar(text));
    distances.append(50000.f + 10000.f * distances.size());
  }
  return parseMetar(MetarParser::merge(parsers, distances).getMetarString());
}

} // namespace

// ==============================================================================================
class BugTest :
  public QObject
{
  Q_OBJECT

private:
  QTemporaryDir dir;

  static bool loadRoute(const QString& text)
  {
    routeController()->loadFlightplanRouteStrCmdOrDataExchange(text);
    return routeController()->getRouteConst().size() == text.split(QLatin1Char(' ')).size();
  }

  static map::MapAirport airport(const QString& ident)
  {
    map::MapAirport result;
    QueryManager::instance()->getQueriesGui()->getAirportQuerySim()->getAirportByIdent(result, ident);
    return result;
  }

private slots:
  void initTestCase()
  {
    QVERIFY(dir.isValid());
    QVERIFY(airport(QStringLiteral("EDDF")).isValid());
  }

  void init()
  {
    setUnits(false, false);
    shownDialogTexts.clear();
  }

  void cleanup()
  {
    QTRY_VERIFY(QApplication::activeModalWidget() == nullptr);
  }

  void cleanupTestCase()
  {
    setUnits(false, false);
    atools::gui::Application::setRestartApplication(false, false, false);
  }

  // Startup ===============================================================================
  /* Reminder was shown last time 200 days ago */
  void donationReminderComesBack()
  {
    if(!atools::util::Version(QApplication::applicationVersion()).isStable())
      QSKIP("Shown only by stable versions");
    QCOMPARE(startupDialogTexts.filter(QStringLiteral("Donate to keep Little Navmap running")).size(), 1);
  }

  void databaseAge_data()
  {
    QTest::addColumn<int>("days");
    QTest::addColumn<bool>("message");
    QTest::newRow("59 days") << 59 << false;
    QTest::newRow("61 days") << 61 << true;
    QTest::newRow("1000 days") << 1000 << true;
  }

  void databaseAge()
  {
    QFETCH(int, days);
    QFETCH(bool, message);

    auto *meta = const_cast<atools::fs::db::DatabaseMeta *>(NavApp::getDatabaseMetaSim());
    const QDateTime loadTime = meta->lastLoadTime;
    const int version = meta->majorVersionDb;
    Settings::instance().setValue(lnm::ACTIONS_SHOW_DATABASE_OLD, true);
    meta->lastLoadTime = QDateTime::currentDateTime().addDays(-days);
    meta->majorVersionDb = 99; // Avoid message about old version
    NavApp::getDatabaseManager()->checkCurrentDatabase();
    meta->lastLoadTime = loadTime;
    meta->majorVersionDb = version;
    QCOMPARE(!shownDialogTexts.filter(QStringLiteral("was not reloaded for more than")).isEmpty(), message);
  }

  void navigraphWarningHasManualLink()
  {
    DatabaseManager *manager = NavApp::getDatabaseManager();
    Settings::instance().setValue(lnm::ACTIONS_SHOW_NAVDATA_WARNING, true);
    manager->navDatabaseAuto = false;
    QString link;
    {
      Answer answer([&link](QDialog *dialog) -> bool {
        QMessageBox *box = qobject_cast<QMessageBox *>(dialog);
        if(box == nullptr)
          return false;
        link = QRegularExpression(QStringLiteral("href=\"([^\"]*)\"")).match(box->text()).captured(1);
        box->button(QMessageBox::No)->click();
        return true;
      });
      manager->navDbActionAll->setChecked(true);
      manager->switchNavFromMainMenu();
    }
    manager->navDbActionOff->setChecked(true);
    manager->switchNavFromMainMenu();
    QVERIFY2(link.startsWith(QStringLiteral("https://")), qPrintable(link));
  }

  void restartIsForgottenIfNotQuitting()
  {
    Settings::instance().setValue(lnm::ACTIONS_SHOW_QUIT, true);
    atools::gui::Application::setRestartApplication(true, false, false);
    mainWindow()->shutdownDelayTimer.stop(); // Delays closing shortly after startup
    QCloseEvent event;
    {
      Answer answer([](QDialog *dialog) -> bool {
        QMessageBox *box = qobject_cast<QMessageBox *>(dialog);
        if(box == nullptr || box->button(QMessageBox::No) == nullptr)
          return false;
        box->button(QMessageBox::No)->click();
        return true;
      });
      mainWindow()->closeEvent(&event);
    }
    const bool restart = atools::gui::Application::isRestartApplication();
    atools::gui::Application::setRestartApplication(false, false, false);
    QCOMPARE(shownDialogTexts, QStringList({QStringLiteral("Really quit?")}));
    QVERIFY(!event.isAccepted());
    KNOWN_BUG("Program restarts on next exit although user selected \"No\"");
    QVERIFY(!restart);
  }

  // Map ===============================================================================
  void runwayLengthSliderMaximum()
  {
    apinternal::AirportSliderAction minimum(mainWindow(), true), maximum(mainWindow(), false);
    QCOMPARE(minimum.sliderValueReal, minimum.getMinValueReal());
    QCOMPARE(maximum.sliderValueReal, maximum.getMaxValueReal());
  }

  void trafficPatternAltitudeInMeter()
  {
    setUnits(false, true);
    map::MapResult result;
    result.airports.append(airport(QStringLiteral("EDDF")));
    map::PatternMarker marker;
    PatternMarkerDialog dialog(mainWindow(), marker, result, false);
    dialog.runwayTable->init();
    dialog.ui->tableWidgetTrafficPatternRunway->selectRow(0);
    dialog.updateRunwayLabel();
    QCOMPARE(qRound(dialog.ui->spinBoxTrafficPatternAltitude->value() * 1.), 305); // 1000 ft
  }

  void trailBelowSeaLevel()
  {
    atools::fs::gpx::TrailPoints points;
    AircraftTrail trail;
    qint64 time = 0;
    for(double altitude : {-1200., -1000., -800., -1100.})
    {
      const atools::geo::PosD pos(35.4 + time * 0.00001, 31.5, altitude);
      points.append(atools::fs::gpx::TrailPoint(pos, time));
      ((QList<AircraftTrailPos>&)trail).append(AircraftTrailPos(pos, time, false));
      time += 1000;
    }
    atools::fs::gpx::GpxData gpx;
    gpx.clear();
    gpx.appendTrailPoints(points);
    trail.updateBoundary();
    QCOMPARE(gpx.getMinTrailAltitude(), -1200.f);
    QCOMPARE(trail.getMinAltitude(), -1200.f);
    KNOWN_BUG("Maximum altitude of logbook trail is zero for flights below sea level");
    QCOMPARE(gpx.getMaxTrailAltitude(), -800.f);
    KNOWN_BUG("Maximum altitude of aircraft trail is zero for flights below sea level");
    QCOMPARE(trail.getMaxAltitude(), -800.f);
  }

  // Flight plan ===============================================================================
  void editedWaypointChangesDistance()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF 4930N00900E EDDS")));
    const float before = routeController()->getRouteConst().getTotalDistance();
    auto entry = routeController()->getRouteConst().getFlightplanConst().at(1);
    entry.setPosition(Pos(12.f, 49.5f));
    routeController()->waypointEditDialog->setEntryInternal(1, entry);
    routeController()->waypointEditedDialog();
    QVERIFY(routeController()->getRouteConst().getTotalDistance() > before + 100.f);
  }

  void directToAlternateKeepsIdent()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDS EDDN")));
    const auto data = atools::fs::sc::SimConnectData::buildDebugMovingAircraft(
      Pos(8.7f, 49.8f), Pos(8.69f, 49.81f), false, 0.f, 200.f, 100.f, 1000.f, 0.f, 9000.f, 0.f, true, false);
    NavApp::getMapPaintWidgetGui()->getScreenIndex()->updateSimData(data);
    routeController()->route.setActiveLeg(1);

    const Route& route = routeController()->getRouteConst();
    QVERIFY(route.value(2).isAlternate());
    routeController()->routeDirectTo(-1, atools::geo::EMPTY_POS, map::NONE, 2);
    NavApp::getMapPaintWidgetGui()->getScreenIndex()->updateSimData(atools::fs::sc::SimConnectData());

    const auto& plan = routeController()->getRouteConst().getFlightplanConst();
    KNOWN_BUG("Ident of alternate is overwritten with PPOS");
    QCOMPARE(plan.at(plan.size() - 1).getIdent(), QStringLiteral("EDDN"));
  }

  void altitudeFollowsEastWestRule_data()
  {
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("ifr");
    QTest::newRow("east IFR") << QStringLiteral("EDDF EDDM") << true;
    QTest::newRow("east VFR") << QStringLiteral("EDDF EDDM") << false;
    QTest::newRow("west IFR") << QStringLiteral("EDDM EDDF") << true;
    QTest::newRow("west VFR") << QStringLiteral("EDDM EDDF") << false;
  }

  void altitudeFollowsEastWestRule()
  {
    QFETCH(QString, text);
    QFETCH(bool, ifr);
    QVERIFY(OptionData::instance().getFlags().testFlag(opts::ROUTE_ALTITUDE_RULE));
    QVERIFY(loadRoute(text));
    Route& route = routeController()->route;
    route.getFlightplan().setFlightplanType(ifr ? atools::fs::pln::IFR : atools::fs::pln::VFR);
    for(float wanted : {35000.f, 5000.f})
    {
      route.getFlightplan().setCruiseAltitudeFt(wanted);
      route.updateAirwaysAndAltitude(true);
      const float altitude = route.getFlightplanConst().getCruiseAltitudeFt();
      QCOMPARE(route.getAdjustedAltitude(altitude), altitude);
    }
  }

  void invalidPositionInPlanIsShown()
  {
    const QString filename = dir.filePath(QStringLiteral("bad.lnmpln"));
    QFile file(filename);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<LittleNavmap><Flightplan><Header><FlightplanType>VFR</FlightplanType>"
               "</Header><Waypoints><Waypoint><Ident>AAA</Ident><Type>USER</Type><Pos Lon=\"500.0\" Lat=\"50.0\" Alt=\"0\"/>"
               "</Waypoint></Waypoints></Flightplan></LittleNavmap>");
    file.close();

    QString message;
    try
    {
      atools::fs::pln::Flightplan plan;
      atools::fs::pln::FlightplanIO().loadLnm(plan, filename);
    }
    catch(std::exception& e)
    {
      message = QString::fromUtf8(e.what());
    }
    QVERIFY2(message.contains(QStringLiteral("500.0")), qPrintable(message));
  }

  void brokenSimBriefAnswer()
  {
    FetchRouteDialog dialog(mainWindow());
    bool caught = false;
    try
    {
      dialog.downloadFinished("<html>this is not a plan", QString());
    }
    catch(...)
    {
      caught = true; // Ends program if not called by a test
    }
    QVERIFY(!caught);
  }

  /* Plan has to belong to the text in the window */
  void routeStringDialog()
  {
    RouteStringDialog dialog(nullptr, QStringLiteral("GuiTestRouteString"));
    QStringList created;
    connect(&dialog, &RouteStringDialog::routeFromFlightplan, this,
            [&created](const atools::fs::pln::Flightplan& plan, bool, bool, bool, bool) {
      created.append(plan.getDepartureIdent() + QLatin1Char('-') + plan.getDestinationIdent());
    });
    const auto setText = [&dialog](const QString& text) {
                           dialog.ui->textEditRouteString->setPlainText(text);
                         };

    setText(QStringLiteral("EDDF EDDS"));
    dialog.textChangedDelayed();
    dialog.createPlanAndKeepOpen();
    QCOMPARE(created, QStringList({QStringLiteral("EDDF-EDDS")}));

    created.clear();
    setText(QString());
    dialog.textChangedDelayed();
    dialog.createPlanAndKeepOpen();
    QCOMPARE(created, QStringList());

    // Too long
    setText(QStringLiteral("EDDF EDDS"));
    dialog.textChangedDelayed();
    setText(QStringLiteral("EDDM ") + QStringLiteral("DCT ").repeated(700) + QStringLiteral("EDDN"));
    dialog.textChangedDelayed();
    dialog.createPlanAndKeepOpen();
    QCOMPARE(created, QStringList());

    // Button clicked immediately after typing
    setText(QStringLiteral("EDDF EDDS"));
    dialog.textChangedDelayed();
    setText(QStringLiteral("EDDM EDDN"));
    dialog.createPlanAndKeepOpen();
    QCOMPARE(created, QStringList({QStringLiteral("EDDM-EDDN")}));
  }

  void trackIsFoundByName()
  {
    SqlDatabase *db = NavApp::getDatabaseTrack();
    {
      SqlTransaction transaction(db);
      SqlQuery query(db);
      query.exec(QStringLiteral("PRAGMA foreign_keys = OFF"));
      for(int i = 1; i <= 2; i++)
        query.exec(QStringLiteral("insert into trackpoint (trackpoint_id, ident, name, num_victor_airway, num_jet_airway, "
                                  "mag_var, lonx, laty) values (%1, 'TST%2', 'TST%2', 0, 1, 0, %3, 55)").
                   arg(900000000 + i).arg(i).arg(-20 - i * 5));
      query.exec(QStringLiteral("insert into track (track_id, trackmeta_id, track_name, track_type, track_fragment_no, sequence_no, "
                                "from_waypoint_id, to_waypoint_id, left_lonx, top_laty, right_lonx, bottom_laty, "
                                "from_lonx, from_laty, to_lonx, to_laty) "
                                "values (900000001, 1, 'QX', 'N', 1, 1, 900000001, 900000002, -30, 55, -25, 55, -25, 55, -30, 55)"));
      transaction.commit();
    }
    AirwayTrackQuery *query = QueryManager::instance()->getQueriesGui()->getAirwayTrackQuery();
    const bool useTracks = query->useTracks;
    query->useTracks = true;
    QList<map::MapAirway> airways;
    query->getAirwaysByNameAndWaypoint(airways, QStringLiteral("QX"), QStringLiteral("TST1"), QStringLiteral("TST2"));
    query->useTracks = useTracks;
    QCOMPARE(airways.size(), 1);
  }

  /* SID with the transition TWOAA to ENDAA */
  void procedureSearchFindsLastFixOfTransition()
  {
    ProcedureSearch *search = NavApp::getSearchController()->getProcedureSearch();
    search->showProceduresInternal(airport(QStringLiteral("EDDF")), false, false, true);
    QLineEdit *filter = NavApp::getMainUi()->lineEditProcedureSearchIdentFilter;
    const auto found = [&](const QString& text) -> int {
                         filter->setText(text);
                         search->updateFilter();
                         return search->treeWidget->invisibleRootItem()->childCount();
                       };
    const int all = found(QString()), nothing = found(QStringLiteral("XXXXX")), last = found(QStringLiteral("ENDAA"));
    filter->clear();
    search->updateFilter();
    QCOMPARE(all, 1);
    QCOMPARE(nothing, 0);
    QCOMPARE(last, 1);
  }

#ifdef Q_OS_LINUX
  /* Print dialog of other systems cannot be closed by the test */
  void printWithoutPreview()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDS")));
    PrintSupport *print = mainWindow()->printSupport;
    QVERIFY(print->printer == nullptr);
    print->printFlightplanClicked();
    QVERIFY(print->printer != nullptr);
  }
#endif

  // Flight plan export ===============================================================================
  void exportFoldersAreIndependent()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDS")));
    QString folder, openedIn;
    bool opened = false;
    const auto exportTo = [&](const QString& name, const std::function<void()>& function) {
                            folder = dir.filePath(name);
                            QDir().mkpath(folder);
                            opened = false;
                            function();
                          };
    Answer answer([&](QDialog *dialog) -> bool {
      if(QMessageBox *box = qobject_cast<QMessageBox *>(dialog))
      {
        for(QMessageBox::StandardButton type : {QMessageBox::Yes, QMessageBox::Save})
        {
          if(box->button(type) != nullptr)
          {
            box->button(type)->click();
            return true;
          }
        }
        return false;
      }
      QFileDialog *files = qobject_cast<QFileDialog *>(dialog);
      if(files == nullptr)
        return false;
      openedIn = files->directory().dirName(); // Can be empty for computer or root folder
      opened = true;
      files->setDirectory(folder);
      files->selectFile(folder + QStringLiteral("/plan.pln"));
      files->QDialog::accept();
      return true;
    });

    RouteExport *routeExport = mainWindow()->routeExport;
    exportTo(QStringLiteral("msfs2020"), [routeExport]() {routeExport->routeExportPlnMsfsMan();});
    QVERIFY(opened);
    exportTo(QStringLiteral("other"), [routeExport]() {routeExport->routeExportPlnMan();});
    QVERIFY(opened);
    exportTo(QStringLiteral("msfs2020"), [routeExport]() {routeExport->routeExportPlnMsfsMan();});
    QVERIFY(opened);
    QCOMPARE(openedIn, QStringLiteral("msfs2020"));
  }

  /* Selected scenery library is MSFS 2024 */
  void fsxExportFolderIsNotMsfs()
  {
    QCOMPARE(NavApp::getCurrentSimulatorDb(), atools::fs::FsPaths::MSFS_2024);
    RouteExportFormatMap *formats = mainWindow()->routeExport->exportFormatMap;
    formats->updateDefaultPaths();
    const QString fsx = formats->value(rexp::PLN).getDefaultPath(), msfs = formats->value(rexp::PLNMSFS24).getDefaultPath();
    if(!msfs.contains(QStringLiteral("2024")))
      QSKIP("No default folder for MSFS 2024 on this computer");
    QVERIFY2(!fsx.contains(QStringLiteral("2024")), qPrintable(fsx));
  }

  void exportDialogUsesCurrentAircraft()
  {
    {
      RouteExportDialog dialog(mainWindow(), re::XIVAP);
      dialog.ui->lineEditAircraftType->setText(QStringLiteral("OLD1"));
      dialog.saveState();
    }
    RouteExportDialog dialog(mainWindow(), re::XIVAP);
    RouteExportData data;
    data.setAircraftType(QStringLiteral("B738"));
    dialog.setExportData(data);
    QCOMPARE(dialog.ui->lineEditAircraftType->text(), QStringLiteral("B738"));
    dialog.buttonBoxClicked(dialog.ui->buttonBox->button(QDialogButtonBox::Reset));
    QCOMPARE(dialog.ui->lineEditAircraftType->text(), QStringLiteral("B738"));
  }

  void brokenProSimFileIsNotOverwritten()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDS")));
    const QByteArray content("<?xml version=\"1.0\"?>\n<companyroutes>\n<route name=\"A\">AAAA BBBB</route>\n"
                             "<route name=\"X\">A & B</route>\n<route name=\"B\">CCCC DDDD</route>\n</companyroutes>\n");
    const QString filename = dir.filePath(QStringLiteral("companyroutes.xml"));
    QFile file(filename);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
    file.close();
    mainWindow()->routeExport->exportFlighplanAsProSim(filename);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), content);
  }

  // Aircraft ===============================================================================
  void aircraftPerformanceReset()
  {
    atools::fs::perf::AircraftPerf perf;
    perf.setName(QStringLiteral("Test"));
    perf.setFuelAsVolume(false);
    perf.setUsableFuel(1000.f);
    AircraftPerfDialog dialog(mainWindow(), perf, QString(), false);
    for(QDialogButtonBox::StandardButton button : {QDialogButtonBox::Reset, QDialogButtonBox::RestoreDefaults})
    {
      dialog.ui->comboBoxFuelUnit->setCurrentIndex(static_cast<int>(AircraftPerfDialog::VOLUME_GAL));
      dialog.buttonBoxClicked(dialog.ui->buttonBox->button(button));
      dialog.fromDialogToPerf(dialog.perf);
      QVERIFY(!dialog.perf->useFuelAsVolume());
      QCOMPARE(dialog.ui->spinBoxUsableFuel->suffix().trimmed(), QStringLiteral("lbs"));
      if(button == QDialogButtonBox::Reset)
        QCOMPARE(dialog.perf->getUsableFuel(), 1000.f);
    }
  }

  // Logbook ===============================================================================
  void logbookCancelKeepsAttachments()
  {
    SqlRecord record = NavApp::getLogdataManager()->getEmptyRecord();
    record.setValue("flightplan", QByteArray("PLAN"));
    record.setValue("aircraft_perf", QByteArray("PERF"));
    NavApp::getLogdataController()->planAdd(&record, mainWindow());
    NavApp::getLogdataController()->perfAdd(&record, mainWindow());
    QCOMPARE(shownDialogTexts.size(), 2); // File dialogs closed by test
    QVERIFY(!record.isNull("flightplan"));
    QVERIFY(!record.isNull("aircraft_perf"));
  }

  void logbookCleanupShortFlights()
  {
    addLogEntry([](SqlRecord& record) {record.setValue("distance_flown", 1.);});
    addLogEntry([](SqlRecord& record) {record.setValue("distance_flown", 100.);});
    {
      Answer answer([](QDialog *dialog) -> bool {
        auto *choice = qobject_cast<atools::gui::ChoiceDialog *>(dialog);
        if(choice == nullptr)
          return false;
        // Select only "shorter than" and switch preview off
        for(int id = 0; id < 4; id++)
          choice->getButtonById(id)->setChecked(id == 0);
        static_cast<QDoubleSpinBox *>(choice->getWidgetById(4))->setValue(5.);
        choice->accept();
        return true;
      });
      NavApp::getLogdataController()->cleanupLogEntries();
    }
    SqlDatabase *db = NavApp::getLogdataManager()->getDatabase();
    QCOMPARE(count(db, QStringLiteral("select count(1) from logbook where distance_flown = 1")), 0);
    QCOMPARE(count(db, QStringLiteral("select count(1) from logbook where distance_flown = 100")), 1);
  }

  void logbookDistanceFilterInKilometer()
  {
    // 74, 111 and 222 km
    for(float distance : {40.f, 60.f, 120.f})
      addLogEntry([distance](SqlRecord& record) {
        record.setValue("distance", distance);
        record.setValue("aircraft_name", "FILTERTEST");
      });
    setUnits(true, false);
    LogdataSearch *search = NavApp::getLogdataSearch();
    search->resetSearch();
    search->refreshData(false, false, true);
    const auto distances = [search]() -> QList<int> {
                             QList<int> result;
                             SqlModel *model = search->controller->getSqlModel();
                             for(int i = 0; i < model->rowCount(); i++)
                             {
                               const SqlRecord record = model->record(i);
                               if(record.valueStr("aircraft_name") == QLatin1String("FILTERTEST"))
                                 result.append(qRound(record.valueFloat("distance")));
                             }
                             std::sort(result.begin(), result.end());
                             return result;
                           };
    QCOMPARE(distances(), QList<int>({40, 60, 120}));

    QSpinBox *minimum = NavApp::getMainUi()->spinBoxLogdataMinDist, *maximum = NavApp::getMainUi()->spinBoxLogdataMaxDist;
    minimum->setValue(100);
    const QList<int> above = distances();
    minimum->setValue(minimum->minimum());
    maximum->setValue(200);
    const QList<int> below = distances();
    search->resetSearch();
    KNOWN_BUG("Minimum distance is not converted from kilometer");
    QCOMPARE(above, QList<int>({60, 120}));
    KNOWN_BUG("Maximum distance is not converted from kilometer");
    QCOMPARE(below, QList<int>({40, 60}));
  }

  void logbookStatisticsHeaders()
  {
    addLogEntry([](SqlRecord& record) {
      record.setValue("aircraft_name", "N1");
      record.setValue("aircraft_type", "T1");
      record.setValue("aircraft_registration", "D-REG");
      record.setValue("distance", 60.);
    });
    const QHash<QString, QString> expected({
      {QStringLiteral("time"), QStringLiteral("Real")}, {QStringLiteral("simtime"), QStringLiteral("Simulator")},
      {QStringLiteral("aircraft_registration"), QStringLiteral("Registration")},
      {QStringLiteral("first_flight"), QStringLiteral("First")}, {QStringLiteral("last_flight"), QStringLiteral("Last")}
    });
    LogStatisticsDialog dialog(mainWindow(), NavApp::getLogdataController());
    dialog.show();
    QSet<QString> checked;
    QComboBox *groups = dialog.ui->comboBoxLogStatsGrouped;
    for(int i = 0; i < groups->count(); i++)
    {
      if(!groups->itemText(i).startsWith(QStringLiteral("Aircraft")))
        continue;
      groups->setCurrentIndex(i);
      dialog.groupChanged(i);
      for(int column = 0; column < dialog.model->columnCount(); column++)
      {
        const QString field = dialog.model->QSqlQueryModel::record().fieldName(column);
        const QString header = dialog.model->headerData(column, Qt::Horizontal).toString().simplified();
        if(expected.contains(field))
        {
          checked.insert(field);
          QVERIFY2(header.contains(expected.value(field), Qt::CaseInsensitive), qPrintable(groups->itemText(i) + ": " + field + " has header " + header));
        }
      }
    }
    dialog.hide();
    QCOMPARE(checked.size(), expected.size());
  }

  void logbookKeepsEmptyDate()
  {
    const int id = addLogEntry([](SqlRecord& record) {
      record.setNull("destination_time");
      record.setNull("destination_time_sim");
    });
    LogdataDialog dialog(mainWindow(), ld::EDIT_ONE);
    dialog.setRecord(NavApp::getLogdataController()->getLogEntryRecordById(id));
    dialog.ui->plainTextEditDescription->setPlainText(QStringLiteral("note"));
    dialog.dialogToRecord();
    KNOWN_BUG("Current time is saved instead of empty real time");
    QCOMPARE(dialog.getRecord().valueStr("destination_time"), QString());
    KNOWN_BUG("Current time is saved instead of empty simulator time");
    QCOMPARE(dialog.getRecord().valueStr("destination_time_sim"), QString());
  }

  void logbookFuelAsVolume()
  {
    const int id = addLogEntry([](SqlRecord& record) {
      record.setValue("trip_fuel", 1000.);
      record.setValue("used_fuel", 1000.);
      record.setValue("block_fuel", 1000.);
      record.setValue("is_jetfuel", 1);
    });
    LogdataDialog dialog(mainWindow(), ld::EDIT_ONE);
    dialog.setRecord(NavApp::getLogdataController()->getLogEntryRecordById(id));
    QComboBox *unit = dialog.ui->comboBoxFuelUnits;
    unit->setCurrentIndex(unit->currentIndex() == 0 ? 1 : 0);
    dialog.dialogToRecord();
    KNOWN_BUG("Gallons are saved as lbs");
    QVERIFY2(std::abs(dialog.getRecord().valueFloat("trip_fuel") - 1000.f) < 10.f,
             qPrintable(dialog.getRecord().valueStr("trip_fuel")));
  }

  // Weather ===============================================================================
  void metarNosigIsNotCavok()
  {
    QVERIFY(parseMetar(QStringLiteral("EDDF 121250Z 24005KT CAVOK 15/05 Q1013 NOSIG")).getCavok());
    KNOWN_BUG("NOSIG is used like CAVOK");
    QVERIFY(!parseMetar(QStringLiteral("EDDF 121250Z 24005KT 0200 FG OVC001 05/05 Q1013 NOSIG")).getCavok());
  }

  void interpolatedWeather_data()
  {
    QTest::addColumn<QString>("weather");
    QTest::addColumn<QString>("rules");
    QTest::newRow("CAVOK") << QStringLiteral("24010KT CAVOK") << QStringLiteral("VFR");
    QTest::newRow("overcast") << QStringLiteral("24010KT 5000 OVC010") << QStringLiteral("IFR");
  }

  void interpolatedWeather()
  {
    QFETCH(QString, weather);
    QFETCH(QString, rules);
    QStringList texts;
    for(const char *ident : {"EDDF", "EDDS", "EDDN"})
      texts.append(QString::fromLatin1(ident) + QStringLiteral(" 121250Z ") + weather + QStringLiteral(" 15/05 Q1013"));
    QCOMPARE(mergeMetars(texts).getFlightRulesString(), rules);
  }

  /* Unknown wind is not calm */
  void interpolatedUnknownWind()
  {
    const MetarParser merged = mergeMetars({QStringLiteral("EDDF 121250Z /////KT 9999 OVC010 15/05 Q1013"),
                                            QStringLiteral("EDDS 121250Z /////KT 9999 OVC010 15/05 Q1013")});
    QVERIFY(!merged.getMetarString().contains(QStringLiteral("00000KT")));
  }

  void weatherTimeLabel_data()
  {
    QTest::addColumn<int>("source");
    QTest::addColumn<QString>("label");
    QTest::newRow("real") << 0 << QStringLiteral("Real Time");
    QTest::newRow("simulator") << 1 << QStringLiteral("Simulator Time");
  }

  void weatherTimeLabel()
  {
    using namespace atools::fs::sc;
    using atools::util::Prop;
    QFETCH(int, source);
    QFETCH(QString, label);

    auto& aircraft = const_cast<SimConnectData&>(NavApp::getMapWidgetGui()->getScreenIndex()->getSimConnectData()).getUserAircraft();
    aircraft.properties.addProp(Prop(PROP_WEATHER_SOURCE, static_cast<int>(WEATHER_SOURCE_REAL_WEATHER)));
    aircraft.properties.addProp(Prop(PROP_WEATHER_TIME_SOURCE, source));

    const map::MapAirport ap = airport(QStringLiteral("EDDF"));
    const QDateTime time = QDateTime::currentDateTimeUtc().addSecs(-60);
    atools::fs::weather::Metar metar(QStringLiteral("EDDF"), ap.position, time,
                                     QStringLiteral("EDDF ") + time.toString(QStringLiteral("ddHHmm")) +
                                     QStringLiteral("Z 24010KT 9999 FEW030 10/05 Q1015"));
    metar.parseAll(false);
    atools::util::HtmlBuilder html(QColor(Qt::white), QColor(Qt::lightGray));
    HtmlInfoBuilder(QueryManager::instance()->getQueriesGui(), true, false, false, false).
    decodedMetar(html, ap, map::MapAirport(), metar, false, atools::fs::weather::STATION, false);
    aircraft.properties.clear();
    QVERIFY(html.getHtml().contains(label));
  }

  // Scenery library, airspaces and online networks ===============================================================
  void xplaneParkingTypes()
  {
    using namespace atools::fs;
    const QString name = QStringLiteral("GUITESTXP");
    SqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    SqlDatabase db(name);
    db.setDatabaseName(dir.filePath(QStringLiteral("xplane.sqlite")));
    db.open();
    {
      NavDatabaseOptions options;
      NavDatabaseErrors errors;
      NavDatabase(options, db, &errors, QStringLiteral("test")).createSchema();
      SqlQuery(&db).exec(QStringLiteral("PRAGMA foreign_keys = OFF"));

      ProgressHandler progress;
      common::AirportIndex index;
      common::MagDecReader magdec;
      magdec.readFromWmm();
      db::CountryUpdater countries(QString(), false);
      xp::XpAirportReader reader(db, &index, options, &progress, &errors);
      xp::XpReaderContext context;
      context.magDecReader = &magdec;
      context.countryUpdater = &countries;
      context.fileVersion = 1100;
      context.curFileId = 1;
      context.fileName = context.filePath = QStringLiteral("apt.dat");
      context.localPath = QStringLiteral("test");
      for(const char *line : {"1 100 1 0 XTST Test Airport", "1302 icao_code XTST",
                              "100 45.00 1 0 0.25 1 2 0 09 50.0 8.0 0 0 3 0 0 0 27 50.0 8.03 0 0 3 0 0 0",
                              "1300 50.001 8.01 90 gate jets Gate 1", "1300 50.002 8.01 90 gate heavy Gate 2",
                              "1300 50.003 8.01 90 hangar props Hangar 1", "1300 50.004 8.01 90 tie-down props Tie 1"})
      {
        context.lineNumber++;
        reader.read(QString::fromLatin1(line).split(QLatin1Char(' ')), context);
      }
      reader.finish(context);
    }
    QCOMPARE(count(&db, QStringLiteral("select num_parking_gate from airport")), 2);
    QCOMPARE(count(&db, QStringLiteral("select count(1) from parking")), 4);
    QCOMPARE(count(&db, QStringLiteral("select count(1) from parking where type is null or type = ''")), 0);
    db.close();
  }

  void airspaceFileError()
  {
    atools::fs::userdata::AirspaceReaderOpenAir reader(NavApp::getDatabaseUserAirspace());
    reader.filename = QStringLiteral("demo.txt");
    reader.lineNumber = 42;
    QString message;
    try
    {
      reader.mid({QStringLiteral("V"), QStringLiteral("X=1")}, 5, false);
    }
    catch(std::exception& e)
    {
      message = QString::fromUtf8(e.what());
    }
    QVERIFY2(message.contains(QStringLiteral("Index: 5, size: 2")), qPrintable(message));
  }

  /* Simulator data nearest to the time of the online data has to be used */
  void onlineDataNearestPacket_data()
  {
    QTest::addColumn<QList<int> >("packets");
    QTest::addColumn<int>("nearest");
    QTest::newRow("before") << QList<int>({-60, -5, 50, 100}) << -5;
    QTest::newRow("after") << QList<int>({-60, -40, 10, 30}) << 10;
    QTest::newRow("all before") << QList<int>({-60, -20, -2}) << -2;
  }

  void onlineDataNearestPacket()
  {
    QFETCH(QList<int>, packets);
    QFETCH(int, nearest);
    OptionData::instanceInternal().flags.setFlag(opts::ONLINE_REMOVE_SHADOW, true);
    OnlinedataController *controller = NavApp::getOnlinedataController();
    const QDateTime time = QDateTime::currentDateTimeUtc();
    controller->manager->whazzup->updateTimestamp = time;
    controller->currentDataPacketMap.clear();
    for(int seconds : std::as_const(packets))
      controller->currentDataPacketMap.insert(time.addSecs(seconds), atools::fs::sc::SimConnectData());
    controller->updateShadowIndex();
    // All older packets are removed
    const qint64 first = time.secsTo(controller->currentDataPacketMap.firstKey());
    controller->currentDataPacketMap.clear();
    QCOMPARE(first, static_cast<qint64>(nearest));
  }
};

QObject *createBugTest()
{
  return new BugTest;
}

#include "bugtest.moc"
