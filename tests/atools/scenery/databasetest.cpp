#include "common.h"
#include "exception.h"
#include "fs/common/binarygeometry.h"
#include "geo/linestring.h"
#include "sql/sqlutil.h"
#include <QSettings>

using namespace atools::fs;

static const double NM = 1852.;

static QByteArray ilsRecord(const char *ident, double x, double y, double hdg, bool loc = true, bool gs = true, const char *airport = "LSZT")
{
  Bytes b;
  b.u8(4).u8(1).pos(x, y, 402).i32(110300000).f(27 * NM).f(358).u32(icao(ident)).u32(regAp("", airport));
  if(loc)
    b.b(mk(0x14, Bytes().u8(0).u8(0).f(hdg).f(4)));
  if(gs)
    b.b(mk(0x15, Bytes().u16(0).pos(x - 0.035, y, 401).f(10 * NM).f(3)));
  b.b(nameRec("ILS RW27"));
  return mk(0x13, b);
}
static QByteArray vorRecord(const char *ident, double x, double y, int type, bool dmeOnly, bool dme, const QByteArray& name)
{
  Bytes b;
  b.u8(type).u8(dmeOnly ? 0 : 1).pos(x, y, 600).i32(113850000).f(100 * NM).f(3).u32(icao(ident)).u32(regAp("LS"));
  if(dme)
    b.b(mk(0x16, Bytes().u16(0).pos(x + 0.001, y, 610).f(100 * NM)));
  return mk(0x13, b.d + nameRec(name));
}
static QByteArray ndbRecord(const char *ident, double x, double y)
{
  return mk(0x17, Bytes().u16(2).i32(372500).pos(x, y, 500).f(50 * NM).f(0).u32(icao(ident)).u32(regAp("LS")).b(nameRec("Zet")));
}
struct AwLink { const char *name; int type; const char *next; int nextType; double nextAlt; const char *prev; int prevType; double prevAlt; };
static QByteArray wpRecord(const char *ident, int type, double x, double y, const QList<AwLink>& aw = {}, const char *region = "LS")
{
  Bytes b;
  b.u8(type).u8(int(aw.size())).pos(x, y).f(0).u32(icao(ident)).u32(regAp(region));
  for(const AwLink& a : aw)
  {
    b.u8(a.type).txt(a.name, 8);
    if(a.next) b.u32(fix(a.nextType, a.next)).u32(regAp(region)).f(a.nextAlt); else b.zero(12);
    if(a.prev) b.u32(fix(a.prevType, a.prev)).u32(regAp(region)).f(a.prevAlt); else b.zero(12);
  }
  return mk(0x22, b);
}
static QByteArray approachRecord(int runway, const char *finalFix, bool transition, int type = 4)
{
  Leg i, f, m, t;
  i.type = 0x0f; i.alt = 2; i.fixv = fix(5, finalFix); i.fixReg = regAp("LS"); i.alt1 = 1219.2;
  f.type = 4; f.fixv = fix(9, runway == 27 ? "RW27" : "RW09"); f.fixReg = regAp("LS", "LSZT"); f.course = 270; f.dist = 4.6 * NM; f.alt1 = 415;
  m.type = 0x0e; m.flags = 1 << 9 | 1; m.fixv = fix(5, "HOLD"); m.fixReg = regAp("LS"); m.dist = 1; m.course = 90; m.alt1 = 1828.8;
  t.type = 0x0f; t.fixv = fix(5, "ALPHA"); t.fixReg = regAp("LS"); t.alt1 = 1828.8;
  Bytes h;
  h.u8(0).u8(runway).u8(type).u8(transition).u8(2).u8(1).u32(fix(5, finalFix)).u32(regAp("LS")).f(1219.2).f(270).f(1828.8);
  QByteArray d = h.d + legs(0x2d, {i, f}) + legs(0x2e, {m});
  if(transition)
    d += mk(0x2c, Bytes().u8(1).u8(1).u32(fix(5, "ALPHA")).u32(regAp("LS")).f(1828.8).b(legs(0x2f, {t})));
  return mk(0x24, d);
}
static QByteArray comRecord(int type, int hz, const QByteArray& name) { return mk(0x12, Bytes().u16(type).i32(hz).b(name).zero(1)); }

static const ApHead HEAD{"LSZT", 8., 47., 400., 8.01, 47.005, 431., 358.f, 0xc0000000u}; // Aviation gas bit 30 and jet fuel bit 31

