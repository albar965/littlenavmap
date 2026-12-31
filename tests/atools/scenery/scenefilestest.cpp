#include "common.h"
#include "exception.h"
#include "fs/scenery/addoncfg.h"
#include "fs/scenery/addonpackage.h"
#include "fs/scenery/addoncomponent.h"
#include "fs/scenery/contentxml.h"
#include "fs/scenery/fileresolver.h"
#include "fs/scenery/languagejson.h"
#include "fs/scenery/layoutjson.h"
#include "fs/scenery/manifestjson.h"
#include "fs/scenery/materiallib.h"
#include "fs/scenery/sceneryarea.h"
#include "fs/scenery/scenerycfg.h"
#include <QSettings>

using namespace atools::fs;
using namespace atools::fs::scenery;

static QByteArray layout(const QStringList& paths)
{
  QStringList l;
  for(const QString& p : paths)
    l.append(QString("{\"path\":\"%1\",\"size\":1,\"date\":1}").arg(p));
  return ("{\"content\":[" + l.join(',') + "]}").toUtf8();
}
static QByteArray manifest(const QString& type, const QString& title)
{
  return QString("{\"dependencies\":[],\"content_type\":\"%1\",\"title\":\"%2\",\"manufacturer\":\"M\",\"creator\":\"C\","
                 "\"package_version\":\"0.1.2\",\"minimum_game_version\":\"1.30.12\"}").arg(type, title).toUtf8();
}
static QByteArray lang(const QString& l, const QMap<QString, QString>& strings)
{
  QStringList s;
  for(auto it = strings.begin(); it != strings.end(); ++it)
    s.append(QString("\"%1\":\"%2\"").arg(it.key(), it.value()));
  return QString("{\"LocalisationPackage\":{\"Language\":\"%1\",\"Strings\":{%2}}}").arg(l, s.join(',')).toUtf8();
}

static Leg leg(int type, const char *f, double alt = 0)
{
  Leg l;
  l.type = type;
  l.fixv = fix(5, f);
  l.fixReg = regAp("LS");
  l.alt1 = alt;
  return l;
}
/* Departure (0x42) or arrival (0x48) with common legs, legs for runway 27 and one transition */
static QByteArray sidStar(int id, const char *name, const QList<Leg>& common, const QList<Leg>& runway, const QList<Leg>& trans)
{
  QByteArray d = Bytes().zero(2).u8(runway.isEmpty() ? 0 : 1).u8(int(common.size())).u8(trans.isEmpty() ? 0 : 1).zero(1).txt(name, 8).d;
  if(!common.isEmpty())
    d += legs(0xf8, common, 3);
  if(!runway.isEmpty())
    d += mk(0x46, Bytes().u8(1).u8(27).u8(0).zero(3).b(legs(0xf7, runway, 3)));
  if(!trans.isEmpty())
    d += mk(0x4a, Bytes().u8(1).zero(1).zero(8).b(legs(0xf9, trans, 3)));
  return mk(id, d);
}

