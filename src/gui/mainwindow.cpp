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

#include "gui/mainwindow.h"

#include "airspace/airspacecontroller.h"
#include "app/navapp.h"
#include "atools.h"
#include "common/constants.h"
#include "common/dirtool.h"
#include "common/elevationprovider.h"
#include "common/filecheck.h"
#include "common/mapcolors.h"
#include "common/mapmarkers.h"
#include "common/settingsmigrate.h"
#include "common/textpointer.h"
#include "common/unit.h"
#include "common/updatehandler.h"
#include "connect/connectclient.h"
#include "connect/xpconnectinstaller.h"
#include "db/databasemanager.h"
#include "exception.h"
#include "fs/gpx/gpxio.h"
#include "gui/choicedialog.h"
#include "gui/dataexchange.h"
#include "gui/desktopservices.h"
#include "gui/dialog.h"
#include "gui/dockwidgethandler.h"
#include "gui/errorhandler.h"
#include "gui/filehistoryhandler.h"
#include "gui/helphandler.h"
#include "gui/messagebox.h"
#include "gui/messagesettings.h"
#include "gui/qrcodedialog.h"
#include "gui/simplewaitdialog.h"
#include "gui/statusbar.h"
#include "gui/stylehandler.h"
#include "gui/tabwidgethandler.h"
#include "gui/timedialog.h"
#include "gui/tools.h"
#include "gui/translator.h"
#include "gui/widgetstate.h"
#include "gui/widgetzoomhandler.h"
#include "info/infocontroller.h"
#include "io/tempfile.h"
#include "logbook/logdatacontroller.h"
#include "logging/loggingguiabort.h"
#include "logging/logginghandler.h"
#include "mapgui/imageexportdialog.h"
#include "mapgui/mapairporthandler.h"
#include "mapgui/mapdetailhandler.h"
#include "mapgui/mapmarkhandler.h"
#include "mapgui/mapthemehandler.h"
#include "mapgui/mapwidget.h"
#include "online/onlinedatacontroller.h"
#include "options/optiondata.h"
#include "options/optionsdialog.h"
#include "perf/aircraftperfcontroller.h"
#include "print/printsupport.h"
#include "profile/profilewidget.h"
#include "query/airportquery.h"
#include "query/procedurequery.h"
#include "route/routecontroller.h"
#include "routeexport/routeexport.h"
#include "routeexport/simbriefhandler.h"
#include "routestring/routestringdialog.h"
#include "routestring/routestringwriter.h"
#include "search/airportsearch.h"
#include "search/logdatasearch.h"
#include "search/navsearch.h"
#include "search/onlinecentersearch.h"
#include "search/onlineclientsearch.h"
#include "search/onlineserversearch.h"
#include "search/proceduresearch.h"
#include "search/searchcontroller.h"
#include "search/userdatasearch.h"
#include "settings/settings.h"
#include "track/trackcontroller.h"
#include "userdata/userdatacontroller.h"
#include "util/htmlbuilder.h"
#include "util/signalhandler.h"
#include "util/version.h"
#include "weather/weathercontexthandler.h"
#include "weather/weatherreporter.h"
#include "weather/windreporter.h"
#include "web/webcontroller.h"

#include <marble/HttpDownloadManager.h>
#include <marble/MarbleAboutDialog.h>
#include <marble/MarbleDirs.h>
#include <marble/MarbleModel.h>
#include <marble/PluginManager.h>

#include <QCloseEvent>
#include <QScreen>
#include <QWindow>
#include <QSslSocket>
#include <QEvent>
#include <QMimeData>
#include <QClipboard>
#include <QProgressDialog>
#include <QThread>
#include <QStringBuilder>
#include <QToolTip>
#include <QActionGroup>
#include <QTimeZone>

#include "ui_mainwindow.h"

// Shutdown will be delayed if closing early to avoid deadlocks in Marble
const static int SHUTDOWN_DELAY_PERIOD_MS = 3000;

// Reminder every half a year
const static qint64 DONATION_TIMEOUT_SECONDS = 180 * 24 * 3600;

using namespace Marble;
using atools::settings::Settings;
using atools::gui::FileHistoryHandler;
using atools::gui::MapPosHistory;
using atools::gui::HelpHandler;
using atools::gui::DockWidgetHandler;
using atools::gui::Application;

MainWindow::MainWindow()
  : QMainWindow(nullptr), ui(new Ui::MainWindow)
{
  qDebug() << Q_FUNC_INFO << "Entry";

  setWindowFlag(Qt::WindowContextHelpButtonHint, false);

  aboutMessage =
    tr("<p style='white-space:pre'>is a free open source flight planner, navigation tool, moving map,<br/>"
       "airport search and airport information system<br/>"
       "for X-Plane 11, X-Plane 12, Flight Simulator X, Prepar3D, Microsoft Flight Simulator 2020 and Microsoft Flight Simulator 2024.</p>"
       "<p>"
         "<b>"
           "<a href=\"%1\">Donate here to support the development of %2</a>."
           "</b>"
         "</p>"
         "<p>This software is licensed under "
           "<a href=\"http://www.gnu.org/licenses/gpl-3.0\">GPL3"
           "</a> or any later version."
         "</p>"
         "<p>The source code for this application is available at "
           "<a href=\"https://github.com/albar965\">GitHub"
           "</a>."
         "</p>"
         "<p>More about my projects at "
           "<a href=\"https://www.littlenavmap.org\">www.littlenavmap.org"
           "</a>."
         "</p>"
         "<p>"
           "<b>Copyright 2015-2027 Alexander Barthel"
           "</b>"
         "</p>").arg(lnm::helpDonateUrl, QCoreApplication::applicationName());

  layoutWarnText = tr("The option \"Allow to undock map window\" in the layout file is "
                      "different than the currently set option.\n"
                      "The layout might not be restored properly.\n\n"
                      "Apply the loaded window layout anyway?");
  // Show a dialog on fatal log events like asserts
  atools::logging::LoggingGuiAbortHandler::setGuiAbortFunction(this);

  try
  {
    // Have to handle exceptions here since no message handler is active yet and no atools::Application method can catch it

    qDebug() << Q_FUNC_INFO << "before setupUi()";
    ui->setupUi(this);
    qDebug() << Q_FUNC_INFO << "after setupUi()";

    // All tabbars =======================================================================
    tabbarsToResize.append({ui->tabWidgetSearch, ui->tabWidgetRoute, ui->tabWidgetInformation, ui->tabWidgetAirport,
                            ui->tabWidgetAircraft});

    // All buttons and labels that have to be resized on font change =================================
    widgetsToResize.append({
      ui->pushButtonRouteClearSelection, ui->pushButtonRouteSettings, ui->pushButtonRouteHelp, ui->pushButtonAircraftPerformanceEdit,
      ui->pushButtonAircraftPerformanceNew, ui->pushButtonAircraftPerformanceLoad, ui->pushButtonAircraftPerformanceSave,
      ui->pushButtonAircraftPerformanceSaveAs, ui->pushButtonAircraftPerformanceHelp, ui->pushButtonAircraftPerfCollectRestart,
      ui->pushButtonAircraftPerfCollectMerge, ui->pushButtonAircraftPerfCollectHelp, ui->pushButtonProfileExpand, ui->pushButtonProfileHelp,
      ui->pushButtonProfileSettings, ui->pushButtonAirportSearchReset, ui->pushButtonAirportSearchClearSelection,
      ui->pushButtonAirportHelpSearch, ui->toolButtonAirportSearch, ui->pushButtonNavSearchReset, ui->pushButtonNavSearchClearSelection,
      ui->pushButtonNavHelpSearch, ui->toolButtonNavSearch, ui->pushButtonProcedureShowAll, ui->pushButtonProcedureSearchReset,
      ui->pushButtonProcedureSearchClearSelection, ui->pushButtonProcedureHelpSearch, ui->pushButtonUserdataAdd, ui->pushButtonUserdataEdit,
      ui->pushButtonUserdataDel, ui->pushButtonUserdataReset, ui->pushButtonUserdataClearSelection, ui->pushButtonUserdataHelp,
      ui->toolButtonUserdata, ui->pushButtonLogdataAdd, ui->pushButtonLogdataEdit, ui->pushButtonLogdataDel, ui->pushButtonLogdataReset,
      ui->pushButtonLogdataClearSelection, ui->pushButtonLogdataHelp, ui->toolButtonLogdata, ui->pushButtonOnlineClientSearchReset,
      ui->pushButtonOnlineClientSearchClearSelection, ui->pushButtonOnlineClientHelpSearch, ui->pushButtonOnlineCenterSearchReset,
      ui->pushButtonOnlineCenterSearchClearSelection, ui->pushButtonOnlineCenterHelpSearch, ui->labelProfileVerticalSlider,
      ui->labelProfileHorizontalSlider});

    // setAttribute(Qt::WA_DeleteOnClose);

    // QString helpFileOffline = HelpHandler::getHelpFile(lnm::helpOfflineFile, OptionData::getLanguageFromConfigFile());

#if defined(Q_OS_MACOS)
    // Reset menu roles to no role if not manually set to avoid side effects from goofy Qt behavior on macOS
    QList<QAction *> stack;
    stack.append(ui->menuBar->actions());
    while(!stack.isEmpty())
    {
      QAction *action = stack.takeFirst();

      // Reset role to do nothing
      if(action->menuRole() == QAction::TextHeuristicRole)
        action->setMenuRole(QAction::NoRole);

      QMenu *menu = action->menu();
      if(menu != nullptr)
      {
        // Add actions from (sub)menu
        for(QAction *sub : menu->actions())
        {
          if(sub != nullptr)
            stack.append(sub);
        }
      }
    }
#endif

#if defined(Q_OS_LINUX)
    // Catch Ctrl+C and other signals to avoid data loss on Linux/Unix systems
    const atools::util::SignalHandler& signalHandler = atools::util::SignalHandler::instance();
    connect(&signalHandler, &atools::util::SignalHandler::sigHupReceived, this, &MainWindow::close, Qt::QueuedConnection);
    connect(&signalHandler, &atools::util::SignalHandler::sigTermReceived, this, &MainWindow::close, Qt::QueuedConnection);
    connect(&signalHandler, &atools::util::SignalHandler::sigIntReceived, this, &MainWindow::close, Qt::QueuedConnection);
#endif

    // Try to avoid short popping up on startup
    ui->labelProfileInfo->hide();

    setAcceptDrops(true);
    defaultToolbarIconSize = iconSize();

    // Show tooltips also for inactive windows (e.g. if a floating window is active)
    setAttribute(Qt::WA_AlwaysShowToolTips);

    // Create misc GUI handlers ============================================
    dialog = new atools::gui::Dialog(this);
    errorHandler = new atools::gui::ErrorHandler(this);
    helpHandler = new atools::gui::HelpHandler(this, aboutMessage, GIT_REVISION_LITTLENAVMAP);
    desktopServices = new atools::gui::DesktopServices(this);

    // Create dock and mainwindow handler ============================================
    atools::settings::Settings& settings = atools::settings::Settings::instance();

    // Clear all settings if user requested after a crash =================
    if(NavApp::isSafeModeFlagSet(safemode::SAFE_MODE_ALL))
      settings.clearSettings();

    dockHandler = new atools::gui::DockWidgetHandler(this,
                                                     // Add all available dock widgets here ==========================
                                                     {ui->dockWidgetAircraft, ui->dockWidgetSearch, ui->dockWidgetProfile,
                                                      ui->dockWidgetInformation, ui->dockWidgetRoute, ui->dockWidgetMap},
                                                     // Add all available toolbars  here =============================
                                                     {ui->toolBarMain, ui->toolBarMap, ui->toolBarMapOptions,
                                                      ui->toolBarMapOptionsRouteAircraft, ui->toolBarMapOptionsOther,
                                                      ui->toolBarRoute, ui->toolBarView, ui->toolBarAirspaces, ui->toolBarTools},
                                                     settings.getAndStoreValue(lnm::OPTIONS_DOCKHANDLER_DEBUG, false).toBool());

    marbleAboutDialog = new Marble::MarbleAboutDialog(this);
    marbleAboutDialog->setApplicationTitle(QCoreApplication::applicationName());

    // Update pointer characters on font change
    connect(NavApp::applicationInstance(), &Application::fontChanged, TextPointer::initPointerCharacters);
    connect(NavApp::applicationInstance(), &Application::fontChanged, TextPointer::printDebug);

    routeExport = new RouteExport(this);
    simbriefHandler = new SimBriefHandler(this);

    qDebug() << Q_FUNC_INFO << "Creating non-modal OptionsDialog";
    Application::showSplashScreenMessage(tr("Loading options ... "));
    optionsDialog = new OptionsDialog(nullptr);

    // get best language and fill options combo box
    optionsDialog->initLanguage();

    // Has to load the state now so options are available for all controller and manager classes
    optionsDialog->restoreState();

    // Dialog is opened with asynchronous open()
    connect(optionsDialog, &QDialog::finished, this, [this](int result) {
      if(result == QDialog::Accepted)
        statusBar->setStatusMessage(tr("Options changed."));
    });

    // Remove central widget ==================================================
    centralWidget()->hide();

    // Create toolbar and dock actions
    setupUi();

    // Load all map feature colors
    Application::showSplashScreenMessage(tr("Loading colors ... "));
    mapcolors::loadColors();

    Application::showSplashScreenMessage(tr("Initializing units ... "));
    Unit::init();
    optionsChangedInitial();

    // Remember original title
    mainWindowTitle = windowTitle();

    // Prepare database and queries
    qDebug() << Q_FUNC_INFO << "Creating DatabaseManager";

    Application::showSplashScreenMessage(tr("Opening databases ... "));
    NavApp::init(this);

    // Initialize and connect the data exchange which sends properties from other started instances
    connect(NavApp::getDataExchangeConst(), &atools::gui::DataExchange::dataFetched, this, &MainWindow::dataExchangeDataFetched);

    NavApp::getStyleHandler()->insertMenuItems(ui->menuWindowStyle);
    NavApp::getStyleHandler()->restoreState();
    NavApp::getStyleHandler()->applyCurrentStyleInitial();

    // Load colors for map features
    mapcolors::init();

    // Add actions for flight simulator database switch in main menu
    NavApp::getDatabaseManager()->insertSimSwitchActions();

    // Weather =====================================
    qDebug() << Q_FUNC_INFO << "Creating WeatherReporter";
    Application::showSplashScreenMessage(tr("Initalizing weather ... "));
    weatherReporter = new WeatherReporter(this, NavApp::getCurrentSimulatorDb());
    weatherContextHandler = new WeatherContextHandler(weatherReporter, NavApp::getConnectClient());

    qDebug() << Q_FUNC_INFO << "Creating WindReporter";
    windReporter = new WindReporter(this, NavApp::getCurrentSimulatorDb());

    // File histories =====================================
    qDebug() << Q_FUNC_INFO << "Creating FileHistoryHandler for flight plans";
    routeFileHistory = new FileHistoryHandler(this, lnm::ROUTE_FILENAMES_RECENT, ui->menuRecentRoutes, ui->actionRecentRoutesClear);

    qDebug() << Q_FUNC_INFO << "Creating RouteController";
    routeController = new RouteController(this, ui->tableViewRoute);

    qDebug() << Q_FUNC_INFO << "Creating FileHistoryHandler for KML files";
    kmlFileHistory = new FileHistoryHandler(this, lnm::ROUTE_FILENAMESKML_RECENT, ui->menuRecentKml, ui->actionClearKmlMenu);

    qDebug() << Q_FUNC_INFO << "Creating FileHistoryHandler for layout files";
    layoutFileHistory = new FileHistoryHandler(this, lnm::LAYOUT_RECENT, ui->menuWindowLayoutRecent, ui->actionWindowLayoutClearRecent);
    layoutFileHistory->setFirstItemShortcut("Ctrl+Shift+W");

    qDebug() << Q_FUNC_INFO << "Creating FileHistoryHandler for marker files";
    markerFileHistory = new FileHistoryHandler(this, lnm::MARKER_RECENT, ui->menuRecentMarkerFiles, ui->actionRecentMarkersClear);

    Application::showSplashScreenMessage(tr("Loading map themes ... "));
    mapThemeHandler = new MapThemeHandler(this);
    mapThemeHandler->loadThemes();

    // Create map widget and replace dummy widget in window
    Application::showSplashScreenMessage(tr("Creating map ... "));
    qDebug() << Q_FUNC_INFO << "Creating MapWidget";
    mapWidget = new MapWidget(this, ui->dockWidgetMap);

    // All marble widget instances from now on are for web and printing
    // disable all not needed plugins in the static list in PluginManager
    PluginManager *pluginManager = mapWidget->model()->pluginManager();
    pluginManager->blacklistPlugin("AtmospherePlugin");
    pluginManager->blacklistPlugin("CompassFloatItem");
    pluginManager->blacklistPlugin("LabelFloatItem");
    pluginManager->blacklistPlugin("MapScaleFloatItem");
    pluginManager->blacklistPlugin("NavigationFloatItem");
    pluginManager->blacklistPlugin("OverviewMap");

    // Map widget is a normal dock window
    ui->verticalLayoutMap->addWidget(mapWidget);
    ui->labelMap->hide();
    // ui->dockWidgetMap->show();

    statusBar = new StatusBar(ui->statusBar);
    statusBar->init();

    // Connect route controlle to newly created map widget
    routeController->connectMapWidget();

    // Update timeouts now since map widget is needed
    weatherReporter->updateTimeouts();

    // Fill theme handler and menus after setting up map widget
    mapThemeHandler->setupMapThemesUi();

    // Init a few late objects since these depend on the map widget instance
    Application::showSplashScreenMessage(tr("Initializing database queries ... "));
    NavApp::initQueries();

    // Create elevation profile widget and replace dummy widget in window
    Application::showSplashScreenMessage(tr("Creating elevation profile ... "));
    qDebug() << Q_FUNC_INFO << "Creating ProfileWidget";
    profileWidget = new ProfileWidget(ui->scrollAreaProfile->viewport());
    ui->scrollAreaProfile->setWidget(profileWidget);
    profileWidget->show();

    // Have to create searches in the same order as the tabs
    qDebug() << Q_FUNC_INFO << "Creating SearchController";
    Application::showSplashScreenMessage(tr("Creating search ... "));
    searchController = new SearchController(this, ui->tabWidgetSearch);
    searchController->createAirportSearch(ui->tableViewAirportSearch);
    searchController->createNavSearch(ui->tableViewNavSearch);
    searchController->createProcedureSearch(ui->treeWidgetApproachSearch);
    searchController->createUserdataSearch(ui->tableViewUserdata);
    searchController->createLogdataSearch(ui->tableViewLogdata);
    searchController->createOnlineClientSearch(ui->tableViewOnlineClientSearch);
    searchController->createOnlineCenterSearch(ui->tableViewOnlineCenterSearch);
    searchController->createOnlineServerSearch(ui->tableViewOnlineServerSearch);

    qDebug() << Q_FUNC_INFO << "Creating InfoController";
    Application::showSplashScreenMessage(tr("Creating information ... "));
    infoController = new InfoController(this);

    qDebug() << Q_FUNC_INFO << "Creating PrintSupport";
    printSupport = new PrintSupport(this);

    qDebug() << Q_FUNC_INFO << "Connecting slots";
    connectAllSlots();
    NavApp::getAircraftPerfController()->connectAllSlots();

    // Emit program wide font change to update all widgets
    // emit Application::applicationInstance()->fontChanged(QGuiApplication::font());

    // Append toolbar buttons/widgets ===========================================================
    // Add wind dropdown button
    windReporter->addToolbarButton();
    ui->toolBarMapOptions->addSeparator();

    // Add user defined points toolbar button and submenu items
    NavApp::getUserdataController()->addToolbarButton();

    // Add toolbar button for map marks like holds, patterns and others
    // Order here defines order of buttons on toolbar
    NavApp::getMapMarkHandler()->addToolbarButton();

    // These are inserted at defined positions
    NavApp::getMapAirportHandler()->insertToolbarButton();
    NavApp::getMapDetailHandler()->insertToolbarButton();

    qDebug() << Q_FUNC_INFO << "Reading settings";
    Application::showSplashScreenMessage(tr("Reading settings ... "));
    restoreStateMain();

    // Update window states based on actions
    allowDockingWindows();
    allowMovingWindows();
    hideTitleBar();

    updateActionStates();
    updateMarkActionStates();
    updateHighlightActionStates();

    NavApp::getAirspaceController()->updateButtonsAndActions();
    updateOnlineActionStates();

    qDebug() << Q_FUNC_INFO << "Setting theme";
    updateMapKeys(); // First update keys in GUI map widget - web API not started yet

    // Wait until everything is set up and update map
    updateMapObjectsShown();

    profileWidget->updateProfileShowFeatures();

    updateWindowTitle();

    updateXpconnectInstallOptions();

    // Enable or disable tooltips - call later since it needs the map window
    optionsDialog->updateTooltipOption();
    optionsDialog->initActions();

    // Print the size of all container classes to detect overflow or memory leak conditions
    // Do this every 30 seconds if enabled with "[Options] StorageDebug=true" in ini file
    if(Settings::instance().getAndStoreValue(lnm::OPTIONS_STORAGE_DEBUG, false).toBool())
    {
      debugDumpContainerSizesTimer.setInterval(30000);
      connect(&debugDumpContainerSizesTimer, &QTimer::timeout, this, &MainWindow::debugDumpContainerSizes);
      debugDumpContainerSizesTimer.start();
    }

    atools::gui::Application::showSplashScreenMessage(tr("Applying menu styles ... "));
    NavApp::getStyleHandler()->applyStyleSheet(this);

    qDebug() << Q_FUNC_INFO << "Constructor done";
  }
  // Exit application if something goes wrong
  catch(atools::Exception& e)
  {
    ATOOLS_HANDLE_EXCEPTION(e);
  }
  catch(...)
  {
    ATOOLS_HANDLE_UNKNOWN_EXCEPTION;
  }

  atools::settings::Settings& settings = atools::settings::Settings::instance();

  if(settings.getAndStoreValue(lnm::OPTIONS_DEBUG_MENU, false).toBool())
  {
    debugActionDumpRoute = new QAction("DEBUG - Dump Route", ui->menuHelp);
    this->addAction(debugActionDumpRoute);

    debugActionDumpFlightplan = new QAction("DEBUG - Dump flightplan", ui->menuHelp);
    this->addAction(debugActionDumpFlightplan);

    debugActionForceUpdates = new QAction("DEBUG - Force check updates", ui->menuHelp);
    this->addAction(debugActionForceUpdates);

    debugActionReloadPlan = new QAction("DEBUG - Reload flight plan", ui->menuHelp);
    this->addAction(debugActionReloadPlan);

    debugActionPlanEdit = new QAction("DEBUG - Open flight plan in editor", ui->menuHelp);
    this->addAction(debugActionPlanEdit);

    debugActionPerfEdit = new QAction("DEBUG - Open perf in editor", ui->menuHelp);
    this->addAction(debugActionPerfEdit);

    debugActionDumpLayers = new QAction("DEBUG - Dump map layers", ui->menuHelp);
    this->addAction(debugActionDumpLayers);

    debugActionResetUpdate = new QAction("DEBUG - Reset update timestamp to -2 days", ui->menuHelp);
    this->addAction(debugActionResetUpdate);

    debugActionRestartApplication = new QAction("DEBUG - Restart application", ui->menuHelp);
    this->addAction(debugActionRestartApplication);

    debugActionThrowException = new QAction("DEBUG - Crash by throwing an exception", ui->menuHelp);
    this->addAction(debugActionThrowException);

    debugActionSegfault = new QAction("DEBUG - Crash with a segment violation", ui->menuHelp);
    this->addAction(debugActionSegfault);

    debugActionAssert = new QAction("DEBUG - Crash with an assert", ui->menuHelp);
    this->addAction(debugActionAssert);

    debugActionMoveAircraft = new QAction("DEBUG - Enable aircraft movement with mouse", ui->menuHelp);
    debugActionMoveAircraft->setCheckable(true);
    this->addAction(debugActionMoveAircraft);

    debugActionExportPlans = new QAction("DEBUG - Multiexport Drag and Dropped Flight Plans", ui->menuHelp);
    debugActionExportPlans->setCheckable(true);
    this->addAction(debugActionExportPlans);

    debugActionMapPaint = new QAction("DEBUG - Show paint performance", ui->menuHelp);
    debugActionMapPaint->setCheckable(true);
    this->addAction(debugActionMapPaint);

    ui->menuHelp->addSeparator();
    ui->menuHelp->addSeparator();
    ui->menuHelp->addAction(debugActionDumpRoute);
    ui->menuHelp->addAction(debugActionDumpFlightplan);
    ui->menuHelp->addAction(debugActionForceUpdates);
    ui->menuHelp->addAction(debugActionReloadPlan);
    ui->menuHelp->addAction(debugActionPlanEdit);
    ui->menuHelp->addAction(debugActionPerfEdit);
    ui->menuHelp->addAction(debugActionDumpLayers);
    ui->menuHelp->addAction(debugActionResetUpdate);
    ui->menuHelp->addAction(debugActionRestartApplication);

    QMenu *crashMenu = new QMenu("DEBUG - Crash", ui->menuHelp);
    crashMenu->addAction(debugActionThrowException);
    crashMenu->addAction(debugActionSegfault);
    crashMenu->addAction(debugActionAssert);
    ui->menuHelp->addMenu(crashMenu);

    ui->menuHelp->addSeparator();
    ui->menuHelp->addAction(debugActionMoveAircraft);
    ui->menuHelp->addAction(debugActionExportPlans);
    ui->menuHelp->addAction(debugActionMapPaint);

    connect(debugActionDumpRoute, &QAction::triggered, this, &MainWindow::debugActionTriggeredDumpRoute);
    connect(debugActionDumpFlightplan, &QAction::triggered, this, &MainWindow::debugActionTriggeredDumpFlightplan);
    connect(debugActionForceUpdates, &QAction::triggered, this, &MainWindow::debugActionTriggeredForceUpdates);
    connect(debugActionReloadPlan, &QAction::triggered, this, &MainWindow::debugActionTriggeredReloadPlan);
    connect(debugActionPlanEdit, &QAction::triggered, this, &MainWindow::debugActionTriggeredPlanEdit);
    connect(debugActionPerfEdit, &QAction::triggered, this, &MainWindow::debugActionTriggeredPerfEdit);
    connect(debugActionDumpLayers, &QAction::triggered, this, &MainWindow::debugActionTriggeredDumpLayers);
    connect(debugActionResetUpdate, &QAction::triggered, this, &MainWindow::debugActionTriggeredResetUpdate);
    connect(debugActionRestartApplication, &QAction::triggered, this, [this]()->void {restartApplication(false);});
    connect(debugActionThrowException, &QAction::triggered, this, &MainWindow::debugActionTriggeredThrowException);
    connect(debugActionSegfault, &QAction::triggered, this, &MainWindow::debugActionTriggeredSegfault);
    connect(debugActionAssert, &QAction::triggered, this, &MainWindow::debugActionTriggeredAssert);
    connect(debugActionMoveAircraft, &QAction::toggled, this, &MainWindow::updateActionStates);
    connect(debugActionExportPlans, &QAction::toggled, this, &MainWindow::updateActionStates);
    connect(debugActionMapPaint, &QAction::toggled, this, &MainWindow::updateActionStates);
  }

  // Set font for user interface ====================================================
  // Signal font change is sent again manually later in mainWindowShown()
  Application::showSplashScreenMessage(tr("Setting user interface font ... "));
  QString fontString = settings.valueStr(lnm::OPTIONS_DIALOG_GUI_FONT, QString());
  QFont font;
  if(!fontString.isEmpty())
  {
    font.fromString(fontString);

    if(font != QFontDatabase::systemFont(QFontDatabase::GeneralFont))
    {
      QApplication::setFont(font);
      fontChangedFromDefault = true;
    }
    // else use default if it is already the system font
  }
  // else use default if not set

  // Update manually since no fontChanged is sent on startup for unchanged application font
  Application::showSplashScreenMessage(tr("Initializing pointers ... "));
  TextPointer::initPointerCharacters(QApplication::font());
  TextPointer::printDebug();

  qDebug() << Q_FUNC_INFO << "Exit";
}

MainWindow::~MainWindow()
{
  qDebug() << Q_FUNC_INFO << "Enter";
  delete ui;
  qDebug() << Q_FUNC_INFO << "Exit";
}

void MainWindow::deInit()
{
  qDebug() << Q_FUNC_INFO << "Enter deInitCalled" << deInitCalled;

  if(!deInitCalled)
  {
    deInitCalled = true;
    Application::setShuttingDown();

    if(Application::isRestartApplication())
      // Dialog will be deleted by its parent
      shutdownWaitDialog = new atools::gui::SimpleWaitDialogWidget(this, tr("Restarting ..."));

    qDebug() << Q_FUNC_INFO << "stopping timers";
    statusBar->deInit();
    weatherUpdateTimer.stop();
    autoSaveTrailTimer.stop();
    mapWidget->cancelJumpBack();
    profileWidget->cancelJumpBack();

    // Close all queries
    qDebug() << Q_FUNC_INFO << "preDatabaseLoad()";
    preDatabaseLoad();

    // Free all queries
    qDebug() << Q_FUNC_INFO << "QueryManager::instance()->shutdown()";
    QueryManager::instance()->shutdown();

    ATOOLS_DELETE_LOG(routeStringDialog);
    ATOOLS_DELETE_LOG(routeController);
    ATOOLS_DELETE_LOG(searchController);
    ATOOLS_DELETE_LOG(weatherReporter);
    ATOOLS_DELETE_LOG(windReporter);
    ATOOLS_DELETE_LOG(profileWidget);
    ATOOLS_DELETE_LOG(marbleAboutDialog);
    ATOOLS_DELETE_LOG(infoController);
    ATOOLS_DELETE_LOG(printSupport);
    ATOOLS_DELETE_LOG(routeFileHistory);
    ATOOLS_DELETE_LOG(kmlFileHistory);
    ATOOLS_DELETE_LOG(layoutFileHistory);
    ATOOLS_DELETE_LOG(markerFileHistory);
    ATOOLS_DELETE_LOG(mapWidget);
    ATOOLS_DELETE_LOG(dialog);
    ATOOLS_DELETE_LOG(errorHandler);
    ATOOLS_DELETE_LOG(helpHandler);
    ATOOLS_DELETE_LOG(desktopServices);
    ATOOLS_DELETE_LOG(actionGroupMapProjection);
    ATOOLS_DELETE_LOG(actionGroupMapSunShading);
    ATOOLS_DELETE_LOG(actionGroupMapWeatherSource);
    ATOOLS_DELETE_LOG(actionGroupMapWeatherWindSource);
    ATOOLS_DELETE_LOG(routeExport);
    ATOOLS_DELETE_LOG(weatherContextHandler);
    ATOOLS_DELETE_LOG(simbriefHandler);
    ATOOLS_DELETE_LOG(mapThemeHandler);
    ATOOLS_DELETE_LOG(statusBar);

    // Hide all windows and continue long running shutdown in the background =============
    QToolTip::hideText();

    if(!Application::isRestartApplication())
      dockHandler->hideAllWindows();

    ATOOLS_DELETE_LOG(optionsDialog);

    // Delete NavApp members
    NavApp::deInit();

    Unit::deInit();

    ATOOLS_DELETE_LOG(ui);
    ATOOLS_DELETE_LOG(dockHandler);

    if(Application::isRestartApplication() && Application::isResetSettings())
      Settings::clearAndShutdown();
    else
      Settings::shutdown();

    // Free translations
    atools::gui::Translator::unload();

#if defined(Q_OS_LINUX)
    // Remove signal handler
    atools::util::SignalHandler::deleteInstance();
#endif

    qDebug() << Q_FUNC_INFO << "About to exit";

    // Remove lock file
    atools::gui::Application::recordExit();

    atools::logging::LoggingGuiAbortHandler::resetGuiAbortFunction();
  }
  else
    qWarning() << Q_FUNC_INFO << "deInit called more than once";
}

