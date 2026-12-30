/*****************************************************************************
* Compares results of search, flight plan calculation, logbook, weather and map with known values.
*
* Uses the scenery library which is created by run_guitest.py for the scenario "results". Expected values are
* either given by the test data or calculated here with own simple formulas and not with functions of the program.
*****************************************************************************/

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "app/navapp.h"
#include "common/mapresult.h"
#include "common/unit.h"
#include "fs/perf/aircraftperf.h"
#include "fs/userdata/logdatamanager.h"
#include "fs/weather/metar.h"
#include "fs/weather/metarindex.h"
#include "fs/weather/metarparser.h"
#include "fs/weather/noaaweatherdownloader.h"
#include "geo/coordinateconverter.h"
#include "gui/mainwindow.h"
#include "logbook/logdatacontroller.h"
#include "logbook/logstatisticsdialog.h"
#include "mapgui/mapscreenindex.h"
#include "mapgui/mapwidget.h"
#include "options/optiondata.h"
#include "perf/aircraftperfcontroller.h"
#include "query/airportquery.h"
#include "query/querymanager.h"
#include "route/routealtitude.h"
#include "route/routecalcdialog.h"
#include "route/routecontroller.h"
#include "search/airportsearch.h"
#include "search/logdatasearch.h"
#include "search/navsearch.h"
#include "search/searchcontroller.h"
#include "search/sqlcontroller.h"
#include "search/sqlmodel.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"
#include "sql/sqltransaction.h"
#include "track/trackmanager.h"
#include "track/tracktypes.h"
#include "ui_logstatisticsdialog.h"
#include "ui_mainwindow.h"
#include "ui_routecalcdialog.h"
#include "weather/weatherreporter.h"
#include "weather/windreporter.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>

#include <cmath>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::fs::weather::MetarIndex;
using atools::fs::weather::MetarParser;
using atools::geo::Pos;
using atools::sql::SqlQuery;
using atools::sql::SqlRecord;