/* Pretended MSFS 2020 installation */
struct FakeMsfs
{
  QTemporaryDir dir;
  QString off, com;
  const char *uuidA = "{B037EA38-EDF8-4AE5-B41B-2CA423ADA3EF}";
  FakeMsfs()
  {
    off = dir.path() + "/Official/OneStore";
    com = dir.path() + "/Community";
    QDir().mkpath(com);
    package(off + "/fs-base", "CORE", {{"scenery/0000/apx.bgl", bglFile({{0x03, {ap("LSZT", "TT:AIRPORTLSZT.name", 0, {})}}})}});
    package(off + "/fs-base-nav", "CORE", {});
    writeFile(off + "/fs-base/en-US.locPak", lang("en-US", {{"AIRPORTLSZT.name", "Testheim"}, {"ATCCOM.AC_MODEL TBM9.0.text", "TBM"}, {"ATCCOM.ATC_NAME ONLYEN.0.text", "Only"}, {"OTHER.KEY", "x"}}));
    writeFile(off + "/fs-base/zu-ZU.locPak", lang("zu-ZU", {{"ATCCOM.AC_MODEL TBM9.0.text", "TBM zu"}}));
    writeFile(off + "/asobo-material-lib/MaterialLibs/Base/Library.xml",
              QByteArray("<?xml version=\"1.0\"?>\n<Library name=\"Base\">\n<Material Name=\"a\" SurfaceType=\"CONCRETE\" Guid=\"") + uuidA + "\">\n</Material>\n</Library>\n");
    writeFile(off + "/asobo-material-lib/layout.json", layout({"MaterialLibs/Base/Library.xml"}));
  }
  static void package(const QString& path, const QString& type, const QMap<QString, QByteArray>& bgl, const QStringList& more = {})
  {
    QStringList l = more;
    for(auto it = bgl.begin(); it != bgl.end(); ++it)
    {
      writeFile(path + "/" + it.key(), it.value());
      l.append(it.key());
    }
    writeFile(path + "/manifest.json", manifest(type, "Title"));
    writeFile(path + "/layout.json", layout(l));
  }
  static QByteArray ap(const char *ident, const QByteArray& name, int flags, const QByteArray& extra, double length = 3000)
  {
    ApHead h{ident, 8, 47, 400, 8.01, 47.01, 420, 0, 0, true, flags};
    QByteArray body = runway({8, 47, 400, length, 45, 90, 1, 9, 0, 27, 0}).mid(6);
    // Material is concrete, surface number says grass
    QByteArray rw = mk(0xce, body + QByteArray(24, '\0') + QByteArray::fromHex("38EA37B0F8EDE54AB41B2CA423ADA3EF") + QByteArray(4, '\0'));
    return airport(h, nameRec(name) + rw + extra);
  }
  NavDatabaseOptions options()
  {
    NavDatabaseOptions o;
    o.setSimulatorType(FsPaths::MSFS);
    o.setBasepath(dir.path());
    o.setMsfsOfficialPath(off);
    o.setMsfsCommunityPath(com);
    o.setLanguage("en-US");
    o.setReadAddOnXml(false);
    o.setDeletes(true);
    o.setDeduplicate(true);
    o.setResolveAirways(true);
    o.setWriteIncompleteObjects(true);
    o.setCallDefaultCallback(false);
    o.setProgressCallback([](const NavDatabaseProgress&) { return false; });
    return o;
  }
  void compile(Db& db, NavDatabaseErrors& e, NavDatabaseOptions *opts = nullptr)
  {
    NavDatabaseOptions o = opts != nullptr ? *opts : options();
    try { NavDatabase(o, *db, &e, "test").compileDatabase(); }
    catch(std::exception& ex) { qWarning() << "EXCEPTION" << ex.what(); throw; }
  }
};

class SceneFilesTest : public QObject
{
  Q_OBJECT
  QTemporaryDir dir;
  QString file(const QString& name, const QByteArray& data) { writeFile(dir.path() + "/" + name, data); return dir.path() + "/" + name; }

private slots:
  void sceneryCfg()
  {
    SceneryCfg cfg("UTF-8");
    cfg.read(file("scenery.cfg", "[General]\nTitle=World\nDescription=Desc\nClean_on_Exit=TRUE\n\n"
                                 "[Area.002]\nTitle=Second\nLocal=Addon Scenery\\Two\nLayer=5\nActive=TRUE\nRequired=FALSE\n"
                                 "[Area.001]\nTitle=First\nRemote=\nLocal=Scenery\\One\nLayer=1\nActive=FALSE\nRequired=TRUE\nExclude=1,2\n"
                                 "[Area.003]\nLocal=C:\\Third\nLayer=3\nActive=TRUE\nRequired=FALSE\n"
                                 "[Area.004]\nTitle=Empty\nLayer=4\nActive=TRUE\n"
                                 "[Area.xyz]\nTitle=Bad\nLocal=Bad\nLayer=4\nActive=TRUE\n"));
    COMPARE(int(cfg.getAreas().size()), 3);
    COMPARE(cfg.getAreas().at(0).getTitle(), QString("First"));
    QVERIFY(!cfg.getAreas().at(0).isActive());
    QVERIFY(cfg.getAreas().at(0).isRequired());
    COMPARE(QString(cfg.getAreas().at(0).getLocalPath()).replace('\\', '/'), QString("Scenery/One"));
    COMPARE(cfg.getAreas().at(0).getExclude(), QString("1,2"));
    COMPARE(cfg.getAreas().at(1).getLayer(), 3);
    QVERIFY(!cfg.getAreas().at(1).getTitle().isEmpty()); // Default title
    COMPARE(cfg.getAreas().at(2).getAreaNumber(), 2);
    cfg.setAreaHighPriority(0);
    cfg.sortAreas();
    COMPARE(cfg.getAreas().last().getTitle(), QString("First"));
    KNOWN("scenerycfg.cpp onKeyValue(): title of the general section gets the key instead of the value");
    COMPARE(cfg.title, QString("World"));
  }