static QByteArray baseAirport(const char *ident = "LSZT", bool withApproach = true)
{
  ApHead h = HEAD;
  h.ident = ident;
  QByteArray s = nameRec("Testheim");
  s += runway({8, 47, 400, 3000, 45, 90, 4, 9, 0, 27, 0, 0, quint32(icaoNum("IAA")), 0, 2}, mk(0x05, Bytes().u16(4).f(300).f(45)));
  s += runway({8, 47.003, 400, 609.6, 30, 180, 1, 18, 0, 36, 0});
  s += comRecord(6, 118100000, "Testheim") + comRecord(1, 127750000, "Testheim ATIS");
  s += mk(0x11, Bytes().u8(9).u8(1 << 4).pos(7.981, 47, 400).f(90));   // Runway start
  s += mk(0x11, Bytes().u8(0).u8(3 << 4).pos(8.002, 47.001, 400).f(10)); // Helipad start
  s += mk(0x26, Bytes().u8(0).u8(1).zero(4).pos(8.002, 47.001, 400).f(20).f(18).f(10));
  s += mk(0x1a, Bytes().u16(2).u8(1).u8(0).u16(0).pos(8.001, 47.001).u8(2).u8(0).u16(0).pos(8.002, 47.002));
  s += mk(0x1d, Bytes().u16(2).txt("", 8).txt("A", 8));
  s += mk(0x3d, Bytes().u16(2).u32(12 | 10u << 8 | 3u << 12).f(36).f(270).zero(16).pos(8.003, 47.003).
          u32(1 | 2u << 8 | 7u << 12).f(10).f(180).zero(16).pos(8.004, 47.003));
  s += mk(0x1c, Bytes().u16(1).u16(0).u16(1).u8(1 | 0x20).u8(1).u8(0).u8(0).f(15.24).f(0).u32(0));
  s += mk(0x37, Bytes().u8(4).u16(3).pos(8.001, 47.001).pos(8.002, 47.001).pos(8.002, 47.002));
  s += mk(0x30, Bytes().u8(4).u8(1).u16(4).u16(1).pos(8.011, 47.011).pos(8.012, 47.011).pos(8.012, 47.012).pos(8.011, 47.012).u16(0).u16(1).u16(2));
  if(withApproach)
    s += approachRecord(27, "FINAL", true);
  return airport(h, s);
}

static QByteArray nav()
{
  QList<QByteArray> ilsvor{ilsRecord("IAA", 7.979, 47., 270), vorRecord("ZUE", 8.8, 47.6, 3, false, true, "Zurich"), vorRecord("DMX", 8.5, 47.2, 1, true, true, "Only")};
  QList<QByteArray> wp{
    wpRecord("ALPHA", 1, 8, 47.5, {{"V1", 1, "BRAVO", 5, 1000, nullptr, 0, 0}}),
    wpRecord("BRAVO", 1, 9, 47.5, {{"V1", 1, "CHARL", 5, 1524, "ALPHA", 5, 1000}}),
    wpRecord("CHARL", 1, 10, 47.5, {{"V1", 1, nullptr, 0, 0, "BRAVO", 5, 1524}, {"J5", 2, "ZUE", 2, 6096, nullptr, 0, 0}}),
    wpRecord("ZUE", 3, 8.8, 47.6, {{"J5", 2, nullptr, 0, 0, "CHARL", 5, 6096}}),
    wpRecord("DELTA", 1, 20, 47.5, {{"V1", 1, "ECHO", 5, 0, nullptr, 0, 0}}),
    wpRecord("ECHO", 1, 21, 47.5, {{"V1", 1, nullptr, 0, 0, "DELTA", 5, 0}}),
    wpRecord("FINAL", 1, 8.1, 47), wpRecord("HOLD", 2, 7.8, 47)};
  return bglFile({{0x13, ilsvor}, {0x17, {ndbRecord("ZN", 8.2, 47.05)}},
                  {0x18, {mk(0x18, Bytes().u8(191).u8(2).pos(8.1, 47, 380).u32(icao("OM")).u32(0))}}, {0x22, wp}});
}

/* No table refers to an object that was removed */
static QStringList orphans(Db& db)
{
  QStringList r;
  auto check = [&](const QString& table, const QString& col, const QString& ref, const QString& refCol) {
    int n = db.i(QString("select count(1) from %1 where %2 is not null and %2 not in (select %4 from %3)").arg(table, col, ref, refCol));
    if(n > 0)
      r.append(QString("%1.%2 %3").arg(table, col).arg(n));
  };
  for(const char *t : {"runway", "com", "approach", "helipad", "start", "apron", "taxi_path", "parking"})
    check(t, "airport_id", "airport", "airport_id");
  check("runway", "primary_end_id", "runway_end", "runway_end_id");
  check("runway", "secondary_end_id", "runway_end", "runway_end_id");
  check("approach", "runway_end_id", "runway_end", "runway_end_id");
  check("start", "runway_end_id", "runway_end", "runway_end_id");
  check("helipad", "start_id", "start", "start_id");
  check("approach_leg", "approach_id", "approach", "approach_id");
  check("transition", "approach_id", "approach", "approach_id");
  check("transition_leg", "transition_id", "transition", "transition_id");
  check("ils", "loc_runway_end_id", "runway_end", "runway_end_id");
  int n = db.i("select count(1) from runway_end where runway_end_id not in (select primary_end_id from runway union select secondary_end_id from runway)");
  if(n > 0)
    r.append(QString("runway_end unused %1").arg(n));
  return r;
}

class DatabaseTest : public QObject
{
  Q_OBJECT
  FakeSim *sim = nullptr;
  Db *db = nullptr;
  NavDatabaseErrors errors;

private slots:
  void initTestCase()
  {
    sim = new FakeSim;
    sim->magdec = false;
    sim->area("Default", "Scenery/Base", {{"airport.bgl", bglFile({{0x03, {baseAirport()}}})}, {"nav.bgl", nav()}});
    sim->area("Inactive", "Scenery/Off", {{"off.bgl", bglFile({{0x03, {baseAirport("LSZX")}}})}}, false);
    db = new Db;
    NavDatabaseOptions o = sim->options();
    COMPARE(int(sim->compile(*db, o, errors)), int(COMPILE_NONE));
  }
  void cleanupTestCase() { delete db; delete sim; }

  void files()
  {
    COMPARE(errors.getSceneryErrors().size(), 1); // Missing magdec.bgl
    COMPARE(db->list("select title, local_path, layer, active from scenery_area order by layer"), QStringList({"Default|" + QDir::toNativeSeparators("Scenery/Base") + "|1|1"}));
    COMPARE(db->list("select filename, bgl_create_time from bgl_file order by filename"), QStringList({"airport.bgl|1577836800", "nav.bgl|1577836800"}));
    COMPARE(db->s("select data_source from metadata"), QString("FSX"));
  }

