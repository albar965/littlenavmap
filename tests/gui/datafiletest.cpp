/*****************************************************************************
* Tests import and export of userpoints, logbook and user airspaces and the installer for the X-Plane plugin.
*
* All files are created by the test in the output folder. Expected values are the ones written into these files.
*****************************************************************************/

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "airspace/airspacecontroller.h"
#include "app/navapp.h"
#include "connect/xpconnectinstaller.h"
#include "db/airspacedialog.h"
#include "db/databasemanager.h"
#include "exception.h"
#include "fs/userdata/logdatamanager.h"
#include "fs/userdata/userdatamanager.h"
#include "geo/calculations.h"
#include "gui/textdialog.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"
#include "sql/sqltransaction.h"
#include "ui_airspacedialog.h"
#include "ui_textdialog.h"
#include "util/fileoperations.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::sql::SqlDatabase;
using atools::sql::SqlQuery;
using atools::sql::SqlTransaction;
using atools::fs::userdata::LogdataManager;
using atools::fs::userdata::UserdataManager;

class DataFileTest :
  public QObject
{
  Q_OBJECT

private slots:
  void initTestCase();
  void init();
  void cleanup();

  void userpointCsvImport();
  void userpointCsvUndo();
  void userpointCsvInvalid_data();
  void userpointCsvInvalid();
  void userpointCsvRoundTrip();
  void userpointCsvAppend();
  void userpointXplaneImport();
  void userpointXplaneInvalid();
  void userpointXplaneExport();
  void userpointGarmin();
  void userpointBglXml();

  void logbookCsvImport();
  void logbookCsvInvalid_data();
  void logbookCsvInvalid();
  void logbookCsvRoundTrip();
  void logbookXplaneImport();

  void airspaceOpenAir();
  void airspaceOpenAirGeometry();
  void airspaceOpenAirComments();
  void airspaceOpenAirEmptyLine();
  void airspaceOpenAirErrors();
  void airspaceIvao();
  void airspaceVatsim();

  void pluginCopy();
  void pluginInstaller();
  void pluginInstallerInvalid();

private:
  QString path(const QString& name) const
  {
    return dir + QLatin1Char('/') + name;
  }

  void write(const QString& name, const QString& text) const;
  QStringList read(const QString& name) const;

  /* All rows. Values are separated by | and rows are strings */
  QStringList rows(SqlDatabase *db, const QString& sql) const;

  /* Import and return error message or empty text if successful */
  QString importUserpoints(const std::function<int()>& func, SqlDatabase *db) const;

  /* Load all files from a new folder having the given files using the dialog of the program */
  void loadAirspaces(const QString& folder, const QHash<QString, QString>& files);

  QString dir, airspaceMessage;
  UserdataManager *userdata = nullptr;
  LogdataManager *logdata = nullptr;
  SqlDatabase *userDb = nullptr, *logDb = nullptr, *airspaceDb = nullptr;
};

void DataFileTest::write(const QString& name, const QString& text) const
{
  QDir().mkpath(QFileInfo(path(name)).path());
  QFile file(path(name));
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(text.toUtf8());
}

QStringList DataFileTest::read(const QString& name) const
{
  QFile file(path(name));
  if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return QStringList();
  QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
  if(!lines.isEmpty() && lines.constLast().isEmpty())
    lines.removeLast();
  return lines;
}

QStringList DataFileTest::rows(SqlDatabase *db, const QString& sql) const
{
  QStringList result;
  SqlQuery query(db);
  query.exec(sql);
  while(query.next())
  {
    QStringList values;
    for(int i = 0; i < query.record().count(); i++)
    {
      const QVariant value = query.value(i);

      // Round to four digits. 'g' format omits trailing zeros.
      values.append(value.metaType().id() == QMetaType::Double ?
                    QString::number(std::round(value.toDouble() * 10000.) / 10000., 'g', 12) : value.toString());
    }
    result.append(values.join(QLatin1Char('|')));
  }
  return result;
}

QString DataFileTest::importUserpoints(const std::function<int()>& func, SqlDatabase *db) const
{
  try
  {
    // As done in the controllers. Roll back on exception.
    SqlTransaction transaction(db);
    func();
    transaction.commit();
  }
  catch(const std::exception& e)
  {
    return QString::fromUtf8(e.what());
  }
  return QString();
}

void DataFileTest::initTestCase()
{
  // .../datafiles/simulators/expected.json
  QVERIFY(qEnvironmentVariableIsSet("GUITEST_SCENERY"));
  dir = QDir::cleanPath(QFileInfo(qEnvironmentVariable("GUITEST_SCENERY")).absolutePath() + QStringLiteral("/../files"));
  QVERIFY(QDir().mkpath(dir));

  DatabaseManager *manager = NavApp::getDatabaseManager();
  userdata = manager->getUserdataManager();
  logdata = manager->getLogdataManager();
  userDb = manager->getDatabaseUser();
  logDb = manager->getDatabaseLogbook();
  airspaceDb = manager->getDatabaseUserAirspace();

  // Never touch files of the user
  for(const SqlDatabase *db : {userDb, logDb, airspaceDb})
    QVERIFY2(QDir::fromNativeSeparators(db->databaseName()).startsWith(QFileInfo(dir).path(), Qt::CaseInsensitive),
             qPrintable(db->databaseName()));
}

void DataFileTest::init()
{
  // Start with empty tables
  {
    SqlTransaction transaction(userDb);
    userdata->deleteAllRows();
    transaction.commit();
  }
  {
    SqlTransaction transaction(logDb);
    logdata->deleteAllRows();
    transaction.commit();
  }
  QCOMPARE(rows(userDb, QStringLiteral("select count(1) from userdata")), QStringList(QStringLiteral("0")));
}

void DataFileTest::cleanup()
{
  dialogAnswer = nullptr;
}

// Userpoints ===============================================================================================================

const QString USERPOINTS(QStringLiteral("select type, name, ident, laty, lonx, altitude, tags, region, visible_from from userdata "
                                        "order by userdata_id"));