void MainWindow::dataExchangeDataFetched(atools::util::Properties dataExchangeProperties)
{
  // Check for message from other instance
  if(!dataExchangeProperties.isEmpty())
  {
    // Found message
    qDebug() << Q_FUNC_INFO << dataExchangeProperties;

    // Extract filenames from known options ================================

    // Quit without activate =====================================================
    if(dataExchangeProperties.contains(lnm::STARTUP_COMMAND_QUIT))
      close();
    else
    {
      // Test for available files and extract files from data exchange properties
      const FileCheck fileCheck(dataExchangeProperties);

      // Load files if found and exist ===========================================
      if(!fileCheck.getFlightplanFile().isEmpty())
      {
        if(fileCheck.isFlightPlanIsOther())
          // Double clicked on file - open normally with warnings
          routeOpenFile(fileCheck.getFlightplanFile(), fileCheck.isForceLoading());
        else
          // Open silently without correction and no warnings
          routeOpenFileFromDataExchange(fileCheck.getFlightplanFile(), fileCheck.isForceLoading());
      }

      if(!fileCheck.getFlightplanDescription().isEmpty())
        routeOpenDescrFromDataExchange(fileCheck.getFlightplanDescription(), fileCheck.isForceLoading());

      if(!fileCheck.getAircraftPerfFile().isEmpty())
        NavApp::getAircraftPerfController()->loadFile(fileCheck.getAircraftPerfFile(), fileCheck.isForceLoading());

      if(!fileCheck.getLayoutFile().isEmpty())
        loadLayoutDelayed(fileCheck.getLayoutFile());

      if(!fileCheck.getGpxFile().isEmpty())
        trailLoadGpxFile(fileCheck.getGpxFile(), fileCheck.isForceLoading());

      if(!fileCheck.getMarkersFile().isEmpty())
        loadMarkersFile(fileCheck.getMarkersFile(), fileCheck.isForceLoading());

      // Activate window - always sent by other instance =====================================================
      if(dataExchangeProperties.contains(lnm::STARTUP_COMMAND_ACTIVATE))
      {
        setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);

        QWidget *widget = QApplication::activeModalWidget() != nullptr ? QApplication::activeModalWidget() : this;
        widget->activateWindow();
        widget->raise();
      }
    }
  }
  else
    qDebug() << Q_FUNC_INFO << "properties empty";
}

void MainWindow::debugActionTriggeredDumpRoute()
{
  qDebug() << "======================================================================================";
  qDebug() << Q_FUNC_INFO;
  qDebug() << NavApp::getRouteConst();
  qDebug() << "======================================================================================";
}

void MainWindow::debugActionTriggeredDumpFlightplan()
{
  qDebug() << "======================================================================================";
  qDebug() << Q_FUNC_INFO;
  qDebug() << NavApp::getRouteConst().getFlightplanConst();
  qDebug() << "======================================================================================";
}

void MainWindow::debugActionTriggeredForceUpdates()
{
  NavApp::checkForUpdates(OptionData::instance().getUpdateChannels(), false /* manual */, false /* startup */, true /* forceDebug */);
}

void MainWindow::debugActionTriggeredReloadPlan()
{
  QString file = routeController->getRouteFilePath();
  routeController->loadFlightplan(file, true /* correctAndWarn */, false /* clearUndoState */);
}

void MainWindow::debugActionTriggeredPlanEdit()
{
  desktopServices->openFile(routeController->getRouteFilePath());
}

void MainWindow::debugActionTriggeredPerfEdit()
{
  desktopServices->openFile(NavApp::getAircraftPerfController()->getCurrentFilename());
}

void MainWindow::debugActionTriggeredDumpLayers()
{
  mapWidget->dumpMapLayers();
}

void MainWindow::debugActionTriggeredResetUpdate()
{
  Settings::instance().setValueVar(lnm::OPTIONS_UPDATE_LAST_CHECKED, QDateTime::currentSecsSinceEpoch() - 3600L * 48L);
}

void MainWindow::debugActionTriggeredThrowException()
{
  if(QMessageBox::question(this, QApplication::applicationName(), "This will crash the application.\n\nContinue?") == QMessageBox::Ok)
    throw std::exception();
}

void MainWindow::debugActionTriggeredSegfault()
{
  if(QMessageBox::question(this, QApplication::applicationName(), "This will crash the application.\n\nContinue?") == QMessageBox::Ok)
  {
    char *ptr = nullptr;
    *ptr = '\0';
  }
}

void MainWindow::debugActionTriggeredAssert()
{
  if(QMessageBox::question(this, QApplication::applicationName(), "This will crash the application.\n\nContinue?") == QMessageBox::Ok)
  {
    QList<int> list;
    list.constFirst();
  }
}

bool MainWindow::isDebugMovingAircraft() const
{
  return debugActionMoveAircraft != nullptr ? debugActionMoveAircraft->isChecked() : false;
}

bool MainWindow::isDebugMapPaint() const
{
  return debugActionMapPaint != nullptr ? debugActionMapPaint->isChecked() : false;
}

void MainWindow::updateMap() const
{
  mapWidget->update();
}

void MainWindow::checkForUpdates()
{
  NavApp::checkForUpdates(OptionData::instance().getUpdateChannels(), true /* manual */, false /* startup */, false /* forceDebug */);
}

void MainWindow::showOnlineDownloads()
{
  helpHandler->openHelpUrlWeb(lnm::helpOnlineDownloadsUrl, lnm::helpLanguageOnline());
}

void MainWindow::showChangelogFile()
{
  desktopServices->openFile(QApplication::applicationDirPath() % atools::SEP % "CHANGELOG.txt");
}

void MainWindow::showChangelogOnline()
{
  desktopServices->openUrl(atools::replaceVar(lnm::helpOnlineChangelogUrl,
  {
    {QStringLiteral("VERSION"), QApplication::applicationVersion()}
  }));
}

void MainWindow::showDonationPage()
{
  desktopServices->openUrl(lnm::helpDonateUrl);
}

void MainWindow::showManualDownloadPage()
{
  desktopServices->openUrl(lnm::helpManualDownloadUrl);
}

void MainWindow::showFaqPage()
{
  desktopServices->openUrl(lnm::helpFaqUrl);
}

void MainWindow::showOfflineHelp()
{
  desktopServices->openFile(HelpHandler::getHelpFile(lnm::helpOfflineFile, OptionData::getLanguageFromConfigFile()));
}

void MainWindow::openLogFile()
{
  for(const QString& log : atools::logging::LoggingHandler::getLogFiles(false /* includeBackups */))
    desktopServices->openFile(log);
}

void MainWindow::openConfigFile()
{
  desktopServices->openFile(Settings::getFilename());
}

void MainWindow::setupUi()
{
  // Reduce large icons on mac once intially
#if defined(Q_OS_MACOS)

  for(QToolBar *toolbar : dockHandler->getToolBars())
  {
    QSizeF size = toolbar->iconSize();
    size *= 0.72f;
    toolbar->setIconSize(size.toSize());
  }
#endif

  // Projection menu items
  actionGroupMapProjection = new QActionGroup(ui->menuViewProjection);
  actionGroupMapProjection->setObjectName("actionGroupMapProjection");
  ui->actionMapProjectionMercator->setActionGroup(actionGroupMapProjection);
  ui->actionMapProjectionSpherical->setActionGroup(actionGroupMapProjection);

  // Sun shading sub menu
  actionGroupMapSunShading = new QActionGroup(ui->menuSunShading);
  actionGroupMapSunShading->setObjectName("actionGroupMapSunShading");
  actionGroupMapSunShading->addAction(ui->actionMapShowSunShadingSimulatorTime);
  actionGroupMapSunShading->addAction(ui->actionMapShowSunShadingRealTime);
  actionGroupMapSunShading->addAction(ui->actionMapShowSunShadingUserTime);

  // Weather source sub menu
  actionGroupMapWeatherSource = new QActionGroup(ui->menuMapShowAirportWeatherSource);
  actionGroupMapWeatherSource->setObjectName("actionGroupMapWeatherSource");
  actionGroupMapWeatherSource->addAction(ui->actionMapShowWeatherDisabled);
  actionGroupMapWeatherSource->addAction(ui->actionMapShowWeatherSimulator);
  actionGroupMapWeatherSource->addAction(ui->actionMapShowWeatherActiveSky);
  actionGroupMapWeatherSource->addAction(ui->actionMapShowWeatherNoaa);
  actionGroupMapWeatherSource->addAction(ui->actionMapShowWeatherVatsim);
  actionGroupMapWeatherSource->addAction(ui->actionMapShowWeatherIvao);

  // Weather source sub menu
  actionGroupMapWeatherWindSource = new QActionGroup(ui->menuHighAltitudeWindSource);
  actionGroupMapWeatherWindSource->setObjectName("actionGroupMapWeatherWindSource");
  actionGroupMapWeatherWindSource->addAction(ui->actionMapShowWindDisabled);
  actionGroupMapWeatherWindSource->addAction(ui->actionMapShowWindManual);
  actionGroupMapWeatherWindSource->addAction(ui->actionMapShowWindSimulator);
  actionGroupMapWeatherWindSource->addAction(ui->actionMapShowWindNOAA);

  // Tool button in flight plan report

  ui->toolButtonAircraftPerformanceWind->setMenu(new QMenu(ui->toolButtonAircraftPerformanceWind));
  QMenu *buttonMenu = ui->toolButtonAircraftPerformanceWind->menu();
  buttonMenu->setToolTipsVisible(true);
  buttonMenu->addActions({ui->actionMapShowWindDisabled, ui->actionMapShowWindManual,
                          ui->actionMapShowWindSimulator, ui->actionMapShowWindNOAA});

  // Update dock widget actions with tooltip, status tip and keypress
  // Flight Planning ==================================
  ui->dockWidgetRoute->toggleViewAction()->setIcon(QIcon(":/littlenavmap/resources/icons/routedock.svg"));
  ui->dockWidgetRoute->toggleViewAction()->setShortcut(QKeySequence(tr("Alt+1")));
  ui->dockWidgetRoute->toggleViewAction()->setToolTip(tr("Open or show the %1 dock window").
                                                      arg(ui->dockWidgetRoute->windowTitle()));
  ui->dockWidgetRoute->toggleViewAction()->setStatusTip(ui->dockWidgetRoute->toggleViewAction()->toolTip());

  // Search ==================================
  ui->dockWidgetSearch->toggleViewAction()->setIcon(QIcon(":/littlenavmap/resources/icons/searchdock.svg"));
  ui->dockWidgetSearch->toggleViewAction()->setShortcut(QKeySequence(tr("Alt+2")));
  ui->dockWidgetSearch->toggleViewAction()->setToolTip(tr("Open or show the %1 dock window").
                                                       arg(ui->dockWidgetSearch->windowTitle()));
  ui->dockWidgetSearch->toggleViewAction()->setStatusTip(ui->dockWidgetSearch->toggleViewAction()->toolTip());

  // Progress ==================================
  ui->dockWidgetAircraft->toggleViewAction()->setIcon(QIcon(":/littlenavmap/resources/icons/aircraftdock.svg"));
  ui->dockWidgetAircraft->toggleViewAction()->setShortcut(QKeySequence(tr("Alt+3")));
  ui->dockWidgetAircraft->toggleViewAction()->setToolTip(tr("Open or show the %1 dock window").
                                                         arg(ui->dockWidgetAircraft->windowTitle()));
  ui->dockWidgetAircraft->toggleViewAction()->setStatusTip(ui->dockWidgetAircraft->toggleViewAction()->toolTip());

  // Profile ==================================
  ui->dockWidgetProfile->toggleViewAction()->setIcon(QIcon(":/littlenavmap/resources/icons/profiledock.svg"));
  ui->dockWidgetProfile->toggleViewAction()->setShortcut(QKeySequence(tr("Alt+4")));
  ui->dockWidgetProfile->toggleViewAction()->setToolTip(tr("Open or show the %1 dock window").
                                                        arg(ui->dockWidgetProfile->windowTitle()));
  ui->dockWidgetProfile->toggleViewAction()->setStatusTip(ui->dockWidgetProfile->toggleViewAction()->toolTip());

  // Information ==================================
  ui->dockWidgetInformation->toggleViewAction()->setIcon(QIcon(":/littlenavmap/resources/icons/infodock.svg"));
  ui->dockWidgetInformation->toggleViewAction()->setShortcut(QKeySequence(tr("Alt+5")));
  ui->dockWidgetInformation->toggleViewAction()->setToolTip(tr("Open or show the %1 dock window").
                                                            arg(ui->dockWidgetInformation->windowTitle().
                                                                toLower()));
  ui->dockWidgetInformation->toggleViewAction()->setStatusTip(ui->dockWidgetInformation->toggleViewAction()->toolTip());

  // Connect to methods internally
  dockHandler->connectDockWindows();

  // Add dock actions to main menu
  ui->menuWindowDock->addActions({ui->dockWidgetRoute->toggleViewAction(),
                                  ui->dockWidgetSearch->toggleViewAction(),
                                  ui->dockWidgetAircraft->toggleViewAction(),
                                  ui->dockWidgetProfile->toggleViewAction(),
                                  ui->dockWidgetInformation->toggleViewAction()});

  // Add toobar actions to menu
  ui->menuWindowToolbars->addActions({ui->toolBarMain->toggleViewAction(),
                                      ui->toolBarMap->toggleViewAction(),
                                      ui->toolBarMapOptions->toggleViewAction(),
                                      ui->toolBarMapOptionsOther->toggleViewAction(),
                                      ui->toolBarRoute->toggleViewAction(),
                                      ui->toolBarMapOptionsRouteAircraft->toggleViewAction(),
                                      ui->toolBarAirspaces->toggleViewAction(),
                                      ui->toolBarView->toggleViewAction(),
                                      ui->toolBarTools->toggleViewAction()});
  ui->menuView->insertSeparator(ui->actionShowStatusbar);

  // Add toolbar actions to toolbar
  ui->toolBarView->addAction(ui->dockWidgetRoute->toggleViewAction());
  ui->toolBarView->addAction(ui->dockWidgetSearch->toggleViewAction());
  ui->toolBarView->addAction(ui->dockWidgetAircraft->toggleViewAction());
  ui->toolBarView->addAction(ui->dockWidgetProfile->toggleViewAction());
  ui->toolBarView->addAction(ui->dockWidgetInformation->toggleViewAction());
}

void MainWindow::clearProcedureCache()
{
  QueryManager::instance()->getQueriesGui()->getProcedureQuery()->clearCache();
}

