/*****************************************************************************
* Copyright 2015-2026 Alexander Barthel alex@littlenavmap.org
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*****************************************************************************/

#include "db/databasemanager.h"

#include "app/navapp.h"
#include "atools.h"
#include "common/constants.h"
#include "common/settingsmigrate.h"
#include "db/databasedialog.h"
#include "db/databaseloader.h"
#include "db/dbtools.h"
#include "fs/db/databasemeta.h"
#include "fs/navdatabase.h"
#include "fs/online/onlinedatamanager.h"
#include "fs/scenery/aircraftindex.h"
#include "fs/scenery/languagejson.h"
#include "fs/userdata/logdatamanager.h"
#include "fs/userdata/userdatamanager.h"
#include "fs/xp/scenerypacks.h"
#include "gui/dialog.h"
#include "gui/helphandler.h"
#include "gui/signalblocker.h"
#include "gui/simplewaitdialog.h"
#include "gui/tools.h"
#include "gui/widgetzoomhandler.h"
#include "io/fileroller.h"
#include "options/optiondata.h"
#include "settings/settings.h"
#include "sql/sqldatabase.h"
#include "sql/sqlexception.h"
#include "sql/sqltransaction.h"
#include "sql/sqlutil.h"
#include "track/trackmanager.h"
#include "ui_mainwindow.h"
#include "util/version.h"

#include <QDir>
#include <QStringBuilder>
#include <QActionGroup>
#include <QTimer>

using atools::sql::SqlUtil;
using atools::fs::NavDatabase;
using atools::settings::Settings;
using atools::sql::SqlDatabase;
using atools::sql::SqlTransaction;
using atools::fs::db::DatabaseMeta;
using atools::fs::FsPaths;
using atools::gui::SimpleWaitDialogWidget;
using atools::gui::Application;
using atools::gui::Dialog;
using atools::gui::HelpHandler;
using atools::gui::SignalBlocker;

// Maximum age of database before showing a warning dialog - 60 days
const static int MAX_AGE_SECONDS = 60 * 24 * 3600;

#ifdef Q_OS_WIN
// Note dialog letting user know about loading time
const static int SIMCONNECT_LOADING_MINUTES_MIN = 10;
const static int SIMCONNECT_LOADING_MINUTES_MAX = 15;
#endif

DatabaseManager::DatabaseManager(QWidget *parent, bool verbose)
  : QObject(parent), parentWidget(parent)
{
  databaseMetaText = tr("<b>Last Database Update:</b> %1. <b>Database Version:</b> %2. <b>Current Version:</b> %3. %4</b>");
  databaseAiracCycleText = tr(" <b>AIRAC Cycle:</b> %1.");

  dialog = new Dialog(parentWidget);

  // Keeps MSFS translations from table "translation" in memory
  languageIndex = new atools::fs::scenery::LanguageJson;

  // Aircraft config read from MSFS folders to get more user aircraft details
  atools::settings::Settings& settings = atools::settings::Settings::instance();
  aircraftIndex = new atools::fs::scenery::AircraftIndex(settings.getAndStoreValue(lnm::OPTIONS_AIRCRAFTINDEX_DEBUG, false).toBool());

  // Also loads list of simulators from settings ======================================
  restoreState();

  databaseDirectory = Settings::getPath() % QDir::separator() % lnm::DATABASE_DIR;
  if(!QDir().mkpath(databaseDirectory))
    qWarning() << "Cannot create db dir" << databaseDirectory;

  QString name = buildDatabaseFileName(FsPaths::NAVIGRAPH);
  if(name.isEmpty() && !QFile::exists(name))
    // Set to off if not database found
    navDatabaseStatus = navdb::OFF;

  // Find simulators by default registry entries and pre-fill the navDatabaseStatus if the list is empty (i.e. new)
  simulators.fillDefault(simulators.isEmpty() ? navDatabaseStatus : navdb::UNKNOWN);

  // Take navdatabase status from current sim selection
  navDatabaseStatus = simulators[currentFsType].navDatabaseStatus;

  // Find any stale databases that do not belong to a simulator and update installed and has database flags
  updateSimulatorFlags();

  if(verbose)
  {
    qInfo() << Q_FUNC_INFO << "Detected simulators =====================================================";
    for(auto it = simulators.constBegin(); it != simulators.constEnd(); ++it)
      qInfo() << Q_FUNC_INFO << it.key() << it.value();
  }

  // Correct if current simulator is invalid
  correctSimulatorType();

  if(verbose)
    qInfo() << Q_FUNC_INFO << "fs type" << currentFsType;

  if(parentWidget != nullptr)
  {
    databaseDialog = new DatabaseDialog(parentWidget, simulators);
    databaseDialog->setReadInactive(readInactive);
    databaseDialog->setReadAddOnXml(readAddOnXml);

    connect(databaseDialog, &DatabaseDialog::simulatorChanged, this, &DatabaseManager::simulatorChangedFromComboBox);
  }

  SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_SIM);
  SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_NAV);
  SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_DLG_INFO_TEMP);
  SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_TEMP);

  databaseSim = new SqlDatabase(dbtools::DATABASE_NAME_SIM);
  databaseNav = new SqlDatabase(dbtools::DATABASE_NAME_NAV);

  if(parentWidget != nullptr)
  {
    // Open only for instantiation in main window and not in main function
    SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_USER);
    SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_TRACK);
    SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_LOGBOOK);
    SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_ONLINE);

    // Airspace databases
    SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_USER_AIRSPACE);
    SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_SIM_AIRSPACE);
    SqlDatabase::addDatabase(dbtools::DATABASE_TYPE, dbtools::DATABASE_NAME_NAV_AIRSPACE);

    // Variable databases (user can edit or program downloads data)
    databaseUser = new SqlDatabase(dbtools::DATABASE_NAME_USER);
    databaseTrack = new SqlDatabase(dbtools::DATABASE_NAME_TRACK);
    databaseLogbook = new SqlDatabase(dbtools::DATABASE_NAME_LOGBOOK);
    databaseOnline = new SqlDatabase(dbtools::DATABASE_NAME_ONLINE);

    // Airspace databases
    databaseUserAirspace = new SqlDatabase(dbtools::DATABASE_NAME_USER_AIRSPACE);

    // ... as duplicate connections to sim and nav databases but independent of nav switch
    databaseSimAirspace = new SqlDatabase(dbtools::DATABASE_NAME_SIM_AIRSPACE);
    databaseNavAirspace = new SqlDatabase(dbtools::DATABASE_NAME_NAV_AIRSPACE);

    // Open user point database =================================
    openWriteableDatabase(databaseUser, "userdata", {"userdata", "undo_data"}, true /* backup */);
    userdataManager = new atools::fs::userdata::UserdataManager(databaseUser);
    if(!userdataManager->hasSchema())
      userdataManager->createSchema(false /* verboseLogging */);
    else
      userdataManager->updateSchema();

    // Open logbook database =================================
    openWriteableDatabase(databaseLogbook, "logbook", {"logbook", "undo_data"}, true /* backup */);
    logdataManager = new atools::fs::userdata::LogdataManager(databaseLogbook);
    if(!logdataManager->hasSchema())
      logdataManager->createSchema(false /* verboseLogging */);
    else
      logdataManager->updateSchema();

    // Open user airspace database =================================
    openWriteableDatabase(databaseUserAirspace, "userairspace", QStringList(), false /* backup */);
    if(!SqlUtil(databaseUserAirspace).hasTable("boundary"))
    {
      SqlTransaction transaction(databaseUserAirspace);
      // Create schema on demand
      dbtools::createEmptySchema(databaseUserAirspace, true /* boundary only */);
      transaction.commit();
    }

    // Open track database =================================
    openWriteableDatabase(databaseTrack, "track", QStringList(), false /* backup */);
    trackManager = new TrackManager(databaseTrack, databaseNav);
    trackManager->createSchema(false /* verboseLogging */);
    // trackManager->initQueries();

    // Open online network database ==============================
    bool verbose = settings.getAndStoreValue(lnm::OPTIONS_WHAZZUP_PARSER_DEBUG, false).toBool();

    openWriteableDatabase(databaseOnline, "onlinedata", QStringList(), false /* backup */);
    onlinedataManager = new atools::fs::online::OnlinedataManager(databaseOnline, verbose);
    onlinedataManager->createSchema();
    onlinedataManager->initQueries();

    if(migrate::getOptionsVersion().isValid() && migrate::getOptionsVersion() <= atools::util::Version("2.8.1.beta"))
    {
      qDebug() << Q_FUNC_INFO << "Cleaning undo/redo in logbook and userdata";
      logdataManager->clearUndoRedoData();
      userdataManager->clearUndoRedoData();
    }
  }

  // Run if instantiated from the GUI
  if(parentWidget != nullptr)
  {
    databaseLoader = new DatabaseLoader(parentWidget);
    connect(databaseLoader, &DatabaseLoader::loadingFinished, this, &DatabaseManager::loadSceneryInternalPost);

    // Correct navdata selection automatically if enabled
    assignSceneryCorrection();
  }
}

DatabaseManager::~DatabaseManager()
{
  // Delete simulator switch actions
  freeActions();

  ATOOLS_DELETE_LOG(databaseLoader);
  ATOOLS_DELETE_LOG(databaseDialog);
  ATOOLS_DELETE_LOG(dialog);
  ATOOLS_DELETE_LOG(userdataManager);
  ATOOLS_DELETE_LOG(trackManager);
  ATOOLS_DELETE_LOG(logdataManager);
  ATOOLS_DELETE_LOG(onlinedataManager);

  closeAllDatabases();
  closeUserDatabase();
  closeTrackDatabase();
  closeLogDatabase();
  closeUserAirspaceDatabase();
  closeOnlineDatabase();

  ATOOLS_DELETE_LOG(databaseSim);
  ATOOLS_DELETE_LOG(databaseNav);
  ATOOLS_DELETE_LOG(databaseUser);
  ATOOLS_DELETE_LOG(databaseTrack);
  ATOOLS_DELETE_LOG(databaseLogbook);
  ATOOLS_DELETE_LOG(databaseOnline);
  ATOOLS_DELETE_LOG(databaseUserAirspace);
  ATOOLS_DELETE_LOG(databaseSimAirspace);
  ATOOLS_DELETE_LOG(databaseNavAirspace);
  ATOOLS_DELETE_LOG(languageIndex);
  ATOOLS_DELETE_LOG(aircraftIndex);

  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_SIM);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_NAV);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_USER);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_TRACK);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_LOGBOOK);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_DLG_INFO_TEMP);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_TEMP);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_USER_AIRSPACE);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_SIM_AIRSPACE);
  SqlDatabase::removeDatabase(dbtools::DATABASE_NAME_NAV_AIRSPACE);
}