void DataFileTest::userpointCsvImport()
{
  write(QStringLiteral("points.csv"),
        QStringLiteral("Type,Name,Ident,Latitude,Longitude,Elevation,Magnetic Declination,Tags,Description,Region,Visible From,Last Edit,"
                       "Import Filename\n"
                       "VRP,\"Salerno, north\",1NSAL,40.6964,14.785,100m,3.5,tag1 tag2,\"First line\nsecond \"\"quoted\"\" line\","
                       "IT,50,2024-05-06T07:08:09,x.csv\n"
                       "\n"
                       "Airport,M\u00fcnchen,,-48.5,-11.25,1500,0,,,,,,\n"
                       "POI,Short,SH,10,20\n"
                       "POI,Feet,FT,10,21,200f\n"));

  int num = 0;
  QCOMPARE(importUserpoints([&num, this]() -> int { return num = userdata->importCsv({path(QStringLiteral("points.csv"))}); }, userDb),
           QString());
  QCOMPARE(num, 4);

  // Default for visibility is 250 NM. 100 m are 328.084 ft.
  QCOMPARE(rows(userDb, USERPOINTS), QStringList({QStringLiteral("VRP|Salerno, north|1NSAL|40.6964|14.785|328.084|tag1 tag2|IT|50"),
                                                  QStringLiteral("Airport|M\u00fcnchen||-48.5|-11.25|1500||" "|250"),
                                                  QStringLiteral("POI|Short|SH|10|20|0||" "|250"),
                                                  QStringLiteral("POI|Feet|FT|10|21|200||" "|250")}));
  QCOMPARE(rows(userDb, QStringLiteral("select description, last_edit_timestamp from userdata where ident = '1NSAL'")),
           QStringList(QStringLiteral("First line\nsecond \"quoted\" line|2024-05-06T07:08:09")));
  QCOMPARE(QDir::fromNativeSeparators(rows(userDb, QStringLiteral("select distinct import_file_path from userdata")).join(QString())),
           path(QStringLiteral("points.csv")));
}

/* The whole import has to be one step */
void DataFileTest::userpointCsvUndo()
{
  write(QStringLiteral("undo.csv"), QStringLiteral("POI,One,A,10,20\nPOI,Two,B,11,21\n"));
  QCOMPARE(importUserpoints([this]() -> int { return userdata->importCsv({path(QStringLiteral("undo.csv"))}); }, userDb), QString());
  const QStringList imported = rows(userDb, USERPOINTS);
  QCOMPARE(imported.size(), 2);

  {
    SqlTransaction transaction(userDb);
    userdata->undo();
    transaction.commit();
  }
  QCOMPARE(rows(userDb, USERPOINTS), QStringList());

  {
    SqlTransaction transaction(userDb);
    userdata->redo();
    transaction.commit();
  }
  QCOMPARE(rows(userDb, USERPOINTS), imported);
}

void DataFileTest::userpointCsvInvalid_data()
{
  QTest::addColumn<QString>("line");
  QTest::newRow("too few columns") << QStringLiteral("POI,One,A");
  QTest::newRow("latitude too large") << QStringLiteral("POI,One,A,91.5,20");
  QTest::newRow("longitude too large") << QStringLiteral("POI,One,A,10,181");
  QTest::newRow("no number") << QStringLiteral("POI,One,A,north,east");
}

/* Nothing is imported if one line is wrong */
void DataFileTest::userpointCsvInvalid()
{
  QFETCH(QString, line);
  write(QStringLiteral("invalid.csv"), QStringLiteral("POI,Valid,V,10,20\n") + line + QLatin1Char('\n'));

  const QString error = importUserpoints([this]() -> int { return userdata->importCsv({path(QStringLiteral("invalid.csv"))}); }, userDb);
  QVERIFY2(error.contains(QStringLiteral("2")) && error.contains(line), qPrintable(error)); // Line number and text
  QCOMPARE(rows(userDb, USERPOINTS), QStringList());
}

void DataFileTest::userpointCsvRoundTrip()
{
  write(QStringLiteral("trip.csv"),
        QStringLiteral("VRP,\"A \"\"b\"\", c\",ID1,40.12345,-14.54321,120,0,x y,\"Two\nlines; and, more\",IT,50,2024-05-06T07:08:09\n"
                       "POI,\u041c\u043e\u0441\u043a\u0432\u0430,ID2,55.75,37.6,500,0,,,UU,20,2024-01-02T03:04:05\n"));
  QCOMPARE(importUserpoints([this]() -> int { return userdata->importCsv({path(QStringLiteral("trip.csv"))}); }, userDb), QString());
  const QString sql(QStringLiteral("select type, name, ident, laty, lonx, altitude, tags, description, region, visible_from, "
                                   "last_edit_timestamp from userdata order by userdata_id"));
  const QStringList original = rows(userDb, sql);
  QCOMPARE(original.size(), 2);

  for(bool header : {true, false})
  {
    QCOMPARE(userdata->exportCsv(path(QStringLiteral("exported.csv")), QList<int>(),
                                 header ? atools::fs::userdata::CSV_HEADER : atools::fs::userdata::NONE), 2);
    QCOMPARE(read(QStringLiteral("exported.csv")).constFirst().startsWith(QStringLiteral("Type,Name,Ident,Latitude,Longitude")), header);
    init();
    QCOMPARE(importUserpoints([this]() -> int { return userdata->importCsv({path(QStringLiteral("exported.csv"))}); }, userDb), QString());
    QCOMPARE(rows(userDb, sql), original);
  }
}

