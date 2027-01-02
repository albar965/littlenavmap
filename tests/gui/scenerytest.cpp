/*****************************************************************************
* Tests loading of the scenery library for all simulators.
*
* Loads small simulator folders which are created by scenerydata.py for the scenario "scenery" and compares the resulting
* scenery library with the input. Simulators installed on this computer are never used.
*****************************************************************************/

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "app/navapp.h"
#include "db/databasedialog.h"
#include "db/databaseloader.h"
#include "db/databasemanager.h"
#include "db/databaseprogressdialog.h"
#include "db/dbtools.h"
#include "common/mapresult.h"
#include "common/maptypes.h"
#include "fs/fspaths.h"
#include "gui/textdialog.h"
#include "options/optiondata.h"
#include "query/airportquery.h"
#include "query/querymanager.h"
#include "settings/settings.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"
#include "ui_databasedialog.h"
#include "ui_databaseprogressdialog.h"
#include "ui_textdialog.h"

#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::fs::FsPaths;
using atools::sql::SqlDatabase;
using atools::sql::SqlQuery;

namespace {

/* What to click in the progress dialog */
enum Answer
{
  USE, /* Use this database after loading */
  DISCARD, /* Discard after loading */
  CANCEL /* Cancel while loading */
};

/* true if value from the database is equal to the expected one from the file */
bool equalValue(const QVariant& actual, const QJsonValue& expected)
{
  if(expected.isNull())
    return actual.isNull();
  if(expected.isString())
    return actual.toString() == expected.toString();
  if(actual.isNull())
    return false;

  bool ok;
  const double value = actual.toDouble(&ok);
  if(expected.isObject())
    return ok && std::abs(value - expected[QLatin1String("value")].toDouble()) <= expected[QLatin1String("tolerance")].toDouble();

  // Many values are stored with 32 bit
  const double number = expected.toDouble();
  return ok && std::abs(value - number) <= std::max(2.e-6, std::abs(number) * 2.e-7);
}

const QString AIRPORTS(QStringLiteral("select ident from airport order by ident"));
const QString BRAVO(QStringLiteral("select name || ' ' || is_addon from airport where ident = 'TXBB'"));

/* Change a file for the time of a test. Original is restored when leaving the scope. */
class ChangedFile
{
public:
  explicit ChangedFile(const QString& filename)
    : file(filename)
  {
    if(file.open(QIODevice::ReadOnly))
      content = file.readAll();
    file.close();
  }

  ~ChangedFile()
  {
    write(content);
  }

  void write(const QByteArray& bytes)
  {
    if(file.open(QIODevice::WriteOnly))
      file.write(bytes);
    file.close();
  }

  QFile file;
  QByteArray content;
};

QString jsonText(const QJsonValue& value)
{
  return value.isObject() ? jsonText(value[QLatin1String("value")]) : value.isNull() ? QStringLiteral("NULL") : value.toVariant().toString();
}

} // namespace

class SceneryTest :
  public QObject
{
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanup();

  void simulatorPaths();
  void infoOfEmptyDatabase();
  void loadXplane12();
  void contentXplane12_data();
  void contentXplane12();
  void loadXplane11();
  void contentXplane11_data();
  void contentXplane11();
  void loadingReportXplane11();
  void loadInactive();
  void includeAndExclude();
  void customData();
  void discardAfterLoading();
  void cancelLoading();
  void failedLoading();
  void invalidPaths_data();
  void invalidPaths();
  void databaseInfo();
  void switchSimulator();
  void simulatorFilePaths();
  void runwayIndexPointers();
  void nearestRunways();
  void bestRunway();
  void startPositions();
  void parkingNames();

private:
  bool isInside(const QString& path) const;
  void fetchRunways(map::MapResultIndex& index, const atools::geo::Rect& rect, const atools::geo::Pos& pos, bool noRunway);
  QString databaseFile(FsPaths::SimulatorType type) const;
  QString simulatorPath(const QString& name) const;
  QByteArray fileHash(const QString& filename) const;

  /* Open the dialog, select the simulator, load it and wait until done. Returns false on timeout. */
  bool load(FsPaths::SimulatorType type, Answer answer = USE);

  /* Execute a query having one column and return values separated by comma */
  QString queryText(FsPaths::SimulatorType type, const QString& sql) const;

  void contentRows(const QString& simulator);
  void compareContent(const QString& filename);

  DatabaseManager *manager = nullptr;
  QJsonObject expected;
  QDir outputDir;

  /* Filled by load() */
  QStringList messages, progressTexts;
  QString loadingReport;
  int numDialogs = 0;
};

bool SceneryTest::isInside(const QString& path) const
{
  return QDir::cleanPath(QDir::fromNativeSeparators(path)).startsWith(outputDir.absolutePath() + QLatin1Char('/'), Qt::CaseInsensitive);
}

QString SceneryTest::databaseFile(FsPaths::SimulatorType type) const
{
  return manager->buildDatabaseFileName(type);
}

QString SceneryTest::simulatorPath(const QString& name) const
{
  return expected[name][QLatin1String("path")].toString();
}

