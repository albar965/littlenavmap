#include "basetest.h"
#include "atools.h"
#include "geo/calculations.h"
#include "fs/weather/metar.h"
#include "fs/weather/metarparser.h"
#include "fs/weather/metarindex.h"
#include "fs/weather/xpweatherreader.h"
#include "fs/weather/weathertypes.h"
#include <QTextStream>
using namespace atools::fs::weather;
using namespace atools::geo;
#define S(x) QStringLiteral(x)

// Stations around 0/50
static Pos coords(const QByteArray& ident, void *)
{
  if(ident == "AAAA") return Pos(8.f, 50.f);
  if(ident == "BBBB") return Pos(10.f, 50.f);
  if(ident == "FARR") return Pos(100.f, -50.f);
  if(ident == "MIDD") return Pos(9.f, 50.f);
  return Pos();
}
static QString stamp(int minusMinutes) { return QLocale::c().toString(QDateTime::currentDateTimeUtc().addSecs(-60 * minusMinutes), S("ddHHmm")) + S("Z"); }
static QString date(int minusMinutes) { return QLocale::c().toString(QDateTime::currentDateTimeUtc().addSecs(-60 * minusMinutes), S("yyyy/MM/dd HH:mm")); }

class WeatherTest : public QObject
{
  Q_OBJECT
private slots:
  void initTestCase() { initTranslateableTexts(); }

  void parser()
  {
    MetarParser p(S("EDDF ") + stamp(10) + S(" 24015G25KT 210V270 4000 +TSRA BKN012CB OVC030 M02/M05 Q0998"));
    p.parse();
    QVERIFY2(p.isParsed() && !p.hasErrors(), qPrintable(p.getErrors().join(' ')));
    QCOMPARE(p.getId(), S("EDDF")); QCOMPARE(p.getWindDir(), 240); NEAR(p.getWindSpeedKts(), 15., 0.01); NEAR(p.getGustSpeedKts(), 25., 0.01);
    QCOMPARE(p.getWindRangeFrom(), 210); QCOMPARE(p.getWindRangeTo(), 270); NEAR(p.getMinVisibility().getVisibilityMeter(), 4000., 1.);
    QCOMPARE(p.getRain(), 3); QCOMPARE(p.getClouds().size(), 2); NEAR(p.getClouds().at(0).getAltitudeMeter(), 1200 * 0.3048, 0.1);
    NEAR(p.getTemperatureC(), -2., 0.01); NEAR(p.getDewpointDegC(), -5., 0.01); NEAR(p.getPressureMbar(), 998., 0.01);
    QCOMPARE(int(p.getFlightRules()), int(MetarParser::IFR));

    // Units
    struct { const char *w; double kts; } winds[] = {{"24010MPS", 10 * 3600. / 1852.}, {"24036KMH", 36 / 1.852}, {"240120KT", 120.}};
    for(const auto& w : winds) { MetarParser q(S("EDDF ") + stamp(10) + ' ' + QString::fromLatin1(w.w) + S(" 9999 FEW010 10/05 Q1013")); q.parse(); QVERIFY(q.isParsed()); NEAR(q.getWindSpeedKts(), w.kts, 0.02); }
    { MetarParser q(S("KSFO ") + stamp(10) + S(" 24010KT 1 1/2SM OVC004 10/05 A2992")); q.parse(); NEAR(q.getMinVisibility().getVisibilityMeter(), 1.5 * 1609.344, 1.); NEAR(q.getPressureMbar(), 1013.2, 0.1); QCOMPARE(int(q.getFlightRules()), int(MetarParser::LIFR)); }
    { MetarParser q(S("EDDF ") + stamp(10) + S(" 24010KT 9999 +GR FEW010 10/05 Q1013")); q.parse(); NEAR(q.getTemperatureC(), 10., 0.01); KNOWN_BUG("Parser looks for HA instead of GR - getHail() is always 0"); QCOMPARE(q.getHail(), 3); }
    for(const char *w : {"///05KT", "240//KT", "VRB//KT"})
    {
      MetarParser q(S("EDDF ") + stamp(10) + ' ' + QString::fromLatin1(w) + S(" 9999 FEW010 10/05 Q1013")); q.parse();
      KNOWN_BUG("scanWind() compares start of wind group instead of speed part for missing values");
      QVERIFY2(q.isParsed() && std::abs(q.getPressureMbar() - 1013.f) < 0.1f && (w[4] == '/' || std::abs(q.getWindSpeedKts() - 5.f) < 0.1f), w);
    }
  }