/* Append to a file not having a line feed at the end. Export only one point. */
void DataFileTest::userpointCsvAppend()
{
  write(QStringLiteral("append_in.csv"), QStringLiteral("POI,One,A,10,20\nPOI,Two,B,11,21\n"));
  QCOMPARE(importUserpoints([this]() -> int { return userdata->importCsv({path(QStringLiteral("append_in.csv"))}); }, userDb), QString());
  const int id = rows(userDb, QStringLiteral("select userdata_id from userdata where ident = 'B'")).constFirst().toInt();

  write(QStringLiteral("append.csv"), QStringLiteral("POI,Old,O,1,2"));
  QCOMPARE(userdata->exportCsv(path(QStringLiteral("append.csv")), {id}, atools::fs::userdata::APPEND), 1);
  const QStringList lines = read(QStringLiteral("append.csv"));
  QCOMPARE(lines.size(), 2);
  QCOMPARE(lines.at(0), QStringLiteral("POI,Old,O,1,2"));
  QVERIFY2(lines.at(1).startsWith(QStringLiteral("POI,Two,B,11")), qPrintable(lines.at(1)));
}

/* 2105430 is 0x202056 which means V and two spaces */
void DataFileTest::userpointXplaneImport()
{
  write(QStringLiteral("user_fix12.dat"),
        QStringLiteral("I\n1200 Version - data cycle 2401, build 1, metadata FixXP1200. Test\n\n"
                       " 51.801667   -8.573889  VP001 ENRT EI 2105430 HALFWAY ROUTE\n"
                       "-20.500000   30.250000  VP002 TXAA ED 2105430 CITY\n99\n"
                       " 1.0 1.0 AFTER ENRT EI 2105430 NOT READ\n"));
  int num = 0;
  QCOMPARE(importUserpoints([&num, this]() -> int { return num = userdata->importXplane(path(QStringLiteral("user_fix12.dat"))); }, userDb),
           QString());
  QCOMPARE(num, 2);
  QCOMPARE(rows(userDb, USERPOINTS), QStringList({QStringLiteral("Waypoint|HALFWAY ROUTE|VP001|51.8017|-8.5739||ENRT V__|EI|250"),
                                                  QStringLiteral("Waypoint|CITY|VP002|-20.5|30.25||TXAA V__|ED|250")}));

  // X-Plane 11 without type and name
  init();
  write(QStringLiteral("user_fix11.dat"), QStringLiteral("I\n1101 Version - data cycle 1704\n\n50.88166700 12.58666700 PACEC PACEC ZZ\n99\n"));
  QCOMPARE(importUserpoints([this]() -> int { return userdata->importXplane(path(QStringLiteral("user_fix11.dat"))); }, userDb), QString());
  QCOMPARE(rows(userDb, USERPOINTS), QStringList({QStringLiteral("Waypoint||PACEC|50.8817|12.5867||PACEC|ZZ|250")}));
}

void DataFileTest::userpointXplaneInvalid()
{
  write(QStringLiteral("no_fix.dat"), QStringLiteral("Something\nelse\n\n"));
  QVERIFY(importUserpoints([this]() -> int { return userdata->importXplane(path(QStringLiteral("no_fix.dat"))); }, userDb).
          contains(QStringLiteral("user_fix.dat")));
  QVERIFY(!importUserpoints([this]() -> int { return userdata->importXplane(path(QStringLiteral("missing.dat"))); }, userDb).isEmpty());
  QCOMPARE(rows(userDb, USERPOINTS), QStringList());
}

void DataFileTest::userpointXplaneExport()
{
  write(QStringLiteral("fix_in.csv"), QStringLiteral("Waypoint,Name One,abc-1234,50.5,10.25,0,0,TXAA V__,,ed\n"
                                                     "Waypoint,Two,TWO,-1.5,-10.125,0,0,,,\n"));
  QCOMPARE(importUserpoints([this]() -> int { return userdata->importCsv({path(QStringLiteral("fix_in.csv"))}); }, userDb), QString());

  // X-Plane 12. Identifier is limited to five characters.
  QCOMPARE(userdata->exportXplane(path(QStringLiteral("fix12.dat")), QList<int>(), atools::fs::userdata::NONE, true), 2);
  QStringList lines = read(QStringLiteral("fix12.dat"));
  QCOMPARE(lines.size(), 6);
  QCOMPARE(lines.at(0), QStringLiteral("I"));
  QVERIFY(lines.at(1).startsWith(QStringLiteral("1200 Version - data cycle ")));
  QCOMPARE(lines.at(2), QString());
  QCOMPARE(lines.at(3), QStringLiteral("50.50000000 10.25000000 ABC12 TXAA ED 2105430 Name One"));
  QCOMPARE(lines.at(4), QStringLiteral("-1.50000000 -10.12500000 TWO ENRT ZZ 2105430 Two"));
  QCOMPARE(lines.at(5), QStringLiteral("99"));

  // X-Plane 11
  QCOMPARE(userdata->exportXplane(path(QStringLiteral("fix11.dat")), QList<int>(), atools::fs::userdata::NONE, false), 2);
  lines = read(QStringLiteral("fix11.dat"));
  QVERIFY(lines.at(1).startsWith(QStringLiteral("1100 Version - data cycle ")));
  QCOMPARE(lines.at(3), QStringLiteral("50.50000000 10.25000000 ABC12 ENRT ED"));

  // End of file marker has to be moved when appending
  QCOMPARE(userdata->exportXplane(path(QStringLiteral("fix12.dat")), QList<int>(), atools::fs::userdata::APPEND, true), 2);
  lines = read(QStringLiteral("fix12.dat"));
  QCOMPARE(lines.size(), 8);
  QCOMPARE(lines.count(QStringLiteral("99")), 1);
  QCOMPARE(lines.constLast(), QStringLiteral("99"));
  QCOMPARE(lines.at(5), lines.at(3));

  // Read own file
  init();
  QCOMPARE(importUserpoints([this]() -> int { return userdata->importXplane(path(QStringLiteral("fix12.dat"))); }, userDb), QString());
  QCOMPARE(rows(userDb, USERPOINTS).constFirst(), QStringLiteral("Waypoint|Name One|ABC12|50.5|10.25||TXAA V__|ED|250"));
}