  void airportRow()
  {
    COMPARE(db->list("select ident, name, altitude, has_avgas, has_jetfuel, num_com, num_parking_gate, num_parking_ga_ramp, num_approach, "
                     "num_runways, num_runway_hard, num_runway_soft, num_runway_water, num_runway_light, num_runway_end_ils, num_apron, "
                     "num_taxi_path, num_helipad, num_starts, longest_runway_length, longest_runway_width, longest_runway_surface, "
                     "tower_frequency, atis_frequency, largest_parking_gate, largest_parking_ramp, is_closed from airport"),
            QStringList({QString("LSZT|Testheim|1312|1|1|2|1|1|1|2|1|1|0|1|1|1|1|1|2|%1|148|A|118100|127750|GH|RGAS|0").arg(ft(3000))}));
    NEAR(db->f("select lonx from airport"), 8, 1e-5);
    NEAR(db->f("select laty from airport"), 47, 1e-5);
    NEAR(db->f("select tower_lonx from airport"), 8.01, 1e-5);
    NEAR(db->f("select longest_runway_heading from airport"), 90, 1e-4);
    // Rectangle has to include all runway ends and the tower
    double deg = 1500. / (6371000. * M_PI / 180. * std::cos(47. * M_PI / 180.));
    NEAR(db->f("select left_lonx from airport"), 8. - deg, 1e-4);
    NEAR(db->f("select right_lonx from airport"), 8. + deg, 1e-4);
    KNOWN("airportwriter.cpp: tower_altitude is filled with the airport altitude instead of the tower altitude");
    COMPARE(db->i("select tower_altitude from airport"), ft(431));
  }

  void runways()
  {
    COMPARE(db->list("select p.name, s.name, r.surface, r.length, r.width, p.offset_threshold, s.offset_threshold, p.ils_ident, s.ils_ident, "
                     "r.edge_light, r.center_light, p.end_type, s.end_type, r.pattern_altitude from runway r "
                     "join runway_end p on r.primary_end_id = p.runway_end_id join runway_end s on r.secondary_end_id = s.runway_end_id order by p.name"),
            QStringList({QString("09|27|A|%1|148|984|0|NULL|IAA|M|NULL|P|S|980").arg(ft(3000)), "18|36|G|2000|98|0|0|NULL|NULL|NULL|NULL|P|S|980"}));
    NEAR(db->f("select heading from runway_end where name = '27'"), 270, 1e-4);
    // Primary end of 09 is in the west
    QVERIFY(db->f("select lonx from runway_end where name = '09'") < 8.);
    QVERIFY(db->f("select lonx from runway_end where name = '27'") > 8.);
  }

  void facilities()
  {
    COMPARE(db->list("select type, frequency from com order by frequency"), QStringList({"T|118100", "ATIS|127750"}));
    COMPARE(db->list("select type, name, number, radius, heading, has_jetway from parking order by number"),
            QStringList({QString("GH|GA|3|%1|270|0").arg(ft(36)), QString("RGAS|P|7|%1|180|0").arg(ft(10))}));
    COMPARE(db->list("select type, name, surface, width, start_type, end_type from taxi_path"), QStringList({"T|A|C|50|N|HS"}));
    COMPARE(db->list("select type, runway_name, number, heading from start order by start_id"), QStringList({"R|09|NULL|90", "H|00|1|10"}));
    COMPARE(db->s("select e.name from start s join runway_end e on s.runway_end_id = e.runway_end_id"), QString("09"));
    COMPARE(db->list("select surface, type, length, width, heading from helipad"), QStringList({QString("C|H|%1|%2|10").arg(ft(20)).arg(ft(18))}));
  }

  void aprons()
  {
    using atools::fs::common::BinaryGeometry;
    COMPARE(db->s("select surface from apron"), QString("A"));
    BinaryGeometry g1(db->v("select vertices from apron").toByteArray());
    COMPARE(int(g1.getGeometry().size()), 3);
    NEAR(g1.getGeometry().last().getLatY(), 47.002, 1e-5);
    BinaryGeometry g2(db->v("select vertices2 from apron").toByteArray());
    KNOWN("apronwriter.cpp: vertices2 is written from the first instead of the second apron record");
    COMPARE(int(g2.getGeometry().size()), 4);
  }

  void approaches()
  {
    COMPARE(db->list("select type, runway_name, fix_type, fix_ident, fix_region, altitude, heading, missed_altitude, arinc_name, suffix from approach"),
            QStringList({"ILS|27|W|FINAL|LS|4000|270|6000|I27|NULL"}));
    COMPARE(db->s("select e.name from approach a join runway_end e on a.runway_end_id = e.runway_end_id"), QString("27"));
    COMPARE(db->list("select is_missed, type, alt_descriptor, turn_direction, fix_type, fix_ident, altitude1, time from approach_leg order by approach_leg_id"),
            QStringList({"0|IF|+|NULL|W|FINAL|4000|NULL", QString("0|CF|NULL|NULL|R|RW27|%1|NULL").arg(ft(415)), "1|HM|NULL|L|W|HOLD|6000|1"}));
    COMPARE(db->list("select t.type, t.fix_ident, t.altitude, l.type, l.fix_ident from transition t join transition_leg l on t.transition_id = l.transition_id"),
            QStringList({"F|ALPHA|6000|IF|ALPHA"}));
  }