  void fsx_data()
  {
    QTest::addColumn<QString>("ext"); QTest::addColumn<QString>("weather"); QTest::addColumn<bool>("known");
    QTest::newRow("none") << S("&ST001FNMN000N") << S("") << false;
    QTest::newRow("rain") << S("&ST001FNMR000N") << S("RA") << false;
    QTest::newRow("light") << S("&ST001FNLR000N") << S("-RA") << false;
    QTest::newRow("heavy snow") << S("&ST001FNHS000N") << S("+SN") << false;
    QTest::newRow("above ground") << S("&ST001FNHS010N") << S("") << false;
    QTest::newRow("freezing rain") << S("&ST001FNMF000N") << S("FZRA") << true;
    QTest::newRow("hail") << S("&ST001FNHH000N") << S("+GR") << true;
  }
  void fsx()
  {
    QFETCH(QString, ext); QFETCH(QString, weather); QFETCH(bool, known);
    Metar m(S("KXYZ"), Pos(1.f, 1.f), QDateTime(QDate(2026, 5, 7), QTime(8, 9), QTimeZone::UTC), S("????&A1 000000Z 24705G06KT&D975NG 13520KT&A1528NG 9999 2ST025") + ext + S(" 1CI312 13/-2 07/05&A1528 Q1009 @@@ 50 7"));
    m.cleanFsxP3dAll(); m.parseAll(false);
    const MetarParser& p = m.getStation();
    if(!known)
      QCOMPARE(p.getMetarString(), (S("KXYZ 070809Z 24705G06KT 9999 ") + weather + S(" FEW025 FEW312 13/M02 Q1009")).simplified());
    if(known) QEXPECT_FAIL("", "cleanMetar() writes RAFZ/FR instead of FZRA/GR - clouds, temperature and pressure are lost", Abort);
    QVERIFY2(p.isParsed() && p.getClouds().size() == 2 && std::abs(p.getTemperatureC() - 13.f) < 0.1f && std::abs(p.getPressureMbar() - 1009.f) < 0.1f, qPrintable(p.getMetarString()));
  }

  void index()
  {
    const QString a = S("AAAA %1 27010G30KT 9999 OVC100 10/06 Q1010"), b = S("BBBB %1 27020G40KT 9999 OVC100 20/08 Q1020"), f = S("FARR %1 09050KT 9999 OVC001 M20/M30 Q0900");
    for(MetarFormat format : {NOAA, XPLANE, FLAT, JSON})
    {
      QString text; int old = 100;
      const QStringList all({a.arg(stamp(20)), b.arg(stamp(20)), f.arg(stamp(20)), QString(a).replace(S("10/06"), S("15/06")).arg(stamp(old))});
      if(format == FLAT) text = all.join('\n');
      else if(format == JSON)
      {
        QStringList l; int i = 0;
        for(const QString& s : all) l.append(QStringLiteral("{\"airportIcao\":\"%1\",\"metar\":\"%2\",\"updatedAt\":\"%3\"}").arg(s.left(4), s, QDateTime::currentDateTimeUtc().addSecs(-60 * (i++ == 3 ? old : 20)).toString(Qt::ISODateWithMs)));
        text = '[' + l.join(',') + ']';
      }
      else { int i = 0; for(const QString& s : all) text += date(i++ == 3 ? old : 20) + '\n' + s + S("\n\n"); text += date(-600) + S("\nMIDD 010101Z 27010KT 9999 OVC100 10/06 Q1010\n"); }
      MetarIndex x(format); x.setFetchAirportCoords(coords, nullptr);
      QTextStream t(&text);
      QCOMPARE(x.read(t, S("f"), false), 4); QCOMPARE(x.numStationMetars(), 3);
      const Metar& m = x.getMetar(S("AAAA"), Pos());
      QVERIFY(m.hasStationMetar()); NEAR(m.getStation().getTemperatureC(), 10., 0.01); // Newer one is used
      const Metar c = x.getMetar(S("MIDD"), Pos());
      QVERIFY(!c.hasStationMetar()); QCOMPARE(c.getInterpolatedIdents().size(), 2); // Far one ignored
      // Center: equal weights
      const MetarParser& p = c.getInterpolated();
      QVERIFY2(p.isParsed(), qPrintable(p.getMetarString()));
      NEAR(p.getTemperatureC(), 15., 0.6); NEAR(p.getDewpointDegC(), 7., 0.6); NEAR(p.getPressureMbar(), 1015., 0.6); NEAR(p.getWindSpeedKts(), 15., 0.6); NEAR(p.getWindDir(), 270, 1);
      QCOMPARE(c.getNearest().isParsed(), true);
      // Near A
      const Metar n = x.getMetar(QString(), Pos(8.2f, 50.f));
      NEAR(n.getInterpolated().getTemperatureC(), 11., 0.6); QCOMPARE(n.getNearestIdent(), S("AAAA"));
      QVERIFY(!x.getMetar(S("NONE"), Pos()).hasAnyMetar());
      if(format == NOAA) { KNOWN_BUG("Interpolated gusts are calculated but missing in buildMetarString() and therefore always lost"); NEAR(p.getGustSpeedKts(), 35., 0.6); }
    }
  }