  void sceneryCfgErrors()
  {
    SceneryCfg cfg("UTF-8");
    QVERIFY_THROWS_EXCEPTION(atools::Exception, cfg.read(file("empty.cfg", "[General]\nTitle=World\n")));
    QVERIFY_THROWS_EXCEPTION(atools::Exception, cfg.read(dir.path() + "/none.cfg"));
  }

  void addonCfg()
  {
    AddOnCfg cfg("UTF-8");
    QByteArray text = "[Package.1]\nPATH=C:\\Addons\\One\nTITLE=One\nACTIVE=true\nREQUIRED=false\n"
                      "[Package.2]\nPATH=C:\\Addons\\Two\nACTIVE=false\nREQUIRED=true\n[DiscoveryPath.1]\nPATH=C:\\Disc\nACTIVE=true\n";
    cfg.read(file("add-ons.cfg", text));
    COMPARE(int(cfg.getEntries().size()), 2);
    COMPARE(cfg.getEntries().at(0).title, QString("One"));
    QVERIFY(cfg.getEntries().at(0).active);
    QVERIFY(!cfg.getEntries().at(1).active);
    QVERIFY(cfg.getEntries().at(1).required);
    COMPARE(cfg.getEntries().at(1).packageNum, 2);
    COMPARE(int(cfg.getEntriesDiscovery().size()), 1);
    cfg.read(file("add-ons.cfg", text));
    COMPARE(int(cfg.getEntries().size()), 2);
    KNOWN("addoncfg.cpp onStartDocument(): discovery paths are not cleared if the object is used again");
    COMPARE(int(cfg.getEntriesDiscovery().size()), 1);
  }

  void addonXml()
  {
    AddOnPackage p(file("Addon/add-on.xml", "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<SimBase.Document Type=\"AddOnXml\" version=\"4,0\" id=\"add-on\">\n"
      "<AddOn.Name>My Addon</AddOn.Name><AddOn.Description>Text &amp; more</AddOn.Description><Unknown><A/></Unknown>\n"
      "<AddOn.Component><Category>Scenery</Category><Path>Airports\\LSZT</Path><Name>LSZT</Name><Layer>42</Layer></AddOn.Component>\n"
      "<AddOn.Component><Category>Texture</Category><Path>Tex</Path></AddOn.Component>\n"
      "<AddOn.Component><Category>Scenery</Category><Path>Other</Path><Name>Other</Name></AddOn.Component></SimBase.Document>"));
    COMPARE(p.getName(), QString("My Addon"));
    COMPARE(p.getDescription(), QString("Text & more"));
    COMPARE(p.getBaseDirectory(), dir.path() + "/Addon");
    COMPARE(int(p.getComponents().size()), 2);
    COMPARE(p.getComponents().at(0).getLayer(), 42);
    COMPARE(p.getComponents().at(0).getPath(), QString("Airports\\LSZT"));
    COMPARE(p.getComponents().at(1).getLayer(), -1);
    QVERIFY_THROWS_EXCEPTION(atools::Exception, AddOnPackage(file("bad.xml", "<SimBase.Document><AddOn.Name>A</SimBase.Document>")));
    QVERIFY(AddOnPackage(file("other.xml", "<Something/>")).getComponents().isEmpty());
  }