void DataFileTest::userpointGarmin()
{
  write(QStringLiteral("garmin.wpt"), QStringLiteral("MTHOOD,MT HOOD PEAK,45.3723,-121.69783\nOCEAN,,32.687356725,-51.45543634\n"));
  int num = 0;
  QCOMPARE(importUserpoints([&num, this]() -> int { return num = userdata->importGarmin(path(QStringLiteral("garmin.wpt"))); }, userDb), QString());
  QCOMPARE(num, 2);
  QCOMPARE(rows(userDb, USERPOINTS), QStringList({QStringLiteral("Waypoint|MT HOOD PEAK|MTHOOD|45.3723|-121.6978||" "||250"),
                                                  QStringLiteral("Waypoint||OCEAN|32.6874|-51.4554||" "||250")}));

  // Only capital letters, numbers, space and slash. Maximum is 6 and 25 characters.
  init();
  write(QStringLiteral("garmin_in.csv"), QStringLiteral("POI,\"A very long name, more than 25 characters\",toolong-1,50.5,-10.25\n"));
  QCOMPARE(importUserpoints([this]() -> int { return userdata->importCsv({path(QStringLiteral("garmin_in.csv"))}); }, userDb), QString());
  QCOMPARE(userdata->exportGarmin(path(QStringLiteral("garmin_out.wpt"))), 1);
  QCOMPARE(read(QStringLiteral("garmin_out.wpt")), QStringList(QStringLiteral("TOOLON,A VERY LONG NAME MORE THA,50.50000000,-10.25000000")));
}

void DataFileTest::userpointBglXml()
{
  write(QStringLiteral("bgl.csv"), QStringLiteral("POI,Name,A<B&C,50.5,-10.25,0,0,,,LONG\n"));
  QCOMPARE(importUserpoints([this]() -> int { return userdata->importCsv({path(QStringLiteral("bgl.csv"))}); }, userDb), QString());
  QCOMPARE(userdata->exportBgl(path(QStringLiteral("bgl.xml")), QList<int>()), 1);

  QFile file(path(QStringLiteral("bgl.xml")));
  QVERIFY(file.open(QIODevice::ReadOnly));
  QXmlStreamReader xml(&file);
  int num = 0;
  while(!xml.atEnd())
  {
    xml.readNext();
    if(xml.isStartElement() && xml.name() == QLatin1String("Waypoint"))
    {
      num++;
      QCOMPARE(xml.attributes().value(QStringLiteral("waypointIdent")).toString(), QStringLiteral("ABC"));
      QCOMPARE(xml.attributes().value(QStringLiteral("waypointRegion")).toString(), QStringLiteral("ZZ"));
      QCOMPARE(xml.attributes().value(QStringLiteral("lat")).toDouble(), 50.5);
      QCOMPARE(xml.attributes().value(QStringLiteral("lon")).toDouble(), -10.25);
    }
  }
  QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
  QCOMPARE(num, 1);
}

// Logbook ===============================================================================================================

const QString LOG_HEADER(QStringLiteral(
                           "Aircraft Name,Aircraft Type,Aircraft Registration,Flightplan Number,Flightplan Cruise Altitude,Flightplan File,"
                           "Performance File,Block Fuel,Trip Fuel,Used Fuel,Is Jetfuel,Gross Weight,Distance,Distance Flown,Departure Ident,"
                           "Departure Name,Departure Runway,Departure Lonx,Departure Laty,Departure Alt,Departure Time,Departure Time Sim,"
                           "Destination Ident,Destination Name,Destination Runway,Destination Lonx,Destination Laty,Destination Alt,"
                           "Destination Time,Destination Time Sim,Route String,Simulator,Description,Flightplan,Aircraft Perf,Aircraft Trail\n"));

const QString LOG_FULL(QStringLiteral(
                         "My Plane,B738,D-ABCD,FL123,35000,a.lnmpln,b.lnmperf,10000,8000.5,7900,1,140000,412.5,430,TXAA,Alpha,09,10.02,50.0,1200,"
                         "2024-05-06T07:00:00.000+02:00,2024-05-06T06:00:00.000Z,TXBB,Bravo,22,11.0,50.5,500,2024-05-06T08:30:00.000+02:00,"
                         "2024-05-06T07:30:00.000Z,TXAA DCT TXBB,X-Plane 12,\"Text, with\nnew line\",\"<Plan a=\"\"1\"\"/>\",<Perf/>,<gpx/>\n"));

const QString LOG_SQL(QStringLiteral(
                        "select aircraft_name, aircraft_type, aircraft_registration, flightplan_number, flightplan_cruise_altitude, flightplan_file, "
                        "performance_file, block_fuel, trip_fuel, used_fuel, is_jetfuel, grossweight, distance, distance_flown, departure_ident, "
                        "departure_name, departure_runway, departure_lonx, departure_laty, departure_alt, destination_ident, destination_name, "
                        "destination_runway, destination_lonx, destination_laty, destination_alt, route_string, simulator, description "
                        "from logbook order by logbook_id"));

const QString LOG_FULL_ROW(QStringLiteral(
                             "My Plane|B738|D-ABCD|FL123|35000|a.lnmpln|b.lnmperf|10000|8000.5|7900|1|140000|412.5|430|TXAA|Alpha|09|"
                             "10.02|50|1200|TXBB|Bravo|22|11|50.5|500|TXAA DCT TXBB|X-Plane 12|Text, with\nnew line"));