void MainWindow::connectAllSlots()
{
  // Options dialog ===================================================================
  // Restart next time in main loop
  connect(optionsDialog, &OptionsDialog::restartApplication, this, &MainWindow::restartApplication, Qt::QueuedConnection);

  // Notify others of options change
  connect(optionsDialog, &OptionsDialog::optionsChanged, this, &MainWindow::optionsChanged);

  // Options dialog font ===================================================================
  Application *app = NavApp::applicationInstance();
  if(app != nullptr)
  {
    // Needs to be called first since it updates the font in all windows
    connect(app, &Application::fontChanged, this, &MainWindow::fontChanged);

    // Update dock widget title bar
    connect(app, &Application::fontChanged, dockHandler, &atools::gui::DockWidgetHandler::fontChanged);

    // Update menu bar
    connect(app, &Application::fontChanged, menuWidget(), &QWidget::setFont);

    // Rest later to update non-modal windows and more
    connect(app, &Application::fontChanged, searchController, &SearchController::fontChanged);
    connect(app, &Application::fontChanged, NavApp::getLogdataController(), &LogdataController::fontChanged);
    connect(app, &Application::fontChanged, routeController, &RouteController::fontChanged);
    connect(app, &Application::fontChanged, infoController, &InfoController::fontChanged);
    connect(app, &Application::fontChanged, optionsDialog, &OptionsDialog::fontChanged);
    connect(app, &Application::fontChanged, profileWidget, &ProfileWidget::fontChanged);
    connect(app, &Application::fontChanged, NavApp::getAircraftPerfController(), &AircraftPerfController::fontChanged);
    connect(app, &Application::fontChanged, NavApp::getDatabaseManager(), &DatabaseManager::fontChanged);
    connect(app, &Application::fontChanged, NavApp::getConnectClient(), &ConnectClient::fontChanged);
  }

  // Warning when selecting export options ===================================================================
  connect(ui->actionRouteSaveApprWaypointsOpt, &QAction::toggled, routeExport, &RouteExport::warnExportOptionsFromMenu);
  connect(ui->actionRouteSaveSidStarWaypointsOpt, &QAction::toggled, routeExport, &RouteExport::warnExportOptionsFromMenu);
  connect(ui->actionRouteSaveAirwayWaypointsOpt, &QAction::toggled, routeExport, &RouteExport::warnExportOptionsFromMenu);

  // Updated manually in dialog
  // connect(optionsDialog, &OptionsDialog::optionsChanged, NavApp::getWebController(), &WebController::optionsChanged);

  // Style handler ===================================================================
  // Save complete state due to crashes in Qt
  AircraftPerfController *perfController = NavApp::getAircraftPerfController();
  const StyleHandler *styleHandler = NavApp::getStyleHandler();
  connect(styleHandler, &StyleHandler::preStyleChange, this, &MainWindow::saveStateNow);
  connect(styleHandler, &StyleHandler::styleChanged, this, &MainWindow::styleChanged);

  // WindReporter ===================================================================================
  // Wind has to be calculated first - receive routeChanged signal first
  connect(routeController, &RouteController::routeChanged, windReporter, &WindReporter::updateToolButtonState);
  connect(perfController, &AircraftPerfController::aircraftPerformanceChanged, windReporter, &WindReporter::updateToolButtonState);

  // Aircraft performance signals =======================================================
  connect(ui->actionAircraftPerformanceWarnMismatch, &QAction::toggled, perfController, &AircraftPerfController::warningChanged);

  connect(perfController, &AircraftPerfController::aircraftPerformanceChanged, routeController,
          &RouteController::aircraftPerformanceChanged);
  connect(perfController, &AircraftPerfController::windChanged, routeController, &RouteController::windUpdated);
  connect(perfController, &AircraftPerfController::windChanged, profileWidget, &ProfileWidget::windUpdated);
  connect(perfController, &AircraftPerfController::windChanged, mapWidget, &MapWidget::windDisplayUpdated);

  connect(routeController, &RouteController::routeChanged, perfController, &AircraftPerfController::routeChanged);
  connect(routeController, &RouteController::routeAltitudeChanged, perfController, &AircraftPerfController::routeAltitudeChanged);

  // Route export signals =======================================================
  connect(routeExport, &RouteExport::optionsUpdated, this, &MainWindow::updateActionStates);
  connect(routeExport, &RouteExport::showRect, mapWidget, &MapPaintWidget::showRect);
  connect(routeExport, &RouteExport::selectDepartureParking, routeController, &RouteController::selectDepartureParking);
  connect(routeExport, &RouteExport::routeSaveLnmExported, this, &MainWindow::routeSaveLnmExported);

  // Fetch and upload to/from SimBrief
  connect(ui->actionRouteSendToSimBrief, &QAction::triggered, simbriefHandler, &SimBriefHandler::sendRouteToSimBrief);
  connect(ui->actionRouteFetchFromSimBrief, &QAction::triggered, simbriefHandler, &SimBriefHandler::fetchRouteFromSimBrief);

  // Route controller signals =======================================================
  UserdataController *userdataController = NavApp::getUserdataController();
  connect(routeController, &RouteController::showRect, mapWidget, &MapPaintWidget::showRect);
  connect(routeController, &RouteController::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(routeController, &RouteController::changeMark, mapWidget, &MapWidget::changeSearchMark);
  connect(routeController, &RouteController::routeChanged, mapWidget, &MapPaintWidget::routeChanged);
  connect(routeController, &RouteController::routeAltitudeChanged, mapWidget, &MapPaintWidget::routeAltitudeChanged);
  connect(routeController, &RouteController::preRouteCalc, profileWidget, &ProfileWidget::preRouteCalc);
  connect(routeController, &RouteController::showInformation, infoController, &InfoController::showInformation);
  connect(routeController, &RouteController::addUserpointFromMap, userdataController, &UserdataController::addUserpointFromMap);
  connect(routeController, &RouteController::showProcedures, searchController->getProcedureSearch(), &ProcedureSearch::showProcedures);

  connect(routeController, &RouteController::addRangeMark, mapWidget, &MapWidget::addRangeMark);
  connect(routeController, &RouteController::addPatternMarker, mapWidget, &MapWidget::addPatternMarker);
  connect(routeController, &RouteController::addHoldingMarker, mapWidget, &MapWidget::addHoldingMarker);
  connect(routeController, &RouteController::addNavRangeMark, mapWidget, &MapWidget::addNavRangeMark);

  // Update rubber band in map window if user hovers over profile
  connect(profileWidget, &ProfileWidget::highlightProfilePoint, mapWidget, &MapPaintWidget::changeProfileHighlight);
  connect(profileWidget, &ProfileWidget::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(profileWidget, &ProfileWidget::profileAltCalculationFinished, routeController, &RouteController::updateModelTimeFuelWindAlt);

  connect(routeController, &RouteController::routeChanged, profileWidget, &ProfileWidget::routeChanged);
  connect(routeController, &RouteController::routeAltitudeChanged, profileWidget, &ProfileWidget::routeAltitudeChanged);
  connect(routeController, &RouteController::routeChanged, this, &MainWindow::updateActionStates);
  connect(routeController, &RouteController::routeInsert, this, &MainWindow::routeInsert);
  connect(routeController, &RouteController::addAirportMsa, mapWidget, &MapWidget::addMsaMarker);

  connect(routeController, &RouteController::routeChanged, NavApp::updateWindowTitle);
  connect(routeController, &RouteController::routeChanged, infoController, &InfoController::routeChanged);

  // Add departure and dest runway actions separately to windows since their shortcuts overlap with context menu shortcuts
  const static QList<QAction *> ACTIONS({ui->actionShowDepartureCustom, ui->actionShowApproachCustom});
  mapWidget->addActions(ACTIONS);
  ui->dockWidgetInformation->addActions(ACTIONS);
  ui->dockWidgetAircraft->addActions(ACTIONS);
  ui->dockWidgetProfile->addActions(ACTIONS);
  ui->actionShowDepartureCustom->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  ui->actionShowApproachCustom->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  connect(ui->actionShowDepartureCustom, &QAction::triggered, routeController, &RouteController::showCustomDepartureMainMenu);
  connect(ui->actionShowApproachCustom, &QAction::triggered, routeController, &RouteController::showCustomApproachMainMenu);

  // Airport search ===================================================================================
  AirportSearch *airportSearch = searchController->getAirportSearch();
  connect(airportSearch, &SearchBaseTable::showRect, mapWidget, &MapPaintWidget::showRect);
  connect(airportSearch, &SearchBaseTable::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(airportSearch, &SearchBaseTable::changeSearchMark, mapWidget, &MapWidget::changeSearchMark);
  connect(airportSearch, &SearchBaseTable::showInformation, infoController, &InfoController::showInformation);
  connect(airportSearch, &SearchBaseTable::showProcedures, searchController->getProcedureSearch(), &ProcedureSearch::showProcedures);
  connect(airportSearch, &SearchBaseTable::showCustomApproach, routeController, &RouteController::showCustomApproach);
  connect(airportSearch, &SearchBaseTable::showCustomDeparture, routeController, &RouteController::showCustomDeparture);
  connect(airportSearch, &SearchBaseTable::routeSetDeparture, routeController, &RouteController::routeSetDeparture);
  connect(airportSearch, &SearchBaseTable::routeSetDestination, routeController, &RouteController::routeSetDestination);
  connect(airportSearch, &SearchBaseTable::routeAddAlternate, routeController, &RouteController::routeAddAlternate);
  connect(airportSearch, &SearchBaseTable::routeAdd, routeController, &RouteController::routeAdd);
  connect(airportSearch, &SearchBaseTable::routeDirectTo, routeController, &RouteController::routeDirectTo);
  connect(airportSearch, &SearchBaseTable::selectionChanged, searchController, &SearchController::searchSelectionChanged);
  connect(airportSearch, &SearchBaseTable::addAirportMsa, mapWidget, &MapWidget::addMsaMarker);
  connect(airportSearch, &SearchBaseTable::addUserpointFromMap, userdataController, &UserdataController::addUserpointFromMap);
  connect(airportSearch, &SearchBaseTable::addRangeMark, mapWidget, &MapWidget::addRangeMark);
  connect(airportSearch, &SearchBaseTable::addPatternMark, mapWidget, &MapWidget::addPatternMarker);
  connect(airportSearch, &SearchBaseTable::addHold, mapWidget, &MapWidget::addHoldingMarker);
  connect(airportSearch, &SearchBaseTable::addNavRangeMark, mapWidget, &MapWidget::addNavRangeMark);

  // Nav search ===================================================================================
  NavSearch *navSearch = searchController->getNavSearch();
  connect(navSearch, &SearchBaseTable::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(navSearch, &SearchBaseTable::changeSearchMark, mapWidget, &MapWidget::changeSearchMark);
  connect(navSearch, &SearchBaseTable::showInformation, infoController, &InfoController::showInformation);
  connect(navSearch, &SearchBaseTable::selectionChanged, searchController, &SearchController::searchSelectionChanged);
  connect(navSearch, &SearchBaseTable::routeAdd, routeController, &RouteController::routeAdd);
  connect(navSearch, &SearchBaseTable::addAirportMsa, mapWidget, &MapWidget::addMsaMarker);
  connect(navSearch, &SearchBaseTable::addRangeMark, mapWidget, &MapWidget::addRangeMark);
  connect(navSearch, &SearchBaseTable::addPatternMark, mapWidget, &MapWidget::addPatternMarker);
  connect(navSearch, &SearchBaseTable::addHold, mapWidget, &MapWidget::addHoldingMarker);
  connect(navSearch, &SearchBaseTable::addNavRangeMark, mapWidget, &MapWidget::addNavRangeMark);

  // Userdata search ===================================================================================
  UserdataSearch *userSearch = searchController->getUserdataSearch();
  connect(userSearch, &SearchBaseTable::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(userSearch, &SearchBaseTable::changeSearchMark, mapWidget, &MapWidget::changeSearchMark);
  connect(userSearch, &SearchBaseTable::showInformation, infoController, &InfoController::showInformation);
  connect(userSearch, &SearchBaseTable::selectionChanged, searchController, &SearchController::searchSelectionChanged);
  connect(userSearch, &SearchBaseTable::routeAdd, routeController, &RouteController::routeAdd);
  connect(userSearch, &SearchBaseTable::addRangeMark, mapWidget, &MapWidget::addRangeMark);
  connect(userSearch, &SearchBaseTable::addPatternMark, mapWidget, &MapWidget::addPatternMarker);
  connect(userSearch, &SearchBaseTable::addHold, mapWidget, &MapWidget::addHoldingMarker);
  connect(userSearch, &SearchBaseTable::addNavRangeMark, mapWidget, &MapWidget::addNavRangeMark);

  // Logbook search ===================================================================================
  LogdataSearch *logSearch = searchController->getLogdataSearch();
  connect(logSearch, &SearchBaseTable::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(logSearch, &SearchBaseTable::showRect, mapWidget, &MapPaintWidget::showRect);
  connect(logSearch, &SearchBaseTable::showInformation, infoController, &InfoController::showInformation);
  connect(logSearch, &SearchBaseTable::selectionChanged, searchController, &SearchController::searchSelectionChanged);
  connect(logSearch, &SearchBaseTable::showCustomApproach, routeController, &RouteController::showCustomApproach);
  connect(logSearch, &SearchBaseTable::showCustomDeparture, routeController, &RouteController::showCustomDeparture);
  connect(logSearch, &SearchBaseTable::routeAddAlternate, routeController, &RouteController::routeAddAlternate);
  connect(logSearch, &SearchBaseTable::addRangeMark, mapWidget, &MapWidget::addRangeMark);
  connect(logSearch, &SearchBaseTable::addPatternMark, mapWidget, &MapWidget::addPatternMarker);
  connect(logSearch, &SearchBaseTable::addHold, mapWidget, &MapWidget::addHoldingMarker);
  connect(logSearch, &SearchBaseTable::addNavRangeMark, mapWidget, &MapWidget::addNavRangeMark);

  // User data ===================================================================================
  // Import ================
  connect(ui->actionUserdataImportCsv, &QAction::triggered, userdataController, &UserdataController::importCsv);
  connect(ui->actionUserdataImportGarminGTN, &QAction::triggered, userdataController, &UserdataController::importGarmin);
  connect(ui->actionUserdataImportUserfixDat, &QAction::triggered, userdataController, &UserdataController::importXplaneUserFixDat);

  // Export ================
  connect(ui->actionUserdataExportCsv, &QAction::triggered, userdataController, &UserdataController::exportCsv);
  connect(ui->actionUserdataExportGarminGTN, &QAction::triggered, userdataController, &UserdataController::exportGarmin);
  connect(ui->actionUserdataExportUserfixDat, &QAction::triggered, userdataController, &UserdataController::exportXplaneUserFixDat);
  connect(ui->actionUserdataExportXmlBgl, &QAction::triggered, userdataController, &UserdataController::exportBglXml);

  connect(userdataController, &UserdataController::userdataChanged, infoController, &InfoController::updateAllInformationDataChanged);
  connect(userdataController, &UserdataController::userdataChanged, this, &MainWindow::updateMapObjectsShownMap);
  connect(userdataController, &UserdataController::refreshUserdataSearch, userSearch, &UserdataSearch::refreshData);
  connect(userdataController, &UserdataController::showUserpointSearch, this, &MainWindow::showUserpointSearch);

  // Map marks, holds, etc.  ===================================================================================
  MapMarkHandler *mapMarkHandler = NavApp::getMapMarkHandler();
  connect(mapMarkHandler, &MapMarkHandler::updateMarkTypes, this, &MainWindow::updateMapObjectsShownMap);

  // Airports  ===================================================================================
  MapAirportHandler *mapAirportHandler = NavApp::getMapAirportHandler();
  connect(mapAirportHandler, &MapAirportHandler::updateAirportTypes, this, &MainWindow::updateMapObjectsShownMap);

  // Logbook ===================================================================================
  LogdataController *logdataController = NavApp::getLogdataController();
  connect(logdataController, &LogdataController::refreshLogSearch, logSearch, &LogdataSearch::refreshData);
  connect(logdataController, &LogdataController::logDataChanged, mapWidget, &MapWidget::updateLogEntryScreenGeometry);
  connect(logdataController, &LogdataController::logDataChanged, this, &MainWindow::updateMapObjectsShownMap);
  connect(logdataController, &LogdataController::logDataChanged, infoController, &InfoController::updateAllInformationDataChanged);

  connect(mapWidget, &MapWidget::aircraftHasPassedTakeoffPoint, logdataController, &LogdataController::aircraftHasPassedTakeoffPoint);
  connect(mapWidget, &MapWidget::aircraftTakeoff, logdataController, &LogdataController::aircraftTakeoff);
  connect(mapWidget, &MapWidget::aircraftLanding, logdataController, &LogdataController::aircraftLanding);

  connect(logdataController, &LogdataController::showInSearch, searchController, &SearchController::showInSearch);

  connect(ui->actionLogdataShowStatistics, &QAction::triggered, logdataController, &LogdataController::statisticsLogbookShow);
  connect(ui->actionLogdataImportCsv, &QAction::triggered, logdataController, &LogdataController::importCsv);
  connect(ui->actionLogdataExportCsv, &QAction::triggered, logdataController, &LogdataController::exportCsv);
  connect(ui->actionLogdataImportXplane, &QAction::triggered, logdataController, &LogdataController::importXplane);

  connect(searchController->getLogdataSearch(), &SearchBaseTable::loadRouteFile,
          std::bind(&MainWindow::routeOpenFile, this, std::placeholders::_1 /* filepath */, false /* forceLoading */));

  connect(searchController->getLogdataSearch(), &SearchBaseTable::loadPerfFile,
          std::bind(&AircraftPerfController::loadFile, perfController, std::placeholders::_1 /* filepath */, false /* forceLoading */));

  // Online search ===================================================================================
  OnlineClientSearch *clientSearch = searchController->getOnlineClientSearch();
  OnlineCenterSearch *centerSearch = searchController->getOnlineCenterSearch();
  OnlineServerSearch *serverSearch = searchController->getOnlineServerSearch();
  OnlinedataController *onlinedataController = NavApp::getOnlinedataController();

  // Online client search ===================================================================================
  connect(clientSearch, &SearchBaseTable::showRect, mapWidget, &MapPaintWidget::showRect);
  connect(clientSearch, &SearchBaseTable::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(clientSearch, &SearchBaseTable::changeSearchMark, mapWidget, &MapWidget::changeSearchMark);
  connect(clientSearch, &SearchBaseTable::showInformation, infoController, &InfoController::showInformation);
  connect(clientSearch, &SearchBaseTable::selectionChanged, searchController, &SearchController::searchSelectionChanged);

  // Online center search ===================================================================================
  connect(centerSearch, &SearchBaseTable::showRect, mapWidget, &MapPaintWidget::showRect);
  connect(centerSearch, &SearchBaseTable::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(centerSearch, &SearchBaseTable::changeSearchMark, mapWidget, &MapWidget::changeSearchMark);
  connect(centerSearch, &SearchBaseTable::showInformation, infoController, &InfoController::showInformation);
  connect(centerSearch, &SearchBaseTable::selectionChanged, searchController, &SearchController::searchSelectionChanged);

  // Remove/add buttons and tabs
  connect(onlinedataController, &OnlinedataController::onlineNetworkChanged,
          this, &MainWindow::updateOnlineActionStates);

  // Update search
  connect(onlinedataController, &OnlinedataController::onlineClientAndAtcUpdated, clientSearch, &OnlineClientSearch::refreshData);
  connect(onlinedataController, &OnlinedataController::onlineClientAndAtcUpdated, centerSearch, &OnlineCenterSearch::refreshData);
  connect(onlinedataController, &OnlinedataController::onlineServersUpdated, serverSearch, &OnlineServerSearch::refreshData);

  // Clear cache and update map widget
  connect(onlinedataController, &OnlinedataController::onlineClientAndAtcUpdated,
          NavApp::getAirspaceController(), &AirspaceController::onlineClientAndAtcUpdated);
  connect(onlinedataController, &OnlinedataController::onlineClientAndAtcUpdated, mapWidget, &MapPaintWidget::onlineClientAndAtcUpdated);
  connect(onlinedataController, &OnlinedataController::onlineNetworkChanged, mapWidget, &MapPaintWidget::onlineNetworkChanged);

  // Update info
  connect(onlinedataController, &OnlinedataController::onlineClientAndAtcUpdated, infoController,
          &InfoController::onlineClientAndAtcUpdated);
  connect(onlinedataController, &OnlinedataController::onlineNetworkChanged, infoController, &InfoController::onlineNetworkChanged);

  connect(onlinedataController, &OnlinedataController::onlineNetworkChanged,
          NavApp::getAirspaceController(), &AirspaceController::updateButtonsAndActions);
  connect(onlinedataController, &OnlinedataController::onlineClientAndAtcUpdated,
          NavApp::getAirspaceController(), &AirspaceController::updateButtonsAndActions);

  // Approach controller ===================================================================
  ProcedureSearch *procedureSearch = searchController->getProcedureSearch();
  connect(procedureSearch, &ProcedureSearch::procedureSelected, this, &MainWindow::procedureSelected);
  connect(procedureSearch, &ProcedureSearch::proceduresSelected, this, &MainWindow::proceduresSelected);
  connect(procedureSearch, &ProcedureSearch::procedureLegSelected, this, &MainWindow::procedureLegSelected);
  connect(procedureSearch, &ProcedureSearch::showRect, mapWidget, &MapPaintWidget::showRect);
  connect(procedureSearch, &ProcedureSearch::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(procedureSearch, &ProcedureSearch::routeInsertProcedure, routeController, &RouteController::routeAddProcedure);
  connect(procedureSearch, &ProcedureSearch::showInformation, infoController, &InfoController::showInformation);

  connect(ui->actionResetLayout, &QAction::triggered, this, &MainWindow::resetWindowLayout);
  connect(ui->actionResetTabs, &QAction::triggered, this, &MainWindow::resetTabLayout);
  connect(ui->actionResetAllSettings, &QAction::triggered, this, &MainWindow::resetAllSettings);

  connect(ui->actionCreateIssueReport, &QAction::triggered, this, &MainWindow::createIssueReport);

  connect(infoController, &InfoController::showPos, mapWidget, &MapPaintWidget::showPos);
  connect(infoController, &InfoController::showRect, mapWidget, &MapPaintWidget::showRect);
  connect(infoController, &InfoController::showProcedures, searchController->getProcedureSearch(), &ProcedureSearch::showProcedures);
  connect(infoController, &InfoController::updateHighlightActionStates, this, &MainWindow::updateHighlightActionStates);

  // Use this event to show scenery library dialog on first start after main windows is shown
  connect(this, &MainWindow::windowShown, this, &MainWindow::mainWindowShown, Qt::QueuedConnection);

  connect(ui->actionShowStatusbar, &QAction::toggled, ui->statusBar, &QStatusBar::setVisible);

  // Scenery library menu ============================================================
  DatabaseManager *databaseManager = NavApp::getDatabaseManager();
  connect(optionsDialog, &OptionsDialog::showQrCodeClicked, this, &MainWindow::openWebserverQrCodeOptions);
  connect(optionsDialog, &OptionsDialog::loadSceneryLibrary, databaseManager, &DatabaseManager::loadScenery, Qt::QueuedConnection);
  connect(ui->actionLoadAirspaces, &QAction::triggered, NavApp::getAirspaceController(), &AirspaceController::loadAirspaces);
  connect(ui->actionReloadScenery, &QAction::triggered, databaseManager, &DatabaseManager::loadScenery);
  connect(ui->actionValidateSceneryLibrarySettings, &QAction::triggered, databaseManager, &DatabaseManager::checkSceneryOptionsManual);
  connect(ui->actionDatabaseFiles, &QAction::triggered, this, &MainWindow::showDatabaseFiles);
  connect(ui->actionShowMapCache, &QAction::triggered, this, &MainWindow::showShowMapCache);
  connect(ui->actionShowMapInstallation, &QAction::triggered, this, &MainWindow::showMapInstallation);
  connect(ui->actionShowGlobeInstallation, &QAction::triggered, this, &MainWindow::showGlobeInstallation);

  connect(ui->actionOptions, &QAction::triggered, this, &MainWindow::openOptionsDialog);
  connect(ui->actionResetMessages, &QAction::triggered, this, &MainWindow::resetMessages);
  connect(ui->actionCreateDirStructure, &QAction::triggered, this, &MainWindow::runDirToolManual);
  connect(ui->actionInstallXpconnect, &QAction::triggered, this, &MainWindow::installXpconnect);
  connect(ui->actionSaveAllNow, &QAction::triggered, this, &MainWindow::saveStateNow);

  // Windows menu ============================================================
  connect(ui->actionShowFloatingWindows, &QAction::triggered, this, &MainWindow::raiseFloatingWindows);
  connect(ui->actionWindowStayOnTop, &QAction::toggled, this, &MainWindow::stayOnTop);
  connect(ui->actionShowAllowDocking, &QAction::toggled, this, &MainWindow::allowDockingWindows);
  // connect(ui->actionDockWindowsNormalFrame, &QAction::toggled, this, &MainWindow::windowFrameDocking);
  connect(ui->actionShowAllowMoving, &QAction::toggled, this, &MainWindow::allowMovingWindows);
  connect(ui->actionShowWindowTitleBar, &QAction::toggled, this, &MainWindow::hideTitleBar);
  connect(ui->actionShowFullscreenMap, &QAction::toggled, this, &MainWindow::fullScreenMapToggle);

  // File menu ============================================================
  connect(ui->actionExit, &QAction::triggered, this, &MainWindow::close);

  // Flight plan file actions ============================================================
  connect(ui->actionRouteResetAll, &QAction::triggered, mapMarkHandler, &MapMarkHandler::routeResetAll);

  connect(ui->actionRouteCenter, &QAction::triggered, this, &MainWindow::routeCenter);
  connect(ui->actionRouteNew, &QAction::triggered, this, &MainWindow::routeNew);
  connect(ui->actionRouteNewFromString, &QAction::triggered, this, &MainWindow::routeFromStringCurrent);
  connect(ui->actionRouteOpen, &QAction::triggered, this, &MainWindow::openAnyFile);
  connect(ui->actionRouteAppend, &QAction::triggered, this, &MainWindow::routeAppend);
  connect(ui->actionRouteTableAppend, &QAction::triggered, this, &MainWindow::routeAppend);
  connect(ui->actionRouteSaveSelection, &QAction::triggered, this, &MainWindow::routeSaveSelection);
  connect(ui->actionRouteSave, &QAction::triggered, this, &MainWindow::routeSaveLnm);
  connect(ui->actionRouteSaveAs, &QAction::triggered, this, &MainWindow::routeSaveAsLnm);

  // Flight plan export actions =====================================================================
  connect(ui->actionRouteSaveAsPln, &QAction::triggered, this, [this]() {routeExport->routeExportPlnMan();});
  connect(ui->actionRouteSaveAsPlnMsfs, &QAction::triggered, this, [this]() {routeExport->routeExportPlnMsfsMan();});
  connect(ui->actionRouteSaveAsPlnMsfs24, &QAction::triggered, this, [this]() {routeExport->routeExportPlnMsfs24Man();});
  connect(ui->actionRouteSaveAsFms11, &QAction::triggered, this, [this]() {routeExport->routeExportFms11Man();});
  connect(ui->actionRouteSaveAsFlightGear, &QAction::triggered, this, [this]() {routeExport->routeExportFlightgearMan();});
  connect(ui->actionRouteSaveAll, &QAction::triggered, this, [this]() {routeExport->routeMultiExport();});
  connect(ui->actionRouteSaveAllOptions, &QAction::triggered, this, [this]() {routeExport->routeMultiExportOptions();});

  // Other exports
  connect(ui->actionRouteSaveAsHtml, &QAction::triggered, this, [this]() {routeExport->routeExportHtmlMan();});
  connect(ui->actionRouteSaveAsCsv, &QAction::triggered, this, [this]() {routeExport->routeExportCsvMan();});

  // Online export options
  connect(ui->actionRouteSaveAsVfp, &QAction::triggered, this, [this]() {routeExport->routeExportVfpMan();});
  connect(ui->actionRouteSaveAsIvap, &QAction::triggered, this, [this]() {routeExport->routeExportIvapMan();});
  connect(ui->actionRouteSaveAsXIvap, &QAction::triggered, this, [this]() {routeExport->routeExportXIvapMan();});

  // GPX export and import options
  connect(ui->actionSaveAircraftTrailToGPX, &QAction::triggered, this, [this]() {routeExport->routeExportGpxMan();});
  connect(ui->actionLoadAircraftTrailFromGPX, &QAction::triggered, this, &MainWindow::trailLoadGpx);
  connect(ui->actionAppendAircraftTrailFromGPX, &QAction::triggered, this, &MainWindow::trailAppendGpx);

  // Markers save and load options
  connect(ui->actionMapLoadMarkers, &QAction::triggered, this, &MainWindow::loadMarkers);
  connect(ui->actionMapAppendMarkers, &QAction::triggered, this, &MainWindow::appendMarkers);
  connect(ui->actionMapSaveMarkers, &QAction::triggered, this, &MainWindow::saveMarkers);
  connect(markerFileHistory, &FileHistoryHandler::fileSelected, this, &MainWindow::loadMarkersRecent);

  connect(ui->actionRouteShowSkyVector, &QAction::triggered, this, &MainWindow::openInSkyVector);

  connect(routeFileHistory, &FileHistoryHandler::fileSelected, this, &MainWindow::routeOpenRecent);

  connect(ui->actionPrintMap, &QAction::triggered, printSupport, &PrintSupport::printMap);
  connect(ui->actionPrintFlightplan, &QAction::triggered, printSupport, &PrintSupport::printFlightplan);
  connect(ui->actionSaveMapAsImage, &QAction::triggered, this, &MainWindow::mapSaveImage);
  connect(ui->actionSaveMapAsImageAviTab, &QAction::triggered, this, &MainWindow::mapSaveImageAviTab);
  connect(ui->actionMapCopyClipboard, &QAction::triggered, this, &MainWindow::mapCopyToClipboard);

  // KML actions
  connect(ui->actionLoadKml, &QAction::triggered, this, &MainWindow::kmlOpen);
  connect(ui->actionClearKml, &QAction::triggered, this, &MainWindow::kmlClear);
  connect(kmlFileHistory, &FileHistoryHandler::fileSelected, this, &MainWindow::kmlOpenRecent);

  // Flight plan calculation ========================================================================
  connect(ui->actionRouteCalcDirect, &QAction::triggered, routeController, &RouteController::calculateDirect);
  connect(ui->actionRouteCalc, &QAction::triggered, routeController, &RouteController::calculateRouteWindowShow);
  connect(ui->actionRouteRandom, &QAction::triggered, this, &MainWindow::calculateRouteRandom);
  connect(ui->actionRouteReverse, &QAction::triggered, routeController, &RouteController::reverseRoute);
  connect(ui->actionRouteCopyString, &QAction::triggered, routeController, &RouteController::routeStringToClipboard);
  connect(ui->actionRouteAdjustAltitude, &QAction::triggered, routeController, &RouteController::adjustFlightplanAltitude);

  // Help menu ========================================================================
  connect(ui->actionHelpUserManualContents, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineMainUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpUserManualStart, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineStartUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpUserManualTutorials, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineTutorialsUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpUserManualMainMenu, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineMainMenuUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpUserManualShortcuts, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineShortcutsUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpUserManualMapDisplay, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineMapDisplayUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpUserManualAircraftPerf, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineAircraftPerfUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpUserManualFlightPlanning, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineFlightPlanningUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpUserManualUserInterface, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineUserInterfaceUrl, lnm::helpLanguageOnline());
  });

  // Legend ===============================================
  connect(ui->actionHelpUserManualLegend, &QAction::triggered, this, [this](bool) -> void {
    helpHandler->openHelpUrlWeb(lnm::helpOnlineLegendUrl, lnm::helpLanguageOnline());
  });

  connect(ui->actionHelpDownloads, &QAction::triggered, this, &MainWindow::showOnlineDownloads);
  connect(ui->actionHelpChangelog, &QAction::triggered, this, &MainWindow::showChangelogOnline);
  connect(ui->actionHelpAbout, &QAction::triggered, helpHandler, &atools::gui::HelpHandler::about);
  connect(ui->actionHelpAboutQt, &QAction::triggered, helpHandler, &atools::gui::HelpHandler::aboutQt);
  connect(ui->actionHelpCheckUpdates, &QAction::triggered, this, &MainWindow::checkForUpdates);
  connect(ui->actionHelpDonate, &QAction::triggered, this, &MainWindow::showDonationPage);
  connect(ui->actionHelpUserManualDownload, &QAction::triggered, this, &MainWindow::showManualDownloadPage);
  connect(ui->actionHelpFaq, &QAction::triggered, this, &MainWindow::showFaqPage);
  connect(ui->actionHelpOpenLogFile, &QAction::triggered, this, &MainWindow::openLogFile);
  connect(ui->actionHelpOpenConfigFile, &QAction::triggered, this, &MainWindow::openConfigFile);

  connect(infoController, &InfoController::showInSearch, searchController, &SearchController::showInSearch);

  // Map widget related connections
  connect(mapWidget, &MapWidget::showInSearch, searchController, &SearchController::showInSearch);
  // Connect the map widget to the position label.
  connect(mapWidget, &MapPaintWidget::updateActionStates, this, &MainWindow::updateActionStates);
  connect(mapWidget, &MapWidget::showInformation, infoController, &InfoController::showInformation);
  connect(mapWidget, &MapWidget::showProcedures, searchController->getProcedureSearch(), &ProcedureSearch::showProcedures);
  connect(mapWidget, &MapWidget::showCustomApproach, routeController, &RouteController::showCustomApproach);
  connect(mapWidget, &MapWidget::showCustomDeparture, routeController, &RouteController::showCustomDeparture);
  connect(mapWidget, &MapWidget::routeDelete, routeController, &RouteController::routeDelete);
  connect(mapWidget, &MapPaintWidget::shownMapFeaturesChanged, routeController, &RouteController::shownMapFeaturesChanged);
  connect(mapWidget, &MapWidget::showInRoute, this, &MainWindow::actionShortcutFlightplanTriggered);
  connect(mapWidget, &MapWidget::showInRoute, routeController, &RouteController::showInRoute);
  connect(mapWidget, &MapWidget::addUserpointFromMap, userdataController, &UserdataController::addUserpointFromMap);
  connect(mapWidget, &MapWidget::editUserpointFromMap, userdataController, &UserdataController::editUserpointFromMap);
  connect(mapWidget, &MapWidget::deleteUserpointFromMap, userdataController, &UserdataController::deleteUserpointFromMap);
  connect(mapWidget, &MapWidget::moveUserpointFromMap, userdataController, &UserdataController::moveUserpointFromMap);

  connect(mapWidget, &MapWidget::editLogEntryFromMap, logdataController, &LogdataController::editLogEntryFromMap);
  connect(mapWidget, &MapWidget::deleteLogbookEntryFromMap, logdataController, &LogdataController::deleteLogEntryFromMap);

  connect(mapWidget, &MapWidget::exitFullScreenPressed, this, &MainWindow::exitFullScreenPressed);
  connect(mapWidget, &MapWidget::routeInsertProcedure, routeController, &RouteController::routeAddProcedure);
  connect(mapWidget, &MapWidget::editUserWaypointName, routeController, &RouteController::editUserWaypointName);
  connect(ui->actionMapDragAndDropEditMode, &QAction::toggled, mapWidget, &MapWidget::mapDragAndDropEditModeToggled);

  // Map needs to restore title bar state when floating
  connect(ui->dockWidgetMap, &QDockWidget::topLevelChanged, this, &MainWindow::mapDockTopLevelChanged);
  connect(ui->dockWidgetMap, &QDockWidget::visibilityChanged, this, &MainWindow::mapDockVisibilityChanged);

  // Window menu ======================================
  connect(layoutFileHistory, &FileHistoryHandler::fileSelected, this, &MainWindow::layoutOpenRecent);
  connect(ui->actionWindowLayoutOpen, &QAction::triggered, this, &MainWindow::layoutOpen);
  connect(ui->actionWindowLayoutSaveAs, &QAction::triggered, this, &MainWindow::layoutSaveAs);

  // Map object/feature display
  connect(ui->actionMapShowMinimumAltitude, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowAirportWeather, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowCities, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowGrid, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowVor, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowNdb, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowWp, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowHolding, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowAirportMsa, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowVictorAirways, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowJetAirways, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowTracks, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowRoute, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowTocTod, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowAlternate, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);

  connect(ui->actionMapShowIls, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowGls, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowIls, &QAction::toggled, profileWidget, &ProfileWidget::showIlsChanged);
  connect(ui->actionMapShowGls, &QAction::toggled, profileWidget, &ProfileWidget::showIlsChanged);

  // MARK_RANGE  MARK_DISTANCE MARK_HOLDING  MARK_PATTERNS MARK_MSA
  connect(ui->actionMapHideAllMarkers, &QAction::triggered, mapMarkHandler, &MapMarkHandler::clearAllMarkers);
  connect(ui->actionMapHideAllRangeRings, &QAction::triggered, mapMarkHandler, &MapMarkHandler::clearRangeRings);
  connect(ui->actionMapHideAllDistanceMarkers, &QAction::triggered, mapMarkHandler, &MapMarkHandler::clearDistanceMarkers);
  connect(ui->actionMapHideAllHoldings, &QAction::triggered, mapMarkHandler, &MapMarkHandler::clearHoldings);
  connect(ui->actionMapHideAllPatterns, &QAction::triggered, mapMarkHandler, &MapMarkHandler::clearPatterns);
  connect(ui->actionMapHideAllMsa, &QAction::triggered, mapMarkHandler, &MapMarkHandler::clearMsa);

  // Logbook view options ============================================
  connect(ui->actionSearchLogdataShowDirect, &QAction::toggled, logdataController, &LogdataController::displayOptionsChanged);
  connect(ui->actionSearchLogdataShowRoute, &QAction::toggled, logdataController, &LogdataController::displayOptionsChanged);
  connect(ui->actionSearchLogdataShowTrack, &QAction::toggled, logdataController, &LogdataController::displayOptionsChanged);

  connect(ui->actionSearchLogdataShowDirect, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionSearchLogdataShowRoute, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionSearchLogdataShowTrack, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);

  connect(ui->actionMapShowAirportWeather, &QAction::toggled, infoController, &InfoController::updateAirportWeather);

  // Clear selection and highlights
  connect(ui->actionMapClearAllHighlights, &QAction::triggered, routeController, &RouteController::clearTableSelection);
  connect(ui->actionMapClearAllHighlights, &QAction::triggered, searchController, &SearchController::clearSelection);
  connect(ui->actionMapClearAllHighlights, &QAction::triggered, mapWidget, &MapPaintWidget::clearSearchHighlights);
  connect(ui->actionMapClearAllHighlights, &QAction::triggered, mapWidget, &MapPaintWidget::clearRouteHighlights);
  connect(ui->actionMapClearAllHighlights, &QAction::triggered, mapWidget, &MapPaintWidget::clearAirspaceHighlights);
  connect(ui->actionMapClearAllHighlights, &QAction::triggered, mapWidget, &MapPaintWidget::clearAirwayHighlights);
  connect(ui->actionMapClearAllHighlights, &QAction::triggered, this, &MainWindow::updateHighlightActionStates);
  connect(ui->actionMapClearAllHighlights, &QAction::triggered, infoController, &InfoController::updateAllInformation);

  connect(ui->actionInfoApproachShowMissedAppr, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);

  connect(ui->actionMapShowCompassRose, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowCompassRoseAttach, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowEndurance, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowSelectedAltRange, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowTurnPath, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionShowDirectToRunway, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowAircraft, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowAircraftAi, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowAircraftOnline, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowAircraftAiBoat, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowAircraftTrack, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);

  connect(ui->actionShowHomeViewMarker, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionShowDistanceSearchCenterMarker, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);

  connect(ui->actionShowAirspaces, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapResetSettings, &QAction::triggered, this, &MainWindow::resetMapObjectsShown);

  // Airspace sources ======
  AirspaceController *airspaceController = NavApp::getAirspaceController();
  connect(airspaceController, &AirspaceController::updateAirspaceSources, this, &MainWindow::updateMapObjectsShownMap);
  connect(airspaceController, &AirspaceController::updateAirspaceSources, this, &MainWindow::updateAirspaceSources);

  // Other airspace signals ======
  connect(airspaceController, &AirspaceController::updateAirspaceTypes, this, &MainWindow::updateAirspaceTypes);
  connect(airspaceController, &AirspaceController::userAirspacesUpdated,
          NavApp::getOnlinedataController(), &OnlinedataController::userAirspacesUpdated);

  connect(airspaceController, &AirspaceController::preDatabaseLoadAirspaces, this, &MainWindow::preDatabaseLoadAirspaces);
  connect(airspaceController, &AirspaceController::postDatabaseLoadAirspaces, this, &MainWindow::postDatabaseLoadAirspaces);

  connect(ui->actionMapShowAircraft, &QAction::toggled, profileWidget, &ProfileWidget::updateProfileShowFeatures);
  connect(ui->actionMapShowAircraftTrack, &QAction::toggled, profileWidget, &ProfileWidget::updateProfileShowFeatures);

  // Airway/tracks =======================================================
  TrackController *trackController = NavApp::getTrackController();
  connect(trackController, &TrackController::postTrackLoad, routeController, &RouteController::clearAirwayNetworkCache);
  connect(trackController, &TrackController::postTrackLoad, infoController, &InfoController::tracksChanged);
  connect(trackController, &TrackController::postTrackLoad, this, &MainWindow::postTrackLoad);
  connect(trackController, &TrackController::postTrackLoad, routeController, &RouteController::tracksChanged);

  connect(ui->actionRouteDownloadTracks, &QAction::toggled, trackController, &TrackController::downloadToggled);
  connect(ui->actionRouteDownloadTracksNow, &QAction::triggered, trackController, &TrackController::startDownload);
  connect(ui->actionRouteDeleteTracks, &QAction::triggered, trackController, &TrackController::deleteTracks);

  // Weather source =======================================================
  // Sets weatherSource in MapPaintLayer
  connect(ui->actionMapShowWeatherDisabled, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowWeatherSimulator, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowWeatherActiveSky, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowWeatherNoaa, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowWeatherVatsim, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);
  connect(ui->actionMapShowWeatherIvao, &QAction::toggled, this, &MainWindow::updateMapObjectsShown);

  // Update airport index in weather for changed simulator database and probably reload weather files
  // WeatherReport will signal all other instances using weatherUpdated()
  connect(ui->actionMapShowWeatherDisabled, &QAction::toggled, weatherReporter, &WeatherReporter::updateAirportWeather);
  connect(ui->actionMapShowWeatherSimulator, &QAction::toggled, weatherReporter, &WeatherReporter::updateAirportWeather);
  connect(ui->actionMapShowWeatherActiveSky, &QAction::toggled, weatherReporter, &WeatherReporter::updateAirportWeather);
  connect(ui->actionMapShowWeatherNoaa, &QAction::toggled, weatherReporter, &WeatherReporter::updateAirportWeather);
  connect(ui->actionMapShowWeatherVatsim, &QAction::toggled, weatherReporter, &WeatherReporter::updateAirportWeather);
  connect(ui->actionMapShowWeatherIvao, &QAction::toggled, weatherReporter, &WeatherReporter::updateAirportWeather);

  // Sun shading =======================================================
  connect(ui->actionMapShowSunShading, &QAction::toggled, this, &MainWindow::updateMapObjectsShownMap);
  connect(ui->actionMapShowSunShadingSimulatorTime, &QAction::triggered, this, &MainWindow::sunShadingTimeChanged);
  connect(ui->actionMapShowSunShadingRealTime, &QAction::triggered, this, &MainWindow::sunShadingTimeChanged);
  connect(ui->actionMapShowSunShadingUserTime, &QAction::triggered, this, &MainWindow::sunShadingTimeChanged);
  connect(ui->actionMapShowSunShadingSetTime, &QAction::triggered, this, &MainWindow::sunShadingTimeSet);

  // Update information after updateMapObjectsShownr updated the flags ============================
  connect(ui->actionMapShowAircraft, &QAction::toggled, infoController, &InfoController::updateAllInformation);
  connect(ui->actionMapShowAircraftAi, &QAction::toggled, infoController, &InfoController::updateAllInformation);
  connect(ui->actionMapShowAircraftOnline, &QAction::toggled, infoController, &InfoController::updateAllInformation);
  connect(ui->actionMapShowAircraftAiBoat, &QAction::toggled, infoController, &InfoController::updateAllInformation);

  // Order is important here. First let the mapwidget delete the track then notify the profile
  connect(ui->actionMapDeleteAircraftTrack, &QAction::triggered,
          this, [this]() {
    deleteAircraftTrail(false /* quiet */);
  });
  connect(ui->actionMapGotoAircraftTrackPos, &QAction::triggered, mapWidget, &MapWidget::showLastTrackPos);

  connect(ui->actionMapShowMark, &QAction::triggered, mapWidget, &MapWidget::showSearchMark);
  connect(ui->actionMapShowHome, &QAction::triggered, mapWidget, &MapWidget::showHome);
  connect(ui->actionMapJumpCoordinates, &QAction::triggered, mapWidget, &MapWidget::jumpToCoordinatesCenter);
  connect(ui->actionMapCopyCoordinates, &QAction::triggered, mapWidget, &MapWidget::copyCoordinatesCursor); // Triggered by Ctrl+C on map
  connect(ui->actionMapAircraftCenter, &QAction::toggled, mapWidget, &MapPaintWidget::showAircraft);
  connect(ui->actionMapAircraftCenterNow, &QAction::triggered, mapWidget, &MapPaintWidget::showAircraftNow);
  connect(ui->actionMapShowGridConfig, &QAction::triggered, mapWidget, &MapWidget::showCoordinateGridOverlayConfiguration);
  connect(ui->actionMapShowLabelConfig, &QAction::triggered, mapWidget, &MapWidget::showLabelOverlayConfiguration);
  connect(ui->actionMapShowMapOverlayConfig, &QAction::triggered, mapWidget, &MapWidget::showOverviewMapOverlayConfiguration);

  // Update jump back
  connect(ui->actionMapAircraftCenter, &QAction::toggled, mapWidget, &MapPaintWidget::jumpBackToAircraftCancel);

  // Map history ===========================================
  connect(ui->actionMapBack, &QAction::triggered, mapWidget, &MapWidget::historyBack);
  connect(ui->actionMapNext, &QAction::triggered, mapWidget, &MapWidget::historyNext);
  connect(mapWidget->getHistory(), &MapPosHistory::historyChanged, this, &MainWindow::updateMapHistoryActions);

  // Map details ===========================================
  MapDetailHandler *mapDetailHandler = NavApp::getMapDetailHandler();
  connect(ui->actionMapDetailsMore, &QAction::triggered, mapDetailHandler, &MapDetailHandler::increaseMapDetail);
  connect(ui->actionMapDetailsLess, &QAction::triggered, mapDetailHandler, &MapDetailHandler::decreaseMapDetail);
  connect(ui->actionMapDetailsTextMore, &QAction::triggered, mapDetailHandler, &MapDetailHandler::increaseMapDetailText);
  connect(ui->actionMapDetailsTextLess, &QAction::triggered, mapDetailHandler, &MapDetailHandler::decreaseMapDetailText);
  connect(ui->actionMapDetailsDefault, &QAction::triggered, mapDetailHandler, &MapDetailHandler::defaultMapDetail);

  connect(mapDetailHandler, &MapDetailHandler::updateDetailLevel, mapWidget, &MapWidget::setMapDetail);
  connect(mapDetailHandler, &MapDetailHandler::updateDetailLevel, this, &MainWindow::updateMapObjectsShown);

  // Route editing ========================================
  connect(routeController, &RouteController::routeSelectionChanged, this, &MainWindow::routeSelectionChanged);
  connect(ui->actionRouteSelectParking, &QAction::triggered, routeController, &RouteController::selectDepartureParking);

  connect(mapWidget, &MapWidget::routeSetDeparture, routeController, &RouteController::routeSetDeparture);
  connect(mapWidget, &MapWidget::routeSetDestination, routeController, &RouteController::routeSetDestination);
  connect(mapWidget, &MapWidget::routeAddAlternate, routeController, &RouteController::routeAddAlternate);
  connect(mapWidget, &MapWidget::convertProcedure, routeController, &RouteController::convertProcedure);
  connect(mapWidget, &MapWidget::routeAdd, routeController, &RouteController::routeAdd);
  connect(mapWidget, &MapWidget::directTo, routeController, &RouteController::routeDirectTo);
  connect(mapWidget, &MapWidget::routeReplace, routeController, &RouteController::routeReplace);

  // Messages about database query result status - use queued to avoid blocking paint
  connect(mapWidget, &MapPaintWidget::resultTruncated, statusBar, &StatusBar::resultTruncated, Qt::QueuedConnection);

  connect(mapWidget, &MapWidget::userAircraftValidChanged, this, &MainWindow::updateActionStates);

  connect(databaseManager, &DatabaseManager::preDatabaseLoad, this, &MainWindow::preDatabaseLoad);
  connect(databaseManager, &DatabaseManager::postDatabaseLoad, this, &MainWindow::postDatabaseLoad);

  connect(ui->actionAboutMarble, &QAction::triggered, marbleAboutDialog, &Marble::MarbleAboutDialog::exec);

  // Connect menu ========================================================================
  ConnectClient *connectClient = NavApp::getConnectClient();
  connect(ui->actionConnectSimulator, &QAction::triggered, connectClient, &ConnectClient::connectToServerDialog);
  connect(ui->actionConnectSimulatorToggle, &QAction::toggled, connectClient, &ConnectClient::connectToggle);

  // Deliver first to route controller to update active leg and distances
  connect(connectClient, &ConnectClient::dataPacketReceived, routeController, &RouteController::simDataChanged);
  connect(connectClient, &ConnectClient::dataPacketReceived, mapWidget, &MapWidget::simDataChanged);
  connect(connectClient, &ConnectClient::dataPacketReceived, profileWidget, &ProfileWidget::simDataChanged);
  connect(connectClient, &ConnectClient::dataPacketReceived, infoController, &InfoController::simDataChanged);
  connect(connectClient, &ConnectClient::dataPacketReceived, perfController, &AircraftPerfController::simDataChanged);

  // Update time for X-Plane historical weather
  connect(connectClient, &ConnectClient::dataPacketReceived, weatherReporter, &WeatherReporter::simDataChanged);
  connect(connectClient, &ConnectClient::connectedToSimulator, weatherReporter, &WeatherReporter::connectedToSimulator);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, weatherReporter, &WeatherReporter::disconnectedFromSimulator);

  // Update time for X-Plane historical wind
  connect(connectClient, &ConnectClient::dataPacketReceived, windReporter, &WindReporter::simDataChanged);
  connect(connectClient, &ConnectClient::connectedToSimulator, windReporter, &WindReporter::connectedToSimulator);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, windReporter, &WindReporter::disconnectedFromSimulator);

  connect(connectClient, &ConnectClient::validAircraftReceived, routeController, &RouteController::validAircraftReceived);
  connect(connectClient, &ConnectClient::validAircraftReceived, this, &MainWindow::checkSceneryLibrary);

  connect(connectClient, &ConnectClient::connectedToSimulator, perfController, &AircraftPerfController::connectedToSimulator);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, perfController, &AircraftPerfController::disconnectedFromSimulator);

  connect(connectClient, &ConnectClient::disconnectedFromSimulator, routeController, &RouteController::disconnectedFromSimulator);

  connect(connectClient, &ConnectClient::connectedToSimulator, this, &MainWindow::sunShadingTimeChanged);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, this, &MainWindow::sunShadingTimeChanged);

  // Map widget needs to clear track first
  connect(connectClient, &ConnectClient::connectedToSimulator, mapWidget, &MapPaintWidget::connectedToSimulator);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, mapWidget, &MapPaintWidget::disconnectedFromSimulator);

  connect(connectClient, &ConnectClient::connectedToSimulator, this, &MainWindow::updateActionStates);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, this, &MainWindow::updateActionStates);

  // Do not show update dialogs while connected
  connect(connectClient, &ConnectClient::connectedToSimulator, NavApp::getUpdateHandler(), &UpdateHandler::disableUpdateCheck);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, NavApp::getUpdateHandler(), &UpdateHandler::enableUpdateCheck);

  connect(connectClient, &ConnectClient::connectedToSimulator, infoController, &InfoController::connectedToSimulator);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, infoController, &InfoController::disconnectedFromSimulator);

  connect(connectClient, &ConnectClient::connectedToSimulator, profileWidget, &ProfileWidget::connectedToSimulator);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, profileWidget, &ProfileWidget::disconnectedFromSimulator);

  connect(connectClient, &ConnectClient::connectedToSimulator, routeController, &RouteController::updateFooterErrorLabel);
  connect(connectClient, &ConnectClient::disconnectedFromSimulator, routeController, &RouteController::updateFooterErrorLabel);

  connect(connectClient, &ConnectClient::aiFetchOptionsChanged, this, &MainWindow::updateActionStates);
  connect(connectClient, &ConnectClient::installXpconnect, this, &MainWindow::installXpconnect);

  // Weather update ===================================================
  connect(weatherReporter, &WeatherReporter::weatherUpdated, mapWidget, &MapWidget::updateTooltip);
  connect(weatherReporter, &WeatherReporter::weatherUpdated, infoController, &InfoController::updateAirportWeather);
  connect(weatherReporter, &WeatherReporter::weatherUpdated, mapWidget, &MapPaintWidget::weatherUpdated);
  connect(weatherReporter, &WeatherReporter::weatherUpdated, procedureSearch, &ProcedureSearch::weatherUpdated);
  connect(weatherReporter, &WeatherReporter::weatherUpdated, routeController, &RouteController::weatherUpdated);

  connect(connectClient, &ConnectClient::weatherUpdated, mapWidget, &MapPaintWidget::weatherUpdated);
  connect(connectClient, &ConnectClient::weatherUpdated, mapWidget, &MapWidget::updateTooltip);
  connect(connectClient, &ConnectClient::weatherUpdated, infoController, &InfoController::updateAirportWeather);
  connect(connectClient, &ConnectClient::weatherUpdated, routeController, &RouteController::weatherUpdated);

  // Wind update ===================================================
  connect(windReporter, &WindReporter::windUpdated, routeController, &RouteController::windUpdated);
  connect(windReporter, &WindReporter::windUpdated, profileWidget, &ProfileWidget::windUpdated);
  connect(windReporter, &WindReporter::windUpdated, perfController, &AircraftPerfController::updateReports);

  connect(windReporter, &WindReporter::windDisplayUpdated, this, &MainWindow::updateMapObjectsShown);
  connect(windReporter, &WindReporter::windDisplayUpdated, this, &MainWindow::updateActionStates);
  connect(windReporter, &WindReporter::windDisplayUpdated, mapWidget, &MapWidget::windDisplayUpdated);

  // Weather updates
  connect(&weatherUpdateTimer, &QTimer::timeout, this, &MainWindow::weatherUpdateTimeout);

  // Trail auto-save
  connect(&autoSaveTrailTimer, &QTimer::timeout, this, &MainWindow::trailAutosaveTimeout);

  // Webserver
  connect(ui->actionRunWebserver, &QAction::toggled, this, &MainWindow::toggleWebserver);
  connect(ui->actionOpenWebserver, &QAction::triggered, this, &MainWindow::openWebserver);
  connect(ui->actionOpenWebserverQrCode, &QAction::triggered, this, &MainWindow::openWebserverQrCodeAction);
  connect(NavApp::getWebController(), &WebController::webserverStatusChanged, this, &MainWindow::webserverStatusChanged);
  connect(NavApp::getWebController(), &WebController::webserverStatusChanged, optionsDialog, &OptionsDialog::webserverStatusChanged);

  // Shortcut menu
  connect(ui->actionShortcutMap, &QAction::triggered, this, &MainWindow::actionShortcutMapTriggered);
  connect(ui->actionShortcutProfile, &QAction::triggered, this, &MainWindow::actionShortcutProfileTriggered);
  connect(ui->actionShortcutAirportSearch, &QAction::triggered, this, &MainWindow::actionShortcutAirportSearchTriggered);
  connect(ui->actionShortcutNavaidSearch, &QAction::triggered, this, &MainWindow::actionShortcutNavaidSearchTriggered);
  connect(ui->actionShortcutProcedureSearch, &QAction::triggered, this, &MainWindow::actionShortcutProcedureSearchTriggered);
  connect(ui->actionShortcutUserpointSearch, &QAction::triggered, this, &MainWindow::actionShortcutUserpointSearchTriggered);
  connect(ui->actionShortcutLogbookSearch, &QAction::triggered, this, &MainWindow::actionShortcutLogbookSearchTriggered);
  connect(ui->actionShortcutFlightPlan, &QAction::triggered, this, &MainWindow::actionShortcutFlightplanTriggered);
  connect(ui->actionShortcutRouteCalc, &QAction::triggered, this, &MainWindow::actionShortcutCalcRouteTriggered);
  connect(ui->actionShortcutAircraftPerformance, &QAction::triggered, this, &MainWindow::actionShortcutAircraftPerformanceTriggered);
  connect(ui->actionShortcutAirportInformation, &QAction::triggered, this, &MainWindow::actionShortcutAirportInformationTriggered);
  connect(ui->actionShortcutAirportWeather, &QAction::triggered, this, &MainWindow::actionShortcutAirportWeatherTriggered);
  connect(ui->actionShortcutNavaidInformation, &QAction::triggered, this, &MainWindow::actionShortcutNavaidInformationTriggered);
  connect(ui->actionShortcutAircraftProgress, &QAction::triggered, this, &MainWindow::actionShortcutAircraftProgressTriggered);

  // Check for database file modifications on application activation
  connect(Application::applicationInstance(), &Application::applicationStateChanged,
          databaseManager, &DatabaseManager::checkForChangedNavAndSimDatabases);
}

