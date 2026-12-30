/*****************************************************************************
* Saves flight plans in all formats, loads them again and compares the result. Runs inside of the whole program like guitest.cpp.
*
* saveAndLoad() uses the file reader and writer directly to test unusual flight plans.
* exportAll() exports a flight plan of the program using all formats of the multiexport.
*
* Not all formats can store everything. See the list FORMATS below for the supported information.
*****************************************************************************/

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "app/navapp.h"
#include "exception.h"
#include "fs/pln/flightplanio.h"
#include "fs/util/fsutil.h"
#include "gui/mainwindow.h"
#include "route/routecontroller.h"
#include "routeexport/routeexport.h"
#include "routeexport/routeexportdialog.h"
#include "routeexport/routeexportformat.h"
#include "routeexport/routemultiexportdialog.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>

using atools::fs::pln::Flightplan;
using atools::fs::pln::FlightplanEntry;
using atools::fs::pln::FlightplanIO;
using atools::geo::Pos;

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

namespace pln = atools::fs::pln;
namespace entry = atools::fs::pln::entry;

namespace {

/* Information which is available after loading a file. Coordinates of waypoints are always checked. */
enum Content
{
  TYPE = 1 << 0, /* Waypoint type */
  REGION = 1 << 1,
  AIRWAY = 1 << 2,
  ALTITUDE = 1 << 3, /* Cruise altitude */
  NAME = 1 << 4, /* Departure and destination airport name and parking */
  AIRPORT = 1 << 5, /* Coordinates of departure and destination. Resolved by the program from the scenery library otherwise. */
  USER_IDENT = 1 << 6, /* Name of user defined waypoints. Coordinates are used as name otherwise. */
  SID_STAR = 1 << 7,
  APPROACH = 1 << 8,
  REMARK = 1 << 9, /* Remarks, all special characters and full approach information. LNMPLN only. */
  COMPRESSED = 1 << 10, /* Only first and last waypoint of an airway */