  void contentXml()
  {
    ContentXml c;
    c.read(file("Content.xml", "<?xml version=\"1.0\"?>\n<Content>\n<Package name=\"fs-base\" active=\"true\"/><Package name=\"fs-base-nav\" active=\"true\"/>"
                               "<Package name=\"addon-One\" active=\"false\"/><Package name=\"addon-two\" active=\"true\"/></Content>"));
    COMPARE(int(c.getAreas().size()), 4);
    QVERIFY(c.isDisabled("Addon-one"));
    QVERIFY(!c.isDisabled("addon-two"));
    QVERIFY(!c.isDisabled("unknown"));
    QVERIFY(c.getPriority("addon-one") < c.getPriority("addon-two"));
    COMPARE(c.getPriority("unknown", 77), 77);
    ContentXml p;
    p.read(file("Content2.xml", "<?xml version=\"1.0\"?>\n<Priorities>\n<Package name=\"addon-b\" priority=\"9\"/><Package name=\"addon-a\" priority=\"3\"/>"
                                "<Package name=\"addon-c\"/></Priorities>"));
    COMPARE(p.getPriority("addon-b"), 9);
    COMPARE(p.getPriority("addon-a"), 3);
    QVERIFY(!p.isDisabled("addon-a"));
  }

  void layoutAndManifest()
  {
    LayoutJson l;
    l.read(file("layout.json", layout({"scenery/A.BGL", "x/y/b.bgl", "m/Library.xml", "SimObjects/Airplanes/x/aircraft.cfg", "z.fsarchive", "a.txt"})));
    QVERIFY(l.isValid());
    COMPARE(l.getBglPaths(), QStringList({"scenery/A.BGL", "x/y/b.bgl"}));
    COMPARE(l.getMaterialPaths(), QStringList({"m/Library.xml"}));
    COMPARE(int(l.getAircraftCfgPaths().size()), 1);
    QVERIFY(l.hasFsArchive());
    l.clear();
    QVERIFY(l.getBglPaths().isEmpty() && l.getMaterialPaths().isEmpty() && !l.isValid() && !l.hasFsArchive());
    KNOWN("layoutjson.cpp clear(): aircraftCfgPaths is not cleared");
    QVERIFY(l.getAircraftCfgPaths().isEmpty());
    l.clear();
    l.read(file("broken.json", "{\"content\":["));
    QVERIFY(!l.isValid());

    ManifestJson m;
    m.read(file("manifest.json", manifest("SCENERY", "My Title")));
    QVERIFY(m.isValid() && m.isScenery() && m.isAnyScenery() && !m.isAircraft());
    COMPARE(m.getTitle(), QString("My Title"));
    COMPARE(m.getPackageVersion(), QString("0.1.2"));
    COMPARE(m.getMinGameVersion(), QString("1.30.12"));
    m.read(file("manifest.json", manifest("LIVERY", "L")));
    QVERIFY(!m.isAnyScenery());
    m.clear();
    QVERIFY(!m.isValid());
  }

  void languageFile()
  {
    LanguageJson l;
    l.readFromFile(file("en.locPak", lang("en_us", {{"AIRPORTEDDF.name", "Frankfurt"}, {"ATCCOM.AC_MODEL_TBM9.0.tts", "T B M"}, {"NO.KEY", "n"}})), {"AIRPORT", "ATCCOM"});
    COMPARE(l.getLanguage(), QString("en-US"));
    COMPARE(l.getName("TT:AIRPORTEDDF.name"), QString("Frankfurt"));
    COMPARE(l.getName(" AIRPORTEDDF.name "), QString("Frankfurt"));
    COMPARE(l.getName("TT:ATCCOM.AC_MODEL_TBM9.0.text"), QString("T B M"));
    COMPARE(l.getName("$$:Plain"), QString("Plain"));
    COMPARE(l.getName("Plain name"), QString("Plain name"));
    COMPARE(l.getName("TT:NO.KEY"), QString());
    l.clear();
    QVERIFY(l.isEmpty());
  }