  void legDistance()
  {
    KNOWN("legbasewriter.cpp: leg distance is rounded to full NM although the column is a double");
    NEAR(db->f("select distance from approach_leg where type = 'CF'"), 4.6, 0.01);
  }

  void ils()
  {
    COMPARE(db->list("select ident, frequency, range, gs_range, gs_altitude, loc_airport_ident, loc_runway_name, loc_width, mag_var, altitude from ils"),
            QStringList({QString("IAA|110300|27|10|%1|LSZT|27|4|2|%2").arg(ft(401)).arg(ft(402))}));
    NEAR(db->f("select loc_heading from ils"), 270, 1e-4);
    NEAR(db->f("select gs_pitch from ils"), 3, 1e-4);
    // Antenna is at the far end. The feather of the localizer for approach course 270 points to the east
    QVERIFY(db->f("select end_mid_lonx from ils") > 7.979 + 0.05);
    NEAR(db->f("select end_mid_laty from ils"), 47., 0.01);
    QVERIFY(std::abs(db->f("select end1_laty from ils") - db->f("select end2_laty from ils")) > 0.001);
    COMPARE(db->s("select e.name from ils i join runway_end e on i.loc_runway_end_id = e.runway_end_id"), QString("27"));
  }

  void navaids()
  {
    COMPARE(db->list("select ident, name, region, type, frequency, range, dme_only, dme_altitude, altitude from vor order by ident"),
            QStringList({QString("DMX|Only|LS|T|113850|100|1|%1|%2").arg(ft(610)).arg(ft(600)), QString("ZUE|Zurich|LS|H|113850|100|0|%1|%2").arg(ft(610)).arg(ft(600))}));
    COMPARE(db->list("select ident, name, region, type, frequency, range, altitude from ndb"), QStringList({QString("ZN|Zet|LS|H|37250|50|%1").arg(ft(500))}));
    COMPARE(db->list("select type, altitude from marker"), QStringList({QString("OUTER|%1").arg(ft(380))}));
    NEAR(db->f("select heading from marker"), 270, 1.);
    // Calibration of a VOR is kept. DME has none and uses the real variation
    NEAR(db->f("select mag_var from vor where ident = 'ZUE'"), -3, 1e-4);
  }

  void waypointsAndAirways()
  {
    COMPARE(db->list("select ident, type, num_victor_airway, num_jet_airway from waypoint where artificial is null order by ident"),
            QStringList({"ALPHA|WN|1|0", "BRAVO|WN|2|0", "CHARL|WN|1|1", "DELTA|WN|1|0", "ECHO|WN|1|0", "FINAL|WN|0|0", "HOLD|WU|0|0"}));
    // Way of an airway in both directions is possible. Compare without order
    QStringList rows = db->list("select a.airway_name, a.airway_type, a.airway_fragment_no, a.sequence_no, f.ident, t.ident, a.minimum_altitude from airway a "
                                "join waypoint f on a.from_waypoint_id = f.waypoint_id join waypoint t on a.to_waypoint_id = t.waypoint_id "
                                "order by a.airway_name, a.airway_fragment_no, a.sequence_no");
    COMPARE(int(rows.size()), 4);
    QStringList segments;
    QMap<QString, QSet<QString>> fragments;
    for(const QString& r : std::as_const(rows))
    {
      QStringList c = r.split('|');
      QStringList ends{c[4], c[5]};
      ends.sort();
      segments.append(c[0] + c[1] + ends.join('-') + QString("@%1").arg(std::lround(c[6].toDouble() / 10.) * 10));
      fragments[c[0]].insert(c[2]);
    }
    segments.sort();
    COMPARE(segments, QStringList({"J5JCHARL-ZUE@20000", "V1VALPHA-BRAVO@3280", "V1VBRAVO-CHARL@5000", "V1VDELTA-ECHO@0"}));
    COMPARE(int(fragments["V1"].size()), 2); // Not connected parts
  }

  void navSearch()
  {
    // Every VOR, NDB and named waypoint is in the search table
    COMPARE(db->i("select count(1) from nav_search where vor_id is not null"), 2);
    COMPARE(db->i("select count(1) from nav_search where ndb_id is not null"), 1);
    COMPARE(db->i("select count(1) from nav_search where ident = 'ZUE'"), 1);
    COMPARE(db->s("select nav_type from nav_search where ident = 'ZUE'"), QString("VD"));
    COMPARE(db->s("select nav_type from nav_search where ident = 'DMX'"), QString("D"));
  }

  void noOrphans() { COMPARE(orphans(*db).join("; "), QString()); }

  void magneticVariation()
  {
    // World magnetic model for 47 N 8 E in the years 2020 to 2030 is 2 to 5 degrees east
    double v = db->f("select mag_var from waypoint where ident = 'ALPHA'");
    QVERIFY2(v > 1.5 && v < 5.5, qPrintable(QString::number(v)));
    QVERIFY(db->i("select count(1) from magdecl") >= 1);
  }

  void variationFile()
  {
    FakeSim s;
    s.area("A", "Scenery/Base", {{"a.bgl", nav()}, {"magdec.bgl", magdecFile(360)}});
    Db d;
    s.compile(d);
    NEAR(d.f("select mag_var from waypoint where ident = 'ALPHA'"), 3.4, 0.01);
    NEAR(d.f("select mag_var from waypoint where ident = 'ECHO'"), 3.4, 0.01);
    FakeSim s2;
    s2.area("A", "Scenery/Base", {{"a.bgl", nav()}});
    // Name of the folder is not the same as "scenery" on Linux
    QDir().mkpath(s2.path("Scenery/Base/Scenery"));
    writeFile(s2.path("Scenery/Base/Scenery/magdec.bgl"), magdecFile(359));
    NavDatabaseOptions o = s2.options();
    NavDatabaseErrors e;
    Db d2;
    s2.compile(d2, o, e);
    COMPARE(e.getSceneryErrors().size(), 1);
    // World magnetic model is used instead
    QVERIFY(std::abs(d2.f("select mag_var from waypoint where ident = 'ALPHA'") - 3.4) > 0.02);
  }