QByteArray SceneryTest::fileHash(const QString& filename) const
{
  QFile file(filename);
  return file.open(QIODevice::ReadOnly) ? QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha1) : QByteArray();
}

void SceneryTest::initTestCase()
{
  manager = NavApp::getDatabaseManager();
  QVERIFY(manager != nullptr);

  QFile file(qEnvironmentVariable("GUITEST_SCENERY"));
  QVERIFY2(file.open(QIODevice::ReadOnly), "File with expected results not found");
  expected = QJsonDocument::fromJson(file.readAll()).object();
  QVERIFY(!expected.isEmpty());

  // .../scenery/simulators/expected.json
  outputDir = QFileInfo(file.fileName()).absoluteDir();
  QVERIFY(outputDir.cdUp());
  QVERIFY(isInside(manager->getDatabaseDirectory()));

  // FSX and P3D are found by using the registry which cannot be redirected. Remove all paths outside of the output folder.
  for(SimulatorTypeMap *map : {&manager->simulators, &manager->databaseDialog->simulators})
  {
    for(auto it = map->begin(); it != map->end(); ++it)
    {
      if(!isInside(it->basePath))
        it->basePath.clear();
      if(!isInside(it->sceneryCfg))
        it->sceneryCfg.clear();
      if(it->basePath.isEmpty())
        it->isInstalled = false;
    }
  }
}

void SceneryTest::cleanup()
{
  dialogAnswer = nullptr;
}

/* The program has to find the test simulators only */
void SceneryTest::simulatorPaths()
{
  QCOMPARE(QDir::fromNativeSeparators(FsPaths::getBasePath(FsPaths::XPLANE_12)), simulatorPath(QStringLiteral("XP12")).replace('\\', '/'));
  QCOMPARE(QDir::fromNativeSeparators(FsPaths::getBasePath(FsPaths::XPLANE_11)), simulatorPath(QStringLiteral("XP11")).replace('\\', '/'));

  for(const SimulatorTypeMap& map : {manager->simulators, manager->databaseDialog->simulators, manager->databaseDialog->getPaths()})
  {
    QVERIFY(map.value(FsPaths::XPLANE_12).isInstalled);
    for(auto it = map.constBegin(); it != map.constEnd(); ++it)
    {
      QVERIFY2(it->basePath.isEmpty() || isInside(it->basePath), qPrintable(it->basePath));
      QVERIFY2(it->sceneryCfg.isEmpty() || isInside(it->sceneryCfg), qPrintable(it->sceneryCfg));
    }
  }
}

/* Start of the program leaves empty files for installed simulators which were not loaded yet. The load dialog has to show these too. */
void SceneryTest::infoOfEmptyDatabase()
{
  for(FsPaths::SimulatorType type : {FsPaths::XPLANE_12, FsPaths::XPLANE_11})
  {
    // Created by building the simulator menu at startup
    QCOMPARE(QFileInfo(databaseFile(type)).size(), 0);

    QString error;
    try
    {
      manager->updateDialogInfo(type);
    }
    catch(const std::exception& e)
    {
      error = QString::fromUtf8(e.what());
      QSqlDatabase::database(dbtools::DATABASE_NAME_DLG_INFO_TEMP, false /* open */).close();
    }
    KNOWN_BUG("DatabaseManager::updateDialogInfo() counts rows without checking for tables. Program ends with exception for a new simulator");
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // Add the tables like the next program start does
    SqlDatabase db(dbtools::DATABASE_NAME_TEMP);
    dbtools::openDatabaseFile(&db, databaseFile(type), true /* readonly */, true /* createSchema */);
    dbtools::closeDatabaseFile(&db);
    manager->updateDialogInfo(type);
  }
}

