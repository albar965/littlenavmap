// fs/util: coordinates in all formats, runway names, speed and altitude, names
#include "basetest.h"
#include "geo/pos.h"
#include "geo/linestring.h"
#include "geo/calculations.h"
#include "fs/util/coordinates.h"
#include "fs/util/fsutil.h"
#include "fs/util/morsecode.h"
#include "fs/util/tacanfrequencies.h"
#include <QRandomGenerator>
using namespace atools::geo;
using namespace atools::fs::util;
#define S(x) QStringLiteral(x)

class FsUtilTest : public QObject
{
  Q_OBJECT
private slots:
  void parseFormats()
  {
    struct { QString str; double lon, lat; } data[] = {
      {S("N48194W123096"), -(123. + 9.6 / 60.), 48. + 19.4 / 60.},
      {S("S01000E001300"), 1.5, -(1. + 0. / 60.)},
      {S("46N078W"), -78., 46.}, {S("34S150E"), 150., -34.},
      {S("4510N06810W"), -(68. + 10. / 60.), 45. + 10. / 60.},
      {S("481200N0112842E"), 11. + 28. / 60. + 42. / 3600., 48.2},
      {S("N6400 W07000"), -70., 64.}, {S("N6430/E07015"), 70.25, 64.5}, {S("6430N/07015W"), -70.25, 64.5},
      {S("5730N"), -30., 57.}, {S("5730E"), 30., 57.}, {S("5730W"), -30., -57.}, {S("5730S"), 30., -57.},
      {S("57N30"), -130., 57.}, {S("57E30"), 130., 57.}, {S("57W30"), -130., -57.}, {S("57S30"), 130., -57.}};
    for(const auto& d : data)
    {
      Pos p = fromAnyWaypointFormat(d.str);
      QVERIFY2(p.isValid(), qPrintable(d.str));
      QVERIFY2(std::abs(p.getLonX() - d.lon) < 2e-5 && std::abs(p.getLatY() - d.lat) < 2e-5, qPrintable(d.str + ' ' + p.toString()));
      QVERIFY(fromAnyWaypointFormat(d.str.toLower()).almostEqual(p));
    }
    for(const QString& s : {S(""), S("ABCDE"), S("9930N"), S("99N078W"), S("46N199W"), S("N99194W123096"), S("4510X06810W")})
      QVERIFY2(!fromAnyWaypointFormat(s).isValid(), qPrintable(s));

    // OpenAir
    Pos o = fromOpenAirFormat(S("39:06:36 N 119:46:12 W"));
    NEAR(o.getLatY(), 39.11, 1e-4); NEAR(o.getLonX(), -119.77, 1e-4);
    o = fromOpenAirFormat(S("39:06.6 S 119:46.2 E"));
    NEAR(o.getLatY(), -39.11, 1e-4); NEAR(o.getLonX(), 119.77, 1e-4);
    QVERIFY(fromOpenAirFormat(S("39:06:36 n 119:46:12 w")).isValid());
    KNOWN_BUG("fromOpenAirFormat() lower case is not recognized in the format with decimal minutes");
    QVERIFY(fromOpenAirFormat(S("39:06.6 s 119:46.2 e")).isValid());
  }

  void anyFormat()
  {
    struct { QString str; double lon, lat; } data[] = {
      {S("49.4449 -9.2015"), -9.2015, 49.4449},
      {QString::fromUtf8("N 52° 33' 37.12\" E 13° 17' 15.65\""), 13. + 17. / 60. + 15.65 / 3600., 52. + 33. / 60. + 37.12 / 3600.},
      {QString::fromUtf8("49° 26' 41\" N 9° 12' 5\" E"), 9. + 12. / 60. + 5. / 3600., 49. + 26. / 60. + 41. / 3600.},
      {QString::fromUtf8("49° 26,69' N 9° 12,08' E"), 9. + 12.08 / 60., 49. + 26.69 / 60.},
      {QString::fromUtf8("49° 26.69' S 9° 12.08' W"), -(9. + 12.08 / 60.), -(49. + 26.69 / 60.)},
      {S("N49.4449 W9.2015"), -9.2015, 49.4449},
      {S("N54* 16.82' W008* 35.95'"), -(8. + 35.95 / 60.), 54. + 16.82 / 60.}};
    for(const auto& d : data)
    {
      bool hemi = false;
      Pos p = fromAnyFormat(d.str, &hemi);
      QVERIFY2(p.isValid(), qPrintable(d.str));
      QVERIFY2(std::abs(p.getLonX() - d.lon) < 3e-5 && std::abs(p.getLatY() - d.lat) < 3e-5, qPrintable(d.str + ' ' + p.toString()));
    }
    QVERIFY(!fromAnyFormat(S("nonsense"), nullptr).isValid());
  }

