#include "common.h"
#include "fs/bgl/bglfile.h"
#include "fs/bgl/header.h"
#include "fs/bgl/converter.h"
#include "fs/bgl/boundary.h"
#include "fs/bgl/ap/airport.h"
#include "fs/bgl/nav/ils.h"
#include "fs/bgl/nav/vor.h"
#include "fs/bgl/nav/tacan.h"
#include "fs/bgl/nav/ndb.h"
#include "fs/bgl/nav/dme.h"
#include "fs/bgl/nav/localizer.h"
#include "fs/bgl/nav/glideslope.h"
#include "fs/bgl/nav/marker.h"
#include "fs/bgl/nav/waypoint.h"
#include "fs/bgl/nav/airwaysegment.h"
#include "fs/bgl/nl/namelist.h"
#include "fs/bgl/sectiontype.h"
#include "fs/scenery/sceneryarea.h"
#include "exception.h"

using namespace atools::fs;
using namespace atools::fs::bgl;

/* Reads the bytes with BglFile. Options must live as long as the file */
struct Reader
{
  NavDatabaseOptions o;
  QTemporaryDir dir;
  BglFile *file = nullptr;
  Reader(const QByteArray& data, FsPaths::SimulatorType sim = FsPaths::FSX)
  {
    o.setSimulatorType(sim);
    writeFile(dir.path() + "/t.bgl", data);
    file = new BglFile(&o);
    file->setSupportedSectionTypes({section::AIRPORT, section::AIRPORT_ALT, section::ILS_VOR, section::NDB, section::MARKER,
                                    section::WAYPOINT, section::BOUNDARY, section::NAME_LIST, section::P3D_TACAN});
    file->readFile(dir.path() + "/t.bgl", scenery::SceneryArea());
  }
  ~Reader() { delete file; }
  BglFile *operator->() { return file; }
};

static const ApHead AP{"LSZT", 8., 47., 400., 8.01, 47.02, 430., 358.f};

class BglTest : public QObject
{
  Q_OBJECT
private slots:
  void converterNumbers()
  {
    COMPARE(converter::intToIcao(icao("EDDF")), QString("EDDF"));
    COMPARE(converter::intToIcao(icao("K1A9")), QString("K1A9"));
    COMPARE(converter::intToIcao(quint32(icaoNum("ZZZZZ")), true), QString("ZZZZZ"));
    COMPARE(converter::intToIcao(0), QString());
    COMPARE(converter::intToIcaoLong(icaoNum("KJFKX012") << 6), QString("KJFKX012"));
    COMPARE(converter::intToIcaoLong(icaoNum("AB"), true), QString("AB"));
    NEAR(converter::intToLonX(0), -180., 1e-9);
    NEAR(converter::intToLonX(0x18000000), 0., 1e-9);
    NEAR(converter::intToLatY(0), 90., 1e-9);
    NEAR(converter::intToLatY(0x10000000), 0., 1e-9);
    // Simulator stores west as positive number up to 360, database has east positive
    NEAR(converter::adjustMagvar(5.f), -5., 1e-6);
    NEAR(converter::adjustMagvar(358.f), 2., 1e-6);
    NEAR(converter::adjustMagvar(0.f), 0., 1e-6);
    COMPARE(converter::runwayToStr(9, 1), QString("09L"));
    COMPARE(converter::runwayToStr(27, 2), QString("27R"));
    COMPARE(converter::runwayToStr(36, 3), QString("36C"));
    COMPARE(converter::runwayToStr(18, 4), QString("18W"));
    COMPARE(converter::runwayToStr(18, 0), QString("18"));
    COMPARE(converter::runwayToStr(10, 0), QString("10"));
    COMPARE(converter::runwayToStr(37, 0), QString("N"));
    COMPARE(converter::runwayToStr(44, 0), QString("NW"));
    COMPARE(qint64(converter::filetime(0, 0)), qint64(-11644473600LL));
  }

  void header()
  {
    Reader r(bglFile({{0x03, {airport(AP, nameRec("Test"))}}}));
    QVERIFY(r->isValid());
    QVERIFY(r->hasContent());
    QVERIFY(r->getHeader().hasValidMagicNumber());
    COMPARE(int(r->getHeader().getNumSections()), 1);
    COMPARE(qint64(r->getHeader().getCreationTimestamp()), qint64(1577836800)); // 2020-01-01T00:00:00Z
  }

  void damagedFiles()
  {
    QByteArray good = bglFile({{0x03, {airport(AP, nameRec("Test"))}}});
    { Reader r("short"); QVERIFY(!r->hasContent()); }
    { Reader r{QByteArray()}; QVERIFY(!r->hasContent()); }
    { QByteArray d = good; d[0] = 'X'; Reader r(d); QVERIFY(!r->getHeader().hasValidMagicNumber()); }
    // Airport record says it is much larger than the file
    {
      QByteArray d = good;
      int off = 0x38 + 20 + 16 + 2;
      quint32 big = 0x7fffffff;
      memcpy(d.data() + off, &big, 4);
      // An exception is right too. It is shown as an error for this file in the caller
      try { Reader r(d); QVERIFY(r->getAirports().size() <= 1); } catch(atools::Exception&) { }
    }
    // Sub-record larger than the parent record
    {
      QByteArray name = nameRec("Test");
      quint32 big = 5000;
      memcpy(name.data() + 2, &big, 4);
      try { Reader r(bglFile({{0x03, {airport(AP, name)}}})); QVERIFY(r->getAirports().size() <= 1); } catch(atools::Exception&) { }
    }
  }