bool SceneryTest::load(FsPaths::SimulatorType type, Answer answer)
{
  messages.clear();
  progressTexts.clear();
  loadingReport.clear();
  numDialogs = 0;

  // Last check before the program reads anything
  const FsPathType paths = manager->databaseDialog->simulators.value(type);
  if((!paths.basePath.isEmpty() && !isInside(paths.basePath)) || (!paths.sceneryCfg.isEmpty() && !isInside(paths.sceneryCfg)))
  {
    qWarning() << "Simulator is outside of the output folder" << paths.basePath << paths.sceneryCfg;
    return false;
  }

  dialogAnswer = [this, type, answer](QDialog *dialog) -> bool {
                   if(DatabaseDialog *databaseDialog = qobject_cast<DatabaseDialog *>(dialog))
                   {
                     if(++numDialogs > 1)
                       return false; // Shown again after an error - close

                     QComboBox *combo = databaseDialog->ui->comboBoxSimulator;
                     combo->setCurrentIndex(combo->findData(QVariant::fromValue<FsPaths::SimulatorType>(type)));
                     databaseDialog->ui->buttonBoxDatabase->button(QDialogButtonBox::Ok)->click();
                     return true;
                   }

                   if(DatabaseProgressDialog *progress = qobject_cast<DatabaseProgressDialog *>(dialog))
                   {
                     progressTexts.append(progress->ui->labelDatabaseProgress->text());
                     QDialogButtonBox *box = progress->ui->buttonBoxDatabaseProgress;
                     if(box->button(QDialogButtonBox::Ok) != nullptr)
                       box->button(answer == USE ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
                     return true; // Still loading otherwise
                   }

                   if(TextDialog *text = qobject_cast<TextDialog *>(dialog))
                   {
                     loadingReport = text->ui->textBrowser->toPlainText();
                     return false;
                   }

                   if(const QMessageBox *box = qobject_cast<QMessageBox *>(dialog))
                   {
                     QTextDocument document;
                     document.setHtml(box->text());
                     messages.append(document.toPlainText());
                   }
                   return false;
                 };

  QSignalSpy spy(manager->databaseLoader, &DatabaseLoader::loadingFinished);
  manager->loadScenery();
  if(manager->databaseLoader->progressDialog == nullptr)
    return true; // Did not start

  if(answer == CANCEL)
    manager->databaseLoader->progressDialog->ui->buttonBoxDatabaseProgress->button(QDialogButtonBox::Cancel)->click();

  const bool result = !spy.isEmpty() || spy.wait(60000);

  // Dialog is shown again if loading failed
  QTest::qWait(100);
  return result && QTest::qWaitFor([]() -> bool { return !isDialogOpen(); });
}

QString SceneryTest::queryText(FsPaths::SimulatorType type, const QString& sql) const
{
  QStringList result;
  {
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("SCENERYTEXT"));
    db.setDatabaseName(databaseFile(type));
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    db.open();
    QSqlQuery query(db);
    if(query.exec(sql))
    {
      while(query.next())
        result.append(query.value(0).toString());
    }
    else
      result.append(query.lastError().text());
    query.finish();
    db.close();
  }
  QSqlDatabase::removeDatabase(QStringLiteral("SCENERYTEXT"));
  return result.join(QLatin1Char(','));
}

void SceneryTest::contentRows(const QString& simulator)
{
  QTest::addColumn<QJsonObject>("check");
  const QJsonArray checks = expected[simulator][QLatin1String("checks")].toArray();
  QVERIFY(!checks.isEmpty());
  for(const QJsonValue& check : checks)
    QTest::newRow(qPrintable(check[QLatin1String("name")].toString())) << check.toObject();
}

void SceneryTest::compareContent(const QString& filename)
{
  QFETCH(QJsonObject, check);

  QStringList differences;
  try
  {
    SqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("SCENERYTEST"));
    SqlDatabase db(QStringLiteral("SCENERYTEST"));
    db.setDatabaseName(filename);
    db.open(true /* readonly */);

    const QJsonArray rows = check[QLatin1String("rows")].toArray();
    int row = 0;
    SqlQuery query(check[QLatin1String("sql")].toString(), db);
    query.exec();
    for(; query.next(); row++)
    {
      const QJsonArray values = rows.at(row).toArray();
      QStringList actualText, expectedText;
      bool equal = row < rows.size();
      for(int i = 0; i < query.record().count(); i++)
      {
        const QVariant actual = query.value(i);
        actualText.append(actual.isNull() ? QStringLiteral("NULL") : actual.toString());
        expectedText.append(jsonText(values.at(i)));
        equal &= i < values.size() && equalValue(actual, values.at(i));
      }
      if(!equal)
        differences.append(QStringLiteral("Row %1 is\n   %2\n  but expected\n   %3").
                           arg(row + 1).arg(actualText.join(QStringLiteral(" | ")), expectedText.join(QStringLiteral(" | "))));
    }
    if(row != rows.size())
      differences.append(QStringLiteral("Found %1 rows but expected %2").arg(row).arg(rows.size()));
    query.finish();
    db.close();
  }
  catch(const std::exception& e)
  {
    differences.append(QString::fromUtf8(e.what()));
    QSqlDatabase::database(QStringLiteral("SCENERYTEST"), false /* open */).close();
  }
  SqlDatabase::removeDatabase(QStringLiteral("SCENERYTEST"));

  const QByteArray bug = check[QLatin1String("bug")].toString().toUtf8();
  if(!bug.isEmpty())
  {
    // Allows to check if the test fails for the right reason
    fprintf(stderr, "GUITEST known bug: %s\n", differences.join(QLatin1Char('\n')).toUtf8().constData());
    KNOWN_BUG(bug.constData());
  }
  QVERIFY2(differences.isEmpty(), qPrintable(QStringLiteral("\n") + differences.join(QLatin1Char('\n'))));
}

// X-Plane ==============================================================================================================

void SceneryTest::loadXplane12()
{
  QVERIFY(load(FsPaths::XPLANE_12));
  QVERIFY2(loadingReport.isEmpty(), qPrintable(loadingReport));
  QCOMPARE(manager->getCurrentSimulator(), FsPaths::XPLANE_12);
  QVERIFY(QFile::exists(databaseFile(FsPaths::XPLANE_12)));
  QVERIFY(!QFile::exists(manager->buildCompilingDatabaseFileName()));
}

void SceneryTest::contentXplane12_data()
{
  contentRows(QStringLiteral("XP12"));
}

void SceneryTest::contentXplane12()
{
  compareContent(databaseFile(FsPaths::XPLANE_12));
}