bool DatabaseManager::checkIncompatibleDatabases(bool *databasesErased)
{
  bool ok = true;

  if(databasesErased != nullptr)
    *databasesErased = false;

  // Need empty block to delete sqlDb before removing driver
  {
    // Create a temporary database
    SqlDatabase db(dbtools::DATABASE_NAME_TEMP);
    QStringList databaseNames, databaseFiles;

    // Collect all incompatible databases

    for(auto it = simulators.constBegin(); it != simulators.constEnd(); ++it)
    {
      QString dbName = buildDatabaseFileName(it.key());
      if(QFile::exists(dbName))
      {
        // Database file exists
        db.setDatabaseName(dbName);
        db.open(false /* readonly */);

        DatabaseMeta meta(&db);
        if(!meta.hasSchema())
          // No schema create an empty one anyway
          dbtools::createEmptySchema(&db);
        else if(!meta.isDatabaseCompatible())
        {
          // Not compatible add to list
          databaseNames.append("<i>" % FsPaths::typeToDisplayName(it.key()) % "</i>");
          databaseFiles.append(dbName);
          qWarning() << "Incompatible database" << dbName;
        }
        db.close();
      }
    }

    // Delete the dummy database without dialog if needed
    QString dummyName = buildDatabaseFileName(atools::fs::FsPaths::NONE);
    db.setDatabaseName(dummyName);
    db.open(false /* readonly */);
    DatabaseMeta meta(&db);
    if(!meta.hasSchema() || !meta.isDatabaseCompatible())
    {
      qDebug() << Q_FUNC_INFO << "Updating dummy database" << dummyName;
      dbtools::createEmptySchema(&db);
    }
    db.close();

    if(!databaseNames.isEmpty())
    {
      QString msg, trailingMsg;
      if(databaseNames.size() == 1)
      {
        msg = tr("The database for the simulator "
                 "below is not compatible with this program version or was incompletely loaded:<br/><br/>"
                 "%1<br/><br/>Erase it?<br/><br/>%2");
        trailingMsg = tr("You can reload the Scenery Library Database again after erasing.");
      }
      else
      {
        msg = tr("The databases for the simulators "
                 "below are not compatible with this program version or were incompletely loaded:<br/><br/>"
                 "%1<br/><br/>Erase them?<br/><br/>%2");
        trailingMsg = tr("You can reload these Scenery Library Databases again after erasing.");
      }

      // Avoid the splash screen hiding the dialog
      Application::closeSplashScreen();

      QMessageBox box(QMessageBox::Question, QCoreApplication::applicationName(), msg.arg(databaseNames.join("<br/>"), trailingMsg),
                      QMessageBox::No | QMessageBox::Yes, parentWidget);
      box.button(QMessageBox::No)->setText(tr("&No and Exit Application"));
      box.button(QMessageBox::Yes)->setText(tr("&Erase"));
      box.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
      box.setWindowModality(Qt::ApplicationModal);
      box.setTextInteractionFlags(Qt::TextSelectableByMouse);

      int result = box.exec();

      if(result == QMessageBox::No)
        // User does not want to erase incompatible databases - exit application
        ok = false;
      else if(result == QMessageBox::Yes)
      {
        atools::gui::SimpleWaitDialog simpleWaitDialog(parentWidget, tr("Deleting ..."));

        int i = 0;
        for(const QString& dbfile : databaseFiles)
        {
          simpleWaitDialog.setLabelText(tr("Erasing database for %1 ...").arg(databaseNames.at(i)));

          if(QFile::remove(dbfile))
          {
            qInfo() << "Removed" << dbfile;

            // Create new database
            db.setDatabaseName(dbfile);
            db.open();
            dbtools::createEmptySchema(&db);
            db.close();

            if(databasesErased != nullptr)
              *databasesErased = true;
          }
          else
          {
            qWarning() << "Removing database failed" << dbfile;
            Dialog::warning(parentWidget, tr("Deleting of database<br/><br/>\"%1\"<br/><br/>failed.<br/><br/>"
                                             "Remove the database file manually and restart the program.").arg(dbfile));
            ok = false;
          }
          i++;
        }
      }
    }
  }
  return ok;
}

void DatabaseManager::checkCopyAndPrepareDatabases()
{
  QDateTime appLastLoad = QDateTime::fromMSecsSinceEpoch(0), settingsLastLoad = QDateTime::fromMSecsSinceEpoch(0);
  QString appCycle, settingsCycle;
  QString appSource, settingsSource;

  // Database in installation/application folder =============================
  QString appDb = buildDatabaseFileNameAppDir(FsPaths::NAVIGRAPH);
  bool hasAppMeta = false;

  // Open databases and get loading timestamp from metadata
  if(QFile::exists(appDb))
  {
    const DatabaseMeta appMeta = databaseMetadataFromFile(appDb);
    appLastLoad = appMeta.getLastLoadTime();
    appCycle = appMeta.getAiracCycle();
    appSource = appMeta.getDataSource();
    hasAppMeta = true;
  }

  // Database in settings folder =============================
  QString settingsDb = buildDatabaseFileName(FsPaths::NAVIGRAPH);
  bool hasSettingsMeta = false, settingsNeedsPreparation = false;
  if(QFile::exists(settingsDb))
  {
    // Database in settings directory
    const DatabaseMeta settingsMeta = databaseMetadataFromFile(settingsDb);
    settingsLastLoad = settingsMeta.getLastLoadTime();
    settingsCycle = settingsMeta.getAiracCycle();
    settingsSource = settingsMeta.getDataSource();
    settingsNeedsPreparation = settingsMeta.hasScript();
    hasSettingsMeta = true;
  }

  int appCycleNum = appCycle.toInt();
  int settingsCycleNum = settingsCycle.toInt();

  qInfo() << Q_FUNC_INFO << "settings database" << settingsDb << settingsLastLoad << settingsCycle;
  qInfo() << Q_FUNC_INFO << "app database" << appDb << appLastLoad << appCycle;
  qInfo() << Q_FUNC_INFO << "hasApp" << hasAppMeta << "hasDatabaseMeta" << hasSettingsMeta
          << "settingsNeedsPreparation" << settingsNeedsPreparation;

  if(hasAppMeta)
  {
    // Compare cycles first and then compilation time
    if(appCycleNum > settingsCycleNum || (appCycleNum == settingsCycleNum && appLastLoad > settingsLastLoad))
    {
      // We have a database in the application folder and it is newer than the one in the settings folder
      Application::showSplashScreenMessage(tr("Preparing %1 Database ...").arg(FsPaths::typeToDisplayName(FsPaths::NAVIGRAPH)));

      bool resultRemove = true, resultCopy = false;
      // Remove target
      if(hasSettingsMeta)
      {
        resultRemove = QFile(settingsDb).remove();
        qDebug() << Q_FUNC_INFO << "removed" << settingsDb << resultRemove;
      }

      // Copy to target
      if(resultRemove)
      {
        resultCopy = QFile(appDb).copy(settingsDb);
        qDebug() << Q_FUNC_INFO << "copied" << appDb << "to" << settingsDb << resultCopy;
      }

      // Create indexes and delete script afterwards
      if(resultRemove && resultCopy)
      {
        SqlDatabase tempDb(dbtools::DATABASE_NAME_TEMP);
        dbtools::openDatabaseFile(&tempDb, settingsDb, false /* readonly */, true /* createSchema */);
        NavDatabase::runPreparationScript(tempDb);

        tempDb.analyze();
        dbtools::closeDatabaseFile(&tempDb);
        settingsNeedsPreparation = false;
      }

      if(!resultRemove)
        Dialog::warning(parentWidget, tr("Deleting of database<br/><br/>\"%1\"<br/><br/>failed.<br/><br/>"
                                         "Remove the database file manually and restart the program.").arg(settingsDb));

      if(!resultCopy)
        Dialog::warning(parentWidget, tr("Cannot copy database<br/><br/>\"%1\"<br/><br/>to<br/><br/>"
                                         "\"%2\"<br/><br/>.").arg(appDb, settingsDb));
    }
  }

  if(settingsNeedsPreparation && hasSettingsMeta)
  {
    Application::showSplashScreenMessage(tr("Preparing %1 Database ...").arg(FsPaths::typeToDisplayName(FsPaths::NAVIGRAPH)));

    SqlDatabase tempDb(dbtools::DATABASE_NAME_TEMP);
    dbtools::openDatabaseFile(&tempDb, settingsDb, false /* readonly */, true /* createSchema */);

    // Delete all tables that are not used in Little Navmap versions > 2.4.5
    if(atools::util::Version(QApplication::applicationVersion()) > atools::util::Version(2, 4, 5))
      NavDatabase::runPreparationPost245(tempDb);

    // Executes all statements like create index in the table script and deletes it afterwards
    NavDatabase::runPreparationScript(tempDb);

    tempDb.vacuum();
    tempDb.analyze();
    dbtools::closeDatabaseFile(&tempDb);
  }
}

bool DatabaseManager::isDatabaseAnyXPlane() const
{
  return atools::fs::FsPaths::isAnyXplane(currentFsType);
}

bool DatabaseManager::isDatabaseAnyMsfs() const
{
  return atools::fs::FsPaths::isAnyMsfs(currentFsType);
}

bool DatabaseManager::isAirportDatabaseXPlane(bool navdata) const
{
  if(navdata)
    // Fetch from navdatabase - X-Plane airport only if navdata is not used
    return atools::fs::FsPaths::isAnyXplane(currentFsType) && navDatabaseStatus == navdb::OFF;
  else
    // Fetch from sim database - X-Plane airport only if navdata is not used for all
    return atools::fs::FsPaths::isAnyXplane(currentFsType) && navDatabaseStatus != navdb::ALL;
}

QString DatabaseManager::getCurrentSimulatorBasePath() const
{
  return getSimulatorBasePath(currentFsType);
}

QString DatabaseManager::getSimulatorBasePath(atools::fs::FsPaths::SimulatorType type) const
{
  return simulators.value(type).basePath;
}

QString DatabaseManager::getSimulatorFilesPathBest(const FsPaths::SimulatorTypeList& types, const QString& defaultPath) const
{
  QString path;
  FsPaths::SimulatorType type = simulators.getBestInstalled(types);
  switch(type)
  {
    // All not depending on installation path which might be changed by the user
    case atools::fs::FsPaths::FSX:
    case atools::fs::FsPaths::FSX_SE:
    case atools::fs::FsPaths::P3D_V3:
    case atools::fs::FsPaths::P3D_V4:
    case atools::fs::FsPaths::P3D_V5:
    case atools::fs::FsPaths::P3D_V6:
    case atools::fs::FsPaths::MSFS:
    case atools::fs::FsPaths::MSFS_2024:
      // Ignore user changes of path for now
      path = FsPaths::getFilesPath(type);
      break;

    case atools::fs::FsPaths::XPLANE_11:
    case atools::fs::FsPaths::XPLANE_12:
      {
        // Might change with base path by user
        QString base = getSimulatorBasePath(type);
        if(!base.isEmpty())
          path = atools::buildPathNoCase({base, "Output", "FMS plans"});
      }
      break;

    case atools::fs::FsPaths::DFD:
    case atools::fs::FsPaths::ALL_SIMULATORS:
    case atools::fs::FsPaths::NONE:
      break;
  }
  return path.isEmpty() ? defaultPath : path;
}