  void namelist()
  {
    auto list = [](const QList<QByteArray>& names) {
      Bytes idx, txt;
      for(const QByteArray& n : names) { idx.i32(int(txt.d.size())); txt.b(n).zero(1); }
      return idx.d + txt.d;
    };
    QList<QByteArray> l{list({"Europe"}), list({"Switzerland"}), list({"Zug"}), list({"Baar"}), list({"Other"}),
                        Bytes().u8(0).u8(0).u16(0).u16(0).u16(0).u32(icao("LSZT")).u32(icao("LS")).u32(0).d};
    Bytes b;
    for(int i = 0; i < 6; i++) b.u16(1);
    int off = 42;
    for(const QByteArray& x : l) { b.i32(off); off += int(x.size()); }
    for(const QByteArray& x : l) b.b(x);
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", bglFile({{0x03, {baseAirport()}}, {0x27, {mk(0x27, b)}}})}});
    Db d;
    s.compile(d);
    COMPARE(d.list("select city, state, country, region from airport"), QStringList({"Baar|Zug|Switzerland|LS"}));
  }

  // Add-ons ==========================================================================
  static QByteArray addon(int flags, const QByteArray& extra)
  {
    ApHead h{"LSZT", 8.0001, 47.0001, 410, 0, 0, 0, 0, 0};
    Bytes del;
    del.u16(flags).zero(4);
    return airport(h, nameRec("Addon Testheim") + mk(0x33, del) + extra);
  }
  void compileAddon(Db& d, const QByteArray& ap, const QStringList& excludeAddon = {"Scenery/*"})
  {
    FakeSim s;
    s.area("Default", "Scenery/Base", {{"airport.bgl", bglFile({{0x03, {baseAirport()}}})}, {"nav.bgl", nav()}});
    s.area("Addon", "Addon Scenery/LSZT", {{"lszt.bgl", bglFile({{0x03, {ap}}})}});
    NavDatabaseOptions o = s.options();
    o.addToAddonFilterExclude(excludeAddon);
    NavDatabaseErrors e;
    s.compile(d, o, e);
    COMPARE(e.getSceneryErrors().size(), 0);
  }

  void addonReplacesRunways()
  {
    Db d;
    compileAddon(d, addon(0x20, runway({8.0001, 47.0001, 410, 2000, 60, 100, 0, 10, 0, 28, 0})));
    COMPARE(d.list("select ident, name, is_addon, num_runways, longest_runway_length, num_com, tower_frequency, num_approach, has_avgas, "
                   "num_parking_gate, num_taxi_path, num_helipad, num_apron from airport"),
            QStringList({QString("LSZT|Addon Testheim|1|1|%1|2|118100|1|1|1|1|1|1").arg(ft(2000))}));
    COMPARE(d.list("select e.name from runway r join runway_end e on r.primary_end_id = e.runway_end_id"), QStringList({"10"}));
    COMPARE(d.i("select count(1) from com"), 2);
    COMPARE(d.i("select count(1) from parking"), 2);
    COMPARE(d.i("select count(1) from approach_leg"), 3);
    KNOWN("deleteprocessor.cpp removePrevRunways(): kept start positions still refer to the deleted runway ends");
    COMPARE(orphans(d).join("; "), QString());
  }

  void addonKeepsRunways()
  {
    Db d;
    compileAddon(d, addon(0, comRecord(3, 122800000, "Unicom") + nameRec("Addon Testheim With A Long Name To Fill Up The Record")));
    COMPARE(d.i("select count(1) from airport"), 1);
    COMPARE(d.i("select count(1) from runway"), 2);
    COMPARE(d.i("select count(1) from com"), 3);
    COMPARE(d.i("select num_runways from airport"), 2);
    COMPARE(orphans(d).join("; "), QString());
    KNOWN("deleteprocessor.cpp: frequencies of the add-on are overwritten with the values of the previous airport if both have COM");
    COMPARE(d.i("select unicom_frequency from airport"), 122800);
  }
  void addonComCount()
  {
    Db d;
    compileAddon(d, addon(0, comRecord(3, 122800000, "Unicom") + nameRec("Addon Testheim With A Long Name To Fill Up The Record")));
    COMPARE(d.i("select count(1) from com"), 3);
    KNOWN("deleteprocessor.cpp: num_com is copied from the previous airport although records of both are kept");
    COMPARE(d.i("select num_com from airport"), 3);
  }

  void addonReplacesApproaches()
  {
    Db d;
    compileAddon(d, addon(0x01, approachRecord(9, "BRAVO", false)));
    COMPARE(d.list("select runway_name, fix_ident from approach"), QStringList({"09|BRAVO"}));
    COMPARE(d.i("select num_approach from airport"), 1);
    COMPARE(d.i("select count(1) from approach_leg"), 3);
    COMPARE(orphans(d).join("; "), QString());
  }

  void addonAddsApproach()
  {
    Db d;
    compileAddon(d, addon(0, approachRecord(9, "BRAVO", false)));
    COMPARE(d.i("select count(1) from approach"), 2);
    KNOWN("deleteprocessor.cpp: num_approach is copied from the previous airport although records of both are kept");
    COMPARE(d.i("select num_approach from airport"), 2);
  }