void SceneryTest::loadXplane11()
{
  QVERIFY(load(FsPaths::XPLANE_11));
  QVERIFY2(loadingReport.isEmpty(), qPrintable(loadingReport));
  QCOMPARE(manager->getCurrentSimulator(), FsPaths::XPLANE_11);
}

void SceneryTest::contentXplane11_data()
{
  contentRows(QStringLiteral("XP11"));
}

void SceneryTest::contentXplane11()
{
  compareContent(databaseFile(FsPaths::XPLANE_11));
}

/* Errors in files have to be reported but do not stop loading */
void SceneryTest::loadingReportXplane11()
{
  const QString path = simulatorPath(QStringLiteral("XP11"));
  ChangedFile packs(path + QStringLiteral("/Custom Scenery/scenery_packs.ini"));
  QVERIFY(!packs.content.isEmpty());
  packs.write(packs.content + "SCENERY_PACK Custom Scenery/Not There/\n");

  // Navaids with another cycle
  ChangedFile fixes(path + QStringLiteral("/Resources/default data/earth_fix.dat"));
  QVERIFY(fixes.content.contains("2401"));
  fixes.write(QByteArray(fixes.content).replace("2401", "2312"));

  QVERIFY(load(FsPaths::XPLANE_11));
  QVERIFY2(loadingReport.contains(QStringLiteral("Not There")), qPrintable(loadingReport));
  QVERIFY2(loadingReport.contains(QStringLiteral("2312")) && loadingReport.contains(QStringLiteral("2401")), qPrintable(loadingReport));

  // All other is loaded
  QCOMPARE(queryText(FsPaths::XPLANE_11, AIRPORTS), QStringLiteral("TXAA,TXBB,TXCC,TXHH,TXMM,TXXX"));
}

/* Option in dialog allows to load disabled add-ons */
void SceneryTest::loadInactive()
{
  // File is not needed in this case
  const QString filename = simulatorPath(QStringLiteral("XP11")) + QStringLiteral("/Custom Scenery/scenery_packs.ini");
  QVERIFY(QFile::exists(filename));

  manager->readInactive = true;
  const bool loaded = load(FsPaths::XPLANE_11);
  manager->readInactive = false;
  QVERIFY(loaded);
  QCOMPARE(queryText(FsPaths::XPLANE_11, AIRPORTS), QStringLiteral("TXAA,TXBB,TXCC,TXDD,TXHH,TXMM,TXXX"));
}

/* Folders from the options dialog */
void SceneryTest::includeAndExclude()
{
  OptionData& options = OptionData::instanceInternal();
  const QDir custom(simulatorPath(QStringLiteral("XP12")) + QStringLiteral("/Custom Scenery"));

  QCOMPARE(queryText(FsPaths::XPLANE_12, BRAVO), QStringLiteral("Bravo Addon 1"));

  // Default airport if add-on is excluded
  options.databaseExclude = QStringList(custom.filePath(QStringLiteral("Bravo Addon")));
  bool loaded = load(FsPaths::XPLANE_12);
  options.databaseExclude.clear();
  QVERIFY(loaded);
  QCOMPARE(queryText(FsPaths::XPLANE_12, BRAVO), QStringLiteral("Bravo Default 0"));

  // Not highlighted as add-on
  options.databaseExcludeAddon = QStringList(custom.filePath(QStringLiteral("Bravo Addon")));
  loaded = load(FsPaths::XPLANE_12);
  options.databaseExcludeAddon.clear();
  QVERIFY(loaded);
  QCOMPARE(queryText(FsPaths::XPLANE_12, BRAVO), QStringLiteral("Bravo Addon 0"));

  // Additional folder
  options.databaseInclude = QStringList(custom.filePath(QStringLiteral("Disabled")));
  loaded = load(FsPaths::XPLANE_12);
  options.databaseInclude.clear();
  QVERIFY(loaded);
  QCOMPARE(queryText(FsPaths::XPLANE_12, AIRPORTS), QStringLiteral("TXAA,TXBB,TXCC,TXDD,TXHH,TXMM,TXXX"));
}

/* Navigation data in Custom Data replaces the default data */
void SceneryTest::customData()
{
  const QString path = simulatorPath(QStringLiteral("XP12"));
  const QStringList names({QStringLiteral("earth_fix.dat"), QStringLiteral("earth_nav.dat"), QStringLiteral("earth_awy.dat")});
  const QString sql(QStringLiteral("select ident from waypoint where ident like '%XAA' order by ident"));

  QCOMPARE(queryText(FsPaths::XPLANE_12, sql), QStringLiteral("FIXAA"));

  for(const QString& name : names)
  {
    QFile source(path + QStringLiteral("/Resources/default data/") + name), target(path + QStringLiteral("/Custom Data/") + name);
    QVERIFY(source.open(QIODevice::ReadOnly) && target.open(QIODevice::WriteOnly));
    target.write(source.readAll().replace("2401", "2402").replace("FIXAA", "NEXAA"));
  }

  const bool loaded = load(FsPaths::XPLANE_12);
  for(const QString& name : names)
    QVERIFY(QFile::remove(path + QStringLiteral("/Custom Data/") + name));
  QVERIFY(loaded);

  QCOMPARE(queryText(FsPaths::XPLANE_12, sql), QStringLiteral("NEXAA"));
  QCOMPARE(queryText(FsPaths::XPLANE_12, QStringLiteral("select airac_cycle from metadata")), QStringLiteral("2402"));

  // Own fixes are still used
  QCOMPARE(queryText(FsPaths::XPLANE_12, QStringLiteral("select region from waypoint where ident = 'MYFIX'")), QStringLiteral("ZZ"));

  // Back to default for the next tests
  QVERIFY(load(FsPaths::XPLANE_12));
  QCOMPARE(queryText(FsPaths::XPLANE_12, QStringLiteral("select airac_cycle from metadata")), QStringLiteral("2401"));
}