  void duplicateIdents()
  {
    QByteArray a = airport(AP, nameRec("Test"));
    { Reader r(bglFile({{0x03, {a, a, a}}})); COMPARE(int(r->getAirports().size()), 3); }
    QVERIFY_THROWS_EXCEPTION(atools::Exception, Reader r(bglFile({{0x03, QList<QByteArray>(6, a)}})));
  }

  void airportFsx()
  {
    QByteArray fuel = airport({"LSZT", 8., 47., 400., 8.01, 47.02, 430., 358.f, 0x3u | 0x3u << 2}, nameRec("Gro\xdf" "dorf"));
    Reader r(bglFile({{0x03, {fuel}}}));
    COMPARE(int(r->getAirports().size()), 1);
    const Airport *a = r->getAirports().first();
    COMPARE(a->getIdent(), QString("LSZT"));
    COMPARE(a->getName(), QString::fromUtf8("Großdorf"));
    NEAR(a->getPos().getLonX(), 8., 1e-5);
    NEAR(a->getPos().getLatY(), 47., 1e-5);
    NEAR(a->getPos().getAltitude(), 400., 1e-3);
    NEAR(a->getTowerPosition().getPos().getLonX(), 8.01, 1e-5);
    NEAR(a->getTowerPosition().getPos().getAltitude(), 430., 1e-3);
    NEAR(a->getMagVar(), 2., 1e-5);
    COMPARE(quint32(a->getFuelFlags()), 0xfu);
  }

  /* Header of FS9 is four bytes shorter and that of some P3D versions eight bytes longer */
  void airportHeaderVariants_data()
  {
    QTest::addColumn<int>("extra");
    QTest::newRow("FS9") << -4;
    QTest::newRow("FSX") << 0;
    QTest::newRow("FSX SP2 / P3D") << 4;
  }
  void airportHeaderVariants()
  {
    QFETCH(int, extra);
    Bytes b;
    b.u8(1).zero(5).pos(8, 47, 400).pos(8, 47, 400).f(0).u32(icao("LSZT")).u32(0).u32(0).zero(4 + extra);
    Reader r(bglFile({{0x03, {mk(0x3c, b.d + nameRec("Variant") + runway({8, 47, 400, 1000, 30, 90, 4, 9, 0, 27, 0}))}}}));
    COMPARE(int(r->getAirports().size()), 1);
    COMPARE(r->getAirports().first()->getName(), QString("Variant"));
    COMPARE(int(r->getAirports().first()->getRunways().size()), 1);
  }