  void addonAllFlags()
  {
    Db d;
    QByteArray all = runway({8.0001, 47.0001, 410, 2000, 60, 100, 0, 10, 0, 28, 0}) + comRecord(6, 120000000, "New") +
                     mk(0x26, Bytes().u8(0).u8(1).zero(4).pos(8.002, 47.001, 400).f(20).f(18).f(10)) +
                     mk(0x11, Bytes().u8(10).u8(1 << 4).pos(7.99, 47, 400).f(100)) + approachRecord(9, "BRAVO", false);
    compileAddon(d, addon(0xff, all));
    COMPARE(d.i("select count(1) from runway"), 1);
    COMPARE(d.i("select count(1) from com"), 1);
    COMPARE(d.i("select count(1) from helipad"), 1);
    COMPARE(d.i("select count(1) from start"), 1);
    COMPARE(d.i("select count(1) from apron"), 0);
    COMPARE(d.i("select count(1) from approach"), 1);
    COMPARE(orphans(d).join("; "), QString());
  }

  void addonFlag()
  {
    // Airport in the default scenery folder is not an add-on
    Db d;
    compileAddon(d, addon(0, QByteArray()), {"Scenery/*", "Addon Scenery/*"});
    COMPARE(d.s("select is_addon from airport"), QString("0"));
  }

  void addonExcludedInOptions_data()
  {
    QTest::addColumn<bool>("folder");
    QTest::newRow("file") << false;
    QTest::newRow("folder") << true;
  }
  /* User excludes a file or a folder from the add-on highlighting */
  void addonExcludedInOptions()
  {
    QFETCH(bool, folder);
    FakeSim s;
    s.area("Default", "Scenery/Base", {{"airport.bgl", bglFile({{0x03, {baseAirport()}}})}});
    s.area("Addon", "Addon Scenery/LSZT", {{"lszt.bgl", bglFile({{0x03, {addon(0x20, runway({8, 47, 410, 2000, 60, 100, 0, 10, 0, 28, 0}))}}})}});
    NavDatabaseOptions o = s.options();
    o.addToAddonFilterExclude({"Scenery/*"});
    o.addAddonExcludeGui(QFileInfo(s.path(folder ? "Addon Scenery/LSZT/scenery" : "Addon Scenery/LSZT/scenery/lszt.bgl")));
    NavDatabaseErrors e;
    Db d;
    s.compile(d, o, e);
    COMPARE(d.i("select count(1) from airport"), 1);
    if(!folder)
      KNOWN("navdatabaseoptions.cpp isAddonGui(): lists for files and folders are passed in the wrong order");
    COMPARE(d.s("select is_addon from airport"), QString("0"));
  }

  // Options ==========================================================================
  void excludedByOptions()
  {
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", bglFile({{0x03, {baseAirport("LSZT"), baseAirport("LSZX")}}})}, {"b.bgl", bglFile({{0x03, {baseAirport("LSZB")}}})}});
    s.area("B", "Scenery/B", {{"c.bgl", bglFile({{0x03, {baseAirport("LSZC")}}})}});
    s.area("C", "Scenery/C", {{"d.bgl", bglFile({{0x03, {baseAirport("LSZD")}}})}, {"e.bgl", bglFile({{0x03, {baseAirport("LSZE")}}})}});
    NavDatabaseOptions o = s.options();
    o.addToFilenameFilterExclude({"b.bgl"});
    o.addToPathFilterExclude({"Scenery/B/*"});
    o.addToAirportIcaoFilterExclude({"LSZX"});
    o.addToNavDbObjectFilterExclude({"APPROACH", "PARKING"});
    o.addExcludeGui(QFileInfo(s.path("Scenery/C/scenery/d.bgl")));
    NavDatabaseErrors e;
    Db d;
    s.compile(d, o, e);
    COMPARE(d.list("select ident from airport order by ident"), QStringList({"LSZE", "LSZT"}));
    COMPARE(d.i("select count(1) from approach"), 0);
    COMPARE(d.i("select count(1) from parking"), 0);
    COMPARE(d.i("select count(1) from runway"), 4);
  }

  void readInactive()
  {
    FakeSim s;
    s.area("Inactive", "Scenery/Off", {{"off.bgl", bglFile({{0x03, {baseAirport("LSZX")}}})}}, false);
    NavDatabaseOptions o = s.options();
    o.setReadInactive(true);
    NavDatabaseErrors e;
    Db d;
    s.compile(d, o, e);
    COMPARE(d.i("select count(1) from airport"), 1);
  }

  void ilsWithoutLocalizer()
  {
    // First with, second without localizer. Second must not have the geometry of the first one
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", bglFile({{0x13, {ilsRecord("IAA", 7.979, 47., 270), ilsRecord("IBB", 20, 50, 90, false)}}})}});
    Db d;
    s.compile(d);
    COMPARE(d.i("select count(1) from ils"), 2);
    KNOWN("ilswriter.cpp: end1, end2 and end_mid are not set to null, values of the previous ILS are written");
    COMPARE(d.list("select ident from ils where end1_lonx is not null"), QStringList({"IAA"}));
  }

  void ilsIncomplete()
  {
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", bglFile({{0x03, {baseAirport()}}})}, {"b.bgl", nav()}});
    NavDatabaseOptions o = s.options();
    o.setWriteIncompleteObjects(false);
    NavDatabaseErrors e;
    Db d;
    s.compile(d, o, e);
    KNOWN("ilswriter.cpp: with SaveIncomplete=false every ILS having a localizer is dropped");
    COMPARE(d.i("select count(1) from ils"), 1);
  }