void SceneryTest::discardAfterLoading()
{
  const QByteArray hash = fileHash(databaseFile(FsPaths::XPLANE_12));
  QVERIFY(!hash.isEmpty());

  QVERIFY(load(FsPaths::XPLANE_12, DISCARD));
  QVERIFY2(progressTexts.last().contains(QStringLiteral("Done")), qPrintable(progressTexts.last()));
  QCOMPARE(numDialogs, 2); // Shown again
  QCOMPARE(fileHash(databaseFile(FsPaths::XPLANE_12)), hash);
  QVERIFY(!QFile::exists(manager->buildCompilingDatabaseFileName()));
  QVERIFY(!manager->isLoadingProgress());
}

void SceneryTest::cancelLoading()
{
  const QByteArray hash = fileHash(databaseFile(FsPaths::XPLANE_12));

  QVERIFY(load(FsPaths::XPLANE_12, CANCEL));
  QVERIFY(manager->databaseLoader->getResultFlags().testFlag(atools::fs::COMPILE_CANCELED));
  for(const QString& text : std::as_const(progressTexts))
    QVERIFY2(!text.contains(QStringLiteral("Done")), qPrintable(text)); // Not finished
  QCOMPARE(numDialogs, 2);
  QCOMPARE(fileHash(databaseFile(FsPaths::XPLANE_12)), hash);
  QVERIFY(!QFile::exists(manager->buildCompilingDatabaseFileName()));
  QVERIFY(manager->getDatabaseSim()->isOpen());
}

/* Needed file is missing. Old scenery library has to be kept. */
void SceneryTest::failedLoading()
{
  const QByteArray hash = fileHash(databaseFile(FsPaths::XPLANE_12));
  const QString filename = simulatorPath(QStringLiteral("XP12")) + QStringLiteral("/Resources/default data/earth_fix.dat");
  QVERIFY(QFile::rename(filename, filename + QStringLiteral(".old")));
  const bool loaded = load(FsPaths::XPLANE_12);
  QVERIFY(QFile::rename(filename + QStringLiteral(".old"), filename));

  QVERIFY(loaded);
  QVERIFY(manager->databaseLoader->getResultFlags().testFlag(atools::fs::COMPILE_FAILED));
  QVERIFY2(messages.join(QLatin1Char('\n')).contains(QStringLiteral("earth_fix.dat")), qPrintable(messages.join(QLatin1Char('\n'))));
  QCOMPARE(numDialogs, 2);
  QCOMPARE(fileHash(databaseFile(FsPaths::XPLANE_12)), hash);
  QVERIFY(!QFile::exists(manager->buildCompilingDatabaseFileName()));
  QVERIFY(manager->getDatabaseSim()->isOpen());
}

void SceneryTest::invalidPaths_data()
{
  QTest::addColumn<int>("type");
  QTest::addColumn<QStringList>("files"); // Folders end with slash
  QTest::addColumn<QString>("message"); // Empty if valid

  const QString community(QStringLiteral("Community/")), base(QStringLiteral("Official/OneStore/fs-base/"));
  const QString nav(QStringLiteral("Official/OneStore/fs-base-nav/")), data(QStringLiteral("Resources/default data/"));
  QTest::newRow("xp12 nothing") << int(FsPaths::XPLANE_12) << QStringList() << QStringLiteral("default data");
  QTest::newRow("xp12 no packs") << int(FsPaths::XPLANE_12) << QStringList({data}) << QStringLiteral("scenery_packs.ini");
  QTest::newRow("xp12 valid") << int(FsPaths::XPLANE_12) << QStringList({data, QStringLiteral("Custom Scenery/scenery_packs.ini")})
                              << QString();
  QTest::newRow("fsx nothing") << int(FsPaths::FSX) << QStringList() << QStringLiteral("scenery");
  QTest::newRow("fsx no config") << int(FsPaths::FSX) << QStringList({QStringLiteral("scenery/")}) << QStringLiteral("scenery.cfg");
  QTest::newRow("fsx empty config") << int(FsPaths::FSX) << QStringList({QStringLiteral("scenery/"), QStringLiteral("scenery.cfg")})
                                    << QStringLiteral("No valid scenery areas found");
  QTest::newRow("p3d nothing") << int(FsPaths::P3D_V5) << QStringList() << QStringLiteral("scenery");
  QTest::newRow("msfs nothing") << int(FsPaths::MSFS) << QStringList() << QStringLiteral("fs-base-nav");
  QTest::newRow("msfs no community") << int(FsPaths::MSFS) << QStringList({base, nav}) << QStringLiteral("Community");
  QTest::newRow("msfs incomplete") << int(FsPaths::MSFS) << QStringList({base, community}) << QStringLiteral("fs-base-nav");
  QTest::newRow("msfs valid") << int(FsPaths::MSFS) << QStringList({base, nav, community}) << QString();
}