  void runwayRecord()
  {
    QByteArray subs = rwExt(0x05, 4, 300, 45) + rwExt(0x06, 4, 150, 45) + rwExt(0x07, 4, 60, 45) + rwExt(0x08, 4, 61, 45) +
                      rwExt(0x09, 4, 90, 45) + rwExt(0x0a, 4, 91, 45);
    auto vasi = [](int id, int type, double pitch) { return mk(id, Bytes().u16(type).f(10).f(20).f(30).f(pitch)); };
    subs += vasi(0x0b, 8, 3.) + vasi(0x0e, 1, 3.5);
    subs += mk(0x0f, Bytes().u8(7 | 0x20).u8(5)) + mk(0x10, Bytes().u8(3 | 0x40 | 0x80).u8(0));
    // Edge high, center medium, red center. Pattern: primary no landing, primary right, secondary no takeoff
    Rw rw{8, 47, 400, 3000, 45, 90, 0, 9, 1, 27, 2, quint32(icaoNum("IAA")), quint32(icaoNum("IBB")), 0, 3 | 2 << 2 | 0x20, 2 | 4 | 8};
    Reader r(bglFile({{0x03, {airport(AP, nameRec("X") + runway(rw, subs))}}}));
    const Runway& w = r->getAirports().first()->getRunways().first();
    COMPARE(int(w.getSurface()), 0);
    COMPARE(w.getPrimary().getName(), QString("09L"));
    COMPARE(w.getSecondary().getName(), QString("27R"));
    COMPARE(w.getPrimary().getIlsIdent(), QString("IAA"));
    COMPARE(w.getSecondary().getIlsIdent(), QString("IBB"));
    NEAR(w.getPrimary().getHeading(), 90, 1e-4);
    NEAR(w.getSecondary().getHeading(), 270, 1e-4);
    // Half length to the west is the primary end. One degree is 111.2 km * cos(47)
    double deg = 1500. / (6371000. * M_PI / 180. * std::cos(47. * M_PI / 180.));
    NEAR(w.getPrimaryPosition().getLonX(), 8. - deg, 5e-5);
    NEAR(w.getSecondaryPosition().getLonX(), 8. + deg, 5e-5);
    NEAR(w.getPrimary().getOffsetThreshold(), 300, 1e-3);
    NEAR(w.getSecondary().getOffsetThreshold(), 150, 1e-3);
    NEAR(w.getPrimary().getBlastPad(), 60, 1e-3);
    NEAR(w.getSecondary().getBlastPad(), 61, 1e-3);
    NEAR(w.getPrimary().getOverrun(), 90, 1e-3);
    NEAR(w.getSecondary().getOverrun(), 91, 1e-3);
    COMPARE(RunwayVasi::vasiTypeToStr(w.getPrimary().getLeftVasi().getType()), QString("PAPI4"));
    COMPARE(RunwayVasi::vasiTypeToStr(w.getPrimary().getRightVasi().getType()), QString("NONE"));
    COMPARE(RunwayVasi::vasiTypeToStr(w.getSecondary().getRightVasi().getType()), QString("VASI21"));
    NEAR(w.getSecondary().getRightVasi().getPitch(), 3.5, 1e-5);
    COMPARE(RunwayApproachLights::appLightSystemToStr(w.getPrimary().getApproachLights().getSystem()), QString("ALSF2"));
    COMPARE(RunwayApproachLights::appLightSystemToStr(w.getSecondary().getApproachLights().getSystem()), QString("MALSR"));
    QVERIFY(w.getPrimary().getApproachLights().hasEndlights());
    QVERIFY(!w.getPrimary().getApproachLights().hasReils());
    QVERIFY(w.getSecondary().getApproachLights().hasReils());
    QVERIFY(w.getSecondary().getApproachLights().hasTouchdown());
    COMPARE(w.getPrimary().getApproachLights().getNumStrobes(), 5);
    COMPARE(int(w.getEdgeLight()), 3);
    COMPARE(int(w.getCenterLight()), 2);
    QVERIFY(w.isCenterRed());
    QVERIFY(w.getPrimary().isTakeoff());
    QVERIFY(!w.getPrimary().isLanding());
    QVERIFY(!w.getSecondary().isTakeoff());
    QVERIFY(w.getSecondary().isLanding());
    const Airport *a = r->getAirports().first();
    COMPARE(a->getNumRunwayEndVasi(), 2);
    COMPARE(a->getNumRunwayEndApproachLight(), 2);
    COMPARE(a->getNumLightRunway(), 1);
  }

  void runwayP3dv4AndMsfs()
  {
    Rw rw{8, 47, 400, 2000, 30, 0, 4, 36, 0, 18, 0};
    QByteArray body = runway(rw).mid(6);
    QByteArray p3d = mk(0x3e, body + QByteArray(16, '\x11') + rwExt(0x05, 4, 100, 30));
    Reader r(bglFile({{0x03, {airport(AP, nameRec("P") + p3d)}}}), FsPaths::P3D_V4);
    COMPARE(int(r->getAirports().first()->getRunways().size()), 1);
    NEAR(r->getAirports().first()->getRunways().first().getPrimary().getOffsetThreshold(), 100, 1e-3);

    QByteArray uuid = QByteArray::fromHex("38EA37B0F8EDE54AB41B2CA423ADA3EF");
    // Extension records of MSFS have a material id between surface and length
    QByteArray msfs = mk(0xce, body + QByteArray(24, '\0') + uuid + QByteArray(4, '\0'));
    ApHead h = AP;
    h.msfs = true;
    h.msfsFlags = 0x05;
    Reader m(bglFile({{0x03, {airport(h, nameRec("Z\xc3\xbcrich") + msfs)}}}), FsPaths::MSFS);
    const Airport *a = m->getAirports().first();
    COMPARE(a->getName(), QString::fromUtf8("Zürich"));
    QVERIFY(a->isAirportClosed());
    QVERIFY(a->isMsfsStar());
    COMPARE(int(a->getRunways().size()), 1);
    COMPARE(a->getRunways().first().getMaterialUuid(), QUuid("{B037EA38-EDF8-4AE5-B41B-2CA423ADA3EF}"));
  }