void DataFileTest::logbookCsvImport()
{
  // Second one has only needed columns
  write(QStringLiteral("log.csv"), LOG_HEADER + LOG_FULL + QStringLiteral(",,,,,,,,,,,,,,TXCC,,,,,,,,,,,,,,,,,,\n"));
  int num = 0;
  QCOMPARE(importUserpoints([&num, this]() -> int { return num = logdata->importCsv(path(QStringLiteral("log.csv"))); }, logDb), QString());
  QCOMPARE(num, 2);

  const QStringList result = rows(logDb, LOG_SQL);
  QCOMPARE(result.size(), 2);
  QCOMPARE(result.at(0), LOG_FULL_ROW);
  QVERIFY2(result.at(1).contains(QStringLiteral("|TXCC|")), qPrintable(result.at(1)));

  // Unknown values and positions have to be empty and not zero
  QCOMPARE(rows(logDb, QStringLiteral("select departure_lonx is null, destination_laty is null, block_fuel is null, flightplan is null "
                                      "from logbook where departure_ident = 'TXCC'")), QStringList(QStringLiteral("1|1|1|1")));

  // Times including time zone and compressed attachments
  SqlQuery query(logDb);
  query.exec(QStringLiteral("select * from logbook where departure_ident = 'TXAA'"));
  QVERIFY(query.next());
  QCOMPARE(query.value(QStringLiteral("departure_time")).toDateTime().toUTC(), QDateTime(QDate(2024, 5, 6), QTime(5, 0), QTimeZone::UTC));
  QCOMPARE(query.value(QStringLiteral("destination_time_sim")).toDateTime().toUTC(), QDateTime(QDate(2024, 5, 6), QTime(7, 30), QTimeZone::UTC));
  QCOMPARE(LogdataManager::blobConversionFunction(query.value(QStringLiteral("flightplan"))), QStringLiteral("<Plan a=\"1\"/>"));
  QCOMPARE(LogdataManager::blobConversionFunction(query.value(QStringLiteral("aircraft_perf"))), QStringLiteral("<Perf/>"));
  QCOMPARE(LogdataManager::blobConversionFunction(query.value(QStringLiteral("aircraft_trail"))), QStringLiteral("<gpx/>"));
}

void DataFileTest::logbookCsvInvalid_data()
{
  QTest::addColumn<QString>("line");
  QTest::newRow("too few columns") << QStringLiteral("Plane,B738,D-ABCD");
  QTest::newRow("no airports") << QStringLiteral("Plane,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,");
  QTest::newRow("wrong coordinates") << QStringLiteral("Plane,,,,,,,,,,,,,,TXAA,,,200,95,,,,,,,,,,,,,,");
}

void DataFileTest::logbookCsvInvalid()
{
  QFETCH(QString, line);
  write(QStringLiteral("log_invalid.csv"), LOG_FULL + line + QLatin1Char('\n'));
  const QString error = importUserpoints([this]() -> int { return logdata->importCsv(path(QStringLiteral("log_invalid.csv"))); }, logDb);
  QVERIFY2(error.contains(line), qPrintable(error));
  QCOMPARE(rows(logDb, LOG_SQL), QStringList());
}

void DataFileTest::logbookCsvRoundTrip()
{
  write(QStringLiteral("log.csv"), LOG_FULL);
  QCOMPARE(importUserpoints([this]() -> int { return logdata->importCsv(path(QStringLiteral("log.csv"))); }, logDb), QString());

  const QString times(QStringLiteral("select departure_time, departure_time_sim, destination_time, destination_time_sim, "
                                     "flightplan is null, aircraft_perf is null, aircraft_trail is null from logbook"));
  const QStringList originalTimes = rows(logDb, times);

  // Everything
  QCOMPARE(logdata->exportCsv(path(QStringLiteral("log_out.csv")), QList<int>(), true, true, true, true, false), 1);
  QCOMPARE(read(QStringLiteral("log_out.csv")).constFirst() + QLatin1Char('\n'), LOG_HEADER);
  init();
  QCOMPARE(importUserpoints([this]() -> int { return logdata->importCsv(path(QStringLiteral("log_out.csv"))); }, logDb), QString());
  QCOMPARE(rows(logDb, LOG_SQL), QStringList(LOG_FULL_ROW));
  QCOMPARE(rows(logDb, times), originalTimes);

  // Without attached files and header
  QCOMPARE(logdata->exportCsv(path(QStringLiteral("log_out.csv")), QList<int>(), false, false, false, false, false), 1);
  QVERIFY(!read(QStringLiteral("log_out.csv")).join(QString()).contains(QStringLiteral("<Plan")));
  init();
  QCOMPARE(importUserpoints([this]() -> int { return logdata->importCsv(path(QStringLiteral("log_out.csv"))); }, logDb), QString());
  QCOMPARE(rows(logDb, LOG_SQL), QStringList(LOG_FULL_ROW));
  QVERIFY(rows(logDb, times).constFirst().endsWith(QStringLiteral("|1|1|1")));
}

void DataFileTest::logbookXplaneImport()
{
  write(QStringLiteral("X-Plane Pilot.txt"),
        QStringLiteral("I\n1 Version\n"
                       "2 170722    TXAA    TXBB   2   1.5   0.3   0.2   0.1  N172SP  Cessna_172SP\n"
                       "2 240229    TXAA    NONE   0   0.1   0.0   0.0   0.0  D-EABC  Baron_58\n"
                       "99\n"));

  // Alpha at 10 E and Bravo at 11 E, both 50 N
  const auto fetchAirport = [](atools::geo::Pos& pos, QString& name, const QString& ident) {
                              if(ident == QLatin1String("TXAA"))
                              {
                                pos = atools::geo::Pos(10.f, 50.f, 1200.f);
                                name = QStringLiteral("Alpha");
                              }
                              else if(ident == QLatin1String("TXBB"))
                              {
                                pos = atools::geo::Pos(11.f, 50.f, 500.f);
                                name = QStringLiteral("Bravo");
                              }
                            };

  int num = 0;
  QCOMPARE(importUserpoints([&num, &fetchAirport, this]() -> int {
    return num = logdata->importXplane(path(QStringLiteral("X-Plane Pilot.txt")), fetchAirport);
  }, logDb), QString());

  QCOMPARE(rows(logDb, QStringLiteral("select departure_ident, departure_name, departure_alt, destination_ident, destination_name, "
                                      "destination_lonx, aircraft_registration, aircraft_type from logbook order by logbook_id")),
           QStringList({QStringLiteral("TXAA|Alpha|1200|TXBB|Bravo|11|N172SP|Cessna 172SP"),
                        QStringLiteral("TXAA|Alpha|1200|NONE|||D-EABC|Baron 58")}));

  SqlQuery query(logDb);
  query.exec(QStringLiteral("select * from logbook order by logbook_id"));
  QVERIFY(query.next());
  const QDateTime departure = query.value(QStringLiteral("departure_time")).toDateTime();
  QCOMPARE(departure.date(), QDate(2017, 7, 22));
  QCOMPARE(departure.secsTo(query.value(QStringLiteral("destination_time")).toDateTime()), 90 * 60);

  // One degree longitude at 50 degree north are 60 * cos(50) = 38.57 NM using a nautical mile of one minute
  QVERIFY(std::abs(query.value(QStringLiteral("distance")).toDouble() - 60. * std::cos(qDegreesToRadians(50.))) < 0.2);
  const QString description = query.value(QStringLiteral("description")).toString();
  for(const char *str : {"X-Plane Pilot.txt", "landings: 2", "country time: 0.3", "IFR time: 0.2", "Night time: 0.1"})
    QVERIFY2(description.contains(QLatin1String(str)), qPrintable(description));

  KNOWN_BUG("LogdataManager::importXplane() never increments numImported. Status bar shows that zero entries were imported");
  QCOMPARE(num, 2);
}