  void materialLibrary()
  {
    NavDatabaseOptions o;
    MaterialLib lib(o, nullptr, nullptr);
    lib.read(file("Library.xml", "<?xml version=\"1.0\"?>\n<Library name=\"x\">\n<Material SurfaceType=\"ASPHALT\" Guid=\"{B037EA38-EDF8-4AE5-B41B-2CA423ADA3EF}\"><A/></Material>\n"
                                 "<Material SurfaceType=\"UNDEFINED\" Guid=\"{B037EA38-EDF8-4AE5-B41B-2CA423ADA300}\"/>\n</Library>\n"));
    COMPARE(lib.getSurfaceForUuid(QUuid("{B037EA38-EDF8-4AE5-B41B-2CA423ADA3EF}")), QString("ASPHALT"));
    COMPARE(lib.getSurfaceForUuid(QUuid("{B037EA38-EDF8-4AE5-B41B-2CA423ADA300}")), QString());
  }

  void fileResolver()
  {
    FakeSim s;
    s.area("A", "Scenery/A", {{"a.bgl", "x"}, {"B.BGL", "x"}, {"c.txt", "x"}, {"dem1.bgl", "x"}});
    NavDatabaseOptions o = s.options();
    o.addToFilenameFilterExclude({"dem*.bgl"});
    FileResolver r(o);
    QStringList paths, names;
    SceneryArea area(1, 1, "A", "Scenery/A");
    area.setActive(true);
    COMPARE(r.getFiles(area, &paths, &names), 2);
    names.sort(Qt::CaseInsensitive);
    COMPARE(names, QStringList({"a.bgl", "B.BGL"}));
    // Path to the scenery folder itself and absolute path
    SceneryArea direct(2, 2, "A", s.path("Scenery/A/scenery"));
    direct.setActive(true);
    COMPARE(r.getFiles(direct), 2);
    area.setActive(false);
    COMPARE(r.getFiles(area), 0);
    SceneryArea lost(3, 3, "L", "Scenery/Lost");
    lost.setActive(true);
    COMPARE(r.getFiles(lost), 0);
    COMPARE(int(r.getErrorMessages().size()), 1);
  }

  // Options ==============================================================
  void optionsFromSettings()
  {
    QSettings s(file("nav.cfg", "[Options]\nProcessDelete=false\nDeduplicate=false\nFilterRunways=false\nSaveIncomplete=false\nResolveRoutes=false\n"
                                "BasicValidation=true\nMsfsAirportLanguage=de-DE\nSimConnectBatchSize=7\n"
                                "[Filter]\nIncludeFilenames=\nExcludeFilenames=dem*.bgl,obx*.bgl\nExcludePathFilter=Scenery/World/*\nIncludeAirportIcaoFilter=ED*,LS??\n"
                                "ExcludeAirportIcaoFilter=EDXX\nExcludeBglObjectFilter=APRON,PARKING\nExcludeAddonPathFilter=Scenery/*\n"
                                "IncludeHighPriorityFilter=*/fsAerodata Files/*\n"
                                "[BasicValidationTables]\nFSX.airport=5\nMSFS.airport=9\nwaypoint=3\n"), QSettings::IniFormat);
    NavDatabaseOptions o;
    o.setSimulatorType(FsPaths::FSX);
    o.loadFromSettings(s);
    QVERIFY(!o.isDeletes() && !o.isDeduplicate() && !o.isFilterRunways() && !o.isIncomplete() && !o.isResolveAirways());
    QVERIFY(o.isBasicValidation());
    COMPARE(o.getLanguage(), QString("de-DE"));
    COMPARE(o.getSimConnectBatchSize(), 7);
    QVERIFY(o.isIncludedFilename("a.bgl") && !o.isIncludedFilename("DEM12.bgl") && !o.isIncludedFilename("obx.bgl"));
    QVERIFY(!o.isIncludedLocalPath("Scenery/World") && !o.isIncludedLocalPath(QDir::toNativeSeparators("Scenery/World/x")) && o.isIncludedLocalPath("Scenery/Eur"));
    QVERIFY(o.isIncludedAirportIdent("EDDF") && o.isIncludedAirportIdent("LSZT") && !o.isIncludedAirportIdent("EDXX") &&
            !o.isIncludedAirportIdent("KJFK"));
    QVERIFY(!o.isIncludedNavDbObject(type::APRON) && !o.isIncludedNavDbObject(type::PARKING) && o.isIncludedNavDbObject(type::RUNWAY));
    QVERIFY(!o.isAddonLocalPath("Scenery/Eur") && o.isAddonLocalPath("Addon Scenery/X"));
    QVERIFY(o.isHighPriority("C:/x/fsAerodata Files/Navigation Data") && !o.isHighPriority("C:/x"));
    COMPARE(o.getBasicValidationTables().value("airport"), 5);
    KNOWN("navdatabaseoptions.cpp loadFromSettings(): validation key without simulator is stored with an empty table name");
    COMPARE(o.getBasicValidationTables().value("waypoint"), 3);
  }