  void parkingVariants_data()
  {
    QTest::addColumn<int>("id");
    QTest::addColumn<int>("tee");
    QTest::addColumn<int>("extra");
    QTest::addColumn<int>("sim");
    QTest::newRow("FS9") << 0x1b << 0 << 0 << int(FsPaths::FSX);
    QTest::newRow("FSX") << 0x3d << 16 << 0 << int(FsPaths::FSX);
    QTest::newRow("P3Dv5") << 0xad << 16 << 4 << int(FsPaths::P3D_V5);
    QTest::newRow("MSFS") << 0xe7 << 16 << 20 << int(FsPaths::MSFS);
  }
  void parkingVariants()
  {
    QFETCH(int, id);
    QFETCH(int, tee);
    QFETCH(int, extra);
    QFETCH(int, sim);
    Bytes b;
    b.u16(2);
    // Gate B 12: name 13, pushback both 3, type gate heavy 10, number 12, two airlines
    b.u32(13 | 3u << 6 | 10u << 8 | 12u << 12 | 2u << 24).f(36).f(270).zero(tee).pos(8.001, 47.001).b("SWR\0").b(QByteArray("DLH\0", 4));
    if(extra == 20)
      b.u8(0).u8(12).zero(18); // Suffix A
    else
      b.zero(extra);
    // Ramp GA large, number 5
    b.u32(1 | 0u << 6 | 4u << 8 | 5u << 12).f(14).f(45).zero(tee).pos(8.002, 47.002).zero(extra);
    ApHead h = AP;
    h.msfs = sim == int(FsPaths::MSFS);
    // Text above lost its zero byte in the first airline: "SWR" plus zero added here
    QByteArray d = b.d;
    int swr = d.indexOf("SWRDLH");
    if(swr > 0)
      d.insert(swr + 3, '\0');
    Reader r(bglFile({{0x03, {airport(h, nameRec("P") + mk(id, d) + mk(0x3a, Bytes().u16(12).u16(13).zero(8)))}}}), FsPaths::SimulatorType(sim));
    const Airport *a = r->getAirports().first();
    COMPARE(int(a->getParkings().size()), 2);
    const Parking& p = a->getParkings().at(0);
    COMPARE(p.getNumber(), 12);
    COMPARE(Parking::parkingTypeToStr(p.getType()), QString("GH"));
    COMPARE(Parking::parkingNameToStr(p.getName()), QString("GB"));
    COMPARE(Parking::pushBackToStr(p.getPushBack()), QString("B"));
    COMPARE(p.getAirlineCodes(), QStringList({"SWR", "DLH"}));
    NEAR(p.getRadius(), 36, 1e-4);
    NEAR(p.getHeading(), 270, 1e-4);
    NEAR(p.getPosD().getLonX(), 8.001, 1e-6);
    QVERIFY(p.hasJetway());
    const Parking& q = a->getParkings().at(1);
    COMPARE(q.getNumber(), 5);
    NEAR(q.getPosD().getLatY(), 47.002, 1e-6);
    QVERIFY(!q.hasJetway());
    QVERIFY(q.getAirlineCodes().isEmpty());
    COMPARE(a->getNumParkingGate(), 1);
    COMPARE(a->getNumParkingGaRamp(), 1);
    COMPARE(a->getNumJetway(), 1);
  }

  void taxiVariants_data()
  {
    QTest::addColumn<int>("version");
    QTest::newRow("FSX") << 0;
    QTest::newRow("P3Dv4") << 4;
    QTest::newRow("P3Dv5") << 5;
    QTest::newRow("MSFS") << 6;
  }
  void taxiVariants()
  {
    QFETCH(int, version);
    int pt = version == 5 ? 4 : 0;
    Bytes points;
    points.u16(3);
    points.u8(1).u8(0).u16(0).pos(8.001, 47.001).zero(pt);
    points.u8(2).u8(1).u16(0).pos(8.002, 47.002).zero(pt);
    points.u8(1).u8(0).u16(0).pos(8.003, 47.003).zero(pt);
    Bytes names;
    names.u16(2).txt("", 8).txt("A1", 8);
    Bytes paths;
    paths.u16(3);
    auto path = [&](int from, int to, int type, int name) {
      paths.u16(from).u16(version == 6 ? 0 : to).u8(type | 0x20).u8(name).u8(0x01).u8(4).f(15).f(1000).u32(0);
      if(version == 4) paths.zero(16);
      if(version == 5) paths.zero(20);
      if(version == 6) paths.zero(4).zero(16).zero(6).u16(to);
    };
    path(0, 1, 1, 1);
    path(1, 2, 4, 0);
    path(1, 2, 5, 0); // Closed is not loaded
    int pointId = version == 5 ? 0xac : 0x1a, pathId = version == 0 ? 0x1c : version == 4 ? 0x40 : version == 5 ? 0xae : 0xd4;
    FsPaths::SimulatorType sim = version == 0 ? FsPaths::FSX : version == 4 ? FsPaths::P3D_V4 : version == 5 ? FsPaths::P3D_V5 : FsPaths::MSFS;
    ApHead h = AP;
    h.msfs = version == 6;
    Reader r(bglFile({{0x03, {airport(h, nameRec("T") + mk(pointId, points) + mk(0x1d, names) + mk(pathId, paths))}}}), sim);
    const Airport *a = r->getAirports().first();
    COMPARE(int(a->getTaxiPaths().size()), 2);
    const TaxiPath& t = a->getTaxiPaths().at(0);
    COMPARE(t.getName(), QString("A1"));
    NEAR(t.getWidth(), 15, 1e-4);
    COMPARE(TaxiPath::pathTypeToString(t.getType()), QString("T"));
    QVERIFY(t.isDrawSurface());
    QVERIFY(!t.isDrawDetail());
    NEAR(t.getStartPoint().getPosD().getLonX(), 8.001, 1e-6);
    NEAR(t.getEndPoint().getPosD().getLatY(), 47.002, 1e-6);
    COMPARE(a->getTaxiPaths().at(1).getName(), QString());
  }