/* Paths are checked before loading */
void SceneryTest::invalidPaths()
{
  QFETCH(int, type);
  QFETCH(QStringList, files);
  QFETCH(QString, message);

  QTemporaryDir dir(outputDir.filePath(QStringLiteral("paths-XXXXXX")));
  QVERIFY(dir.isValid() && isInside(dir.path()));
  for(const QString& name : std::as_const(files))
  {
    QVERIFY(QDir(dir.path()).mkpath(QFileInfo(dir.filePath(name)).path()));
    if(!name.endsWith(QLatin1Char('/')))
    {
      QFile file(dir.filePath(name));
      QVERIFY(file.open(QIODevice::WriteOnly));
      file.write(name.endsWith(QStringLiteral(".cfg")) ? "[General]\nTitle=Test\n" : "I\n1000 Version\nSCENERY\n");
    }
  }

  // Set values like user does in the dialog
  DatabaseDialog *dialog = manager->databaseDialog;
  const SimulatorTypeMap oldSimulators = dialog->simulators;
  const FsPaths::SimulatorType oldDialogType = dialog->currentFsType, oldType = manager->selectedFsType;
  const FsPaths::SimulatorType simulator = static_cast<FsPaths::SimulatorType>(type);
  dialog->simulators[simulator].basePath = dir.path();
  dialog->simulators[simulator].sceneryCfg = dir.filePath(QStringLiteral("scenery.cfg"));
  dialog->currentFsType = manager->selectedFsType = simulator;

  shownDialogTexts.clear();
  const bool valid = manager->checkValidBasePaths();
  dialog->simulators = oldSimulators;
  dialog->currentFsType = oldDialogType;
  manager->selectedFsType = oldType;

  const QString text = shownDialogTexts.join(QLatin1Char('\n'));
  QCOMPARE(valid, message.isEmpty());
  if(message.isEmpty())
    QVERIFY2(text.isEmpty(), qPrintable(text));
  else
  {
    QCOMPARE(shownDialogTexts.size(), 1);
    QVERIFY2(text.contains(message), qPrintable(text));
    QVERIFY2(QString(text).replace(QLatin1Char('\\'), QLatin1Char('/')).contains(dir.path()), qPrintable(text));
  }
}

/* Numbers in the load dialog have to match the loaded scenery */
void SceneryTest::databaseInfo()
{
  manager->updateDialogInfo(FsPaths::XPLANE_12);
  QTextDocument document;
  document.setHtml(manager->databaseDialog->ui->labelDatabaseInformation->text());
  const QString text = document.toPlainText().simplified();

  for(const char *str : {"Airports: 6", "VOR: 5", "ILS: 3", "NDB: 2", "Marker: 3", "Airspaces: 4", "AIRAC Cycle: 2401"})
    QVERIFY2(text.contains(QLatin1String(str)), qPrintable(text));
}

void SceneryTest::switchSimulator()
{
  const auto findAction = [this](FsPaths::SimulatorType type) -> QAction * {
                            for(QAction *action : std::as_const(manager->simDbActions))
                            {
                              if(action->data().value<FsPaths::SimulatorType>() == type)
                                return action;
                            }
                            return nullptr;
                          };

  for(FsPaths::SimulatorType type : {FsPaths::XPLANE_11, FsPaths::MSFS_2024, FsPaths::XPLANE_12})
  {
    QAction *action = findAction(type);
    QVERIFY(action != nullptr);
    QCOMPARE(action->text().contains(QStringLiteral("AIRAC Cycle 2401")), type != FsPaths::MSFS_2024);

    QSignalSpy spy(manager, &DatabaseManager::postDatabaseLoad);
    action->trigger();
    QCOMPARE(spy.size(), 1);
    QVERIFY(action->isChecked());
    QCOMPARE(manager->getCurrentSimulator(), type);
    QCOMPARE(QFileInfo(manager->getDatabaseSim()->databaseName()), QFileInfo(databaseFile(type)));
    QCOMPARE(manager->isDatabaseAnyXPlane(), type != FsPaths::MSFS_2024);

    // Queries use the new database
    const map::MapAirport airport = QueryManager::instance()->getQueriesGui()->getAirportQuerySim()->getAirportByIdent(QStringLiteral("TXAA"));
    QCOMPARE(airport.isValid(), type != FsPaths::MSFS_2024);
  }
}