  void writeFormats()
  {
    // Write, check that minutes and seconds are below 60 and read back
    QRandomGenerator r(9);
    int bad[3] = {0, 0, 0}, far[3] = {0, 0, 0}, num = 20000;
    QString ex[3];
    for(int i = 0; i < num; i++)
    {
      Pos p(float(r.bounded(359.) - 179.5), float(r.bounded(178.) - 89.));
      QString s[3] = {toGfpFormat(p), toDegMinFormat(p), toDegMinSecFormat(p)};
      // N48194W123096, 4510N06810W, 481200N0112842E
      bool over[3] = {s[0].mid(3, 3).toInt() >= 600 || s[0].mid(10, 3).toInt() >= 600, s[1].mid(2, 2).toInt() >= 60 || s[1].mid(8, 2).toInt() >= 60,
                      s[2].mid(4, 2).toInt() >= 60 || s[2].mid(12, 2).toInt() >= 60};
      double tol[3] = {0.0501 / 60. + 3e-5, 0.501 / 60. + 3e-5, 0.501 / 3600. + 3e-5};
      for(int j = 0; j < 3; j++)
      {
        Pos b = fromAnyWaypointFormat(s[j]);
        if(!b.isValid() || std::abs(b.getLatY() - p.getLatY()) > tol[j] || std::abs(b.getLonX() - p.getLonX()) > tol[j])
        {
          far[j]++;
          if(far[j] < 4) qInfo() << p << s[j] << b;
        }
        if(over[j]) { bad[j]++; ex[j] = p.toString() + ' ' + s[j]; }
      }
    }
    for(int j = 0; j < 3; j++)
    {
      qInfo() << "format" << j << "minutes or seconds of 60:" << bad[j] << "of" << num << ex[j] << "read back differs" << far[j];
      QCOMPARE(far[j], 0);
      KNOWN_BUG("Rounding gives 60 minutes or seconds without carry");
      QCOMPARE(bad[j], 0);
    }
    KNOWN_BUG("Rounding gives 60 minutes without carry");
    QCOMPARE(toDegMinFormat(Pos(10.f, 48.995f)), S("4900N01000E"));
    QCOMPARE(toDegMinFormat(Pos(-68.1667f, 45.1667f)), S("4510N06810W"));
    QCOMPARE(toDegMinFormat(Pos()), QString());
  }