QString DatabaseManager::getSimulatorBasePathBest(const FsPaths::SimulatorTypeList& types) const
{
  FsPaths::SimulatorType type = simulators.getBestInstalled(types);
  switch(type)
  {
    // All not depending on installation path which might be changed by the user
    case atools::fs::FsPaths::FSX:
    case atools::fs::FsPaths::FSX_SE:
    case atools::fs::FsPaths::P3D_V3:
    case atools::fs::FsPaths::P3D_V4:
    case atools::fs::FsPaths::P3D_V5:
    case atools::fs::FsPaths::P3D_V6:
    case atools::fs::FsPaths::XPLANE_11:
    case atools::fs::FsPaths::XPLANE_12:
    case atools::fs::FsPaths::MSFS:
    case atools::fs::FsPaths::MSFS_2024:
      return FsPaths::getBasePath(type);

    case atools::fs::FsPaths::DFD:
    case atools::fs::FsPaths::ALL_SIMULATORS:
    case atools::fs::FsPaths::NONE:
      return QString();
  }
  return QString();
}

atools::sql::SqlDatabase *DatabaseManager::getDatabaseOnline() const
{
  return onlinedataManager->getDatabase();
}

void DatabaseManager::insertSimSwitchActions()
{
  qDebug() << Q_FUNC_INFO;
  Ui::MainWindow *ui = NavApp::getMainUi();

  freeActions();

  // Create group to get radio button like behavior
  simDbActionGroup = new QActionGroup(ui->menuDatabase);

  // Sort keys to avoid random order
  QList<FsPaths::SimulatorType> keys = simulators.keys();
  QList<FsPaths::SimulatorType> sims;
  std::sort(keys.begin(), keys.end(), [](FsPaths::SimulatorType t1, FsPaths::SimulatorType t2) {
    return FsPaths::typeToShortName(t1) < FsPaths::typeToShortName(t2);
  });

  // Add real simulators first ===============================================
  for(atools::fs::FsPaths::SimulatorType type : std::as_const(keys))
  {
    const FsPathType pathType = simulators.value(type);

    if(pathType.isInstalled || pathType.hasDatabase)
      // Create an action for each simulator installation or database found
      sims.append(type);
  }

  // Insert actions to group and menu ======================
  int index = 1;
  bool foundSim = false, foundDb = false;
  for(atools::fs::FsPaths::SimulatorType type : sims)
  {
    insertSimSwitchAction(type, ui->menuViewAirspaceSource->menuAction(), ui->menuDatabase, index++);
    foundSim |= simulators.value(type).isInstalled;
    foundDb |= simulators.value(type).hasDatabase;
  }

  // Connect now to avoid signals during creation ======================
  for(QAction *action : std::as_const(simDbActions))
    connect(action, &QAction::triggered, this, &DatabaseManager::switchSimFromMainMenu);

  // Insert disabled action if nothing was found at all ===============================
  if(!foundDb && !foundSim)
    insertSimSwitchAction(atools::fs::FsPaths::NONE, ui->menuViewAirspaceSource->menuAction(), ui->menuDatabase, index++);

  menuDbSeparator = ui->menuDatabase->insertSeparator(ui->menuViewAirspaceSource->menuAction());

  // Update Reload scenery item ===============================
  ui->actionReloadScenery->setEnabled(foundSim);
  if(foundSim)
    ui->actionReloadScenery->setText(tr("&Load Scenery Library ..."));
  else
    ui->actionReloadScenery->setText(tr("Load Scenery Library (no simulator)"));

  // Noting to select if there is only one option ========================
  if(simDbActions.size() == 1)
    simDbActions.constFirst()->setDisabled(true);

  // Insert Navigraph menu ==================================
  QString file = buildDatabaseFileName(FsPaths::NAVIGRAPH);

  if(!file.isEmpty())
  {
    // 14 29  2026-10-29T08:46:27.502 1 2611  2910261126  JEPPESEN  A424Export 2.193.1.0 little-navmap
    const DatabaseMeta meta = databaseMetadataFromFile(file);
    QString suffix, cycle = meta.getAiracCycle();

    // 2609: 0309011026
    // 2611: 2910261126
    // QDate validFrom = QDate::fromString(meta.getValidThrough().mid(0, 4) % meta.getValidThrough().right(2), "ddMMYY");

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    QDate validTo = QDate::fromString(meta.getValidThrough().mid(4, 4) % meta.getValidThrough().right(2), "ddMMyy", 2000);
#else
    QDate validTo = QDate::fromString(meta.getValidThrough().mid(4, 4) % QStringLiteral("20") % meta.getValidThrough().right(2),
                                      "ddMMyyyy");
#endif
    if(!cycle.isEmpty())
    {
      if(validTo.isValid())
        suffix = tr(" - AIRAC Cycle %1, valid until %2").arg(cycle, QLocale().toString(validTo, QLocale::ShortFormat));
      else
        suffix = tr(" - AIRAC Cycle %1").arg(cycle);
    }
    else
      suffix = tr(" - No AIRAC Cycle");

    if(!meta.hasAirports())
      suffix += tr(" (database is empty)");

    QString dbname = FsPaths::typeToDisplayName(FsPaths::NAVIGRAPH);
    navDbSubMenu = new QMenu(tr("&%1%2").arg(dbname, suffix));
    navDbSubMenu->setToolTipsVisible(NavApp::isMenuToolTipsVisible());

    // Automatic =============================================================================
    navDbActionAuto = new QAction(tr("&Select Automatically"), navDbSubMenu);
    navDbActionAuto->setCheckable(true);
    navDbActionAuto->setChecked(navDatabaseAuto);
    navDbActionAuto->setStatusTip(tr("Select best navdata mode for simulator"));
    navDbSubMenu->addAction(navDbActionAuto);
    navDbSubMenu->addSeparator();

    // Navigraph selections ==================================================================
    navDbActionGroup = new QActionGroup(navDbSubMenu);
    navDbActionAll = new QAction(tr("Use %1 for &all Features").arg(dbname), navDbActionGroup);
    navDbActionAll->setCheckable(true);
    navDbActionAll->setChecked(navDatabaseStatus == navdb::ALL);
    navDbActionAll->setStatusTip(tr("Use all of %1 database features").arg(dbname));
    navDbActionAll->setActionGroup(navDbActionGroup);
    navDbSubMenu->addAction(navDbActionAll);

    navDbActionMixed = new QAction(tr("Use %1 for &Navaids and Procedures").arg(dbname), navDbActionGroup);
    navDbActionMixed->setCheckable(true);
    navDbActionMixed->setChecked(navDatabaseStatus == navdb::MIXED);
    navDbActionMixed->setStatusTip(tr("Use only navaids, airways, airspaces and procedures from %1 database").arg(dbname));
    navDbActionMixed->setActionGroup(navDbActionGroup);
    navDbSubMenu->addAction(navDbActionMixed);

    navDbActionOff = new QAction(tr("Do &not use %1 database").arg(dbname), navDbActionGroup);
    navDbActionOff->setCheckable(true);
    navDbActionOff->setChecked(navDatabaseStatus == navdb::OFF);
    navDbActionOff->setStatusTip(tr("Do not use %1 database").arg(dbname));
    navDbActionOff->setActionGroup(navDbActionGroup);
    navDbSubMenu->addAction(navDbActionOff);

    ui->menuDatabase->insertMenu(ui->menuViewAirspaceSource->menuAction(), navDbSubMenu);
    menuNavDbSeparator = ui->menuDatabase->insertSeparator(ui->menuViewAirspaceSource->menuAction());

    // triggered() does not send signal on programmatic change
    connect(navDbActionAuto, &QAction::triggered, this, &DatabaseManager::switchNavAutoFromMainMenu);
    connect(navDbActionAll, &QAction::triggered, this, &DatabaseManager::switchNavFromMainMenu);
    connect(navDbActionMixed, &QAction::triggered, this, &DatabaseManager::switchNavFromMainMenu);
    connect(navDbActionOff, &QAction::triggered, this, &DatabaseManager::switchNavFromMainMenu);

    // Enable nav selection menu items depending on automatic state
    updateNavMenuStatus();
  }
}

void DatabaseManager::insertSimSwitchAction(atools::fs::FsPaths::SimulatorType type, QAction *before, QMenu *menu, int index)
{
  if(type == atools::fs::FsPaths::NONE)
  {
    QAction *action = new QAction(tr("No Scenery Library and no Simulator found"), simDbActionGroup);
    action->setToolTip(tr("No scenery library database and no simulator found"));
    action->setStatusTip(action->toolTip());
    action->setData(QVariant::fromValue<atools::fs::FsPaths::SimulatorType>(type));
    action->setActionGroup(simDbActionGroup);

    menu->insertAction(before, action);
    simDbActions.append(action);
  }
  else
  {
    QString suffix;
    QStringList atts;
    const DatabaseMeta meta = databaseMetadataFromFile(buildDatabaseFileName(type));
    if(atools::fs::FsPaths::isAnyXplane(type))
    {
      QString cycle = meta.getAiracCycle();
      if(!cycle.isEmpty())
        suffix = tr(" - AIRAC Cycle %1").arg(cycle);
    }

    // Built string for hint ===============
    if(!meta.hasAirports())
      atts.append(tr("empty"));
    else
    {
      if(meta.getDatabaseVersion() < DatabaseMeta::getApplicationVersion())
        atts.append(tr("prev. version - reload advised"));
      else if(meta.getLastLoadTime() < QDateTime::currentDateTime().addSecs(-MAX_AGE_SECONDS))
      {
        qint64 days = meta.getLastLoadTime().date().daysTo(QDate::currentDate());
        atts.append(tr("%1 days old - reload advised").arg(days));
      }
    }

    if(!simulators.value(type).isInstalled)
      atts.append(tr("no simulator"));

    if(!atts.isEmpty())
      suffix.append(tr(" (%1)").arg(atts.join(tr(", "))));

    QAction *action = new QAction(tr("&%1 %2%3").arg(index).arg(FsPaths::typeToDisplayName(type), suffix), simDbActionGroup);
    action->setToolTip(tr("Switch to %1 database").arg(FsPaths::typeToDisplayName(type)));
    action->setStatusTip(action->toolTip());
    action->setData(QVariant::fromValue<atools::fs::FsPaths::SimulatorType>(type));
    action->setCheckable(true);
    action->setActionGroup(simDbActionGroup);
    action->setChecked(type == currentFsType);

    menu->insertAction(before, action);
    simDbActions.append(action);
  }
}

void DatabaseManager::updateNavMenuStatus()
{
  navDbActionAll->setDisabled(navDatabaseAuto);
  navDbActionMixed->setDisabled(navDatabaseAuto);
  navDbActionOff->setDisabled(navDatabaseAuto);
}

void DatabaseManager::switchNavAutoFromMainMenu()
{
  qDebug() << Q_FUNC_INFO;
  navDatabaseAuto = navDbActionAuto->isChecked();
  updateNavMenuStatus();
  switchSimInternal(currentFsType);
}