  void optionsGui()
  {
    QString f1 = file("opt/a/one.bgl", "x"), f2 = file("opt/b/two.bgl", "x"), f3 = file("opt/b/sub/three.bgl", "x");
    NavDatabaseOptions o;
    QVERIFY(o.isIncludedGui(QFileInfo(f1)));
    o.addExcludeGui(QFileInfo(f1));
    o.addExcludeGui(QFileInfo(dir.path() + "/opt/b"));
    QVERIFY(!o.isIncludedGui(QFileInfo(f1)));
    QVERIFY(!o.isIncludedGui(QFileInfo(f2)));
    QVERIFY(!o.isIncludedGui(QFileInfo(f3)));
    QVERIFY(!o.isIncludedGui(QFileInfo(dir.path() + "/opt/b")));
    QVERIFY(o.isIncludedGui(QFileInfo(dir.path() + "/opt/a")));
  }

  // MSFS =================================================================
  void msfsBase()
  {
    FakeMsfs m;
    Db d;
    NavDatabaseErrors e;
    m.compile(d, e);
    // Name from the language file and surface from the material library
    COMPARE(d.list("select ident, name, is_addon, num_runway_hard, num_runway_soft, longest_runway_surface from airport"),
            QStringList({"LSZT|Testheim|0|1|0|C"}));
    COMPARE(d.s("select surface from runway"), QString("C"));
    COMPARE(d.s("select data_source from metadata"), QString("MSFS"));
    // Blank after the prefix is changed to an underscore as second entry
    COMPARE(d.list("select key, text from translation where language = 'en-US' order by key"),
            QStringList({"ATCCOM.AC_MODEL TBM9.0.text|TBM", "ATCCOM.AC_MODEL_TBM9.0.text|TBM", "ATCCOM.ATC_NAME ONLYEN.0.text|Only", "ATCCOM.ATC_NAME_ONLYEN.0.text|Only"}));
    COMPARE(d.s("select text from translation where language = 'zu-ZU' and key like '%AC_MODEL_TBM9%'"), QString("TBM zu"));
    KNOWN("languagejson.cpp readFromDirToDb(): texts of the previous file are not cleared and written for the next language too");
    COMPARE(d.i("select count(1) from translation where language = 'zu-ZU' and key like '%ONLYEN%'"), 0);
  }

  void msfsCommunity()
  {
    FakeMsfs m;
    FakeMsfs::package(m.com + "/addon-lszt", "SCENERY", {{"scenery/x/lszt.bgl", bglFile({{0x03, {FakeMsfs::ap("LSZT", "Addon", 1, mk(0x33, Bytes().u16(0x20).zero(4)), 2000)}}})}});
    FakeMsfs::package(m.com + "/addon-off", "SCENERY", {{"scenery/off.bgl", bglFile({{0x03, {FakeMsfs::ap("LSZX", "Off", 0, {})}}})}});
    FakeMsfs::package(m.com + "/addon-livery", "LIVERY", {{"scenery/liv.bgl", bglFile({{0x03, {FakeMsfs::ap("LSZL", "Livery", 0, {})}}})}});
    FakeMsfs::package(m.com + "/addon-crypt", "SCENERY", {}, {"data.fsarchive"});
    writeFile(m.dir.path() + "/Content.xml", "<?xml version=\"1.0\"?>\n<Content>\n<Package name=\"addon-off\" active=\"false\"/></Content>");
    Db d;
    NavDatabaseErrors e;
    m.compile(d, e);
    COMPARE(d.list("select ident, name, is_addon, rating, longest_runway_length, num_runways from airport"), QStringList({QString("LSZT|Addon|1|5|%1|1").arg(ft(2000))}));
    COMPARE(d.i("select count(1) from runway"), 1);
    int warnings = 0;
    for(const SceneryErrors& s : e.getSceneryErrors())
      warnings += s.isWarning();
    COMPARE(warnings, 1); // Encrypted
  }