void SceneryTest::simulatorFilePaths()
{
  const QString xp11 = simulatorPath(QStringLiteral("XP11")), xp12 = simulatorPath(QStringLiteral("XP12"));
  const auto clean = [](const QString& path) -> QString { return QDir::cleanPath(QDir::fromNativeSeparators(path)); };

  QCOMPARE(clean(manager->getSimulatorBasePath(FsPaths::XPLANE_11)), clean(xp11));
  QCOMPARE(clean(manager->getSimulatorBasePath(FsPaths::XPLANE_12)), clean(xp12));
  QCOMPARE(clean(manager->getSimulatorBasePathBest({FsPaths::XPLANE_11})), clean(xp11));
  QCOMPARE(clean(manager->getSimulatorBasePathBest({FsPaths::XPLANE_12, FsPaths::XPLANE_11})), clean(xp12));
  QCOMPARE(clean(manager->getSimulatorFilesPathBest({FsPaths::XPLANE_11}, QStringLiteral("default"))),
           clean(xp11 + QStringLiteral("/Output/FMS plans")));

  // Not installed
  QCOMPARE(manager->getSimulatorFilesPathBest({FsPaths::P3D_V3}, QStringLiteral("default")), QStringLiteral("default"));
}

// Airport queries ========================================================================================================

/* Get runways and airports. Pointers in the index of the program can be invalid. Therefore, build a new one from its objects. */
void SceneryTest::fetchRunways(map::MapResultIndex& index, const atools::geo::Rect& rect, const atools::geo::Pos& pos, bool noRunway)
{
  map::MapResultIndex source;

  // Invalid position avoids sorting which reads the objects
  QueryManager::instance()->getQueriesGui()->getAirportQuerySim()->getRunwaysAndAirports(source, rect, atools::geo::Pos(), noRunway);
  index.add(source.result);
  index.sort(pos);
}

/* Index has to point to the objects which it contains */
void SceneryTest::runwayIndexPointers()
{
  map::MapResultIndex index;
  QueryManager::instance()->getQueriesGui()->getAirportQuerySim()->
  getRunwaysAndAirports(index, atools::geo::Rect(9.9f, 50.1f, 10.1f, 49.9f), atools::geo::Pos(), true);
  QCOMPARE(index.size(), 2);
  QCOMPARE(index.result.runways.size(), 2);

  // Compare only addresses and do not access the objects
  int invalid = 0;
  for(const map::MapBase *base : std::as_const(index))
  {
    if(base != &index.result.runways.at(0) && base != &index.result.runways.at(1))
      invalid++;
  }
  KNOWN_BUG("AirportQuery::getRunwaysAndAirports() adds single objects. List is moved in memory and index points to deleted objects");
  QCOMPARE(invalid, 0);
}

/* TXAA has runways 09/27 (50 N, 10 - 10.04 E) and 18/36 (10.02 E, 49.995 - 50.01 N) */
void SceneryTest::nearestRunways()
{
  AirportQuery *query = QueryManager::instance()->getQueriesGui()->getAirportQuerySim();
  const auto names = [this, query](const atools::geo::Rect& rect, const atools::geo::Pos& pos, bool noRunway) -> QString {
                       map::MapResultIndex index;
                       fetchRunways(index, rect, pos, noRunway);
                       QStringList list;
                       for(const map::MapBase *base : std::as_const(index))
                       {
                         if(const map::MapRunway *runway = base->asPtr<map::MapRunway>())
                           list.append(query->getRunwayEndById(runway->primaryEndId).name);
                         else if(const map::MapAirport *airport = base->asPtr<map::MapAirport>())
                           list.append(query->getAirportById(airport->id).ident); // Objects are not complete
                       }
                       return list.join(QLatin1Char(','));
                     };

  const atools::geo::Rect alpha(9.9f, 50.1f, 10.1f, 49.9f), hotel(10.9f, 51.3f, 11.3f, 50.9f);

  // Near end of 27 and near end of 18
  QCOMPARE(names(alpha, atools::geo::Pos(10.045f, 50.f), true), QStringLiteral("09,18"));
  QCOMPARE(names(alpha, atools::geo::Pos(10.02f, 50.02f), true), QStringLiteral("18,09"));

  // Seaplane base and heliport not having a runway
  QCOMPARE(names(hotel, atools::geo::Pos(11.2f, 51.2f), true), QStringLiteral("TXHH,01"));
  QCOMPARE(names(hotel, atools::geo::Pos(11.f, 51.f), true), QStringLiteral("01,TXHH"));
  QCOMPARE(names(hotel, atools::geo::Pos(11.2f, 51.2f), false), QStringLiteral("01"));
  QCOMPARE(names(atools::geo::Rect(0.f, 1.f, 1.f, 0.f), atools::geo::Pos(0.5f, 0.5f), true), QString());

  // Rectangle crossing the anti-meridian and touching the other side of the world only
  QCOMPARE(names(atools::geo::Rect(170.f, 60.f, -170.f, 40.f), atools::geo::Pos(180.f, 50.f), true), QString());
}