void DatabaseManager::switchNavFromMainMenu()
{
  qDebug() << Q_FUNC_INFO;

  if(navDatabaseAuto) // Should never appear here
    return;

  bool switchDatabase = true;

  if(navDbActionAll->isChecked())
  {
    QUrl url = HelpHandler::getHelpUrlWeb(lnm::helpOnlineNavdatabasesUrl, lnm::helpLanguageOnline());
    QString message =
      tr("<p style='white-space:pre'>The scenery mode \"%1\" ignores all airports of the simulator.<p/>"
         "<p>Airport information is limited in this mode.<br/>"
         "This means that aprons, taxiways, parking positions, runway surface information and other information is not available.<br/>"
         "Smaller airports might be missing and runway layout might not match the runway layout in the simulator.</p>"
         "<p><b>Normally you should not use this mode.</b></p>"
           "<p>Really switch to mode \"%1\" now?</p>"
             "<p><a href=\"%2\">Click here for more information in the Little Navmap online manual</a></p>").
      arg(navDbActionAll->text().remove('&'), url.toString());

    int result = dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_NAVDATA_WARNING, message,
                                            tr("Do not &show this dialog again and switch the mode."),
                                            QMessageBox::Yes | QMessageBox::No, QMessageBox::No, QMessageBox::Yes);

    if(result == QMessageBox::No)
    {
      // Revert to previous mode
      SignalBlocker blocker({navDbActionMixed, navDbActionOff, navDbActionAll});
      navDbActionAll->setChecked(false);
      navDbActionMixed->setChecked(navDatabaseStatus == navdb::MIXED);
      navDbActionOff->setChecked(navDatabaseStatus == navdb::OFF);
      switchDatabase = false;
    }
  }

  if(switchDatabase)
  {
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);

    // Disconnect all queries
    emit preDatabaseLoad();

    clearLanguageIndex();
    closeAllDatabases();

    QString text;
    if(navDbActionAll->isChecked())
    {
      navDatabaseStatus = navdb::ALL;
      text = tr("Enabled all features for %1.");
    }
    else if(navDbActionMixed->isChecked())
    {
      navDatabaseStatus = navdb::MIXED;
      text = tr("Enabled navaids, airways, airspaces and procedures for %1.");
    }
    else if(navDbActionOff->isChecked())
    {
      navDatabaseStatus = navdb::OFF;
      text = tr("Disabled %1.");
    }

    // Remember nav selection value for simulator
    simulators[currentFsType].navDatabaseStatus = navDatabaseStatus;

    qDebug() << Q_FUNC_INFO << "usingNavDatabase" << navDatabaseStatus;

    openAllDatabases();
    loadLanguageIndex();
    loadAircraftIndex();

    QGuiApplication::restoreOverrideCursor();

    emit postDatabaseLoad(currentFsType);

    NavApp::setStatusMessage(text.arg(FsPaths::typeToDisplayName(FsPaths::NAVIGRAPH)));

    saveState();
  } // if(switchDatabase)
}

void DatabaseManager::switchSimFromMainMenu()
{
  QAction *action = dynamic_cast<QAction *>(sender());

  qDebug() << Q_FUNC_INFO << (action != nullptr ? action->text() : "null");

  if(action != nullptr)
  {
    atools::fs::FsPaths::SimulatorType type = action->data().value<atools::fs::FsPaths::SimulatorType>();
    if(currentFsType != type)
      // Switch only if changed
      switchSimInternal(type);
  }
}

void DatabaseManager::switchSimInternal(atools::fs::FsPaths::SimulatorType type)
{
  qDebug() << Q_FUNC_INFO << type;

  QGuiApplication::setOverrideCursor(Qt::WaitCursor);

  // Disconnect all queries
  emit preDatabaseLoad();

  clearLanguageIndex();
  closeAllDatabases();

  // Set new simulator
  currentFsType = type;

  if(navDatabaseAuto)
    // Correct navdata selection automatically if enabled
    assignSceneryCorrection();
  else
    // Assign navdata status from remembered value from simulator
    navDatabaseStatus = simulators.value(currentFsType).navDatabaseStatus;

  openAllDatabases();
  loadLanguageIndex();
  loadAircraftIndex();

  QGuiApplication::restoreOverrideCursor();

  // Reopen all with new database
  emit postDatabaseLoad(currentFsType);
  NavApp::setStatusMessage(tr("Switched to %1.").arg(FsPaths::typeToDisplayName(currentFsType)));

  saveState();
  checkCurrentDatabase();
}

void DatabaseManager::openWriteableDatabase(atools::sql::SqlDatabase *database, const QString& name, const QStringList& tables, bool backup)
{
  const QString databaseName = databaseDirectory % QDir::separator() % lnm::DATABASE_PREFIX % name % lnm::DATABASE_SUFFIX;

  const QString databaseNameBackup = databaseDirectory % QDir::separator() % QFileInfo(databaseName).baseName() % "_backup" %
                                     lnm::DATABASE_SUFFIX;

  try
  {
    bool open = false;
    if(backup)
    {
      dbtools::openDatabaseFileExt(database, databaseName, false /* readonly */, false /* createSchema */,
                                   false /* exclusive */, false /* auto transactions */);
      open = true;

      // Only roll backups if at least one database table exists in the current one and has rows
      if(SqlUtil(database).hasRows(tables))
      {
        dbtools::closeDatabaseFile(database);
        open = false;

        // Roll the backup - moves backup files but not the original
        // .../ABarthel/little_navmap_db/little_navmap_userdata_backup.sqlite
        // .../ABarthel/little_navmap_db/little_navmap_userdata_backup.sqlite.1
        // .../ABarthel/little_navmap_db/little_navmap_userdata_backup.sqlite.2
        // .../ABarthel/little_navmap_db/little_navmap_userdata_backup.sqlite.3
        atools::io::FileRoller roller(3);
        roller.rollFile(databaseNameBackup);

        // Copy database to the first backup before opening
        atools::io::FileRoller::copyFile(databaseName, databaseNameBackup);
      }
    }

    if(!open)
      dbtools::openDatabaseFileExt(database, databaseName, false /* readonly */, false /* createSchema */,
                                   false /* exclusive */, false /* auto transactions */);
  }
  catch(atools::sql::SqlException& e)
  {
    Dialog::critical(parentWidget,
                     tr("Cannot open database. Error message:<br/><br/>"
                        "%1<br/><br/>"
                        "File is either malformed or this is an internal error.<br/><br/>"
                        "You might want to report this to the developer.<br/><br/>"
                        "Exiting now.").
                     arg(QString(e.what()).replace("\n", "<br/>"), QCoreApplication::applicationName()));

    std::exit(1);
  }
  catch(atools::Exception& e)
  {
    ATOOLS_HANDLE_EXCEPTION(e);
  }
  catch(...)
  {
    ATOOLS_HANDLE_UNKNOWN_EXCEPTION;
  }
}

void DatabaseManager::closeUserDatabase()
{
  dbtools::closeDatabaseFile(databaseUser);
}

void DatabaseManager::closeTrackDatabase()
{
  dbtools::closeDatabaseFile(databaseTrack);
}

void DatabaseManager::closeUserAirspaceDatabase()
{
  dbtools::closeDatabaseFile(databaseUserAirspace);
}

void DatabaseManager::closeLogDatabase()
{
  dbtools::closeDatabaseFile(databaseLogbook);
}

void DatabaseManager::closeOnlineDatabase()
{
  dbtools::closeDatabaseFile(databaseOnline);
}

void DatabaseManager::clearLanguageIndex()
{
  languageIndex->clear();
}

void DatabaseManager::loadLanguageIndex()
{
  if(SqlUtil(databaseSim).hasTableAndRows("translation"))
    languageIndex->readFromDb(databaseSim, OptionData::getLanguageFromConfigFile());
}

void DatabaseManager::clearAircraftIndex()
{
  aircraftIndex->clear();
}

void DatabaseManager::loadAircraftIndex()
{
  if(currentFsType == FsPaths::MSFS && simulators.value(FsPaths::MSFS).isInstalled)
  {
    QString basePath = simulators.value(FsPaths::MSFS).basePath;
    if(atools::checkDir(Q_FUNC_INFO, basePath, true /* warn */))
      aircraftIndex->loadIndex({FsPaths::getMsfsCommunityPath(basePath), FsPaths::getMsfsOfficialPath(basePath)});
  }
}

void DatabaseManager::openAllDatabases()
{
  QString simDbFile = buildDatabaseFileName(currentFsType);
  QString navDbFile = buildDatabaseFileName(FsPaths::NAVIGRAPH);

  // Airspace databases are independent of switch
  QString simAirspaceDbFile = simDbFile;
  QString navAirspaceDbFile = navDbFile;

  if(navDatabaseStatus == navdb::ALL)
  {
    simDbFile = navDbFile;
    qInfo() << Q_FUNC_INFO << "Using database mode navdb::ALL";
  }
  else if(navDatabaseStatus == navdb::OFF)
  {
    navDbFile = simDbFile;
    qInfo() << Q_FUNC_INFO << "Using database mode navdb::OFF";
  }
  else if(navDatabaseStatus == navdb::MIXED)
    qInfo() << Q_FUNC_INFO << "Using database mode navdb::MIXED";

  dbtools::openDatabaseFile(databaseSim, simDbFile, true /* readonly */, true /* createSchema */);
  dbtools::openDatabaseFile(databaseNav, navDbFile, true /* readonly */, true /* createSchema */);

  dbtools::openDatabaseFile(databaseSimAirspace, simAirspaceDbFile, true /* readonly */, true /* createSchema */);
  dbtools::openDatabaseFile(databaseNavAirspace, navAirspaceDbFile, true /* readonly */, true /* createSchema */);
}

void DatabaseManager::closeAllDatabases()
{
  dbtools::closeDatabaseFile(databaseSim);
  dbtools::closeDatabaseFile(databaseNav);
  dbtools::closeDatabaseFile(databaseSimAirspace);
  dbtools::closeDatabaseFile(databaseNavAirspace);
}

void DatabaseManager::checkForChangedNavAndSimDatabases()
{
  if(!showingDatabaseChangeWarning)
  {
    showingDatabaseChangeWarning = true;
    if(QGuiApplication::applicationState() & Qt::ApplicationActive)
    {
#ifdef DEBUG_INFORMATION
      qDebug() << Q_FUNC_INFO;
#endif

      QStringList files;
      if(databaseSim != nullptr && databaseSim->isOpen() && databaseSim->isFileModified())
        files.append(atools::nativeCleanPath(databaseSim->databaseName()));

      if(databaseNav != nullptr && databaseNav->isOpen() && databaseNav->isFileModified())
        files.append(atools::nativeCleanPath(databaseNav->databaseName()));
      files.removeDuplicates();
      if(!files.isEmpty())
      {
        Dialog::warning(parentWidget,
                        tr("<p>Detected a modification of one or more database files:<br/>"
                           "\"%1\"<br/><br/>"
                           "Always close %2 before copying, overwriting or updating scenery library databases.</p>").
                        arg(files.join(tr("&quot;<br/>&quot;")), QCoreApplication::applicationName()));

        if(databaseNav != nullptr)
          databaseNav->recordFileMetadata();

        if(databaseSim != nullptr)
          databaseSim->recordFileMetadata();
      }
    }
    showingDatabaseChangeWarning = false;
  }
}

void DatabaseManager::loadScenery()
{
  qDebug() << Q_FUNC_INFO;

  Q_ASSERT(databaseLoader != nullptr);

  if(databaseLoader->isLoadingProgress())
    // Already loading or showing confirmation dialog - just raise progress window
    databaseLoader->showProgressWindow();
  else
  {
    if(simulators.value(currentFsType).isInstalled)
      // Use what is currently displayed on the map
      selectedFsType = currentFsType;

    databaseDialog->setCurrentFsType(selectedFsType);
    databaseDialog->setReadInactive(readInactive);
    databaseDialog->setReadAddOnXml(readAddOnXml);

    // Reload numbers in dialog
    updateDialogInfo(selectedFsType);

    loadSceneryInternal();
    // Signal DatabaseLoader::loadingFinished() calls method DatabaseManager::loadSceneryInternalPost()
    // Method loadSceneryInternalPost() calls method loadSceneryPost()
  }
}

