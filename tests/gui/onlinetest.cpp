/*****************************************************************************
* Tests of online networks, tracks, weather files, wind and the update check.
*
* All data is written by the tests into local files or is sent by a server on 127.0.0.1. No internet access.
* Expected values are taken from this data or are calculated here.
*****************************************************************************/

#include "bugtest.h"

#include "airspace/airspacecontroller.h"
#include "app/navapp.h"
#include "common/constants.h"
#include "common/htmlinfobuilder.h"
#include "common/maptypes.h"
#include "common/unit.h"
#include "common/updatehandler.h"
#include "fs/online/onlinedatamanager.h"
#include "fs/online/onlinetypes.h"
#include "fs/sc/simconnectdata.h"
#include "fs/weather/metar.h"
#include "fs/weather/noaaweatherdownloader.h"
#include "fs/weather/weathernetdownload.h"
#include "fs/weather/xpweatherreader.h"
#include "grib/windquery.h"
#include "gui/mainwindow.h"
#include "mapgui/maplayer.h"
#include "mapgui/mapwidget.h"
#include "mappainter/mappaintlayer.h"
#include "online/onlinedatacontroller.h"
#include "options/optiondata.h"
#include "query/airspacequeries.h"
#include "query/querymanager.h"
#include "route/route.h"
#include "route/routecontroller.h"
#include "search/onlinecentersearch.h"
#include "search/onlineclientsearch.h"
#include "search/onlineserversearch.h"
#include "search/searchcontroller.h"
#include "search/sqlcontroller.h"
#include "settings/settings.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"
#include "track/trackcontroller.h"
#include "track/trackdownloader.h"
#include "track/trackmanager.h"
#include "track/trackreader.h"
#include "ui_mainwindow.h"
#include "util/htmlbuilder.h"
#include "util/updatecheck.h"
#include "weather/weatherreporter.h"
#include "weather/windreporter.h"
#include "zip/gzip.h"

#include <QMessageBox>
#include <QAbstractButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QtEndian>
#include <QtTest>

#include <cmath>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::fs::sc::SimConnectAircraft;
using atools::fs::sc::SimConnectData;
using atools::geo::Pos;
using atools::sql::SqlRecord;
namespace ol = atools::fs::online;
namespace tr_ = atools::track;

namespace {

typedef QMap<int, QString> Columns;

/* A line of the old text format having 50 columns */
QString textLine(const Columns& columns)
{
  QStringList list;
  for(int i = 0; i < 50; i++)
    list.append(columns.value(i));
  return list.join(':');
}

QString plain(const QString& html)
{
  QTextDocument doc;
  doc.setHtml(html);
  return doc.toPlainText().simplified();
}

/* Text as shown in a table of the information window */
QString number(double value, int decimals = 0)
{
  return QLocale().toString(value, 'f', decimals).simplified();
}

QDateTime utc(int year, int month, int day, int hour, int minute)
{
  return QDateTime(QDate(year, month, day), QTime(hour, minute), QTimeZone::UTC);
}

/* Time in a METAR some minutes ago */
QString metarTime(int minutesAgo)
{
  return QDateTime::currentDateTimeUtc().addSecs(-60 * minutesAgo).toString(QStringLiteral("ddHHmm")) + QStringLiteral("Z");
}

/* Wind having the given components to the east and north in knots */
struct Uv
{
  double u, v;

  static Uv fromWind(double dir, double speed)
  {
    return {-speed * std::sin(qDegreesToRadians(dir)), -speed * std::cos(qDegreesToRadians(dir))};
  }

  double speed() const
  {
    return std::hypot(u, v);
  }

  double dir() const
  {
    const double deg = qRadiansToDegrees(std::atan2(-u, -v));
    return deg < 0. ? deg + 360. : deg;
  }
};

bool near(double value1, double value2, double maxDiff)
{
  return std::abs(value1 - value2) <= maxDiff;
}

bool isWind(const atools::grib::Wind& wind, const Uv& uv)
{
  const bool ok = near(wind.speed, uv.speed(), 0.1) && (uv.speed() < 0.1 || near(wind.dir, uv.dir(), 0.2));
  if(!ok)
    qWarning() << "Wind is" << wind.dir << wind.speed << "but expected" << uv.dir() << uv.speed();
  return ok;
}

// Writes a file having edition 2 of the GRIB format ===============================
QByteArray big(quint32 value, int size)
{
  QByteArray bytes(size, '\0');
  for(int i = 0; i < size; i++)
    bytes[i] = static_cast<char>((value >> (8 * (size - 1 - i))) & 0xff);
  return bytes;
}

/* Negative numbers have the highest bit set */
QByteArray bigSigned(int value)
{
  return big(value < 0 ? (0x80000000u | static_cast<quint32>(-value)) : static_cast<quint32>(value), 4);
}

QByteArray section(int num, const QByteArray& content)
{
  return big(static_cast<quint32>(content.size() + 5), 4) + big(static_cast<quint32>(num), 1) + content;
}

/* parameter 2 = to east, 3 = to north. Surface type 100 = Pascal, 103 = meter above ground. One byte for each degree in m/s. */
QByteArray gribMessage(const QDateTime& time, int parameter, int surfaceType, int surface, const std::function<int(int, int)>& func)
{
  QByteArray data;
  for(int row = 0; row < 181; row++)
  {
    for(int col = 0; col < 360; col++)
      data.append(static_cast<char>(func(col, row)));
  }

  const QDate d = time.date();
  const QTime t = time.time();
  QByteArray sections;
  sections += section(1, big(7, 2) + big(0, 2) + big(2, 1) + big(1, 1) + big(1, 1) + big(static_cast<quint32>(d.year()), 2) +
                      big(d.month(), 1) + big(d.day(), 1) + big(t.hour(), 1) + big(t.minute(), 1) + big(0, 1) + big(0, 1) + big(1, 1));
  sections += section(3, big(0, 1) + big(360 * 181, 4) + big(0, 1) + big(0, 1) + big(0, 2) +
                      big(6, 1) + QByteArray(15, '\0') + big(360, 4) + big(181, 4) + big(0, 4) + big(0xffffffffu, 4) +
                      bigSigned(90000000) + bigSigned(0) + big(48, 1) + bigSigned(-90000000) + bigSigned(359000000) +
                      big(1000000, 4) + big(1000000, 4) + big(0, 1));
  sections += section(4, big(0, 2) + big(0, 2) + big(2, 1) + big(static_cast<quint32>(parameter), 1) + big(2, 1) + big(0, 1) + big(81, 1) +
                      big(0, 2) + big(0, 1) + big(1, 1) + big(0, 4) + big(static_cast<quint32>(surfaceType), 1) + big(0, 1) +
                      big(static_cast<quint32>(surface), 4) + big(255, 1) + big(0, 1) + big(0, 4));
  // Reference value is zero, no scaling and eight bits for each value
  sections += section(5, big(360 * 181, 4) + big(0, 2) + big(0, 4) + big(0, 2) + big(0, 2) + big(8, 1) + big(0, 1));
  sections += section(6, big(255, 1));
  sections += section(7, data);

  const int size = 16 + static_cast<int>(sections.size()) + 4;
  return "GRIB" + big(0, 2) + big(0, 1) + big(2, 1) + big(0, 4) + big(static_cast<quint32>(size), 4) + sections + "7777";
}

const double KTS_PER_MPS = 3600. / 1852.;

} // namespace