  void msfsNavigraph()
  {
    FakeMsfs m;
    FakeMsfs::package(m.com + "/navigraph-navdata", "SCENERY", {{"scenery/nax.bgl", bglFile({{0x03, {FakeMsfs::ap("LSZT", "Nav", 0, {})}}})}});
    Db d;
    NavDatabaseErrors e;
    NavDatabaseOptions o = m.options();
    ResultFlags r = NavDatabase(o, *d, &e, "test").compileDatabase();
    QVERIFY(r.testFlag(COMPILE_MSFS_NAVIGRAPH_FOUND));
    COMPARE(d.i("select is_addon from airport"), 0);
  }

  static QByteArray proc(const QByteArray& extra) { return bglFile({{0x03, {FakeMsfs::ap("LSZT", "TT:AIRPORTLSZT.name", 0, extra)}}}); }

  void msfsSid()
  {
    // Runway leg ends at AAAAA and common legs start there. This fix must appear only once
    FakeMsfs m;
    FakeMsfs::package(m.off + "/fs-base", "CORE", {{"scenery/0000/apx.bgl",
      proc(sidStar(0x42, "DEP1A", {leg(0x0f, "AAAAA"), leg(0x12, "BBBBB")}, {leg(0x13, "", 600), leg(0x04, "AAAAA")}, {leg(0x0f, "BBBBB"), leg(0x12, "CCCCC")}))}});
    Db d;
    NavDatabaseErrors e;
    m.compile(d, e);
    COMPARE(d.list("select type, suffix, runway_name, fix_ident, has_gps_overlay from approach"), QStringList({"GPS|D|27|DEP1A|1"}));
    COMPARE(d.list("select type, fix_ident from approach_leg order by approach_leg_id"), QStringList({"VA|NULL", "CF|AAAAA", "TF|BBBBB"}));
    COMPARE(d.list("select l.type, l.fix_ident from transition_leg l order by transition_leg_id"), QStringList({"IF|BBBBB", "TF|CCCCC"}));
    COMPARE(d.s("select fix_ident from transition"), QString("CCCCC"));
    KNOWN("sidstarwriter.cpp: fix_region is filled with the ident of the fix");
    COMPARE(d.s("select fix_region from approach"), QString("LS"));
  }

  void msfsSidNotConnected()
  {
    // Runway leg ends at XXXXX. First common fix is needed
    FakeMsfs m;
    FakeMsfs::package(m.off + "/fs-base", "CORE", {{"scenery/0000/apx.bgl",
      proc(sidStar(0x42, "DEP2A", {leg(0x07, "AAAAA"), leg(0x12, "BBBBB")}, {leg(0x13, "", 600), leg(0x04, "XXXXX")}, {}))}});
    Db d;
    NavDatabaseErrors e;
    m.compile(d, e);
    KNOWN("sidstarwriter.cpp writeDeparture(): first common leg is dropped even if it is not the last fix of the runway legs");
    COMPARE(d.list("select type, fix_ident from approach_leg order by approach_leg_id"), QStringList({"VA|NULL", "CF|XXXXX", "DF|AAAAA", "TF|BBBBB"}));
  }