void DatabaseManager::loadSceneryStop()
{
  databaseLoader->loadSceneryStop();
}

void DatabaseManager::showProgressWindow()
{
  databaseLoader->showProgressWindow();
}

bool DatabaseManager::isLoadingProgress()
{
  return databaseLoader->isLoadingProgress();
}

void DatabaseManager::loadSceneryPost()
{
  qDebug() << Q_FUNC_INFO;

  updateSimulatorFlags();
  insertSimSwitchActions();

  saveState();

#ifdef DEBUG_SCENERY_COMPILE
  checkSceneryOptions(false /* manualCheck */);
#else
  // Show only if compilation was ok
  if(!databaseLoader->getResultFlags().testFlag(atools::fs::COMPILE_CANCELED) &&
     !databaseLoader->getResultFlags().testFlag(atools::fs::COMPILE_FAILED))
    checkSceneryOptions(false /* manualCheck */);
#endif
}

const atools::fs::db::DatabaseMeta DatabaseManager::databaseMetadataFromType(atools::fs::FsPaths::SimulatorType type) const
{
  return databaseMetadataFromFile(buildDatabaseFileName(type));
}

const atools::fs::db::DatabaseMeta DatabaseManager::databaseMetadataFromFile(const QString& file) const
{
  // Get simulator database independent of settings in menu which might result in nav and sim using the same files =======
  // Open temporary database and read metadata
  SqlDatabase tempDb(dbtools::DATABASE_NAME_TEMP);
  dbtools::openDatabaseFile(&tempDb, file, true /* readonly */, false /* createSchema */);
  DatabaseMeta meta(tempDb);
  meta.deInit();
  dbtools::closeDatabaseFile(&tempDb);
  return meta;
}

void DatabaseManager::assignSceneryCorrection()
{
  if(navDatabaseAuto)
  {
    navdb::Correction correction = getSceneryCorrection(navDatabaseStatus, currentFsType);
    switch(correction)
    {
      case navdb::CORRECT_ALL:
      case navdb::CORRECT_MSFS_HAS_NAVIGRAPH:
      case navdb::CORRECT_XP_CYCLE_NAV_EQUAL:
      case navdb::CORRECT_XP_CYCLE_NAV_NEWER:
      case navdb::CORRECT_FSX_P3D_UPDATED:
        // Assign value to simulator too to remember value
        simulators[currentFsType].navDatabaseStatus = navDatabaseStatus = navdb::MIXED;
        break;

      case navdb::CORRECT_MSFS_NO_NAVIGRAPH:
      case navdb::CORRECT_XP_CYCLE_NAV_OLDER:
      case navdb::CORRECT_FSX_P3D_OUTDATED:
        // Assign value to simulator too to remember value
        simulators[currentFsType].navDatabaseStatus = navDatabaseStatus = navdb::OFF;
        break;

      case navdb::CORRECT_EMPTY:
      case navdb::CORRECT_EMPTY_CHANGE:
        // Assign value to simulator too to remember value
        simulators[currentFsType].navDatabaseStatus = navDatabaseStatus = navdb::ALL;
        break;

      case navdb::CORRECT_NONE:
        // Nothing to correct
        break;
    }

    qDebug() << Q_FUNC_INFO << navDatabaseStatus;
  }
}

navdb::Correction DatabaseManager::getSceneryCorrection(const navdb::Status& navDbStatus, atools::fs::FsPaths::SimulatorType simType) const
{
  // Get simulator database independent of settings in menu which might result in nav and sim using the same files =======
  const DatabaseMeta metaSim = databaseMetadataFromType(simType);
  const DatabaseMeta metaNav = databaseMetadataFromType(FsPaths::NAVIGRAPH);
  navdb::Correction correction = navdb::CORRECT_NONE;

  if(metaSim.hasAirports())
  {
    if(simType == atools::fs::FsPaths::MSFS || simType == atools::fs::FsPaths::MSFS_2024)
    {
      // ======================================================================================================
      // Correct scenery mode for MSFS ==============================================
      bool hasNavigraphUpdate = metaSim.hasProperty(atools::fs::db::PROPERTYNAME_MSFS_NAVIGRAPH_FOUND);

      if(hasNavigraphUpdate || databaseLoader->getResultFlags().testFlag(atools::fs::COMPILE_MSFS_NAVIGRAPH_FOUND))
      {
        if(navDbStatus != navdb::MIXED)
          correction = navdb::CORRECT_MSFS_HAS_NAVIGRAPH;
      }
      else if(navDbStatus != navdb::OFF)
        correction = navdb::CORRECT_MSFS_NO_NAVIGRAPH;
    }
    else if(FsPaths::isAnyXplane(simType))
    {
      // =========================================================================================================
      // Correct scenery mode for X-Plane ==============================================
      int cycleNav = metaNav.getAiracCycleInt();
      int cycleSim = metaSim.getAiracCycleInt();

      // Both airac cycles available
      if(cycleSim > 0 && cycleNav > 0)
      {
        // Recommend use mixed database if cycles are equal ====================================
        if(cycleNav > cycleSim && navDbStatus != navdb::MIXED)
          correction = navdb::CORRECT_XP_CYCLE_NAV_NEWER;
        else if(cycleNav == cycleSim && navDbStatus != navdb::MIXED)
          correction = navdb::CORRECT_XP_CYCLE_NAV_EQUAL;
        else if(cycleNav < cycleSim && navDbStatus != navdb::OFF)
          correction = navdb::CORRECT_XP_CYCLE_NAV_OLDER;
      }
    }
    else
    {
      // ======================================================================================================
      // Correct scenery mode for FSX or P3D ==============================================
      if(!metaNav.isIncludedAiracCycle() && navDbStatus != navdb::MIXED)
        // Updated but ignoring new navdatabase or mode all
        correction = navdb::CORRECT_FSX_P3D_UPDATED;
      else if(metaNav.isIncludedAiracCycle() && navDbStatus != navdb::OFF)
        // Old database being used - suggest off
        correction = navdb::CORRECT_FSX_P3D_OUTDATED;
    }

    // Check for wrong mode navdata for all if it was not corrected before ===========================================
    if(navDbStatus == navdb::ALL && correction == navdb::CORRECT_NONE)
      correction = navdb::CORRECT_ALL;
  }
  else
  {
    if(navDbStatus == navdb::ALL)
      correction = navdb::CORRECT_EMPTY;
    else
      correction = navdb::CORRECT_EMPTY_CHANGE;
  }
  return correction;
}

void DatabaseManager::correctSceneryOptions(navdb::Correction& correction)
{
  qDebug() << Q_FUNC_INFO << "correction" << correction;

  switch(correction)
  {
    case navdb::CORRECT_ALL:
    case navdb::CORRECT_FSX_P3D_UPDATED:
    case navdb::CORRECT_MSFS_HAS_NAVIGRAPH:
    case navdb::CORRECT_XP_CYCLE_NAV_EQUAL:
    case navdb::CORRECT_XP_CYCLE_NAV_NEWER:
      navDbActionMixed->setChecked(true);
      switchNavFromMainMenu();
      break;

    case navdb::CORRECT_FSX_P3D_OUTDATED:
    case navdb::CORRECT_MSFS_NO_NAVIGRAPH:
    case navdb::CORRECT_XP_CYCLE_NAV_OLDER:
      navDbActionOff->setChecked(true);
      switchNavFromMainMenu();
      break;

    case navdb::CORRECT_EMPTY:
    case navdb::CORRECT_EMPTY_CHANGE:
      navDbActionAll->setChecked(true);
      switchNavFromMainMenu();
      break;

    case navdb::CORRECT_NONE:
      break;
  }
}