  void approachRecord_data()
  {
    QTest::addColumn<int>("variant");
    QTest::newRow("FSX") << 0;
    QTest::newRow("MSFS") << 1;
    QTest::newRow("MSFS 1.16") << 2;
    QTest::newRow("MSFS 1.18") << 3;
  }
  void approachRecord()
  {
    QFETCH(int, variant);
    static const int LEGS[] = {0x2d, 0xe1, 0xec, 0xf4}, MISSED[] = {0x2e, 0xe2, 0xed, 0xf5}, TRANS[] = {0x2f, 0xe3, 0xee, 0xf6};
    Leg iff;
    iff.type = 0x0f; iff.alt = 2; iff.fixv = fix(5, "FINAL"); iff.fixReg = regAp("LS", "LSZT"); iff.alt1 = 1500;
    iff.rec = fix(6, "IAA"); iff.recReg = regAp("LS"); iff.theta = 271.5; iff.rho = 12000; iff.speed = 210; iff.vert = 3;
    Leg cf;
    cf.type = 4; cf.flags = 2 | 1 << 8 | 1 << 10; cf.fixv = fix(9, "RW27"); cf.course = 272; cf.dist = 11112;
    Leg rf;
    rf.type = 0x11; rf.flags = 1; rf.fixv = fix(5, "TURN"); rf.rec = fix(5, "WRONG"); rf.center = fix(5, "CENTR"); rf.centerReg = regAp("LS");
    Leg hm;
    hm.type = 0x0e; hm.flags = 1 << 9; hm.fixv = fix(5, "HOLD"); hm.dist = 1; hm.course = 92;
    Bytes head;
    // No suffix, runway 27R (designator 2), type ILS 4 with GPS overlay, one transition, legs, missed legs
    head.u8(0).u8(27).u8(4 | 2 << 4 | 0x80).u8(1).u8(3).u8(1).u32(fix(5, "FINAL")).u32(regAp("LS", "LSZT")).f(1500).f(272).f(1800);
    Bytes tr;
    tr.u8(1).u8(1).u32(fix(5, "START")).u32(regAp("LS")).f(2100);
    int transId = variant == 0 ? 0x2c : variant == 1 ? 0x2c : 0x49;
    if(variant >= 2)
      tr.zero(8);
    Leg tl;
    tl.type = 0x0f; tl.fixv = fix(5, "START"); tl.fixReg = regAp("LS"); tl.alt1 = 2100;
    QByteArray ap = mk(0x24, head.d + legs(LEGS[variant], {iff, cf, rf}, variant) + legs(MISSED[variant], {hm}, variant) +
                        mk(transId, tr.d + legs(TRANS[variant], {tl}, variant)));
    ApHead h = AP;
    h.msfs = variant > 0;
    Reader r(bglFile({{0x03, {airport(h, nameRec("A") + ap)}}}), variant > 0 ? FsPaths::MSFS : FsPaths::FSX);
    const Airport *a = r->getAirports().first();
    COMPARE(int(a->getApproaches().size()), 1);
    const Approach& p = a->getApproaches().first();
    COMPARE(ap::approachTypeToStr(p.getType()), QString("ILS"));
    COMPARE(p.getRunwayName(), QString("27R"));
    QVERIFY(p.hasGpsOverlay());
    COMPARE(p.getFixIdent(), QString("FINAL"));
    COMPARE(p.getFixRegion(), QString("LS"));
    COMPARE(p.getFixAirportIdent(), QString("LSZT"));
    NEAR(p.getAltitude(), 1500, 1e-3);
    NEAR(p.getMissedAltitude(), 1800, 1e-3);
    COMPARE(int(p.getLegs().size()), 3);
    COMPARE(int(p.getMissedLegs().size()), 1);
    COMPARE(int(p.getTransitions().size()), 1);
    const ApproachLeg& l = p.getLegs().at(0);
    COMPARE(ApproachLeg::legTypeToString(l.getType()), QString("IF"));
    COMPARE(ApproachLeg::altDescriptorToString(l.getAltDescriptor()), QString("+")); // At or above
    COMPARE(l.getRecommendedFixIdent(), QString("IAA"));
    NEAR(l.getTheta(), 271.5, 1e-3);
    NEAR(l.getRho(), 12000, 1e-1);
    if(variant > 0)
    {
      NEAR(l.getSpeedLimit(), 210, 1e-3);
      NEAR(l.getVerticalAngle(), 3, 1e-3);
    }
    const ApproachLeg& c = p.getLegs().at(1);
    COMPARE(ApproachLeg::legTypeToString(c.getType()), QString("CF"));
    COMPARE(ApproachLeg::turnDirToString(c.getTurnDirection()), QString("R"));
    QVERIFY(c.isTrueCourse());
    QVERIFY(c.isFlyover());
    QVERIFY(!c.isTime());
    COMPARE(ApproachLeg::legTypeToString(p.getLegs().at(2).getType()), QString("RF"));
    COMPARE(ApproachLeg::turnDirToString(p.getLegs().at(2).getTurnDirection()), QString("L"));
    COMPARE(p.getLegs().at(2).getRecommendedFixIdent(), QString(variant >= 2 ? "CENTR" : "WRONG"));
    const ApproachLeg& m = p.getMissedLegs().at(0);
    QVERIFY(m.isMissed());
    QVERIFY(m.isTime());
    NEAR(m.getDistOrTime(), 1, 1e-5);
    COMPARE(p.getTransitions().at(0).getTransFixIdent(), QString("START"));
    COMPARE(int(p.getTransitions().at(0).getLegs().size()), 1);
    NEAR(p.getTransitions().at(0).getAltitude(), 2100, 1e-3);
  }