// User airspaces ===========================================================================================================

void DataFileTest::loadAirspaces(const QString& folder, const QHash<QString, QString>& files)
{
  for(auto it = files.constBegin(); it != files.constEnd(); ++it)
    write(folder + QLatin1Char('/') + it.key(), it.value());

  airspaceMessage.clear();
  bool shown = false;
  dialogAnswer = [&shown, &folder, this](QDialog *dialog) -> bool {
                   if(AirspaceDialog *airspaceDialog = qobject_cast<AirspaceDialog *>(dialog))
                   {
                     shown = true;
                     airspaceDialog->ui->lineEditAirspacePath->setText(path(folder));
                     airspaceDialog->ui->lineEditAirspaceExtensions->setText(QStringLiteral("*.txt *.json"));
                     airspaceDialog->updateAirspaceStates();
                     airspaceDialog->ui->buttonBox->button(QDialogButtonBox::Ok)->click();
                     return true;
                   }
                   if(TextDialog *text = qobject_cast<TextDialog *>(dialog))
                     airspaceMessage = text->ui->textBrowser->toPlainText();
                   else if(const QMessageBox *box = qobject_cast<QMessageBox *>(dialog))
                     airspaceMessage = box->text();
                   return false;
                 };
  NavApp::getAirspaceController()->loadAirspaces();
  QVERIFY(shown);
}

const QString SQUARE(QStringLiteral("DP 50:00:00 N 010:00:00 E\nDP 50:00:00 N 010:30:00 E\nDP 50:15:30 N 010:30:00 E\nDP 50:15:30 N 010:00:00 E\n"));

void DataFileTest::airspaceOpenAir()
{
  loadAirspaces(QStringLiteral("openair"), {
    {QStringLiteral("one.txt"), QStringLiteral("* File\nAC CTR\nAN Control Zone\nAH 4500ft AMSL\nAL GND\n") + SQUARE +
     QStringLiteral("AC TMZ\nAN Transponder\nAH FL 100\nAL 1500 ft AGL\n") + SQUARE},
    {QStringLiteral("sub/two.txt"), QStringLiteral("AC GP\nAN No Glider\nAH UNLIM\nAL 2500 MSL\nDP 10:00:00 S 020:00:00 W\n"
                                                   "DP 10:00:00 S 021:00:00 W\nDP 11:00:00 S 021:00:00 W\n")},
    {QStringLiteral("ignored.dat"), QStringLiteral("AC A\nAN Ignored\nAH FL100\nAL GND\n") + SQUARE}});

  // 15:30 minutes are 0.2583 degrees
  QCOMPARE(rows(airspaceDb, QStringLiteral("select name, type, min_altitude_type, min_altitude, max_altitude_type, max_altitude, min_lonx, max_lonx, "
                                           "min_laty, max_laty from boundary order by name")),
           QStringList({QStringLiteral("Control Zone|C|AGL|0|MSL|4500|10|10.5|50|50.2583"),
                        QStringLiteral("No Glider|GP|MSL|2500|UL|100000|-21|-20|-11|-10"),
                        QStringLiteral("Transponder|MD|AGL|1500|MSL|10000|10|10.5|50|50.2583")}));
  QVERIFY2(airspaceMessage.contains(QStringLiteral("Loaded 3 airspaces from 2 files")), qPrintable(airspaceMessage));

  // Reloading replaces all
  loadAirspaces(QStringLiteral("openair2"), {{QStringLiteral("a.txt"), QStringLiteral("AC A\nAN New\nAH FL100\nAL GND\n") + SQUARE}});
  QCOMPARE(rows(airspaceDb, QStringLiteral("select name from boundary")), QStringList(QStringLiteral("New")));
}

/* Arcs around center 50 N 10 E having a radius of 6 NM which is 0.1 degree latitude and 0.1556 degree longitude */
void DataFileTest::airspaceOpenAirGeometry()
{
  const QString head(QStringLiteral("AC R\nAN %1\nAH FL100\nAL GND\nV X=50:00:00 N 010:00:00 E\n"));
  loadAirspaces(QStringLiteral("geometry"), {
    {QStringLiteral("a.txt"),
     // Circle, clockwise arc from north to east, counterclockwise from north to east and from position north to east
     head.arg(QStringLiteral("A")) + QStringLiteral("DC 6\n") +
     head.arg(QStringLiteral("B")) + QStringLiteral("DP 50:00:00 N 010:00:00 E\nDA 6,0,90\n") +
     head.arg(QStringLiteral("C")) + QStringLiteral("V D=-\nDA 6,0,90\n") +
     head.arg(QStringLiteral("D")) + QStringLiteral("DP 50:00:00 N 010:00:00 E\nDB 50:06:00 N 010:00:00 E,50:00:00 N 010:09:20 E\n")}});

  SqlQuery query(airspaceDb);
  query.exec(QStringLiteral("select min_lonx, max_lonx, min_laty, max_laty from boundary order by name"));
  const double lon = 0.1 / std::cos(qDegreesToRadians(50.));
  const QList<QList<double> > expected({{10. - lon, 10. + lon, 49.9, 50.1}, {10., 10. + lon, 50., 50.1},
                                        {10. - lon, 10. + lon, 49.9, 50.1}, {10., 10. + lon, 50., 50.1}});
  for(int i = 0; i < expected.size(); i++)
  {
    QVERIFY(query.next());
    for(int col = 0; col < 4; col++)
      QVERIFY2(std::abs(query.value(col).toDouble() - expected.at(i).at(col)) < 0.002,
               qPrintable(QStringLiteral("Airspace %1 column %2 is %3 but expected %4").arg(i).arg(col).
                          arg(query.value(col).toDouble()).arg(expected.at(i).at(col))));
  }
  QVERIFY(!query.next());
}