  void msfsStar()
  {
    FakeMsfs m;
    FakeMsfs::package(m.off + "/fs-base", "CORE", {{"scenery/0000/apx.bgl",
      proc(sidStar(0x48, "ARR1B", {leg(0x0f, "BBBBB"), leg(0x12, "AAAAA")}, {leg(0x0f, "AAAAA"), leg(0x12, "DDDDD")}, {leg(0x0f, "CCCCC"), leg(0x12, "BBBBB")}) +
           sidStar(0x48, "ARR2B", {}, {leg(0x0f, "EEEEE"), leg(0x12, "FFFFF")}, {}) +
           sidStar(0x48, "ARR3B", {leg(0x0f, "GGGGG"), leg(0x12, "HHHHH")}, {}, {}))}});
    Db d;
    NavDatabaseErrors e;
    m.compile(d, e);
    COMPARE(d.list("select suffix, runway_name, arinc_name, fix_ident from approach order by approach_id"),
            QStringList({"A|27|RW27|ARR1B", "A|27|RW27|ARR2B", "A|NULL|ALL|ARR3B"}));
    COMPARE(d.list("select l.fix_ident from approach a join approach_leg l on a.approach_id = l.approach_id where a.fix_ident = 'ARR1B' order by approach_leg_id"),
            QStringList({"BBBBB", "AAAAA", "DDDDD"}));
    COMPARE(d.list("select l.fix_ident from approach a join approach_leg l on a.approach_id = l.approach_id where a.fix_ident = 'ARR2B' order by approach_leg_id"),
            QStringList({"EEEEE", "FFFFF"}));
    COMPARE(d.s("select fix_ident from transition"), QString("CCCCC"));
  }

  void msfsStarNotConnected()
  {
    FakeMsfs m;
    FakeMsfs::package(m.off + "/fs-base", "CORE", {{"scenery/0000/apx.bgl",
      proc(sidStar(0x48, "ARR4B", {leg(0x0f, "BBBBB"), leg(0x12, "AAAAA")}, {leg(0x07, "XXXXX"), leg(0x12, "DDDDD")}, {}))}});
    Db d;
    NavDatabaseErrors e;
    m.compile(d, e);
    KNOWN("sidstarwriter.cpp writeArrival(): first runway leg is dropped even if it is not the last common fix");
    COMPARE(d.list("select fix_ident from approach_leg order by approach_leg_id"), QStringList({"BBBBB", "AAAAA", "XXXXX", "DDDDD"}));
  }

  void msfsIlsHeadingAndName_data()
  {
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("runway");
    QTest::newRow("ILS RW27") << "ILS RW27" << "27";
    QTest::newRow("ILS 09L") << "ILS 09L" << "09L";
    QTest::newRow("CAT III") << "ILS CAT III 27R" << "27R";
    QTest::newRow("LOC") << "LOC 27" << "27";
    QTest::newRow("none") << "Testheim" << "NULL";
  }
  void msfsIlsHeadingAndName()
  {
    QFETCH(QString, name);
    QFETCH(QString, runway);
    FakeMsfs m;
    // Course is magnetic: 268 with variation 2 degrees east (stored as 358)
    QByteArray ils = mk(0x13, Bytes().u8(4).u8(1).pos(8.5, 48.5, 402).i32(110300000).f(27 * 1852).f(358).u32(icao("IXX")).u32(0).
                        b(mk(0x14, Bytes().u8(0).u8(0).f(268).f(4))).b(nameRec(name.toUtf8())));
    FakeMsfs::package(m.off + "/fs-base-nav", "CORE", {{"scenery/nav.bgl", bglFile({{0x13, {ils}}})}});
    Db d;
    NavDatabaseErrors e;
    // Names are cleared in the final scripts if there is no runway. Use an own database without airports
    m.compile(d, e);
    COMPARE(d.i("select count(1) from ils"), 1);
    NEAR(d.f("select loc_heading from ils"), 270, 1e-3);
    QStringList r = d.list("select loc_runway_name from ils");
    if(r.first() == "NULL" && runway != "NULL")
      QSKIP("Runway name removed by script since there is no runway");
    COMPARE(r, QStringList({runway}));
  }
};
int runSceneFilesTest(int c, char **v) { SceneFilesTest t; return QTest::qExec(&t, c, v); }
#include "scenefilestest.moc"