  void helipadStartId()
  {
    COMPARE(db->s("select s.type from helipad h join start s on h.start_id = s.start_id"), QString("H"));
  }

  void thresholdLength()
  {
    // 1000 feet
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", bglFile({{0x03, {airport(HEAD, nameRec("T") + runway({8, 47, 400, 3000, 45, 90, 4, 9, 0, 27, 0},
      mk(0x05, Bytes().u16(4).f(304.8).f(45)) + mk(0x08, Bytes().u16(4).f(60.96).f(45))))}}})}});
    Db d;
    s.compile(d);
    KNOWN("runway.cpp readRunwayExtLength(): length is cut to full meters before it is converted to feet");
    COMPARE(d.i("select offset_threshold from runway_end where name = '09'"), 1000);
    KNOWN("runway.cpp readRunwayExtLength(): length is cut to full meters before it is converted to feet");
    COMPARE(d.i("select blast_pad from runway_end where name = '27'"), 200);
  }

  void comNameWithBlank()
  {
    KNOWN("com.cpp: removeNonAlphaNum() removes blanks too");
    COMPARE(db->s("select name from com where type = 'ATIS'"), QString("Testheim ATIS"));
  }

  void comAtEndOfFile()
  {
    // Text of the frequency is the last thing in the file
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", bglFile({{0x03, {airport(HEAD, nameRec("T") + comRecord(6, 118100000, "Tower"))}}})}});
    Db d;
    s.compile(d);
    KNOWN("com.cpp: always reads 48 bytes for the name. File is not loaded if the last record is shorter");
    COMPARE(d.i("select count(1) from airport"), 1);
  }

  // Errors and abort =================================================================
  void damagedFileIsReported()
  {
    FakeSim s;
    QByteArray bad = bglFile({{0x03, QList<QByteArray>(6, baseAirport())}});
    s.area("Bad", "Scenery/Bad", {{"bad.bgl", bad}});
    s.area("Good", "Scenery/Good", {{"good.bgl", bglFile({{0x03, {baseAirport("LSZG")}}})}});
    NavDatabaseOptions o = s.options();
    NavDatabaseErrors e;
    Db d;
    COMPARE(int(s.compile(d, o, e)), int(COMPILE_NONE));
    COMPARE(e.getSceneryErrors().size(), 1);
    COMPARE(e.getSceneryErrors().first().getFileErrors().size(), 1);
    QVERIFY(e.getSceneryErrors().first().getFileErrors().first().getFilepath().endsWith("bad.bgl"));
    COMPARE(d.list("select ident from airport"), QStringList({"LSZG"}));
  }

  void missingArea()
  {
    FakeSim s;
    s.area("Good", "Scenery/Good", {{"good.bgl", bglFile({{0x03, {baseAirport("LSZG")}}})}});
    s.cfg += "\n[Area.002]\nTitle=Lost\nLocal=Scenery/Lost\nLayer=2\nActive=TRUE\nRequired=FALSE\n";
    NavDatabaseOptions o = s.options();
    NavDatabaseErrors e;
    Db d;
    s.compile(d, o, e);
    COMPARE(e.getSceneryErrors().size(), 1);
    COMPARE(e.getSceneryErrors().first().getScenery().getTitle(), QString("Lost"));
    COMPARE(d.i("select count(1) from airport"), 1);
  }

  void abortEverywhere()
  {
    // Cancel at each step. Never an exception and always the flag
    FakeSim s;
    s.area("Default", "Scenery/Base", {{"airport.bgl", bglFile({{0x03, {baseAirport()}}})}, {"nav.bgl", nav()}});
    int calls = 0;
    {
      NavDatabaseOptions o = s.options();
      o.setProgressCallback([&](const NavDatabaseProgress&) { calls++; return false; });
      NavDatabaseErrors e;
      Db d;
      s.compile(d, o, e);
    }
    QVERIFY(calls > 5);
    for(int stop = 1; stop < calls; stop++)
    {
      int n = 0;
      NavDatabaseOptions o = s.options();
      o.setProgressCallback([&](const NavDatabaseProgress&) { return ++n >= stop; });
      NavDatabaseErrors e;
      Db d;
      ResultFlags r = s.compile(d, o, e);
      QVERIFY2(r.testFlag(COMPILE_CANCELED), qPrintable(QString("call %1 of %2").arg(stop).arg(calls)));
      QVERIFY2(n <= stop + 1, qPrintable(QString("callback called %1 times after cancel at %2").arg(n).arg(stop)));
    }
  }

  void progressGrows()
  {
    FakeSim s;
    s.area("Default", "Scenery/Base", {{"airport.bgl", bglFile({{0x03, {baseAirport()}}})}, {"nav.bgl", nav()}});
    NavDatabaseOptions o = s.options();
    int last = -1, total = 0, airports = 0, vors = 0;
    bool ok = true, inRange = true;
    o.setProgressCallback([&](const NavDatabaseProgress& p) {
      if(p.getTotal() < 1000000000)
      {
        ok &= p.getCurrent() >= last;
        inRange &= p.getCurrent() <= p.getTotal();
        last = p.getCurrent();
        total = p.getTotal();
      }
      airports = std::max(airports, p.getNumAirports());
      vors = std::max(vors, p.getNumVors());
      return false;
    });
    NavDatabaseErrors e;
    Db d;
    s.compile(d, o, e);
    QVERIFY(ok);
    QVERIFY(inRange);
    QVERIFY(last > total * 9 / 10);
    COMPARE(airports, 1);
    KNOWN("datawriter.cpp writeSceneryArea(): numbers of the last file are never passed to the progress");
    COMPARE(vors, 2);
  }

  void validationAndIndexes()
  {
    FakeSim s;
    s.area("Default", "Scenery/Base", {{"airport.bgl", bglFile({{0x03, {baseAirport()}}})}, {"nav.bgl", nav()}});
    NavDatabaseOptions o = s.options();
    o.setFlag(type::BASIC_VALIDATION);
    o.setFlag(type::DROP_INDEXES);
    o.setFlag(type::VACUUM_DATABASE);
    o.setFlag(type::ANALYZE_DATABASE);
    o.setDatabaseReport(true);
    o.setBasicValidationTables({{"airport", 1}, {"vor", 2}});
    NavDatabaseErrors e;
    Db d;
    COMPARE(int(s.compile(d, o, e)), int(COMPILE_NONE));
    QString idx = "select count(1) from sqlite_master where type = 'index' and name not like 'sqlite%'";
    COMPARE(d.i(idx), 0);
    QVERIFY(d.i("select count(1) from script") > 10);
    NavDatabase::runPreparationScript(*d);
    QVERIFY(d.i(idx) > 10);
    o.setBasicValidationTables({{"airport", 2}});
    Db d2;
    QVERIFY(s.compile(d2, o, e).testFlag(COMPILE_BASIC_VALIDATION_ERROR));
  }

  void schemaOnly()
  {
    Db d;
    NavDatabaseOptions o;
    NavDatabase(o, *d, nullptr, "test").createSchema();
    COMPARE(d.i("select count(1) from airport"), 0);
    COMPARE(d.i("select count(1) from boundary"), 0);
    Db a;
    NavDatabase(o, *a, nullptr, "test").createAirspaceSchema();
    COMPARE(a.i("select count(1) from boundary"), 0);
  }

  void checkPaths()
  {
    QStringList err;
    QVERIFY(NavDatabase::isSceneryConfigValid(sim->path("scenery.cfg"), "UTF-8", err));
    QVERIFY(err.isEmpty());
    QVERIFY(!NavDatabase::isSceneryConfigValid(sim->path("none.cfg"), "UTF-8", err));
    COMPARE(int(err.size()), 1);
    writeFile(sim->path("empty.cfg"), "");
    err.clear();
    QVERIFY(!NavDatabase::isSceneryConfigValid(sim->path("empty.cfg"), "UTF-8", err));
    err.clear();
    QVERIFY(NavDatabase::isBasePathValid(sim->path(""), err, FsPaths::FSX));
    QVERIFY(!NavDatabase::isBasePathValid(sim->path("Scenery/Base/scenery"), err, FsPaths::FSX));
    QVERIFY(!NavDatabase::isBasePathValid(sim->path("nowhere"), err, FsPaths::FSX));
  }

  void duplicateNavaids()
  {
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", bglFile({{0x13, {vorRecord("ZUE", 8.8, 47.6, 3, false, true, "Old")}}, {0x17, {ndbRecord("ZN", 8.2, 47.05)}}})}});
    s.area("B", "Scenery/B", {{"b.bgl", bglFile({{0x13, {vorRecord("ZUE", 8.8001, 47.6, 3, false, true, "New")}}, {0x17, {ndbRecord("ZN", 8.2, 47.05), ndbRecord("ZN", 12, 50)}}})}});
    Db d;
    s.compile(d);
    COMPARE(d.list("select name from vor"), QStringList({"New"}));
    COMPARE(d.i("select count(1) from ndb"), 2);
  }

  void tacanMerge_data()
  {
    QTest::addColumn<bool>("deduplicate");
    QTest::newRow("deduplicate") << true;
    QTest::newRow("keep duplicates") << false;
  }
  void tacanMerge()
  {
    QFETCH(bool, deduplicate);
    // P3D: TACAN at the same place as a VOR becomes a VORTAC
    QByteArray t = mk(0xa0, Bytes().pos(8.8, 47.6, 600).i32(85).u8(0).f(100 * NM).f(0).u32(icao("ZUE")).u32(regAp("LS")).b(nameRec("Zurich")));
    QByteArray t2 = mk(0xa0, Bytes().pos(9.8, 47.6, 600).i32(57).u8(1).f(100 * NM).f(0).u32(icao("TAC")).u32(regAp("LS")).b(nameRec("Tacan")));
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", bglFile({{0x13, {vorRecord("ZUE", 8.8, 47.6, 3, false, true, "Zurich")}}, {0xa0, {t, t2}}})}});
    NavDatabaseOptions o = s.options(FsPaths::P3D_V5);
    o.setDeduplicate(deduplicate);
    NavDatabaseErrors e;
    Db d;
    s.compile(d, o, e);
    // Channel 85X is 113.80 MHz and channel 57Y is 112.05 MHz
    if(deduplicate)
      KNOWN("delete_duplicate_navaids.sql: removes a VOR if a TACAN with a higher id is at the same place, VORTAC gets TACAN");
    COMPARE(d.list("select ident, type, channel from vor order by ident"), QStringList({"TAC|TC|57Y", "ZUE|VTH|85X"}));
    COMPARE(d.i("select frequency from vor where ident = 'ZUE'"), deduplicate ? 0 : 113850);
  }
};
int runDatabaseTest(int c, char **v) { DatabaseTest t; return QTest::qExec(&t, c, v); }
#include "databasetest.moc"