  void dmeTransition()
  {
    Leg l;
    l.type = 1; l.fixv = fix(5, "ARCEN"); l.rec = fix(2, "ZUE"); l.recReg = regAp("LS"); l.rho = 18520; l.theta = 90;
    Bytes tr;
    tr.u8(2).u8(1).u32(fix(5, "ARCST")).u32(regAp("LS")).f(2100).u32(icao("ZUE")).u32(regAp("LS")).i32(90).f(18520);
    Bytes head;
    head.u8('A').u8(9).u8(2).u8(1).u8(1).u8(0).u32(fix(2, "ZUE")).u32(regAp("LS")).f(1500).f(90).f(1800);
    Leg i;
    i.fixv = fix(2, "ZUE");
    Reader r(bglFile({{0x03, {airport(AP, nameRec("A") + mk(0x24, head.d + legs(0x2d, {i}) + mk(0x2c, tr.d + legs(0x2f, {l}))))}}}));
    COMPARE(int(r->getAirports().first()->getApproaches().size()), 1);
    const Transition& t = r->getAirports().first()->getApproaches().first().getTransitions().first();
    COMPARE(Transition::transitionTypeToStr(t.getType()), QString("D"));
    COMPARE(t.getDmeIdent(), QString("ZUE"));
    COMPARE(t.getDmeRegion(), QString("LS"));
    COMPARE(t.getDmeRadial(), 90);
    NEAR(t.getDmeDistance(), 18520, 1e-1);
  }

  void navaids2024()
  {
    // Records of MSFS 2024: 64 bit ident plus four more bytes
    QByteArray vor = mk(0x105, Bytes().u8(3).u8(1).pos(8, 47, 500).i32(113800000).f(100000).f(0).u64(icaoNum("ZUE") << 6).u32(regAp("LS")).
                         zero(4).b(nameRec("Zurich")));
    QByteArray ndb = mk(0x106, Bytes().u16(2).i32(350000).pos(8.1, 47.1, 450).f(50000).f(0).u64(icaoNum("ZN") << 6).u32(regAp("LS")).
                         zero(4).b(nameRec("Zet")));
    Bytes w;
    w.u8(1).u8(1).pos(8.2, 47.2).f(358).u64(icaoNum("ALPHA") << 6).u32(regAp("LS")).zero(4);
    w.u8(2).txt("UN1", 8).u64(icaoNum("BRAVO") << 6).u32(regAp("LS")).zero(4).f(3000).u64(0).u32(0).zero(4).f(0);
    Reader r(bglFile({{0x13, {vor}}, {0x17, {ndb}}, {0x22, {mk(0x108, w)}}}), FsPaths::MSFS_2024);
    COMPARE(int(r->getVors().size()), 1);
    COMPARE(r->getVors().first()->getIdent(), QString("ZUE"));
    COMPARE(r->getVors().first()->getRegion(), QString("LS"));
    COMPARE(r->getVors().first()->getName(), QString("Zurich"));
    COMPARE(r->getVors().first()->getFrequency(), 113800);
    COMPARE(int(r->getNdbs().size()), 1);
    COMPARE(r->getNdbs().first()->getIdent(), QString("ZN"));
    COMPARE(r->getNdbs().first()->getFrequency(), 35000);
    COMPARE(int(r->getWaypoints().size()), 1);
    const Waypoint *wp = r->getWaypoints().first();
    COMPARE(wp->getIdent(), QString("ALPHA"));
    COMPARE(int(wp->getAirways().size()), 1);
    COMPARE(wp->getAirways().first().getAirwayName(), QString("UN1"));
    COMPARE(wp->getAirways().first().getNextWaypoint().getIdent(), QString("BRAVO"));
    QVERIFY(!wp->getAirways().first().hasPreviousWaypoint());
    NEAR(wp->getAirways().first().getNextWaypoint().getMinimumAltitude(), 3000, 1e-3);
  }

  void airwayWaypointAirportIdent()
  {
    // Terminal waypoint of LSZT. Five characters in 21 bits: 38^4 = 2085136 is larger than 2^20
    Bytes w;
    w.u8(1).u8(1).pos(8.2, 47.2).f(0).u32(icao("ALPHA")).u32(regAp("LS", "LSZT"));
    w.u8(1).txt("V1", 8).u32(fix(5, "BRAVO")).u32(regAp("LS", "LSZT")).f(1000).u32(0).u32(0).f(0);
    Reader r(bglFile({{0x22, {mk(0x22, w)}}}));
    const Waypoint *wp = r->getWaypoints().first();
    COMPARE(wp->getAirportIdent(), QString("LSZT"));
    COMPARE(wp->getAirways().first().getNextWaypoint().getIdent(), QString("BRAVO"));
    KNOWN("airwaywaypoint.cpp: airport ident is masked with 20 instead of 21 bits");
    COMPARE(wp->getAirways().first().getNextWaypoint().getAirportIdent(), QString("LSZT"));
  }