void DatabaseManager::checkSceneryOptions(bool manualCheck)
{
  navdb::Correction correction = getSceneryCorrection(navDatabaseStatus, currentFsType);
  const DatabaseMeta metaSim = databaseMetadataFromType(currentFsType);
  const DatabaseMeta metaNav = databaseMetadataFromType(FsPaths::NAVIGRAPH);

  qDebug() << Q_FUNC_INFO << "manualCheck" << manualCheck << "correction" << correction;

  if(manualCheck && metaSim.isIncludedAiracCycle() && metaSim.hasProperty(atools::fs::db::PROPERTYNAME_MSFS_NAVIGRAPH_FOUND) &&
     NavApp::isDatabaseAnyMsfs())
  {
    // Found navdata update in scenery library but not installed in LNM  =============================
    Dialog::information(parentWidget,
                        tr("<p style='white-space:pre'>A navdata update was found in your MSFS scenery library but no update"
                             "has been installed in %1.<br/>"
                             "Quit %1 and install the navdata update using the Navigraph FMS Data Manager in %1 to fix this.</p>",
                           "Keep instructions in sync with translated menus and shortcuts").arg(QApplication::applicationName()));

    return;
  }

  switch(correction)
  {
    case navdb::CORRECT_NONE:
      if(manualCheck)
        Dialog::information(parentWidget,
                            navDbActionAuto->isChecked() ?
                            tr("<p>Scenery library mode is correct. Mode is set automatically by Little Navmap.</p>") :
                            tr("<p>No issues found. Scenery library mode is correct and "
                                 "set manually in menu \"Scenery Library\".</p>"));
      break;

    case navdb::CORRECT_EMPTY:
      if(manualCheck)
        Dialog::information(parentWidget,
                            tr("<p>Simulator database is empty.</p>"
                                 "<p>Showing Navigraph airports and navaids.</p>"
                                   "<p style='white-space:pre'>You can load the simulator scenery library "
                                     "database in the menu<br/>"
                                     "\"Scenery Library\" -> \"Load Scenery Library\".</p>"));
      break;

    case navdb::CORRECT_EMPTY_CHANGE:
      if(manualCheck)
        Dialog::information(parentWidget,
                            tr("<p>Simulator database is empty.</p>"
                                 "<p style='white-space:pre'>You can load the simulator scenery library "
                                   "database in the menu<br/>"
                                   "\"Scenery Library\" -> \"Load Scenery Library\".</p>"
                                   "<p style='white-space:pre'>"
                                     "Alternatively, you can switch to Navigraph only data in the menu<br/>"
                                     "\"Scenery Library\" -> \"Navigraph\" -> \"Use Navigraph for all Features\".</p>"

                               ));
      break;

    case navdb::CORRECT_MSFS_HAS_NAVIGRAPH:
      if(dialog->showQuestionMsgBox(manualCheck ? QString() : lnm::ACTIONS_SHOW_CORRECT_MSFS_HAS_NAVIGRAPH,
                                    tr("<p style='white-space:pre'>"
                                         "You are using MSFS 2020 or 2024 with the Navigraph navdata update.</p>"
                                         "<p>You should update the Little Navmap navdata with the "
                                           "Navigraph FMS Data Manager as well and use the right scenery library mode "
                                           "\"Use Navigraph for Navaids and Procedures\" "
                                           "to avoid issues with airport information in Little Navmap.</p>"
                                           "<p style='white-space:pre'>You can change the mode manually in the menu<br/>"
                                           "\"Scenery Library\" -> \"Navigraph\" -> \"Use Navigraph for Navaids and Procedures\".</p>"
                                           "<p>Correct the scenery library mode now?</p>", "Sync texts with menu items"),
                                    manualCheck ? QString() :
                                    tr("Do not &show this dialog again and always correct mode after loading."),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes) == QMessageBox::Yes)
        correctSceneryOptions(correction);
      break;

    case navdb::CORRECT_MSFS_NO_NAVIGRAPH:
      if(dialog->showQuestionMsgBox(manualCheck ? QString() : lnm::ACTIONS_SHOW_CORRECT_MSFS_NO_NAVIGRAPH,
                                    tr("<p style='white-space:pre'>"
                                         "You are using MSFS 2020 or 2024 without the Navigraph navdata update.</p>"
                                         "<p>You should use the scenery library mode \"Do not use Navigraph Database\" "
                                           "to avoid issues with airport information in Little Navmap.</p>"
                                           "<p style='white-space:pre'>You can change the mode manually in the menu<br/>"
                                           "\"Scenery Library\" -> \"Navigraph\" -> \"Do not use Navigraph Database\".</p>"
                                           "<p>Correct the scenery library mode now?</p>", "Sync texts with menu items"),
                                    manualCheck ? QString() :
                                    tr("Do not &show this dialog again and always correct mode after loading."),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes) == QMessageBox::Yes)
        correctSceneryOptions(correction);
      break;

    case navdb::CORRECT_XP_CYCLE_NAV_EQUAL:
      if(dialog->showQuestionMsgBox(manualCheck ? QString() : lnm::ACTIONS_SHOW_CORRECT_XP_CYCLE_NAV_EQUAL,
                                    tr("<p style='white-space:pre'>The AIRAC cycle %1 of your navigation data is "
                                         "equal to the simulator cycle.<p>"
                                         "<p>You should use the scenery library mode \"Use Navigraph for Navaids and Procedures\" "
                                           "to fetch airports from the simulator and navdata from the update.</p>"
                                           "<p style='white-space:pre'>You can change this manually in the menu<br/>"
                                           "\"Scenery Library\" -> \"Navigraph\" -> \"Use Navigraph for Navaids and Procedures\".</p>"
                                           "<p>Correct the scenery library mode now?</p>", "Sync texts with menu items").
                                    arg(metaNav.getAiracCycle()),
                                    manualCheck ? QString() :
                                    tr("Do not &show this dialog again and always correct mode after loading."),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes) == QMessageBox::Yes)
        correctSceneryOptions(correction);
      break;

    case navdb::CORRECT_XP_CYCLE_NAV_NEWER:
      if(dialog->showQuestionMsgBox(manualCheck ? QString() : lnm::ACTIONS_SHOW_CORRECT_XP_CYCLE_NAV_SMALLER,
                                    tr("<p style='white-space:pre'>The AIRAC cycle %1 of the Little Navmap navigation data is "
                                         "newer than the simulator cycle %2.</p>"
                                         "<p>Update the X-Plane navdata to use the same cycle as the Little Navmap "
                                           "navdata and reload the scenery library to fix this.</p>"
                                           "<p style='white-space:pre'>You can change this manually in the menu<br/>"
                                           "\"Scenery Library\" -> \"Navigraph\" -> \"Use Navigraph for Navaids and Procedures\".</p>"
                                           "<p>Correct the scenery library mode now?</p>", "Sync texts with menu items").
                                    arg(metaNav.getAiracCycle(), metaSim.getAiracCycle()),
                                    manualCheck ? QString() :
                                    tr("Do not &show this dialog again and always correct mode after loading."),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes) == QMessageBox::Yes)
        correctSceneryOptions(correction);
      break;

    case navdb::CORRECT_XP_CYCLE_NAV_OLDER:
      if(dialog->showQuestionMsgBox(manualCheck ? QString() : lnm::ACTIONS_SHOW_CORRECT_XP_CYCLE_NAV_SMALLER,
                                    tr("<p style='white-space:pre'>The AIRAC cycle %1 of your navigation data is "
                                         "older than the simulator cycle %2.</p>"
                                         "<p>This can result in warning messages when loading flight plans in X-Plane.</p>"
                                           "<p>Update the Little Navmap navdata to use the same cycle as the X-Plane "
                                             "navdata with the Navigraph FMS Data Manager to fix this.</p>"
                                             "<p>You can also use the scenery library mode \"Do not use Navigraph Database\" "
                                               "to fetch all data from the simulator.</p>"
                                               "<p style='white-space:pre'>You can change this manually in the menu<br/>"
                                               "\"Scenery Library\" -> \"Navigraph\" -> \"Do not use Navigraph Database\".</p>"
                                               "<p>Correct the scenery library mode now?</p>", "Sync texts with menu items").
                                    arg(metaNav.getAiracCycle(), metaSim.getAiracCycle()),
                                    manualCheck ? QString() :
                                    tr("Do not &show this dialog again and always correct mode after loading."),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes) == QMessageBox::Yes)
        correctSceneryOptions(correction);
      break;

    case navdb::CORRECT_FSX_P3D_OUTDATED:
      if(dialog->showQuestionMsgBox(manualCheck ? QString() : lnm::ACTIONS_SHOW_CORRECT_FSX_P3D_OUTDATED,
                                    tr("<p style='white-space:pre'>Your navdata based on AIRAC cycle %1 is outdated.</p>"
                                         "<p>This can result in warning messages when loading flight plans.</p>"
                                           "<p>Update the Little Navmap navdata with the Navigraph FMS Data Manager to fix this.</p>"
                                             "<p>You can also use the scenery library mode \"Do not use Navigraph Database\" "
                                               "to fetch all data from the simulator.</p>"
                                               "<p style='white-space:pre'>You can change this manually in the menu<br/>"
                                               "\"Scenery Library\" -> \"Navigraph\" -> \"Do not use Navigraph Database\".</p>"
                                               "<p>Correct the scenery library mode now?</p>", "Sync texts with menu items").
                                    arg(DatabaseMeta::getDbIncludedNavdataCycle()),
                                    manualCheck ? QString() :
                                    tr("Do not &show this dialog again and always correct mode after loading."),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes) == QMessageBox::Yes)
        correctSceneryOptions(correction);
      break;

    case navdb::CORRECT_FSX_P3D_UPDATED:
      if(dialog->showQuestionMsgBox(manualCheck ? QString() : lnm::ACTIONS_SHOW_CORRECT_FSX_P3D_UPDATED,
                                    tr("<p style='white-space:pre'>"
                                         "<p>You are using an updated Navigraph database with a not optimal scenery library mode.</p>"
                                           "<p style='white-space:pre'>You can fix this in the menu<br/>"
                                           "\"Scenery Library\" -> \"Navigraph\" -> \"Use Navigraph for Navaids and Procedures\".</p>"
                                           "<p>Correct the scenery library mode now?</p>", "Sync texts with menu items"),
                                    manualCheck ? QString() :
                                    tr("Do not &show this dialog again and always correct mode after loading."),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes) == QMessageBox::Yes)
        correctSceneryOptions(correction);
      break;

    case navdb::CORRECT_ALL:
      if(dialog->showQuestionMsgBox(manualCheck ? QString() : lnm::ACTIONS_SHOW_DATABASE_MSFS_NAVIGRAPH_ALL,
                                    tr("<p style='white-space:pre'>Your current scenery library mode is "
                                         "\"Use Navigraph for all Features\".</p>"
                                         "<p>All information from the simulator scenery library is ignored in this mode.</p>"
                                           "<p>Note that airport information is limited in this mode. "
                                             "This means that aprons, taxiways, parking positions, "
                                             "runway surfaces and more are not available, "
                                             "smaller airports will be missing and the runway layout might not match "
                                             "the one in the simulator.</p>"
                                             "<p style='white-space:pre'>You can change this manually in the menu<br/>"
                                             "\"Scenery Library\" -> \"Navigraph\" -> \"Use Navigraph for Navaids and Procedures\".</p>"
                                             "<p><b>Normally you should not use this mode.</b></p>"
                                               "<p>Correct the scenery library mode now?</p>", "Sync texts with menu items"),
                                    manualCheck ? QString() :
                                    tr("Do not &show this dialog again and always correct mode after loading."),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes) == QMessageBox::Yes)
        correctSceneryOptions(correction);
      break;
  } // switch(correction)
}

bool DatabaseManager::checkValidBasePaths() const
{
#if defined(SIMCONNECT_BUILD_WIN32)
  if(selectedFsType == atools::fs::FsPaths::MSFS_2024)
  {
    Dialog::warning(databaseDialog, tr("You cannot load the MSFS 2024 scenery library using Little Navmap 32-bit."));
    return false;
  }
#endif

  bool configValid = true;
  QStringList errors;
  if(!NavDatabase::isBasePathValid(databaseDialog->getBasePath(), errors, selectedFsType))
  {
    QString resetPath(tr("<p>Click \"Reset paths\" in the dialog \"Load Scenery Library\" for a possible fix.</p>"));
    if(selectedFsType == atools::fs::FsPaths::MSFS)
    {
      // Check if base path is valid - all simulators ========================================================
      Dialog::warning(databaseDialog,
                      tr("<p style='white-space:pre'>Cannot read base path \"%1\".<br/><br/>"
                         "Reason:<br/>"
                         "%2<br/><br/>"
                         "Either the \"OneStore\" or the \"Steam\" paths have to exist.<br/>"
                         "The path \"Community\" is always needed for add-ons.</p>%3").
                      arg(databaseDialog->getBasePath(), errors.join("<br/>"), resetPath));
    }
    else if(selectedFsType == atools::fs::FsPaths::MSFS_2024)
    {
      // Check if base path is valid - all simulators ========================================================
      Dialog::warning(databaseDialog,
                      tr("<p style='white-space:pre'>Cannot read base path \"%1\".<br/><br/>"
                         "Reason:<br/>"
                         "%2<br/></p>%3").
                      arg(databaseDialog->getBasePath(), errors.join("<br/>"), resetPath));
    }
    else
    {
      Dialog::warning(databaseDialog,
                      tr("<p style='white-space:pre'>Cannot read base path \"%1\".<br/><br/>"
                         "Reason:<br/>"
                         "%2</p>%3").arg(databaseDialog->getBasePath(), errors.join("<br/>"), resetPath));
    }
    configValid = false;
  }

  // Do further checks if basepath is valid =================
  if(configValid)
  {
    if(atools::fs::FsPaths::isAnyXplane(selectedFsType))
    {
      // Check scenery_packs.ini for X-Plane ========================================================
      QString filepath;
      if(!readInactive && !atools::fs::xp::SceneryPacks::exists(databaseDialog->getBasePath(), errors, filepath))
      {
        Dialog::warning(databaseDialog,
                        tr("<p style='white-space:pre'>Cannot read scenery configuration \"%1\".<br/><br/>"
                           "Reason:<br/>"
                           "%2<br/><br/>"
                           "Enable the option \"Read inactive or disabled Scenery Entries\"<br/>"
                           "or start X-Plane once to create the file.</p>").arg(filepath, errors.join("<br/>")));
        configValid = false;
      }
    }
    else if(selectedFsType != atools::fs::FsPaths::MSFS && selectedFsType != atools::fs::FsPaths::MSFS_2024)
    {
      // Check scenery.cfg for FSX and P3D ========================================================
      QString sceneryCfgCodec = (selectedFsType == atools::fs::FsPaths::P3D_V4 || selectedFsType == atools::fs::FsPaths::P3D_V5 ||
                                 selectedFsType == atools::fs::FsPaths::P3D_V6) ? "UTF-8" : QString();

      if(!NavDatabase::isSceneryConfigValid(databaseDialog->getSceneryConfigFile(), sceneryCfgCodec, errors))
      {
        Dialog::warning(databaseDialog,
                        tr("<p style='white-space:pre'>Cannot read scenery configuration \"%1\".<br/><br/>"
                           "Reason:<br/>"
                           "%2</p>").arg(databaseDialog->getSceneryConfigFile(), errors.join("<br/>")));
        configValid = false;
      }
    }

#ifdef Q_OS_WIN
    if(selectedFsType == FsPaths::MSFS_2024)
    {
      dialog->showInfoMsgBox(lnm::ACTIONS_SHOW_DATABASE_SIMCONNECT,
                             tr("Note that the connection to the flight simulator has to be paused while "
                                "loading data from the simulator.\n"
                                "You will not see user aircraft updates while loading.\n\n"
                                "Note that the loading process can take a while. Expect %1 to %2 minutes. "
                                "In the meantime, you can continue to use %3 as normal.").
                             arg(SIMCONNECT_LOADING_MINUTES_MIN).arg(SIMCONNECT_LOADING_MINUTES_MAX).
                             arg(QCoreApplication::applicationName()),
                             tr("Do not &show this dialog again."));

      bool connectionValid = NavApp::checkSimConnect();
      while(!connectionValid)
      {
        QMessageBox::StandardButton retval = dialog->information(
          tr("Cannot connect to Microsoft Flight Simulator 2024, which is required for Little Navmap to load data.\n\n"
             "Start Microsoft Flight Simulator 2024, "
             "wait until the user interface of the simulator is visible showing the start button. "
             "Then press \"Ok\" to continue.\n\n"
             "Note that the loading process can take a while. Expect %1 to %2 minutes."
             "In the meantime, you can continue to use %3 as normal.").
          arg(SIMCONNECT_LOADING_MINUTES_MIN).arg(SIMCONNECT_LOADING_MINUTES_MAX).arg(QCoreApplication::applicationName()),
          QMessageBox::Ok | QMessageBox::Cancel);

        if(retval == QMessageBox::Ok)
          connectionValid = NavApp::checkSimConnect();
        else if(retval == QMessageBox::Cancel)
        {
          configValid = false;
          break;
        }
      }
    }
#endif
  } // if(configValid)

  return configValid;
}