  void runways()
  {
    QCOMPARE(normalizeRunway(S("RW9L")), S("09L"));
    QCOMPARE(normalizeRunway(S("9")), S("09"));
    QCOMPARE(normalizeRunway(S("36T")), S("36"));
    int num; QString des; bool t;
    QVERIFY(runwayNameSplitNum(S("RW09LT"), &num, &des, &t));
    QCOMPARE(num, 9); QCOMPARE(des, S("L")); QVERIFY(t);
    QVERIFY(!runwayNameValid(S("ABC")));
    QCOMPARE(runwayNameVariants(S("36L")), QStringList({S("36L"), S("01L"), S("35L")}));
    QCOMPARE(runwayNameVariants(S("01")), QStringList({S("01"), S("02"), S("36")}));
    KNOWN_BUG("runwayNameVariants() removes RW and T from the first entry");
    QCOMPARE(runwayNameVariants(S("RW09")), QStringList({S("RW09"), S("RW10"), S("RW08")}));
    QCOMPARE(arincNameNameVariants(S("I19-Y")), QStringList({S("I19-Y"), S("I20-Y"), S("I18-Y")}));
    QCOMPARE(runwayBestFit(S("RW9"), {S("09"), S("27")}), S("RW9"));
    QCOMPARE(runwayBestFit(S("10"), {S("09"), S("27")}), S("09"));
    QCOMPARE(runwayBestFitFromList(S("RW10L"), {S("9L"), S("27R")}), S("9L"));
    QCOMPARE(runwayBestFitFromList(S("RW15L"), {S("9L"), S("27R")}), QString());
    QVERIFY(runwayEqual(S("RW09"), S("9"), false));
    QVERIFY(runwayEqual(S("36"), S("01"), true));
    QVERIFY(runwayEqual(S("01"), S("36"), true));
    QVERIFY(!runwayEqual(S("01L"), S("36R"), true));
    QVERIFY(runwayContains({S("09"), S("27")}, S("RW27"), false));
    QStringList l({S("27R"), S("09"), S("27L"), S("27C")});
    std::sort(l.begin(), l.end(), compareRunwayNumber);
    QCOMPARE(l, QStringList({S("09"), S("27L"), S("27C"), S("27R")}));
    QVERIFY(hasSidStarAllRunways(S("ALL")));
    QVERIFY(hasSidStarParallelRunways(S("RW12B")));
    QStringList rws;
    sidStarMultiRunways({S("12L"), S("12R"), S("30L")}, S("RW12B"), &rws);
    QCOMPARE(rws, QStringList({S("12L"), S("12R")}));
    rws.clear();
    QVERIFY(hasSidStarParallelRunways(S("12B")));
    sidStarMultiRunways({S("12L"), S("12R"), S("30L")}, S("12B"), &rws);
    KNOWN_BUG("sidStarMultiRunways() does not work for names without RW although hasSidStarParallelRunways() accepts them");
    QCOMPARE(rws, QStringList({S("12L"), S("12R")}));
    rws.clear();
    sidStarMultiRunways({S("12L"), S("30L")}, S("ALL"), &rws);
    QCOMPARE(rws.size(), 2);
    QCOMPARE(runwayDesignatorLong(S("L")), S("LEFT"));
    QCOMPARE(runwayNamePrefixZero(S("9R")), S("09R"));
  }

  void speedAltitude()
  {
    float spd, alt; bool so, ao;
    QVERIFY(extractSpeedAndAltitude(S("N0490F360"), spd, alt, &so, &ao));
    NEAR(spd, 490., 0.1); NEAR(alt, 36000., 0.1);
    QVERIFY(extractSpeedAndAltitude(S("K0800S1260"), spd, alt));
    NEAR(spd, 800. / 1.852, 0.3); NEAR(alt, 12600. / 0.3048, 1.);
    QVERIFY(extractSpeedAndAltitude(S("N0110A100"), spd, alt));
    NEAR(alt, 10000., 0.1);
    QVERIFY(extractSpeedAndAltitude(S("M082M0890"), spd, alt));
    NEAR(alt, 8900. / 0.3048, 1.);
    NEAR(spd, 0.82 * 38.97 * std::sqrt(288.15 - 0.00198 * alt), 2.);
    QVERIFY(speedAndAltitudeMatch(S("N0490F360")));
    QVERIFY(!extractSpeedAndAltitude(S("XYZ"), spd, alt));
    QCOMPARE(createSpeedAndAltitude(490.f, 36000.f, false, false), S("N0490F360"));
    QCOMPARE(createSpeedAndAltitude(110.f, 9500.f, false, false), S("N0110A095"));
    QCOMPARE(createSpeedAndAltitude(490.f, 36000.f, true, true), S("K0907S1097"));
    QCOMPARE(createSpeedAndAltitude(100.f, 3000.f, false, true), S("N0100M0091"));
    // Altitude below 18000 ft like in the branch for feet
    KNOWN_BUG("createSpeedAndAltitude() compares feet with meter - flight level S used from 5486 ft instead of 18000 ft");
    QCOMPARE(createSpeedAndAltitude(100.f, 10000.f, false, true), S("N0100M0305"));
    for(int fl = 10; fl < 450; fl += 5)
      for(int metric = 0; metric < 2; metric++)
      {
        QVERIFY(extractSpeedAndAltitude(createSpeedAndAltitude(250.f, fl * 100.f, metric, metric), spd, alt));
        NEAR(spd, 250., 0.5); NEAR(alt, fl * 100., 17.);
      }
  }