  void tacanP3d()
  {
    QByteArray t = mk(0xa0, Bytes().pos(9, 48, 600).i32(57).u8(1 | 2).f(200000).f(0).u32(icao("TAC")).u32(regAp("ED")).b(nameRec("Tacan")));
    Reader r(bglFile({{0xa0, {t}}}), FsPaths::P3D_V5);
    COMPARE(int(r->getTacans().size()), 1);
    COMPARE(r->getTacans().first()->getIdent(), QString("TAC"));
    COMPARE(r->getTacans().first()->getName(), QString("Tacan"));
    NEAR(r->getTacans().first()->getPosition().getPos().getLatY(), 48, 1e-5);
  }

  void vorMsfsFlags_data()
  {
    QTest::addColumn<int>("flags");
    QTest::addColumn<bool>("dme");
    QTest::addColumn<bool>("tacan");
    QTest::addColumn<bool>("vortac");
    QTest::newRow("VOR") << 1 << false << false << false;
    QTest::newRow("DME") << 0 << true << false << false;
    QTest::newRow("TACAN") << 2 << false << true << false;
    QTest::newRow("VORTAC") << 3 << false << false << true;
  }
  void vorMsfsFlags()
  {
    QFETCH(int, flags);
    QByteArray vor = mk(0x13, Bytes().u8(1).u8(flags).pos(8, 47, 500).i32(113800000).f(1).f(0).u32(icao("ZUE")).u32(regAp("LS")));
    Reader r(bglFile({{0x13, {vor}}}), FsPaths::MSFS);
    COMPARE(int(r->getVors().size()), 1);
    QFETCH(bool, dme);
    QFETCH(bool, tacan);
    QFETCH(bool, vortac);
    COMPARE(r->getVors().first()->isDmeOnly(), dme);
    COMPARE(r->getVors().first()->isTacan(), tacan);
    COMPARE(r->getVors().first()->isVortac(), vortac);
  }

  void deleteRecord()
  {
    Bytes d;
    // All flags: approaches 1, aprons 4, coms 8, helipads 0x10, runways 0x20, starts 0x40, taxiways 0x80
    d.u16(0x01 | 0x20).u8(1).u8(1).u8(1).u8(0);
    d.u8(4).u8(9).u8(27).u8(1 | 2 << 4);
    d.u8(9).u8(1 | 1 << 4).u8(0).u8(0);
    d.u32(6u << 28 | 118100000u);
    Reader r(bglFile({{0x03, {airport(AP, nameRec("D") + mk(0x33, d))}}}));
    const Airport *a = r->getAirports().first();
    COMPARE(int(a->getDeleteAirports().size()), 1);
    const DeleteAirport& x = a->getDeleteAirports().first();
    COMPARE(int(x.getFlags()), 0x21);
    COMPARE(x.getDeleteRunways().first().getPrimaryName(), QString("09L"));
    COMPARE(x.getDeleteRunways().first().getSecondaryName(), QString("27R"));
    COMPARE(int(x.getDeleteStarts().first().getRunwayNumber()), 9);
    COMPARE(int(x.getDeleteComs().size()), 1);
  }

  void namelist()
  {
    // Six counts and six offsets followed by the lists
    auto list = [](const QList<QByteArray>& names) {
      Bytes idx, txt;
      for(const QByteArray& n : names) { idx.i32(int(txt.d.size())); txt.b(n).zero(1); }
      return idx.d + txt.d;
    };
    QList<QByteArray> lists{list({"Europe"}), list({"", "Schweiz"}), list({"", "Zug", "Bern"}), list({"Genf", "Z\xfcrich"}), list({"One", "Kloten"})};
    lists.append(Bytes().u8(0).u8(1).u16(2 << 4).u16(1).u16(1).u32(icao("LSZT")).u32(icao("LS")).u32(0).d);
    Bytes b;
    b.u16(1).u16(2).u16(3).u16(2).u16(2).u16(1);
    int off = 6 + 12 + 24;
    for(const QByteArray& l : lists) { b.i32(off); off += int(l.size()); }
    for(const QByteArray& l : lists) b.b(l);
    Reader r(bglFile({{0x27, {mk(0x27, b)}}}));
    COMPARE(int(r->getNamelists().size()), 1);
    const NamelistEntry& e = r->getNamelists().first()->getNameList().first();
    COMPARE(e.getRegionName(), QString("Europe"));
    COMPARE(e.getCountryName(), QString("Schweiz"));
    COMPARE(e.getStateName(), QString("Bern"));
    COMPARE(e.getCityName(), QString::fromUtf8("Zürich"));
    COMPARE(e.getAirportName(), QString("Kloten"));
    COMPARE(e.getAirportIdent(), QString("LSZT"));
    COMPARE(e.getRegionIdent(), QString("LS"));
  }