void DatabaseManager::loadSceneryInternal()
{
  qDebug() << Q_FUNC_INFO;

  try
  {
    NavApp::setStayOnTop(databaseDialog);

    // Show loading dialog
    int retval = databaseDialog->exec();

    // Copy the changed path structures also if the dialog was closed only
    updateSimulatorPathsFromDialog();

    // Get the simulator database we'll update/load
    selectedFsType = databaseDialog->getCurrentFsType();

    readInactive = databaseDialog->isReadInactive();
    readAddOnXml = databaseDialog->isReadAddOnXml();

    if(retval == QDialog::Accepted)
    {
      bool configValid = checkValidBasePaths();

      // Start compilation if all is valid ====================================================
      if(configValid)
      {
        // Compile into a temporary database file
        QString tempFilename = buildCompilingDatabaseFileName();

        // Remove database and probable journal file =========
        if(QFile::remove(tempFilename))
          qInfo() << "Removed" << tempFilename;
        else
          qWarning() << "Removing" << tempFilename << "failed";

        QFile journal(tempFilename % "-journal");
        if(journal.exists() && journal.size() == 0)
        {
          if(journal.remove())
            qInfo() << "Removed" << journal.fileName();
          else
            qWarning() << "Removing" << journal.fileName() << "failed";
        }

        // Prepare loader for background loading ==========================================
        databaseLoader->setReadAddOnXml(readAddOnXml);
        databaseLoader->setReadInactive(readInactive);
        databaseLoader->setSelectedFsType(selectedFsType);
        databaseLoader->setSimulators(simulators);
        databaseLoader->setDatabaseFilename(tempFilename);
        databaseLoader->clearResultFlags();

        if(!backgroundHintShown)
        {
          dialog->showInfoMsgBox(lnm::ACTIONS_SHOW_DATABASE_BACKGROUND_HINT,
                                 tr("Note that you can put the scenery library loading window into the background and "
                                    "continue working with Little Navmap while it is loading."),
                                 tr("Do not &show this dialog again."));
          backgroundHintShown = true;
        }

        // Load ==========================================
        // Signal DatabaseLoader::loadingFinished() calls method DatabaseManager::loadSceneryInternalPost()
        // Method loadSceneryInternalPost() calls method loadSceneryPost()
        databaseLoader->loadScenery();
      } // if(configValid)
    } // if(retval == QDialog::Accepted)
    else
      // User hit close or cancel - set flag in case this was skipped
      databaseLoader->setResultFlag(atools::fs::COMPILE_CANCELED);
  }
  catch(atools::Exception& e)
  {
    databaseLoader->setResultFlag(atools::fs::COMPILE_FAILED);
    Dialog::critical(nullptr, tr("<b>Caught exception while compiling scenery library.</b>%3").
                     arg(atools::strJoin("<ul><li>", QString(e.what()).split("\n"), "</li><li>", "</li><li>", "</li></ul>")));
  }
  catch(...)
  {
    databaseLoader->setResultFlag(atools::fs::COMPILE_FAILED);
    Dialog::critical(nullptr, tr("<b>Caught unknown exception while compiling scenery library.</b>"));
  }
}

void DatabaseManager::loadSceneryInternalPost()
{
  qDebug() << Q_FUNC_INFO;

  if(NavApp::isCloseCalled())
    return;

  // Temporary compile database
  QString dbFilename = databaseLoader->getDatabaseFilename();

  // Target database to copy to on success
  QString selectedFilename = buildDatabaseFileName(selectedFsType);

  bool reopenDialog = false;
  atools::fs::ResultFlags resultFlags = databaseLoader->getResultFlags();

  if(!resultFlags.testFlag(atools::fs::COMPILE_CANCELED) && !resultFlags.testFlag(atools::fs::COMPILE_FAILED))
  {
    // Successfully loaded - replace old database with new one ============================================
    reopenDialog = false;

    clearLanguageIndex();

    // Notify all objects in program to disconnect queries
    emit preDatabaseLoad();
    closeAllDatabases();

    // Remove old database
    if(QFile::remove(selectedFilename))
      qInfo() << "Removed" << selectedFilename;
    else
      qWarning() << "Removing" << selectedFilename << "failed";

    // Rename temporary file to new database
    if(QFile::rename(dbFilename, selectedFilename))
      qInfo() << "Renamed" << dbFilename << "to" << selectedFilename;
    else
      qWarning() << "Renaming" << dbFilename << "to" << selectedFilename << "failed";

    // Syncronize display with loaded database
    currentFsType = selectedFsType;

    if(navDatabaseAuto)
      // Correct navdata selection automatically if enabled
      assignSceneryCorrection();
    else
      // Assign navdata status from remembered value from simulator
      navDatabaseStatus = simulators.value(currentFsType).navDatabaseStatus;

    openAllDatabases();

    clearLanguageIndex();
    loadLanguageIndex();

    clearAircraftIndex();
    loadAircraftIndex();

    // Notify all objects in program on change
    emit postDatabaseLoad(currentFsType);
  }
  else
  {
    // Failed or canceled - remove compiled database ============================================
    reopenDialog = true;

    if(QFile::remove(dbFilename))
      qInfo() << "Removed" << dbFilename;
    else
      qWarning() << "Removing" << dbFilename << "failed";

    QFile journal2(dbFilename % "-journal");
    if(journal2.exists() && journal2.size() == 0)
    {
      if(journal2.remove())
        qInfo() << "Removed" << journal2.fileName();
      else
        qWarning() << "Removing" << journal2.fileName() << "failed";
    }
  }

  // Check databases and simulator selection - show warning dialogs if something is odd
  loadSceneryPost();

  if(reopenDialog)
    // Failed or canceled - reopen dialog in event queue to avoid recursion
    QTimer::singleShot(0, this, &DatabaseManager::loadSceneryInternal);
}

/* Simulator was changed in scenery database loading dialog */
void DatabaseManager::simulatorChangedFromComboBox(FsPaths::SimulatorType value)
{
  selectedFsType = value;
  updateDialogInfo(selectedFsType);
}

bool DatabaseManager::hasAirportsInSimDatabase()
{
  return databaseMetadataFromType(currentFsType).hasAirports();
}

bool DatabaseManager::hasWaypointsInSimDatabase()
{
  return databaseMetadataFromType(currentFsType).hasWaypoints();
}

void DatabaseManager::setCurrentDatabase(atools::fs::FsPaths::SimulatorType type)
{
  switchSimInternal(type);
}

void DatabaseManager::saveState() const
{
  Settings& settings = Settings::instance();
  settings.setValueVar(lnm::DATABASE_PATHS, QVariant::fromValue(simulators));
  settings.setValue(lnm::DATABASE_SIMULATOR, atools::fs::FsPaths::typeToShortName(currentFsType));
  settings.setValue(lnm::DATABASE_LOADINGSIMULATOR, atools::fs::FsPaths::typeToShortName(selectedFsType));
  settings.setValue(lnm::DATABASE_LOAD_INACTIVE, readInactive);
  settings.setValue(lnm::DATABASE_LOAD_ADDONXML, readAddOnXml);
  settings.setValueEnum(lnm::DATABASE_NAVDB_STATUS, navDatabaseStatus);
  settings.setValue(lnm::DATABASE_NAVDB_AUTO, navDatabaseAuto);
}

void DatabaseManager::restoreState()
{
  const Settings& settings = Settings::instance();
  simulators = settings.valueVar(lnm::DATABASE_PATHS).value<SimulatorTypeMap>();
  currentFsType = atools::fs::FsPaths::stringToType(settings.valueStr(lnm::DATABASE_SIMULATOR, QString()));
  selectedFsType = atools::fs::FsPaths::stringToType(settings.valueStr(lnm::DATABASE_LOADINGSIMULATOR));
  readInactive = settings.valueBool(lnm::DATABASE_LOAD_INACTIVE, false);
  readAddOnXml = settings.valueBool(lnm::DATABASE_LOAD_ADDONXML, true);
  navDatabaseStatus = settings.valueEnum(lnm::DATABASE_NAVDB_STATUS, navdb::MIXED);
  navDatabaseAuto = settings.valueBool(lnm::DATABASE_NAVDB_AUTO, true);
}