  void clearSky()
  {
    QString text = S("AAAA %1 27010KT 9999 CLR 10/06 Q1010\nBBBB %1 27020KT 9999 SKC 20/08 Q1020\n").arg(stamp(20));
    MetarIndex x(FLAT); x.setFetchAirportCoords(coords, nullptr); QTextStream t(&text); x.read(t, S("f"), false);
    const MetarParser p = x.getMetar(S("MIDD"), Pos()).getInterpolated();
    qInfo() << "clear" << p.getMetarString() << p.getUnusedData();
    QVERIFY(p.isParsed()); NEAR(p.getTemperatureC(), 15., 0.6); NEAR(p.getPressureMbar(), 1015., 0.6);
  }

  void xplane()
  {
    QString pad; for(int i = 0; i < 30; i++) pad += QStringLiteral("Q%1ZZ %2 27010KT 9999 OVC100 10/06 Q1010\n").arg(QChar('A' + i % 26)).arg(stamp(200));
    auto file = [&](int temp, int min) { return (date(min) + '\n' + pad + S("AAAA ") + stamp(min) + S(" 27010KT 9999 OVC100 ") + QString::number(temp) + S("/06 Q1010\n")).toLatin1(); };
    const QString f11 = resFile(S("w/METAR.rwx"), file(11, 60));
    XpWeatherReader r(nullptr, false); r.setFetchAirportCoords(coords, nullptr);
    QVERIFY(!r.needsLoading()); r.setWeatherPath(f11, WEATHER_XP11); QVERIFY(r.needsLoading());
    QSignalSpy spy(&r, &XpWeatherReader::weatherUpdated);
    NEAR(r.getXplaneMetar(S("AAAA"), Pos()).getStation().getTemperatureC(), 11., 0.01); QVERIFY(!r.needsLoading()); QCOMPARE(spy.count(), 1);
    resFile(S("w/METAR.rwx"), file(12, 30) + "\n");
    QVERIFY(spy.wait(20000));
    NEAR(r.getXplaneMetar(S("AAAA"), Pos()).getStation().getTemperatureC(), 12., 0.01);

    // Folder of X-Plane 12. Files of three hours, one is in the future compared with simulator time
    QDir(resDir() + S("/w12")).removeRecursively();
    QDateTime now = QDateTime::currentDateTimeUtc();
    auto name = [&](int h) { QDateTime d = now.addSecs(-3600 * h); return QStringLiteral("w12/METAR-%1-%2-%3-%4.00-ZULU.txt").arg(d.date().year()).arg(d.date().month()).arg(d.date().day()).arg(d.time().hour(), 2, 10, QChar('0')); };
    resFile(name(5), file(25, 5 * 60)); resFile(name(6), file(26, 6 * 60)); resFile(name(2), file(22, 2 * 60));
    XpWeatherReader x(nullptr, false); x.setFetchAirportCoords(coords, nullptr);
    x.setWeatherPath(resDir() + S("/w12"), WEATHER_XP12);
    x.setWeatherDatetimeCurrent(now.addSecs(-4 * 3600));
    NEAR(x.getXplaneMetar(S("AAAA"), Pos()).getStation().getTemperatureC(), 25., 0.01);
    x.setWeatherDatetimeCurrent(now); x.simulatorTimeUpdated();
    NEAR(x.getXplaneMetar(S("AAAA"), Pos()).getStation().getTemperatureC(), 22., 0.01);
    x.setWeatherDatetimeCurrent(now.addSecs(-9 * 3600)); x.simulatorTimeUpdated();
    NEAR(x.getXplaneMetar(S("AAAA"), Pos()).getStation().getTemperatureC(), 26., 0.01);
    QVERIFY(x.getXplaneMetar(S("MIDD"), Pos()).getInterpolated().isParsed() || x.getXplaneMetar(S("MIDD"), Pos()).getNearest().isParsed());
  }
};
REGISTER_TEST(WeatherTest)
#include "weathertest.moc"