  /* Boundary section has nodes of a tree: offset, count, offset, flag. Records follow */
  static QByteArray boundaryFile(const QList<QByteArray>& records, int dummyNodes, int sectionShift = 0)
  {
    Q_UNUSED(sectionShift)
    int nodes = 1 + dummyNodes;
    quint32 first = 0x38 + 20, data = first + 16 * quint32(nodes);
    Bytes h;
    h.u32(0x19920201).u32(0x38).u32(0).u32(0x01d5c000).u32(0x08051803).u32(1).zero(32);
    h.u32(0x20).u32(1).u32(quint32(nodes)).u32(first).u32(16 * quint32(nodes));
    for(int i = 0; i < nodes; i++)
      h.u32(data).u32(quint32(records.size())).u32(data).u32(1);
    for(const QByteArray& r : records)
      h.b(r);
    return h.d;
  }
  static QByteArray boundary(const QByteArray& name, const QByteArray& com = QByteArray(), int id = 0x20)
  {
    Bytes b;
    // Class C, minimum above ground, maximum mean sea level
    b.u8(4).u8(2 | 1 << 4).pos(7.9, 46.9, 304.8).pos(8.1, 47.1, 3048);
    if(id != 0x20)
      b.zero(20);
    if(!com.isEmpty())
      b.b(mk(0x12, Bytes().u16(8).i32(119700000).b(com).zero(1)));
    b.b(mk(0x19, Bytes().b(name).zero(1)));
    b.b(mk(0x21, Bytes().u16(4).u16(1).lat(46.9).lon(7.9).u16(2).lat(46.9).lon(8.1).u16(2).lat(47.1).lon(8.1).u16(2).lat(47.1).lon(7.9)));
    return mk(id, b);
  }

  void boundaryRecord()
  {
    Reader r(boundaryFile({boundary("Zurich TMA", "Zurich Approach"), boundary("Second")}, 20));
    COMPARE(int(r->getBoundaries().size()), 2);
    const Boundary *b = r->getBoundaries().first();
    COMPARE(b->getName(), QString("Zurich TMA"));
    COMPARE(Boundary::boundaryTypeToStr(b->getType()), QString("CC"));
    COMPARE(Boundary::altTypeToStr(b->getMinAltType()), QString("AGL"));
    COMPARE(Boundary::altTypeToStr(b->getMaxAltType()), QString("MSL"));
    NEAR(b->getMinPosition().getAltitude(), 304.8, 1e-3);
    NEAR(b->getMaxPosition().getAltitude(), 3048, 1e-3);
    QVERIFY(b->hasCom());
    COMPARE(b->getComFrequency(), 119700);
    COMPARE(b->getComName(), QString("Zurich Approach"));
    COMPARE(int(b->getSegments().size()), 4);
    NEAR(b->getSegments().at(2).getPosition().getLatY(), 47.1, 1e-5);
    QVERIFY(!r->getBoundaries().last()->hasCom());
  }

  void boundarySmallFile()
  {
    // File with only one tree node
    Reader r(boundaryFile({boundary("Small")}, 0));
    KNOWN("bglfile.cpp readBoundaryRecords(): loop end is calculated from the section header instead of the first node");
    COMPARE(int(r->getBoundaries().size()), 1);
  }

  void boundaryText()
  {
    Reader r(boundaryFile({boundary("Z\xfcrich", "Z\xfcrich Info")}, 20));
    COMPARE(r->getBoundaries().first()->getName(), QString::fromUtf8("Zürich"));
    KNOWN("boundary.cpp: condition for the encoding is inverted, FSX and P3D text is Latin1 but read as UTF-8");
    COMPARE(r->getBoundaries().first()->getComName(), QString::fromUtf8("Zürich Info"));
    Reader m(boundaryFile({boundary("Z\xc3\xbcrich", "Z\xc3\xbcrich Info")}, 20), FsPaths::MSFS);
    COMPARE(m->getBoundaries().first()->getComName(), QString::fromUtf8("Zürich Info"));
    KNOWN("boundary.cpp: name is always read as Latin1 but MSFS uses UTF-8");
    COMPARE(m->getBoundaries().first()->getName(), QString::fromUtf8("Zürich"));
  }

  void marker()
  {
    QByteArray m = mk(0x18, Bytes().u8(128).u8(2).pos(8.1, 47, 350).u32(icao("OM")).u32(0));
    Reader r(bglFile({{0x18, {m}}}));
    COMPARE(int(r->getMarker().size()), 1);
    COMPARE(r->getMarker().first()->getIdent(), QString("OM"));
    COMPARE(Marker::markerTypeToStr(r->getMarker().first()->getType()), QString("OUTER"));
    // One byte for a circle of 256 steps
    NEAR(r->getMarker().first()->getHeading(), 180, 1.);
  }
};
int runBglTest(int c, char **v) { BglTest t; return QTest::qExec(&t, c, v); }
#include "bgltest.moc"