  void names()
  {
    for(const QString& n : {S("Ramstein AFB"), S("Nellis Air Force Base"), S("Base Aerea Militar Norte")})
      QVERIFY2(isNameMilitary(n), qPrintable(n));
    QVERIFY(!isNameMilitary(S("Frankfurt Main")));
    KNOWN_BUG("Missing commas in list CONTAINS_MIL - MILITAR, MILITAIRE and FORCA AEREA are never found");
    QVERIFY(isNameMilitary(S("Aerodromo Militar de Tancos")));
    KNOWN_BUG("Missing commas in list CONTAINS_MIL");
    QVERIFY(isNameMilitary(S("Aerodrome Militaire")));
    QVERIFY(isNameClosed(S("Somewhere [X] CLSD")));
    QVERIFY(!isNameClosed(S("Somewhere")));
    QCOMPARE(capNavString(S("SHANWICK FIR")), S("Shanwick FIR"));
    KNOWN_BUG("Missing comma between TSRA and OCA");
    QCOMPARE(capNavString(S("SHANWICK OCA")), S("Shanwick OCA"));
    QVERIFY(isValidIdent(S("ABC12")));
    QVERIFY(!isValidIdent(S("ABC123")));
    QVERIFY(!isValidIdent(S("abc")));
    QVERIFY(isValidRegion(S("ED")));
    QVERIFY(!isValidRegion(S("EDD")));
    QCOMPARE(adjustRegion(S("e")), S("ZZ"));
    QCOMPARE(adjustRegion(S("ed")), S("ED"));
    QCOMPARE(adjustIdent(S("a-b c d e f")), S("ABCDE"));
    QCOMPARE(calculateAirportRating(false, true, false, 1, 1, 1), 4);
    QCOMPARE(calculateAirportRating(true, true, false, 1, 1, 1), 5);
    QCOMPARE(calculateAirportRating(false, true, true, 0, 0, 1), 0);
    QCOMPARE(calculateAirportRatingXp(false, true, true, 1, 1, 1), 5);
    QCOMPARE(aircraftTypeForCode(S("P8")), S("Boeing P-8 Poseidon"));
  }

  void codes()
  {
    QCOMPARE(decodeTransponderCode(1200), qint16(01200));
    QCOMPARE(decodeTransponderCode(7777), qint16(07777));
    QCOMPARE(decodeTransponderCode(1280), qint16(-1));
    NEAR(roundComFrequency(120425000), 120.425, 1e-4);
    NEAR(roundComFrequency(118775), 118.775, 1e-4);
    // V (0x56), space, space
    QCOMPARE(waypointFlagsToXplane(S("V  ")), QString::number(0x56 + 0x20 * 256 + 0x20 * 65536));
    QCOMPARE(waypointFlagsFromXplane(QString::number(0x56 + 0x20 * 256 + 0x20 * 65536)), S("V  "));
    QCOMPARE(xpMetarFilenameToDateTime(S("METAR-2022-9-6-19.00-ZULU.txt")), QDateTime(QDate(2022, 9, 6), QTime(19, 0), QTimeZone::UTC));
    QCOMPARE(xpMetarFilenameToDateTime(S("METAR-2022-09-06-19.00.txt")), QDateTime(QDate(2022, 9, 6), QTime(19, 0), QTimeZone::UTC));
    QVERIFY(!xpMetarFilenameToDateTime(S("other.txt")).isValid());
    QCOMPARE(xpGribFilenameToDateTime(S("GRIB-2022-9-6-19.00-ZULU-wind-v2.grib")), QDateTime(QDate(2022, 9, 6), QTime(19, 0), QTimeZone::UTC));
  }

  void ils()
  {
    // Course 90, feather goes back to west
    Pos p1, p2, mid;
    calculateIlsGeometry(Pos(10.f, 0.f), 90.f, 6.f, 9.f, p1, p2, mid);
    double nm = 1. / 60.;
    NEAR(p1.getLonX(), 10. - 9. * nm, 0.01); NEAR(p2.getLonX(), 10. - 9. * nm, 0.01);
    NEAR(std::abs(p1.getLatY() - p2.getLatY()), 2. * 9. * nm * std::sin(3. * M_PI / 180.), 0.001);
    QVERIFY(mid.getLonX() < 10.f && std::abs(mid.getLatY()) < 0.001);
  }

  void morse()
  {
    MorseCode mc(S(" "), S("|"));
    QString code = mc.getCode(S("AS"));
    QVERIFY2(code.contains('|'), qPrintable(code));
    QCOMPARE(mc.getCode(QString()), QString());
  }
};
REGISTER_TEST(FsUtilTest)
#include "fsutiltest.moc"