/* Comments are allowed everywhere */
void DataFileTest::airspaceOpenAirComments()
{
  loadAirspaces(QStringLiteral("comments"), {
    {QStringLiteral("a.txt"), QStringLiteral("AC D\nAN Commented\nAH FL100 * upper\nAL GND\nDP 50:00:00 N 010:00:00 E * first\n"
                                             "DP 50:00:00 N 010:30:00 E\nDP 50:15:00 N 010:30:00 E\n"
                                             "* A comment line between coordinates\nDP 50:30:00 N 010:00:00 E\n")}});
  KNOWN_BUG("AirspaceReaderOpenAir::readFile() passes empty lines and comments to readLine() which finishes the airspace");
  QCOMPARE(rows(airspaceDb, QStringLiteral("select name, max_laty from boundary")), QStringList(QStringLiteral("Commented|50.5")));
}

/* Correct file with an empty line at the end */
void DataFileTest::airspaceOpenAirEmptyLine()
{
  loadAirspaces(QStringLiteral("empty"), {
    {QStringLiteral("a.txt"), QStringLiteral("AC D\nAN Last\nAH FL100\nAL GND\n") + SQUARE + QStringLiteral("\n")}});
  QCOMPARE(rows(airspaceDb, QStringLiteral("select name from boundary")), QStringList(QStringLiteral("Last")));
  KNOWN_BUG("AirspaceReaderOpenAir::finish() writes the airspace again. Shows an error for each correct file with an empty line at the end");
  QVERIFY2(!airspaceMessage.contains(QStringLiteral("not enough points")), qPrintable(airspaceMessage));
}

void DataFileTest::airspaceOpenAirErrors()
{
  loadAirspaces(QStringLiteral("errors"), {
    {QStringLiteral("bad.txt"), QStringLiteral("AC D\nAN Broken\nAH FL100\nAL GND\nDP 95:00:00 N 010:00:00 E\n") + SQUARE}});

  // Other points are used
  QCOMPARE(rows(airspaceDb, QStringLiteral("select name from boundary")), QStringList(QStringLiteral("Broken")));
  QVERIFY2(airspaceMessage.contains(QStringLiteral("bad.txt")) && airspaceMessage.contains(QStringLiteral("DP")), qPrintable(airspaceMessage));
  KNOWN_BUG("AirspaceReaderOpenAir::readFile() counts lines from zero. Error message points to the line before the wrong one");
  QVERIFY2(airspaceMessage.contains(QStringLiteral("line 5")), qPrintable(airspaceMessage));
}

void DataFileTest::airspaceIvao()
{
  const QString region(QStringLiteral("[{\"lat\":50,\"lng\":10},{\"lat\":50,\"lng\":11},{\"lat\":51,\"lng\":11}]"));
  loadAirspaces(QStringLiteral("ivao"), {
    {QStringLiteral("ivao.json"), QStringLiteral("[{\"airport_id\":\"LEPA\",\"middle_identifier\":\"S\",\"position\":\"TWR\",\"name\":\"Palma\","
                                                 "\"map_region\":%1},{\"airport_id\":\"LEPA\",\"middle_identifier\":null,\"position\":\"CTR\","
                                                 "\"name\":\"Center\",\"map_region\":%1},{\"airport_id\":\"LEPA\",\"position\":\"ATIS\","
                                                 "\"map_region\":%1},{\"airport_id\":\"QQQQ\",\"position\":\"APP\",\"map_region\":[]}]").arg(region)}});
  QCOMPARE(rows(airspaceDb, QStringLiteral("select name, type, description, min_lonx, max_lonx, min_laty, max_laty from boundary order by name")),
           QStringList({QStringLiteral("LEPA_CTR|C|Center|10|11|50|51"),
                        QStringLiteral("LEPA_S_TWR|T|Palma|10|11|50|51")}));
}

void DataFileTest::airspaceVatsim()
{
  const QString geometry(QStringLiteral("\"geometry\":{\"type\":\"MultiPolygon\",\"coordinates\":[[[[10,50],[11,50],[11,51],[10,50]]]]}"));
  loadAirspaces(QStringLiteral("vatsim"), {
    {QStringLiteral("vatsim.json"), QStringLiteral("{\"type\":\"FeatureCollection\",\"features\":["
                                                   "{\"properties\":{\"id\":\"ADR-E\",\"oceanic\":\"0\"},%1},"
                                                   "{\"properties\":{\"id\":\"A80\",\"prefix\":[\"ATL\"],\"name\":\"Atlanta\"},%1},"
                                                   "{\"properties\":{\"id\":\"A81\",\"prefix\":[\"A81\"],\"name\":\"Other\",\"suffix\":\"DEP\"},%1},"
                                                   "{\"properties\":{\"id\":\"PNT\"},\"geometry\":{\"type\":\"Point\",\"coordinates\":[1,2]}}]}").
     arg(geometry)}});
  QCOMPARE(rows(airspaceDb, QStringLiteral("select name, type, description, min_lonx, max_lonx, min_laty, max_laty from boundary order by name")),
           QStringList({QStringLiteral("A81_DEP|D|Other|10|11|50|51"),
                        QStringLiteral("ADR_E_CTR|C|ADR Center|10|11|50|51"),
                        QStringLiteral("ATL_A80_APP|A|Atlanta|10|11|50|51")}));
}