void SceneryTest::bestRunway()
{
  AirportQuery *query = QueryManager::instance()->getQueriesGui()->getAirportQuerySim();
  const float any = map::INVALID_HEADING_VALUE;
  const auto best = [this, query](float lonx, float laty, float heading, float distance, float deviation) -> QString {
                      const atools::geo::Pos pos(lonx, laty);
                      map::MapResultIndex index;
                      fetchRunways(index, atools::geo::Rect(lonx - 1.f, laty + 1.f, lonx + 1.f, laty - 1.f), pos, true);
                      map::MapRunwayEnd end;
                      map::MapAirport airport;
                      query->bestRunwayEndAndAirport(end, airport, index, pos, heading, distance, deviation);
                      return airport.ident + QLatin1Char(' ') + end.name;
                    };

  // Take off and landing in both directions on 09/27
  QCOMPARE(best(10.005f, 50.f, 88.f, 1000.f, 20.f), QStringLiteral("TXAA 09"));
  QCOMPARE(best(10.005f, 50.f, 275.f, 1000.f, 20.f), QStringLiteral("TXAA 27"));

  // At the crossing. The heading decides. 355 degrees is near 0.
  QCOMPARE(best(10.02f, 50.f, 355.f, 1000.f, 20.f), QStringLiteral("TXAA 36"));
  QCOMPARE(best(10.02f, 50.f, 5.f, 1000.f, 20.f), QStringLiteral("TXAA 36"));
  QCOMPARE(best(10.02f, 50.f, 181.f, 1000.f, 20.f), QStringLiteral("TXAA 18"));

  // Heading does not match any runway or is too far away. 0.02 degree latitude are 2.2 km.
  QCOMPARE(best(10.02f, 50.f, 135.f, 1000.f, 20.f), QStringLiteral(" "));
  QCOMPARE(best(10.02f, 50.03f, 180.f, 2000.f, 20.f), QStringLiteral(" "));
  QCOMPARE(best(10.02f, 50.03f, 180.f, 2400.f, 20.f), QStringLiteral("TXAA 18"));

  // Helicopter: nearest end or airport without runway
  QCOMPARE(best(10.035f, 50.f, 88.f, 1000.f, any), QStringLiteral("TXAA 27"));
  QCOMPARE(best(11.2f, 51.2005f, 88.f, 1000.f, any), QStringLiteral("TXHH "));

  // Fixed wing aircraft do not use the heliport
  QCOMPARE(best(11.2f, 51.2005f, 88.f, 1000.f, 20.f), QStringLiteral(" "));
}

void SceneryTest::startPositions()
{
  AirportQuery *query = QueryManager::instance()->getQueriesGui()->getAirportQuerySim();
  const map::MapAirport airport = query->getAirportByIdent(QStringLiteral("TXAA"));
  QVERIFY(airport.isValid());

  const atools::geo::Pos center(10.02f, 50.f);
  map::MapStart start;
  query->startByNameAndPos(start, airport.id, QStringLiteral("27"), center);
  QCOMPARE(start.runwayName, QStringLiteral("27"));
  QCOMPARE(start.startType, QChar('R'));
  QVERIFY(start.position.almostEqual(atools::geo::Pos(10.04f, 50.f), 0.001f));

  query->startByNameAndPos(start, airport.id, QStringLiteral("18"), center);
  QCOMPARE(start.runwayName, QStringLiteral("18"));

  // Helipad
  query->startByNameAndPos(start, airport.id, QStringLiteral("01"), atools::geo::Pos(10.01f, 50.005f));
  QCOMPARE(start.startType, QChar('H'));

  // Invalid if not found
  query->startByNameAndPos(start, airport.id, QStringLiteral("14"), center);
  QVERIFY(!start.isValid());
}

/* Names on the map are shortened until they fit */
void SceneryTest::parkingNames()
{
  AirportQuery *query = QueryManager::instance()->getQueriesGui()->getAirportQuerySim();
  const QFontMetrics metrics{QApplication::font()};
  map::MapParking parking;
  parking.name = QStringLiteral("Gate A 11");
  parking.number = -1; // X-Plane

  const auto name = [&metrics, &parking, query](const QString& fit) -> QString {
                      return query->parkingNameForSize(parking, metrics, metrics.horizontalAdvance(fit) + 0.4f, false);
                    };
  QCOMPARE(name(QStringLiteral("Gate A 11")), QStringLiteral("Gate A 11"));
  QCOMPARE(name(QStringLiteral("G A 11")), QStringLiteral("G A 11"));
  QCOMPARE(name(QStringLiteral("A 11")), QStringLiteral("A 11"));
  QCOMPARE(name(QStringLiteral("A11")), QStringLiteral("A11"));
  QCOMPARE(name(QStringLiteral("11")), QStringLiteral("11"));

  // From cache only
  QCOMPARE(query->parkingNameForSize(parking, metrics, metrics.horizontalAdvance(QStringLiteral("11")) + 0.4f, true), QStringLiteral("11"));
  QCOMPARE(query->parkingNameForSize(parking, metrics, 5000.f, true), QString());

  // FSX and MSFS with number and suffix
  parking.name = QStringLiteral("GB");
  parking.number = 12;
  parking.suffix = QStringLiteral("C");
  QCOMPARE(query->parkingNameForSize(parking, metrics, 5000.f, false), QStringLiteral("Gate B 12C"));
}

QObject *createSceneryTest()
{
  return new SceneryTest;
}

#include "scenerytest.moc"