  PLN = TYPE | REGION | AIRWAY | ALTITUDE | NAME | AIRPORT | USER_IDENT
};

struct Format
{
  const char *name;
  pln::FileFormat format;
  std::function<void(const Flightplan&, const QString&)> save;
  int content;
};

const FlightplanIO IO;

#define SAVE(func) [](const Flightplan& plan, const QString& file) {IO.func(plan, file);}

const QList<Format> FORMATS({
  {"LNMPLN", pln::LNM_PLN, SAVE(saveLnm), TYPE | REGION | AIRWAY | ALTITUDE | AIRPORT | USER_IDENT | SID_STAR | APPROACH | REMARK},
  {"PLN FSX and P3D", pln::FSX_PLN, SAVE(savePln), PLN},
  {"PLN MSFS 2020", pln::MSFS_PLN, SAVE(savePlnMsfs20), PLN},
  {"PLN MSFS 2020 compatible", pln::MSFS_PLN, SAVE(savePlnMsfsCompat), PLN},
  {"PLN MSFS 2024", pln::MSFS_PLN_2024, SAVE(savePlnMsfs24), TYPE | REGION | AIRWAY | ALTITUDE | USER_IDENT | SID_STAR | APPROACH},
  {"PLN ISG", pln::FSX_PLN, SAVE(savePlnIsg), PLN},
  {"PLN PMS50", pln::MSFS_PLN, SAVE(savePlnPms50), PLN},
  {"PLN FS9 and BlackBox", pln::FS9_PLN, SAVE(saveBbsPln), TYPE | AIRWAY | ALTITUDE},
  {"FMS 3", pln::FMS3, SAVE(saveFms3), TYPE | ALTITUDE | AIRPORT | USER_IDENT},
  {"FMS 11", pln::FMS11, SAVE(saveFms11), TYPE | AIRWAY | ALTITUDE | AIRPORT | USER_IDENT | SID_STAR | APPROACH},
  {"FLP", pln::FLP, SAVE(saveFlp), AIRWAY | COMPRESSED | APPROACH},
  {"FLP CRJ", pln::FLP, SAVE(saveCrjFlp), AIRWAY | COMPRESSED | APPROACH},
  {"FLP CRJ MSFS", pln::FLP, SAVE(saveMsfsCrjFlp), AIRWAY | COMPRESSED | APPROACH},
  {"FlightGear", pln::FLIGHTGEAR, SAVE(saveFlightGear), ALTITUDE | AIRPORT | USER_IDENT | SID_STAR},
  {"Garmin FPL", pln::GARMIN_FPL, [](const Flightplan& plan, const QString& file) {IO.saveGarminFpl(plan, file, false);}, TYPE | REGION | AIRPORT | USER_IDENT},
});

FlightplanEntry waypoint(const QString& ident, float lonx, float laty, entry::WaypointType type = entry::WAYPOINT,
                         const QString& airway = QString())
{
  FlightplanEntry result;
  result.setIdent(ident);
  result.setPosition(Pos(lonx, laty));
  result.setWaypointType(type);
  result.setAirway(airway);
  if(type != entry::USER && type != entry::AIRPORT)
    result.setRegion(QStringLiteral("ED"));
  return result;
}

/* Airports are added at start and end */
Flightplan flightplan(const QList<FlightplanEntry>& entries)
{
  Flightplan plan;
  plan.clearAll();
  plan.setFlightplanType(pln::IFR);
  plan.setCruiseAltitudeFt(21000.f);
  plan.append(waypoint(QStringLiteral("EDDF"), 8.57f, 50.03f, entry::AIRPORT));
  for(const FlightplanEntry& e : entries)
    plan.append(e);
  plan.append(waypoint(QStringLiteral("EDDM"), 11.79f, 48.35f, entry::AIRPORT));
  plan.setDepartureName(QStringLiteral("Frankfurt"));
  plan.setDestinationName(QStringLiteral("Munich"));
  plan.setDepartureIdent(QStringLiteral("EDDF"));
  plan.setDestinationIdent(QStringLiteral("EDDM"));
  plan.setDeparturePosition(plan.constFirst().getPosition());
  plan.setDestinationPosition(plan.constLast().getPosition());
  plan.assignAltitudeToAllEntries();
  return plan;
}

QHash<QString, Flightplan> flightplans()
{
  QHash<QString, Flightplan> plans;
  plans.insert("types", flightplan({waypoint("WAYAA", 9.f, 49.9f), waypoint("VOA", 9.5f, 49.7f, entry::VOR),
                                    waypoint("NDA", 10.f, 49.5f, entry::NDB), waypoint("USRAA", 10.5f, 49.2f, entry::USER),
                                    waypoint("EDDN", 11.08f, 49.5f, entry::AIRPORT)}));
  plans.insert("empty", flightplan({}));
  plans.insert("airways", flightplan({waypoint("AAAAA", 9.f, 49.9f), waypoint("BBBBB", 9.3f, 49.8f, entry::WAYPOINT, "Y163"),
                                      waypoint("CCCCC", 9.6f, 49.7f, entry::WAYPOINT, "Y163"),
                                      waypoint("DDDDD", 9.9f, 49.6f, entry::WAYPOINT, "UL607"),
                                      waypoint("EEEEE", 10.2f, 49.5f), waypoint("FFFFF", 10.5f, 49.4f, entry::WAYPOINT, "Z1"),
                                      waypoint("GGGGG", 10.8f, 49.3f)}));
  // Sign has to be kept for zero degrees and minutes or seconds must not be rounded to 60
  plans.insert("coordinates", flightplan({waypoint("NEARZ", -0.5f, -0.25f), waypoint("ZEROZ", 0.f, 0.f), waypoint("SOUTH", 151.2f, -33.9f),
                                          waypoint("ROUND", 9.99999f, 49.99999f), waypoint("ROUNW", -9.99999f, -49.99999f),
                                          waypoint("DATEE", 179.99f, 10.f), waypoint("DATEW", -179.99f, -10.f),
                                          waypoint("NORTH", 10.f, 89.5f)}));
  plans.insert("twice", flightplan({waypoint("AAAAA", 9.f, 49.9f), waypoint("BBBBB", 9.3f, 49.8f), waypoint("AAAAA", 9.f, 49.9f),
                                    waypoint("CCCCC", 9.6f, 49.7f), waypoint("CCCCC", 30.f, 20.f)}));

  Flightplan texts = flightplan({waypoint("MY POINT", 9.f, 49.9f, entry::USER), waypoint(QStringLiteral("KÖLN"), 9.3f, 49.8f, entry::USER),
                                 waypoint("A&B<C>", 9.6f, 49.7f, entry::USER), waypoint("X,Y=Z", 9.9f, 49.6f, entry::USER)});
  texts.setDepartureName(QStringLiteral("Köln & \"Bonn\" <Main>, 50% = 'x'"));
  texts.setDestinationName(QStringLiteral("Москва 北京"));
  texts.setComment(QStringLiteral("Line 1 <b>\nLine 2 & \"quoted\"\n\n--> Привет"));
  plans.insert("texts", texts);

  Flightplan procedures = flightplan({waypoint("AAAAA", 9.5f, 49.7f), waypoint("BBBBB", 10.5f, 49.2f)});
  procedures.getProperties() = {
    {pln::SID, "ANEK3F"}, {pln::SID_RW, "07C"}, {pln::SID_TRANS, "AAAAA"},
    {pln::STAR, "BETO1A"}, {pln::STAR_RW, "26L"}, {pln::STAR_TRANS, "BBBBB"},
    {pln::APPROACH, "BETOS"}, {pln::APPROACH_ARINC, "I26L"}, {pln::APPROACH_TYPE, "ILS"}, {pln::APPROACH_RW, "26L"},
    {pln::TRANSITION, "MIQ"}};
  plans.insert("procedures", procedures);

  QList<FlightplanEntry> many;
  for(int i = 0; i < 300; i++)
    many.append(waypoint(QStringLiteral("W%1").arg(i, 4, 10, QChar('0')), 9.f + i / 200.f, 49.9f - i / 250.f));
  // Schiphol is below sea level
  Flightplan below = flightplan({waypoint("AAAAA", 9.f, 49.9f)});
  below.first().setPosition(Pos(4.76f, 52.31f, -11.f));
  below.setDeparturePosition(below.constFirst().getPosition());
  plans.insert("below", below);
  plans.insert("many", flightplan(many));

  Flightplan parking = flightplan({waypoint("AAAAA", 9.f, 49.9f)});
  parking.setDepartureParkingName(QStringLiteral("GATE A 12"));
  parking.setDepartureParkingPosition(Pos(8.571f, 50.031f), 364.f, 90.f);
  parking.setDepartureParkingType(pln::PARKING);
  plans.insert("parking", parking);
  return plans;
}

/* Returns list of differences */
QStringList compare(Flightplan saved, const Flightplan& loaded, const Format& format)
{
  const int content = format.content;
  if(content & COMPRESSED)
    saved = saved.compressedAirways();

  QStringList result;
  const auto add = [&result](const QString& what, const QString& is, const QString& expected) {
                     if(is != expected)
                       result.append(QStringLiteral("%1 \"%2\" instead of \"%3\"").arg(what, is, expected));
                   };
  add("number of waypoints", QString::number(loaded.size()), QString::number(saved.size()));
  if(!result.isEmpty())
    return result;

  // All formats except LNMPLN replace or remove special characters
  static const QRegularExpression SPECIAL(QStringLiteral("[^A-Z0-9]"));
  // One minute or 0.0002 degree or about 20 meter
  const float tolerance = format.format == pln::FS9_PLN ? 1.f / 60.f : 0.0002f;

  for(int i = 0; i < saved.size(); i++)
  {
    const FlightplanEntry& s = saved.at(i);
    const FlightplanEntry& l = loaded.at(i);
    const bool airport = i == 0 || i == saved.size() - 1;
    const QString ident = s.getIdent();

    if((s.getWaypointType() != entry::USER || content & USER_IDENT) && (content & REMARK || !ident.contains(SPECIAL)))
      add("ident", l.getIdent(), ident);

    // FLP has no coordinates for waypoints at airways
    const bool onAirway = !s.getAirway().isEmpty() || (i + 1 < saved.size() && !saved.at(i + 1).getAirway().isEmpty());
    if((!airport || content & AIRPORT) && !(content & COMPRESSED && onAirway) &&
       (!l.getPosition().isValid() || std::abs(l.getPosition().getLonX() - s.getPosition().getLonX()) > tolerance ||
        std::abs(l.getPosition().getLatY() - s.getPosition().getLatY()) > tolerance))
      add("position of " + ident, l.getPosition().toString(), s.getPosition().toString());
    if(content & TYPE)
      add("type of " + ident, l.getWaypointTypeAsLnmString(), s.getWaypointTypeAsLnmString());
    if(content & AIRWAY)
      add("airway of " + ident, l.getAirway(), s.getAirway());
    if(content & REGION)
      add("region of " + ident, l.getRegion(), s.getRegion());
  }

  add("departure", loaded.getDepartureIdent(), saved.getDepartureIdent());
  add("destination", loaded.getDestinationIdent(), saved.getDestinationIdent());
  // FlightGear has no altitude for airports
  if(content & ALTITUDE && !(format.format == pln::FLIGHTGEAR && saved.size() == 2))
    add("altitude", QString::number(loaded.getCruiseAltitudeFt()), QString::number(saved.getCruiseAltitudeFt()));
  if(content & NAME && !saved.getDepartureName().contains('&'))
  {
    add("departure name", loaded.getDepartureName(), saved.getDepartureName());
    add("destination name", loaded.getDestinationName(), saved.getDestinationName());
    add("parking", loaded.getDepartureParkingName(), saved.getDepartureParkingName());
  }
  if(content & REMARK)
    add("remark", loaded.getComment(), saved.getComment());

  QStringList keys;
  if(content & SID_STAR)
    keys.append({pln::SID, pln::SID_RW, pln::SID_TRANS, pln::STAR, pln::STAR_RW, pln::STAR_TRANS});
  if(content & APPROACH)
    keys.append(pln::TRANSITION);
  if(content & REMARK)
    keys.append({pln::APPROACH, pln::APPROACH_ARINC, pln::APPROACH_TYPE, pln::APPROACH_RW});
  for(const QString& key : std::as_const(keys))
  {
    const QString l = loaded.getPropertiesConst().value(key), s = saved.getPropertiesConst().value(key);
    // "7C" is the same as "07C"
    if(!l.isEmpty() && !s.isEmpty() && key.endsWith(QStringLiteral("rw")) && atools::fs::util::runwayEqual(l, s, false))
      continue;
    add(key, l, s);
  }
  return result;
}

} // namespace