// X-Plane plugin =============================================================================================================

/* Copy like done by the installer. Old files are overwritten and unknown files are kept. */
void DataFileTest::pluginCopy()
{
  write(QStringLiteral("plugin/64/win.xpl"), QStringLiteral("new"));
  write(QStringLiteral("plugin/README.txt"), QStringLiteral("text"));
  write(QStringLiteral("target/Plugin/64/win.xpl"), QStringLiteral("old and longer"));
  write(QStringLiteral("target/Plugin/user.ini"), QStringLiteral("settings"));

  atools::util::FileOperations operations(true /* verbose */);
  operations.copyDirectory(path(QStringLiteral("plugin")), path(QStringLiteral("target/Plugin")), true, true, true);
  QVERIFY2(!operations.hasErrors(), qPrintable(operations.getErrors().join(QLatin1Char('\n'))));
  QCOMPARE(read(QStringLiteral("target/Plugin/64/win.xpl")), QStringList(QStringLiteral("new")));
  QCOMPARE(read(QStringLiteral("target/Plugin/README.txt")), QStringList(QStringLiteral("text")));
  QCOMPARE(read(QStringLiteral("target/Plugin/user.ini")), QStringList(QStringLiteral("settings")));

  // Parent folder has to exist
  operations.copyDirectory(path(QStringLiteral("plugin")), path(QStringLiteral("missing/Plugin")), true, true, true);
  QVERIFY(operations.hasErrors());
  QVERIFY(!QFile::exists(path(QStringLiteral("missing"))));
}

void DataFileTest::pluginInstaller()
{
  DatabaseManager *manager = NavApp::getDatabaseManager();
  const QString base = path(QStringLiteral("X-Plane"));
  write(QStringLiteral("X-Plane/Resources/plugins/win.xpl"), QStringLiteral("stray"));
  write(QStringLiteral("X-Plane/Resources/plugins/lin.xpl"), QStringLiteral("stray"));
  write(QStringLiteral("X-Plane/Resources/plugins/mac.xpl"), QStringLiteral("stray"));
  write(QStringLiteral("X-Plane/Resources/plugins/Old Little Xpconnect 1.0/file.txt"), QStringLiteral("old"));

  const atools::fs::FsPaths::SimulatorType oldType = manager->currentFsType;
  const SimulatorTypeMap oldSimulators = manager->simulators;
  manager->currentFsType = atools::fs::FsPaths::XPLANE_12;
  manager->simulators[manager->currentFsType].basePath = base;

  QStringList texts;
  QString html;
  bool installed = false;

  // First question has to be answered with yes and moving the old plugin to the system trash with no
  dialogAnswer = [&texts, &html](QDialog *dialog) -> bool {
                   QString text;
                   const QList<QLabel *> labels = dialog->findChildren<QLabel *>();
                   for(const QLabel *label : labels)
                   {
                     text += QTextDocumentFragment::fromHtml(label->text()).toPlainText();
                     html += label->text();
                   }
                   texts.append(text);

                   const QDialogButtonBox *box = dialog->findChild<QDialogButtonBox *>();
                   if(box != nullptr && text.contains(QStringLiteral("Install or update")))
                   {
                     box->button(QDialogButtonBox::Yes)->click();
                     return true;
                   }
                   return false;
                 };
  installed = XpconnectInstaller(NavApp::getQMainWidget()).install();
  manager->currentFsType = oldType;
  manager->simulators = oldSimulators;

  const QString all = texts.join(QLatin1Char('\n'));

  // Shown path is shortened but the link is complete
  QVERIFY2(QUrl::fromPercentEncoding(html.toUtf8()).contains(base + QStringLiteral("/Resources/plugins"), Qt::CaseInsensitive), qPrintable(html));
  QVERIFY2(all.contains(QStringLiteral("stray X-Plane plugin")), qPrintable(all));
  QVERIFY2(all.contains(QStringLiteral("Old Little Xpconnect 1.0")), qPrintable(all));

  // Not removed since answer was no
  QVERIFY(QFile::exists(path(QStringLiteral("X-Plane/Resources/plugins/Old Little Xpconnect 1.0/file.txt"))));

  // The plugin is only a part of the released program
  QCOMPARE(installed, XpconnectInstaller::isXpconnectAvailable());
  QCOMPARE(QFile::exists(path(QStringLiteral("X-Plane/Resources/plugins/Little Xpconnect"))), installed);
  if(!installed)
    QVERIFY2(all.contains(QStringLiteral("while copying directory")), qPrintable(all));
}

void DataFileTest::pluginInstallerInvalid()
{
  DatabaseManager *manager = NavApp::getDatabaseManager();
  const atools::fs::FsPaths::SimulatorType oldType = manager->currentFsType;
  const SimulatorTypeMap oldSimulators = manager->simulators;
  manager->currentFsType = atools::fs::FsPaths::XPLANE_12;
  manager->simulators[manager->currentFsType].basePath = path(QStringLiteral("No Simulator"));

  shownDialogTexts.clear();
  dialogAnswer = [](QDialog *dialog) -> bool {
                   const QDialogButtonBox *box = dialog->findChild<QDialogButtonBox *>();
                   if(!dialog->inherits("QMessageBox") && box != nullptr && box->button(QDialogButtonBox::Yes) != nullptr)
                   {
                     box->button(QDialogButtonBox::Yes)->click();
                     return true;
                   }
                   return false;
                 };
  const bool installed = XpconnectInstaller(NavApp::getQMainWidget()).install();
  manager->currentFsType = oldType;
  manager->simulators = oldSimulators;

  QVERIFY(!installed);
  QVERIFY2(shownDialogTexts.join(QLatin1Char('\n')).contains(QStringLiteral("not valid")), qPrintable(shownDialogTexts.join(QLatin1Char('\n'))));
  QVERIFY(!QFile::exists(path(QStringLiteral("No Simulator"))));
}

QObject *createDataFileTest()
{
  return new DataFileTest;
}

#include "datafiletest.moc"