namespace {

constexpr double RAD = 3.14159265358979323846 / 180.;

/* Great circle distance on a sphere having a radius of 6371 km */
double distanceNm(const Pos& p1, const Pos& p2)
{
  const double lat1 = p1.getLatY() * RAD, lat2 = p2.getLatY() * RAD, lon = (p2.getLonX() - p1.getLonX()) * RAD;
  const double a = std::pow(std::sin((lat2 - lat1) / 2.), 2.) + std::cos(lat1) * std::cos(lat2) * std::pow(std::sin(lon / 2.), 2.);
  return 2. * 6371. / 1.852 * std::asin(std::min(1., std::sqrt(a)));
}

double initialCourse(const Pos& p1, const Pos& p2)
{
  const double lat1 = p1.getLatY() * RAD, lat2 = p2.getLatY() * RAD, lon = (p2.getLonX() - p1.getLonX()) * RAD;
  const double course = std::atan2(std::sin(lon) * std::cos(lat2),
                                   std::cos(lat1) * std::sin(lat2) - std::sin(lat1) * std::cos(lat2) * std::cos(lon)) / RAD;
  return course < 0. ? course + 360. : course;
}

#define COMPARE_NEAR(actual, expected, tolerance) \
        do { \
          const double is = (actual), should = (expected); \
          QVERIFY2(std::abs(is - should) <= (tolerance), \
                   qPrintable(QStringLiteral(#actual " is %1 instead of %2").arg(is).arg(should))); \
        } while(false)

RouteController *routeController()
{
  return NavApp::getRouteController();
}

const Route& route()
{
  return routeController()->getRouteConst();
}

map::MapAirport airport(const QString& ident)
{
  return QueryManager::instance()->getQueriesGui()->getAirportQuerySim()->getAirportByIdent(ident);
}

void setUnits(opts::UnitDist dist, opts::UnitShortDist shortDist, opts::UnitAlt alt)
{
  OptionData& options = OptionData::instanceInternal();
  options.unitDist = dist;
  options.unitShortDist = shortDist;
  options.unitAlt = alt;
  Unit::optionsChanged(optc::OPTION_CHANGE_ALL);
}

/* Identifiers of all rows in table as shown to the user */
QStringList rows(const SearchBaseTable *search, const QString& column = QStringLiteral("ident"))
{
  QStringList result;
  search->controller->loadAllRows();
  const int size = search->controller->view->model()->rowCount();
  for(int i = 0; i < size; i++)
    result.append(search->controller->getRawData(i, column).toString());
  return result;
}

QStringList sorted(QStringList list)
{
  list.sort();
  return list;
}

/* Prints whole lists if they are different */
#define COMPARE_LISTS(actual, expected) QCOMPARE((actual).join(QLatin1Char(' ')), (expected).join(QLatin1Char(' ')))

QStringList words(const QString& text)
{
  return text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

QStringList routeIdents()
{
  QStringList result;
  for(int i = 0; i < route().size(); i++)
    result.append(route().value(i).getIdent());
  return result;
}

MetarParser parseMetar(const QString& text)
{
  MetarParser parser(text);
  parser.parse();
  return parser;
}

} // namespace

// ==============================================================================================
class ResultTest :
  public QObject
{
  Q_OBJECT

private:
  Ui::MainWindow *ui = nullptr;
  AirportSearch *airportSearch = nullptr;
  NavSearch *navSearch = nullptr;
  QHash<QString, Pos> airports;
  QTemporaryDir dir;

  static bool loadRoute(const QString& text)
  {
    routeController()->loadFlightplanRouteStrCmdOrDataExchange(text);
    return routeIdents() == words(text);
  }

  /* Climb 500 feet per NM, descent 300 feet per NM */
  static void setPerformance()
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
    perf->setTaxiFuel(3.f);
    perf->setReserveFuel(15.f);
    perf->setExtraFuel(7.f);
    perf->setContingencyFuel(10.f);
  }

  void setAltitude(int feet)
  {
    ui->spinBoxRouteAlt->setValue(feet);
    routeController()->route.setCruiseAltitudeFt(feet);
    routeController()->aircraftPerformanceChanged();
  }

  void setWind(int direction, int speed, int altitude)
  {
    ui->actionMapShowWindManual->trigger();
    ui->spinBoxAircraftPerformanceWindDirection->setValue(direction);
    ui->spinBoxAircraftPerformanceWindSpeed->setValue(speed);
    ui->spinBoxAircraftPerformanceWindAlt->setValue(altitude);
    NavApp::getWindReporter()->updateManualRouteWinds();
    routeController()->aircraftPerformanceChanged();
  }

private slots:
  void initTestCase()
  {
    ui = NavApp::getMainUi();
    airportSearch = NavApp::getSearchController()->getAirportSearch();
    navSearch = NavApp::getSearchController()->getNavSearch();
    QVERIFY(dir.isValid());

    SqlQuery query(QStringLiteral("select ident, lonx, laty from airport"), NavApp::getDatabaseSim());
    query.exec();
    while(query.next())
      airports.insert(query.valueStr(0), Pos(query.valueFloat(1), query.valueFloat(2)));
    QCOMPARE(airports.size(), 17);

    // Options have to be visible to be used
    ui->dockWidgetSearch->show();
    ui->dockWidgetSearch->raise();
    ui->actionAirportSearchShowAllOptions->setChecked(true);
    ui->actionNavSearchShowAllOptions->setChecked(true);
    setPerformance();
  }

  void init()
  {
    setUnits(opts::DIST_NM, opts::DIST_SHORT_FT, opts::ALT_FT);
    ui->actionMapShowWindDisabled->trigger();
    airportSearch->resetSearch();
    ui->tabWidgetSearch->setCurrentWidget(ui->tabNavIdSearch);
    navSearch->resetSearch();
    ui->tabWidgetSearch->setCurrentWidget(ui->tabAirportSearch);
    shownDialogTexts.clear();
  }

  void cleanup()
  {
    QTRY_VERIFY(QApplication::activeModalWidget() == nullptr);
    setUnits(opts::DIST_NM, opts::DIST_SHORT_FT, opts::ALT_FT);
  }

  // Search ===============================================================================
  void airportText_data()
  {
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("expected");
    QTest::newRow("part of ident") << "EDD" << "EDDF EDDK EDDM EDDN EDDS";
    QTest::newRow("lower case") << "eddf" << "EDDF";
    QTest::newRow("quote character") << "O'Hare" << "KORD";
    QTest::newRow("percent character") << "100%" << "TSTA";
    QTest::newRow("underscore") << "Under_" << "TSTB";
    QTest::newRow("umlaut") << QStringLiteral("K\u00f6ln") << "EDDK";
    QTest::newRow("IATA code") << "AMS" << "EHAM";
    QTest::newRow("two words") << "EDDF KORD" << "EDDF KORD";
    QTest::newRow("exact") << "\"EDDF\"" << "EDDF";
    QTest::newRow("exact but only a part") << "\"EDD\"" << "";
    QTest::newRow("exact having space") << "\"Date line east\"" << "DLEA";
    QTest::newRow("placeholder at end") << "\"TST*\"" << "TSTA TSTB TSTC";
    QTest::newRow("placeholder at start") << "\"*FA\"" << "NSFA";
    QTest::newRow("country") << "Fiji" << "NFFN";
    QTest::newRow("nothing") << "ZZZZ" << "";
    QTest::newRow("spaces") << "  EDDF  " << "EDDF";
    QTest::newRow("backslash") << "\\" << "";
  }

  void airportText()
  {
    QFETCH(QString, text);
    QFETCH(QString, expected);
    ui->comboBoxAirportTextSearch->setCurrentText(text);
    COMPARE_LISTS(sorted(rows(airportSearch)), words(expected));
    QCOMPARE(airportSearch->getTotalRowCount(), static_cast<int>(words(expected).size()));
    ui->comboBoxAirportTextSearch->setCurrentText(QString());
    QCOMPARE(rows(airportSearch).size(), airports.size());
  }

  void airportFilters_data()
  {
    using Function = std::function<void(Ui::MainWindow *)>;
    QTest::addColumn<Function>("set");
    QTest::addColumn<QString>("expected");
    QTest::addColumn<bool>("limitBug");
    const auto add = [](const char *name, const Function& set, const char *expected, bool limitBug = false) {
                       QTest::newRow(name) << set << QString::fromLatin1(expected) << limitBug;
                     };
    add("military", [](Ui::MainWindow *w) {w->checkBoxAirportMilSearch->setCheckState(Qt::Checked);}, "TSTB");
    add("closed", [](Ui::MainWindow *w) {w->checkBoxAirportClosedSearch->setCheckState(Qt::Checked);}, "TSTC");
    add("not lighted", [](Ui::MainWindow *w) {w->checkBoxAirportLightSearch->setCheckState(Qt::Unchecked);}, "TSTA");
    add("procedures", [](Ui::MainWindow *w) {w->checkBoxAirportApprSearch->setCheckState(Qt::Checked);}, "EDDF");
    add("rating three stars", [](Ui::MainWindow *w) {w->comboBoxAirportRatingSearch->setCurrentIndex(3);}, "EDDK EHAM KORD");
    add("rating five stars", [](Ui::MainWindow *w) {w->comboBoxAirportRatingSearch->setCurrentIndex(5);}, "KORD");
    add("maximum runway", [](Ui::MainWindow *w) {w->spinBoxAirportRunwaysMaxSearch->setValue(3000);}, "TSTA TSTB", true);
    add("runway range", [](Ui::MainWindow *w) {
      w->spinBoxAirportRunwaysMinSearch->setValue(3000);
      w->spinBoxAirportRunwaysMaxSearch->setValue(4500);
    }, "TSTB TSTC");
    add("minimum altitude", [](Ui::MainWindow *w) {w->spinBoxAirportAltitudeMinSearch->setValue(6000);}, "TSTB TSTC", true);
    add("below sea level", [](Ui::MainWindow *w) {w->spinBoxAirportAltitudeMaxSearch->setValue(-1);}, "EHAM");
    // 3000 feet are 914 meter and 6000 feet are 1829 meter
    add("runway in meter", [](Ui::MainWindow *w) {
      setUnits(opts::DIST_NM, opts::DIST_SHORT_METER, opts::ALT_FT);
      w->spinBoxAirportRunwaysMaxSearch->setValue(1000);
    }, "TSTA TSTB");
    add("altitude in meter", [](Ui::MainWindow *w) {
      setUnits(opts::DIST_NM, opts::DIST_SHORT_FT, opts::ALT_METER);
      w->spinBoxAirportAltitudeMinSearch->setValue(1800);
    }, "TSTB TSTC");
    add("city and rating", [](Ui::MainWindow *w) {
      w->lineEditAirportCountrySearch->setText(QStringLiteral("Germany"));
      w->comboBoxAirportRatingSearch->setCurrentIndex(3);
    }, "EDDK");
    add("exclude name", [](Ui::MainWindow *w) {
      w->lineEditAirportNameSearch->setText(QStringLiteral("-Under_score"));
      w->spinBoxAirportRunwaysMaxSearch->setValue(4500);
    }, "TSTA TSTC", true);
  }

  void airportFilters()
  {
    QFETCH(std::function<void(Ui::MainWindow *)>, set);
    QFETCH(QString, expected);
    QFETCH(bool, limitBug);
    set(ui);
    if(limitBug)
      KNOWN_BUG("Airports having exactly the given minimum or maximum are not found if only one of both is set");
    COMPARE_LISTS(sorted(rows(airportSearch)), words(expected));
  }

  void airportSorting()
  {
    const QHeaderView *header = ui->tableViewAirportSearch->horizontalHeader();
    QStringList expected = sorted(airports.keys());
    COMPARE_LISTS(rows(airportSearch), expected); // Default order

    SqlModel *model = airportSearch->controller->getSqlModel();
    const auto column = [model](const char *name) -> int {return model->record().indexOf(QLatin1String(name));};
    QVERIFY(column("ident") >= 0 && column("ident") < header->count());
    ui->tableViewAirportSearch->sortByColumn(column("ident"), Qt::DescendingOrder);
    std::reverse(expected.begin(), expected.end());
    COMPARE_LISTS(rows(airportSearch), expected);

    ui->tableViewAirportSearch->sortByColumn(column("altitude"), Qt::DescendingOrder);
    COMPARE_LISTS(rows(airportSearch).mid(0, 3), words("TSTC TSTB TSTA"));
    ui->tableViewAirportSearch->sortByColumn(column("altitude"), Qt::AscendingOrder);
    QCOMPARE(rows(airportSearch).constFirst(), QStringLiteral("EHAM"));
    ui->tableViewAirportSearch->sortByColumn(column("ident"), Qt::AscendingOrder);
  }

  void airportDistance_data()
  {
    QTest::addColumn<float>("lonx");
    QTest::addColumn<float>("laty");
    QTest::addColumn<int>("minimum");
    QTest::addColumn<int>("maximum");
    QTest::newRow("Germany 100") << 8.57f << 50.03f << 0 << 100;
    QTest::newRow("Germany 200") << 8.57f << 50.03f << 0 << 200;
    QTest::newRow("Germany 50 to 200") << 8.57f << 50.03f << 50 << 200;
    QTest::newRow("Germany 5000") << 8.57f << 50.03f << 0 << 5000;
    QTest::newRow("everything") << 8.57f << 50.03f << 0 << 8000;
    QTest::newRow("west of date line") << 179.9f << -16.f << 0 << 200;
    QTest::newRow("east of date line") << -179.9f << -16.f << 0 << 700;
    QTest::newRow("far from date line") << 150.f << -16.f << 0 << 2500;
    QTest::newRow("equator") << 103.f << 0.f << 0 << 200;
    QTest::newRow("other side of pole") << 60.f << 88.5f << 0 << 300;
    QTest::newRow("reaches over pole") << 60.f << 85.f << 0 << 500;
  }

  void airportDistance()
  {
    QFETCH(float, lonx);
    QFETCH(float, laty);
    QFETCH(int, minimum);
    QFETCH(int, maximum);
    const Pos center(lonx, laty);
    NavApp::getMapWidgetGui()->changeSearchMark(center);
    ui->spinBoxAirportDistMinSearch->setValue(0);
    ui->spinBoxAirportDistMaxSearch->setValue(maximum);
    ui->spinBoxAirportDistMinSearch->setValue(minimum);
    ui->checkBoxAirportDistSearch->setChecked(true);

    QStringList expected;
    for(auto it = airports.constBegin(); it != airports.constEnd(); ++it)
    {
      const double distance = distanceNm(center, it.value());
      if(distance >= minimum && distance <= maximum)
        expected.append(it.key());
    }
    const QStringList found = rows(airportSearch);
    ui->checkBoxAirportDistSearch->setChecked(false);
    if(QByteArray(QTest::currentDataTag()).contains("date line"))
      KNOWN_BUG("Airports on the other side of the date line are not found");
    COMPARE_LISTS(sorted(found), sorted(expected));
    QCOMPARE(rows(airportSearch).size(), airports.size());
  }

  void airportDistanceDirectionAndUnit()
  {
    NavApp::getMapWidgetGui()->changeSearchMark(airports.value(QStringLiteral("TSTA")));
    ui->checkBoxAirportDistSearch->setChecked(true);
    COMPARE_LISTS(sorted(rows(airportSearch)), words("TSTA TSTB TSTC")); // 60 and 46 NM

    // All, north, east, south and west. TSTB is in the north and TSTC in the east.
    const QList<QPair<int, QString>> directions({{1, "TSTB"}, {2, "TSTC"}, {3, ""}, {4, ""}});
    for(const QPair<int, QString>& direction : directions)
    {
      ui->comboBoxAirportDistDirectionSearch->setCurrentIndex(direction.first);
      QStringList found = rows(airportSearch);
      found.removeAll(QStringLiteral("TSTA")); // Center has no direction
      COMPARE_LISTS(found, words(direction.second));
    }
    ui->comboBoxAirportDistDirectionSearch->setCurrentIndex(0);

    // 111 km and 85 km
    setUnits(opts::DIST_KM, opts::DIST_SHORT_FT, opts::ALT_FT);
    ui->spinBoxAirportDistMaxSearch->setValue(100);
    airportSearch->updateDistanceSearch();
    COMPARE_LISTS(sorted(rows(airportSearch)), words("TSTA TSTC"));
    ui->spinBoxAirportDistMaxSearch->setValue(120);
    COMPARE_LISTS(sorted(rows(airportSearch)), words("TSTA TSTB TSTC"));

    // Columns distance and heading
    QAbstractItemModel *model = ui->tableViewAirportSearch->model();
    const auto text = [this, model](const char *ident, const char *column) -> QString {
                        const int index = airportSearch->controller->getSqlModel()->record().indexOf(QLatin1String(column));
                        return model->index(rows(airportSearch).indexOf(QLatin1String(ident)), index).data().toString();
                      };
    COMPARE_NEAR(QLocale().toDouble(text("TSTB", "distance")), 111.2, 0.6);
    COMPARE_NEAR(QLocale().toDouble(text("TSTC", "distance")), 85.2, 0.6);
    COMPARE_NEAR(QLocale().toDouble(text("TSTC", "heading")), 90., 1.);
    ui->checkBoxAirportDistSearch->setChecked(false);
  }

  void nearestAirports()
  {
    AirportQuery *query = QueryManager::instance()->getQueriesGui()->getAirportQuerySim();
    const auto nearest = [query](const Pos& pos, float distance) -> QStringList {
                           QStringList idents;
                           for(const map::MapBase *base : *query->getNearestAirportObjects(pos, distance))
                           {
                             if(base->getType() == map::AIRPORT)
                               idents.append(base->asObj<map::MapAirport>().ident);
                           }
                           return sorted(idents);
                         };
    COMPARE_LISTS(nearest(airports.value("EDDF"), 85.f), words("EDDF EDDK EDDS"));
    KNOWN_BUG("Airports on the other side of the date line are not found");
    COMPARE_LISTS(nearest(airports.value("DLWE"), 50.f), words("DLEA DLWE"));
  }

  void navaids_data()
  {
    using Function = std::function<void(Ui::MainWindow *)>;
    QTest::addColumn<Function>("set");
    QTest::addColumn<QString>("expected");
    const auto add = [](const char *name, const Function& set, const char *expected) {
                       QTest::newRow(name) << set << QString::fromLatin1(expected);
                     };
    add("VOR", [](Ui::MainWindow *w) {w->comboBoxNavNavAidSearch->setCurrentIndex(1);}, "RV1 RV2 RV3 VOA");
    add("VOR and NDB", [](Ui::MainWindow *w) {w->comboBoxNavNavAidSearch->setCurrentIndex(2);}, "NDA RV1 RV2 RV3 VOA");
    add("NDB", [](Ui::MainWindow *w) {w->comboBoxNavNavAidSearch->setCurrentIndex(8);}, "NDA");
    add("ident", [](Ui::MainWindow *w) {w->comboBoxNavIcaoSearch->setCurrentText(QStringLiteral("WAY"));}, "WAYAA WAYBB WAYCC WAYDD");
    add("name", [](Ui::MainWindow *w) {w->lineEditNavNameSearch->setText(QStringLiteral("Test NDB"));}, "NDA");
    add("region and VOR", [](Ui::MainWindow *w) {
      w->lineEditNavRegionSearch->setText(QStringLiteral("ED"));
      w->comboBoxNavNavAidSearch->setCurrentIndex(1);
    }, "VOA");
    add("range", [](Ui::MainWindow *w) {w->spinBoxNavMaxRangeSearch->setValue(100);}, "RV1 RV2 RV3 VOA");
    // 130 NM are 241 km and 50 NM are 93 km
    add("range in kilometer", [](Ui::MainWindow *w) {
      setUnits(opts::DIST_KM, opts::DIST_SHORT_FT, opts::ALT_FT);
      w->spinBoxNavMaxRangeSearch->setValue(200);
    }, "RV1 RV2 RV3 VOA");
  }

  void navaids()
  {
    QFETCH(std::function<void(Ui::MainWindow *)>, set);
    QFETCH(QString, expected);
    ui->tabWidgetSearch->setCurrentWidget(ui->tabNavIdSearch);
    set(ui);
    const QStringList found = sorted(rows(navSearch));
    ui->tabWidgetSearch->setCurrentWidget(ui->tabAirportSearch);
    COMPARE_LISTS(found, words(expected));
  }

  // Flight plan ===============================================================================
  void calculateRoute_data()
  {
    QTest::addColumn<QString>("plan");
    QTest::addColumn<QString>("type");
    QTest::addColumn<int>("altitude");
    QTest::addColumn<bool>("noRnav");
    QTest::addColumn<QString>("airway"); // Empty if airways cannot be used
    const QString east = QStringLiteral("RSTA REND"), west = QStringLiteral("REND RSTA");
    QTest::newRow("shortest") << east << "all" << 10000 << false << "R1";
    QTest::newRow("shortest west") << west << "all" << 10000 << false << "R1";
    QTest::newRow("no RNAV low") << east << "all" << 10000 << true << "V1";
    QTest::newRow("no RNAV low west") << west << "all" << 10000 << true << "V1";
    QTest::newRow("no RNAV high") << east << "all" << 25000 << true << "J1";
    QTest::newRow("one way airway") << west << "all" << 25000 << true << "";
    QTest::newRow("below all airways") << east << "all" << 2000 << false << "";
    QTest::newRow("low airways") << east << "low" << 10000 << true << "V1";
    QTest::newRow("too high for low airways") << east << "low" << 20000 << true << "";
    QTest::newRow("high airways") << east << "high" << 25000 << true << "J1";
    QTest::newRow("too low for high airways") << east << "high" << 10000 << true << "";
  }

  void calculateRoute()
  {
    QFETCH(QString, plan);
    QFETCH(QString, type);
    QFETCH(int, altitude);
    QFETCH(bool, noRnav);
    QFETCH(QString, airway);
    QVERIFY(loadRoute(plan));

    RouteCalcDialog *dialog = routeController()->routeCalcDialog;
    dialog->ui->radioButtonRouteCalcFull->setChecked(true);
    dialog->ui->radioButtonRouteCalcAirway->setChecked(true);
    (type == QLatin1String("all") ? dialog->ui->radioButtonRouteCalcAirwayAll : type == QLatin1String("low") ?
     dialog->ui->radioButtonRouteCalcAirwayVictor : dialog->ui->radioButtonRouteCalcAirwayJet)->setChecked(true);
    dialog->ui->checkBoxRouteCalcAirwayNoRnav->setChecked(noRnav);
    dialog->ui->horizontalSliderRouteCalcAirwayPref->setValue(RouteCalcDialog::AIRWAY_WAYPOINT_PREF_MIN); // Airways only
    dialog->setCruisingAltitudeFt(altitude);
    routeController()->calculateRoute();

    QSet<QString> airways;
    for(int i = 0; i < route().size(); i++)
    {
      if(!route().value(i).getAirwayName().isEmpty())
        airways.insert(route().value(i).getAirwayName());
    }
    if(airway.isEmpty())
      QVERIFY2(airways.isEmpty(), qPrintable(routeIdents().join(QLatin1Char(' '))));
    else
    {
      QStringList expected;
      for(char c : {'A', 'B', 'C', 'D', 'E'})
        expected.append(airway + QLatin1Char(c));
      if(plan.startsWith(QLatin1String("REND")))
        std::reverse(expected.begin(), expected.end());
      expected.prepend(words(plan).constFirst());
      expected.append(words(plan).constLast());
      if(airway == QLatin1String("J1"))
        KNOWN_BUG("Last leg of a one way airway is not used");
      COMPARE_LISTS(routeIdents(), expected);
      QCOMPARE(airways, QSet<QString>({airway}));
      QCOMPARE(route().getCruiseAltitudeFt(), static_cast<float>(altitude));
    }
  }

  void calculateRadioRoute()
  {
    QVERIFY(loadRoute(QStringLiteral("RSTA REND")));
    RouteCalcDialog *dialog = routeController()->routeCalcDialog;
    dialog->ui->radioButtonRouteCalcRadio->setChecked(true);
    dialog->ui->checkBoxRouteCalcRadioNdb->setChecked(false);
    routeController()->calculateRoute();
    // Ranges of first and last VOR overlap
    COMPARE_LISTS(routeIdents(), words("RSTA RV1 RV3 REND"));

    routeController()->reverseRoute();
    COMPARE_LISTS(routeIdents(), words("REND RV3 RV1 RSTA"));
    routeController()->calculateDirect();
    COMPARE_LISTS(routeIdents(), words("REND RSTA"));
    dialog->ui->radioButtonRouteCalcAirway->setChecked(true);
  }

  /* Tracks following an airway get altitude and direction from this airway */
  void trackUsesAirway()
  {
    atools::track::Track track;
    track.name = QStringLiteral("A");
    track.type = atools::track::PACOTS;
    track.route = words("V1A V1 V1C");
    track.validFrom = QDateTime::currentDateTimeUtc().addDays(-1);
    track.validTo = QDateTime::currentDateTimeUtc().addDays(1);
    NavApp::getTrackManager()->loadTracks({track}, true);

    QStringList legs;
    {
      SqlQuery query(QStringLiteral("select from_waypoint_name, to_waypoint_name, airway_minimum_altitude, airway_maximum_altitude "
                                    "from track order by sequence_no"), NavApp::getDatabaseTrack());
      query.exec();
      while(query.next())
        legs.append(query.valueStr(0) + QLatin1Char('-') + query.valueStr(1) + QLatin1Char(':') + query.valueStr(2) +
                    QLatin1Char('-') + query.valueStr(3));
    }
    NavApp::getTrackManager()->clearTracks();
    KNOWN_BUG("Airways of tracks are not found");
    COMPARE_LISTS(legs, words("V1A-V1B:3000-17000 V1B-V1C:3000-17000"));
  }

  void distanceAndCourse_data()
  {
    QTest::addColumn<QString>("plan");
    QTest::newRow("short") << "EDDF EDDS EDDM";
    QTest::newRow("long") << "KORD EDDF";
    QTest::newRow("date line east") << "NFFN NSFA";
    QTest::newRow("date line west") << "NSFA NFFN";
    QTest::newRow("close to date line") << "DLWE DLEA";
    QTest::newRow("over pole") << "KORD POLE EDDF";
  }

  void distanceAndCourse()
  {
    QFETCH(QString, plan);
    const QStringList idents = words(plan);
    QVERIFY(loadRoute(idents.constFirst() + QLatin1Char(' ') + idents.constLast()));
    if(idents.size() == 3)
      routeController()->routeAdd(airport(idents.at(1)).id, atools::geo::EMPTY_POS, map::AIRPORT, 0);
    COMPARE_LISTS(routeIdents(), idents);

    double total = 0.;
    for(int i = 1; i < idents.size(); i++)
    {
      const Pos from = airports.value(idents.at(i - 1)), to = airports.value(idents.at(i));
      const double distance = distanceNm(from, to);
      total += distance;
      COMPARE_NEAR(route().value(i).getDistanceToNm(), distance, distance * 0.002 + 0.05);
      double difference = std::fmod(std::abs(route().value(i).getCourseStartTrue() - initialCourse(from, to)), 360.);
      difference = std::min(difference, 360. - difference);
      COMPARE_NEAR(difference, 0., 0.5);
    }
    COMPARE_NEAR(route().getTotalDistance(), total, total * 0.002 + 0.1);
  }

  void alternateIsNotPartOfDistance()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDM")));
    const float before = route().getTotalDistance();
    routeController()->routeAddAlternate(airport(QStringLiteral("EDDN")));
    COMPARE_LISTS(routeIdents(), words("EDDF EDDM EDDN"));
    COMPARE_NEAR(route().getTotalDistance(), before, 0.1);
    COMPARE_NEAR(route().value(2).getDistanceToNm(), distanceNm(airports.value("EDDM"), airports.value("EDDN")), 0.3);
  }

  void profileWithoutWind()
  {
    QVERIFY(loadRoute(QStringLiteral("RSTA REND")));
    setPerformance();
    setAltitude(10000);
    const RouteAltitude& altitude = route().getAltitudeLegs();
    const double total = distanceNm(airports.value("RSTA"), airports.value("REND"));
    const double climb = 10000. / 500., descent = 10000. / 300., cruise = total - climb - descent;
    COMPARE_NEAR(altitude.getTopOfClimbDistance(), climb, 0.2);
    COMPARE_NEAR(altitude.getTopOfDescentFromDestination(), descent, 0.2);
    COMPARE_NEAR(altitude.getClimbTime(), climb / 120., 0.005);
    COMPARE_NEAR(altitude.getCruiseTime(), cruise / 200., 0.005);
    COMPARE_NEAR(altitude.getDescentTime(), descent / 100., 0.005);

    const double trip = climb / 120. * 30. + cruise / 200. * 20. + descent / 100. * 10.;
    COMPARE_NEAR(altitude.getTripFuel(), trip, 0.2);
    const auto& perf = NavApp::getAircraftPerformance();
    COMPARE_NEAR(altitude.getContingencyFuel(perf), trip * 0.1, 0.1);
    COMPARE_NEAR(altitude.getBlockFuel(perf), trip * 1.1 + 3. + 15. + 7., 0.3);
    COMPARE_NEAR(altitude.getDestinationFuel(perf), trip * 0.1 + 15. + 7., 0.3);

    // Distance to destination
    COMPARE_NEAR(altitude.getAltitudeForDistance(total / 2.), 10000., 1.);
    COMPARE_NEAR(altitude.getAltitudeForDistance(descent / 2.), 5000., 50.);
    COMPARE_NEAR(altitude.getAltitudeForDistance(total - climb / 2.), 5000., 50.);
  }

  void profileWithWind_data()
  {
    QTest::addColumn<int>("direction");
    QTest::addColumn<double>("headwind");
    QTest::newRow("headwind") << 90 << 50.;
    QTest::newRow("tailwind") << 270 << -50.;
    QTest::newRow("crosswind") << 360 << 0.;
    QTest::newRow("from front and side") << 60 << 50. * std::cos(30. * RAD);
  }

  void profileWithWind()
  {
    QFETCH(int, direction);
    QFETCH(double, headwind);
    QVERIFY(loadRoute(QStringLiteral("RSTA REND")));
    setPerformance();
    setAltitude(10000);
    setWind(direction, 50, 10000);
    const RouteAltitude& altitude = route().getAltitudeLegs();
    const double crosswind = std::sqrt(2500. - headwind * headwind);
    const double speed = std::sqrt(200. * 200. - crosswind * crosswind) - headwind;
    COMPARE_NEAR(altitude.getCruiseHeadWind(), headwind, 0.5);
    COMPARE_NEAR(altitude.getCruiseSpeedWindCorrected(), speed, 0.5);
    COMPARE_NEAR(altitude.getCruiseDistance() / altitude.getCruiseTime(), speed, 0.5);
    // Half of the wind on average in climb
    const double climbCross = crosswind / 2.;
    const double climbSpeed = std::sqrt(120. * 120. - climbCross * climbCross) - headwind / 2.;
    COMPARE_NEAR(altitude.getTopOfClimbDistance(), climbSpeed / 6., 0.7);
    COMPARE_NEAR(altitude.getTravelTimeHours(), altitude.getClimbTime() + altitude.getCruiseTime() + altitude.getDescentTime(), 0.001);
    QVERIFY(!altitude.hasUnflyableLegs());
  }

  void windInterpolation()
  {
    setWind(90, 60, 10000);
    WindReporter *reporter = NavApp::getWindReporter();
    for(const Pos& pos : {Pos(8.5f, 50.f), Pos(0.f, 0.1f), Pos(179.99f, -16.f), Pos(-179.5f, 10.5f), Pos(30.f, 89.7f), Pos(30.f, -89.7f)})
    {
      for(const auto& level : QList<QPair<float, float>>({{0.f, 0.f}, {2500.f, 15.f}, {5000.f, 30.f}, {10000.f, 60.f}, {30000.f, 60.f}}))
      {
        const atools::grib::Wind wind = reporter->getWindForPosRoute(pos.alt(level.first));
        COMPARE_NEAR(wind.speed, level.second, 0.1);
        if(level.second > 0.f)
          COMPARE_NEAR(wind.dir, 90., 0.1);
      }
    }
  }

  void windTooStrong()
  {
    QVERIFY(loadRoute(QStringLiteral("RSTA REND")));
    setPerformance();
    setAltitude(10000);
    setWind(90, 250, 10000);
    QVERIFY(route().getAltitudeLegs().hasUnflyableLegs());
  }

  // Logbook ===============================================================================
  void logbook()
  {
    atools::fs::userdata::LogdataManager *manager = NavApp::getLogdataManager();
    atools::sql::SqlDatabase *db = manager->getDatabase();
    {
      atools::sql::SqlTransaction transaction(db);
      SqlQuery(db).exec(QStringLiteral("delete from logbook"));
      const auto add = [manager](const char *from, const char *to, double distance, int minutes, const char *type, const QString& text) {
                         const QDateTime start(QDate(2026, 5, 1), QTime(23, 0));
                         SqlRecord record = manager->getEmptyRecord();
                         record.setValue("departure_ident", from);
                         record.setValue("departure_name", from);
                         record.setValue("destination_ident", to);
                         record.setValue("destination_name", to);
                         record.setValue("departure_time", start);
                         record.setValue("destination_time", start.addSecs(minutes * 60));
                         record.setValue("departure_time_sim", start);
                         record.setValue("destination_time_sim", start.addSecs(minutes * 120));
                         record.setValue("distance", distance);
                         record.setValue("distance_flown", distance + 10.);
                         record.setValue("aircraft_type", type);
                         record.setValue("aircraft_name", type);
                         record.setValue("aircraft_registration", "D-TEST");
                         record.setValue("simulator", "Test");
                         record.setValue("description", text);
                         manager->insertOneRecord(record);
                       };
      add("EDDF", "EDDM", 160., 60, "C172", QStringLiteral("Quote \" and 'x', comma; semicolon"));
      add("EDDM", "EDDF", 170., 90, "C172", QStringLiteral("Line 1\nLine 2\n\nLine 4 \u041f\u0440\u0438\u0432\u0435\u0442"));
      add("EDDF", "KORD", 3770., 540, "B738", QStringLiteral("Percent % and backslash \\"));
      transaction.commit();
    }

    float total, maximum, average;
    manager->getFlightStatsDistance(total, maximum, average);
    COMPARE_NEAR(total, 4100., 0.01);
    COMPARE_NEAR(maximum, 3770., 0.01);
    COMPARE_NEAR(average, 4100. / 3., 0.01);
    float simTotal, simMaximum, simAverage;
    manager->getFlightStatsTripTime(maximum, average, total, simMaximum, simAverage, simTotal);
    COMPARE_NEAR(maximum, 9., 0.001);
    COMPARE_NEAR(average, 11.5 / 3., 0.001);
    COMPARE_NEAR(total, 11.5, 0.001);
    COMPARE_NEAR(simTotal, 23., 0.001);
    int departures, destinations;
    manager->getFlightStatsAirports(departures, destinations);
    QCOMPARE(departures, 2);
    QCOMPARE(destinations, 3);

    // First row of each list in the statistics window as "column=value"
    const QHash<QString, QString> expected({
      {"Top airports", "3|EDDF|EDDF"}, {"Top departure airports", "2|EDDF|EDDF"}, {"Longest flights by distance", "3770|EDDF|EDDF|KORD"},
      {"Longest flights by simulator time", "18|EDDF|EDDF|KORD"}, {"Longest flights by real time", "9|EDDF|EDDF|KORD"},
      {"Aircraft usage by type", "2|Test|330|2.5|5|C172"}, {"Aircraft usage by registration", "3|Test|4100|11.5|23|D-TEST"}});
    LogStatisticsDialog dialog(NavApp::getMainWindow(), NavApp::getLogdataController());
    dialog.show();
    QComboBox *groups = dialog.ui->comboBoxLogStatsGrouped;
    int found = 0;
    for(int i = 0; i < groups->count(); i++)
    {
      groups->setCurrentIndex(i);
      dialog.groupChanged(i);
      QVERIFY2(dialog.model->rowCount() > 0, qPrintable(groups->itemText(i)));
      const QString should = expected.value(groups->itemText(i));
      if(should.isEmpty())
        continue;
      found++;
      QStringList is;
      for(int column = 0; column <= should.count(QLatin1Char('|')); column++)
      {
        const QVariant value = dialog.model->QSqlQueryModel::data(dialog.model->index(0, column), Qt::DisplayRole);
        bool ok = false;
        const double number = value.toDouble(&ok);
        is.append(ok ? QString::number(number, 'g', 6) : value.toString());
      }
      QCOMPARE(groups->itemText(i) + ": " + is.join(QLatin1Char('|')), groups->itemText(i) + ": " + should);
    }
    dialog.hide();
    QCOMPARE(found, expected.size());

    // Total distance flown of the Boeing is 3780 NM
    setUnits(opts::DIST_KM, opts::DIST_SHORT_FT, opts::ALT_FT);
    LogStatisticsDialog dialogKm(NavApp::getMainWindow(), NavApp::getLogdataController());
    dialogKm.show();
    dialogKm.groupChanged(dialogKm.ui->comboBoxLogStatsGrouped->count() - 1);
    QCOMPARE(dialogKm.model->QSqlQueryModel::data(dialogKm.model->index(0, 0)).toString(), QStringLiteral("C172"));
    const double distance = dialogKm.model->QSqlQueryModel::data(dialogKm.model->index(1, 5)).toDouble();
    const QString header = dialogKm.model->headerData(5, Qt::Horizontal).toString();
    dialogKm.hide();
    KNOWN_BUG("Distance is always shown in nautical miles");
    COMPARE_NEAR(distance, 3780. * 1.852, 1.);
    KNOWN_BUG("Unit of distance is missing");
    QVERIFY2(header.contains(QStringLiteral("km")), qPrintable(header));
    setUnits(opts::DIST_NM, opts::DIST_SHORT_FT, opts::ALT_FT);

    // Search and order
    LogdataSearch *search = NavApp::getLogdataSearch();
    search->resetSearch();
    search->refreshData(false, false, true);
    ui->lineEditLogdataAirport->setText(QStringLiteral("KORD"));
    COMPARE_LISTS(rows(search, QStringLiteral("destination_ident")), words("KORD"));
    ui->lineEditLogdataAirport->setText(QStringLiteral("EDDM"));
    COMPARE_LISTS(sorted(rows(search, QStringLiteral("destination_ident"))), words("EDDF EDDM"));
    search->resetSearch();

    // Save and load
    const auto content = [db]() -> QStringList {
                           QStringList result;
                           SqlQuery query(QStringLiteral("select * from logbook order by logbook_id"), db);
                           query.exec();
                           while(query.next())
                           {
                             const SqlRecord record = query.record();
                             for(int i = 0; i < record.count(); i++)
                             {
                               if(record.fieldName(i) != QLatin1String("logbook_id"))
                                 result.append(record.fieldName(i) + QLatin1Char('=') + record.valueStr(i));
                             }
                           }
                           return result;
                         };
    QList<int> ids;
    SqlQuery query(QStringLiteral("select logbook_id from logbook order by logbook_id"), db);
    query.exec();
    while(query.next())
      ids.append(query.valueInt(0));
    query.finish();
    const QStringList before = content();
    const QString filename = dir.filePath(QStringLiteral("logbook.csv"));
    QCOMPARE(manager->exportCsv(filename, ids, true, true, true, true, false), 3);
    {
      atools::sql::SqlTransaction transaction(db);
      SqlQuery(db).exec(QStringLiteral("delete from logbook"));
      QCOMPARE(manager->importCsv(filename), 3);
      transaction.commit();
    }
    const QStringList after = content();
    QCOMPARE(after.size(), before.size());
    for(int i = 0; i < before.size(); i++)
      QCOMPARE(after.at(i), before.at(i));
  }

  // Weather ===============================================================================
  void metar_data()
  {
    QTest::addColumn<QString>("text");
    QTest::addColumn<double>("direction"); // -1 is variable
    QTest::addColumn<double>("speed");
    QTest::addColumn<double>("visibility"); // Meter
    QTest::addColumn<double>("temperature");
    QTest::addColumn<double>("dewpoint");
    QTest::addColumn<double>("pressure");
    QTest::addColumn<int>("rules");
    const int lifr = MetarParser::LIFR, ifr = MetarParser::IFR, mvfr = MetarParser::MVFR, vfr = MetarParser::VFR;
    QTest::newRow("normal") << "24010KT 9999 FEW030 10/05 Q1015" << 240. << 10. << 10000. << 10. << 5. << 1015. << vfr;
    QTest::newRow("gust") << "36015G25KT 9999 SCT040 M05/M12 Q0998" << 360. << 15. << 10000. << -5. << -12. << 998. << vfr;
    QTest::newRow("calm") << "00000KT 9999 SKC 20/18 Q1020" << 0. << 0. << 10000. << 20. << 18. << 1020. << vfr;
    QTest::newRow("variable") << "VRB03KT CAVOK 25/10 Q1013" << -1. << 3. << 10000. << 25. << 10. << 1013. << vfr;
    QTest::newRow("meter per second") << "09005MPS 9999 BKN050 01/M01 Q1030" << 90. << 9.72 << 10000. << 1. << -1. << 1030. << vfr;
    QTest::newRow("inch and miles") << "18020KT 10SM CLR 30/20 A2992" << 180. << 20. << 16093. << 30. << 20. << 1013.2 << vfr;
    QTest::newRow("fog") << "10002KT 0200 FG VV001 05/05 Q1025" << 100. << 2. << 200. << 5. << 5. << 1025. << lifr;
    QTest::newRow("ceiling 400") << "10002KT 9999 OVC004 05/04 Q1025" << 100. << 2. << 10000. << 5. << 4. << 1025. << lifr;
    QTest::newRow("ceiling 800") << "10002KT 9999 OVC008 05/04 Q1025" << 100. << 2. << 10000. << 5. << 4. << 1025. << ifr;
    QTest::newRow("ceiling 2000") << "10002KT 9999 BKN020 05/04 Q1025" << 100. << 2. << 10000. << 5. << 4. << 1025. << mvfr;
    QTest::newRow("low scattered") << "10002KT 9999 SCT004 05/04 Q1025" << 100. << 2. << 10000. << 5. << 4. << 1025. << vfr;
    QTest::newRow("half mile") << "10002KT 1/2SM CLR 05/04 A3000" << 100. << 2. << 805. << 5. << 4. << 1015.9 << lifr;
    QTest::newRow("two and a half miles") << "10002KT 2 1/2SM CLR 05/04 A3000" << 100. << 2. << 4023. << 5. << 4. << 1015.9 << ifr;
    QTest::newRow("four miles") << "10002KT 4SM CLR 05/04 A3000" << 100. << 2. << 6437. << 5. << 4. << 1015.9 << mvfr;
  }

  void metar()
  {
    QFETCH(QString, text);
    QFETCH(double, direction);
    QFETCH(double, speed);
    QFETCH(double, visibility);
    QFETCH(double, temperature);
    QFETCH(double, dewpoint);
    QFETCH(double, pressure);
    QFETCH(int, rules);
    const MetarParser parser = parseMetar(QStringLiteral("EDDF 151020Z ") + text);
    QVERIFY2(!parser.hasErrors(), qPrintable(parser.getErrors().join(QStringLiteral(" | "))));
    QCOMPARE(parser.getId(), QStringLiteral("EDDF"));
    QCOMPARE(parser.getDay(), 15);
    QCOMPARE(parser.getHour(), 10);
    QCOMPARE(parser.getMinute(), 20);
    QCOMPARE(parser.getWindDir(), static_cast<int>(direction));
    COMPARE_NEAR(parser.getWindSpeedKts(), speed, 0.05);
    if(parser.getCavok())
      QCOMPARE(text.contains(QLatin1String("CAVOK")), true); // Implies more than 10 km
    else
      COMPARE_NEAR(parser.getMinVisibility().getVisibilityMeter(), visibility, 5.);
    COMPARE_NEAR(parser.getTemperatureC(), temperature, 0.01);
    COMPARE_NEAR(parser.getDewpointDegC(), dewpoint, 0.01);
    COMPARE_NEAR(parser.getPressureMbar(), pressure, 0.1);
    QCOMPARE(static_cast<int>(parser.getFlightRules()), rules);
  }

  void metarStations_data()
  {
    QTest::addColumn<bool>("noaa");
    QTest::newRow("NOAA") << true;
    QTest::newRow("VATSIM") << false;
  }

  void metarStations()
  {
    QFETCH(bool, noaa);
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto line = [noaa](const char *ident, const QDateTime& time, const QString& weather) -> QString {
                        const QString metar = QLatin1String(ident) + time.toString(QStringLiteral(" ddHHmm")) + "Z " + weather + "\n";
                        return noaa ? time.toString(QStringLiteral("yyyy/MM/dd hh:mm")) + "\n" + metar + "\n" : metar;
                      };
    QString text;
    text += line("EDDF", now.addSecs(-600), QStringLiteral("27010KT 9999 SKC 10/05 Q1010"));
    text += line("EDDF", now.addSecs(-4200), QStringLiteral("09010KT 9999 SKC 01/00 Q1001")); // Older
    text += line("RSTA", now.addSecs(-600), QStringLiteral("09020KT 9999 SKC 10/05 Q1010"));
    text += line("REND", now.addSecs(-600), QStringLiteral("09040KT 9999 SKC 20/15 Q1020"));
    if(noaa)
      text += line("EDDF", now.addSecs(7200), QStringLiteral("18099KT 9999 SKC 40/00 Q1040")); // Time in the future

    MetarIndex index(noaa ? atools::fs::weather::NOAA : atools::fs::weather::FLAT);
    index.setFetchAirportCoords(&WeatherReporter::fetchAirportCoordinates, NavApp::getWeatherReporter());
    QTextStream stream(&text);
    index.read(stream, QStringLiteral("test"), false);
    QCOMPARE(index.numStationMetars(), 3);

    const auto& station = index.getMetar(QStringLiteral("EDDF"), airports.value("EDDF"));
    QVERIFY(station.hasStationMetar());
    COMPARE_NEAR(station.getStation().getTemperatureC(), 10., 0.01);

    // Center between two airports. All others are too far away.
    const auto& between = index.getMetar(QStringLiteral("XXXX"), Pos(103.f, 0.f));
    QVERIFY(!between.hasStationMetar());
    const MetarParser& interpolated = between.getMetarParserInterpolated();
    COMPARE_NEAR(interpolated.getTemperatureC(), 15., 1.);
    COMPARE_NEAR(interpolated.getPressureMbar(), 1015., 1.);
    COMPARE_NEAR(interpolated.getWindSpeedKts(), 30., 1.);
    COMPARE_NEAR(interpolated.getWindDir(), 90., 1.);

    // Close to the first airport
    const auto& nearest = index.getMetar(QStringLiteral("YYYY"), Pos(100.2f, 0.f));
    COMPARE_NEAR(nearest.getMetarParserNearest().getTemperatureC(), 10., 0.01);
    COMPARE_NEAR(nearest.getMetarParserInterpolated().getTemperatureC(), 10., 1.);
  }

  void bestRunway_data()
  {
    QTest::addColumn<QString>("wind");
    QTest::addColumn<QString>("runway");
    QTest::newRow("west") << "27015KT" << "27";
    QTest::newRow("east") << "07015KT" << "09";
    QTest::newRow("calm") << "00000KT" << "";
  }

  void bestRunway()
  {
    QFETCH(QString, wind);
    QFETCH(QString, runway);
    WeatherReporter *reporter = NavApp::getWeatherReporter();
    const QDateTime time = QDateTime::currentDateTimeUtc().addSecs(-600);
    QString text = time.toString(QStringLiteral("yyyy/MM/dd hh:mm\n")) + QStringLiteral("EDDF ") +
                   time.toString(QStringLiteral("ddHHmm")) + QStringLiteral("Z ") + wind + QStringLiteral(" 9999 SKC 10/05 Q1010\n");
    QTextStream stream(&text);
    reporter->noaaWeather->metarIndex->read(stream, QStringLiteral("test"), false);
    ui->actionMapShowWeatherNoaa->trigger();
    QTRY_COMPARE(NavApp::getMapWeatherSource(), map::WEATHER_SOURCE_NOAA);

    QString title, runways, source;
    reporter->getBestRunwaysTextShort(title, runways, source, airport(QStringLiteral("EDDF")));
    QCOMPARE(runways.remove(QLatin1Char('.')), runway);
    QVERIFY(!title.isEmpty());
  }

  // Map ===============================================================================
  void mapPositions_data()
  {
    QTest::addColumn<bool>("mercator");
    QTest::addColumn<float>("lonx");
    QTest::addColumn<float>("laty");
    QTest::addColumn<float>("distance");
    for(bool mercator : {true, false})
    {
      const QByteArray name = mercator ? "Mercator " : "globe ";
      QTest::newRow(QByteArray(name + "Germany").constData()) << mercator << 9.f << 49.5f << 200.f;
      QTest::newRow(QByteArray(name + "close").constData()) << mercator << 8.57f << 50.03f << 5.f;
      QTest::newRow(QByteArray(name + "world").constData()) << mercator << 9.f << 20.f << 5000.f;
      QTest::newRow(QByteArray(name + "date line").constData()) << mercator << 179.95f << -16.f << 50.f;
      QTest::newRow(QByteArray(name + "south").constData()) << mercator << -60.f << -45.f << 300.f;
    }
  }

  void mapPositions()
  {
    QFETCH(bool, mercator);
    QFETCH(float, lonx);
    QFETCH(float, laty);
    QFETCH(float, distance);
    (mercator ? ui->actionMapProjectionMercator : ui->actionMapProjectionSpherical)->trigger();
    MapWidget *map = NavApp::getMapWidgetGui();
    map->centerPosOnMap(Pos(lonx, laty));
    map->setDistanceToMap(distance, false);
    QTRY_VERIFY(distanceNm(map->getCenterPos(), Pos(lonx, laty)) < distance * 0.01);

    // Convert from screen to world and back
    const QPoint center = map->rect().center();
    for(const QPoint& point : {center, center + QPoint(80, 50), center + QPoint(-90, 40), center + QPoint(30, -70)})
    {
      const Pos pos = map->getGeoPos(point);
      QVERIFY(pos.isValid());
      const QPoint back = CoordinateConverter(map->viewport()).wToS(pos);
      QVERIFY2((back - point).manhattanLength() <= 3,
               qPrintable(QStringLiteral("%1,%2 instead of %3,%4").arg(back.x()).arg(back.y()).arg(point.x()).arg(point.y())));
    }
    QVERIFY(distanceNm(map->getGeoPos(center), Pos(lonx, laty)) < distance * 0.05);
    // North is up and east is right
    QVERIFY(map->getGeoPos(center + QPoint(0, -50)).getLatY() > map->getGeoPos(center + QPoint(0, 50)).getLatY());
    QVERIFY(std::sin((map->getGeoPos(center + QPoint(50, 0)).getLonX() - map->getGeoPos(center - QPoint(50, 0)).getLonX()) * RAD) > 0.);
  }

  void mapObjects_data()
  {
    QTest::addColumn<bool>("mercator");
    QTest::addColumn<float>("lonx");
    QTest::addColumn<float>("laty");
    QTest::addColumn<QString>("type");
    QTest::addColumn<QString>("ident");
    for(bool mercator : {true, false})
    {
      const QByteArray name = mercator ? "Mercator " : "globe ";
      QTest::newRow(QByteArray(name + "airport").constData()) << mercator << 8.57f << 50.03f << "airport" << "EDDF";
      QTest::newRow(QByteArray(name + "VOR").constData()) << mercator << 10.2f << 49.5f << "vor" << "VOA";
      QTest::newRow(QByteArray(name + "NDB").constData()) << mercator << 10.5f << 49.2f << "ndb" << "NDA";
      QTest::newRow(QByteArray(name + "waypoint").constData()) << mercator << 9.3f << 49.8f << "waypoint" << "WAYBB";
      QTest::newRow(QByteArray(name + "airway").constData()) << mercator << 9.12f << 49.86f << "airway" << "Y163";
      QTest::newRow(QByteArray(name + "airport east of date line").constData()) << mercator << -179.95f << -16.f << "airport" << "DLEA";
      QTest::newRow(QByteArray(name + "airport west of date line").constData()) << mercator << 179.9f << -16.f << "airport" << "DLWE";
      QTest::newRow(QByteArray(name + "nothing").constData()) << mercator << 8.0f << 49.f << "airport" << "";
    }
  }

  void mapObjects()
  {
    QFETCH(bool, mercator);
    QFETCH(float, lonx);
    QFETCH(float, laty);
    QFETCH(QString, type);
    QFETCH(QString, ident);
    routeController()->newFlightplan();
    (mercator ? ui->actionMapProjectionMercator : ui->actionMapProjectionSpherical)->trigger();
    for(QAction *action : {ui->actionMapShowVor, ui->actionMapShowNdb, ui->actionMapShowWp, ui->actionMapShowVictorAirways,
                           ui->actionMapShowAirports})
    {
      if(!action->isChecked())
        action->trigger();
    }

    // Object is not in the center
    MapWidget *map = NavApp::getMapWidgetGui();
    map->centerPosOnMap(Pos(lonx + (lonx < -179.f ? 359.97f : 0.03f), laty + 0.02f));
    map->setDistanceToMap(30., false);

    const auto find = [ = ]() -> QStringList {
                        map->repaint();
                        map::MapResult result;
                        map->getScreenIndex()->getAllNearest(map->getScreenPoint(Pos(lonx, laty)), 10, result, map::QUERY_NONE);
                        QStringList idents;
                        if(type == QLatin1String("airport"))
                          for(const auto& obj : std::as_const(result.airports))
                            idents.append(obj.ident);
                        else if(type == QLatin1String("vor"))
                          for(const auto& obj : std::as_const(result.vors))
                            idents.append(obj.ident);
                        else if(type == QLatin1String("ndb"))
                          for(const auto& obj : std::as_const(result.ndbs))
                            idents.append(obj.ident);
                        else if(type == QLatin1String("waypoint"))
                          for(const auto& obj : std::as_const(result.waypoints))
                            idents.append(obj.ident);
                        else
                          for(const auto& obj : std::as_const(result.airways))
                            idents.append(obj.name);
                        return idents;
                      };
    QTRY_COMPARE(find().join(QLatin1Char(' ')), ident);
  }

  /* Whole flight plan has to be visible also if crossing the date line */
  void mapShowsFlightPlan_data()
  {
    QTest::addColumn<bool>("mercator");
    QTest::addColumn<QString>("plan");
    for(bool mercator : {true, false})
    {
      const QByteArray name = mercator ? "Mercator " : "globe ";
      QTest::newRow(QByteArray(name + "Germany").constData()) << mercator << "EDDF EDDM";
      QTest::newRow(QByteArray(name + "Atlantic").constData()) << mercator << "KORD EDDF";
      QTest::newRow(QByteArray(name + "date line").constData()) << mercator << "NFFN NSFA";
      QTest::newRow(QByteArray(name + "date line west").constData()) << mercator << "NSFA NFFN";
    }
  }

  void mapShowsFlightPlan()
  {
    QFETCH(QString, plan);
    QVERIFY(loadRoute(plan));
    QFETCH(bool, mercator);
    (mercator ? ui->actionMapProjectionMercator : ui->actionMapProjectionSpherical)->trigger();
    MapWidget *map = NavApp::getMapWidgetGui();
    map->centerPosOnMap(Pos(60.f, 0.f));
    ui->actionRouteCenter->trigger();
    const Pos from = airports.value(words(plan).constFirst()), to = airports.value(words(plan).constLast());
    const auto point = [map](const Pos& pos) -> QPoint {return CoordinateConverter(map->viewport()).wToS(pos);};
    QTRY_VERIFY(!point(from).isNull() && map->rect().contains(point(from)));
    QTRY_VERIFY(!point(to).isNull() && map->rect().contains(point(to)));
    // Not much smaller than needed
    QVERIFY((point(from) - point(to)).manhattanLength() > map->width() / 5);
  }
};

QObject *createResultTest()
{
  return new ResultTest;
}

#include "resulttest.moc"