void MainWindow::actionShortcutMapTriggered()
{
  qDebug() << Q_FUNC_INFO;
  ui->dockWidgetMap->show();
  ui->dockWidgetMap->activateWindow();
  dockHandler->raiseFloatingDockWidget(ui->dockWidgetMap);

  mapWidget->activateWindow();
  mapWidget->setFocus();
}

void MainWindow::actionShortcutProfileTriggered()
{
  if(!atools::gui::hasAnyChildFocus(ui->dockWidgetProfile))
  {
    dockHandler->activateWindow(ui->dockWidgetProfile);
    profileWidget->activateWindow();
    profileWidget->setFocus();
  }
  else
    dockHandler->closeDockWidget(ui->dockWidgetProfile);
}

void MainWindow::actionShortcutSearchTriggered(QWidget *focusWidget, int tabId)
{
  if(!atools::gui::hasAnyChildFocus(searchController->getCurrentSearchTabWidget()) || searchController->getCurrentSearchTabId() != tabId)
  {
    dockHandler->activateWindow(ui->dockWidgetSearch);
    searchController->setCurrentSearchTabId(si::TabSearchId(tabId));
    focusWidget->setFocus();

    QComboBox *comboBox = dynamic_cast<QComboBox *>(focusWidget);
    if(comboBox != nullptr)
      comboBox->lineEdit()->selectAll();

    QLineEdit *lineEdit = dynamic_cast<QLineEdit *>(focusWidget);
    if(lineEdit != nullptr)
      lineEdit->selectAll();
  }
  else
    dockHandler->closeDockWidget(ui->dockWidgetSearch);
}

void MainWindow::actionShortcutAirportSearchTriggered()
{
  actionShortcutSearchTriggered(ui->comboBoxAirportTextSearch, si::SEARCH_AIRPORT);
}

void MainWindow::actionShortcutNavaidSearchTriggered()
{
  actionShortcutSearchTriggered(ui->comboBoxNavIcaoSearch, si::SEARCH_NAV);
}

void MainWindow::actionShortcutProcedureSearchTriggered()
{
  actionShortcutSearchTriggered(ui->treeWidgetApproachSearch, si::SEARCH_PROC);
}

void MainWindow::actionShortcutUserpointSearchTriggered()
{
  actionShortcutSearchTriggered(ui->lineEditUserdataIdent, si::SEARCH_USER);
}

void MainWindow::actionShortcutLogbookSearchTriggered()
{
  actionShortcutSearchTriggered(ui->lineEditLogdataAirport, si::SEARCH_LOG);
}

void MainWindow::actionShortcutRouteTriggered(QWidget *focusWidget, int tabId, bool forceShow)
{
  atools::gui::TabWidgetHandler *routeTabHandler = NavApp::getRouteTabHandler();
  if(routeTabHandler == nullptr)
    return;

  if(forceShow || routeTabHandler->getCurrentTabId() != tabId || !atools::gui::hasAnyChildFocus(ui->dockWidgetRoute))
  {
    dockHandler->activateWindow(ui->dockWidgetRoute);
    routeTabHandler->setCurrentTab(tabId);
    focusWidget->setFocus();
  }
  else
    dockHandler->closeDockWidget(ui->dockWidgetRoute);
}

void MainWindow::actionShortcutFlightplanTriggered()
{
  // Toggle visibility
  actionShortcutRouteTriggered(NavApp::isRouteEmpty() ?
                               dynamic_cast<QWidget *>(ui->spinBoxRouteAlt) :
                               dynamic_cast<QWidget *>(ui->tableViewRoute),
                               rc::ROUTE, false /* forceShow */);
}

void MainWindow::actionShortcutAircraftPerformanceTriggered()
{
  // Toggle visibility
  actionShortcutRouteTriggered(ui->textBrowserAircraftPerformanceReport, rc::AIRCRAFT, false /* forceShow */);
}

void MainWindow::actionShortcutCalcRouteTriggered()
{
  routeController->calculateRouteWindowShow();
}

void MainWindow::actionShortcutInformationTriggered(QWidget *focusWidget, int tabId, int tabIdAirport)
{
  if(!atools::gui::hasAnyChildFocus(ui->dockWidgetInformation) || infoController->getCurrentInfoTabIndex() != tabId ||
     (tabIdAirport != -1 && infoController->getCurrentAirportInfoTabIndex() != tabIdAirport))
  {
    dockHandler->activateWindow(ui->dockWidgetInformation);
    infoController->setCurrentInfoTabIndex(ic::TabInfoId(tabId));
    if(tabIdAirport != -1)
      infoController->setCurrentAirportInfoTabIndex(ic::TabAirportInfoId(tabIdAirport));
    focusWidget->setFocus();
  }
  else
    dockHandler->closeDockWidget(ui->dockWidgetInformation);
}

void MainWindow::actionShortcutAirportInformationTriggered()
{
  actionShortcutInformationTriggered(ui->textBrowserAirportInfo, ic::INFO_AIRPORT, ic::INFO_AIRPORT_OVERVIEW);
}

void MainWindow::actionShortcutAirportWeatherTriggered()
{
  actionShortcutInformationTriggered(ui->textBrowserWeatherInfo, ic::INFO_AIRPORT, ic::INFO_AIRPORT_WEATHER);
}

void MainWindow::actionShortcutNavaidInformationTriggered()
{
  actionShortcutInformationTriggered(ui->textBrowserNavaidInfo, ic::INFO_NAVAID);
}

void MainWindow::actionShortcutAircraftProgressTriggered()
{
  if(!atools::gui::hasAnyChildFocus(ui->dockWidgetAircraft) || infoController->getCurrentAircraftTabIndex() != ic::AIRCRAFT_USER_PROGRESS)
  {
    dockHandler->activateWindow(ui->dockWidgetAircraft);
    infoController->setCurrentAircraftTabIndex(ic::AIRCRAFT_USER_PROGRESS);
    ui->textBrowserAircraftProgressInfo->setFocus();
  }
  else
    dockHandler->closeDockWidget(ui->dockWidgetAircraft);
}

void MainWindow::trailAutosaveTimeout()
{
#ifdef DEBUG_INFORMATION
  qDebug() << Q_FUNC_INFO;
#endif

  mapWidget->saveTrailState();
}

void MainWindow::weatherUpdateTimeout()
{
  // if(connectClient != nullptr && connectClient->isConnected() && infoController != nullptr)
  if(!Application::isShuttingDown())
    infoController->updateAirportWeather();
}

void MainWindow::showDatabaseFiles()
{
  desktopServices->openFile(NavApp::getDatabaseManager()->getDatabaseDirectory());
}

void MainWindow::showShowMapCache()
{
  MapThemeHandler::openMapCache(this);
}

void MainWindow::showMapInstallation()
{
  QString cacheMapThemeDir = OptionData::instance().getCacheMapThemeDir();

  QString msg = atools::checkDirMsg(cacheMapThemeDir);
  if(msg.isEmpty())
    desktopServices->openFile(cacheMapThemeDir);
  else
    atools::gui::Dialog::warning(this, msg % tr("\n\nSet the path to additional map themes in options on page \"Map Themes\""));
}

void MainWindow::showGlobeInstallation()
{
  QString globeDir = OptionData::instance().getOfflineElevationPath();

  QString msg = atools::checkDirMsg(globeDir);
  if(msg.isEmpty())
    desktopServices->openFile(globeDir);
  else
    atools::gui::Dialog::warning(this, msg % tr("\n\nSet the path to the offline elevation data in options on page \"Elevation Data\""));
}

const ElevationModel *MainWindow::getElevationModel()
{
  return mapWidget->model()->elevationModel();
}

void MainWindow::routeCenter()
{
  if(!NavApp::getRouteConst().isFlightplanEmpty())
  {
    mapWidget->showRect(routeController->getBoundingRect(), false);
    statusBar->setStatusMessage(tr("Flight plan shown on map."));
  }
}

void MainWindow::calculateRouteRandom()
{
  qDebug() << Q_FUNC_INFO;
  dockHandler->activateWindow(ui->dockWidgetSearch);
  searchController->showRandomRouteCalc();
}

void MainWindow::updateWindowTitle()
{
  QString title = mainWindowTitle;
  navdb::Status navDbStatus = NavApp::getDatabaseManager()->getNavDatabaseStatus();
  atools::util::Version version(NavApp::applicationVersion());

#if defined(WINARCH64)
  QString applicationVersion = version.getVersionString() % tr(" 64-bit");
#elif defined(WINARCH32)
  QString applicationVersion = version.getVersionString() % tr(" 32-bit");
#else
  QString applicationVersion = version.getVersionString();
#endif

  // Program version and revision ==========================================
  if(version.isStable() || version.isReleaseCandidate() || version.isBeta())
    title += tr(" %1").arg(applicationVersion);
  else
    title += tr(" %1 (%2)").arg(applicationVersion, GIT_REVISION_LITTLENAVMAP);

  // Database information  ==========================================
  // Simulator database =========
  QString simDb = NavApp::getCurrentSimulatorShortDisplayName(), simDbText;
  simDbText = simDb.isEmpty() ? tr("Empty") : simDb;

  if(navDbStatus == navdb::ALL)
    title += tr(" — (%1)").arg(simDbText);
  else
  {
    title += tr(" — %1").arg(simDbText);

    if(!NavApp::getDatabaseAiracCycleSim().isEmpty() && !simDb.isEmpty())
      title += tr(" %1").arg(NavApp::getDatabaseAiracCycleSim());
  }

  // Nav database =========
  if(navDbStatus == navdb::ALL)
    title += tr(" / N");
  else if(navDbStatus == navdb::MIXED)
    title += tr(" / N");
  else if(navDbStatus == navdb::OFF)
    title += tr(" / (N)");

  if((navDbStatus == navdb::ALL || navDbStatus == navdb::MIXED) && !NavApp::getDatabaseAiracCycleNav().isEmpty())
    title += tr(" ") % NavApp::getDatabaseAiracCycleNav();

  if(NavApp::isNavDataAuto())
    title += tr(" / A");

  // Flight plan name  ==========================================
  if(!routeController->getRouteFilePath().isEmpty())
  {
    QString name = atools::elideTextShortMiddle(QFileInfo(routeController->getRouteFilePath()).fileName(), 80);

    if(routeController->hasChanged())
      title += tr(" — %1 *").arg(name);
    else
      title += tr(" — %1").arg(name);
  }
  else if(routeController->hasChanged())
    title += tr(" — *");

  // Performance name  ==========================================
  if(!NavApp::getCurrentAircraftPerfFilePath().isEmpty())
    title += tr(" — %1%2").
             arg(atools::elideTextShortMiddle(QFileInfo(NavApp::getCurrentAircraftPerfFilePath()).fileName(), 60),
                 NavApp::getAircraftPerfController()->hasChanged() ? tr(" *") : QString());
  else if(NavApp::getAircraftPerfController()->hasChanged())
    title += tr(" — *");

  if(!NavApp::getOnlineNetworkTranslated().isEmpty())
    title += tr(" — %1").arg(NavApp::getOnlineNetworkTranslated());

#ifndef QT_NO_DEBUG
  title += " — DEBUG";
#endif

  // Add a star to the flight plan tab if changed
  routeController->updateRouteTabChangedStatus();

  if(title != windowTitle())
    setWindowTitle(title);
}

void MainWindow::setToolTipsEnabledMainMenu(bool enabled)
{
  // NavApp function disabled tooltips in whole menu - enable them again
  if(!enabled)
  {
    if(routeFileHistory != nullptr)
      routeFileHistory->updateMenuTooltips();

    if(kmlFileHistory != nullptr)
      kmlFileHistory->updateMenuTooltips();

    if(layoutFileHistory != nullptr)
      layoutFileHistory->updateMenuTooltips();

    if(markerFileHistory != nullptr)
      markerFileHistory->updateMenuTooltips();

    if(NavApp::getAircraftPerfController() != nullptr)
      NavApp::getAircraftPerfController()->updateMenuTooltips();
  }
}

void MainWindow::deleteProfileAircraftTrailPoints()
{
  profileWidget->deleteAircraftTrailPoints();
}

void MainWindow::deleteAircraftTrail(bool quiet)
{
  int result = QMessageBox::Yes;

  if(!quiet)
    result =
      dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_DELETE_TRAIL, tr("Delete user aircraft trail?"), tr("Do not &show this dialog again."),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No, QMessageBox::Yes);

  if(result == QMessageBox::Yes)
  {
    mapWidget->deleteAircraftTrail();
    profileWidget->deleteAircraftTrailPoints();
    updateActionStates();
    statusBar->setStatusMessage(tr("Aircraft trail removed from map."));
  }
}

bool MainWindow::routeCheckForChanges()
{
  if(!routeController->hasChanged())
    return true;

  QMessageBox msgBox(this);
  msgBox.setWindowTitle(QCoreApplication::applicationName());
  msgBox.setText(routeController->getRouteConst().isEmpty() ?
                 tr("Flight Plan has been changed.\n"
                    "The plan is empty but there are changes which can be restored by using undo.\n\nSave changes?") :
                 tr("Flight Plan has been changed.\n\nSave changes?"));
  msgBox.setStandardButtons(QMessageBox::Save | QMessageBox::No | QMessageBox::Cancel);
  msgBox.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
  msgBox.setWindowModality(Qt::ApplicationModal);
  msgBox.setTextInteractionFlags(Qt::TextSelectableByMouse);

  int retval = msgBox.exec();

  switch(retval)
  {
    case QMessageBox::Save:
      if(routeController->getRouteFilePath().isEmpty())
        return routeSaveAsLnm();
      else
        return routeSaveLnm();

    case QMessageBox::No:
      // ok to erase flight plan
      return true;

    case QMessageBox::Cancel:
      // stop any flight plan erasing actions
      return false;
  }
  return false;
}