// ==============================================================================================
class FormatTest :
  public QObject
{
  Q_OBJECT

private:
  QTemporaryDir dir;
  int numLoaded = 0;

private slots:
  /* Exports a plan like the user does and loads the file again if possible */
  void exportAll_data()
  {
    QTest::addColumn<int>("type");
    for(const RouteExportFormat& format : std::as_const(*NavApp::getMainWindow()->routeExport->exportFormatMap))
      QTest::newRow(qPrintable(format.getComment().section('\n', 0, 0))) << format.getTypeAsInt();
  }

  void exportAll()
  {
    QFETCH(int, type);
    fprintf(stderr, "COMMAND export_%d\n", type);
    fflush(stderr);
    RouteController *controller = NavApp::getRouteController();
    controller->loadFlightplanRouteStrCmdOrDataExchange(QStringLiteral("EDDF WAYAA Y163 WAYCC WAYDD VOA NDA 4900N01100E EDDM"));
    const Route route = controller->getRouteConst();
    QCOMPARE(route.size(), 9);

    RouteExport *routeExport = NavApp::getMainWindow()->routeExport;
    routeExport->multiExportDialog->setExportOptions(RouteMultiExportDialog::OVERWRITE);
    const QString folder = dir.filePath(QStringLiteral("export%1").arg(type));
    QVERIFY(QDir().mkpath(folder));
    if(type == rexp::CORTEIN)
    {
      // File belongs to the aircraft and is only extended
      QFile out(folder + QStringLiteral("/corte.in"));
      QVERIFY(out.open(QIODevice::WriteOnly));
      out.write("RTE LHRAMS01 EGLL 27L BPK7G BPK DCT CLN UL620 REDFA REDF1A EHAM I18R SPL CI30 FL250\n");
    }

    dialogAnswer = [](QDialog *dialog) -> bool {
                     if(qobject_cast<RouteExportDialog *>(dialog) == nullptr)
                       return false;
                     dialog->accept();
                     return true;
                   };
    shownErrorTexts.clear();
    RouteExportFormat format = routeExport->exportFormatMap->value(static_cast<rexp::RouteExportFormatType>(type));
    format.setPath(folder);
    const bool ok = format.copyForMultiSave().callExport();
    dialogAnswer = nullptr;
    QVERIFY2(shownErrorTexts.isEmpty(), qPrintable(shownErrorTexts.join(' ')));
    QVERIFY(ok);

    const QFileInfoList files = QDir(folder).entryInfoList(QDir::Files);
    QVERIFY(!files.isEmpty());
    for(const QFileInfo& file : files)
      QVERIFY2(file.size() > 20, qPrintable(file.fileName()));

    const QString file = files.constFirst().filePath();
    if(FlightplanIO::isFlightplanFile(file))
    {
      QVERIFY(controller->loadFlightplan(file, false, true));
      const Route& loaded = controller->getRouteConst();
      QVERIFY2(loaded.size() == route.size(), qPrintable(loaded.getFlightplanConst().toShortString()));
      for(int i = 0; i < route.size(); i++)
      {
        // One nautical mile due to rounding to minutes in some formats
        const float distance = loaded.value(i).getPosition().distanceMeterTo(route.value(i).getPosition());
        QVERIFY2(distance < 1852.f, qPrintable(QStringLiteral("%1 is wrong by %2 meter").arg(route.value(i).getIdent()).arg(distance)));
      }
      numLoaded++;
    }
    else
    {
      // Write only - check if waypoints are in the file
      QFile in(file);
      QVERIFY(in.open(QIODevice::ReadOnly));
      const QByteArray bytes = in.readAll();
      for(const char *ident : {"EDDF", "WAYAA", "WAYCC", "WAYDD", "VOA", "NDA", "EDDM"})
      {
        if(!bytes.contains(ident))
          fprintf(stderr, "MISSING %s in %s\n", ident, QTest::currentDataTag());
      }
    }
  }

  void saveAndLoad_data()
  {
    QTest::addColumn<int>("format");
    QTest::addColumn<QString>("planName");
    const QHash<QString, Flightplan> plans = flightplans();
    QStringList names = plans.keys();
    names.sort();
    for(int i = 0; i < FORMATS.size(); i++)
    {
      for(const QString& name : std::as_const(names))
        QTest::newRow(qPrintable(QLatin1String(FORMATS.at(i).name) + ", " + name)) << i << name;
    }
  }

  void saveAndLoad()
  {
    QFETCH(int, format);
    QFETCH(QString, planName);
    const Format& fmt = FORMATS.at(format);
    const Flightplan plan = flightplans().value(planName);
    const QString file = dir.filePath(QStringLiteral("%1-%2.pln").arg(format).arg(planName));
    fprintf(stderr, "COMMAND %d_%s\n", format, qPrintable(planName));
    fflush(stderr);

    QStringList differences;
    try
    {
      fmt.save(plan, file);
      Flightplan loaded;
      QCOMPARE(IO.load(loaded, file), fmt.format);
      Flightplan expected = plan;
      if(fmt.format == pln::GARMIN_FPL && planName == QLatin1String("twice"))
      {
        // Second waypoint having the same name is saved as a user defined waypoint
        FlightplanEntry& renamed = expected[expected.size() - 2];
        renamed.setIdent(QStringLiteral("UPT01"));
        renamed.setWaypointType(entry::USER);
      }
      differences = compare(expected, loaded, fmt);
    }
    catch(const std::exception& e)
    {
      QFAIL(e.what());
    }
    // An empty waypoint in FLP is ignored by the program when loading
    if(fmt.format == pln::FLP && planName == QLatin1String("empty"))
      return;
    if(fmt.format == pln::GARMIN_FPL && planName == QLatin1String("twice"))
      KNOWN_BUG("FlightplanIO::saveGarminFpl() writes wrong name for second waypoint having same name but other coordinates");
    QVERIFY2(differences.isEmpty(), qPrintable(differences.join(QStringLiteral(" | ")).left(900)));
  }

  /* Coordinates have to look like "N52* 18.60', E004* 45.60', -000011.00" */
  void blackBoxCoordinates()
  {
    const QString file = dir.filePath(QStringLiteral("blackbox.pln"));
    const Flightplan plan = flightplans().value(QStringLiteral("below"));
    IO.saveBbsPln(plan, file);
    Flightplan loaded;
    IO.load(loaded, file);
    const float error = loaded.constFirst().getPosition().distanceMeterTo(plan.constFirst().getPosition());
    KNOWN_BUG("FlightplanIO::coordStringFs9() rounds coordinates to full minutes");
    QVERIFY2(error < 50.f, qPrintable(QStringLiteral("Position is wrong by %1 meter").arg(error)));
    QFile in(file);
    QVERIFY(in.open(QIODevice::ReadOnly));
    KNOWN_BUG("FlightplanIO::coordStringFs9() writes two minus signs for negative altitudes");
    QVERIFY(!in.readAll().contains("--"));
  }

  void truncatedFms3()
  {
#ifndef GUITEST_IGNORE_KNOWN_BUGS
    QSKIP("KNOWN BUG: Crash in FlightplanIO::detectFormat() if file ends after line \"3 version\"");
#endif
    const QString file = dir.filePath(QStringLiteral("truncated.fms"));
    QFile out(file);
    QVERIFY(out.open(QIODevice::WriteOnly));
    out.write("I\n3 version\n");
    out.close();
    QVERIFY(!FlightplanIO::isFlightplanFile(file));
  }

  /* Damaged files can show an error but must not crash */
  void damagedFile_data()
  {
    QTest::addColumn<int>("format");
    for(int i = 0; i < FORMATS.size(); i++)
      QTest::newRow(FORMATS.at(i).name) << i;
  }

  void damagedFile()
  {
    QFETCH(int, format);
    fprintf(stderr, "COMMAND damaged_%d\n", format);
    fflush(stderr);
    const QString file = dir.filePath(QStringLiteral("damaged.pln"));
    FORMATS.at(format).save(flightplans().value(QStringLiteral("types")), file);
    QFile in(file);
    QVERIFY(in.open(QIODevice::ReadOnly));
    const QByteArray bytes = in.readAll();
    in.close();
    QVERIFY(bytes.size() > 100);

    int numErrors = 0;
    const auto load = [&](const QByteArray& data) {
#ifndef GUITEST_IGNORE_KNOWN_BUGS
                        // See truncatedFms3()
                        if(FORMATS.at(format).format == pln::FMS3 && data.count('\n') < 4)
                          return;
#endif
                        QFile out(file);
                        if(out.open(QIODevice::WriteOnly))
                          out.write(data);
                        out.close();
                        try
                        {
                          Flightplan plan;
                          IO.load(plan, file);
                        }
                        catch(const atools::Exception&)
                        {
                          numErrors++;
                        }
                      };

    // Cut off at 100 places and remove each line one by one
    for(int i = 0; i < 100; i++)
      load(bytes.left(bytes.size() * i / 100));
    const QList<QByteArray> lines = bytes.split('\n');
    for(int i = 0; i < lines.size(); i++)
    {
      QList<QByteArray> copy = lines;
      copy.removeAt(i);
      load(copy.join('\n'));
    }
    QVERIFY(numErrors > 0);
  }

  void cleanupTestCase()
  {
    fprintf(stderr, "GUITEST formats: %d exported files loaded again\n", numLoaded);
    QVERIFY(numLoaded > 20);
  }
};

QObject *createFormatTest()
{
  return new FormatTest;
}

#include "formattest.moc"