class OnlineTest :
  public QObject
{
  Q_OBJECT

private:
  QTemporaryDir dir;
  Ui::MainWindow *ui = nullptr;
  OnlinedataController *online = nullptr;
  ol::OnlinedataManager *manager = nullptr;
  WindReporter *wind = nullptr;
  OptionData savedOptions;

  static OptionData& options()
  {
    return OptionData::instanceInternal();
  }

  QString write(const QString& name, const QByteArray& content)
  {
    const QString path = dir.filePath(name);
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
      qFatal("Cannot write %s", qPrintable(path));
    return path;
  }

  QString write(const QString& name, const QJsonDocument& doc)
  {
    return write(name, doc.toJson());
  }

  QString write(const QString& name, const QStringList& lines)
  {
    return write(name, lines.join('\n').toUtf8() + '\n');
  }

  /* One row. Null record if there is not exactly one */
  SqlRecord row(const QString& table, const QString& callsign, const QString& column = QStringLiteral("callsign")) const
  {
    atools::sql::SqlQuery query(online->getDatabase());
    query.prepare("select * from " + table + " where " + column + " = ?");
    query.bindValue(0, callsign);
    query.exec();
    SqlRecord record;
    int num = 0;
    while(query.next())
    {
      record = query.record();
      num++;
    }
    return num == 1 ? record : SqlRecord();
  }

  int count(const QString& table) const
  {
    atools::sql::SqlQuery query(online->getDatabase());
    query.exec("select count(1) from " + table);
    return query.next() ? query.valueInt(0) : -1;
  }

  static QString value(const SqlRecord& record, const char *name)
  {
    return record.isEmpty() ? QStringLiteral("no record") : record.valueStr(QLatin1String(name));
  }

  void clearOnline()
  {
    options().onlineNetwork = opts::ONLINE_NONE;
    online->optionsChanged();
  }

  bool readText(const QStringList& lines, ol::Format format, const QDateTime& last = QDateTime())
  {
    return manager->readFromWhazzup(lines.join('\n'), format, last);
  }

  bool readJson(const QJsonObject& obj, ol::Format format, const QDateTime& last = QDateTime())
  {
    return manager->readFromWhazzup(QString::fromUtf8(QJsonDocument(obj).toJson()), format, last);
  }

  /* Change network, start the download and wait until all is done */
  bool download(opts::OnlineNetwork network)
  {
    options().onlineNetwork = network;
    online->optionsChanged();
    return QTest::qWaitFor([this]() -> bool {return online->currentState == OnlinedataController::NONE;}, 5000);
  }

  static QStringList rows(SearchBaseTable *search, const QString& column = QStringLiteral("callsign"))
  {
    search->controller->loadAllRows();
    QStringList result;
    for(int i = 0; i < search->controller->getTotalRowCount(); i++)
      result.append(search->controller->getRawData(i, column).toString());
    result.sort();
    return result;
  }

  QString clientHtml(const QString& callsign) const
  {
    HtmlInfoBuilder builder(QueryManager::instance()->getQueriesGui(), true /* info */, false /* print */, false /* web */, true /* verbose */);
    const SqlRecord record = row(QStringLiteral("client"), callsign);
    SimConnectAircraft aircraft;
    online->fillAircraftFromClient(aircraft, record);
    atools::util::HtmlBuilder html(false, false);
    builder.aircraftOnlineText(aircraft, record, html);
    return html.getHtml();
  }

  QString centerHtml(const QString& callsign) const
  {
    AirspaceQueries *queries = QueryManager::instance()->getQueriesGui()->getAirspaceQueries();
    const int id = row(QStringLiteral("atc"), callsign).valueInt(QStringLiteral("atc_id"));
    const map::MapAirspace airspace = queries->getAirspaceById({id, map::AIRSPACE_SRC_ONLINE});
    HtmlInfoBuilder builder(QueryManager::instance()->getQueriesGui(), true, false, false, true);
    atools::util::HtmlBuilder html(false, false);
    builder.airspaceText(airspace, queries->getOnlineAirspaceRecordById(id), html);
    return html.getHtml();
  }

  // Test data =================================================================
  static QJsonObject vatsimPilot(const QString& callsign, int cid, const Pos& pos, int groundspeed, int heading)
  {
    return {
      {"cid", cid}, {"name", "Pilot " + QString::number(cid)}, {"callsign", callsign}, {"server", "GERMANY"},
      {"latitude", pos.getLatY()}, {"longitude", pos.getLonX()}, {"altitude", pos.getAltitude()}, {"groundspeed", groundspeed},
      {"transponder", "2345"}, {"heading", heading}, {"logon_time", "2026-01-02T03:04:05.123456Z"},
      {"flight_plan", QJsonObject {
         {"flight_rules", "I"}, {"aircraft", "B738/M"}, {"departure", "EDDF"}, {"arrival", "EDDM"}, {"alternate", "EDDN"},
         {"cruise_tas", "450"}, {"altitude", "33000"}, {"deptime", "1015"}, {"enroute_time", "0125"}, {"fuel_time", "0310"},
         {"remarks", "PBN/A1"}, {"route", "WAYAA Y163 WAYDD"}}}};
  }

  static QJsonObject vatsimJson(const QString& time)
  {
    return {
      {"general", QJsonObject {{"version", 3}, {"reload", 2}, {"update_timestamp", time}}},
      {"pilots", QJsonArray {vatsimPilot("DLH123", 1001, Pos(9.f, 49.f, 7000.f), 300, 90),
                             vatsimPilot("BAW7", 1002, Pos(10.f, 49.5f, 21000.f), 10, 180)}},
      {"controllers", QJsonArray {
         QJsonObject {{"cid", 2001}, {"name", "Controller One"}, {"callsign", "EDDF_TWR"}, {"frequency", "119.900"}, {"facility", 4},
                      {"server", "GERMANY"}, {"visual_range", 50}, {"text_atis", QJsonArray {"Frankfurt Tower", "Info A"}},
                      {"last_updated", "2026-01-02T05:06:07.1234567Z"}, {"logon_time", "2026-01-02T04:00:00.1234567Z"}},
         QJsonObject {{"cid", 2002}, {"name", "Controller Two"}, {"callsign", "EDGG_CTR"}, {"frequency", "127.725"}, {"facility", 6},
                      {"server", "GERMANY"}, {"visual_range", 300}, {"text_atis", QJsonValue()},
                      {"last_updated", "2026-01-02T05:06:07.1234567Z"}, {"logon_time", "2026-01-02T04:00:00.1234567Z"}}}},
      {"servers", QJsonArray {QJsonObject {{"ident", "GERMANY"}, {"hostname_or_ip", "127.0.0.2"}, {"location", "Berlin"},
                                           {"name", "Server One"}}}},
      {"prefiles", QJsonArray {QJsonObject {
                                 {"cid", 1003}, {"name", "Pilot 1003"}, {"callsign", "PRE1"},
                                 {"flight_plan", QJsonObject {{"departure", "EDDS"}, {"arrival", "EDDN"}, {"enroute_time", "0040"}}}}}}};
  }

  static QJsonArray transceivers()
  {
    const auto trans = [](qint64 frequency, double lat, double lon) -> QJsonObject {
                         return {{"id", 0}, {"frequency", frequency}, {"latDeg", lat}, {"lonDeg", lon}, {"heightMslM", 100.}};
                       };
    return {QJsonObject {{"callsign", "EDDF_TWR"}, {"transceivers", QJsonArray {trans(119900000, 50., 8.5), trans(118775000, 50.2, 8.7)}}},
      QJsonObject {{"callsign", "DLH123"}, {"transceivers", QJsonArray {trans(119900000, 49., 9.)}}}};
  }

  static QJsonObject ivaoJson(const QString& time)
  {
    return {
      {"updatedAt", time},
      {"servers", QJsonArray {QJsonObject {{"id", "SHARD1"}, {"hostname", "shard1.example"}, {"description", "Network Server"}, {"countryId", "FR"}}}},
      {"voiceServers", QJsonArray {QJsonObject {{"id", "VOICE1"}, {"hostname", "voice1.example"}, {"description", "Voice Server"}, {"countryId", "DE"}}}},
      {"clients", QJsonObject {
         {"pilots", QJsonArray {QJsonObject {
                                  {"id", 50001}, {"userId", 3001}, {"callsign", "ROT071"}, {"serverId", "SHARD1"}, {"softwareTypeId", "altitude"},
                                  {"createdAt", "2026-01-02T06:57:00.000Z"},
                                  {"flightPlan", QJsonObject {
                                     {"aircraftId", "SR22"}, {"departureId", "EDDS"}, {"arrivalId", "EDDN"}, {"alternativeId", "EDDM"}, {"alternative2Id", "EDDF"},
                                     {"route", "WAYBB WAYCC"}, {"remarks", "RMK/TEST"}, {"speed", "N0160"}, {"level", "F090"}, {"flightRules", "V"}, {"flightType", "G"},
                                     {"eet", 4500}, {"endurance", 19800}, {"departureTime", 25500}, {"actualDepartureTime", 26100}, {"peopleOnBoard", 3}}},
                                  {"pilotSession", QJsonObject {{"simulatorId", "MS2020"}}},
                                  {"lastTrack", QJsonObject {{"altitude", 8950}, {"groundSpeed", 155}, {"heading", 45}, {"latitude", 49.1}, {"longitude", 9.8},
                                                             {"onGround", false}, {"state", "En Route"}, {"transponder", 7000}}}}}},
         {"atcs", QJsonArray {QJsonObject {
                                {"id", 50002}, {"userId", 3002}, {"callsign", "EDMM_APP"}, {"serverId", "SHARD1"}, {"createdAt", "2026-01-02T05:00:00.000Z"},
                                {"atcSession", QJsonObject {{"frequency", 123.9}, {"position", "APP"}}},
                                {"atis", QJsonObject {{"lines", QJsonArray {"Munich Approach", "TRL FL070", ""}}, {"timestamp", "2026-01-02T05:30:00.000Z"}}},
                                {"lastTrack", QJsonObject {{"distance", 60}, {"latitude", 48.35}, {"longitude", 11.79}}}}}},
         {"observers", QJsonArray {QJsonObject {
                                     {"id", 50003}, {"userId", 3003}, {"callsign", "XX_OBS"}, {"serverId", "SHARD1"}, {"createdAt", "2026-01-02T05:00:00.000Z"},
                                     {"atcSession", QJsonObject {{"frequency", 199.998}, {"position", QJsonValue()}}},
                                     {"lastTrack", QJsonObject {{"distance", 40}, {"latitude", 49.}, {"longitude", 11.}}}}}}}}};
  }

  static Columns textPilot()
  {
    return {{0, "TXT1"}, {1, "4001"}, {2, "Text Pilot"}, {3, "PILOT"}, {5, "49.25"}, {6, "9.75"}, {7, "FL120"}, {8, "250"}, {9, "A320"},
      {10, "N0400"}, {11, "EDDF"}, {12, "F360"}, {13, "EDDM"}, {14, "SRV1"}, {17, "4321"}, {21, "I"}, {22, "0930"}, {23, "945"}, {24, "1"},
      {25, "20"}, {26, "2"}, {27, "45"}, {28, "EDDN"}, {29, "REMARK"}, {30, "EDDF WAYAA EDDM"}, {37, "20260102030405"}, {38, "135"}};
  }

  static Columns textCenter()
  {
    return {{0, "EDDS_GND"}, {1, "4002"}, {2, "Text Center"}, {3, "ATC"}, {4, "121.900&118.800"}, {5, "48.69"}, {6, "9.22"}, {14, "SRV1"},
      {18, "3"}, {19, "25"}, {35, "$ Stuttgart Ground^\u00a7Second line"}, {36, "20260102040506"}, {37, "20260102030405"}};
  }

  static QStringList general(const QString& time)
  {
    return {"; comment", "!GENERAL:", "VERSION = 8", "RELOAD = 3", "UPDATE = " + time, ""};
  }

private slots:
  void initTestCase()
  {
    QVERIFY(dir.isValid());
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    ui = NavApp::getMainUi();
    online = NavApp::getOnlinedataController();
    manager = online->manager;
    wind = NavApp::getWindReporter();
    savedOptions = options();
    clearOnline();
    QCOMPARE(count("client"), 0);
  }

  void cleanup()
  {
    dialogAnswer = nullptr;
  }

  void cleanupTestCase()
  {
    clearOnline();
    NavApp::getTrackController()->deleteTracks();
    options() = savedOptions;
    options().onlineNetwork = opts::ONLINE_NONE;
  }

  // Online networks, text format =================================================================
  void textStatus()
  {
    bool gzip = true, json = true;
    manager->readFromStatus("; url0=ignored\n# url0=ignored\nurl0=first\nurl1= servers \nmsg0=Hello = World\n");
    QCOMPARE(manager->getWhazzupUrlFromStatus(gzip, json), QStringLiteral("first"));
    QVERIFY(!gzip && !json);
    QCOMPARE(manager->getWhazzupVoiceUrlFromStatus(), QStringLiteral("servers"));
    QCOMPARE(manager->getMessageFromStatus(), QStringLiteral("Hello = World"));

    // All addresses are used one after the other
    manager->readFromStatus("url0=a\nurl0=b\nurl0=c\n");
    QSet<QString> urls;
    for(int i = 0; i < 3; i++)
      urls.insert(manager->getWhazzupUrlFromStatus(gzip, json));
    QCOMPARE(urls, QSet<QString>({"a", "b", "c"}));

    manager->readFromStatus("url0=a\ngzurl0=packed\n");
    QCOMPARE(manager->getWhazzupUrlFromStatus(gzip, json), QStringLiteral("packed"));
    QVERIFY(gzip && !json);

    manager->readFromStatus("url0=a\ngzurl0=packed\njson3=new\n");
    QCOMPARE(manager->getWhazzupUrlFromStatus(gzip, json), QStringLiteral("new"));
    QVERIFY(!gzip && json);
    manager->readFromStatus(QString());
    QCOMPARE(manager->getWhazzupUrlFromStatus(gzip, json), QString());
  }

  void textVatsim()
  {
    Columns slow = textPilot(), prefile = textPilot();
    slow.insert({{0, "SLOW"}, {1, "4003"}, {7, "F065"}, {8, "29"}});
    prefile.insert({{0, "PREF"}, {1, "4004"}, {5, ""}, {6, ""}});
    QVERIFY(readText(general("20260102100000") + QStringList {
        "!CLIENTS:", textLine(textPilot()), textLine(slow), textLine(textCenter()), "!SERVERS:", "SRV1:host1:Paris:Server One:1:",
        "!VOICE SERVERS:", "voice.host:Rome:Voice One:1:R:", "!PREFILE:", textLine(prefile), "; END"}, ol::VATSIM));
    QCOMPARE(manager->getLastUpdateTimeFromWhazzup(), utc(2026, 1, 2, 10, 0));
    QCOMPARE(manager->getReloadMinutesFromWhazzup(), 3);
    QCOMPARE(count("client"), 3);
    QCOMPARE(count("atc"), 1);

    const SqlRecord pilot = row("client", "TXT1");
    const QMap<const char *, QString> expected {
      {"vid", "4001"}, {"name", "Text Pilot"}, {"client_type", "PILOT"}, {"altitude", "12000"}, {"groundspeed", "250"},
      {"flightplan_aircraft", "A320"}, {"flightplan_cruising_speed", "N0400"}, {"flightplan_cruising_level", "F360"},
      {"flightplan_departure_aerodrome", "EDDF"}, {"flightplan_destination_aerodrome", "EDDM"}, {"server", "SRV1"},
      {"transponder_code", "4321"}, {"flightplan_flight_rules", "I"}, {"flightplan_departure_time", "0930"},
      {"flightplan_actual_departure_time", "945"}, {"flightplan_enroute_minutes", "80"}, {"flightplan_endurance_minutes", "165"},
      // Actual departure plus time en route
      {"flightplan_estimated_arrival_time", "1105"},
      {"flightplan_alternate_aerodrome", "EDDN"}, {"flightplan_other_info", "REMARK"}, {"flightplan_route", "EDDF WAYAA EDDM"},
      {"heading", "135"}, {"on_ground", "0"}, {"state", ""}};
    for(auto it = expected.begin(); it != expected.end(); ++it)
      QVERIFY2(value(pilot, it.key()) == it.value(), qPrintable(it.key() + (" " + value(pilot, it.key()))));
    QCOMPARE(pilot.valueFloat("lonx"), 9.75f);
    QCOMPARE(pilot.valueFloat("laty"), 49.25f);
    QCOMPARE(pilot.valueDateTime("connection_time").toString("yyyyMMddHHmmss"), QStringLiteral("20260102030405"));

    QCOMPARE(value(row("client", "SLOW"), "altitude"), QStringLiteral("6500"));
    QCOMPARE(value(row("client", "SLOW"), "on_ground"), QStringLiteral("1"));
    QCOMPARE(value(row("client", "PREF"), "state"), QStringLiteral("Prefile"));
    QVERIFY(row("client", "PREF").isNull("lonx"));

    const SqlRecord center = row("atc", "EDDS_GND");
    QCOMPARE(value(center, "frequency"), QStringLiteral("118800&121900"));
    QCOMPARE(value(center, "type"), QStringLiteral("G"));
    QCOMPARE(value(center, "com_type"), QStringLiteral("G"));
    QCOMPARE(value(center, "visual_range"), QStringLiteral("25"));
    QCOMPARE(value(center, "atis"), QStringLiteral("Stuttgart Ground\nSecond line"));
    // Bounding rectangle has the size of the circle
    const double radius = center.valueDouble("radius");
    QVERIFY(radius > 0.);
    QVERIFY(near(center.valueDouble("max_laty"), 48.69 + radius / 60., 0.01));
    QVERIFY(near(center.valueDouble("min_laty"), 48.69 - radius / 60., 0.01));

    QCOMPARE(count("server"), 2);
    QCOMPARE(value(row("server", "host1", "hostname"), "ident"), QStringLiteral("SRV1"));
    QCOMPARE(value(row("server", "host1", "hostname"), "location"), QStringLiteral("Paris"));
    QCOMPARE(value(row("server", "host1", "hostname"), "name"), QStringLiteral("Server One"));
    QCOMPARE(value(row("server", "voice.host", "hostname"), "location"), QStringLiteral("Rome"));
    QCOMPARE(value(row("server", "voice.host", "hostname"), "voice_type"), QStringLiteral("R"));
  }

  void textFacilityTypes_data()
  {
    QTest::addColumn<QString>("facility");
    QTest::addColumn<QString>("type");
    QTest::newRow("observer") << "0" << "OBS";
    QTest::newRow("information") << "1" << "C";
    QTest::newRow("delivery") << "2" << "CL";
    QTest::newRow("ground") << "3" << "G";
    QTest::newRow("tower") << "4" << "T";
    QTest::newRow("approach") << "5" << "A";
    QTest::newRow("center") << "6" << "C";
    QTest::newRow("departure") << "7" << "D";
  }

  void textFacilityTypes()
  {
    QFETCH(QString, facility);
    QFETCH(QString, type);
    Columns center = textCenter();
    center.insert(18, facility);
    QVERIFY(readText({"!CLIENTS:", textLine(center)}, ol::VATSIM));
    QCOMPARE(value(row("atc", "EDDS_GND"), "type"), type);
    QCOMPARE(value(row("atc", "EDDS_GND"), "facility_type"), facility);
  }

  void textIvao()
  {
    Columns pilot = textPilot();
    pilot.insert({{37, "20260102070809"}, {38, "IvAp"}, {42, "EDDS"}, {43, "S"}, {44, "120"}, {45, "270"}, {46, "1"}, {47, "11"}});
    QVERIFY(readText(general("20260102110000") + QStringList {"!CLIENTS", textLine(pilot)}, ol::IVAO));
    const SqlRecord record = row("client", "TXT1");
    QCOMPARE(value(record, "flightplan_2nd_alternate_aerodrome"), QStringLiteral("EDDS"));
    QCOMPARE(value(record, "flightplan_type_of_flight"), QStringLiteral("S"));
    QCOMPARE(value(record, "flightplan_persons_on_board"), QStringLiteral("120"));
    QCOMPARE(value(record, "heading"), QStringLiteral("270"));
    // Fast but the network knows better
    QCOMPARE(value(record, "on_ground"), QStringLiteral("1"));
    QCOMPARE(value(record, "simulator"), QStringLiteral("11"));
    QCOMPARE(record.valueDateTime("connection_time").toString("yyyyMMddHHmmss"), QStringLiteral("20260102070809"));
  }

  void textOldFileIsIgnored()
  {
    QVERIFY(readText(general("20260102120000") + QStringList {"!CLIENTS:", textLine(textPilot())}, ol::VATSIM));
    Columns other = textPilot();
    other.insert(0, "OTHER");
    const QStringList lines {"!CLIENTS:", textLine(other)};
    QVERIFY(!readText(general("20260102120000") + lines, ol::VATSIM, utc(2026, 1, 2, 12, 0)));
    QVERIFY(row("client", "OTHER").isEmpty());
    const bool kept = !row("client", "TXT1").isEmpty();
    QVERIFY(readText(general("20260102120100") + lines, ol::VATSIM, utc(2026, 1, 2, 12, 0)));
    QVERIFY(!row("client", "OTHER").isEmpty() && row("client", "TXT1").isEmpty());
    QVERIFY(kept);
  }

  void textArrivalAfterMidnight()
  {
    Columns pilot = textPilot();
    pilot.insert({{22, "2330"}, {23, "2330"}, {24, "1"}, {25, "0"}});
    QVERIFY(readText({"!CLIENTS:", textLine(pilot)}, ol::VATSIM));
    KNOWN_BUG("Estimated arrival is missing if after midnight");
    QCOMPARE(value(row("client", "TXT1"), "flightplan_estimated_arrival_time"), QStringLiteral("0030"));
  }

  /* The pilot has already filed the plan for the next flight */
  void textPrefileKeepsOnlineAircraft()
  {
    Columns prefile = textPilot();
    prefile.insert({{3, ""}, {5, ""}, {6, ""}, {7, ""}, {8, ""}});
    QVERIFY(readText({"!CLIENTS:", textLine(textPilot()), "!PREFILE:", textLine(prefile)}, ol::VATSIM));
    KNOWN_BUG("Aircraft disappears from the map if the same pilot has a prefiled flight plan");
    QVERIFY(!row("client", "TXT1").isEmpty() && !row("client", "TXT1").isNull("lonx"));
  }

  void textAirportsAreNoServers()
  {
    manager->clearData();
    QVERIFY(readText({"!AIRPORTS", "EDDF:EDDF 021020Z 27010KT CAVOK 10/05 Q1013"}, ol::IVAO));
    KNOWN_BUG("Lines of the section !AIRPORTS are added as voice servers");
    QCOMPARE(count("server"), 0);
  }

  void idsAreKept()
  {
    QVERIFY(readText({"!CLIENTS:", textLine(textPilot()), textLine(textCenter())}, ol::VATSIM));
    const int client = row("client", "TXT1").valueInt("client_id"), center = row("atc", "EDDS_GND").valueInt("atc_id");
    Columns first = textPilot(), moved = textPilot();
    first.insert({{0, "FIRST"}, {1, "4999"}});
    moved.insert(5, "48.5");
    QVERIFY(readText({"!CLIENTS:", textLine(first), textLine(moved), textLine(textCenter())}, ol::VATSIM));
    QCOMPARE(row("client", "TXT1").valueInt("client_id"), client);
    QCOMPARE(row("atc", "EDDS_GND").valueInt("atc_id"), center);
    QVERIFY(row("client", "FIRST").valueInt("client_id") != client);
    QCOMPARE(manager->getClientRecordById(client).valueStr("callsign"), QStringLiteral("TXT1"));
    QCOMPARE(manager->getNumClients(), 2);
    const SimConnectAircraft aircraft = online->getClientAircraftById(client);
    QCOMPARE(aircraft.getAirplaneRegistration(), QStringLiteral("TXT1"));
    QVERIFY(near(aircraft.getPosition().getLatY(), 48.5, 0.001));
    QCOMPARE(aircraft.getFromIdent(), QStringLiteral("EDDF"));
    QCOMPARE(aircraft.getToIdent(), QStringLiteral("EDDM"));
    // Octal number
    QCOMPARE(aircraft.getTransponderCode(), qint16(04321));
    QVERIFY(aircraft.isOnline());
  }

  // Online networks, JSON format =================================================================
  void jsonVatsim()
  {
    manager->clearData();
    manager->readFromTransceivers(QString::fromUtf8(QJsonDocument(transceivers()).toJson()));
    QVERIFY(readJson(vatsimJson("2026-01-02T10:00:00.1234567Z"), ol::VATSIM_JSON3));
    QCOMPARE(manager->getReloadMinutesFromWhazzup(), 2);
    QCOMPARE(manager->getLastUpdateTimeFromWhazzup().toString("yyyyMMddHHmmss"), QStringLiteral("20260102100000"));
    QCOMPARE(count("client"), 3);
    QCOMPARE(count("atc"), 2);

    const SqlRecord pilot = row("client", "DLH123");
    const QMap<const char *, QString> expected {
      {"vid", "1001"}, {"name", "Pilot 1001"}, {"client_type", "PILOT"}, {"altitude", "7000"}, {"groundspeed", "300"},
      {"flightplan_aircraft", "B738/M"}, {"flightplan_cruising_speed", "450"}, {"flightplan_cruising_level", "33000"},
      {"flightplan_departure_aerodrome", "EDDF"}, {"flightplan_destination_aerodrome", "EDDM"}, {"server", "GERMANY"},
      {"transponder_code", "2345"}, {"flightplan_flight_rules", "I"}, {"flightplan_departure_time", "1015"},
      {"flightplan_enroute_minutes", "85"}, {"flightplan_endurance_minutes", "190"}, {"flightplan_estimated_arrival_time", "1140"},
      {"flightplan_alternate_aerodrome", "EDDN"}, {"flightplan_other_info", "PBN/A1"}, {"flightplan_route", "WAYAA Y163 WAYDD"},
      {"heading", "90"}, {"on_ground", "0"}};
    for(auto it = expected.begin(); it != expected.end(); ++it)
      QVERIFY2(value(pilot, it.key()) == it.value(), qPrintable(it.key() + (" " + value(pilot, it.key()))));
    QCOMPARE(pilot.valueDateTime("connection_time").toString("yyyyMMddHHmmss"), QStringLiteral("20260102030405"));
    QCOMPARE(value(row("client", "BAW7"), "on_ground"), QStringLiteral("1"));
    QCOMPARE(value(row("client", "PRE1"), "state"), QStringLiteral("Prefile"));

    // Position is the center of all transceivers and all frequencies are used
    const SqlRecord tower = row("atc", "EDDF_TWR");
    QCOMPARE(value(tower, "frequency"), QStringLiteral("118775&119900"));
    QVERIFY(near(tower.valueDouble("lonx"), 8.6, 0.001));
    QVERIFY(near(tower.valueDouble("laty"), 50.1, 0.001));
    QCOMPARE(value(tower, "vid"), QStringLiteral("2001"));
    QCOMPARE(value(tower, "type"), QStringLiteral("T"));
    QCOMPARE(value(tower, "atis"), QStringLiteral("Frankfurt Tower\nInfo A"));
    QCOMPARE(tower.valueDateTime("atis_time").toString("HHmm"), QStringLiteral("0506"));
    // No transceivers
    QCOMPARE(value(row("atc", "EDGG_CTR"), "frequency"), QStringLiteral("127725"));
    QVERIFY(row("atc", "EDGG_CTR").isNull("lonx"));
    QCOMPARE(value(row("server", "GERMANY", "ident"), "hostname"), QStringLiteral("127.0.0.2"));

    // Same and older time is not read again
    QVERIFY(!readJson(vatsimJson("2026-01-02T10:00:00Z"), ol::VATSIM_JSON3, utc(2026, 1, 2, 10, 0)));
    QCOMPARE(count("client"), 3);
  }

  void jsonLastControllerLeaves()
  {
    QJsonObject json = vatsimJson("2026-01-02T10:05:00Z");
    QVERIFY(readJson(json, ol::VATSIM_JSON3));
    QCOMPARE(count("atc"), 2);
    json.insert("controllers", QJsonArray());
    json.insert("general", QJsonObject {{"update_timestamp", "2026-01-02T10:06:00Z"}});
    QVERIFY(readJson(json, ol::VATSIM_JSON3));
    KNOWN_BUG("Centers are shown forever after the last one went offline");
    QCOMPARE(count("atc"), 0);
  }

  void jsonIvao()
  {
    manager->clearData();
    QVERIFY(readJson(ivaoJson("2026-01-02T11:00:00.000Z"), ol::IVAO_JSON2));
    const SqlRecord pilot = row("client", "ROT071");
    const QMap<const char *, QString> expected {
      {"vid", "3001"}, {"altitude", "8950"}, {"groundspeed", "155"}, {"flightplan_aircraft", "SR22"},
      {"flightplan_cruising_speed", "N0160"}, {"flightplan_cruising_level", "F090"}, {"flightplan_departure_aerodrome", "EDDS"},
      {"flightplan_destination_aerodrome", "EDDN"}, {"server", "SHARD1"}, {"transponder_code", "7000"}, {"flightplan_flight_rules", "V"},
      {"flightplan_type_of_flight", "G"},
      // Given in seconds: 25500 = 7:05, 26100 = 7:15, 4500 = 1:15, 19800 = 5:30
      {"flightplan_departure_time", "0705"}, {"flightplan_actual_departure_time", "0715"}, {"flightplan_enroute_minutes", "75"},
      {"flightplan_endurance_minutes", "330"}, {"flightplan_estimated_arrival_time", "0830"},
      {"flightplan_alternate_aerodrome", "EDDM"}, {"flightplan_2nd_alternate_aerodrome", "EDDF"}, {"flightplan_persons_on_board", "3"},
      {"flightplan_other_info", "RMK/TEST"}, {"flightplan_route", "WAYBB WAYCC"}, {"heading", "45"}, {"on_ground", "0"}, {"state", "En Route"}};
    for(auto it = expected.begin(); it != expected.end(); ++it)
      QVERIFY2(value(pilot, it.key()) == it.value(), qPrintable(it.key() + (" " + value(pilot, it.key()))));

    const SqlRecord center = row("atc", "EDMM_APP");
    QCOMPARE(value(center, "frequency"), QStringLiteral("123900"));
    QCOMPARE(value(center, "type"), QStringLiteral("A"));
    QCOMPARE(value(center, "visual_range"), QStringLiteral("60"));
    QCOMPARE(value(center, "atis"), QStringLiteral("Munich Approach\nTRL FL070"));
    QCOMPARE(value(row("atc", "XX_OBS"), "type"), QStringLiteral("OBS"));
    QCOMPARE(count("server"), 2);
    QCOMPARE(value(row("server", "SHARD1", "ident"), "location"), QStringLiteral("FR"));
    QCOMPARE(value(row("server", "VOICE1", "ident"), "voice_type"), QStringLiteral("T"));
    KNOWN_BUG("Number of the connection is shown instead of the user id for IVAO centers");
    QCOMPARE(value(center, "vid"), QStringLiteral("3002"));
  }

  void jsonIvaoWithoutDeparture()
  {
    QJsonObject json = ivaoJson("2026-01-02T11:05:00.000Z"), clients = json.value("clients").toObject(),
                pilot = clients.value("pilots").toArray().first().toObject();
    pilot.insert("flightPlan", QJsonValue());
    clients.insert("pilots", QJsonArray {pilot});
    json.insert("clients", clients);
    QVERIFY(readJson(json, ol::IVAO_JSON2));
    KNOWN_BUG("Departure 00:00 is shown for IVAO pilots without flight plan");
    QCOMPARE(value(row("client", "ROT071"), "flightplan_departure_time"), QString());
  }

  void jsonBroken()
  {
    for(const char *text : {"", "[]", "{", "{\"pilots\":5,\"controllers\":\"x\"}", "{\"pilots\":[1,null,[]]}"})
    {
      manager->readFromWhazzup(QLatin1String(text), ol::VATSIM_JSON3, QDateTime());
      manager->readFromWhazzup(QLatin1String(text), ol::IVAO_JSON2, QDateTime());
      manager->readFromTransceivers(QLatin1String(text));
    }
    QVERIFY(readText({"!CLIENTS:", "A", ":::", "!SERVERS:", "x", "!VOICE", "", "!GENERAL", "UPDATE"}, ol::VATSIM));
    manager->clearData();
    QCOMPARE(count("client") + count("atc") + count("server"), 0);
  }

  // Downloads =================================================================
  void downloadVatsim()
  {
    options().onlineVatsimTransceiverUrl = write("transceivers.json", QJsonDocument(transceivers()));
    // The program accepts packed files too
    const QString json = write("vatsim.json", atools::zip::gzipCompress(QJsonDocument(vatsimJson("2026-01-02T12:00:00Z")).toJson()));
    options().onlineVatsimStatusUrl = write("status.txt", QStringList {"json3=" + json, "msg0=Message of the network"});
    shownDialogTexts.clear();
    QSignalSpy spy(online, &OnlinedataController::onlineClientAndAtcUpdated);
    QVERIFY(download(opts::ONLINE_VATSIM));
    QCOMPARE(count("client"), 3);
    QVERIFY(near(row("atc", "EDDF_TWR").valueDouble("lonx"), 8.6, 0.001));
    // One for removing the old data and one after download
    QCOMPARE(spy.size(), 2);
    QCOMPARE(online->getNetwork(), QStringLiteral("VATSIM"));
    QVERIFY(online->isNetworkActive() && online->hasData());
    QVERIFY(online->downloadTimer.isActive());
    QTRY_VERIFY(shownDialogTexts.join(' ').contains("Message of the network"));
  }

  void downloadIvao()
  {
    options().onlineIvaoWhazzupUrl = write("ivao.json", QJsonDocument(ivaoJson("2026-01-02T12:00:00Z")));
    QVERIFY(download(opts::ONLINE_IVAO));
    QVERIFY(!row("client", "ROT071").isEmpty());
    QVERIFY(row("client", "DLH123").isEmpty());
    QCOMPARE(online->getNetwork(), QStringLiteral("IVAO"));
  }

  void downloadCustomStatus()
  {
    const QString whazzup = write("whazzup.txt", general("20260102120000") +
                                  QStringList {"!CLIENTS:", textLine(textPilot()), textLine(textCenter())});
    const QString servers = write("servers.txt", general("20260102120100") + QStringList {"!SERVERS:", "SRV1:host1:Paris:Server One:1:"});
    options().onlineStatusUrl = write("status2.txt", QStringList {"url0=" + whazzup, "url1=" + servers});
    options().onlineFormat = opts::ONLINE_FORMAT_VATSIM;
    QVERIFY(download(opts::ONLINE_CUSTOM_STATUS));
    QCOMPARE(count("client"), 1);
    QCOMPARE(count("atc"), 1);
    QCOMPARE(count("server"), 1);
  }

  void downloadCustom()
  {
    options().onlineWhazzupUrl = dir.filePath("whazzup.txt");
    QVERIFY(download(opts::ONLINE_CUSTOM));
    QCOMPARE(count("client"), 1);
    QCOMPARE(online->getNetwork(), QStringLiteral("Custom Network"));
  }

  void downloadMissingFile()
  {
    options().onlineWhazzupUrl = dir.filePath("missing.txt");
    QVERIFY(download(opts::ONLINE_CUSTOM));
    QCOMPARE(count("client"), 0);
    QVERIFY(!online->hasData());
  }

  void networkDisabled()
  {
    options().onlineWhazzupUrl = dir.filePath("whazzup.txt");
    QVERIFY(download(opts::ONLINE_CUSTOM));
    QVERIFY(online->hasData());
    clearOnline();
    QVERIFY(!online->hasData() && !online->isNetworkActive());
    QVERIFY(!online->downloadTimer.isActive());
    QCOMPARE(online->getNetwork(), QString());
  }

  /* All steps of a network using the text format are repeated */
  void mapIsUpdatedAfterServerDownload()
  {
    const Marble::GeoDataLatLonBox box(50., 48., 11., 8., Marble::GeoDataCoordinates::Degree);
    const MapLayer *layer = NavApp::getMapWidgetGui()->getMapPaintLayer()->getMapLayer();
    options().onlineStatusUrl = dir.filePath("status2.txt");
    options().onlineFormat = opts::ONLINE_FORMAT_VATSIM;
    QVERIFY(download(opts::ONLINE_CUSTOM_STATUS));
    bool overflow = false;
    QCOMPARE(online->getAircraft(box, layer, false, overflow)->size(), 1);
    QVERIFY(near(online->getAircraftFromCache()->constFirst().getPosition().getLatY(), 49.25, 0.001));

    // Next download a while later having also a new server list
    Columns moved = textPilot();
    moved.insert(5, "49.5");
    write("whazzup.txt", general("20260102120500") + QStringList {"!CLIENTS:", textLine(moved), textLine(textCenter())});
    online->lastServerDownload = QDateTime::fromSecsSinceEpoch(0);
    online->startProcessing();
    QTRY_COMPARE(online->currentState, OnlinedataController::NONE);
    QVERIFY(near(row("client", "TXT1").valueDouble("laty"), 49.5, 0.001));
    const double lat = online->getAircraft(box, layer, false, overflow)->constFirst().getPosition().getLatY();
    clearOnline();
    QVERIFY(near(lat, 49.5, 0.001));
  }

  // Search and information =================================================================
  void search()
  {
    options().onlineVatsimStatusUrl = dir.filePath("status.txt");
    QVERIFY(download(opts::ONLINE_VATSIM));
    SearchController *controller = NavApp::getSearchController();
    OnlineClientSearch *clients = controller->getOnlineClientSearch();
    OnlineCenterSearch *centers = controller->getOnlineCenterSearch();
    QCOMPARE(rows(clients), QStringList({"BAW7", "DLH123", "PRE1"}));
    QCOMPARE(rows(centers), QStringList({"EDDF_TWR", "EDGG_CTR"}));
    QCOMPARE(rows(controller->getOnlineServerSearch(), "ident"), QStringList({"GERMANY"}));

    const auto filtered = [](QLineEdit *edit, const QString& text, SearchBaseTable *table) -> QStringList {
                            edit->setText(text);
                            QTest::qWait(600); // Search starts with a delay
                            const QStringList result = rows(table);
                            edit->clear();
                            QTest::qWait(600);
                            return result;
                          };
    QCOMPARE(filtered(ui->lineEditOnlineClientCallsign, "dlh", clients), QStringList({"DLH123"}));
    QCOMPARE(filtered(ui->lineEditOnlineClientName, "Pilot 1002", clients), QStringList({"BAW7"}));
    QCOMPARE(filtered(ui->lineEditOnlineClientDeparture, "EDDS", clients), QStringList({"PRE1"}));
    QCOMPARE(filtered(ui->lineEditOnlineClientDestination, "EDDM", clients), QStringList({"BAW7", "DLH123"}));
    QCOMPARE(filtered(ui->lineEditOnlineClientServer, "GERM", clients), QStringList({"BAW7", "DLH123"}));
    QCOMPARE(filtered(ui->lineEditOnlineCenterCallsign, "EDGG", centers), QStringList({"EDGG_CTR"}));
    QCOMPARE(filtered(ui->lineEditOnlineCenterName, "Controller One", centers), QStringList({"EDDF_TWR"}));
    QCOMPARE(rows(clients).size(), 3);

    // Facility types in the list
    QStringList found;
    ui->comboBoxOnlineCenterFacilityType->setCurrentIndex(1); // All except observers
    QTest::qWait(50);
    QCOMPARE(rows(centers), QStringList({"EDDF_TWR", "EDGG_CTR"}));
    for(int i = 2; i < ui->comboBoxOnlineCenterFacilityType->count(); i++)
    {
      ui->comboBoxOnlineCenterFacilityType->setCurrentIndex(i);
      QTest::qWait(50);
      const QStringList result = rows(centers);
      if(!result.isEmpty())
        found.append(ui->comboBoxOnlineCenterFacilityType->currentText() + "=" + result.join(' '));
    }
    ui->comboBoxOnlineCenterFacilityType->setCurrentIndex(0);
    QCOMPARE(found, QStringList({"Tower=EDDF_TWR", "ACC=EDGG_CTR"}));
  }

  void aircraftInformation()
  {
    const QString text = plain(clientHtml("DLH123"));
    for(const QString& part : {QStringLiteral("VID: 1001"), QStringLiteral("Name: Pilot 1001"), QStringLiteral("Server: GERMANY"),
                               QStringLiteral("Flight Rules: I"), QStringLiteral("Departure Time: 10:15 UTC"),
                               QStringLiteral("Estimated Arrival Time: 11:40 UTC"), QStringLiteral("Alternate: EDDN"),
                               QStringLiteral("Route: EDDF WAYAA Y163 WAYDD EDDM"), QStringLiteral("Other Information: PBN/A1")})
      QVERIFY2(text.contains(part), qPrintable(part + " | " + text));
    QVERIFY(text.contains("1:25") && text.contains("3:10"));
    QVERIFY(plain(clientHtml("PRE1")).contains("State: Prefile"));
  }

  void centerInformation()
  {
    const QString html = centerHtml("EDDF_TWR"), text = plain(html);
    for(const QString& part : {QStringLiteral("(VATSIM)"), QStringLiteral("VID: 2001"), QStringLiteral("Name: Controller One"),
                               QStringLiteral("Facility Type: Tower"), number(118.775, 3) + ", " + number(119.9, 3) + " MHz"})
      QVERIFY2(text.contains(part), qPrintable(part + " | " + text));
    QVERIFY(text.contains("Visual Range: " + plain(Unit::distNm(50.f))));
    QVERIFY(text.contains("Frankfurt Tower") && text.contains("Info A"));
    QVERIFY(plain(centerHtml("EDGG_CTR")).contains("cannot be shown on the map"));
  }

  void aircraftInformationIvao()
  {
    QVERIFY(download(opts::ONLINE_IVAO));
    const QString text = plain(clientHtml("ROT071"));
    for(const QString& part : {QStringLiteral("State: En Route"), QStringLiteral("N0160 (") + plain(Unit::speedKts(160.f)) + ")",
                               QStringLiteral("F090 (") + plain(Unit::altFeet(9000.f)) + ")", QStringLiteral("Alternates: EDDM, EDDF"),
                               QStringLiteral("Type of Flight: G"), QStringLiteral("Persons on Board: 3"),
                               QStringLiteral("Actual Departure Time: 07:15 UTC")})
      QVERIFY2(text.contains(part), qPrintable(part + " | " + text));
    KNOWN_BUG("Simulator is never shown for IVAO since the network sends a text");
    QVERIFY2(text.contains("Simulator: "), qPrintable(text));
    clearOnline();
  }

  // Shadow aircraft =================================================================
  static SimConnectData simData(const Pos& pos, float groundSpeed, float heading)
  {
    // Ground speed is 20 kts above the given one
    SimConnectData data = SimConnectData::buildDebugMovingAircraft(pos, Pos(pos.getLonX() - 0.1f, pos.getLatY(), pos.getAltitude()), false, 0.f,
                                                                   groundSpeed - 20.f, 60.f, 300.f, 0.f, 9000.f, 0.f, false, false);
    data.setPacketId(1);
    data.getUserAircraft().headingTrueDeg = heading;
    data.getUserAircraft().groundSpeedKts = groundSpeed;
    data.getUserAircraft().indicatedAltitudeFt = pos.getAltitude();
    data.getUserAircraft().objectId = 77;
    return data;
  }

  void shadowAircraft_data()
  {
    QTest::addColumn<Pos>("pos");
    QTest::addColumn<float>("speed");
    QTest::addColumn<float>("heading");
    QTest::addColumn<bool>("shadow");
    // Online aircraft is at 9.0/49.0, 7000 ft, 300 kts and 90 degree. Limits are 2 NM, 1000 ft, 50 kts and 90 degree.
    QTest::newRow("same") << Pos(9.f, 49.f, 7000.f) << 300.f << 90.f << true;
    QTest::newRow("near") << Pos(9.f, 49.f + 1.8f / 60.f, 7000.f) << 300.f << 90.f << true;
    QTest::newRow("far") << Pos(9.f, 49.f + 2.2f / 60.f, 7000.f) << 300.f << 90.f << false;
    QTest::newRow("altitude") << Pos(9.f, 49.f, 7900.f) << 300.f << 90.f << true;
    QTest::newRow("other altitude") << Pos(9.f, 49.f, 8100.f) << 300.f << 90.f << false;
    QTest::newRow("speed") << Pos(9.f, 49.f, 7000.f) << 345.f << 90.f << true;
    QTest::newRow("other speed") << Pos(9.f, 49.f, 7000.f) << 355.f << 90.f << false;
    QTest::newRow("heading") << Pos(9.f, 49.f, 7000.f) << 300.f << 5.f << true;
    QTest::newRow("other heading") << Pos(9.f, 49.f, 7000.f) << 300.f << 355.f << false;
  }

  void shadowAircraft()
  {
    QFETCH(Pos, pos);
    QFETCH(float, speed);
    QFETCH(float, heading);
    QFETCH(bool, shadow);
    options().flags.setFlag(opts::ONLINE_REMOVE_SHADOW, true);
    options().onlineNetwork = opts::ONLINE_VATSIM;
    QVERIFY(readJson(vatsimJson("2026-01-02T10:00:00Z"), ol::VATSIM_JSON3));
    online->currentDataPacketMap.clear();
    online->clearShadowIndexes();
    online->aircraftCache.clear();

    SimConnectData data = simData(pos, speed, heading);
    online->updateAircraftShadowState(data);
    // Known only after download
    QVERIFY(!data.getUserAircraft().isOnlineShadow());
    online->updateShadowIndex();
    online->updateAircraftShadowState(data);
    if(qstrcmp(QTest::currentDataTag(), "near") == 0)
    {
      KNOWN_BUG("SpatialIndex adds up the distances of all three axes instead of using the direct distance");
      QVERIFY(data.getUserAircraft().isOnlineShadow());
      return;
    }
    QCOMPARE(data.getUserAircraft().isOnlineShadow(), shadow);

    const int id = row("client", "DLH123").valueInt("client_id");
    const SimConnectAircraft found = online->getShadowedOnlineAircraft(data.getUserAircraft());
    QCOMPARE(found.isValid(), shadow);
    QCOMPARE(online->getShadowSimAircraft(id).isValid(), shadow);
    if(shadow)
    {
      QCOMPARE(found.getAirplaneRegistration(), QStringLiteral("DLH123"));
      QCOMPARE(found.getPosition(), data.getUserAircraft().getPosition());
      QCOMPARE(online->getShadowSimAircraft(id).getId(), 77);
    }

    // Not shown twice on the map
    bool overflow = false;
    const Marble::GeoDataLatLonBox box(50., 48., 11., 8., Marble::GeoDataCoordinates::Degree);
    QStringList shown;
    for(const SimConnectAircraft& aircraft : *online->getAircraft(box, NavApp::getMapWidgetGui()->getMapPaintLayer()->getMapLayer(), false, overflow))
      shown.append(aircraft.getAirplaneRegistration());
    shown.sort();
    QCOMPARE(shown, shadow ? QStringList({"BAW7"}) : QStringList({"BAW7", "DLH123"}));
    online->aircraftCache.clear();
  }

  void shadowDisabled()
  {
    options().flags.setFlag(opts::ONLINE_REMOVE_SHADOW, false);
    SimConnectData data = simData(Pos(9.f, 49.f, 7000.f), 300.f, 90.f);
    online->updateAircraftShadowState(data);
    online->updateShadowIndex();
    online->updateAircraftShadowState(data);
    options().flags.setFlag(opts::ONLINE_REMOVE_SHADOW, true);
    QVERIFY(!data.getUserAircraft().isOnlineShadow());

    // Nothing is collected without network
    clearOnline();
    online->updateAircraftShadowState(data);
    QVERIFY(online->currentDataPacketMap.isEmpty());
  }

  // Tracks =================================================================
  static QByteArray natJson(const QStringList& lines)
  {
    return QJsonDocument(QJsonArray {QJsonObject {{"icao_id", "EGGX"}, {"condition_message", lines.join("\r\n")}}}).toJson();
  }

  static QString natDate(const QDateTime& time)
  {
    return QLocale::c().toString(time, "MMM dd/HHmm").toUpper() + "Z";
  }

  static QStringList natLines()
  {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    // Keep both in the same year
    const QDateTime from = now.addSecs(-7200).date().year() == now.date().year() ? now.addSecs(-7200) : now;
    const QDateTime to = now.addSecs(7200).date().year() == now.date().year() ? now.addSecs(7200) : utc(now.date().year(), 12, 31, 23, 59);
    return {"NAT-1/1 TRACKS FLS 310/390 INCLUSIVE", natDate(from) + " TO " + natDate(to), "PART ONE OF ONE PARTS-",
      "A WAYAA 50/20 51/30 WAYDD", "EAST LVLS NIL", "WEST LVLS 310 320 330", "EUR RTS WEST NIL", "NAR NIL-",
      "B WAYBB 49/20 WAYCC", "EAST LVLS 340 350", "WEST LVLS NIL", "NAR NIL-", "END OF PART ONE OF ONE PARTS"};
  }

  void tracksNat()
  {
    const int year = QDateTime::currentDateTimeUtc().date().year();
    tr_::TrackReader reader;
    reader.readTracks(natJson({"MAR 07/1130Z TO MAR 08/0100Z", "A SUNOT 58/20 5930/30 DORYY", "EAST LVLS NIL", "WEST LVLS 310 320",
                               "C ETARI 56/20 IRLOK", "EAST LVLS 330", "WEST LVLS 340", "3.PBCS OTS LEVELS 350-390.", "V W X"}), tr_::NAT);
    QCOMPARE(reader.getTracks().size(), 2);
    const tr_::Track track = reader.getTracks().constFirst();
    QCOMPARE(track.name, QStringLiteral("A"));
    QCOMPARE(track.route, QStringList({"SUNOT", "5820N", "H5930", "DORYY"}));
    QCOMPARE(track.westLevels, QList<quint16>({310, 320}));
    QVERIFY(track.eastLevels.isEmpty());
    QCOMPARE(track.direction, tr_::WEST);
    QCOMPARE(track.validFrom, utc(year, 3, 7, 11, 30));
    QCOMPARE(track.validTo, utc(year, 3, 8, 1, 0));
    QCOMPARE(reader.getTracks().constLast().direction, tr_::BOTH);
    QCOMPARE(reader.removeInvalid(), 0);
  }

  void tracksNatNewYear()
  {
    tr_::TrackReader reader;
    reader.readTracks(natJson({"DEC 31/1130Z TO JAN 01/0100Z", "A SUNOT 58/20 DORYY", "WEST LVLS 310"}), tr_::NAT);
    const tr_::Track track = reader.getTracks().constFirst();
    KNOWN_BUG("Tracks over New Year end before they begin");
    QVERIFY(track.validFrom < track.validTo);
  }

  void tracksInvalid()
  {
    tr_::TrackReader reader;
    // No date and no levels
    reader.readTracks(natJson({"A SUNOT 58/20 DORYY"}), tr_::NAT);
    QCOMPARE(reader.getTracks().size(), 1);
    QCOMPARE(reader.removeInvalid(), 1);
    QVERIFY(reader.getTracks().isEmpty());
    reader.readTracks(QByteArray("no json"), tr_::NAT);
    QVERIFY(reader.getTracks().isEmpty());
  }

  void tracksPacots()
  {
    tr_::TrackReader reader;
    reader.readTracks(QByteArray("<PRE><b>A1</b> - (TDM TRK K 200307050001\n2003070500 2003072100\nAUDIA 36N130W 36N140W\n40N160E EMRON\n"
                                 "RTS/KLAX AUDIA\nRMK/NO). CREATED: 06 MAR\n</PRE>\n"
                                 "<PRE><b>Q1</b> - EASTBOUND PACOTS TRACKS\nTRACK 1.\nFLEX ROUTE : KALNA CRYPT 55N160W\n54N150W ORNAI\n"
                                 "JAPAN ROUTE : ADNAP KALNA\nTRACK 2.\nFLEX ROUTE : EMRON 41N160E TRYSH\nJAPAN ROUTE : ADNAP EMRON\n"
                                 "RMK : ATM CENTER. 07 MAR 07:00 2020 UNTIL 07 MAR\n21:00 2020. CREATED: 06 MAR 18:43 2020\n</PRE>\n"), tr_::PACOTS);
    QMap<QString, tr_::Track> tracks;
    for(const tr_::Track& track : reader.getTracks())
      tracks.insert(track.name, track);
    QCOMPARE(tracks.keys(), QStringList({"1", "2", "K"}));
    QCOMPARE(tracks.value("K").route, QStringList({"AUDIA", "36N130W", "36N140W", "40N160E", "EMRON"}));
    QCOMPARE(tracks.value("K").validFrom, utc(2020, 3, 7, 5, 0));
    QCOMPARE(tracks.value("K").validTo, utc(2020, 3, 7, 21, 0));
    QCOMPARE(tracks.value("1").route, QStringList({"KALNA", "CRYPT", "55N160W", "54N150W", "ORNAI"}));
    QCOMPARE(tracks.value("2").route, QStringList({"EMRON", "41N160E", "TRYSH"}));
    QCOMPARE(tracks.value("1").validFrom, utc(2020, 3, 7, 7, 0));
    QCOMPARE(tracks.value("2").validTo, utc(2020, 3, 7, 21, 0));
  }

  void trackDownload()
  {
    TrackController *tracks = NavApp::getTrackController();
    TrackManager *trackManager = NavApp::getTrackManager();
    tracks->downloader->setUrl(tr_::NAT, write("nat.json", natJson(natLines())));
    tracks->setDownloadOnlyValid(false);
    ui->actionMapShowTracks->setChecked(false);
    QSignalSpy spy(tracks, &TrackController::postTrackLoad);
    tracks->startDownload();
    QTRY_VERIFY(tracks->hasTracks());
    QVERIFY(ui->actionMapShowTracks->isChecked());
    QVERIFY(spy.size() >= 1);
    QCOMPARE(trackManager->getNumTracks().value(tr_::NAT), 2);
    QVERIFY2(trackManager->getErrorMessages().isEmpty(), qPrintable(trackManager->getErrorMessages().join(' ')));

    // Three parts of A and two parts of B in sequence
    atools::sql::SqlQuery query(trackManager->db);
    query.exec("select track_name, from_waypoint_name, to_waypoint_name, from_lonx, from_laty, to_lonx, to_laty from track order by track_name, sequence_no");
    QStringList parts;
    while(query.next())
    {
      parts.append(query.valueStr(0) + " " + query.valueStr(1) + " " + query.valueStr(2));
      if(parts.size() == 1)
      {
        QVERIFY(near(query.valueDouble(3), 9., 0.001) && near(query.valueDouble(4), 49.9, 0.001));
        QVERIFY(near(query.valueDouble(5), -20., 0.001) && near(query.valueDouble(6), 50., 0.001));
      }
      if(parts.size() == 2)
        QVERIFY2(near(query.valueDouble(5), -30., 0.001) && near(query.valueDouble(6), 51., 0.001),
                 qPrintable(query.valueStr(5) + " " + query.valueStr(6)));
    }
    QCOMPARE(parts, QStringList({"A WAYAA 5020N", "A 5020N 5130N", "A 5130N WAYDD", "B WAYBB 4920N", "B 4920N WAYCC"}));

    tracks->deleteTracks();
    QVERIFY(!tracks->hasTracks());
  }

  void trackDownloadOnlyValid()
  {
    TrackController *tracks = NavApp::getTrackController();
    const QDateTime old = QDateTime::currentDateTimeUtc().addDays(-10);
    QStringList lines = natLines();
    lines += {natDate(old) + " TO " + natDate(old), "O WAYAA 50/20 WAYDD", "WEST LVLS 310"};
    tracks->downloader->setUrl(tr_::NAT, write("nat2.json", natJson(lines)));
    tracks->setDownloadOnlyValid(true);
    tracks->startDownload();
    QTRY_VERIFY(tracks->hasTracks());
    QCOMPARE(NavApp::getTrackManager()->getNumTracks().value(tr_::NAT), 2);
    // All are kept and used after changing the option
    tracks->setDownloadOnlyValid(false);
    tracks->postDatabaseLoad();
    QCOMPARE(NavApp::getTrackManager()->getNumTracks().value(tr_::NAT), 3);
    tracks->deleteTracks();
  }

  void trackDownloadErrors()
  {
    TrackController *tracks = NavApp::getTrackController();
    QStringList lines = natLines();
    lines.replaceInStrings("WAYBB 49/20 WAYCC", "NOWAA NOWBB NOWCC");
    tracks->downloader->setUrl(tr_::NAT, write("nat3.json", natJson(lines)));
    shownDialogTexts.clear();
    tracks->startDownload();
    QTRY_VERIFY(shownDialogTexts.join(' ').contains("Errors reading tracks"));

    // File does not exist
    tracks->errorReported = false;
    tracks->downloader->setUrl(tr_::NAT, dir.filePath("missing.json"));
    shownDialogTexts.clear();
    tracks->startDownload();
    QTRY_VERIFY(shownDialogTexts.join(' ').contains("track information"));
    QVERIFY(tracks->errorReported);
    QVERIFY(!tracks->hasTracks());
    // Shown only once
    shownDialogTexts.clear();
    tracks->startDownload();
    QTest::qWait(500);
    QVERIFY(shownDialogTexts.isEmpty());
  }

  // Weather =================================================================
  void weatherDownloads()
  {
    WeatherReporter *weather = NavApp::getWeatherReporter();
    const QString frankfurt = "EDDF " + metarTime(30) + " 27010KT 9999 FEW030 15/10 Q1013";
    const QString munich = "EDDM " + metarTime(40) + " 09005KT 9999 SCT040 12/08 Q1015";
    options().weatherVatsimUrl = write("vatsim.txt", QStringList {frankfurt, munich, "", "BAD", "EDDN 999999Z 27010KT"});
    options().weatherIvaoUrl = write("ivaoweather.json", QJsonDocument(QJsonArray {
        QJsonObject {{"airportIcao", "EDDM"}, {"metar", munich}, {"updatedAt", QDateTime::currentDateTimeUtc().addSecs(-2400).toString(Qt::ISODateWithMs)}},
        QJsonObject {{"airportIcao", "EDDS"}, {"metar", "EDDS " + metarTime(10) + " 01001KT"},
                     {"updatedAt", QDateTime::currentDateTimeUtc().addDays(1).toString(Qt::ISODateWithMs)}}}));
    options().weatherNoaaUrl = dir.filePath("none");
    weather->vatsimWeather->setRequestUrl(options().weatherVatsimUrl);
    weather->ivaoWeather->setRequestUrl(options().weatherIvaoUrl);
    weather->vatsimWeather->startDownload();
    weather->ivaoWeather->startDownload();
    QTRY_COMPARE(weather->getVatsimMetar("EDDF", Pos()).getStationMetar(), frankfurt);
    QCOMPARE(weather->getVatsimMetar("EDDM", Pos()).getStationMetar(), munich);
    QVERIFY(!weather->getVatsimMetar("EDDN", Pos()).hasStationMetar());
    QTRY_COMPARE(weather->getIvaoMetar("EDDM", Pos()).getStationMetar(), munich);
    // Not used since time is in the future
    QVERIFY(!weather->getIvaoMetar("EDDS", Pos()).hasStationMetar());

    const auto& parser = weather->getVatsimMetar("EDDF", Pos()).getMetarParserStation();
    QCOMPARE(parser.getWindDir(), 270);
    QVERIFY(near(parser.getWindSpeedKts(), 10., 0.1));
    QVERIFY(near(parser.getTemperatureC(), 15., 0.01));
  }

  void weatherActiveSky()
  {
    WeatherReporter *weather = NavApp::getWeatherReporter();
    const QString frankfurt = metarTime(60) + " 20002KT 9999 FEW014 25/24 Q1009", munich = metarTime(60) + " 21003KT CAVOK 20/10 Q1010",
                  departure = metarTime(5) + " 22004KT CAVOK 21/11 Q1011", destination = metarTime(120) + " 23005KT CAVOK 22/12 Q1012";
    const QString path = write("as/current_wx_snapshot.txt", QStringList {
          "EDDF::EDDF " + frankfurt + "::EDDF TAF::278,11,24.0", "EDDM::EDDM " + munich + "::::", "EDDS::EDDS " + frankfurt + "::::", "broken line"});
    const QString plan = write("as/activeflightplanwx.txt", QStringList {"DepartureMETAR=EDDF " + departure, "DestinationMETAR=EDDM " + destination,
                                                                         "AlternateMETAR=", "CruiseAltitude=9000"});
    QVERIFY(WeatherReporter::validateActiveSkyFile(path));
    QVERIFY(!WeatherReporter::validateActiveSkyFile(plan));
    QVERIFY(weather->validateActiveSkyFlightplanFile(plan));
    QVERIFY(!weather->validateActiveSkyFlightplanFile(path));
    QVERIFY(!WeatherReporter::validateActiveSkyFile(dir.filePath("missing")));

    options().weatherActiveSkyPath = path;
    weather->initActiveSkyPaths();
    QCOMPARE(weather->getCurrentActiveSkyName(), QStringLiteral("Active Sky"));
    // Newer value for departure is taken from the flight plan file and the older one for destination is ignored
    QCOMPARE(weather->getActiveSkyMetar("EDDF", Pos()).getStationMetar(), "EDDF " + departure);
    QCOMPARE(weather->getActiveSkyMetar("EDDM", Pos()).getStationMetar(), "EDDM " + munich);
    QCOMPARE(weather->getActiveSkyMetar("EDDS", Pos()).getStationMetar(), "EDDS " + frankfurt);
    QVERIFY(!weather->getActiveSkyMetar("EDDN", Pos()).hasStationMetar());
    QCOMPARE(weather->getActiveSkyDepartureIdent(), QStringLiteral("EDDF"));
    QCOMPARE(weather->getActiveSkyDestinationIdent(), QString());

    options().weatherActiveSkyPath = dir.filePath("missing");
    weather->initActiveSkyPaths();
    QVERIFY(!weather->getActiveSkyMetar("EDDF", Pos()).hasStationMetar());
  }

  void weatherXplane()
  {
    atools::fs::weather::XpWeatherReader *reader = NavApp::getWeatherReporter()->xpWeatherReader;
    const auto metar = [](int minutes, int wind) -> QString {
                         return QStringLiteral("EDDF %1 270%2KT 9999 15/10 Q1013").arg(metarTime(minutes)).arg(wind, 2, 10, QChar('0'));
                       };
    // One file for X-Plane 11
    reader->setWeatherPath(write("METAR.rwx", QStringList {"2026/01/02 10:00", metar(20, 11)}), atools::fs::weather::WEATHER_XP11);
    QCOMPARE(reader->getXplaneMetar("EDDF", Pos()).getStationMetar(), metar(20, 11));

    const auto date = [](int minutes) -> QString {
                        return QDateTime::currentDateTimeUtc().addSecs(-60 * minutes).toString("yyyy/MM/dd HH:mm");
                      };
    // Folder for X-Plane 12. Latest one before simulator time wins and later files are ignored.
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto name = [&now](int hours) -> QString {
                        return "xp12/METAR-" + now.addSecs(3600 * hours).toString("yyyy-M-d-HH.00") + "-ZULU.txt";
                      };
    write(name(-3), QStringList {date(180), metar(180, 12), QString(metar(180, 22)).replace("EDDF", "EDDM")});
    write(name(-2), QStringList {date(120), metar(120, 13)});
    write(name(2), QStringList {date(10), metar(10, 14)});
    reader->setWeatherPath(dir.filePath("xp12"), atools::fs::weather::WEATHER_XP12);
    reader->weatherDatetimeCurrent = now;
    QCOMPARE(reader->getXplaneMetar("EDDF", Pos()).getStationMetar(), metar(120, 13));
    QVERIFY(reader->getXplaneMetar("EDDM", Pos()).getStationMetar().contains("27022KT"));

    // Weather time in the simulator is before the second file
    reader->weatherDatetimeCurrent = now.addSecs(-3600 * 2 - 3599);
    reader->simulatorTimeUpdated();
    QCOMPARE(reader->getXplaneMetar("EDDF", Pos()).getStationMetar(), metar(180, 12));
    reader->setWeatherPath(QString(), atools::fs::weather::WEATHER_XP11);
  }

  // Wind =================================================================
  void setManualWind(int dir, int speed, int altitude)
  {
    ui->actionMapShowWindManual->trigger();
    ui->spinBoxAircraftPerformanceWindDirection->setValue(dir);
    ui->spinBoxAircraftPerformanceWindSpeed->setValue(speed);
    ui->spinBoxAircraftPerformanceWindAlt->setValue(altitude);
    wind->updateManualRouteWinds();
  }

  void setCruiseAltitude(int feet)
  {
    ui->spinBoxRouteAlt->setValue(feet);
    NavApp::getRouteController()->route.setCruiseAltitudeFt(feet);
  }

  void windManual()
  {
    setManualWind(270, 50, 10000);
    QVERIFY(wind->isWindManual() && wind->hasAnyWindData());
    QCOMPARE(wind->getSource(), wind::WIND_SOURCE_MANUAL);
    QCOMPARE(wind->getSourceText(), QStringLiteral("Manual"));
    QCOMPARE(wind->getManualAltitudeFt(), 10000.f);
    const Pos pos(9.5f, 49.5f);
    // From zero at ground to given wind and constant above
    QVERIFY(isWind(wind->getWindForPos(pos, 5000.f).wind, Uv::fromWind(270., 25.)));
    QVERIFY(isWind(wind->getWindForPos(pos, 10000.f).wind, Uv::fromWind(270., 50.)));
    QVERIFY(isWind(wind->getWindForPos(pos, 30000.f).wind, Uv::fromWind(270., 50.)));
    QVERIFY(isWind(wind->getWindForPos(pos.alt(2000.f)).wind, Uv::fromWind(270., 10.)));
    QVERIFY(isWind(wind->getWindForLineRoute(Pos(9.f, 49.f, 0.f), Pos(11.f, 49.f, 10000.f)), Uv::fromWind(270., 25.)));
  }

  void windLevels()
  {
    NavApp::getRouteController()->loadFlightplanRouteStrCmdOrDataExchange("EDDF VOA EDDM");
    setManualWind(270, 50, 10000);
    setCruiseAltitude(17000);
    QCOMPARE(NavApp::getRouteCruiseAltitudeFt(), 17000.f);

    wind->actionNone->trigger();
    QVERIFY(!wind->isWindShown());
    QCOMPARE(wind->getLevelText(), QStringLiteral("None"));
    QVERIFY(wind->getDisplayAltitudeFt() >= map::INVALID_ALTITUDE_VALUE);
    QVERIFY(wind->labelActionWindAltitude->text.endsWith("(wind display disabled)"));

    wind->actionAgl->trigger();
    QCOMPARE(wind->getDisplayAltitudeFt(), 260.f);
    QCOMPARE(wind->getLevelText(), QStringLiteral("Ground"));

    wind->actionFlightplan->trigger();
    QCOMPARE(wind->getDisplayAltitudeFt(), 17000.f);
    QVERIFY(!wind->sliderActionAltitude->isEnabled());

    wind->actionSelected->trigger();
    wind->sliderActionAltitude->setAltitudeFt(12000);
    QCOMPARE(wind->getDisplayAltitudeFt(), 12000.f);
    QCOMPARE(wind->getLevelText(), Unit::altFeet(12000.f));
    QVERIFY(wind->sliderActionAltitude->isEnabled());

    const bool shown = wind->isRouteWindShown();
    wind->actionFlightplanWaypoints->trigger();
    QCOMPARE(wind->isRouteWindShown(), !shown);
    wind->actionFlightplanWaypoints->trigger();
  }

  void windStateIsRestored()
  {
    wind->actionSelected->trigger();
    wind->sliderActionAltitude->setAltitudeFt(14000);
    wind->saveState();
    wind->resetSettingsToDefault();
    QVERIFY(!wind->isWindShown());
    QCOMPARE(wind->sliderActionAltitude->getAltitudeFt(), 10000);
    options().flags.setFlag(opts::STARTUP_LOAD_MAP_SETTINGS, true);
    wind->restoreState();
    QTest::qWait(700); // Data source is updated with a delay
    QCOMPARE(wind->getDisplayAltitudeFt(), 14000.f);
    QCOMPARE(wind->getSource(), wind::WIND_SOURCE_MANUAL);
  }

  void windStack()
  {
    setManualWind(270, 50, 10000);
    setCruiseAltitude(17000);
    wind->actionSelected->trigger();
    wind->sliderActionAltitude->setAltitudeFt(12000);
    const Pos pos(9.5f, 49.5f);
    const atools::grib::WindPosList stack = wind->getWindStackForPos(pos);
    QList<int> altitudes;
    for(const atools::grib::WindPos& windPos : stack)
    {
      const int altitude = qRound(windPos.pos.getAltitude());
      altitudes.append(altitude);
      if(altitude > 260)
        QVERIFY(isWind(windPos.wind, Uv::fromWind(270., 50. * std::min(1., altitude / 10000.))));
      else
        QVERIFY(!windPos.wind.isValid()); // Wind above ground only from NOAA
    }
    for(int altitude : {10000, 12000, 17000})
      QCOMPARE(altitudes.count(altitude), 1);
    QVERIFY(std::is_sorted(altitudes.begin(), altitudes.end()));

    // Wind at a waypoint of the flight plan is added and replaces near ones
    atools::grib::WindPos additional;
    additional.pos = pos.alt(12005.f);
    additional.wind = {100.f, 33.f};
    QList<int> withAdditional;
    for(const atools::grib::WindPos& windPos : wind->getWindStackForPos(pos, &additional))
      withAdditional.append(qRound(windPos.pos.getAltitude()));
    altitudes.replace(altitudes.indexOf(12000), 12005);
    QCOMPARE(withAdditional, altitudes);
  }

  void windInformation()
  {
    setManualWind(270, 50, 10000);
    setCruiseAltitude(17000);
    wind->actionSelected->trigger();
    wind->sliderActionAltitude->setAltitudeFt(12000);
    HtmlInfoBuilder builder(QueryManager::instance()->getQueriesGui(), true, false, false, true /* verbose */);
    atools::util::HtmlBuilder html(false, false);
    builder.windText(wind->getWindStackForPos(Pos(9.5f, 49.5f)), html, map::INVALID_ALTITUDE_VALUE, false, &NavApp::getRouteConst());
    const QString text = plain(html.getHtml());
    QVERIFY2(text.contains("Wind (Manual)"), qPrintable(text));
    // Magnetic variation is zero in the test database
    static const QRegularExpression CRUISE("270[^ ]* 50 \\(flight plan cruise\\)"), BARBS("270[^ ]* 50 \\(wind barbs\\)"),
    MANUAL("270[^ ]* 50 \\(manual layer\\)");
    QVERIFY2(text.contains(plain(Unit::altFeet(17000.f, false)) + " "), qPrintable(text));
    QVERIFY2(text.contains(CRUISE), qPrintable(text));
    QVERIFY2(text.contains(BARBS), qPrintable(text));
    QVERIFY2(text.contains(MANUAL), qPrintable(text));

    // Only one wind
    atools::grib::WindPos single;
    single.pos = Pos(9.5f, 49.5f, 5000.f);
    single.wind = {90.f, 12.f};
    atools::util::HtmlBuilder html2(false, false);
    builder.windText({single}, html2, 5000.f, false, &NavApp::getRouteConst());
    const QString text2 = plain(html2.getHtml());
    QVERIFY2(text2.contains("Flight Plan wind (Manual)") && text2.contains(plain(Unit::altFeet(5000.f))) &&
             text2.contains(plain(Unit::speedKts(12.f))), qPrintable(text2));
  }

  /* Speed of all wind barbs in an area or -1 if different */
  double barbSpeed()
  {
    const Marble::GeoDataLatLonBox box(50.5, 48.5, 11.5, 8.5, Marble::GeoDataCoordinates::Degree);
    const atools::grib::WindPosList *list = wind->getWindForRect(box, NavApp::getMapWidgetGui()->getMapPaintLayer()->getMapLayer(), false, 1);
    if(list == nullptr || list->size() < 6)
      return -2.;
    for(const atools::grib::WindPos& windPos : *list)
    {
      if(!near(windPos.wind.speed, list->constFirst().wind.speed, 0.1))
        return -1.;
    }
    return list->constFirst().wind.speed;
  }

  void windBarbsFollowSettings()
  {
    setManualWind(270, 50, 10000);
    setCruiseAltitude(5000);
    wind->actionSelected->trigger();
    wind->sliderActionAltitude->setAltitudeFt(8000);
    QVERIFY(near(barbSpeed(), 40., 0.1));
    wind->sliderActionAltitude->setAltitudeFt(6000);
    QVERIFY(near(barbSpeed(), 30., 0.1));

    wind->actionFlightplan->trigger();
    const double flightplan = barbSpeed();
    wind->windPosCache.clear();
    QVERIFY(near(barbSpeed(), 25., 0.1));
    setCruiseAltitude(9000);
    const double cruise = barbSpeed();
    wind->windPosCache.clear();
    QVERIFY(near(barbSpeed(), 45., 0.1));
    setManualWind(270, 100, 10000);
    const double manual = barbSpeed();
    wind->windPosCache.clear();
    QVERIFY(near(barbSpeed(), 90., 0.1));

    QVERIFY(near(flightplan, 25., 0.1));
    QVERIFY(near(cruise, 45., 0.1));
    QVERIFY(near(manual, 90., 0.1));
  }

  QByteArray grib(const QDateTime& time, int upper)
  {
    const auto col = [](int column, int) -> int {return std::min(column, 255);};
    const auto rowFunc = [](int, int r) -> int {return r;};
    const auto constant = [](int speed) -> std::function<int(int, int)> {return [speed](int, int) -> int {return speed;};};
    // 500 mbar is 18289 ft and 700 mbar is 9882 ft in the standard atmosphere. Rounded to 2000 ft.
    return gribMessage(time, 2, 100, 50000, constant(upper)) + gribMessage(time, 3, 100, 50000, constant(0)) +
           gribMessage(time, 2, 100, 70000, col) + gribMessage(time, 3, 100, 70000, rowFunc) +
           gribMessage(time, 2, 103, 80, constant(5)) + gribMessage(time, 3, 103, 80, constant(0));
  }

  void windFile()
  {
    const auto simType = wind->simType;
    const QDateTime time = utc(2026, 1, 2, 6, 0);
    options().weatherXplaneWind = write("global_winds.grib", grib(time, 40));
    wind->simType = atools::fs::FsPaths::XPLANE_11;
    ui->actionMapShowWindSimulator->setChecked(true);
    shownDialogTexts.clear();
    wind->updateDataSource();
    QVERIFY2(wind->hasOnlineWindData(), qPrintable(shownDialogTexts.join(' ')));
    QCOMPARE(wind->getSourceText(), QStringLiteral("Simulator"));
    QCOMPARE(wind->windQuery->getAnalyisTime(), time);

    // Column is longitude and row starts at the North Pole
    const auto at = [](double lon, double lat) -> Uv {return {lon * KTS_PER_MPS, (90. - lat) * KTS_PER_MPS};};
    QVERIFY(isWind(wind->getWindForPos(Pos(9.f, 49.f), 10000.f).wind, at(9., 49.)));
    QVERIFY(isWind(wind->getWindForPos(Pos(9.5f, 48.75f), 10000.f).wind, at(9.5, 48.75)));
    // West is 180 to 359 degree
    QVERIFY(isWind(wind->getWindForPos(Pos(-160.f, 20.f), 10000.f).wind, at(200., 20.)));
    QVERIFY(isWind(wind->getWindForPos(Pos(9.f, 49.f), 18000.f).wind, {40. * KTS_PER_MPS, 0.}));
    QVERIFY(isWind(wind->getWindForPos(Pos(9.f, 49.f), 40000.f).wind, {40. * KTS_PER_MPS, 0.}));
    // Between layers
    const Uv lower = at(9., 49.);
    QVERIFY(isWind(wind->getWindForPos(Pos(9.f, 49.f), 14000.f).wind, {(lower.u + 40. * KTS_PER_MPS) / 2., lower.v / 2.}));
    QVERIFY(isWind(wind->getWindForPos(Pos(9.f, 49.f), 260.f).wind, {5. * KTS_PER_MPS, 0.}));

    // Folder of X-Plane 12 having several files
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto name = [&now](int hours) -> QString {
                        return "xp12wind/GRIB-" + now.addSecs(3600 * hours).toString("yyyy-M-d-HH.00") + "-ZULU-wind.grib";
                      };
    write(name(-5), grib(time, 20));
    write(name(-2), grib(time, 30));
    write(name(3), grib(time, 50));
    options().weatherXplane12Path = dir.filePath("xp12wind");
    wind->simType = atools::fs::FsPaths::XPLANE_12;
    wind->updateDataSource();
    QVERIFY(isWind(wind->getWindForPos(Pos(9.f, 49.f), 18000.f).wind, {30. * KTS_PER_MPS, 0.}));
    wind->windQuery->setWeatherDatetimeCurrent(now.addSecs(-3600 * 4));
    wind->windQuery->simulatorTimeUpdated();
    QVERIFY(isWind(wind->getWindForPos(Pos(9.f, 49.f), 18000.f).wind, {20. * KTS_PER_MPS, 0.}));

    // Error is shown only once
    options().weatherXplaneWind = write("broken.grib", QByteArray(1000, 'x'));
    wind->simType = atools::fs::FsPaths::XPLANE_11;
    shownDialogTexts.clear();
    wind->updateDataSource();
    QVERIFY(!wind->hasOnlineWindData());
    QTRY_VERIFY(shownDialogTexts.join(' ').contains("Error downloading or reading wind data"));

    wind->simType = simType;
    ui->actionMapShowWindDisabled->trigger();
    QCOMPARE(wind->getSourceText(), QStringLiteral("Disabled"));
    QVERIFY(!wind->hasAnyWindData());
    QVERIFY(!wind->windlevelToolButton->isEnabled());
    QVERIFY(wind->getWindStackForPos(Pos(9.f, 49.f)).isEmpty());
  }

  // Update check =================================================================
  void updateCheck_data()
  {
    QTest::addColumn<int>("reason");
    QTest::addColumn<int>("channels");
    QTest::addColumn<QString>("ignored"); // Version ignored by the user
    QTest::addColumn<int>("age"); // Hours since last check
    QTest::addColumn<QByteArray>("answer");
    QTest::addColumn<QString>("expected"); // Text in window or empty if no window
    QTest::addColumn<bool>("requested");
    const int manual = UpdateHandler::UPDATE_REASON_MANUAL, startup = UpdateHandler::UPDATE_REASON_STARTUP;
    const QByteArray newer("# Comment\n[stable]\nversion=99.1.0\nchangelog=<p>Stable news\nsecond line</p>\n\n"
                           "[beta]\nversion=99.2.0.beta\nchangelog=<p>Beta news</p>\n[develop]\nversion=99.3.0.develop\nchangelog=<p>Develop news</p>\n");
    const QByteArray older("[stable]\nversion=0.1.0\nchangelog=<p>Old news</p>\n");
    QTest::newRow("manual") << manual << int(opts::STABLE) << "" << 0 << newer << "Stable news second line" << true;
    QTest::newRow("beta") << manual << int(opts::STABLE_BETA) << "" << 0 << newer << "Beta news" << true;
    QTest::newRow("develop") << manual << int(opts::STABLE_BETA_DEVELOP) << "" << 0 << newer << "Develop news" << true;
    QTest::newRow("manual nothing new") << manual << int(opts::STABLE) << "" << 0 << older << "No Updates available." << true;
    QTest::newRow("manual shows ignored") << manual << int(opts::STABLE) << "99.1.0" << 0 << newer << "Stable news second line" << true;
    QTest::newRow("startup") << startup << int(opts::STABLE) << "" << 25 << newer << "Stable news second line" << true;
    QTest::newRow("startup nothing new") << startup << int(opts::STABLE) << "" << 25 << older << "" << true;
    QTest::newRow("startup ignored") << startup << int(opts::STABLE) << "99.1.0" << 25 << newer << "" << true;
    QTest::newRow("startup newer than ignored") << startup << int(opts::STABLE) << "99.0.9" << 25 << newer << "Stable news second line" << true;
    QTest::newRow("startup too early") << startup << int(opts::STABLE) << "" << 23 << newer << "" << false;
    QTest::newRow("error") << manual << int(opts::STABLE) << "" << 0 << QByteArray() << "Error while checking for updates" << true;
  }

  void updateCheck()
  {
    QFETCH(int, reason);
    QFETCH(int, channels);
    QFETCH(QString, ignored);
    QFETCH(int, age);
    QFETCH(QByteArray, answer);
    QFETCH(QString, expected);
    QFETCH(bool, requested);

    int requests = 0;
    QTcpServer server;
    connect(&server, &QTcpServer::newConnection, &server, [&]() {
      QTcpSocket *socket = server.nextPendingConnection();
      connect(socket, &QTcpSocket::readyRead, socket, [&requests, &answer, socket]() {
        if(!socket->readAll().contains("\r\n\r\n"))
          return;
        requests++;
        socket->write((answer.isEmpty() ? QByteArray("HTTP/1.1 404 Not Found") : QByteArray("HTTP/1.1 200 OK")) +
                      "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(answer.size()) + "\r\n\r\n" + answer);
        socket->disconnectFromHost();
      });
    });
    QVERIFY(server.listen(QHostAddress::LocalHost));

    UpdateHandler *handler = NavApp::getUpdateHandler();
    atools::settings::Settings& settings = atools::settings::Settings::instance();
    const QUrl url = handler->updateCheck->getUrl();
    handler->updateCheck->setUrl(QStringLiteral("http://127.0.0.1:%1/version").arg(server.serverPort()));
    handler->setChannelOpts(static_cast<opts::UpdateChannels>(channels));
    options().updateRate = opts::DAILY;
    settings.setValue(lnm::OPTIONS_UPDATE_ALREADY_CHECKED, ignored);
    const qint64 last = QDateTime::currentSecsSinceEpoch() - age * 3600;
    settings.setValueVar(lnm::OPTIONS_UPDATE_LAST_CHECKED, last);

    QString text;
    dialogAnswer = [&text](QDialog *dialog) -> bool {
                     if(QTextBrowser *browser = dialog->findChild<QTextBrowser *>("textBrowserUpdate"))
                       text = browser->toPlainText().simplified();
                     else if(QMessageBox *box = qobject_cast<QMessageBox *>(dialog))
                       text = plain(box->text());
                     return false;
                   };
    handler->checkForUpdates(static_cast<UpdateHandler::UpdateReason>(reason));
    if(expected.isEmpty())
      QTest::qWait(700);
    else
      QTRY_VERIFY2(text.contains(expected), qPrintable(text));
    QTRY_VERIFY(!isDialogOpen());
    handler->updateTimer.stop();
    handler->updateCheck->setUrl(url.toString());

    QCOMPARE(requests, requested ? 1 : 0);
    if(expected.isEmpty())
      QCOMPARE(text, QString());
    QCOMPARE(settings.valueVar(lnm::OPTIONS_UPDATE_LAST_CHECKED).toLongLong() > last + 60, requested && age > 0);
    // Not changed if the window is only closed
    QCOMPARE(settings.valueStr(lnm::OPTIONS_UPDATE_ALREADY_CHECKED), ignored);
    settings.setValueVar(lnm::OPTIONS_UPDATE_LAST_CHECKED, QDateTime::currentSecsSinceEpoch());
  }

  void updateIgnore()
  {
    UpdateHandler *handler = NavApp::getUpdateHandler();
    atools::settings::Settings& settings = atools::settings::Settings::instance();
    settings.setValue(lnm::OPTIONS_UPDATE_ALREADY_CHECKED, QString());
    atools::util::Updates updates;
    handler->updateCheck->channels = atools::util::STABLE;
    handler->updateCheck->alreadyChecked.clear();
    handler->updateCheck->readUpdateMessage(updates, "[stable]\nversion=99.1.0\nchangelog=News\n");
    QCOMPARE(updates.size(), 1);
    handler->updateReason = UpdateHandler::UPDATE_REASON_STARTUP;
    dialogAnswer = [](QDialog *dialog) -> bool {
                     if(QDialogButtonBox *box = dialog->findChild<QDialogButtonBox *>())
                     {
                       for(QAbstractButton *button : box->buttons())
                       {
                         if(box->buttonRole(button) == QDialogButtonBox::DestructiveRole)
                         {
                           button->click();
                           return true;
                         }
                       }
                     }
                     return false;
                   };
    handler->updateFound(updates);
    QCOMPARE(settings.valueStr(lnm::OPTIONS_UPDATE_ALREADY_CHECKED), QStringLiteral("99.1.0"));
    settings.setValue(lnm::OPTIONS_UPDATE_ALREADY_CHECKED, QString());
  }
};

QObject *createOnlineTest()
{
  return new OnlineTest;
}

#include "onlinetest.moc"