void MainWindow::routeFromStringCurrent()
{
  // Open or raises a dialog that allows to create a new route from a string
  qDebug() << Q_FUNC_INFO;

  // Create dialog on demand the first call
  if(routeStringDialog == nullptr)
  {
    // No parent to create non-modal dialog
    routeStringDialog = new RouteStringDialog(nullptr, QString());

    // Load last content
    routeStringDialog->restoreState();

    // Connect signals from and to non-modal dialog
    connect(routeStringDialog, &RouteStringDialog::routeFromFlightplan, this, &MainWindow::routeFromFlightplan);
    connect(atools::gui::Application::applicationInstance(), &Application::fontChanged, routeStringDialog, &RouteStringDialog::fontChanged);
    connect(routeController, &RouteController::routeChanged, routeStringDialog, &RouteStringDialog::updateButtonState);
    connect(NavApp::getStyleHandler(), &StyleHandler::styleChanged, routeStringDialog, &RouteStringDialog::styleChanged);
    connect(NavApp::getTrackController(), &TrackController::postTrackLoad, routeStringDialog, &RouteStringDialog::tracksChanged);
  }

  routeStringDialog->fontChanged(QApplication::font());
  routeStringDialog->setWindowState((routeStringDialog->windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
  routeStringDialog->show();
  routeStringDialog->activateWindow();
  routeStringDialog->raise();
}

void MainWindow::routeFromStringSimBrief(const QString& routeString)
{
  // Create a new modal/blocking dialog which allows to edit the route string
  // Has its own state settings
  qDebug() << Q_FUNC_INFO << routeString;
  RouteStringDialog routeStrDialog(this, "SimBrief" /* settingsSuffixParam */);

  // Load dialog settings but not last content
  routeStrDialog.restoreState();
  routeStrDialog.addRouteDescription(routeString);

  if(routeStrDialog.exec() == QDialog::Accepted)
  {
    if(!routeStrDialog.getFlightplan().isEmpty())
      // Load plan and mark it as changed - do not use undo stack
      // Adjust altitude and probably correct an invalid profile only if no cruise altitude given
      routeFromFlightplan(routeStrDialog.getFlightplan(), !routeStrDialog.isAltitudeIncluded() /* adjustAltitude */,
                          true /* changed */, false /* undo */, !routeStrDialog.isAltitudeIncluded() /* correctProfile */);
    else
      qWarning() << "Flight plan is null";
  }
  routeStrDialog.saveState();
}

void MainWindow::routeFromFlightplan(const atools::fs::pln::Flightplan& flightplan, bool adjustAltitude, bool changed, bool undo,
                                     bool correctProfile)
{
  qDebug() << Q_FUNC_INFO;

  // Check for changes and show question dialog unless undo stack is used
  if(undo || routeCheckForChanges())
  {
    // Transfer flag to new flightplan to avoid silently overwriting non LNMPLN files with own format
    bool lnmpln = routeController->getRouteConst().getFlightplanConst().isLnmFormat();
    routeController->loadFlightplan(flightplan, atools::fs::pln::LNM_PLN, QString(), changed, adjustAltitude, undo, correctProfile,
                                    false /* clearUndoState */);
    routeController->getRoute().getFlightplan().setLnmFormat(lnmpln);
    if(OptionData::instance().getFlags().testFlag(opts::GUI_CENTER_ROUTE))
      routeCenter();
    showFlightplan();
    statusBar->setStatusMessage(tr("Created new flight plan."));
  }
}

void MainWindow::routeNew()
{
  if(routeCheckForChanges())
  {
    routeController->newFlightplan();
    mapWidget->update();
    showFlightplan();
    statusBar->setStatusMessage(tr("Created new empty flight plan."));
  }
}

void MainWindow::routeNewFromAirports(const map::MapAirport& departure, const map::MapAirport& destination)
{
  // Prefill flight plan from departure and destination
  atools::fs::pln::Flightplan flightplan;
  flightplan.setDepartureDestination(departure.ident, departure.position, destination.ident, destination.position);

  // Create new plan but save the change to the undo/redo stack - keep clean undo state (changed = false)
  // Adjust altitude and possibly correct an invalid profile
  routeFromFlightplan(flightplan, true /* adjustAltitude */, false /* changed */, true /* undo */, true /* correctProfile */);
}

void MainWindow::openAnyFile()
{
  // called from actionRouteOpen
  fileOpenAny(openAnyFileDialog());
}

QString MainWindow::openAnyFileDialog()
{
  return dialog->openFileDialog(tr("Open Flight Plan or File"),
                                tr("Little Navmap Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LOAD_ANY),
                                "Route/LnmPln", atools::documentsDir());
}

QString MainWindow::openFlightplanFileDialog()
{
  return dialog->openFileDialog(tr("Open Flight Plan"),
                                tr("Flight Plan Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LOAD_FLIGHTPLAN),
                                "Route/LnmPln", atools::documentsDir());
}

void MainWindow::routeOpenDescrFromDataExchange(const QString& routeString, bool forceLoading)
{
  if(forceLoading || routeCheckForChanges())
  {
    if(routeController->loadFlightplanRouteStrCmdOrDataExchange(routeString))
    {
      if(OptionData::instance().getFlags().testFlag(opts::GUI_CENTER_ROUTE))
        routeCenter();
      showFlightplan();
      statusBar->setStatusMessage(tr("Flight plan opened from route description."));
    }
  }
}

void MainWindow::routeOpenFileFromDataExchange(const QString& filepath, bool forceLoading)
{
  qDebug() << Q_FUNC_INFO << filepath;
  if(!filepath.isEmpty())
  {
    if(forceLoading || routeCheckForChanges())
    {
      if(routeController->loadFlightplanCmdOrDataExchange(filepath))
      {
        routeFileHistory->addFile(filepath);
        if(OptionData::instance().getFlags().testFlag(opts::GUI_CENTER_ROUTE))
          routeCenter();
        showFlightplan();
        statusBar->setStatusMessage(tr("Flight plan opened."));
      }
    }
  }
  saveFileHistoryStates();
}

void MainWindow::routeOpenFile(QString filepath, bool forceLoading)
{
  qDebug() << Q_FUNC_INFO << filepath;
  if(forceLoading || routeCheckForChanges())
  {
    if(filepath.isEmpty())
      filepath = openAnyFileDialog();

    if(!filepath.isEmpty())
    {
      bool correctAndWarn = true, clearUndoState = false;
      if(forceLoading)
      {
        correctAndWarn = false;
        clearUndoState = true;
      }

      if(routeController->loadFlightplan(filepath, correctAndWarn, clearUndoState))
      {
        routeFileHistory->addFile(filepath);
        if(OptionData::instance().getFlags().testFlag(opts::GUI_CENTER_ROUTE))
          routeCenter();
        showFlightplan();
        statusBar->setStatusMessage(tr("Flight plan opened."));
      }
    }
  }
  saveFileHistoryStates();
}

void MainWindow::routeOpenFileLnmLogdataStr(const QString& string)
{
  if(routeCheckForChanges())
  {
    if(routeController->loadFlightplanLnmLogdataStr(string))
    {
      if(OptionData::instance().getFlags().testFlag(opts::GUI_CENTER_ROUTE))
        routeCenter();
      showFlightplan();
      statusBar->setStatusMessage(tr("Flight plan opened."));
    }
  }
}

void MainWindow::trailLoadGpx()
{
  QString file = dialog->openFileDialog(tr("Open and Replace GPX Trail"), tr("GPX Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_GPX),
                                        "Route/Gpx", atools::documentsDir());

  if(!file.isEmpty())
    trailLoadGpxFile(file, false /* forceLoading */);
}

void MainWindow::trailLoadGpxFile(const QString& file, bool forceLoading)
{
  qDebug() << Q_FUNC_INFO << file;

  if(!file.isEmpty())
  {
    if(atools::fs::gpx::GpxIO::isGpxFile(file))
    {
      bool replace = true;

      if(!forceLoading && mapWidget->getAircraftTrailSize() > 0)
        replace = dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_REPLACE_TRAIL,
                                             tr("Replace the current user aircraft trail?"),
                                             tr("Do not &show this dialog again and replace trail."),
                                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No,
                                             QMessageBox::Yes) == QMessageBox::Yes;

      if(replace)
      {
        QGuiApplication::setOverrideCursor(Qt::WaitCursor);
        int numTruncated, numLoaded;
        mapWidget->loadAircraftTrail(file, numLoaded, numTruncated);
        QGuiApplication::restoreOverrideCursor();

        if(numLoaded == 0)
          atools::gui::Dialog::warning(this, tr("The file \"%1\" does not contain track points.").arg(file));
        else if(!forceLoading)
          warnTrailPoints(numTruncated, false /* doNotShowAgain */);
      }

      if(NavApp::getStoredTrailEntries() > OptionData::instance().getAircraftTrailMaxPoints())
        dialog->showInfoMsgBox(lnm::ACTIONS_SHOW_TRAIL_NUM_SHOWN,
                               tr("Showing %1 of %2 trail points due to limit set "
                                  "in options on page \"Map Aircraft Trail\".").
                               arg(OptionData::instance().getAircraftTrailMaxPoints()).arg(NavApp::getStoredTrailEntries()),
                               tr("Do not &show this dialog again."));
    }
    else
      atools::gui::Dialog::warning(this, tr("The file \"%1\" is no valid GPX file.").arg(file));
  }
}

void MainWindow::trailAppendGpx()
{
  QString file = dialog->openFileDialog(tr("Open and Append GPX Trail"), tr("GPX Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_GPX),
                                        "Route/Gpx", atools::documentsDir());

  qDebug() << Q_FUNC_INFO << file;

  if(!file.isEmpty())
  {
    if(atools::fs::gpx::GpxIO::isGpxFile(file))
    {
      QGuiApplication::setOverrideCursor(Qt::WaitCursor);
      int numTruncated, numLoaded;
      mapWidget->appendAircraftTrail(file, numLoaded, numTruncated);
      QGuiApplication::restoreOverrideCursor();

      if(numLoaded == 0)
        atools::gui::Dialog::warning(this, tr("The file \"%1\" does not contain track points.").arg(file));
      else
        warnTrailPoints(numTruncated, false /* doNotShowAgain */);
    }
    else
      atools::gui::Dialog::warning(this, tr("The file \"%1\" is no valid GPX file.").arg(file));
  }
}

void MainWindow::warnTrailPoints(int numTruncated, bool doNotShowAgain)
{
  int numPoints = 0;
  if(mapWidget != nullptr)
    numPoints = mapWidget->getAircraftTrailSize();

  qDebug() << Q_FUNC_INFO << "numTruncated" << numTruncated << "numPoints" << numPoints << "doNotShowAgain" << doNotShowAgain;

  QString text;
  if(numTruncated > 0)
    text = tr("Truncated aircraft trail by %L1 points due to the\n"
              "maximum number of %L2 stored points.\n\n"
              "Note that too many trail points can cause performance issues in map display.").
           arg(numTruncated).arg(mapWidget->getMaxStoredTrailEntries());

  if(!text.isEmpty())
  {
    if(doNotShowAgain)
      dialog->showWarnMsgBox(lnm::ACTIONS_SHOW_TRAIL_POINTS, text, tr("Do not &show this dialog again."));
    else
      dialog->warning(text);
  }
}

void MainWindow::copyMarkersSelection(const MapMarkers& markers, bool append, bool forceLoading)
{
  if(forceLoading)
    // Load without dialog window if forced from command line
    mapWidget->getMapMarkers()->copy(markers);
  else if(markers.hasAnyMarkers())
  {
    // Dialog emums which are saved to state
    enum {CHOICE_RANGE, CHOICE_DISTANCE, CHOICE_HOLDING, CHOICE_PATTERNS, CHOICE_MSA};

    atools::gui::ChoiceDialog choiceDialog(this, QCoreApplication::applicationName() % tr(" - Map Marker types"),
                                           tr("Select map marker types to load from file.\n"
                                              "Selected features will %1.").arg(append ? tr("be added") : tr("replace current features")),
                                           lnm::MAP_MARKER_LOAD_SELECTION, "MAPMARKER.html#load");
    choiceDialog.setHelpOnlineUrl(lnm::helpOnlineUrl);
    choiceDialog.setHelpLanguageOnline(lnm::helpLanguageOnline());
    choiceDialog.setRequiredAnyChecked({CHOICE_RANGE, CHOICE_DISTANCE, CHOICE_HOLDING, CHOICE_PATTERNS, CHOICE_MSA});

    choiceDialog.addCheckBox(CHOICE_RANGE, tr("&Range Rings"), QString(),
                             markers.hasRangeMarkers(), /* checked */
                             !markers.hasRangeMarkers() /* disabled */);
    choiceDialog.addCheckBox(CHOICE_DISTANCE, tr("&Measurement Lines"), QString(),
                             markers.hasDistanceMarkers(), /* checked */
                             !markers.hasDistanceMarkers() /* disabled */);
    choiceDialog.addCheckBox(CHOICE_HOLDING, tr("&Holdings"), QString(),
                             markers.hasHoldingMarkers(), /* checked */
                             !markers.hasHoldingMarkers() /* disabled */);
    choiceDialog.addCheckBox(CHOICE_PATTERNS, tr("&Traffic Patterns"), QString(),
                             markers.hasPatternMarkers(), /* checked */
                             !markers.hasPatternMarkers() /* disabled */);
    choiceDialog.addCheckBox(CHOICE_MSA, tr("&MSA Diagrams"), QString(),
                             markers.hasMsaMarkers(), /* checked */
                             !markers.hasMsaMarkers() /* disabled */);
    choiceDialog.addSpacer();

    if(choiceDialog.exec() == QDialog::Accepted)
    {
      map::MapTypes types = map::NONE;

      // Convert dialog enums to mapflags
      if(choiceDialog.isButtonChecked(CHOICE_RANGE))
        types.setFlag(map::MARK_RANGE);
      if(choiceDialog.isButtonChecked(CHOICE_DISTANCE))
        types.setFlag(map::MARK_DISTANCE);
      if(choiceDialog.isButtonChecked(CHOICE_HOLDING))
        types.setFlag(map::MARK_HOLDING);
      if(choiceDialog.isButtonChecked(CHOICE_PATTERNS))
        types.setFlag(map::MARK_PATTERNS);
      if(choiceDialog.isButtonChecked(CHOICE_MSA))
        types.setFlag(map::MARK_MSA);

      if(append)
        mapWidget->getMapMarkers()->append(markers, types); // Append selected types
      else
        mapWidget->getMapMarkers()->copy(markers, types); // Delete present and overwrite selected types
    }
  }
  else
    dialog->information(tr("File is valid but empty."));
}

void MainWindow::loadMarkersRecent(const QString& filename)
{
  loadMarkersFile(filename, false /* forceLoading */);
}

void MainWindow::loadMarkers()
{
  QString file = dialog->openFileDialog(tr("Open and Replace Markers"),
                                        tr("Marker Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LNM_MAPMARKERS),
                                        "Map/Markers", atools::documentsDir());

  if(!file.isEmpty())
    loadMarkersFile(file, false /* forceLoading */);
}

void MainWindow::loadMarkersFile(const QString& filename, bool forceLoading)
{
  qDebug() << Q_FUNC_INFO << filename;

  if(!filename.isEmpty())
  {
    if(MapMarkers::isMarkersFile(filename))
    {
      // Load into temporary lists
      QGuiApplication::setOverrideCursor(Qt::WaitCursor);
      MapMarkers markers;
      markers.restore(filename);
      QGuiApplication::restoreOverrideCursor();

      // Show selection dialog and overwrite and copy
      copyMarkersSelection(markers, false /* append */, forceLoading);

      updateActionStates();
      updateMarkActionStates();

      markerFileHistory->addFile(filename);
      markerFile = filename;

      statusBar->setStatusMessage(tr("Markers loaded."));
    }
    else
    {
      markerFileHistory->removeFile(filename);
      atools::gui::Dialog::warning(this, tr("The file \"%1\" is no valid map markers file.").arg(filename));
    }
  }
}

void MainWindow::appendMarkers()
{
  QString filename = dialog->openFileDialog(tr("Open and Append Markers"),
                                            tr("Marker Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LNM_MAPMARKERS),
                                            "Map/Markers", atools::documentsDir());

  qDebug() << Q_FUNC_INFO << filename;

  if(!filename.isEmpty())
  {
    if(MapMarkers::isMarkersFile(filename))
    {
      // Load into temporary lists
      QGuiApplication::setOverrideCursor(Qt::WaitCursor);
      MapMarkers markers;
      markers.restore(filename);
      QGuiApplication::restoreOverrideCursor();

      // Append selected
      copyMarkersSelection(markers, true /* append */, false /* forceLoading */);

      updateActionStates();
      updateMarkActionStates();

      markerFileHistory->addFile(filename);
      markerFile = filename;

      statusBar->setStatusMessage(tr("Markers loaded."));
    }
    else
    {
      markerFileHistory->removeFile(filename);
      atools::gui::Dialog::warning(this, tr("The file \"%1\" is no valid markers file.").arg(filename));
    }
  }
}

void MainWindow::saveMarkers()
{
  qDebug() << Q_FUNC_INFO;

  QString filenameDefault = markerFile.isEmpty() ? tr("Markers.lnmmarker") : markerFileHistory->getTopFile();

  QString filename = dialog->saveFileDialog(
    tr("Save Markers"),
    tr("Markers Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LNM_MAPMARKERS), "lnmmarker", "Map/Markers",
    atools::documentsDir(), filenameDefault);

  if(!filename.isEmpty())
  {
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    mapWidget->getMapMarkers()->save(filename, 0);
    QGuiApplication::restoreOverrideCursor();

    markerFileHistory->addFile(filename);
    markerFile = filename;
    updateActionStates();
    statusBar->setStatusMessage(tr("Markers saved."));
  }
}

bool MainWindow::routeSaveSelection()
{
  // Have to get a simple copy of the plan to be able to extract new name
  const Route routeForSelection = routeController->getRouteForSelection();

  QString routeFile = routeSaveFileDialogLnm(routeForSelection.buildDefaultFilename(QString(), ".lnmpln", tr("Flight Plan")));

  if(!routeFile.isEmpty())
  {
    if(routeController->saveFlightplanLnmAsSelection(routeFile))
    {
      routeFileHistory->addFile(routeFile);
      updateActionStates();
      statusBar->setStatusMessage(tr("Flight plan saved."));
      saveFileHistoryStates();
      return true;
    }
  }
  return false;
}

void MainWindow::routeAppend()
{
  QString routeFile = dialog->openFileDialog(tr("Append Flight Plan"),
                                             tr("Flight Plan Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LOAD_FLIGHTPLAN),
                                             "Route/LnmPln", atools::documentsDir());

  if(!routeFile.isEmpty())
  {
    if(routeController->insertFlightplan(routeFile,
                                         routeController->getRouteConst().getDestinationAirportLegIndex() + 1 /* append */))
    {
      routeFileHistory->addFile(routeFile);
      if(OptionData::instance().getFlags().testFlag(opts::GUI_CENTER_ROUTE))
        routeCenter();
      showFlightplan();
      statusBar->setStatusMessage(tr("Flight plan appended."));
    }
    saveFileHistoryStates();
  }
}

void MainWindow::routeInsert(int insertBefore)
{
  QString routeFile = dialog->openFileDialog(tr("Insert Flight Plan"),
                                             tr("Flight Plan Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LOAD_FLIGHTPLAN),
                                             "Route/LnmPln", atools::documentsDir());

  if(!routeFile.isEmpty())
  {
    if(routeController->insertFlightplan(routeFile, insertBefore))
    {
      routeFileHistory->addFile(routeFile);
      if(OptionData::instance().getFlags().testFlag(opts::GUI_CENTER_ROUTE))
        routeCenter();
      statusBar->setStatusMessage(tr("Flight plan inserted."));
    }
    saveFileHistoryStates();
  }
}

void MainWindow::routeOpenRecent(const QString& routeFile)
{
  if(routeCheckForChanges())
  {
    if(QFile::exists(routeFile))
    {
      if(routeController->loadFlightplan(routeFile, true /* correctAndWarn */, false /* clearUndoState */))
      {
        if(OptionData::instance().getFlags().testFlag(opts::GUI_CENTER_ROUTE))
          routeCenter();
        showFlightplan();
        statusBar->setStatusMessage(tr("Flight plan opened."));
      }
    }
    else
    {
      // File not valid remove from history
      atools::gui::Dialog::warning(this, tr("File \"%1\" does not exist").arg(routeFile));
      routeFileHistory->removeFile(routeFile);
    }
    saveFileHistoryStates();
  }
}

void MainWindow::routeSaveLnmExported(const QString& filename)
{
  // Update filename and undo status
  routeController->saveFlightplanLnmExported(filename);

  // Add to recent files
  routeFileHistory->addFile(filename);

  updateWindowTitle();
  updateActionStates();
  saveFileHistoryStates();
}

bool MainWindow::routeSaveLnm()
{
  // Show a simple warning for the rare case that altitude is null ===============
  if(atools::almostEqual(NavApp::getRouteConst().getCruiseAltitudeFt(), 0.f, 10.f))
    dialog->showInfoMsgBox(lnm::ACTIONS_SHOW_CRUISE_ZERO_WARNING,
                           tr("Flight plan cruise altitude is zero.\n"
                              "A simulator might not be able to load the flight plan."),
                           tr("Do not &show this dialog again."));

  if(!routeController->isLnmFormatFlightplan())
  {
    // Forbid saving of other formats than LNMPLN directly =========================================
    atools::gui::DialogButtonList buttonList =
    {
      atools::gui::DialogButton(QString(), QMessageBox::Cancel),
      atools::gui::DialogButton(tr("Save &as LNMPLN ..."), QMessageBox::Save),
      atools::gui::DialogButton(QString(), QMessageBox::Help)
    };

    // Ask before saving file
    int result = dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_SAVE_WARNING,
                                            tr("<p>You cannot save this file directly.<br/>"
                                               "Use the export or multiexport functions in menu \"File\" instead.</p>"
                                               "<p>Save using the LNMPLN format now?</p>"),
                                            tr("Do not &show this dialog again and save as LNMPLN."),
                                            buttonList, QMessageBox::Cancel, QMessageBox::Save);

    if(result == QMessageBox::Cancel)
      return false;
    else if(result == QMessageBox::Help)
    {
      atools::gui::HelpHandler::openHelpUrlWeb(this, lnm::helpOnlineUrl % "FLIGHTPLANFMT.html", lnm::helpLanguageOnline());
      return false;
    }
  }

  if(routeController->getRouteFilePath().isEmpty() || !routeController->doesLnmFilenameMatchRoute() ||
     !routeController->isLnmFormatFlightplan())
    // No filename or plan has changed - save as ================================
    return routeSaveAsLnm();
  else
  {
    // Save as LNMPLN =====================================================
    if(routeController->saveFlightplanLnm())
    {
      routeFileHistory->addFile(routeController->getRouteFilePath());
      updateActionStates();
      updateWindowTitle();
      statusBar->setStatusMessage(tr("Flight plan saved."));
      saveFileHistoryStates();
      return true;
    }
  }
  return false;
}

QString MainWindow::routeSaveFileDialogLnm(const QString& filename)
{
  return dialog->saveFileDialog(
    tr("Save Flight Plan as LNMPLN Format"),
    tr("Flight Plan Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LNMPLN), "lnmpln", "Route/LnmPln", atools::documentsDir(),
    filename.isEmpty() ? NavApp::getRouteConst().buildDefaultFilename(QString(), ".lnmpln", tr("Flight Plan")) : filename);
}

bool MainWindow::routeSaveAsLnm()
{
  QString routeFile = routeSaveFileDialogLnm();

  if(!routeFile.isEmpty())
  {
    if(routeController->saveFlightplanLnmAs(routeFile))
    {
      routeFileHistory->addFile(routeFile);
      updateWindowTitle();
      updateActionStates();
      statusBar->setStatusMessage(tr("Flight plan saved."));
      saveFileHistoryStates();
      return true;
    }
  }
  return false;
}

void MainWindow::routeSaveCsv()
{
  routeExport->routeExportCsvMan();
}

bool MainWindow::openInSkyVector()
{
  // https://skyvector.com/?fpl=%20EDDH%20AMLU7C%20AMLUH%20M852%20POVEL%20GALMA%20UM736%20DOSEL%20DETSA%20NIKMA%20T369%20RITEB%20RITE4B%20LIRF

  QString route = RouteStringWriter().createStringForRoute(NavApp::getRouteConst(), NavApp::getRouteCruiseSpeedKts(),
                                                           rs::WRITE_DEPART_AND_DEST | rs::WRITE_SKYVECTOR_COORDS);

  desktopServices->openUrl(QUrl("https://skyvector.com/?fpl=" % route));
  return true;
}

void MainWindow::kmlClear()
{
  mapWidget->clearKmlFiles();
  updateActionStates();
  statusBar->setStatusMessage(tr("Google Earth KML files removed from map."));
}

void MainWindow::kmlOpen()
{
  QString kmlFile = dialog->openFileDialog(tr("Google Earth KML"), tr("Google Earth KML %1;;All Files (*)").arg(lnm::FILE_PATTERN_KML),
                                           "Kml/", QString());

  if(!kmlFile.isEmpty())
  {
    QString errors = atools::checkFileMsg(kmlFile);
    if(errors.isEmpty())
    {
      if(mapWidget->addKmlFile(kmlFile))
      {
        kmlFileHistory->addFile(kmlFile);
        updateActionStates();
        statusBar->setStatusMessage(tr("Google Earth KML file opened."));
      }
      else
        statusBar->setStatusMessage(tr("Opening Google Earth KML file failed."));
      saveFileHistoryStates();
    }
    else
      atools::gui::Dialog::warning(this, tr("Cannot load file. Reason:\n\n%1").arg(kmlFile));
  }
}

void MainWindow::kmlOpenRecent(const QString& kmlFile)
{
  QString errors = atools::checkFileMsg(kmlFile);
  if(errors.isEmpty())
  {
    if(mapWidget->addKmlFile(kmlFile))
    {
      updateActionStates();
      statusBar->setStatusMessage(tr("Google Earth KML file opened."));
    }
    else
    {
      kmlFileHistory->removeFile(kmlFile);
      statusBar->setStatusMessage(tr("Opening Google Earth KML file failed."));
    }
  }
  else
    atools::gui::Dialog::warning(this, tr("Cannot load file. Reason:\n\n%1").arg(kmlFile));
}

void MainWindow::layoutOpen()
{
  QString layoutFile = dialog->openFileDialog(tr("Window Layout"),
                                              tr("Window Layout Files %1;;All Files (*)").
                                              arg(lnm::FILE_PATTERN_LAYOUT), "WindowLayout/", QString());

  if(!layoutFile.isEmpty())
  {
    saveStateMain();

    if(layoutOpenInternal(layoutFile))
      layoutFileHistory->addFile(layoutFile);
  }
}

void MainWindow::layoutSaveAs()
{

  QString layoutFile = dialog->saveFileDialog(
    tr("Window Layout"),
    tr("Window Layout Files %1;;All Files (*)").arg(lnm::FILE_PATTERN_LAYOUT),
    "lnmlayout", "WindowLayout/", atools::documentsDir(), "Layout.lnmlayout");

  if(!layoutFile.isEmpty())
  {
    try
    {
      dockHandler->saveWindowState(layoutFile, true /* allowUndockCentral */);
      layoutFileHistory->addFile(layoutFile);
      statusBar->setStatusMessage(tr("Window layout saved."));
    }
    catch(atools::Exception& e)
    {
      atools::gui::ErrorHandler(this).handleException(e);
    }
  }
}

void MainWindow::layoutOpenRecent(const QString& layoutFile)
{
  if(!layoutOpenInternal(layoutFile))
    layoutFileHistory->removeFile(layoutFile);
}

void MainWindow::layoutOpenDrag(const QString& layoutFile)
{
  if(layoutOpenInternal(layoutFile))
    layoutFileHistory->addFile(layoutFile);
  else
    layoutFileHistory->removeFile(layoutFile);
}

bool MainWindow::layoutOpenInternal(const QString& layoutFile)
{
  try
  {
    if(dockHandler->loadWindowState(layoutFile, true /* allowUndockCentral */, layoutWarnText))
    {
      dockHandler->currentStateToWindow();

      statusBar->setStatusMessage(tr("Window layout loaded and restored."));
      ui->actionShowStatusbar->blockSignals(true);
      ui->actionShowStatusbar->setChecked(!ui->statusBar->isHidden());
      ui->actionShowStatusbar->blockSignals(false);

      return true;
    }
  }
  catch(atools::Exception& e)
  {
    atools::gui::ErrorHandler(this).handleException(e);
  }
  return false;
}

bool MainWindow::createMapImage(QPixmap& pixmap, const QString& dialogTitle, const QString& optionPrefx, QString *json,
                                bool dynamicFeatures)
{
  // Adjust the real size by pixel ratio to display the real exported image size
  ImageExportDialog exportDialog(this, dialogTitle, optionPrefx,
                                 QSizeF(devicePixelRatioF() > 1. ?
                                        QSizeF(mapWidget->size()) * devicePixelRatioF() :
                                        QSizeF(mapWidget->size())).toSize());
  int retval = exportDialog.exec();
  if(retval == QDialog::Accepted)
  {
    if(exportDialog.isCurrentView())
    {
      // Copy image as is from current view ===================================================
      mapWidget->showOverlays(false /* show */, false /* show scale */);
      mapWidget->setPaintNavigation(false);
      if(isFullScreen())
        mapWidget->removeFullScreenExitButton();
      pixmap = mapWidget->getPixmap(exportDialog.getSize());
      mapWidget->showOverlays(true /* show */, false /* show scale */);
      mapWidget->setPaintNavigation(true);
      if(isFullScreen())
        mapWidget->addFullScreenExitButton();

      if(json != nullptr)
        *json = mapWidget->createAvitabJson();
    }
    else
    {
      // Create a map widget clone with the desired resolution ===================================================
      MapPaintWidget paintWidget(this, QueryManager::instance()->getQueriesGui(), false /* no real widget - hidden */, false /* web */);

      // Copy all map settings
      paintWidget.copySettings(*mapWidget, dynamicFeatures /* deep */);

      // Copy visible rectangle
      paintWidget.copyView(*mapWidget);

      paintWidget.setActive(); // Activate painting
      paintWidget.setAvoidBlurredMap(false); // Not needed - done manually below

      QGuiApplication::setOverrideCursor(Qt::WaitCursor);

      // Prepare drawing by painting a dummy image - also resizes the widget
      paintWidget.prepareDraw(exportDialog.getSize());

      paintWidget.centerRectOnMapPrecise(mapWidget->getViewRect());

      // Zoom one step out to avoid blurry map
      if(exportDialog.isAvoidBlurredMap())
        paintWidget.adjustMapDistance();

      QGuiApplication::restoreOverrideCursor();

      // Create a progress dialog
      int numSeconds = 60;
      QString label = tr("Waiting up to %1 seconds for map download ...\n");
      QProgressDialog progress(label.arg(numSeconds), tr("&Ignore Downloads and Continue"), 0, numSeconds, this);
      progress.setWindowModality(Qt::WindowModal);
      progress.setMinimumDuration(0);
      progress.show();
      QApplication::processEvents();

      // Get download job information and update progress text
      int queuedJobs = -1, activeJobs = -1;
      connect(paintWidget.model()->downloadManager(), &HttpDownloadManager::progressChanged, this,
              [&progress, &queuedJobs, &activeJobs, &numSeconds, &label](int active, int queued) -> void
      {
        progress.setLabelText(label.arg(numSeconds) % tr("%1 downloads active and %2 downloads queued.").
                              arg(active).arg(queued));
        queuedJobs = queued;
        activeJobs = active;
      });

      // Loop until seconds are over
      for(int i = 0; i < numSeconds; i++)
      {
        progress.setValue(i);
        QApplication::processEvents();

        if(progress.wasCanceled() || paintWidget.renderStatus() == Marble::Complete || (queuedJobs == 0 && activeJobs == 0))
          break;

        QThread::sleep(1);
      }
      progress.setValue(numSeconds);

      // Now draw the actual image including navaids
      QGuiApplication::setOverrideCursor(Qt::WaitCursor);
      pixmap = paintWidget.getPixmap(exportDialog.getSize());
      QGuiApplication::restoreOverrideCursor();

      if(json != nullptr)
        // Create Avitab reference if needed
        *json = paintWidget.createAvitabJson();
    }

    PrintSupport::drawWatermark(QPoint(0, pixmap.height()), &pixmap);
    return true;
  }
  return false;
}

void MainWindow::mapSaveImage()
{
  QPixmap pixmap;
  if(createMapImage(pixmap, tr(" - Save Map as Image"), lnm::IMAGE_EXPORT_DIALOG, nullptr, true /* dynamicFeatures */))
  {
    int filterIndex = -1;

    QString imageFile = dialog->saveFileDialog(
      tr("Save Map as Image"),
      tr("JPG Image Files (*.jpg *.jpeg);;PNG Image Files (*.png);;BMP Image Files (*.bmp);;All Files (*)"),
      QString(), "MainWindow/MapSaveImage",
      atools::fs::FsPaths::getFilesPath(NavApp::getCurrentSimulatorDb()), tr("Little Navmap Map %1.jpg").
      arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss")),
      false /* dontComfirmOverwrite */,
      false /* autoNumber */,
      &filterIndex);

    if(!imageFile.isEmpty())
    {
      const char *format = nullptr;
      if(!imageFile.endsWith("jpg", Qt::CaseInsensitive) && !imageFile.endsWith("jpeg", Qt::CaseInsensitive) &&
         !imageFile.endsWith("png", Qt::CaseInsensitive) && !imageFile.endsWith("bmp", Qt::CaseInsensitive))
      {
        // Did not give file extension - check by looking at selected filter
        if(filterIndex == 0)
        {
          format = "jpg";
          imageFile.append(".jpg");
        }
        else if(filterIndex == 1)
        {
          format = "png";
          imageFile.append(".png");
        }
        else if(filterIndex == 2)
        {
          format = "bmp";
          imageFile.append(".bmp");
        }
      }

      if(!pixmap.save(imageFile, format, 95))
        atools::gui::Dialog::warning(this, tr("Error saving image.\n" "Only JPG, PNG and BMP are allowed."));
      else
        statusBar->setStatusMessage(tr("Map image saved."));
    }
  }
}

void MainWindow::mapSaveImageAviTab()
{
  if(mapWidget->projection() == Marble::Mercator)
  {
    QPixmap pixmap;
    QString json;
    if(createMapImage(pixmap, tr(" - Save Map as Image for AviTab"), lnm::IMAGE_EXPORT_AVITAB_DIALOG, &json, true /* dynamicFeatures */))
    {
      if(!json.isEmpty())
      {
        QString defaultFileName;

        if(routeController->getRouteConst().isEmpty())
          defaultFileName = tr("LittleNavmap_%1.png").arg(QDateTime::currentDateTime().toString("yyyyMMddHHmm"));
        else
          defaultFileName = NavApp::getRouteConst().buildDefaultFilenameShort("_", ".jpg");

        int filterIndex = -1;
        QString path = NavApp::getCurrentSimulatorBasePath() %
                       atools::SEP % "Resources" % atools::SEP % "plugins" % atools::SEP % "AviTab" %
                       atools::SEP % "MapTiles" % atools::SEP % "Mercator";

        QString imageFile = dialog->saveFileDialog(tr("Save Map as Image for AviTab"),
                                                   tr("PNG Image Files (*.png);;JPG Image Files (*.jpg *.jpeg);;All Files (*)"),
                                                   QString(), "MainWindow/MapSaveImageAviTab",
                                                   path, defaultFileName, false /* dontComfirmOverwrite */, false /* autoNumber */,
                                                   &filterIndex);

        if(!imageFile.isEmpty())
        {
          const char *format = nullptr;
          if(!imageFile.endsWith("jpg", Qt::CaseInsensitive) && !imageFile.endsWith("jpeg", Qt::CaseInsensitive) &&
             !imageFile.endsWith("png", Qt::CaseInsensitive))
          {
            // Did not give file extension - check by looking at selected filter
            if(filterIndex == 0)
            {
              format = "png";
              imageFile.append(".png");
            }
            else if(filterIndex == 1)
            {
              format = "jpg";
              imageFile.append(".jpg");
            }
          }

          if(!pixmap.save(imageFile, format, 95))
            atools::gui::Dialog::warning(this, tr("Error saving image.\n" "Only JPG and PNG are allowed."));
          else
          {
            QFile jsonFile(imageFile % ".json");
            if(jsonFile.open(QIODevice::WriteOnly | QIODevice::Text))
            {
              QTextStream stream(&jsonFile);
              stream << json.toUtf8();

              statusBar->setStatusMessage(tr("Map image saved."));
            }
            else
              atools::gui::ErrorHandler(this).handleIOError(jsonFile, tr("Error saving JSON."));
          }
        }
      }
      else
        atools::gui::Dialog::warning(this, tr("Map does not cover window.\n"
                                              "Ensure that the map fills the window completely."));
    }
  }
  else
    atools::gui::Dialog::warning(this, tr("You have to switch to the Mercator map projection before saving the image."));
}

void MainWindow::mapCopyToClipboard()
{
  QPixmap pixmap;
  if(createMapImage(pixmap, tr(" - Copy Map Image to Clipboard"), lnm::IMAGE_EXPORT_DIALOG, nullptr, true /* dynamicFeatures */))
  {
    // Copy formatted and plain text to clipboard
    QMimeData *data = new QMimeData;
    data->setImageData(pixmap);
    QGuiApplication::clipboard()->setMimeData(data);
    statusBar->setStatusMessage(tr("Map image copied to clipboard."));
  }
}

void MainWindow::sunShadingTimeChanged()
{
  qDebug() << Q_FUNC_INFO;

  if(ui->actionMapShowSunShadingRealTime->isChecked() || ui->actionMapShowSunShadingUserTime->isChecked())
    // User time defaults to current time until set
    mapWidget->setSunShadingDateTime(QDateTime::currentDateTimeUtc(), true /* force */);
  else if(ui->actionMapShowSunShadingSimulatorTime->isChecked())
  {
    // Simulator time checked
    if(!NavApp::isConnectedAndAircraft())
      // Use current time if not connected
      mapWidget->setSunShadingDateTime(QDateTime::currentDateTimeUtc(), true /* force */);
    // else - Updated by simDataChanged()
  }

  mapWidget->updateSunShadingOption();
}

void MainWindow::sunShadingTimeSet()
{
  qDebug() << Q_FUNC_INFO;

  // Initalize dialog with current time
  TimeDialog timeDialog(this, mapWidget->getSunShadingDateTime());
  timeDialog.exec();
}

void MainWindow::routeSelectionChanged(int, int)
{
  QList<int> result;
  routeController->getSelectedRouteLegs(result);
  mapWidget->changeRouteHighlights(result);
  updateHighlightActionStates();
}

void MainWindow::procedureSelected(const proc::MapProcedureRef& ref)
{
  proceduresSelectedInternal({ref}, false /* previewAll */);
}

void MainWindow::proceduresSelected(const QList<proc::MapProcedureRef>& refs)
{
  proceduresSelectedInternal(refs, true /* previewAll */);
}

void MainWindow::proceduresSelectedInternal(const QList<proc::MapProcedureRef>& refs, bool previewAll)
{
  QList<proc::MapProcedureLegs> procedures;
  ProcedureQuery *procedureQuery = QueryManager::instance()->getQueriesGui()->getProcedureQuery();

  if(previewAll)
    // Loading might take longer for some airports
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);

  for(const proc::MapProcedureRef& ref: refs)
  {
#ifdef DEBUG_INFORMATION
    qDebug() << Q_FUNC_INFO << "approachId" << ref.procedureId << "transitionId" << ref.transitionId << "legId" << ref.legId;
#endif

    map::MapAirport airport = QueryManager::instance()->getQueriesGui()->getAirportQueryNav()->getAirportById(ref.airportId);

    if(refs.isEmpty())
    {
      if(previewAll)
        // Mulit preview for all procedures of an airport
        mapWidget->changeProcedureHighlights(QList<proc::MapProcedureLegs>());
      else
        // Single procedure selection by user
        mapWidget->changeProcedureHighlight(proc::MapProcedureLegs());
    }
    else
    {
      if(ref.hasProcedureAndTransitionIds())
      {
        // Load transition including approach
        const proc::MapProcedureLegs *legs = procedureQuery->getTransitionLegs(airport, ref.transitionId);
        if(legs != nullptr)
          procedures.append(*legs);
        else
          qWarning() << "Transition not found" << ref.transitionId;
      }
      else if(ref.hasProcedureOnlyIds())
      {
        proc::MapProcedureRef curRef;
        if(!previewAll)
          // Only one procedure in preview - try to keep transition if user moved selection to approach leg
          curRef = mapWidget->getProcedureHighlight().ref;

        if(ref.airportId == curRef.airportId && ref.procedureId == curRef.procedureId &&
           !ref.hasTransitionId() && curRef.hasTransitionId() && ref.isLeg())
        {
          // Approach leg selected - keep preview of current transition
          proc::MapProcedureRef r = ref;
          r.transitionId = curRef.transitionId;
          const proc::MapProcedureLegs *legs = procedureQuery->getTransitionLegs(airport, r.transitionId);
          if(legs != nullptr)
            procedures.append(*legs);
          else
            qWarning() << "Transition not found" << r.transitionId;
        }
        else
        {
          const proc::MapProcedureLegs *legs = procedureQuery->getProcedureLegs(airport, ref.procedureId);
          if(legs != nullptr)
            procedures.append(*legs);
          else
            qWarning() << "Approach not found" << ref.procedureId;
        }
      }
    }
  }

  if(!procedures.isEmpty())
  {
    if(!previewAll)
      // Use  default color
      procedures[0].previewColor = mapcolors::highlightProcedureColor;
    else
    {
      // Use color palette for multi preview
      for(int i = 0; i < procedures.size(); i++)
        procedures[i].previewColor = mapcolors::highlightProcedureColorTable[i % mapcolors::highlightProcedureColorTable.size()];
    }
  }

  if(previewAll)
    mapWidget->changeProcedureHighlights(procedures);
  else
    mapWidget->changeProcedureHighlight(procedures.value(0));

  if(previewAll)
    QGuiApplication::restoreOverrideCursor();

  updateHighlightActionStates();
}

void MainWindow::procedureLegSelected(const proc::MapProcedureRef& ref)
{
  Queries *queries = QueryManager::instance()->getQueriesGui();
  const proc::MapProcedureLeg *leg = nullptr;

#ifdef DEBUG_INFORMATION
  qDebug() << Q_FUNC_INFO << "approachId" << ref.procedureId << "transitionId" << ref.transitionId << "legId" << ref.legId;
#endif

  if(ref.legId != -1)
  {
    map::MapAirport airport = queries->getAirportQueryNav()->getAirportById(ref.airportId);
    ProcedureQuery *procedureQuery = queries->getProcedureQuery();

    if(ref.transitionId != -1)
      leg = procedureQuery->getTransitionLeg(airport, ref.legId);
    else
      leg = procedureQuery->getProcedureLeg(airport, ref.procedureId, ref.legId);
  }

  if(leg != nullptr)
    mapWidget->changeProcedureLegHighlight(*leg);
  else
    mapWidget->changeProcedureLegHighlight(proc::MapProcedureLeg());

  updateHighlightActionStates();
}

void MainWindow::updateAirspaceTypes(const map::MapAirspaceFilter& filter)
{
  mapWidget->setShowMapAirspaces(filter);
  mapWidget->updateMapObjectsShown();
}

void MainWindow::updateAirspaceSources()
{
  mapWidget->setShowMapAirspaces(mapWidget->getShownAirspaces());
  mapWidget->updateMapObjectsShown();
}

void MainWindow::resetMapObjectsShown()
{
  qDebug() << Q_FUNC_INFO;

  mapWidget->resetSettingActionsToDefault();
  mapWidget->resetSettingsToDefault();

  mapThemeHandler->resetToDefault();
  windReporter->resetSettingsToDefault();

  NavApp::getUserdataController()->resetSettingsToDefault();
  NavApp::getAirspaceController()->resetSettingsToDefault();
  NavApp::getMapMarkHandler()->resetSettingsToDefault();
  NavApp::getMapAirportHandler()->resetSettingsToDefault();
  NavApp::getMapDetailHandler()->defaultMapDetail();

  mapWidget->updateMapObjectsShown();

  mapWidget->update();
  profileWidget->update();

  statusBar->setStatusMessage(tr("Map settings reset."));
}

void MainWindow::updateMapObjectsShown()
{
  mapWidget->updateMapObjectsShown();
  profileWidget->update();
  updateActionStates();
}

void MainWindow::updateMapObjectsShownMap()
{
  mapWidget->updateMapObjectsShown();
  updateActionStates();
}

void MainWindow::updateMapHistoryActions(int minIndex, int curIndex, int maxIndex)
{
  ui->actionMapBack->setEnabled(curIndex > minIndex);
  ui->actionMapNext->setEnabled(curIndex < maxIndex);
}

void MainWindow::openOptionsDialog()
{
#if defined(Q_OS_MACOS)
  if(QApplication::activeModalWidget() != nullptr)
  {
    atools::gui::Dialog::warning(this, tr("Close other dialog boxes before opening preferences"));
    return;
  }
#endif

  if(optionsDialog->isVisible())
  {
    optionsDialog->activateWindow();
    optionsDialog->setFocus();
  }
  else
  {
    setStayOnTop(optionsDialog);

    // Add to dock handler to enable auto raise and closing on exit
    // Needs late registration since constructed too early
    registerDialogInDockHandler(optionsDialog); // unregistered in destructor
    NavApp::applyStyleSheet(optionsDialog);

    optionsDialog->show();
  }
}

void MainWindow::registerDialogInDockHandler(QDialog *dialogWidget)
{
  dockHandler->registerDialog(dialogWidget);
}

void MainWindow::unregisterDialogInDockHandler(QDialog *dialogWidget)
{
  dockHandler->unregisterDialog(dialogWidget);
}

void MainWindow::resetMessages()
{
  QMessageBox::StandardButton result = dialog->question(tr("This causes all message dialogs that were deactivated with the\n"
                                                           "\"Do not show again\"\n"
                                                           "button to be displayed again.\n\n"
                                                           "Reset all messages to show up again now?"),
                                                        QMessageBox::Yes | QMessageBox::No | QMessageBox::Help, QMessageBox::No);
  if(result == QMessageBox::Yes)
  {
    messages::resetAllMessages();
    statusBar->setStatusMessage(tr("All message dialogs reset."));
  }
  else if(result == QMessageBox::Help)
    atools::gui::HelpHandler::openHelpUrlWeb(this, lnm::helpOnlineUrl % "MENUS.html#reset-all-messages", lnm::helpLanguageOnline());
}

void MainWindow::showEvent(QShowEvent *event)
{
  // Call hierarchy on startup =========================================================================
  //
  // 1. showEvent(QShowEvent *event) -> emit windowShown() -> Qt::QueuedConnection -> mainWindowShown()
  // 2. mainWindowShown() -> QTimer::singleShot(timeout1, this, &restoreMainWindowLayoutInitial)
  // 3. restoreMainWindowLayoutInitial() -> restoreMainWindowLayout() -> QTimer::singleShot(timeout2, this, &restoreMainWindowLayoutFinal)
  // 4. restoreMainWindowLayoutFinal() -> restoreMainWindowLayout() -> QTimer::singleShot(1000, this, &mainWindowShownDelayed)
  // 5. mainWindowShownDelayed() Does all checks and dialog windows

  if(firstStart)
  {
    Application::showSplashScreenMessage(tr("Showing main window ... "));
    emit windowShown(); // calls mainWindowShown() below via Qt::QueuedConnection
    firstStart = false;
  }

  event->ignore();
}

void MainWindow::mainWindowShown()
{
  qDebug() << Q_FUNC_INFO << "enter";

  // Hide splash once main window is shown
  NavApp::finishSplashScreen(this);

  // Emit program wide font change signal again to update all widgets
  if(fontChangedFromDefault)
    emit Application::applicationInstance()->fontChanged(QGuiApplication::font());

  // Set empty to disable arbitrary messages from map view changes
  statusBar->setStatusMessage(QString());

  // Enable dock handler
  dockHandler->setHandleDockViews(true);

  qDebug() << Q_FUNC_INFO << "UI font" << font();

  // Postpone loading of KML etc. until now when everything is set up
  mapWidget->mainWindowShown();

  NavApp::logDatabaseMeta();

  statusBar->renderStatusUpdateLabel(Marble::Complete, true /* forceUpdate */);

  // Restore window state in main event loop after constructor is finished
  // This is the first shot to adjust the main window size
  int timeout1 = Settings::instance().getAndStoreValue("Options/LoadLayoutTimeout1", 10).toInt();
  if(timeout1 > 0)
    QTimer::singleShot(timeout1, this, &MainWindow::restoreMainWindowLayoutInitial);

  // Log screen information ==============
  const QList<QScreen *> screens = QGuiApplication::screens();
  for(QScreen *screen : screens)
    qDebug() << Q_FUNC_INFO
             << (screen == QGuiApplication::primaryScreen() ? "Primary Screen" : "Screen")
             << "name" << screen->name() << "model" << screen->model() << "manufacturer" << screen->manufacturer()
             << "geo" << screen->geometry() << "available geo" << screen->availableGeometry()
             << "available virtual geo" << screen->availableVirtualGeometry();

  qDebug() << Q_FUNC_INFO << "leave";
}

void MainWindow::restoreMainWindowLayoutInitial()
{
  qDebug() << Q_FUNC_INFO;
  startupWaitDialog = new atools::gui::SimpleWaitDialogWidget(this, tr("Applying layout ..."));
  restoreMainWindowLayout();
  atools::gui::setWidgetAndIconSize(widgetsToResize, NavApp::getMinButtonSize());

  // Restore window state in main event loop after constructor is finished
  // Second shot to arrange the dock window layout
  int timeout2 = Settings::instance().getAndStoreValue("Options/LoadLayoutTimeout2", 500).toInt();
  if(timeout2 > 0)
    QTimer::singleShot(timeout2, this, &MainWindow::restoreMainWindowLayoutFinal);
}

void MainWindow::restoreMainWindowLayoutFinal()
{
  qDebug() << Q_FUNC_INFO;
  restoreMainWindowLayout();
  Application::closeSplashScreen();

  if(!Settings::instance().valueBool(lnm::OPTIONS_MAP_OVERLAY_CORRECTED, false))
  {
    Settings::instance().setValue(lnm::OPTIONS_MAP_OVERLAY_CORRECTED, true);
    QTimer::singleShot(100, mapWidget, &MapWidget::correctOverlayPositions);
  }

  ATOOLS_DELETE_LOG(startupWaitDialog);

  // Do delayed dock window formatting and fullscreen state after widget layout is done ================================
  QTimer::singleShot(100, this, &MainWindow::mainWindowShownDelayed);

  statusBar->setStatusMessage(tr("Started."));
}

void MainWindow::mainWindowShownDelayed()
{
  qDebug() << Q_FUNC_INFO << "enter";

  Settings& settings = Settings::instance();

  // Center flight plan after loading - do this delayed to consider window size changes
  const OptionData& optionData = OptionData::instance();
  if(optionData.getFlags().testFlag(opts::STARTUP_SHOW_ROUTE) && !NavApp::isRouteEmpty())
    NavApp::getMapPaintWidgetGui()->showRect(routeController->getBoundingRect(), false);

  bool firstStartup = settings.valueBool(lnm::MAINWINDOW_FIRSTAPPLICATIONSTART, true);

  // Set window flag
  stayOnTop();

  if(Application::getStartupOptions().contains(lnm::STARTUP_RESET_LAYOUT))
  {
    qDebug() << Q_FUNC_INFO << "resetWindowLayout";
    resetWindowLayoutInternal();
  }

  // Raise all floating docks and focus map widget
  raiseFloatingWindows();

  // Initialize late to avoid multiple updates
  profileWidget->mainWindowShown();

  // Set theme later to avoid window jumping when loading offline themes - no theme results in blank window
  // Sets status messages - overwrite with "Started" below
  mapThemeHandler->changeMapTheme();
  mapThemeHandler->changeMapProjection();
  mapWidget->showSavedPosOnStartup();

  if(migrate::getOptionsVersion().isValid() && migrate::getOptionsVersion() <= atools::util::Version("3.0.9"))
  {
    qDebug() << Q_FUNC_INFO << "Fixing status bar visibility";
    ui->statusBar->setVisible(true);
  }

  ui->actionShowStatusbar->blockSignals(true);
  ui->actionShowStatusbar->setChecked(!ui->statusBar->isHidden());
  ui->actionShowStatusbar->blockSignals(false);

  // Attempt to restore splitter after first start
  profileWidget->restoreSplitter();

  NavApp::setMainWindowVisible();

  // Draw map ============================================================================
  // Map widget draws gray rectangle until main window is visible
  mapWidget->update();

  // Start weather downloads
  weatherUpdateTimeout();

  // Update the weather every 15 seconds if connected
  weatherUpdateTimer.setInterval(Settings::instance().getAndStoreValue(lnm::OPTIONS_WEATHER_UPDATE_RATE_SIM, 15000).toInt());
  weatherUpdateTimer.start();

  autoSaveTrailTimer.setInterval(OptionData::instance().getAircraftTrailSaveMinutes() * 60 * 1000);
  autoSaveTrailTimer.start();

  optionsDialog->checkOfficialOnlineUrls();

  // Start regular download of online network files
  NavApp::getOnlinedataController()->startProcessing();

  // Start webserver ========================================================
  if(ui->actionRunWebserver->isChecked())
  {
    NavApp::getWebController()->startServer();
    updateMapKeys(); // Update API keys and theme dir in web map widget
  }
  webserverStatusChanged(NavApp::isWebControllerRunning());

  // Show a warning if SSL was not intiaized properly.
  if(!QSslSocket::supportsSsl())
    dialog->showWarnMsgBox(lnm::ACTIONS_SHOW_SSL_FAILED, tr("<p>Error initializing SSL subsystem.</p>"
                                                              "<p>The program will not be able to use encrypted network connections<br/>"
                                                              "(i.e. HTTPS) that are needed to check for updates or<br/>"
                                                              "to load online maps.</p>"),
                           tr("Do not &show this dialog again."));

  // Need to open dialogs here since main window might reopen earlier when initializing thus putting dialogs into back
  // This shows a warning dialog if failing - start it later within the event loop to avoid a freeze
  NavApp::showElevationProviderErrors();

  // Show a warning if map theme folders do not exist
  MapThemeHandler::validateMapThemeDirectories(this);
  mapThemeHandler->showThemeLoadingErrors();

  warnTrailPoints(0, true /* doNotShowAgain */);

  // Check for missing simulators and databases ====================================================
  DatabaseManager *databaseManager = NavApp::getDatabaseManager();
  if(!databaseManager->hasSimulatorDatabases() && !databaseManager->hasInstalledSimulators())
  {
    // No databases and no simulators - show a message dialog
    QString message = tr("<p>Could not find a simulator installation on this computer. Also, no scenery library databases were found.</p>"
                           "<p>You can copy a Little Navmap scenery library database from another computer "
                             "if you wish to run this Little Navmap instance on a remote across a network.</p>");

    QUrl url = atools::gui::HelpHandler::getHelpUrlWeb(lnm::helpOnlineUrl % "NETWORK.html", lnm::helpLanguageOnline());
    message.append(tr("<p><a href=\"%1\">Click here for more information in the Little Navmap online manual</a></p>").arg(url.toString()));

    dialog->showInfoMsgBox(lnm::ACTIONS_SHOW_MISSING_SIMULATORS, message, tr("Do not &show this dialog again."));
  } // else have databases do nothing

#ifdef Q_OS_MACOS
  // Check for Apple translocation sandbox ===========================================================
  // "/private/var/folders/d9/sgXXXX0000gn/T/AppTranslocation/DDBXXXEA/d/Little Navmap.app/Contents/MacOS/littlenavmap"
  if(QCoreApplication::applicationFilePath().contains("AppTranslocation"))
  {
    QString message = tr("<p><b>Little Navmap seems to be running in the Apple translocation sandbox.<br/>"
                         "This severely limits the program's functionality.</b></p>"
                         "<p>Download Little Navmap again, extract it <i>outside</i> the folder \"Downloads\" and run it again.</p>"
                           "<p>Also have a look at the link below for more information how to remove the Apple quarantine flag.</p>");

    // https://www.littlenavmap.org/manuals/littlenavmap/release/latest/en/INSTALLATION.html#macos
    QUrl url = atools::gui::HelpHandler::getHelpUrlWeb(lnm::helpOnlineUrl % "INSTALLATION.html#macos", lnm::helpLanguageOnline());
    message.append(tr("<p><a href=\"%1\">Click here for more information in the Little Navmap online manual</a></p>").arg(url.toString()));

    dialog->showWarnMsgBox(lnm::ACTIONS_SHOW_APPLE_TRANSLOCATION, message, tr("Do not &show this dialog again."));
  }
#endif

  // Version change actions ====================================================
  // Show changelog if not done before ===========================
  QStringList versionsUsed = settings.valueStrList(lnm::OPTIONS_VERSIONS_USED);
  if(!versionsUsed.contains(QApplication::applicationVersion()))
  {
    versionsUsed.append(QApplication::applicationVersion());
    settings.setValue(lnm::OPTIONS_VERSIONS_USED, versionsUsed);

    // Open online changelog for this version on Github
    showChangelogOnline();
  }

  // First installation actions ====================================================

#ifdef DEBUG_INFORMATION_NO_STARTUP_MESSAGES
  if(false)
#else
  if(firstStartup)
#endif
  {
    settings.setValue(lnm::MAINWINDOW_FIRSTAPPLICATIONSTART, false);

    QString text = tr("<html>"
                        "<head><style>body { font-size: large; }</style></head>"
                          "<body>"
                            "<h2>Welcome to Little Navmap</h2>"
                              "<p>This seems to be the first time you are installing the program.</p>"
                                "<p>In the following several dialog windows and a web page will<br/>"
                                "open to guide you through the first steps:</p>"
                                "<ol>"
                                  "<li>Web page in the online user manual showing<br/>"
                                  "important information for first time users.</li>"
                                  "<li>A dialog window which allows to create a<br/>"
                                  "directory structure to save your files.<br/>"
                                  "You can do this later in menu \"Tools\" -> \"Create Directory Structure\".<br/>"
                                  "This step is optional.</li>"
                                  "<li>The dialog window \"Load Scenery Library\" opens to load the<br/>"
                                  "simulator scenery into the Little Navmap database.<br/>"
                                  "This process runs in the background.<br/>"
                                  "You can start this manually in the menu<br/>"
                                  "\"Scenery Library\" -> \"Load Scenery Library\".</li>"
                                  "<li>The connection dialog window opens allowing to attach Little Navmap<br/>"
                                  "to a simulator while flying.<br/>"
                                  "Do this manually in menu \"Tools\" -> \"Connect to Flight Simulator\".</li>"
                                "</ol>"
                                "<p>You can also skip all these steps and run them later.</p>"
                                  "<p>See the help menu to access the online user manual and tutorials.</p>"
                                  "</body>"
                                "</html>");

    int retval = atools::gui::Dialog::information(this, text, QMessageBox::Ok, QMessageBox::Cancel);

    if(retval == QMessageBox::Ok)
    {
      // Open a start page in the web browser ============================
      HelpHandler::openHelpUrlWeb(this, lnm::helpOnlineStartUrl, lnm::helpLanguageOnline());

      // Create recommended folder structure if user confirms =========================================
      runDirTool(false /* manual */);

      // Show the scenery database dialog on first start
      if(databaseManager->hasInstalledSimulators())
      {
        // Found simulators let the user create new databases
        databaseManager->loadScenery();

        // Open connection dialog ============================
        NavApp::getConnectClient()->connectToServerDialog();
      }
      // else warning was already shown above
    }
  }
  else if(databasesErased)
  {
    databasesErased = false;
    // Databases were removed - show dialog
    if(databaseManager->hasInstalledSimulators())
      databaseManager->loadScenery();
  }
  else
  {
    // Show donation dialog if not first start and if the version is neither beta nor development
#ifndef DEBUG_INFORMATION_NO_DONATION_REMINDER
    if(atools::util::Version(Application::applicationVersion()).isStable())
#endif
    {
      // Check if it is time to show a new note
      qint64 timestampSeconds = settings.valueLongLong(lnm::OPTIONS_DONATION_TIMESTAMP_SEC, 0LL);
      if(QDateTime::currentSecsSinceEpoch() > timestampSeconds + DONATION_TIMEOUT_SECONDS)
      {
        QString text = tr("<p style=\"font-size: large; font-weight: 900;\">"
                            "Donate to keep Little Navmap running!</p>"
                            "<p style=\"font-size: medium; font-weight: 700;\">"
                              "If Little Navmap has guided you through more flights than you can count, "
                              "maybe it is time to return a small favor. "
                              "Donate a bit and help Little Navmap stay airborne!</p>"
                              "<p style=\"font-size: medium; font-weight: 700;\">"
                                "Already donated?<br/>"
                                "Just ignore this, feel proud and press \"Do not show this again for a while\".</p>"
                                "<p style=\"font-size: medium; font-weight: 700;\">"
                                  "<a href=\"%1\">Click here to go to the donations page</a></p>").arg(lnm::helpDonateUrl);
        Application::closeSplashScreen();

        QMessageBox box(QMessageBox::Information, QCoreApplication::applicationName(), text, QMessageBox::Ok, this);
        box.setIconPixmap(QIcon(":/littlenavmap/resources/icons/donate.svg").pixmap(QSize(NavApp::getMinButtonSize() * 4)));
        box.setDefaultButton(QMessageBox::Ok);
        box.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
        box.setWindowModality(Qt::ApplicationModal);
        box.setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
        box.setCheckBox(new QCheckBox(tr("&Do not show this again for a while"), &box));
        box.exec();

        if(box.checkBox()->isChecked())
          // Hide for half a year
          settings.setValue(lnm::OPTIONS_DONATION_TIMESTAMP_SEC, QDateTime::currentSecsSinceEpoch());
      }
    }

    // Show note about bad online elevation data but not at first start
    NavApp::getElevationProvider()->showOnlineNote();
  }

  // Checks if version of current database is smaller than application database version and shows a warning dialog if it is
  if(!firstStartup)
    databaseManager->checkCurrentDatabase();

  statusBar->printDebugInformation();

  // Log startup time
  Application::setStartupFinished(Q_FUNC_INFO);

  mapWidget->printMapTypesToLog();

  // ========================================================================================
  // Initialize all late after reopening main window =======================================
  NavApp::getConnectClient()->tryConnectOnStartup();

  // Update the information display later delayed to avoid long loading times due to weather timeout
  QTimer::singleShot(100, infoController, &InfoController::restoreInformation);

  if(ui->actionRouteDownloadTracks->isChecked())
    QTimer::singleShot(1000, NavApp::getTrackController(), &TrackController::startDownloadStartup);

  // Check for updates once main window is visible
  NavApp::checkForUpdates(optionData.getUpdateChannels(), false /* manual */, true /* startup */, false /* forceDebug */);

  // Delay shutdown in closeEvent() if timer is still active to
  // avoid dead locks in Marble while it is still loading files
  shutdownDelayTimer.setSingleShot(true);
  shutdownDelayTimer.setInterval(SHUTDOWN_DELAY_PERIOD_MS);
  shutdownDelayTimer.start();

  qDebug() << Q_FUNC_INFO << "leave";
}

void MainWindow::loadLayoutDelayed(const QString& filename)
{
  qDebug() << Q_FUNC_INFO << filename;
  Application::showSplashScreenMessage(tr("Loading layout ... "));

  try
  {
    if(dockHandler->loadWindowState(filename, true /* allowUndockCentral */, layoutWarnText))
      dockHandler->currentStateToWindow();
  }
  catch(atools::Exception& e)
  {
    atools::gui::ErrorHandler(this).handleException(e);
  }
}

void MainWindow::loadWindowState()
{
  // Apply layout again to avoid issues with formatting
  if(!dockHandler->isFullScreen())
    dockHandler->normalStateToWindow();
  else
  {
    // Started with normal screen layout but was saved as fullscreen - restore full now
    // Switch to fullscreen now after applying normal layout to avoid a distorted layout
    dockHandler->fullscreenStateToWindow();

    // Hide the map window title bar
    ui->dockWidgetMap->setTitleBarWidget(new QWidget(ui->dockWidgetMap));

    // Update action
    ui->actionShowFullscreenMap->blockSignals(true);
    ui->actionShowFullscreenMap->setChecked(dockHandler->isFullScreen());
    ui->actionShowFullscreenMap->blockSignals(false);

    mapWidget->addFullScreenExitButton();
    mapWidget->setFocus();
  }
}

void MainWindow::runDirToolManual()
{
  runDirTool(true /* manual */);
}

void MainWindow::installXpconnect()
{
  XpconnectInstaller installer(this);
  if(installer.install())
  {
    dialog->information(tr("Little Xpconnect successfully installed."));
    statusBar->setStatusMessage(tr("Little Xpconnect installed."));
  }
}

void MainWindow::runDirTool(bool manual)
{
  bool alreadyComplete, created;
  DirTool dirTool(this, atools::documentsDir(), QCoreApplication::applicationName(), lnm::ACTIONS_SHOW_INSTALL_DIRS);
  dirTool.runIfMissing(manual, alreadyComplete, created);

  qDebug() << Q_FUNC_INFO << "alreadyComplete" << alreadyComplete << "manual" << manual << "created" << created;

  if(alreadyComplete && manual && !created)
  {
    atools::gui::MessageBox box(this);
    box.setIcon(QMessageBox::Information);
    QString displayPath(atools::nativeCleanPath(dirTool.getApplicationDir()));
    box.setMessage(tr("<p>Directory structure for Little Navmap files is already complete.</p>"
                        "The base directory is<br/>"
                        "%1<br/>(click to open)<br/>").
                   arg(atools::util::HtmlBuilder::aFilePath(displayPath, atools::util::html::NOBR_WHITESPACE)));
    box.exec();
  }
}

void MainWindow::exitFullScreenPressed()
{
  qDebug() << Q_FUNC_INFO;

  // Let the action pass a signal to toggle fs off
  ui->actionShowFullscreenMap->setChecked(false);
}

bool MainWindow::isFullScreen() const
{
  return dockHandler->isFullScreen();
}

void MainWindow::fullScreenOn()
{
  qDebug() << Q_FUNC_INFO << "setFullScreenOn";

  // Hide toolbars and docks initially - user can open again if needed and state is saved then
  dockHandler->setFullScreenOn(atools::gui::HIDE_TOOLBARS | atools::gui::HIDE_DOCKS, ui->dockWidgetMap);

  // Add a dummy widget to erase the title bar if map is inside a dock widget
  ui->dockWidgetMap->setTitleBarWidget(new QWidget(ui->dockWidgetMap));

  mapWidget->addFullScreenExitButton();
  mapWidget->setFocus();
  ui->actionShowStatusbar->blockSignals(true);
  ui->actionShowStatusbar->setChecked(!ui->statusBar->isHidden());
  ui->actionShowStatusbar->blockSignals(false);
}

void MainWindow::fullScreenOff()
{
  qDebug() << Q_FUNC_INFO << "setFullScreenOff";
  mapWidget->removeFullScreenExitButton();

  dockHandler->setFullScreenOff();

  // Delete dummy widget to restore title bar
  QWidget *oldTitleBar = ui->dockWidgetMap->titleBarWidget();
  ui->dockWidgetMap->setTitleBarWidget(nullptr);
  delete oldTitleBar;

  ui->actionShowStatusbar->blockSignals(true);
  ui->actionShowStatusbar->setChecked(!ui->statusBar->isHidden());
  ui->actionShowStatusbar->blockSignals(false);
}

void MainWindow::fullScreenMapToggle()
{
  if(ui->actionShowFullscreenMap->isChecked())
    fullScreenOn();
  else
    fullScreenOff();
}

void MainWindow::setStayOnTop(QWidget *widget)
{
  dockHandler->setStayOnTop(widget, ui->actionWindowStayOnTop->isChecked());
}

void MainWindow::setLnmplnExportDir(const QString& dir)
{
  routeExport->setLnmplnExportDir(dir);
}

void MainWindow::stayOnTop()
{
  qDebug() << Q_FUNC_INFO;

  bool onTop = ui->actionWindowStayOnTop->isChecked();
  dockHandler->setStayOnTop(marbleAboutDialog, onTop);
  dockHandler->setStayOnTop(optionsDialog, onTop);
  dockHandler->setStayOnTopDialogs(onTop);
  dockHandler->setStayOnTopMain(onTop);
}

void MainWindow::allowMovingWindows()
{
  qDebug() << Q_FUNC_INFO;
  dockHandler->setMovingAllowed(ui->actionShowAllowMoving->isChecked());

  // Undockable map widget is not registered in handler
  dockHandler->setMovingAllowed(ui->dockWidgetMap, ui->actionShowAllowMoving->isChecked());
}

void MainWindow::windowFrameDocking()
{
  // qDebug() << Q_FUNC_INFO;
  // dockHandler->setWindowFrame(ui->actionDockWindowsNormalFrame->isChecked());
  // if(OptionData::instance().getFlags2().testFlag(opts2::MAP_ALLOW_UNDOCK))
  //// Undockable map widget is not registered in handler
  // dockHandler->setDockWindowFrame(ui->dockWidgetMap, ui->actionDockWindowsNormalFrame->isChecked());
}

void MainWindow::allowDockingWindows()
{
  qDebug() << Q_FUNC_INFO;
  dockHandler->setDockingAllowed(ui->actionShowAllowDocking->isChecked());

  // Undockable map widget is not registered in handler
  dockHandler->setDockingAllowed(ui->dockWidgetMap, ui->actionShowAllowDocking->isChecked());
}

void MainWindow::hideTitleBar()
{
  qDebug() << Q_FUNC_INFO;
  dockHandler->setHideTitleBar(!ui->actionShowWindowTitleBar->isChecked());

  // Undockable map widget is not registered in handler
  dockHandler->setHideTitleBar(ui->dockWidgetMap, !ui->actionShowWindowTitleBar->isChecked());
}

void MainWindow::mapDockVisibilityChanged(bool visible)
{
  // Map widget changed visbility
  if(!NavApp::isCloseCalled())
    dockHandler->setDockWindowFrame(ui->dockWidgetMap, dockHandler->getWindowFrame() && visible);
}

void MainWindow::mapDockTopLevelChanged(bool topLevel)
{
  // Map widget changed floating state
  if(!NavApp::isCloseCalled())
    dockHandler->setHideTitleBar(ui->dockWidgetMap, dockHandler->getHideTitleBar() && !topLevel);
}

void MainWindow::raiseFloatingWindows()
{
  qDebug() << Q_FUNC_INFO;
  dockHandler->raiseWindows();

  // Map window is not registered in dockHandler
  dockHandler->raiseFloatingDockWidget(ui->dockWidgetMap);

  // Avoid having random widget focus
  mapWidget->setFocus();
}

void MainWindow::updateOnlineActionStates()
{
  ui->actionViewAirspaceSrcOnline->setEnabled(NavApp::isOnlineNetworkActive());
}

void MainWindow::updateMarkActionStates()
{
  const MapMarkers *markers = mapWidget->getMapMarkers();
  ui->actionMapHideAllDistanceMarkers->setEnabled(markers->hasDistanceMarkers());
  ui->actionMapHideAllRangeRings->setEnabled(markers->hasRangeMarkers());
  ui->actionMapHideAllPatterns->setEnabled(markers->hasPatternMarkers());
  ui->actionMapHideAllMsa->setEnabled(markers->hasMsaMarkers());
  ui->actionMapHideAllHoldings->setEnabled(markers->hasHoldingMarkers());
  ui->actionMapHideAllMarkers->setEnabled(markers->hasAnyMarkers());
  ui->actionMapSaveMarkers->setEnabled(markers->hasAnyMarkers());
}

void MainWindow::updateHighlightActionStates()
{
  ui->actionMapClearAllHighlights->setEnabled(mapWidget->hasHighlights() || searchController->hasSelection() ||
                                              routeController->hasTableSelection());
}

void MainWindow::updateActionStates()
{
#ifdef DEBUG_INFORMATION
  qDebug() << Q_FUNC_INFO;
#endif

  if(Application::isShuttingDown())
    return;

  bool hasAnyMapMarkers = mapWidget->hasAnyMapMarkers();
  bool hasUserdata = NavApp::getUserdataController()->hasUserdata();

  ui->actionUserdataCleanup->setEnabled(hasUserdata);
  ui->actionUserdataExportCsv->setEnabled(hasUserdata);
  ui->actionUserdataExportUserfixDat->setEnabled(hasUserdata);
  ui->actionUserdataExportGarminGTN->setEnabled(hasUserdata);
  ui->actionUserdataExportXmlBgl->setEnabled(hasUserdata);

  bool hasLogdata = NavApp::getLogdataController()->hasLogdata();
  ui->actionLogdataCleanup->setEnabled(hasLogdata);
  ui->actionLogdataExportCsv->setEnabled(hasLogdata);

  ui->actionClearKml->setEnabled(!mapWidget->getKmlFiles().isEmpty());

  // Enable MORA button depending on available data
  ui->actionMapShowMinimumAltitude->setEnabled(NavApp::isMoraAvailable());

  const Queries *queries = QueryManager::instance()->getQueriesGui();
  ui->actionMapShowGls->setEnabled(queries->isGlsAvailable());
  ui->actionMapShowHolding->setEnabled(queries->isHoldingsAvailable());
  ui->actionMapShowAirportMsa->setEnabled(queries->isAirportMsaAvailable());

  const Route& route = NavApp::getRouteConst();
  bool hasFlightplan = !route.isFlightplanEmpty();
  bool hasTrack = !NavApp::isAircraftTrailEmpty();
  ui->actionRouteAppend->setEnabled(hasFlightplan);
  ui->actionRouteSave->setEnabled(hasFlightplan /* && routeController->hasChanged()*/);
  ui->actionRouteSaveAs->setEnabled(hasFlightplan);
  ui->actionRouteSaveAsFlightGear->setEnabled(hasFlightplan);
  ui->actionRouteSaveAsFms11->setEnabled(hasFlightplan);
  ui->actionRouteSaveAsPln->setEnabled(hasFlightplan);
  ui->actionRouteSaveAsPlnMsfs->setEnabled(hasFlightplan);
  ui->actionRouteSaveAsPlnMsfs24->setEnabled(hasFlightplan);
  ui->actionSaveAircraftTrailToGPX->setEnabled(hasFlightplan || hasTrack);
  ui->actionRouteSaveAsHtml->setEnabled(hasFlightplan);
  ui->actionRouteSaveAsCsv->setEnabled(hasFlightplan);
  ui->actionRouteSaveAll->setEnabled(hasFlightplan && routeExport->hasSelected());
  ui->actionRouteSendToSimBrief->setEnabled(hasFlightplan);

  ui->actionRouteSaveAsVfp->setEnabled(hasFlightplan);
  ui->actionRouteSaveAsIvap->setEnabled(hasFlightplan);
  ui->actionRouteSaveAsXIvap->setEnabled(hasFlightplan);
  ui->actionRouteShowSkyVector->setEnabled(hasFlightplan);

  ui->actionRouteCenter->setEnabled(hasFlightplan);
  ui->actionRouteSelectParking->setEnabled(route.hasValidDeparture());
  ui->actionMapShowRoute->setEnabled(true);
  ui->actionMapShowTocTod->setEnabled(true);
  ui->actionMapShowAlternate->setEnabled(ui->actionMapShowRoute->isChecked());
  ui->actionInfoApproachShowMissedAppr->setEnabled(ui->actionMapShowRoute->isChecked());
  ui->actionMapDragAndDropEditMode->setEnabled(hasFlightplan || hasUserdata || hasAnyMapMarkers);
  ui->actionPrintFlightplan->setEnabled(hasFlightplan);
  ui->actionRouteCopyString->setEnabled(hasFlightplan);
  ui->actionRouteAdjustAltitude->setEnabled(hasFlightplan);

  bool hasTracks = NavApp::hasTracks();
  ui->actionRouteDeleteTracks->setEnabled(hasTracks);
  ui->actionMapShowTracks->setEnabled(hasTracks);

  bool hasTracksEnabled = NavApp::hasTracksEnabled();
  ui->actionRouteDownloadTracksNow->setEnabled(hasTracksEnabled);

  if(NavApp::isDebugMovingAircraft())
  {
    ui->actionMapShowAircraft->setEnabled(true);
    ui->actionMapAircraftCenter->setEnabled(true);
    ui->actionMapAircraftCenterNow->setEnabled(true);
    ui->actionMapShowAircraftAi->setEnabled(true);
    ui->actionMapShowAircraftOnline->setEnabled(true);
    ui->actionMapShowAircraftAiBoat->setEnabled(true);
  }
  else
  {
    ui->actionMapShowAircraft->setEnabled(NavApp::isConnected());
    ui->actionMapAircraftCenter->setEnabled(NavApp::isConnected());
    ui->actionMapAircraftCenterNow->setEnabled(NavApp::isConnectedAndAircraft());

    // AI, multiplayer or online clients
    ui->actionMapShowAircraftAi->setEnabled(NavApp::isConnected() && NavApp::isFetchAiAircraft());
    ui->actionMapShowAircraftOnline->setEnabled(NavApp::getOnlinedataController()->isNetworkActive());

    ui->actionMapShowAircraftAiBoat->setEnabled(NavApp::isConnected() && NavApp::isFetchAiShip());
  }

  ui->actionConnectSimulatorToggle->blockSignals(true);
  ui->actionConnectSimulatorToggle->setChecked(NavApp::isConnected());
  ui->actionConnectSimulatorToggle->blockSignals(false);

  ui->actionMapShowAircraftTrack->setEnabled(true);
  ui->actionMapDeleteAircraftTrack->setEnabled(mapWidget->getAircraftTrailSize() > 0 || profileWidget->hasTrailPoints());
  ui->actionMapGotoAircraftTrackPos->setEnabled(mapWidget->getAircraftTrailSize() > 0);

  bool canCalcRoute = route.canCalcRoute();
  ui->actionRouteCalcDirect->setEnabled(canCalcRoute && NavApp::getRouteConst().hasEntries());
  ui->actionRouteReverse->setEnabled(canCalcRoute);

  ui->actionMapShowAirportWeather->setEnabled(NavApp::getMapWeatherSource() != map::WEATHER_SOURCE_DISABLED);

  ui->actionMapShowHome->setEnabled(mapWidget->getHomePos().isValid());
  ui->actionMapShowMark->setEnabled(mapWidget->getSearchMarkPos().isValid());

  ui->actionShowApproachCustom->setEnabled(route.hasValidDestinationAndRunways());
  ui->actionShowDepartureCustom->setEnabled(route.hasValidDepartureAndRunways());
}

void MainWindow::checkSceneryLibrary(const atools::fs::sc::SimConnectUserAircraft& userAircraft)
{
  // Do not check this with P3D and FSX since the version numbers are not reliable
#if !defined(SIMCONNECT_BUILD_WIN32)

  if(userAircraft.isFullyValid())
  {
    DatabaseManager *databaseManager = NavApp::getDatabaseManager();
    atools::fs::sc::AircraftFlags flags = userAircraft.getFlags();
    atools::fs::FsPaths::SimulatorType currentSimulatorDb = databaseManager->getCurrentSimulator();
    atools::fs::FsPaths::SimulatorType simulatorDbCorrected = atools::fs::FsPaths::NONE;
    QString simulatorConnectedName, currentSimulatorDbName(NavApp::getCurrentSimulatorShortDisplayName());

    if(currentSimulatorDb != atools::fs::FsPaths::NAVIGRAPH) // Should never appear
    {
      // Check if connection flags from aircraft match database
      if(flags.testFlag(atools::fs::sc::SIM_XPLANE11))
      {
        if(currentSimulatorDb != atools::fs::FsPaths::XPLANE_11)
          simulatorDbCorrected = atools::fs::FsPaths::XPLANE_11;
        simulatorConnectedName = tr("X-Plane 11");
      }
      else if(flags.testFlag(atools::fs::sc::SIM_XPLANE12))
      {
        if(currentSimulatorDb != atools::fs::FsPaths::XPLANE_12)
          simulatorDbCorrected = atools::fs::FsPaths::XPLANE_12;
        simulatorConnectedName = tr("X-Plane 12");
      }
      else if(flags.testFlag(atools::fs::sc::SIM_MSFS_2020))
      {
        if(currentSimulatorDb != atools::fs::FsPaths::MSFS)
          simulatorDbCorrected = atools::fs::FsPaths::MSFS;
        simulatorConnectedName = tr("MSFS 2020");
      }
      else if(flags.testFlag(atools::fs::sc::SIM_MSFS_2024))
      {
        if(currentSimulatorDb != atools::fs::FsPaths::MSFS_2024)
          simulatorDbCorrected = atools::fs::FsPaths::MSFS_2024;
        simulatorConnectedName = tr("MSFS 2024");
      }
      else if(flags.testFlag(atools::fs::sc::SIM_FSX_P3D))
      {
        if(!atools::fs::FsPaths::isAnyFsx(currentSimulatorDb) && !atools::fs::FsPaths::isAnyP3d(currentSimulatorDb))
          simulatorDbCorrected = atools::fs::FsPaths::FSX; // Indicator for FSX or P3D
        simulatorConnectedName = tr("FSX or Prepar3D");
      }

      if(simulatorDbCorrected == atools::fs::FsPaths::FSX)
      {
        // Either FSX or P3D - exact sim is unknown
        // Change needed but can show only hint ===============================================
        dialog->showWarnMsgBox(lnm::ACTIONS_SHOW_CONNECTION_SCENERYLIBRARY_FSXP3D,
                               tr("You are connected to %1 but use the scenery library database of %2.\n"
                                  "Switch to the correct scenery library database in menu \"Scenery Library\" now or before flying.").
                               arg(simulatorConnectedName, currentSimulatorDbName),
                               tr("Do not &show this dialog again."));
      }
      else if(simulatorDbCorrected != atools::fs::FsPaths::NONE)
      {
        // Can switch to exact database
        // Test for database not found ===============================================
        if(!databaseManager->hasSimulatorDatabase(simulatorDbCorrected))
        {
          dialog->showWarnMsgBox(lnm::ACTIONS_SHOW_CONNECTION_SCENERYLIBRARY_HINT_NO_DB,
                                 tr("You are connected to %1 but no scenery library database was found for this simulator.\n"
                                    "Either install the related simulator and load the scenery library database "
                                    "from menu \"Scenery Library\" or copy a scenery library database file from another computer.").
                                 arg(simulatorConnectedName, currentSimulatorDbName), tr("Do not &show this dialog again."));
        }
        else
        {
          // Change needed ===============================================
          int result = dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_CONNECTION_SCENERYLIBRARY,
                                                  tr("You are connected to %1 but use the scenery library database of %2.\n"
                                                     "Switch to the correct scenery library database for %1 now?").
                                                  arg(simulatorConnectedName, currentSimulatorDbName),
                                                  tr("Do not &show this dialog again and correct the mode automatically."),
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes);

          if(result == QMessageBox::Yes)
            databaseManager->setCurrentDatabase(simulatorDbCorrected);
        }
      }
    }
    else
      qWarning() << Q_FUNC_INFO << "Unexpected database" << currentSimulatorDb;
  }
#else
  Q_UNUSED(userAircraft)
#endif
}

void MainWindow::updateXpconnectInstallOptions()
{
  ui->actionInstallXpconnect->setEnabled(NavApp::hasAnyXplaneSimulator() && NavApp::isDatabaseAnyXPlane() &&
                                         XpconnectInstaller::isXpconnectAvailable());
}

void MainWindow::createIssueReport()
{
  QStringList additionalReportFiles;

  // Save flight plan to temporary file
  if(!routeController->getRouteConst().isEmpty())
  {
    QString tempFlightplanFile = atools::io::TempFile::getTempFilename("-report.lnmpln");
    routeController->saveFlightplanLnmToFileQuiet(tempFlightplanFile);
    additionalReportFiles.append(tempFlightplanFile);
  }

  // Save airport info to temporary file
  if(!ui->textBrowserAirportInfo->toPlainText().isEmpty())
  {
    QString tempAirportFile = atools::io::TempFile::getTempFilename("-report-airport.html");
    atools::strToFile(tempAirportFile, ui->textBrowserAirportInfo->toHtml());
    additionalReportFiles.append(tempAirportFile);
  }

  // Save trail and all settings now
  saveStateNow();

  NavApp::createIssueReport(additionalReportFiles);

  // Remove temp files which are now packed into Zip
  for(const QString& file : std::as_const(additionalReportFiles))
    QFile::remove(file);
}

void MainWindow::restartApplication(bool resetWindowLayout)
{
  qDebug() << Q_FUNC_INFO;

  NavApp::setRestartApplication(true /* restartApplicationParam */, false /* resetSettingsParam */, resetWindowLayout);
  close();
}

void MainWindow::resetAllSettings()
{
  qDebug() << Q_FUNC_INFO;
  QString settingFile = Settings::getFilename();
  QString settingPath = Settings::getPath();

  atools::gui::MessageBox box(this);
  box.setMessage(tr("<p><b>This will reset all options, window layout, dialog layout, "
                      "aircraft trail, map position history and file histories "
                      "back to default and will restart %1.</b></p>"
                      "<p>Markers like range rings or traffic patterns as well as "
                        "scenery, logbook and userpoint databases are not affected.</p>"
                        "<p>A copy of the settings file</p>"
                          "%2&nbsp;(click to open)"
                          "<p>will be created in the folder</p>"
                            "%3&nbsp;(click to open)."
                            "<p>This allows you to undo this change.</p>"
                              "<p>Reset and restart now?</p>").
                 arg(QCoreApplication::applicationName(),
                     atools::util::HtmlBuilder::aFilePath(settingFile, atools::util::html::NOBR_WHITESPACE),
                     atools::util::HtmlBuilder::aFilePath(settingPath, atools::util::html::NOBR_WHITESPACE)));

  box.setIcon(QMessageBox::Question);
  box.setHelpUrl(lnm::helpOnlineUrl % "MENUS.html#reset-and-restart", lnm::helpLanguageOnline());

  int retval = box.exec();

  if(retval == QDialogButtonBox::Yes)
  {
    // Window layout is reset by clearing settings
    NavApp::setRestartApplication(true /* restartApplicationParam */, true /* resetSettingsParam */, false /* resetWindowLayoutParam */);
    close();
  }
  else if(retval == QMessageBox::Help)
    atools::gui::HelpHandler::openHelpUrlWeb(this, lnm::helpOnlineUrl % "MENUS.html#reset-and-restart", lnm::helpLanguageOnline());
}

void MainWindow::resetWindowLayout()
{
  qDebug() << Q_FUNC_INFO;
  QMessageBox::StandardButton result = dialog->question(tr("This will restore the size, position and state (maximized, floating or docked) "
                                                           "of the main window and all dock windows back to the default layout\n"
                                                           "Reset the layout now?"),
                                                        QMessageBox::Yes | QMessageBox::No | QMessageBox::Help, QMessageBox::No);
  if(result == QMessageBox::Yes)
  {
    saveStateMain();
    resetWindowLayoutInternal();
    saveStateMain();
  }
  else if(result == QMessageBox::Help)
    atools::gui::HelpHandler::openHelpUrlWeb(this, lnm::helpOnlineUrl % "LAYOUT.html", lnm::helpLanguageOnline());
}

void MainWindow::resetWindowLayoutInternal()
{
  qDebug() << Q_FUNC_INFO;

  mapWidget->removeFullScreenExitButton();

  dockHandler->resetWindowState(lnm::DEFAULT_MAINWINDOW_SIZE, lnm::MAINWINDOW_STATE_BIN);

  ui->dockWidgetMap->setVisible(true);

  ui->actionShowFullscreenMap->blockSignals(true);
  ui->actionShowFullscreenMap->setChecked(false);
  ui->actionShowFullscreenMap->blockSignals(false);

  ui->actionShowStatusbar->setChecked(true);
  ui->statusBar->setVisible(true);
  ui->menuBar->setVisible(true);

  // Reset non modal dialogs and center them on the main screen again
  RouteStringDialog::resetWindowLayout(routeStringDialog, QString()); // RouteStringDialog is created on demand
  routeController->resetWindowLayout(); // RouteCalcDialog is permanent
  optionsDialog->resetWindowLayout();
  NavApp::getLogdataController()->resetWindowLayout(); // LogStatisticsDialog is permanent

  atools::gui::WidgetState::clearAllDialogPositions();
}

void MainWindow::resetTabLayout()
{
  qDebug() << Q_FUNC_INFO;
  saveStateMain();
  searchController->resetTabLayout();
  infoController->resetTabLayout();
  routeController->resetTabLayout();
}

void MainWindow::restoreMainWindowLayout()
{
  qDebug() << Q_FUNC_INFO << "Enter" << size() << pos();

  if(!NavApp::isSafeModeFlagSet(safemode::SAFE_MODE_LAYOUT))
  {
    const FileCheck *files = NavApp::getCommandLineFiles();
    if(!files->getLayoutFile().isEmpty())
    {
      // Load from command line ==============================
      qDebug() << Q_FUNC_INFO << "Restoring layout from command line" << files->getLayoutFile();
      loadLayoutDelayed(files->getLayoutFile());
    }
    else if(OptionData::instance().getFlags().testFlag(opts::STARTUP_LOAD_LAYOUT) && !layoutFileHistory->isEmpty())
    {
      // Load recent by option ==============================
      qDebug() << Q_FUNC_INFO << "Restoring layout from recent file" << layoutFileHistory->getTopFile();
      loadLayoutDelayed(layoutFileHistory->getTopFile());
    }
    else
    {
      // Load from settings file ==============================
      const QByteArray dockSettings = Settings::instance().valueVar(lnm::MAINWINDOW_WIDGET_DOCKHANDLER).toByteArray();

      // Check for valid dock settings array from ini file
      if(dockSettings.size() > 256)
      {
        qDebug() << Q_FUNC_INFO << "Restoring layout from settings";
        dockHandler->restoreState(dockSettings);
        loadWindowState();
      }
      else
        // Use default state embedded in application resources
        resetWindowLayoutInternal();
    }
  }
  else
    // Safe mode - use default state embedded in application resources
    resetWindowLayoutInternal();

  ui->actionShowFullscreenMap->blockSignals(true);
  ui->actionShowFullscreenMap->setChecked(dockHandler->isFullScreen());
  ui->actionShowFullscreenMap->blockSignals(false);

  ui->actionShowStatusbar->blockSignals(true);
  ui->actionShowStatusbar->setChecked(!ui->statusBar->isHidden());
  ui->actionShowStatusbar->blockSignals(false);

  qDebug() << Q_FUNC_INFO << "Exit" << size() << pos();
}

void MainWindow::restoreStateMain()
{
  qDebug() << Q_FUNC_INFO << "enter";

  atools::gui::WidgetState widgetState(lnm::MAINWINDOW_WIDGET);

  applyToolBarSize();

  // Need to be loaded in constructor first since it reads all options
  // optionsDialog->restoreState();

  // Initalize early to allow altitude adaption when loading flight plans
  // Errors are shown later in MainWindow::mainWindowShown()
  NavApp::initElevationProvider();

  qDebug() << Q_FUNC_INFO << "statusBar";
  statusBar->restoreState();

  qDebug() << Q_FUNC_INFO << "kmlFileHistory";
  kmlFileHistory->restoreState();

  qDebug() << Q_FUNC_INFO << "layoutFileHistory";
  layoutFileHistory->restoreState();

  qDebug() << Q_FUNC_INFO << "markerFileHistory";
  markerFileHistory->restoreState();

  qDebug() << Q_FUNC_INFO << "searchController";
  routeFileHistory->restoreState();

  qDebug() << Q_FUNC_INFO << "mapWidget";
  mapWidget->restoreState();

  qDebug() << Q_FUNC_INFO << "searchController";
  searchController->restoreState();

  qDebug() << Q_FUNC_INFO << "logdataController";
  NavApp::getLogdataController()->restoreState();

  qDebug() << Q_FUNC_INFO << "mapMarkHandler";
  NavApp::getMapMarkHandler()->restoreState();

  qDebug() << Q_FUNC_INFO << "mapAirportHandler";
  NavApp::getMapAirportHandler()->restoreState();

  qDebug() << Q_FUNC_INFO << "mapDetailHandler";
  NavApp::getMapDetailHandler()->restoreState();

  qDebug() << Q_FUNC_INFO << "userdataController";
  NavApp::getUserdataController()->restoreState();

  qDebug() << Q_FUNC_INFO << "windReporter";
  NavApp::getWindReporter()->restoreState();

  qDebug() << Q_FUNC_INFO << "airspaceController";
  NavApp::getAirspaceController()->restoreState();

  qDebug() << Q_FUNC_INFO << "aircraftPerfController";
  NavApp::getAircraftPerfController()->restoreState();

  qDebug() << Q_FUNC_INFO << "routeController";
  routeController->restoreState();

  qDebug() << Q_FUNC_INFO << "profileWidget";
  profileWidget->restoreState();

  qDebug() << Q_FUNC_INFO << "connectClient";
  NavApp::getConnectClient()->restoreState();

  qDebug() << Q_FUNC_INFO << "trackController";
  NavApp::getTrackController()->restoreState();

  qDebug() << Q_FUNC_INFO << "infoController";
  infoController->restoreState();

  qDebug() << Q_FUNC_INFO << "printSupport";
  printSupport->restoreState();

  qDebug() << Q_FUNC_INFO << "routeExport";
  routeExport->restoreState();

  mapThemeHandler->restoreState();
  updateMapKeys();

  widgetState.setBlockSignals(true);
  if(OptionData::instance().getFlags().testFlag(opts::STARTUP_LOAD_MAP_SETTINGS) &&
     !NavApp::isSafeModeFlagSet(safemode::SAFE_MODE_MAP_MARKERS))
  {
    // Restore map settings if requested by the user
    widgetState.restore({ui->actionMapShowVor, ui->actionMapShowNdb, ui->actionMapShowWp,
                         ui->actionMapShowIls, ui->actionMapShowGls, ui->actionMapShowHolding, ui->actionMapShowAirportMsa,
                         ui->actionMapShowVictorAirways, ui->actionMapShowJetAirways, ui->actionMapShowTracks, ui->actionShowAirspaces,
                         ui->actionMapShowRoute, ui->actionMapShowTocTod, ui->actionMapShowAlternate, ui->actionMapShowAircraft,
                         ui->actionShowDirectToRunway, ui->actionMapShowCompassRose, ui->actionMapShowCompassRoseAttach,
                         ui->actionMapShowEndurance, ui->actionMapShowSelectedAltRange, ui->actionMapShowTurnPath,
                         ui->actionShowDistanceSearchCenterMarker, ui->actionShowHomeViewMarker,
                         ui->actionMapShowAircraftAi, ui->actionMapShowAircraftOnline, ui->actionMapShowAircraftAiBoat,
                         ui->actionMapShowAircraftTrack, ui->actionInfoApproachShowMissedAppr, ui->actionSearchLogdataShowDirect,
                         ui->actionSearchLogdataShowRoute, ui->actionSearchLogdataShowTrack});
  }
  else
    mapWidget->resetSettingActionsToDefault();

  // Map settings that are always loaded
  widgetState.restore({ui->actionMapShowGrid, ui->actionMapShowCities, ui->actionRouteSaveSidStarWaypointsOpt,
                       ui->actionMapDragAndDropEditMode, ui->actionRouteSaveApprWaypointsOpt, ui->actionRouteSaveAirwayWaypointsOpt,
                       ui->actionLogdataCreateLogbook, ui->actionAircraftPerformanceWarnMismatch, ui->actionMapShowSunShading,
                       ui->actionMapShowAirportWeather, ui->actionMapShowMinimumAltitude, ui->actionRunWebserver,
                       ui->actionShowAllowDocking, /*ui->actionDockWindowsNormalFrame, */ ui->actionShowAllowMoving,
                       ui->actionShowWindowTitleBar, ui->actionWindowStayOnTop, ui->actionMapAircraftCenter});

  widgetState.setBlockSignals(false);

  // Already loaded in constructor early to allow database creations
  // databaseLoader->restoreState();

  ui->dockWidgetMap->show();

  // Load files passed from the command line =============================
  // Other command line passed files are loaded in route controller and perf controller
  // Layout is loaded in restoreMainWindowLayout()
  const FileCheck *files = NavApp::getCommandLineFiles();
  if(!files->getGpxFile().isEmpty())
    trailLoadGpxFile(files->getGpxFile(), files->isForceLoading());

  if(!files->getMarkersFile().isEmpty())
    loadMarkersFile(files->getMarkersFile(), files->isForceLoading());

  qDebug() << Q_FUNC_INFO << "leave";
}

void MainWindow::applyToolBarSize()
{
  if(OptionData::instance().getFlags2().testFlag(opts2::OVERRIDE_TOOLBAR_SIZE))
    setIconSize(OptionData::instance().getGuiToolbarSize());
  else
    setIconSize(defaultToolbarIconSize);
}

void MainWindow::optionsChangedInitial()
{
  dockHandler->setAutoRaiseWindows(OptionData::instance().getFlags2().testFlag(opts2::RAISE_DOCK_WINDOWS));
  dockHandler->setAutoRaiseMainWindow(OptionData::instance().getFlags2().testFlag(opts2::RAISE_MAIN_WINDOW));
}

void MainWindow::optionsChanged(const optc::OptionChangeFlags& changeFlags)
{
  qDebug() << Q_FUNC_INFO;

  saveStateMain();

  autoSaveTrailTimer.setInterval(OptionData::instance().getAircraftTrailSaveMinutes() * 60 * 1000);

  // The units need to be called before all others
  Unit::optionsChanged(changeFlags);

  if(changeFlags.testFlag(optc::OPTION_CHANGE_UI_FONT))
  {
    // Set font and let application objec t emit change signal
    const OptionData& optionData = OptionData::instance();
    QFont font = optionData.getGuiFont();
    if(font != QApplication::font())
      QApplication::setFont(font);
  }

  // Need to clean cache to regenerate some text if units have changed
  clearProcedureCache();

  // Reset weather context first
  weatherContextHandler->clearWeatherContext();

  mapThemeHandler->optionsChanged(changeFlags);

  NavApp::getUpdateHandler()->optionsChanged();
  NavApp::getAirspaceController()->optionsChanged();

  updateMapObjectsShown();
  updateActionStates();

  statusBar->optionsChanged(changeFlags);

  NavApp::getMapAirportHandler()->optionsChanged(changeFlags);
  weatherReporter->optionsChanged();
  windReporter->optionsChanged();

  searchController->optionsChanged(changeFlags);

  routeController->optionsChanged(changeFlags);
  infoController->optionsChanged(changeFlags);
  mapWidget->optionsChanged(changeFlags);

  NavApp::getElevationProvider()->optionsChanged(changeFlags);
  profileWidget->optionsChanged(changeFlags);

  NavApp::getOnlinedataController()->optionsChanged();
  NavApp::getLogdataController()->optionsChanged();

  NavApp::getAircraftPerfController()->optionsChanged(changeFlags);
  saveStateNow();

  applyToolBarSize();

  dockHandler->setAutoRaiseWindows(OptionData::instance().getFlags2().testFlag(opts2::RAISE_DOCK_WINDOWS));
  dockHandler->setAutoRaiseMainWindow(OptionData::instance().getFlags2().testFlag(opts2::RAISE_MAIN_WINDOW));
}

void MainWindow::fontChanged(const QFont& font)
{
  qDebug() << Q_FUNC_INFO << font << NavApp::getMinButtonSize();

  // Only apply this when changing from options - not on startup
  if(!Application::isStartingUp())
  {
    // Update menu bar, statusbar and toolbar =============================================
    const QSet<QObject *> widgets = atools::gui::WidgetZoomHandler::getRegisteredWidgets();
    atools::gui::updateAllFonts(ui->menuBar, font, widgets);
    atools::gui::updateAllFonts(ui->statusBar, font, widgets);
    atools::gui::updateAllFonts(ui->toolBarMain, font, widgets);

    for(QDockWidget *dock : dockHandler->getDockWidgets())
      atools::gui::updateAllFonts(dock, font, widgets);

    // Update the map widget title bar
    DockWidgetHandler::fontChangedWidget(ui->dockWidgetMap, font);

    // Update tab widget height using a style sheet
    for(QTabWidget *widget : std::as_const(tabbarsToResize))
      atools::gui::changeTabBarSize(widget);
  }

  // Set all image buttons height and width
  atools::gui::setWidgetAndIconSize(widgetsToResize, NavApp::getMinButtonSize());
}

void MainWindow::styleChanged()
{
#ifdef DEBUG_INFORMATION
  qDebug() << Q_FUNC_INFO;
#endif

  // Emit program wide font change to update all widgets to avoid font reset to default
  emit Application::applicationInstance()->fontChanged(QGuiApplication::font());

  atools::gui::updateAllPalette(QApplication::palette());

  // Menu bar is not updated and needs an extra update
  atools::gui::updateAllPalette(ui->menuBar, QApplication::palette());

  // Update dock windows and toolbar palette
  dockHandler->styleChanged();

  mapcolors::styleChanged();
  infoController->styleChanged();
  routeController->styleChanged();
  searchController->styleChanged();
  mapWidget->styleChanged();
  profileWidget->styleChanged();
  NavApp::getAircraftPerfController()->styleChanged();
  infoController->styleChanged();
  optionsDialog->styleChanged();
  statusBar->styleChanged();
  NavApp::getLogdataController()->styleChanged();

  NavApp::getStyleHandler()->applyStyleSheet(this);

#ifdef DEBUG_INFORMATION
  qDebug() << Q_FUNC_INFO << "Done";
#endif
}

void MainWindow::updateMapKeys()
{
  if(mapThemeHandler != nullptr)
  {
    // Is null on startup
    if(mapWidget != nullptr)
      mapWidget->setKeys(mapThemeHandler->getMapThemeKeysHash());

    // Might be null if not started
    if(NavApp::getMapPaintWidgetWeb() != nullptr)
      NavApp::getMapPaintWidgetWeb()->setKeys(mapThemeHandler->getMapThemeKeysHash());
  }
}

void MainWindow::saveStateNow()
{
  saveStateMain();
}

void MainWindow::saveStateMain()
{
  qDebug() << Q_FUNC_INFO;

  try
  {
#ifdef DEBUG_CREATE_WINDOW_STATE
    // Save the state into a binary file to be used for reset window layout
    // One state is needed with undockable map window and one without
    QFile stateFile(atools::settings::Settings::getPath() + atools::SEP + QStringLiteral("mainwindow_state.bin"));
    if(stateFile.open(QFile::WriteOnly))
    {
      stateFile.write(saveState());
      stateFile.close();
    }
#endif

    debugPrintShortcuts();

    // About to reset all settings and restart application
    if(Application::isRestartApplication() && Application::isResetSettings())
    {
      deleteAircraftTrail(true /* quiet */);
      mapWidget->clearHistory();
    }

    saveMainWindowStates();

    qDebug() << Q_FUNC_INFO << "searchController";
    if(searchController != nullptr)
      searchController->saveState();

    qDebug() << Q_FUNC_INFO << "mapWidget";
    if(mapWidget != nullptr)
      mapWidget->saveState();

    qDebug() << Q_FUNC_INFO << "userDataController";
    if(mapThemeHandler != nullptr)
      mapThemeHandler->saveState();

    qDebug() << Q_FUNC_INFO << "userDataController";
    if(NavApp::getUserdataController() != nullptr)
      NavApp::getUserdataController()->saveState();

    qDebug() << Q_FUNC_INFO << "mapMarkHandler";
    if(NavApp::getMapMarkHandler() != nullptr)
      NavApp::getMapMarkHandler()->saveState();

    qDebug() << Q_FUNC_INFO << "mapAirportHandler";
    if(NavApp::getMapAirportHandler() != nullptr)
      NavApp::getMapAirportHandler()->saveState();

    qDebug() << Q_FUNC_INFO << "mapDetailHandler";
    if(NavApp::getMapDetailHandler() != nullptr)
      NavApp::getMapDetailHandler()->saveState();

    qDebug() << Q_FUNC_INFO << "logdataController";
    if(NavApp::getLogdataController() != nullptr)
      NavApp::getLogdataController()->saveState();

    qDebug() << Q_FUNC_INFO << "windReporter";
    if(NavApp::getWindReporter() != nullptr)
      NavApp::getWindReporter()->saveState();

    qDebug() << Q_FUNC_INFO << "aircraftPerfController";
    if(NavApp::getAircraftPerfController() != nullptr)
      NavApp::getAircraftPerfController()->saveState();

    qDebug() << Q_FUNC_INFO << "airspaceController";
    if(NavApp::getAirspaceController() != nullptr)
      NavApp::getAirspaceController()->saveState();

    qDebug() << Q_FUNC_INFO << "routeController";
    if(routeController != nullptr)
      routeController->saveState();

    qDebug() << Q_FUNC_INFO << "profileWidget";
    if(profileWidget != nullptr)
      profileWidget->saveState();

    qDebug() << Q_FUNC_INFO << "connectClient";
    if(NavApp::getConnectClient() != nullptr)
      NavApp::getConnectClient()->saveState();

    qDebug() << Q_FUNC_INFO << "trackController";
    if(NavApp::getTrackController() != nullptr)
      NavApp::getTrackController()->saveState();

    qDebug() << Q_FUNC_INFO << "infoController";
    if(infoController != nullptr)
      infoController->saveState();

    qDebug() << Q_FUNC_INFO << "routeStringDialog";
    if(routeStringDialog != nullptr)
      routeStringDialog->saveState();

    saveFileHistoryStates();

    qDebug() << Q_FUNC_INFO << "printSupport";
    if(printSupport != nullptr)
      printSupport->saveState();

    qDebug() << Q_FUNC_INFO << "routeExport";
    if(routeExport != nullptr)
      routeExport->saveState();

    qDebug() << Q_FUNC_INFO << "statusBar";
    if(statusBar != nullptr)
      statusBar->saveState();

    qDebug() << Q_FUNC_INFO << "optionsDialog";
    if(optionsDialog != nullptr)
      optionsDialog->saveState();

    qDebug() << Q_FUNC_INFO << "styleHandler";
    if(NavApp::getStyleHandler() != nullptr)
      NavApp::getStyleHandler()->saveState();

    saveActionStates();

    qDebug() << Q_FUNC_INFO << "databaseManager";
    if(NavApp::getDatabaseManager() != nullptr)
      NavApp::getDatabaseManager()->saveState();

    qDebug() << Q_FUNC_INFO << "syncSettings";
    Settings::syncSettings();
    qDebug() << Q_FUNC_INFO << "save state done";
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

void MainWindow::saveFileHistoryStates()
{
  qDebug() << Q_FUNC_INFO;

  qDebug() << Q_FUNC_INFO << "routeFileHistory";
  if(routeFileHistory != nullptr)
    routeFileHistory->saveState();

  qDebug() << Q_FUNC_INFO << "kmlFileHistory";
  if(kmlFileHistory != nullptr)
    kmlFileHistory->saveState();

  qDebug() << Q_FUNC_INFO << "layoutFileHistory";
  if(layoutFileHistory != nullptr)
    layoutFileHistory->saveState();

  qDebug() << Q_FUNC_INFO << "markerFileHistory";
  if(markerFileHistory != nullptr)
    markerFileHistory->saveState();

  Settings::syncSettings();
}

void MainWindow::saveMainWindowStates()
{
  qDebug() << Q_FUNC_INFO;

  Settings& settings = Settings::instance();
  settings.setValueVar(lnm::MAINWINDOW_WIDGET_DOCKHANDLER, dockHandler->saveState());

  // Save profile dock size separately since it is sometimes resized by other docks
  // settings.setValue(lnm::MAINWINDOW_WIDGET_STATE + "ProfileDockHeight", ui->dockWidgetContentsProfile->height());
  Settings::syncSettings();
}

void MainWindow::saveActionStates()
{
  qDebug() << Q_FUNC_INFO;

  atools::gui::WidgetState widgetState(lnm::MAINWINDOW_WIDGET);
  widgetState.save(QList<const QObject *>({ui->actionMapShowVor, ui->actionMapShowNdb, ui->actionMapShowWp, ui->actionMapShowIls,
                                           ui->actionMapShowGls, ui->actionMapShowHolding, ui->actionMapShowAirportMsa,
                                           ui->actionMapShowVictorAirways, ui->actionMapShowJetAirways, ui->actionMapShowTracks,
                                           ui->actionShowAirspaces, ui->actionMapShowRoute, ui->actionMapShowTocTod,
                                           ui->actionMapShowAlternate, ui->actionMapShowAircraft, ui->actionMapShowCompassRose,
                                           ui->actionShowDistanceSearchCenterMarker, ui->actionShowHomeViewMarker,
                                           ui->actionMapShowCompassRoseAttach, ui->actionMapShowEndurance, ui->actionShowDirectToRunway,
                                           ui->actionMapShowSelectedAltRange, ui->actionMapShowTurnPath, ui->actionMapAircraftCenter,
                                           ui->actionMapShowAircraftAi, ui->actionMapShowAircraftOnline, ui->actionMapShowAircraftAiBoat,
                                           ui->actionMapShowAircraftTrack, ui->actionInfoApproachShowMissedAppr, ui->actionMapShowGrid,
                                           ui->actionMapShowCities, ui->actionMapDragAndDropEditMode, ui->actionMapShowSunShading,
                                           ui->actionMapShowAirportWeather, ui->actionMapShowMinimumAltitude,
                                           ui->actionMapDragAndDropEditMode, ui->actionRouteSaveSidStarWaypointsOpt,
                                           ui->actionAircraftPerformanceWarnMismatch, ui->actionRouteSaveApprWaypointsOpt,
                                           ui->actionRouteSaveAirwayWaypointsOpt, ui->actionLogdataCreateLogbook, ui->actionRunWebserver,
                                           ui->actionSearchLogdataShowDirect, ui->actionSearchLogdataShowRoute,
                                           ui->actionSearchLogdataShowTrack, ui->actionShowAllowDocking, ui->actionShowAllowMoving,
                                           ui->actionShowWindowTitleBar, ui->actionWindowStayOnTop}));

  Settings::syncSettings();
}

QList<QAction *> MainWindow::getMainWindowActions()
{
  QList<QAction *> actions;
  const QList<QAction *> menuBarActions = ui->menuBar->actions();
  for(QAction *menuBarAction : menuBarActions)
  {
    if(menuBarAction->menu() != nullptr)
    {
      const QList<QAction *> menuActions = menuBarAction->menu()->actions();
      for(QAction *menuAction : menuActions)
      {
        if(menuAction->menu() != nullptr)
        {
          const QList<QAction *> subMenuActions = menuAction->menu()->actions();
          for(QAction *subMenuAction : subMenuActions)
          {
            if(!subMenuAction->text().isEmpty() && !subMenuAction->shortcut().isEmpty())
              actions.append(subMenuAction);
          }
        }
        else
        {
          if(!menuAction->text().isEmpty() && !menuAction->shortcut().isEmpty())
            actions.append(menuAction);
        }
      }
    }
  }
  return actions;
}

void MainWindow::debugPrintShortcuts()
{
#ifdef DEBUG_DUMP_SHORTCUTS
  // Print all main menu and sub menu shortcuts ==============================================
  qDebug() << "===============================================================================";

  QString outShortcuts, outItems;
  QTextStream streamShortcuts(&outShortcuts, QIODevice::WriteOnly);
  QTextStream streamItems(&outItems, QIODevice::WriteOnly);
  QSet<std::pair<QKeySequence, QString> > keyActionMap;
  QSet<QKeySequence> keySet;
  QStringList warnings;

  int c1 = 80, c2 = 25;

  const QList<QAction *> actions = ui->menuBar->actions();
  for(const QAction *mainmenus : actions)
  {
    if(mainmenus->menu() != nullptr)
    {
      QString text = mainmenus->menu()->menuAction()->text().remove(QChar('&'));

      streamShortcuts << Qt::endl << ".. _shortcuts-main-" << text.toLower() << ":" << Qt::endl << Qt::endl;

      streamShortcuts << text << Qt::endl;
      streamShortcuts << QStringLiteral("^").repeated(text.size()) << Qt::endl << Qt::endl;

      streamShortcuts << "+" << QStringLiteral("-").repeated(c1) << "+" << QString("-").repeated(c2) << "+" << Qt::endl;
      streamShortcuts << "| " << QStringLiteral("Menu").leftJustified(c1 - 1)
                      << "| " << QStringLiteral("Shortcut").leftJustified(c2 - 1) << "|" << Qt::endl;
      streamShortcuts << "+" << QStringLiteral("=").repeated(c1) << "+" << QString("=").repeated(c2) << "+" << Qt::endl;

      QString mainmenu = mainmenus->text().remove(QChar('&'));
      const QList<QAction *> menuActions = mainmenus->menu()->actions();
      for(const QAction *mainAction : menuActions)
      {
        if(mainAction->menu() != nullptr)
        {
          QString submenu = mainAction->text().remove(QChar('&'));
          const QList<QAction *> subMenuActions = mainAction->menu()->actions();
          for(const QAction *subAction : subMenuActions)
          {
            if(!subAction->text().isEmpty() && !subAction->shortcut().isEmpty())
            {
              if(keySet.contains(subAction->shortcut()))
                warnings.append(QStringLiteral("Duplicate shortcut \"%1\"").arg(subAction->shortcut().toString()));

              streamShortcuts << "| "
                              << QString(mainmenu + " -> " + submenu + " -> " + subAction->text().remove(QChar('&'))).leftJustified(c1 - 1)
                              << "| "
                              << ("``" + subAction->shortcut().toString() + "``").leftJustified(c2 - 1)
                              << "|" << Qt::endl;
              streamShortcuts << "+" << QString("-").repeated(c1) << "+" << QString("-").repeated(c2) << "+" << Qt::endl;
              keyActionMap.insert(std::make_pair(subAction->shortcut(), subAction->objectName()));
              keySet.insert(subAction->shortcut());
            }

            if(!submenu.startsWith("Recent") && !subAction->text().isEmpty())
            {
              QString actionText = subAction->text().remove(QChar('&')).simplified().remove(" ...").remove("...");
              QString imageName = subAction->icon().name().isEmpty() ? QString() : QFileInfo(subAction->icon().name()).baseName() %
                                  ".png";

              streamItems << (".. ===== " % mainmenu % " -> " % submenu % " -> " % subAction->text().remove(QChar('&'))) << Qt::endl;

              // .. _show-empty-airports:
              streamItems << (".. _" % actionText.toLower().replace(" ", "-") % ":") << Qt::endl;

              // if(imageName.isEmpty())
              // {
              //// Show empty Airports
              //// '''''''''''''''''''''''''''''''''''''''''
              // streamItems << actionText << Qt::endl;
              // streamItems << QString("'").repeated(80) << Qt::endl << Qt::endl;
              // }
              // else
              {
                // |Show empty Airports| Show empty Airports
                // '''''''''''''''''''''''''''''''''''''''''
                streamItems << ("|" % actionText % "| " % actionText) << Qt::endl;
                streamItems << QString("'").repeated(80) << Qt::endl << Qt::endl;

                // .. |Show empty Airports| image:: ../images/icon_airportempty.png
                streamItems << (".. |" % actionText % "| image:: ../images/icon_" % imageName) << Qt::endl << Qt::endl;
              }
            }
          }
          submenu.clear();
        }
        else
        {
          if(!mainAction->text().isEmpty() && !mainAction->shortcut().isEmpty())
          {
            if(keySet.contains(mainAction->shortcut()))
              warnings.append(QStringLiteral("Duplicate shortcut \"%1\"").arg(mainAction->shortcut().toString()));

            streamShortcuts << "| "
                            << QString(mainmenu + " -> " + mainAction->text().remove(QChar('&'))).leftJustified(c1 - 1)
                            << "| "
                            << ("``" + mainAction->shortcut().toString() + "``").leftJustified(c2 - 1)
                            << "|" << Qt::endl;
            streamShortcuts << "+" << QString("-").repeated(c1) << "+" << QString("-").repeated(c2) << "+" << Qt::endl;
            keyActionMap.insert(std::make_pair(mainAction->shortcut(), mainAction->objectName()));
            keySet.insert(mainAction->shortcut());
          }

          if(!mainAction->text().isEmpty())
          {
            streamItems << (".. ===== " % mainmenu % " -> " % mainAction->text().remove(QChar('&'))) << Qt::endl;
            QString actionText = mainAction->text().remove(QChar('&')).simplified().remove(" ...").remove("...");
            QString imageName = mainAction->icon().name().isEmpty() ? QString() : QFileInfo(mainAction->icon().name()).baseName() %
                                ".png";

            // if(imageName.isEmpty())
            // {
            //// Show empty Airports
            //// '''''''''''''''''''''''''''''''''''''''''
            // streamItems << actionText << Qt::endl;
            // streamItems << QString("'").repeated(80) << Qt::endl << Qt::endl;
            // }
            // else
            {
              // .. _show-empty-airports:
              streamItems << (".. _" % actionText.toLower().replace(" ", "-") % ":") << Qt::endl;

              // |Show empty Airports| Show empty Airports
              // '''''''''''''''''''''''''''''''''''''''''
              streamItems << ("|" % actionText % "| " % actionText) << Qt::endl;
              streamItems << QString("'").repeated(80) << Qt::endl << Qt::endl;

              // .. |Show empty Airports| image:: ../images/icon_airportempty.png
              streamItems << (".. |" % actionText % "| image:: ../images/icon_" % imageName) << Qt::endl << Qt::endl;
            }
          }
        }
      }
    }
  }
  qDebug() << "Shortcuts ===============================================================================";
  qDebug().nospace().noquote() << Qt::endl << outShortcuts;
  qDebug() << "===============================================================================";
  qDebug().nospace().noquote() << Qt::endl << outItems;
  qDebug() << "Items ===============================================================================";
  for(const QString& warning : warnings)
    qWarning().nospace().noquote() << Q_FUNC_INFO << " " << warning;

  qDebug() << "===============================================================================";

  QStringList keysStr;
  for(const std::pair<QKeySequence, QString>& key: keyActionMap)
    keysStr.append(key.first.toString() % " " % key.second);
  std::sort(keysStr.begin(), keysStr.end());

  qInfo().nospace().noquote() << Q_FUNC_INFO << " " << keysStr.join("\n") << Qt::endl;

  qDebug() << "===============================================================================";
#endif
}

void MainWindow::closeEvent(QCloseEvent *event)
{
  qDebug() << Q_FUNC_INFO << "Enter deInitCalled" << deInitCalled
           << "StartingUp" << Application::isStartingUp() << "pendingFileManagerTasks" << mapWidget->model()->pendingFileManagerTasks()
           << "renderStatus" << mapWidget->renderStatus() << "delayedShutdownInProgress" << delayedShutdownInProgress
           << "remainingTime" << shutdownDelayTimer.remainingTime();

  // Ignore close if singleShot timer below is already running
  if(delayedShutdownInProgress)
  {
    event->ignore(); // Do not exit
    return;
  }

  // Still in waiting time after startup - delay shutdown using a timer
  if(shutdownDelayTimer.isActive())
  {
    delayedShutdownInProgress = true; // Ignore other close calls
    int remaining = shutdownDelayTimer.remainingTime();
    shutdownDelayTimer.stop();

    statusBar->setStatusMessage(tr("Closing ..."));

    // Send a close again once the remaining time is over
    QTimer::singleShot(remaining, this, [this]() -> void {
      delayedShutdownInProgress = false;
      close();
    });

    // Do not exit yet
    event->ignore();
    return;
  }

  bool quit = false;

  if(!deInitCalled)
  {
    // Catch all close events like Ctrl-Q or Menu/Exit or clicking on the
    // close button on the window frame

    // Save to default file in options or delete the default file if plan is empty
    if(OptionData::instance().getFlags().testFlag(opts::STARTUP_LOAD_ROUTE))
      // Save automatically
      routeController->saveFlightplanLnmDefaultShutdown();
    else if(routeController->hasChanged())
    {
      // Changed flight plan found - ask for confirmation
      if(!routeCheckForChanges())
      {
        // Do not exit
        event->ignore();

        // Do not restart process after settings reset
        NavApp::setRestartApplication(false /* restartApplicationParam */, false /* resetSettingsParam */,
                                      false /* resetWindowLayoutParam */);
        return;
      }
    }

    if(NavApp::getAircraftPerfController()->hasChanged())
    {
      if(!NavApp::getAircraftPerfController()->checkForChanges())
      {
        // Do not exit
        event->ignore();

        // Do not restart process after settings reset
        Application::setRestartApplication(false /* restartApplicationParam */, false /* resetSettingsParam */,
                                           false /* resetWindowLayoutParam */);
        return;
      }
    }

    if(Application::isRestartApplication() && Application::isResetSettings())
      // Do not ask if user did a reset settings. No question dialog needed - quit right away
      quit = true;
    else
    {
      // Normal exit. Check for changes. =========================================
      if(NavApp::getDatabaseManager()->isLoadingProgress())
      {
        // Database compiling in background ==========================
        int result = dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_QUIT_LOADING,
                                                tr("%1 is loading the scenery library database in the background.\n"
                                                   "Really quit and cancel the loading process?").arg(QCoreApplication::applicationName()),
                                                tr("Do not &show this dialog again and cancel loading."),
                                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No, QMessageBox::Yes);

        if(result != QMessageBox::Yes)
        {
          // Do not exit
          event->ignore();

          // Cancel restart
          Application::setRestartApplication(false /* restartApplicationParam */, false /* resetSettingsParam */,
                                             false /* resetWindowLayoutParam */);
          NavApp::getDatabaseManager()->showProgressWindow();
        }
        else
          quit = true;
      }
      else
      {
#ifndef DEBUG_INFORMATION_NO_STARTUP_MESSAGES
        // Normal as quit dialog ======================================
        int result = dialog->showQuestionMsgBox(lnm::ACTIONS_SHOW_QUIT, tr("Really quit?"),
                                                tr("Do not &show this dialog again and quit."),
                                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No, QMessageBox::Yes);

        if(result != QMessageBox::Yes)
        {
          // Do not exit
          event->ignore();

          // Cancel restart
          Application::setRestartApplication(false /* restartApplicationParam */, false /* resetSettingsParam */,
                                             false /* resetWindowLayoutParam */);
        }
        else
#endif
        quit = true;
      }
    }

    if(quit)
    {
      NavApp::setCloseCalled();
      NavApp::getDatabaseManager()->loadSceneryStop();

      // Close all registerd non-modal dialogs to allow application to close
      QToolTip::hideText();
      dockHandler->closeAllDialogs();
      QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }

    if(!Application::isResetSettings())
      saveStateMain();

    /* Have to delete early before deleting main map widget */
    if(quit)
    {
      NavApp::deInitWebController();
      deInit();
    }
  }
  else
    qWarning() << Q_FUNC_INFO << "close called after deInit";

  qDebug() << Q_FUNC_INFO << "Exit quit is" << quit;
}

void MainWindow::preDatabaseLoad()
{
  qDebug() << Q_FUNC_INFO;

  if(!hasDatabaseLoadStatus)
  {
    hasDatabaseLoadStatus = true;

    if(routeStringDialog != nullptr)
      routeStringDialog->preDatabaseLoad();
    searchController->preDatabaseLoad();
    routeController->preDatabaseLoad();
    mapWidget->preDatabaseLoad();
    profileWidget->preDatabaseLoad();
    infoController->preDatabaseLoad();
    weatherReporter->preDatabaseLoad();
    windReporter->preDatabaseLoad();
    NavApp::preDatabaseLoad();
    weatherContextHandler->clearWeatherContext();
  }
  else
    qWarning() << "Already in database loading status";
}

void MainWindow::postDatabaseLoad(atools::fs::FsPaths::SimulatorType type)
{
  qDebug() << Q_FUNC_INFO;

  if(hasDatabaseLoadStatus)
  {
    mapWidget->postDatabaseLoad(); // Init map widget dependent queries first
    NavApp::postDatabaseLoad();
    searchController->postDatabaseLoad();
    routeController->postDatabaseLoad();
    profileWidget->postDatabaseLoad();
    infoController->postDatabaseLoad();
    weatherReporter->postDatabaseLoad(type);
    windReporter->postDatabaseLoad(type);
    routeExport->postDatabaseLoad();
    if(routeStringDialog != nullptr)
      routeStringDialog->postDatabaseLoad();
    NavApp::getDatabaseManager()->insertSimSwitchActions(); // Actions for flight simulator database switch in main menu

    hasDatabaseLoadStatus = false;
  }
  else
    qWarning() << "Not in database loading status";

  // Database title might have changed
  updateWindowTitle();

  // Update toolbar buttons
  updateActionStates();

  NavApp::getAirspaceController()->updateButtonsAndActions();

  // Need to clear caches again and redraw after enabling queries
  updateMapObjectsShown();

  updateXpconnectInstallOptions();

  NavApp::logDatabaseMeta();
}

void MainWindow::preDatabaseLoadAirspaces()
{
  mapWidget->preDatabaseLoad(); // Stop drawing until loaded
  infoController->preDatabaseLoad(); // Clear or update airspace information
  QueryManager::instance()->preLoadAirspaces();
}

void MainWindow::postDatabaseLoadAirspaces()
{
  QueryManager::instance()->postLoadAirspaces();
  mapWidget->postDatabaseLoad();
  infoController->postDatabaseLoad();

  // Update toolbar buttons
  updateActionStates();

  NavApp::getAirspaceController()->updateButtonsAndActions();

  // Need to clear caches again and redraw after enabling queries
  updateMapObjectsShown();
}

void MainWindow::postTrackLoad()
{
  QueryManager::instance()->postTrackLoad();
  updateMapObjectsShown();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
  qDebug() << Q_FUNC_INFO;
  // Accept only one file - multiple only for debugging export
  if(event->mimeData() != nullptr && event->mimeData()->hasUrls() &&
     (event->mimeData()->urls().size() == 1 || (debugActionExportPlans != nullptr && debugActionExportPlans->isChecked())))
  {
    QList<QUrl> urls;

    if(debugActionExportPlans != nullptr && debugActionExportPlans->isChecked())
    {
      // Accept all URLs for debug export
      urls.append(event->mimeData()->urls());
      std::sort(urls.begin(), urls.end());
    }
    else
      urls.append(event->mimeData()->urls().constFirst());

    if(!urls.isEmpty())
    {
      // First has to be a file
      for(const QUrl& url : urls)
      {
        if(url.isLocalFile())
        {
          // accept if file exists, is readable and matches the supported extensions or content
          QFileInfo file(url.toLocalFile());

          const FileCheck fileCheck(file.filePath());

          if(fileCheck.hasAnyFile())
          {
            qDebug() << Q_FUNC_INFO << "accepting" << url;
            event->acceptProposedAction();
            return;
          }
        }
        qDebug() << Q_FUNC_INFO << "not accepting" << url;
      }
    }
  }
}

void MainWindow::dropEvent(QDropEvent *event)
{
  QList<QUrl> urls = event->mimeData()->urls();
  if(debugActionExportPlans != nullptr && debugActionExportPlans->isChecked())
  {
    // Debug function - Load all plans and export them using multiexport for testing
    std::sort(urls.begin(), urls.end());
    for(const QUrl& url : std::as_const(urls))
    {
      QString filepath = url.toLocalFile();
      qDebug() << Q_FUNC_INFO << "Dropped file:" << filepath;

      routeOpenFile(filepath, false /* forceLoading */);
      routeExport->routeMultiExport();
    }
  }
  else if(urls.size() == 1)
  {
    // Check only first URL
    QString filepath = urls.constFirst().toLocalFile();
    qDebug() << Q_FUNC_INFO << "Dropped file:" << filepath;
    fileOpenAny(filepath);
  }
}

void MainWindow::fileOpenAny(const QString& filepath)
{
  qDebug() << Q_FUNC_INFO << "filepath" << filepath;

  const FileCheck fileCheck(filepath);

  if(!fileCheck.getFlightplanFile().isEmpty())
    // Load flight plan
    routeOpenFile(filepath, fileCheck.isForceLoading());
  else if(!fileCheck.getAircraftPerfFile().isEmpty())
    // Load aircraft performance file
    NavApp::getAircraftPerfController()->loadFile(filepath, fileCheck.isForceLoading());
  else if(!fileCheck.getGpxFile().isEmpty())
    // Load GPX trail
    trailLoadGpxFile(filepath, fileCheck.isForceLoading());
  else if(!fileCheck.getMarkersFile().isEmpty())
    // Load map markers
    loadMarkersFile(filepath, fileCheck.isForceLoading());
  else if(!fileCheck.getLayoutFile().isEmpty())
    // Open window layout file
    layoutOpenDrag(filepath);
  else
    qWarning() << Q_FUNC_INFO << "Unknown file" << filepath;
}

#ifdef DEBUG_SIZE_INFORMATION

void MainWindow::resizeEvent(QResizeEvent *event)
{
  qDebug() << event->size();
}

#endif

void MainWindow::showFlightplan()
{
  if(NavApp::isMainWindowVisible() && OptionData::instance().getFlags2().testFlag(opts2::RAISE_WINDOWS))
    actionShortcutRouteTriggered(NavApp::isRouteEmpty() ?
                                 dynamic_cast<QWidget *>(ui->spinBoxRouteAlt) :
                                 dynamic_cast<QWidget *>(ui->tableViewRoute),
                                 rc::ROUTE, true /* forceShow */);
}

void MainWindow::showAircraftPerformance()
{
  if(NavApp::isMainWindowVisible() && OptionData::instance().getFlags2().testFlag(opts2::RAISE_WINDOWS))
    actionShortcutRouteTriggered(ui->textBrowserAircraftPerformanceReport, rc::AIRCRAFT, true /* forceShow */);
}

void MainWindow::showLogbookSearch()
{
  if(NavApp::isMainWindowVisible() && OptionData::instance().getFlags2().testFlag(opts2::RAISE_WINDOWS))
    actionShortcutLogbookSearchTriggered();
}

void MainWindow::showUserpointSearch()
{
  if(NavApp::isMainWindowVisible() && OptionData::instance().getFlags2().testFlag(opts2::RAISE_WINDOWS))
    actionShortcutUserpointSearchTriggered();
}

void MainWindow::webserverStatusChanged(bool running)
{
  ui->actionRunWebserver->setChecked(running);
  ui->actionOpenWebserver->setEnabled(running);
  ui->actionOpenWebserverQrCode->setEnabled(running);
}

void MainWindow::toggleWebserver(bool checked)
{
  if(checked)
  {
    NavApp::getWebController()->startServer();
    updateMapKeys();
  }
  else
    NavApp::getWebController()->stopServer();
}

void MainWindow::openWebserver()
{
  NavApp::getWebController()->openPage();
}

void MainWindow::openWebserverQrCodeAction()
{
  openWebserverQrCode(this);
}

void MainWindow::openWebserverQrCodeOptions()
{
  openWebserverQrCode(optionsDialog);
}

void MainWindow::openWebserverQrCode(QWidget *parent)
{
  // Generate QR code if widget is visible and server running
  QString urlString = NavApp::getWebController()->getUrl(false /* useIpAddress */).toString();
  QString urlStringIp = NavApp::getWebController()->getUrl(true /* useIpAddress */).toString();

  atools::gui::QrCodeDialog dialog(parent, {urlString, urlStringIp}, {tr("Computer Name"), tr("IP Address")},
                                   {tr("Scan the QR code to open the web address<br/>"
                                       "<a href=\"%1\">%1</a>.").arg(urlString),
                                    tr("Scan QR code to open web address<br/>"
                                       "<a href=\"%1\">%1</a>.<br/>"
                                       "Note that the IP Address can change between reboots.").arg(urlStringIp)},
                                   QApplication::applicationName() % tr(" - QR code for Web Server"),
                                   "WEBSERVER.html#qrcode");
  dialog.setHelpOnlineUrl(lnm::helpOnlineUrl);
  dialog.setHelpLanguageOnline(lnm::helpLanguageOnline());

  dialog.exec();
}

void MainWindow::debugDumpContainerSizes() const
{
  qDebug() << Q_FUNC_INFO << "======================================";
  if(windReporter != nullptr)
    windReporter->debugDumpContainerSizes();
  if(weatherReporter != nullptr)
    weatherReporter->debugDumpContainerSizes();
  if(NavApp::getOnlinedataController() != nullptr)
    NavApp::getOnlinedataController()->debugDumpContainerSizes();
  if(NavApp::getConnectClient() != nullptr)
    NavApp::getConnectClient()->debugDumpContainerSizes();
  qDebug() << Q_FUNC_INFO << "======================================";
}