void DatabaseManager::updateDialogInfo(atools::fs::FsPaths::SimulatorType simulator)
{
  Q_ASSERT(parentWidget != nullptr);

  QString metaText;

  QString databaseFile = buildDatabaseFileName(simulator);
  SqlDatabase tempDb(dbtools::DATABASE_NAME_DLG_INFO_TEMP);

  if(QFileInfo::exists(databaseFile))
  {
    // Open temp database to show statistics
    tempDb.setDatabaseName(databaseFile);
    tempDb.open(true /* readonly */);
  }

  atools::util::Version applicationVersion = DatabaseMeta::getApplicationVersion();
  bool hasNavdataUpdate = false;
  if(tempDb.isOpen())
  {
    DatabaseMeta dbmeta(tempDb);
    atools::util::Version databaseVersion = dbmeta.getDatabaseVersion();
    hasNavdataUpdate = dbmeta.hasProperty(atools::fs::db::PROPERTYNAME_MSFS_NAVIGRAPH_FOUND);

    if(!dbmeta.isValid())
      metaText = databaseMetaText.arg(tr("None"), tr("None"), applicationVersion.getVersionString(), QString());
    else
    {
      QString cycleText;
      if(!dbmeta.getAiracCycle().isEmpty())
        cycleText = databaseAiracCycleText.arg(dbmeta.getAiracCycle());

      metaText = databaseMetaText.arg(dbmeta.getLastLoadTime().isValid() ? dbmeta.getLastLoadTime().toString() : tr("None"),
                                      databaseVersion.getVersionString(), applicationVersion.getVersionString(), cycleText);
    }
  }
  else
    metaText = databaseMetaText.arg(tr("None"), tr("None"), applicationVersion.getVersionString(), QString());

  if(hasNavdataUpdate)
  {
    metaText.append(QStringLiteral("<br/>"));
    if(simulator == atools::fs::FsPaths::MSFS_2024)
      metaText.append(tr("<b>Navigraph navdata update found in simulator. No navaids loaded.</b>"));
    else
      metaText.append(tr("<b>Navigraph navdata update found in simulator.</b>"));
  }

  atools::sql::SqlUtil util(tempDb);

  // Tables do not exist for a new simulator
  const bool hasSchema = tempDb.isOpen() && dbtools::hasSchema(&tempDb);
  const auto rowCount = [&util, hasSchema](const QString& table) -> int {
                          return hasSchema ? util.rowCount(table) : 0;
                        };
  const QString tableText = databaseLoader->getDatabaseInfoText(hasSchema ? simulator : atools::fs::FsPaths::NONE,
                                                                hasNavdataUpdate,
                                                                rowCount("bgl_file"), rowCount("airport"), rowCount("vor"),
                                                                rowCount("ils"), rowCount("ndb"), rowCount("marker"),
                                                                rowCount("waypoint"), rowCount("boundary"));

  const OptionData& options = OptionData::instance();
  QStringList optionsHeader;
  if(!options.getDatabaseInclude().isEmpty())
    optionsHeader.append(tr("%1 %2 included for loading").
                         arg(options.getDatabaseInclude().size()).
                         arg(options.getDatabaseInclude().size() > 1 ? tr("extra directories are") : tr("extra directory is")));

  if(!options.getDatabaseExclude().isEmpty())
    optionsHeader.append(tr("%1 %2 excluded from loading").
                         arg(options.getDatabaseExclude().size()).
                         arg(options.getDatabaseExclude().size() > 1 ? tr("directories are") : tr("directory is")));

  if(!options.getDatabaseExcludeAddon().isEmpty())
    optionsHeader.append(tr("%1 %2 excluded from add-on detection").
                         arg(options.getDatabaseExcludeAddon().size()).
                         arg(options.getDatabaseExcludeAddon().size() > 1 ? tr("directories are") : tr("directory is")));

  if(!optionsHeader.isEmpty())
  {
    optionsHeader = QStringList(atools::strJoin(tr("<b>Note:</b> "), optionsHeader, tr(", "), tr(" and "), tr(".")));
    optionsHeader.append(tr("Included and excluded directories can be changed in options on page \"Scenery Library Database\"."));
  }

  databaseDialog->setHeader(metaText % atools::strJoin(tr("<p>"), optionsHeader, tr("<br/>"), tr("<br/>"), tr("</p>")) %
                            tr("<p><b>Currently Loaded:</b>%1</p>").arg(tableText));

  if(tempDb.isOpen())
    tempDb.close();
}

/* Create database name including simulator short name */
QString DatabaseManager::buildDatabaseFileName(atools::fs::FsPaths::SimulatorType type) const
{
  return databaseDirectory %
         QDir::separator() % lnm::DATABASE_PREFIX %
         atools::fs::FsPaths::typeToShortName(type).toLower() % lnm::DATABASE_SUFFIX;
}

/* Create database name including simulator short name in application directory */
QString DatabaseManager::buildDatabaseFileNameAppDir(atools::fs::FsPaths::SimulatorType type) const
{
  return QCoreApplication::applicationDirPath() %
         QDir::separator() % lnm::DATABASE_DIR %
         QDir::separator() % lnm::DATABASE_PREFIX %
         atools::fs::FsPaths::typeToShortName(type).toLower() % lnm::DATABASE_SUFFIX;
}

QString DatabaseManager::buildCompilingDatabaseFileName() const
{
  return databaseDirectory % QDir::separator() % lnm::DATABASE_PREFIX % "compiling" % lnm::DATABASE_SUFFIX;
}

void DatabaseManager::freeActions()
{
  ATOOLS_DELETE_LATER_LOG(menuDbSeparator);
  ATOOLS_DELETE_LATER_LOG(menuNavDbSeparator);
  ATOOLS_DELETE_LATER_LOG(simDbActionGroup);
  ATOOLS_DELETE_LATER_LOG(navDbActionAll);
  ATOOLS_DELETE_LATER_LOG(navDbActionMixed);
  ATOOLS_DELETE_LATER_LOG(navDbActionOff);
  ATOOLS_DELETE_LATER_LOG(navDbSubMenu);
  ATOOLS_DELETE_LATER_LOG(navDbActionGroup);

  for(QAction *action : std::as_const(simDbActions))
    ATOOLS_DELETE_LATER_LOG(action);
  simDbActions.clear();
}

/* Uses the simulator map copy from the dialog to update the changed paths */
void DatabaseManager::updateSimulatorPathsFromDialog()
{
  const SimulatorTypeMap& dlgPaths = databaseDialog->getPaths();

  for(auto it = dlgPaths.constBegin(); it != dlgPaths.constEnd(); ++it)
  {
    const FsPaths::SimulatorType type = it.key();
    if(simulators.contains(type))
    {
      simulators[type].basePath = dlgPaths.value(type).basePath;
      simulators[type].sceneryCfg = dlgPaths.value(type).sceneryCfg;
    }
  }
}

void DatabaseManager::updateSimulatorFlags()
{
  for(atools::fs::FsPaths::SimulatorType type : FsPaths::getAllSimulatorTypes())
    // Already present or not - update database status since file exists
    simulators[type].hasDatabase = QFile::exists(buildDatabaseFileName(type));
}

void DatabaseManager::correctSimulatorType()
{
  if(currentFsType == atools::fs::FsPaths::NONE ||
     (!simulators.value(currentFsType).hasDatabase && !simulators.value(currentFsType).isInstalled))
  {
    currentFsType = simulators.getBest();
    navDatabaseStatus = simulators[currentFsType].navDatabaseStatus;
  }

  if(currentFsType == atools::fs::FsPaths::NONE)
  {
    currentFsType = simulators.getBestInstalled();
    navDatabaseStatus = simulators[currentFsType].navDatabaseStatus;
  }

  // Correct if loading simulator is invalid - get the best installed
  if(selectedFsType == atools::fs::FsPaths::NONE || !simulators.getAllInstalled().contains(selectedFsType))
  {
    selectedFsType = simulators.getBestInstalled();
    navDatabaseStatus = simulators[currentFsType].navDatabaseStatus;
  }
}

void DatabaseManager::checkCurrentDatabase()
{
  const DatabaseMeta *metaSim = NavApp::getDatabaseMetaSim();
  const DatabaseMeta *metaNav = NavApp::getDatabaseMetaNav();

  if(!NavApp::hasAirportsInSimDatabase())
  {
    // Simulator database is empty ================================================================

    // No airports means that database is empty - falling back to included old database =============================
    int result = dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_DATABASE_EMPTY,
                                            tr("<p>The currently selected scenery database for the simulator is empty.</p>"
                                                 "<p>Showing Navigraph database with AIRAC cycle %1.</p>"
                                                   "<p>Go to: Main menu -&gt; \"Scenery Library\" -&gt; \"Load Scenery Library\" or "
                                                     "press <code>Ctrl+Shift+L</code>.<br/>"
                                                     "Then select a simulator and press \"Load\".</p>"
                                                     "<p>Open the \"Load Scenery Library\" dialog window now?</p>",
                                               "Keep instructions in sync with translated menus and shortcuts").
                                            arg(NavApp::getDatabaseAiracCycleNav()),
                                            tr("Do not &show this dialog again."),
                                            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::No);

    if(result == QMessageBox::Yes)
      loadScenery();
  }
  else if(metaNav->isIncludedAiracCycle() && metaSim->hasProperty(atools::fs::db::PROPERTYNAME_MSFS_NAVIGRAPH_FOUND) &&
          NavApp::isDatabaseAnyMsfs())
  {
    // No navdata update installed  ================================================================

    // Found navdata update in scenery library but not installed in LNM  =============================
    dialog->showInfoMsgBox(lnm::ACTIONS_SHOW_DATABASE_NO_UPDATE,
                           tr("A navdata update was found in your MSFS scenery library but no update has been installed in %1.<br/>"
                              "Quit the program and install the navdata update in %1 using the Navigraph FMS Data Manager to fix this.</p>",
                              "Keep instructions in sync with translated menus and shortcuts").arg(
                             QApplication::applicationName()),
                           tr("Do not &show this dialog again."));
  }
  else if(navDatabaseStatus != navdb::ALL && metaSim != nullptr && metaSim->hasAirports())
  {
    // Old databases =================================================================================
    QStringList msg;
    if(metaSim->getDatabaseVersion() < DatabaseMeta::getApplicationVersion())
      msg.append(tr("The scenery library database was created using a previous version of Little Navmap."));

    if(metaSim->getLastLoadTime() < QDateTime::currentDateTime().addSecs(-MAX_AGE_SECONDS))
    {
      qint64 days = metaSim->getLastLoadTime().date().daysTo(QDate::currentDate());
      msg.append(tr("Scenery library database was not reloaded for more than %1 days.").arg(days));
    }

    if(!msg.isEmpty())
    {
      qDebug() << Q_FUNC_INFO << msg;

      int result = dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_DATABASE_OLD,
                                              tr("<p>%1</p>"
                                                   "<p>It is advised to reload the scenery library database "
                                                     "after each Little Navmap update, "
                                                     "after installing new add-on scenery or after a flight simulator update to "
                                                     "enable new features or benefit from bug fixes.</p>"
                                                     "<p>You can do this in menu \"Scenery Library\" -> "
                                                       "\"Load Scenery Library\".</p>"
                                                       "<p>Open the \"Load Scenery Library\" dialog window now?</p>").
                                              arg(msg.join(tr("<br/>"))),
                                              tr("Do not &show this dialog again."),
                                              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::No);

      if(result == QMessageBox::Yes)
        loadScenery();
    }
  }
}

void DatabaseManager::fontChanged(const QFont& font)
{
  atools::gui::updateAllFonts(databaseDialog, font, atools::gui::WidgetZoomHandler::getRegisteredWidgets());
}
