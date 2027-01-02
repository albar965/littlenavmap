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

#include "infocontroller.h"

#include "app/navapp.h"
#include "atools.h"
#include "common/constants.h"
#include "common/htmlinfobuilder.h"
#include "common/mapcolors.h"
#include "common/maptools.h"
#include "fs/sc/simconnectdata.h"
#include "gui/desktopservices.h"
#include "gui/helphandler.h"
#include "gui/linktooltiphandler.h"
#include "gui/statusbar.h"
#include "gui/tabwidgethandler.h"
#include "gui/tools.h"
#include "info/aircraftprogressconfig.h"
#include "logbook/logdatacontroller.h"
#include "mapgui/mapwidget.h"
#include "online/onlinedatacontroller.h"
#include "options/optiondata.h"
#include "query/airportquery.h"
#include "query/airspacequeries.h"
#include "query/airwaytrackquery.h"
#include "query/mapquery.h"
#include "route/route.h"
#include "settings/settings.h"
#include "ui_mainwindow.h"
#include "userdata/userdatacontroller.h"
#include "util/htmlbuilder.h"
#include "weather/weathercontext.h"
#include "weather/weathercontexthandler.h"

#include <QUrlQuery>

using atools::util::HtmlBuilder;
using atools::fs::sc::SimConnectAircraft;
using atools::fs::sc::SimConnectUserAircraft;

namespace ahtml = atools::util::html;

InfoController::InfoController(QWidget *parent)
  : QObject(parent), parentWidget(parent)
{
  lastSimData = new atools::fs::sc::SimConnectData;
  currentSearchResult = new map::MapResult;
  savedSearchResult = new map::MapResult;

  queries = QueryManager::instance()->getQueriesGui();

  // Only GUI usage
  infoBuilder = new HtmlInfoBuilder(queries, true /* info */, false /* print */, false /* webParam */, true /* verbose */);

  // Add tooltips to links ==================================================================
  Ui::MainWindow *ui = NavApp::getMainUi();
  linkTooltipHandler = new atools::gui::LinkTooltipHandler(this);
  linkTooltipHandler->setShowTooltips(OptionData::instance().getFlags().testFlag(opts::ENABLE_TOOLTIPS_LINK));
  linkTooltipHandler->addWidgets({ui->textBrowserAirportInfo, ui->textBrowserRunwayInfo, ui->textBrowserComInfo,
                                  ui->textBrowserApproachInfo, ui->textBrowserNearestInfo, ui->textBrowserWeatherInfo,
                                  ui->textBrowserNavaidInfo, ui->textBrowserUserpointInfo, ui->textBrowserAirspaceInfo,
                                  ui->textBrowserLogbookInfo, ui->textBrowserCenterInfo, ui->textBrowserClientInfo,
                                  ui->textBrowserAircraftInfo, ui->textBrowserAircraftProgressInfo, ui->textBrowserAircraftAiInfo});

  // The keys have to match the query item key "tooltip" to provide a tooltip ============================
  // egrep -o 'tooltip=\w+' ../common/htmlinfobuilder.cpp | sort | uniq
  // Show in information ===========================================
  linkTooltipHandler->addUrlTooltip(QStringLiteral("infoairport"), tr("View airport information"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("infovor"), tr("View VOR information"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("infondb"), tr("View NDB information"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("infowaypoint"), tr("View waypoint information"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("infoils"), tr("View ILS information"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("infonavaid"), tr("View navaid information"));

  // Show on map ===========================================
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showaircraft"), tr("Show the aircraft on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showairport"), tr("Show the airport on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showairspace"), tr("Show and highlight the airspace on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showairway"), tr("Show and highlight the airway on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showrunwayend"), tr("Show the runway end on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showhelipad"), tr("Show the helipad on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showils"), tr("Show the ILS on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showlog"), tr("Show the logbook entry and similar entries on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("shownavaid"), tr("Show the navaid on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showndb"), tr("Show the NDB on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showpos"), tr("Show the position on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showstart"), tr("Show the start position on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showuserpoint"), tr("Show the userpoint on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showvor"), tr("Show the VOR on the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showwaypoint"), tr("Show the waypoint on the map"));

  // Show procedures ===========================================
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showprocs"),
                                    tr("View all procedures of the airport in the procedures tab"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showprocsarrival"),
                                    tr("View arrival and approach procedures of the airport in the procedures tab"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showprocsdepart"),
                                    tr("View departure procedures of the airport in the procedures tab"));

  // Hide features ===========================================
  linkTooltipHandler->addUrlTooltip(QStringLiteral("hideonlineairspaces"), tr("Remove highlighted online airspaces from the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("hideairways"), tr("Remove highlighted airways and tracks from the map"));
  linkTooltipHandler->addUrlTooltip(QStringLiteral("hideairspaces"), tr("Remove highlighted airspaces from the map"));

  // Web and file manager ===========================================
#if  defined(Q_OS_WIN)
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showfilepath"), tr("Show the file in Windows Explorer"));
#elif defined(Q_OS_MACOS)
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showfilepath"), tr("Show the file in Apple Finder"));
#else
  linkTooltipHandler->addUrlTooltip(QStringLiteral("showfilepath"), tr("Show the file in a file manager"));
#endif

  QPushButton *pushButtonInfoHelp = new QPushButton(QIcon(":/littlenavmap/resources/icons/help.svg"), QString(),
                                                    ui->tabWidgetInformation);
  pushButtonInfoHelp->setToolTip(tr("Show help for the information window"));
  pushButtonInfoHelp->setStatusTip(tr("Show help for the information window"));

  tabHandlerInfo = new atools::gui::TabWidgetHandler(ui->tabWidgetInformation, {pushButtonInfoHelp},
                                                     QIcon(":/littlenavmap/resources/icons/tabbutton.svg"),
                                                     tr("Open or close tabs"));
  tabHandlerInfo->init(ic::TabInfoIds, lnm::INFOWINDOW_WIDGET_TABS);
  tabHandlerInfo->setStyleCallback(std::bind(&NavApp::applyStyleSheetMenu, std::placeholders::_1));

  tabHandlerAirportInfo = new atools::gui::TabWidgetHandler(ui->tabWidgetAirport, {},
                                                            QIcon(":/littlenavmap/resources/icons/tabbutton.svg"),
                                                            tr("Open or close tabs"));
  tabHandlerAirportInfo->init(ic::TabAirportInfoIds, lnm::INFOWINDOW_WIDGET_AIRPORT_TABS);
  tabHandlerAirportInfo->setStyleCallback(std::bind(&NavApp::applyStyleSheetMenu, std::placeholders::_1));

  QPushButton *pushButtonAircraftHelp = new QPushButton(QIcon(":/littlenavmap/resources/icons/help.svg"), QString(),
                                                        ui->tabWidgetAircraft);
  pushButtonAircraftHelp->setToolTip(tr("Show help for the aircraft window"));
  pushButtonAircraftHelp->setStatusTip(tr("Show help for the aircraft window"));

  tabHandlerAircraft = new atools::gui::TabWidgetHandler(ui->tabWidgetAircraft, {pushButtonAircraftHelp},
                                                         QIcon(":/littlenavmap/resources/icons/tabbutton.svg"),
                                                         tr("Open or close tabs"));
  tabHandlerAircraft->init(ic::TabAircraftIds, lnm::INFOWINDOW_WIDGET_AIRCRAFT_TABS);
  tabHandlerAircraft->setStyleCallback(std::bind(&NavApp::applyStyleSheetMenu, std::placeholders::_1));

  // Set search path to silence text browser warnings - information window ============================
  QStringList paths({QApplication::applicationDirPath()});
  ui->textBrowserAirportInfo->setSearchPaths(paths);
  ui->textBrowserRunwayInfo->setSearchPaths(paths);
  ui->textBrowserComInfo->setSearchPaths(paths);
  ui->textBrowserApproachInfo->setSearchPaths(paths);
  ui->textBrowserNearestInfo->setSearchPaths(paths);
  ui->textBrowserWeatherInfo->setSearchPaths(paths);
  ui->textBrowserNavaidInfo->setSearchPaths(paths);
  ui->textBrowserUserpointInfo->setSearchPaths(paths);
  ui->textBrowserAirspaceInfo->setSearchPaths(paths);
  ui->textBrowserLogbookInfo->setSearchPaths(paths);
  ui->textBrowserCenterInfo->setSearchPaths(paths);
  ui->textBrowserClientInfo->setSearchPaths(paths);

  // Set search path to silence text browser warnings - aircraft progress window ============================
  ui->textBrowserAircraftInfo->setSearchPaths(paths);
  ui->textBrowserAircraftProgressInfo->setSearchPaths(paths);
  ui->textBrowserAircraftAiInfo->setSearchPaths(paths);

  // Inactive texts, tooltips and placeholders
  waitingForUpdateText = tr("Little Navmap is connected to %1.\n\n"
                            "Prepare the flight and load your aircraft in the simulator to see progress updates.");

  notConnectedText = tr("Not connected to simulator.\n\n"
                        "Go to the main menu -> \"Tools\" -> \"Connect to Flight Simulator\" "
                        "or press \"Ctrl+Shift+C\".\n"
                        "Then select the simulator and click \"Connect\".",
                        "Keep instructions in sync with translated menus and shortcuts");

  noAirportText = tr("No airport selected.\n\n"
                     "Right-click on an airport on the map, flight plan table or airport search result table and "
                     "select \"Show Information\".",
                     "Keep instructions in sync with translated menus and shortcuts");

  noNavaidText = tr("No navaid or airway selected.\n\n"
                    "Right-click on a navaid or airway on the map, a navaid in the flight plan table or "
                    "in the navaid search result table and select \"Show Information\".",
                    "Keep instructions in sync with translated menus and shortcuts");

  noAirspaceText = tr("No airspace selected.\n\n"
                      "Right-click on an airspace on the map and select \"Show Information\".",
                      "Keep instructions in sync with translated menus and shortcuts");

  noUserpointText = tr("No userpoint selected.\n\n"
                       "Right-click on a userpoint on the map or the userpoint search result table and "
                       "select \"Show Information\".",
                       "Keep instructions in sync with translated menus and shortcuts");

  noLogbookText = tr("No logbook entry selected.\n\n"
                     "Right-click on a logbook entry preview on the map or in the logbook search result table and "
                     "select \"Show Information\".",
                     "Keep instructions in sync with translated menus and shortcuts");

  aircraftProgressConfig = new AircraftProgressConfig(parentWidget);

  // ==================================================================================
  // Create a configuration push button and place it into the aircraft progress info text browser
  pushButtonConfig = new QPushButton(QIcon(":/littlenavmap/resources/icons/settingsroute.svg"),
                                     QString(), ui->textBrowserAircraftProgressInfo->viewport());
  pushButtonConfig->setToolTip(tr("Select the fields to show in the aircraft progress tab."));
  pushButtonConfig->setSizePolicy(QSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed));

  // Create a layout to position the button automatically
  QVBoxLayout *layout = new QVBoxLayout(ui->textBrowserAircraftProgressInfo->viewport());
  layout->setContentsMargins(5, 5, 5, 5);
  layout->setSpacing(0);
  layout->addWidget(pushButtonConfig, 0, Qt::AlignRight); // Add button to the right
  layout->addSpacerItem(new QSpacerItem(10, 10, QSizePolicy::Minimum, QSizePolicy::Expanding)); // Move button up with spacer
  connect(pushButtonConfig, &QPushButton::clicked, this, &InfoController::progressConfigurationClicked);

  // Create context menu connections for progress text browser ===========================
  connect(ui->textBrowserAircraftProgressInfo, &QTextBrowser::customContextMenuRequested, this, &InfoController::showProgressContextMenu);
  connect(ui->actionInfoDisplayOptions, &QAction::triggered, this, &InfoController::progressConfigurationClicked);

  // ==================================================================================
  // Create connections for "Map" links in text browsers
  connect(ui->textBrowserAirportInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserRunwayInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserComInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserApproachInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserNearestInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserWeatherInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserNavaidInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserUserpointInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserAirspaceInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserLogbookInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);

  connect(ui->textBrowserCenterInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserClientInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);

  connect(ui->textBrowserAircraftInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserAircraftProgressInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);
  connect(ui->textBrowserAircraftAiInfo, &QTextBrowser::anchorClicked, this, &InfoController::anchorClicked);

  connect(tabHandlerAircraft, &atools::gui::TabWidgetHandler::tabChanged, this, &InfoController::currentAircraftTabChanged);
  connect(tabHandlerInfo, &atools::gui::TabWidgetHandler::tabChanged, this, &InfoController::currentInfoTabChanged);
  connect(tabHandlerAirportInfo, &atools::gui::TabWidgetHandler::tabChanged, this, &InfoController::currentAirportInfoTabChanged);

  connect(ui->dockWidgetAircraft, &QDockWidget::visibilityChanged, this, &InfoController::visibilityChangedAircraft);
  connect(ui->dockWidgetInformation, &QDockWidget::visibilityChanged, this, &InfoController::visibilityChangedInfo);

  connect(pushButtonInfoHelp, &QPushButton::clicked, this, &InfoController::helpInfoClicked);
  connect(pushButtonAircraftHelp, &QPushButton::clicked, this, &InfoController::helpAircraftClicked);

  clearInfoTextBrowsers();
}

void InfoController::helpInfoClicked()
{
  // https://www.littlenavmap.org/manuals/littlenavmap/release/latest/en/INFO.html
  atools::gui::HelpHandler::openHelpUrlWeb(
    NavApp::getMainUi()->dockWidgetInformation, lnm::helpOnlineUrl + QStringLiteral("INFO.html"), lnm::helpLanguageOnline());
}

void InfoController::helpAircraftClicked()
{
  atools::gui::HelpHandler::openHelpUrlWeb(
    NavApp::getMainUi()->dockWidgetAircraft, lnm::helpOnlineUrl + QStringLiteral("INFO.html#simulator-aircraft-dock-window"),
    lnm::helpLanguageOnline());
}

InfoController::~InfoController()
{
  ATOOLS_DELETE_LOG(linkTooltipHandler);
  ATOOLS_DELETE_LOG(aircraftProgressConfig);
  ATOOLS_DELETE_LOG(tabHandlerInfo);
  ATOOLS_DELETE_LOG(tabHandlerAirportInfo);
  ATOOLS_DELETE_LOG(tabHandlerAircraft);
  ATOOLS_DELETE_LOG(infoBuilder);
  ATOOLS_DELETE_LOG(lastSimData);
  ATOOLS_DELETE_LOG(currentSearchResult);
  ATOOLS_DELETE_LOG(savedSearchResult);
  ATOOLS_DELETE_LOG(pushButtonConfig);
}

QString InfoController::getConnectionTypeText()
{
  if(NavApp::isNetworkConnect())
    return tr("Little Navconnect");
  else if(NavApp::isXpConnect())
    return tr("X-Plane");
  else if(NavApp::isSimConnect())
#if defined(SIMCONNECT_BUILD_WIN64)
    return tr("MSFS");

#elif defined(SIMCONNECT_BUILD_WIN32)
    return tr("FSX or P3D");

#else
    return tr("FSX, P3D or MSFS");

#endif

  return QString();
}

void InfoController::showProgressContextMenu(const QPoint& point)
{
  Ui::MainWindow *ui = NavApp::getMainUi();

  QMenu *menu = ui->textBrowserAircraftProgressInfo->createStandardContextMenu();
  menu->setToolTipsVisible(NavApp::isMenuToolTipsVisible());
  menu->addAction(ui->actionInfoDisplayOptions);

  NavApp::applyStyleSheetMenu(menu);
  menu->exec(ui->textBrowserAircraftProgressInfo->mapToGlobal(point) + QPoint(3, 3));
  delete menu;
}

void InfoController::visibilityChangedAircraft(bool visible)
{
  // Avoid spurious events that appear on shutdown and cause crashes
  if(!atools::gui::Application::isShuttingDown() && visible)
    currentAircraftTabChanged(tabHandlerAircraft->getCurrentTabId());
}

void InfoController::visibilityChangedInfo(bool visible)
{
  // Avoid spurious events that appear on shutdown and cause crashes
  if(!atools::gui::Application::isShuttingDown() && visible)
  {
    currentInfoTabChanged(tabHandlerInfo->getCurrentTabId());
    currentAirportInfoTabChanged(tabHandlerAirportInfo->getCurrentTabId());
  }
}

void InfoController::currentAircraftTabChanged(int id)
{
  // Avoid spurious events that appear on shutdown and cause crashes
  if(!atools::gui::Application::isShuttingDown())
  {
    // Update new tab to avoid half a second delay or obsolete information
    switch(static_cast<ic::TabAircraftId>(id))
    {
      case ic::AIRCRAFT_USER:
        updateUserAircraftText();
        break;
      case ic::AIRCRAFT_USER_PROGRESS:
        updateAircraftProgressText();
        break;
      case ic::AIRCRAFT_AI:
        updateAiAircraftText();
        break;
    }
  }
}

void InfoController::currentInfoTabChanged(int id)
{
  // Update new tab to avoid delay or obsolete information
  switch(static_cast<ic::TabInfoId>(id))
  {
    case ic::INFO_AIRPORT:
      // Tab of airport tabs - pass signal along
      currentAirportInfoTabChanged(tabHandlerAirportInfo->getCurrentTabId());
      break;

    case ic::INFO_NAVAID:
      updateNavaidInternal(*currentSearchResult, true /* bearing changed */, false /* scrollToTop */, false /* forceUpdate */);
      break;

    case ic::INFO_USERPOINT:
      updateUserpointInternal(*currentSearchResult, true /* bearing changed */, false /* scrollToTop */, false /* forceUpdate */);
      break;

    case ic::INFO_LOGBOOK:
      updateLogEntryInternal(*currentSearchResult, true /* bearing changed */, false /* scrollToTop */, false /* forceUpdate */);
      break;

    case ic::INFO_AIRSPACE:
    case ic::INFO_ONLINE_CLIENT:
    case ic::INFO_ONLINE_CENTER:
      break;
  }
}

void InfoController::currentAirportInfoTabChanged(int id)
{
  // Update new tab to avoid delay or obsolete information
  switch(static_cast<ic::TabAirportInfoId>(id))
  {
    case ic::INFO_AIRPORT_OVERVIEW:
      updateAirportInternal(false /* new */, true /* bearing changed */, false /* scrollToTop */, false /* forceWeatherUpdate */);
      break;

    case ic::INFO_AIRPORT_RUNWAYS:
    case ic::INFO_AIRPORT_COM:
    case ic::INFO_AIRPORT_APPROACHES:
    case ic::INFO_AIRPORT_NEAREST:
    case ic::INFO_AIRPORT_WEATHER:
      break;
  }
}

void InfoController::progressConfigurationClicked()
{
  qDebug() << Q_FUNC_INFO;
  aircraftProgressConfig->progressConfiguration();
  aircraftProgressConfig->saveState();
  updateProgress();
}

void InfoController::anchorClicked(const QUrl& url)
{
  qDebug() << Q_FUNC_INFO << url;

  const static QStringList URL_SCHEMES({QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("ftp"), QStringLiteral("file")});

  if(URL_SCHEMES.contains(url.scheme()))
    // Open a normal link or file from the userpoint description
    atools::gui::DesktopServices::openUrl(parentWidget, url);
  else if(url.scheme() == QStringLiteral("lnm"))
  {
    // Internal link like "show on map"
    QUrlQuery query(url);
    MapWidget *mapWidget = NavApp::getMapWidgetGui();
    AirportQuery *airportQuerySim = queries->getAirportQuerySim();

    map::MapTypes type(map::NONE);
    int id = -1;
    if(query.hasQueryItem(QStringLiteral("type")))
      type = query.queryItemValue(QStringLiteral("type")).toULongLong();
    if(query.hasQueryItem(QStringLiteral("id")))
      id = query.queryItemValue(QStringLiteral("id")).toInt();

    const QString host = url.host();

    // "lnm://hideairspaces"
    if(host == QStringLiteral("hideairspaces"))
    {
      // Hide normal airspace highlights from information window =========================================
      mapWidget->clearAirspaceHighlightsNormal();
      updateAllInformation();
      emit updateHighlightActionStates();
    }
    if(host == QStringLiteral("hideonlineairspaces"))
    {
      // Hide online airspace highlights from information window =========================================
      mapWidget->clearAirspaceHighlightsOnline();
      updateAllInformation();
      emit updateHighlightActionStates();
    }
    else if(host == QStringLiteral("hideairways"))
    {
      // Hide airway highlights from information window =========================================
      mapWidget->clearAirwayHighlights();
      updateAllInformation();
      emit updateHighlightActionStates();
    }
    else if(host == QStringLiteral("info"))
    {
      // "lnm://info?id=%1&type=%2"
      if(id != -1 && type != map::NONE)
      {
        map::MapResult result;
        queries->getMapQuery()->getMapObjectById(result, type, map::MapAirspaceSources(), id, false /* airportFromNavDatabase */);
        showInformation(result);
      }
    }
    else if(host == QStringLiteral("show"))
    {
      if(query.hasQueryItem(QStringLiteral("west")) && query.hasQueryItem(QStringLiteral("north")) &&
         query.hasQueryItem(QStringLiteral("east")) && query.hasQueryItem(QStringLiteral("south")))
      {
        // Zoom to rect =========================================
        emit showRect(atools::geo::Rect(query.queryItemValue(QStringLiteral("west")).toFloat(),
                                        query.queryItemValue(QStringLiteral("north")).toFloat(),
                                        query.queryItemValue(QStringLiteral("east")).toFloat(),
                                        query.queryItemValue(QStringLiteral("south")).toFloat()), false /* doubleClick */);
      }
      else if(query.hasQueryItem(QStringLiteral("lonx")) && query.hasQueryItem(QStringLiteral("laty")))
      {
        // Zoom to position =========================================
        float distanceKm = 0.f; // Default is set by user for no doubleClick
        if(query.hasQueryItem(QStringLiteral("distance")))
          distanceKm = query.queryItemValue(QStringLiteral("distance")).toFloat();

        emit showPos(atools::geo::Pos(query.queryItemValue(QStringLiteral("lonx")), query.queryItemValue(QStringLiteral("laty"))),
                     distanceKm, false /* doubleClick */);
      }
      else if(id != -1 && type != map::NONE)
      {
        // Zoom to an map object =========================================
        if(type == map::AIRPORT)
          // Show airport by id ================================================
          emit showRect(airportQuerySim->getAirportById(id).bounding, false);
        else if(type == map::AIRSPACE)
        {
          // Show airspaces by id and source ================================================
          map::MapAirspaceSources src(query.queryItemValue(QStringLiteral("source")).toInt());

          // Append airspace to current highlight list if not already present
          map::MapAirspace airspace = queries->getAirspaceQueries()->getAirspaceById({id, src});

          QList<map::MapAirspace> airspaceHighlights = mapWidget->getAirspaceHighlights();
          if(!maptools::containsId(airspaceHighlights, airspace.id))
            airspaceHighlights.append(airspace);
          mapWidget->changeAirspaceHighlights(airspaceHighlights);

          updateAllInformation();
          emit updateHighlightActionStates();
          emit showRect(airspace.bounding, false);
        }
        else if(type == map::AIRWAY)
        {
          // Show full airways by id ================================================
          map::MapAirway airway = queries->getAirwayTrackQuery()->getAirwayById(id);

          // Get all airway segments and the bounding rectangle
          atools::geo::Rect bounding;
          QList<map::MapAirway> airways;
          queries->getAirwayTrackQuery()->getAirwayFull(airways, bounding, airway.name, airway.fragment);

          QList<QList<map::MapAirway> > airwayHighlights = mapWidget->getAirwayHighlights();
          airwayHighlights.append(airways);
          mapWidget->changeAirwayHighlights(airwayHighlights);

          updateAllInformation();
          emit updateHighlightActionStates();
          emit showRect(bounding, false);
        }
        else if(type == map::ILS)
          // Show ILS by bounding rectangle ================================================
          emit showRect(queries->getMapQuery()->getIlsById(id).bounding, false);
        else if(type == map::LOGBOOK)
        {
          // Show logbook track by bounding rectangle and in search ================================================
          LogdataController *logController = NavApp::getLogdataController();
          map::MapLogbookEntry logEntry = logController->getLogEntryById(id);

          emit showRect(logEntry.bounding(), false);
          emit showInSearch(map::LOGBOOK, logController->getLogEntryRecordByIdForShowInSearch(logEntry), true /* select */);
        }
        else
          qWarning() << Q_FUNC_INFO << "Unknwown type" << url << type;
      }
      else if(query.hasQueryItem(QStringLiteral("airport")))
      {
        // Airport ident from AI aircraft progress
        atools::geo::Pos pos;

        if(query.hasQueryItem(QStringLiteral("aplonx")) && query.hasQueryItem(QStringLiteral("aplaty")))
          pos = atools::geo::Pos(query.queryItemValue(QStringLiteral("aplonx")), query.queryItemValue(QStringLiteral("aplaty")));

        QList<map::MapAirport> airports = airportQuerySim->getAirportsByOfficialIdent(query.queryItemValue(QStringLiteral("airport")),
                                                                                      pos.isValid() ? &pos : nullptr);

        if(!airports.isEmpty())
          emit showRect(airports.constFirst().bounding, false);
        else
          qWarning() << Q_FUNC_INFO << "No airport found for" << query.queryItemValue("airport");
      }
      else if(query.hasQueryItem(QStringLiteral("filepath")))
        // Show path in any OS dependent file manager. Selects the file in Windows Explorer.
        atools::gui::DesktopServices::openFile(parentWidget, query.queryItemValue(QStringLiteral("filepath")),
                                               true /* showInFileManager */);
      else
        qWarning() << Q_FUNC_INFO << "Unknwown URL" << url;
    }
    else if(host == QStringLiteral("showprocsdepart") && id != -1 && type != map::NONE)
      emit showProcedures(airportQuerySim->getAirportById(id), true /* departureFilter */, false /* arrivalFilter */);
    else if(host == QStringLiteral("showprocsarrival") && id != -1 && type != map::NONE)
      emit showProcedures(airportQuerySim->getAirportById(id), false /* departureFilter */, true /* arrivalFilter */);
    else if(host == QStringLiteral("showprocs") && id != -1 && type != map::NONE)
      emit showProcedures(airportQuerySim->getAirportById(id), false /* departureFilter */, false /* arrivalFilter */);
  }

  // Remember clicked text edit to clear the unwanted selection on next update when calling updateTextEdit()
  QTextEdit *textEdit = dynamic_cast<QTextEdit *>(sender());
  if(textEdit != nullptr)
    anchorsClicked.insert(textEdit);
}

void InfoController::saveState() const
{
  // Store currently shown map objects in a string list containing id and type
  map::MapRefList refs;
  for(const map::MapAirport& airport  : std::as_const(currentSearchResult->airports))
    refs.append(map::MapRef(airport.id, map::AIRPORT));

  for(const map::MapAirportMsa& msa  : std::as_const(currentSearchResult->airportMsa))
    refs.append(map::MapRef(msa.id, map::AIRPORT_MSA));

  for(const map::MapVor& vor : std::as_const(currentSearchResult->vors))
    refs.append(map::MapRef(vor.id, map::VOR));

  for(const map::MapNdb& ndb : std::as_const(currentSearchResult->ndbs))
    refs.append(map::MapRef(ndb.id, map::NDB));

  for(const map::MapWaypoint& waypoint : std::as_const(currentSearchResult->waypoints))
    refs.append(map::MapRef(waypoint.id, map::WAYPOINT));

  for(const map::MapIls& ils : std::as_const(currentSearchResult->ils))
    refs.append(map::MapRef(ils.id, map::ILS));

  for(const map::MapHolding& holding : std::as_const(currentSearchResult->holdings))
    refs.append(map::MapRef(holding.id, map::HOLDING));

  for(const map::MapUserpoint& userpoint: std::as_const(currentSearchResult->userpoints))
    refs.append(map::MapRef(userpoint.id, map::USERPOINT));

  for(const map::MapLogbookEntry& logEntry : std::as_const(currentSearchResult->logbookEntries))
    refs.append(map::MapRef(logEntry.id, map::LOGBOOK));

  for(const map::MapAirway& airway : std::as_const(currentSearchResult->airways))
    refs.append(map::MapRef(airway.id, map::AIRWAY));

  // Save list =====================================================
  atools::settings::Settings& settings = atools::settings::Settings::instance();
  QStringList refList;
  for(const map::MapRef& ref : refs)
    refList.append(QStringLiteral("%1;%2").arg(ref.id).arg(ref.objType));
  settings.setValue(lnm::INFOWINDOW_CURRENTMAPOBJECTS, refList.join(QStringLiteral(";")));

  // Save airspaces =====================================================
  refList.clear();
  for(const map::MapAirspace& airspace : std::as_const(currentSearchResult->airspaces))
  {
    // Do not save online airspace ids since they will change on next startup
    if(!airspace.isOnline())
      refList.append(QStringLiteral("%1;%2").arg(airspace.id).arg(airspace.src));
  }
  settings.setValue(lnm::INFOWINDOW_CURRENTAIRSPACES, refList.join(QStringLiteral(";")));

  tabHandlerInfo->saveState();
  tabHandlerAirportInfo->saveState();
  tabHandlerAircraft->saveState();
  aircraftProgressConfig->saveState();
}

void InfoController::restoreState()
{
  tabHandlerInfo->restoreState();
  tabHandlerAirportInfo->restoreState();
  tabHandlerAircraft->restoreState();
  aircraftProgressConfig->restoreState();

  updateTextBrowserFontSizes();
  updateAircraftInfo();
}

void InfoController::restoreInformation()
{
  if(OptionData::instance().getFlags().testFlag(opts::STARTUP_LOAD_INFO) && !NavApp::isSafeModeFlagSet(safemode::SAFE_MODE_INFO_SEARCH))
  {
    // Go through the string and collect all objects in the MapSearchResult
    map::MapResult res;

    // All objects =================================
    QString refsStr = atools::settings::Settings::instance().valueStr(lnm::INFOWINDOW_CURRENTMAPOBJECTS);
    QStringList refsStrList = refsStr.split(QStringLiteral(";"), Qt::SkipEmptyParts);
    for(int i = 0; i < refsStrList.size(); i += 2)
      queries->getMapQuery()->getMapObjectById(res, map::MapTypes(refsStrList.value(i + 1).toULongLong()), map::AIRSPACE_SRC_NONE,
                                               refsStrList.value(i).toInt(), false /* airport from nav database */);

    // Airspaces =================================
    refsStr = atools::settings::Settings::instance().valueStr(lnm::INFOWINDOW_CURRENTAIRSPACES);
    refsStrList = refsStr.split(QStringLiteral(";"), Qt::SkipEmptyParts);
    for(int i = 0; i < refsStrList.size(); i += 2)
    {
      map::MapAirspaceId id;
      id.id = refsStrList.value(i).toInt();
      id.src = static_cast<map::MapAirspaceSource>(refsStrList.value(i + 1).toInt());
      res.airspaces.append(queries->getAirspaceQueries()->getAirspaceById(id));
    }

    // Remove wrong objects
    res.removeInvalid();

    showInformationInternal(res, false /* showWindows */, false /* scrollToTop */, true /* forceUpdate */);
  }
}

void InfoController::updateAirport()
{
  updateAirportInternal(false /* new */, false /* bearing change*/, false /* scrollToTop */, false /* forceWeatherUpdate */);
}

void InfoController::updateAirportWeather()
{
  updateAirportInternal(false /* new */, false /* bearing change*/, false /* scrollToTop */, true /* forceWeatherUpdate */);
}

void InfoController::routeChanged(bool, bool)
{
  updateAirportInternal(false /* new */, true /* bearing change*/, false /* scrollToTop */, false /* forceWeatherUpdate */);
}

void InfoController::updateProgress()
{
  HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());
  Ui::MainWindow *ui = NavApp::getMainUi();

  if(atools::gui::canTextEditUpdate(ui->textBrowserAircraftProgressInfo))
  {
    // ok - scrollbars not pressed
    html.clear();
    html.setIdBits(aircraftProgressConfig->getEnabledBits());
    infoBuilder->aircraftProgressText(lastSimData->getUserAircraftConst(), html, &NavApp::getRouteConst());
    updateTextEdit(ui->textBrowserAircraftProgressInfo, html.getHtml(), QString(), false /* scrollToTop*/, true /* keepSelection */);
  }
}

void InfoController::updateAirportInternal(bool newAirport, bool bearingChange, bool scrollToTop, bool forceWeatherUpdate)
{
  if(databaseLoadStatus)
    return;

  if(currentSearchResult->hasAirports())
  {
    map::WeatherContext currentWeatherContext;
    bool weatherChanged =
      NavApp::getWeatherContextHandler()->buildWeatherContextInfoFull(currentWeatherContext, currentSearchResult->airports.constFirst());

    if(newAirport || weatherChanged || bearingChange || forceWeatherUpdate)
    {
      const Route *route = &NavApp::getRouteConst();
      // Update airport overview ==============================================
      HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());
      Ui::MainWindow *ui = NavApp::getMainUi();
      map::MapAirport airport;
      queries->getAirportQuerySim()->getAirportById(airport, currentSearchResult->airports.constFirst().id);
      infoBuilder->airportText(airport, currentWeatherContext, html, route);

      // Leave position for weather or bearing updates
      updateTextEdit(ui->textBrowserAirportInfo, html.getHtml(), noAirportText, scrollToTop, !scrollToTop /* keepSelection */);

      if(newAirport || weatherChanged || forceWeatherUpdate)
      {
        // Update airport runways ==============================================
        html.clear();
        infoBuilder->runwayText(airport, html, route);

        // Leave position for weather updates
        updateTextEdit(ui->textBrowserRunwayInfo, html.getHtml(), noAirportText, scrollToTop, !scrollToTop /* keepSelection */);

        // Update airport weather ==============================================
        html.clear();
        infoBuilder->weatherText(currentWeatherContext, airport, html, route);

        // Leave position for weather updates
        updateTextEdit(ui->textBrowserWeatherInfo, html.getHtml(), noAirportText, scrollToTop, !scrollToTop /* keepSelection */);
      }
    }
  }
}

void InfoController::clearInfoTextBrowsers()
{
  Ui::MainWindow *ui = NavApp::getMainUi();

  clearTextEdit(ui->textBrowserAirportInfo, noAirportText);
  clearTextEdit(ui->textBrowserRunwayInfo, noAirportText);
  clearTextEdit(ui->textBrowserComInfo, noAirportText);
  clearTextEdit(ui->textBrowserApproachInfo, noAirportText);
  clearTextEdit(ui->textBrowserNearestInfo, noAirportText);
  clearTextEdit(ui->textBrowserWeatherInfo, noAirportText);
  clearTextEdit(ui->textBrowserNavaidInfo, noNavaidText);
  clearTextEdit(ui->textBrowserUserpointInfo, noUserpointText);
  clearTextEdit(ui->textBrowserLogbookInfo, noLogbookText);
  clearTextEdit(ui->textBrowserAirspaceInfo, noAirspaceText);
  clearTextEdit(ui->textBrowserClientInfo, QString());
  clearTextEdit(ui->textBrowserCenterInfo, QString());
}

void InfoController::showInformation(map::MapResult result)
{
  showInformationInternal(result, true /* showWindows */, true /* scrollToTop */, false /* forceUpdate */);
}

void InfoController::updateAllInformation()
{
  showInformationInternal(*currentSearchResult, false /* showWindows */, false /* scrollToTop */, false /* forceUpdate */);
}

void InfoController::updateAllInformationDataChanged()
{
  showInformationInternal(*currentSearchResult, false /* showWindows */, false /* scrollToTop */, true /* forceUpdate */);
}

void InfoController::onlineNetworkChanged()
{
  // Clear display
  NavApp::getMainUi()->textBrowserCenterInfo->clear();

  // Remove all online network airspaces from current result
  QList<map::MapAirspace> airspaces;
  for(const map::MapAirspace& airspace : std::as_const(currentSearchResult->airspaces))
    if(!airspace.isOnline())
      airspaces.append(airspace);
  currentSearchResult->airspaces = airspaces;

  showInformationInternal(*currentSearchResult, false /* showWindows */, false /* scrollToTop */, true /* forceUpdate */);
}

void InfoController::onlineClientAndAtcUpdated()
{
  showInformationInternal(*currentSearchResult, false /* showWindows */, false /* scrollToTop */, true /* forceUpdate */);
}

/* Show information in all tabs but do not show dock */
void InfoController::showInformationInternal(map::MapResult result, bool showWindows, bool scrollToTop, bool forceUpdate)
{
#ifdef DEBUG_INFORMATION
  qDebug() << Q_FUNC_INFO << "======================================================";
  qDebug() << Q_FUNC_INFO << "result" << result;
  qDebug() << Q_FUNC_INFO << "currentSearchResult" << *currentSearchResult;
#endif

  // Flags used to decide which tab and window to raise
  bool foundAirport = false, foundNavaid = false, foundUserpoint = false, foundUserAircraft = false,
       foundUserAircraftShadow = false, foundAiAircraft = false, foundOnlineClient = false, foundAirspace = false,
       foundLogbookEntry = false, foundOnlineCenter = false;

  HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());

  Ui::MainWindow *ui = NavApp::getMainUi();
  MapWidget *mapWidget = NavApp::getMapWidgetGui();
  OnlinedataController *onlineDataController = NavApp::getOnlinedataController();

  // Check for shadowed user aircraft ======================================
  currentSearchResult->userAircraft = result.userAircraft;
  foundUserAircraft = currentSearchResult->userAircraft.isValid();
  if(foundUserAircraft)
    foundUserAircraftShadow = currentSearchResult->userAircraft.getAircraft().isOnlineShadow();

  // Filter online and AI aircraft with shadows ============================================================
  if(!result.aiAircraft.isEmpty() || !result.onlineAircraft.isEmpty())
  {
    QList<map::MapAiAircraft> aiAircraftList;
    QList<map::MapOnlineAircraft> onlineAircraftList;
    QSet<int> onlineIds;

    // Get shadowed online aircraft from AI shadows ====================
    for(const map::MapAiAircraft& mapAiAircraft : std::as_const(result.aiAircraft))
    {
      atools::fs::sc::SimConnectAircraft onlineAircraft = onlineDataController->getShadowedOnlineAircraft(mapAiAircraft.getAircraft());

      if(onlineAircraft.isValid())
      {
        onlineAircraftList.append(map::MapOnlineAircraft(onlineAircraft));
        onlineIds.insert(onlineAircraft.getId());
      }
      aiAircraftList.append(mapAiAircraft);
    }

    // Add present online aircraft which are not already added by shadow above ================
    for(const map::MapOnlineAircraft& mapOnlineAircraft : std::as_const(result.onlineAircraft))
    {
      if(!onlineIds.contains(mapOnlineAircraft.getId()))
        onlineAircraftList.append(map::MapOnlineAircraft(mapOnlineAircraft));
    }

    if(!onlineAircraftList.isEmpty())
      // Copy to result for online display below
      result.onlineAircraft = onlineAircraftList;

    if(!aiAircraftList.isEmpty())
    {
      // Copy to current result for updateAiAircraftText()
      currentSearchResult->aiAircraft = aiAircraftList;
      foundAiAircraft = true;
    }
  }

#ifdef DEBUG_INFORMATION
  qDebug() << Q_FUNC_INFO << "result" << result;
  qDebug() << Q_FUNC_INFO << "currentSearchResult" << *currentSearchResult;
#endif

  // Check showWindows which indicates info click - update only once here
  if(foundAiAircraft && showWindows)
    // Uses currentSearchResult.aiAircraft
    updateAiAircraftText();

  // Online aircraft and user aircraft shadow ================================================================
  if(foundUserAircraftShadow || !result.onlineAircraft.isEmpty())
  {
    // User aircraft shadow ================================
    int num = 1;
    if(foundUserAircraftShadow)
    {
      const Route *route = &NavApp::getRouteConst();
      SimConnectAircraft ac = onlineDataController->getShadowedOnlineAircraft(currentSearchResult->userAircraft.getAircraft());
      if(ac.isValid())
      {
        infoBuilder->aircraftText(ac, html, num++, onlineDataController->getNumClients());
        infoBuilder->aircraftProgressText(ac, html, route);
        infoBuilder->aircraftOnlineText(ac, onlineDataController->getClientRecordById(ac.getId()), html);

        // Clear online aircraft to avoid them returning to display
        result.onlineAircraft.clear();
        currentSearchResult->onlineAircraft.clear();
        currentSearchResult->onlineAircraftIds.clear();
      }
    }

    // Online aircraft ================================
    if(!result.onlineAircraft.isEmpty())
    {
      // Clear current result and add only shown aircraft
      currentSearchResult->onlineAircraft.clear();
      currentSearchResult->onlineAircraftIds.clear();

      for(const map::MapOnlineAircraft& mapOnlineAircraft : std::as_const(result.onlineAircraft))
      {
        atools::fs::sc::SimConnectAircraft ac = onlineDataController->getClientAircraftById(mapOnlineAircraft.getId());

        if(!ac.isValid())
        {
          // Not found - use aircraft from iterator
          ac = mapOnlineAircraft.getAircraft();
          qWarning() << Q_FUNC_INFO << "Online aircraft not found"
                     << mapOnlineAircraft.getId() << mapOnlineAircraft.getAircraft().getAirplaneRegistration();
        }

        infoBuilder->aircraftText(ac, html, num++, onlineDataController->getNumClients());
        infoBuilder->aircraftProgressText(ac, html, &NavApp::getRouteConst());
        infoBuilder->aircraftOnlineText(ac, onlineDataController->getClientRecordById(ac.getId()), html);
        currentSearchResult->onlineAircraft.append(map::MapOnlineAircraft(ac));
      }
    }
    updateTextEdit(ui->textBrowserClientInfo, html.getHtml(), QString(), false /* scrollToTop*/, true /* keepSelection */);

    // User or AI shadowed
    foundOnlineClient = true;
  }

  // Airport ================================================================
  if(!result.airports.isEmpty())
  {
#ifdef DEBUG_INFORMATION
    qDebug() << "Found airport" << result.airports.constFirst().ident;
#endif

    // Only one airport shown - have to make a copy here since currentSearchResult might be equal to result
    // when updating
    map::MapAirport airport = result.airports.constFirst();

    bool changed = !currentSearchResult->hasAirports() || currentSearchResult->airports.constFirst().id != airport.id;

    currentSearchResult->airports.clear();
    currentSearchResult->airportIds.clear();
    // Remember one airport
    currentSearchResult->airports.append(airport);

    // Update parts that are variable because of weather or bearing changes ==================
    updateAirportInternal(true /* new */, false /* bearing change*/, scrollToTop, false /* forceWeatherUpdate */);

    if(changed || forceUpdate)
    {
      const Route *route = &NavApp::getRouteConst();

      // Update parts that have now weather or bearing depenedency =====================
      html.clear();
      infoBuilder->runwayText(airport, html, route);
      updateTextEdit(ui->textBrowserRunwayInfo, html.getHtml(), noAirportText, scrollToTop, !scrollToTop /* keepSelection */);

      html.clear();
      infoBuilder->comText(airport, html, route);
      updateTextEdit(ui->textBrowserComInfo, html.getHtml(), noAirportText, scrollToTop, !scrollToTop /* keepSelection */);

      html.clear();
      infoBuilder->procedureText(airport, html, route);
      updateTextEdit(ui->textBrowserApproachInfo, html.getHtml(), noAirportText, scrollToTop, !scrollToTop /* keepSelection */);

      html.clear();
      infoBuilder->nearestText(airport, html, route);
      updateTextEdit(ui->textBrowserNearestInfo, html.getHtml(), noAirportText, scrollToTop, !scrollToTop /* keepSelection */);
    }

    foundAirport = true;
  }

  // Airspaces ================================================================
  if(!result.airspaces.isEmpty())
  {
    bool hasNormalAirspaces = false, hasOnlineAirspaces = false;
    for(const map::MapAirspace& airspace : mapWidget->getAirspaceHighlights())
    {
      hasNormalAirspaces |= !airspace.isOnline();
      hasOnlineAirspaces |= airspace.isOnline();
    }

    atools::sql::SqlRecord onlineRec;

    if(result.hasSimNavUserAirspaces())
      currentSearchResult->clearNavdataAirspaces();

    html.clear();

    // Remove header link ==============================
    html.tableAtts({
      {QStringLiteral("width"), QStringLiteral("100%")}
    }).tr();
    html.tdAtts({
      {QStringLiteral("align"), QStringLiteral("right")}, {QStringLiteral("valign"), QStringLiteral("top")}
    });

    html.b().a(tr("Remove Airspace Highlights"), QStringLiteral("lnm://hideairspaces?tooltip=hideairspaces"),
               hasNormalAirspaces ? ahtml::NONE : ahtml::LINK_DISABLED).
    bEnd().tdEnd().trEnd().tableEnd();

    for(const map::MapAirspace& airspace : result.getSimNavUserAirspaces())
    {
#ifdef DEBUG_INFORMATION
      qDebug() << "Found airspace" << airspace.id;
#endif
      currentSearchResult->airspaces.append(airspace);
      infoBuilder->airspaceText(airspace, onlineRec, html);
      html.br();
      foundAirspace = true;
    }

    if(foundAirspace)
      // Update and keep scroll position
      updateTextEdit(ui->textBrowserAirspaceInfo, html.getHtml(), noAirspaceText, false /* scrollToTop*/, true /* keepSelection */);

    // Online Center ==================================
    if(result.hasOnlineAirspaces())
      currentSearchResult->clearOnlineAirspaces();

    html.clear();

    // Delete all airspaces that were removed from the database inbetween
    QList<map::MapAirspace> onlineAirspaces = result.getOnlineAirspaces();
    onlineAirspaces.erase(std::remove_if(onlineAirspaces.begin(), onlineAirspaces.end(),
                                         [this](const map::MapAirspace& airspace) -> bool {
      return !queries->getAirspaceQueries()->hasAirspaceById({airspace.id, map::AIRSPACE_SRC_ONLINE});
    }), onlineAirspaces.end());

    html.tableAtts({
      {QStringLiteral("width"), QStringLiteral("100%")}
    }).tr();
    html.tdAtts({
      {QStringLiteral("align"), QStringLiteral("right")}, {QStringLiteral("valign"), QStringLiteral("top")}
    });

    html.b().a(tr("Remove Center Highlights"), QStringLiteral("lnm://hideonlineairspaces?tooltip=hideonlineairspaces"),
               hasOnlineAirspaces ? ahtml::NONE : ahtml::LINK_DISABLED).
    bEnd().tdEnd().trEnd().tableEnd();

    for(const map::MapAirspace& airspace : std::as_const(onlineAirspaces))
    {
#ifdef DEBUG_INFORMATION
      qDebug() << "Found airspace" << airspace.id;
#endif
      currentSearchResult->airspaces.append(airspace);

      // Get extra information for online network ATC
      if(airspace.isOnline())
        onlineRec = queries->getAirspaceQueries()->getOnlineAirspaceRecordById(airspace.id);

      infoBuilder->airspaceText(airspace, onlineRec, html);
      html.br();
      foundOnlineCenter = true;
    }

    if(foundOnlineCenter)
      // Update and keep scroll position
      updateTextEdit(ui->textBrowserCenterInfo, html.getHtml(), QString(), false /* scrollToTop*/, true /* keepSelection */);
  }

  // Navaids tab ================================================================
  if(result.hasVor() || result.hasNdb() || result.hasWaypoints() || result.hasIls() || result.hasHoldings() || result.hasAirportMsa() ||
     result.hasAirways())
    // if any navaids are to be shown clear search result before
    currentSearchResult->clear(map::NAV_ALL | map::ILS | map::AIRWAY | map::RUNWAYEND | map::HOLDING | map::AIRPORT_MSA);

  foundNavaid = updateNavaidInternal(result, false /* bearing changed */, scrollToTop, forceUpdate);

  // if any userpoints are to be shown clear search result before
  if(!result.userpoints.isEmpty())
    currentSearchResult->clear(map::USERPOINT);
  foundUserpoint = updateUserpointInternal(result, false /* bearing changed */, scrollToTop, forceUpdate);

  // if any userpoints are to be shown clear search result before
  if(!result.logbookEntries.isEmpty())
    currentSearchResult->clear(map::LOGBOOK);
  foundLogbookEntry = updateLogEntryInternal(result, false /* bearing changed */, scrollToTop, forceUpdate);

  // Show dock windows if needed
  if(showWindows)
  {
    if(foundNavaid || foundUserpoint || foundAirport || foundAirspace || foundLogbookEntry || foundOnlineCenter ||
       foundOnlineClient || foundUserAircraftShadow)
    {
      ui->dockWidgetInformation->show();
      ui->dockWidgetInformation->raise();
    }

    if(foundUserAircraft || foundAiAircraft)
    {
      ui->dockWidgetAircraft->show();
      ui->dockWidgetAircraft->raise();
    }
  }

  if(showWindows)
  {
    // Select tab to activate ==========================================================
    ic::TabInfoId idx = tabHandlerInfo->getCurrentTabId<ic::TabInfoId>();
    ic::TabInfoId newId = idx;

    bool onlineClient = foundOnlineClient || foundUserAircraftShadow;

    // Decide which tab to activate automatically so that it tries to keep the current tab in front
    if(onlineClient)
      newId = ic::INFO_ONLINE_CLIENT;
    else if(foundLogbookEntry)
      newId = ic::INFO_LOGBOOK;
    else if(foundUserpoint)
      newId = ic::INFO_USERPOINT;
    else if(foundAirport)
      newId = ic::INFO_AIRPORT;
    else if(foundNavaid)
      newId = ic::INFO_NAVAID;
    else if(foundOnlineCenter)
      newId = ic::INFO_ONLINE_CENTER;
    else if(foundAirspace)
      newId = ic::INFO_AIRSPACE;

    tabHandlerInfo->setCurrentTab(newId);

    // Select message ==========================================================
    QString objType;
    switch(newId)
    {
      case ic::INFO_AIRPORT:
        objType = tr("airport");
        break;
      case ic::INFO_NAVAID:
        objType = tr("navaid");
        break;
      case ic::INFO_USERPOINT:
        objType = tr("userpoint");
        break;
      case ic::INFO_AIRSPACE:
        objType = tr("airspace");
        break;
      case ic::INFO_LOGBOOK:
        objType = tr("logbook entry");
        break;
      case ic::INFO_ONLINE_CLIENT:
        objType = tr("online clients");
        break;
      case ic::INFO_ONLINE_CENTER:
        objType = tr("online center");
        break;
    }
    NavApp::getStatusBar()->setStatusMessage(tr("Showing information for %1.").arg(objType));

    // Switch to a tab in aircraft window
    ic::TabAircraftId acidx = static_cast<ic::TabAircraftId>(tabHandlerAircraft->getCurrentTabId());
    if(foundUserAircraft && !foundAiAircraft)
    {
      // If no user aircraft related tabs is shown bring user tab to front
      if(acidx != ic::AIRCRAFT_USER && acidx != ic::AIRCRAFT_USER_PROGRESS)
      {
        // Open aircraft overview
        tabHandlerAircraft->openTab(ic::AIRCRAFT_USER);

        // Open and activate progress
        tabHandlerAircraft->setCurrentTab(ic::AIRCRAFT_USER_PROGRESS);
      }
    }
    if(!foundUserAircraft && foundAiAircraft)
      tabHandlerAircraft->setCurrentTab(ic::AIRCRAFT_AI);
  }
}

template<typename TYPE>
void buildOneNavaid(atools::util::HtmlBuilder& html, bool& foundNavaid, bool bearingChanged, const QList<TYPE>& list,
                    QList<TYPE>& currentList, const HtmlInfoBuilder *info, const Route *route,
                    void (HtmlInfoBuilder::*func)(const TYPE&, atools::util::HtmlBuilder&, const Route *) const)
{
  for(const TYPE& type : list)
  {
#ifdef DEBUG_INFORMATION
    qDebug() << "Found" << type.getIdent();
#endif

    if(!bearingChanged)
      currentList.append(type);
    (info->*func)(type, html, route);
    html.br();
    foundNavaid = true;
  }
}

bool InfoController::updateNavaidInternal(const map::MapResult& result, bool bearingChanged, bool scrollToTop, bool forceUpdate)
{
  HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());
  Ui::MainWindow *ui = NavApp::getMainUi();
  MapWidget *mapWidget = NavApp::getMapWidgetGui();
  bool foundNavaid = false;

  // Remove header link ==============================
  html.tableAtts({
    {QStringLiteral("width"), QStringLiteral("100%")}
  }).tr();
  html.tdAtts({
    {QStringLiteral("align"), QStringLiteral("right")}, {QStringLiteral("valign"), QStringLiteral("top")}
  });
  html.b().a(tr("Remove Airway and Track Highlights"), QStringLiteral("lnm://hideairways?tooltip=hideairways"),
             mapWidget->getAirwayHighlights().isEmpty() ? ahtml::LINK_DISABLED : ahtml::NONE).
  bEnd().tdEnd().trEnd().tableEnd();
  const Route *route = &NavApp::getRouteConst();

  buildOneNavaid(html, foundNavaid, bearingChanged, result.vors, currentSearchResult->vors, infoBuilder, route,
                 &HtmlInfoBuilder::vorText);
  buildOneNavaid(html, foundNavaid, bearingChanged, result.ndbs, currentSearchResult->ndbs, infoBuilder, route,
                 &HtmlInfoBuilder::ndbText);
  buildOneNavaid(html, foundNavaid, bearingChanged, result.waypoints, currentSearchResult->waypoints, infoBuilder, route,
                 &HtmlInfoBuilder::waypointText);
  buildOneNavaid(html, foundNavaid, bearingChanged, result.ils, currentSearchResult->ils, infoBuilder, route,
                 &HtmlInfoBuilder::ilsTextInfo);
  buildOneNavaid(html, foundNavaid, bearingChanged, result.holdings, currentSearchResult->holdings, infoBuilder, route,
                 &HtmlInfoBuilder::holdingText);
  buildOneNavaid(html, foundNavaid, bearingChanged, result.airportMsa, currentSearchResult->airportMsa, infoBuilder, route,
                 &HtmlInfoBuilder::airportMsaText);
  buildOneNavaid(html, foundNavaid, bearingChanged, result.airways, currentSearchResult->airways, infoBuilder, route,
                 &HtmlInfoBuilder::airwayText);

  if(!foundNavaid)
    html.clear();

  if(foundNavaid || forceUpdate)
    updateTextEdit(ui->textBrowserNavaidInfo, html.getHtml(), noNavaidText, scrollToTop, !scrollToTop /* keepSelection */);

  return foundNavaid;
}

bool InfoController::updateUserpointInternal(const map::MapResult& result, bool bearingChanged, bool scrollToTop, bool forceUpdate)
{
  HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());
  Ui::MainWindow *ui = NavApp::getMainUi();
  bool foundUserpoint = false;

  // Userpoints on top of the list
  for(const map::MapUserpoint& userpoint : std::as_const(result.userpoints))
  {
#ifdef DEBUG_INFORMATION
    qDebug() << "Found userpoint" << userpoint.ident;
#endif
    map::MapUserpoint userpointDatabase = NavApp::getUserdataController()->getUserpointById(userpoint.id);
    if(userpointDatabase.isValid())
    {
      if(!bearingChanged)
        currentSearchResult->userpoints.append(userpointDatabase);

      foundUserpoint |= infoBuilder->userpointText(userpointDatabase, html);
      html.br();
    }
  }

  if(!foundUserpoint)
    html.clear();

  if(foundUserpoint || forceUpdate)
    updateTextEdit(ui->textBrowserUserpointInfo, html.getHtml(), noUserpointText, scrollToTop, !scrollToTop /* keepSelection */);

  return foundUserpoint;
}

bool InfoController::updateLogEntryInternal(const map::MapResult& result, bool bearingChanged, bool scrollToTop, bool forceUpdate)
{
  HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());
  Ui::MainWindow *ui = NavApp::getMainUi();
  bool foundLogEntry = false;

  // Logbook entries on top of the list
  for(const map::MapLogbookEntry& logEntry : std::as_const(result.logbookEntries))
  {
#ifdef DEBUG_INFORMATION
    qDebug() << "Found log entry" << logEntry.getIdent();
#endif
    map::MapLogbookEntry logEntryDatabase = NavApp::getLogdataController()->getLogEntryById(logEntry.id);
    if(logEntryDatabase.isValid())
    {
      if(!bearingChanged)
        currentSearchResult->logbookEntries.append(logEntryDatabase);

      foundLogEntry |= infoBuilder->logEntryText(logEntryDatabase, html);
      html.br();
    }
  }

  if(!foundLogEntry)
    html.clear();

  if(foundLogEntry || forceUpdate)
    updateTextEdit(ui->textBrowserLogbookInfo, html.getHtml(), noLogbookText, scrollToTop, !scrollToTop /* keepSelection */);

  return foundLogEntry;
}

void InfoController::preDatabaseLoad()
{
  // Save current result to be able to reload airport, VORs, NDBs and waypoints by name after switch
  *savedSearchResult = *currentSearchResult;

  // Clear current airport and navaids result
  *currentSearchResult = map::MapResult();
  databaseLoadStatus = true;
  clearInfoTextBrowsers();
}

void InfoController::postDatabaseLoad()
{
  databaseLoadStatus = false;
  updateAircraftInfo();

  // Reload airport by ident and position =====================================
  if(savedSearchResult->hasAirports())
    currentSearchResult->airports.append(queries->getAirportQuerySim()->getAirportFuzzy(savedSearchResult->airports.constFirst()));

  MapQuery *mapQuery = queries->getMapQuery();

  // Reload navaids by ident, region and position ===================================
  // Insert only the first one for each getMapObjectByIdent() query
  for(const map::MapWaypoint& waypoint : std::as_const(savedSearchResult->waypoints))
  {
    map::MapResult result;
    mapQuery->getMapObjectByIdent(result, map::WAYPOINT, waypoint.ident, waypoint.region, QString(), waypoint.position, 50);
    if(result.hasWaypoints())
      currentSearchResult->waypoints.append(result.waypoints.constFirst());
  }

  for(const map::MapVor& vor : std::as_const(savedSearchResult->vors))
  {
    map::MapResult result;
    mapQuery->getMapObjectByIdent(result, map::VOR, vor.ident, vor.region, QString(), vor.position, 50);
    if(result.hasVor())
      currentSearchResult->vors.append(result.vors.constFirst());
  }

  for(const map::MapNdb& ndb : std::as_const(savedSearchResult->ndbs))
  {
    map::MapResult result;
    mapQuery->getMapObjectByIdent(result, map::NDB, ndb.ident, ndb.region, QString(), ndb.position, 50);
    if(result.hasNdb())
      currentSearchResult->ndbs.append(result.ndbs.constFirst());
  }

  // Reload all features which are not bound to a database ID ==================================
  currentSearchResult->userpoints.append(savedSearchResult->userpoints);
  currentSearchResult->logbookEntries.append(savedSearchResult->logbookEntries);
  currentSearchResult->userAircraft = savedSearchResult->userAircraft;
  currentSearchResult->aiAircraft.append(savedSearchResult->aiAircraft);
  currentSearchResult->onlineAircraft.append(savedSearchResult->onlineAircraft);

  currentSearchResult->removeInvalid();

  savedSearchResult->clear();
  showInformationInternal(*currentSearchResult, false /* showWindows */, false /* scrollToTop */, true /* forceUpdate */);
}

void InfoController::styleChanged()
{
  tabHandlerInfo->styleChanged();
  tabHandlerAirportInfo->styleChanged();
  tabHandlerAircraft->styleChanged();
  showInformationInternal(*currentSearchResult, false /* showWindows */, false /* scrollToTop */, true /* forceUpdate */);
}

void InfoController::tracksChanged()
{
  // Remove tracks from current result since the ids might change
  currentSearchResult->airways.erase(std::remove_if(currentSearchResult->airways.begin(), currentSearchResult->airways.end(),
                                                    [](const map::MapAirway& airway) -> bool {
    return airway.isTrack();
  }), currentSearchResult->airways.end());

  // Update all tabs and force update
  showInformationInternal(*currentSearchResult, false /* showWindows */, false /* scrollToTop */, true /* forceUpdate */);
}

void InfoController::updateUserAircraftText()
{
  Ui::MainWindow *ui = NavApp::getMainUi();
  if(NavApp::isConnectedActive() || NavApp::isDebugMovingAircraft())
  {
    if(NavApp::isUserAircraftValid())
    {
      if(atools::gui::canTextEditUpdate(ui->textBrowserAircraftInfo))
      {
        // ok - scrollbars not pressed
        HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());
        infoBuilder->aircraftText(lastSimData->getUserAircraftConst(), html);
        infoBuilder->aircraftTextWeightAndFuel(lastSimData->getUserAircraftConst(), html);
        updateTextEdit(ui->textBrowserAircraftInfo, html.getHtml(), QString(), false /* scrollToTop*/, true /* keepSelection */);
      }
      ui->textBrowserAircraftInfo->setToolTip(QString());
      ui->textBrowserAircraftInfo->setStatusTip(QString());
    }
    else
      updateTextEditPlaceholder(ui->textBrowserAircraftInfo, waitingForUpdateText.arg(getConnectionTypeText()));
  }
  else
    updateTextEditPlaceholder(ui->textBrowserAircraftInfo, notConnectedText);
}

void InfoController::updateAircraftProgressText()
{
  Ui::MainWindow *ui = NavApp::getMainUi();
  if(NavApp::isConnected() || NavApp::isDebugMovingAircraft())
  {
    if(NavApp::isUserAircraftValid())
    {
      if(atools::gui::canTextEditUpdate(ui->textBrowserAircraftProgressInfo))
      {
        // ok - scrollbars not pressed
        HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());
        html.setIdBits(aircraftProgressConfig->getEnabledBits());
        infoBuilder->aircraftProgressText(lastSimData->getUserAircraftConst(), html, &NavApp::getRouteConst());
        updateTextEdit(ui->textBrowserAircraftProgressInfo, html.getHtml(), QString(), false /* scrollToTop*/, true /* keepSelection */);
      }
      ui->textBrowserAircraftProgressInfo->setToolTip(QString());
      ui->textBrowserAircraftProgressInfo->setStatusTip(QString());
    }
    else
      updateTextEditPlaceholder(ui->textBrowserAircraftProgressInfo, waitingForUpdateText.arg(getConnectionTypeText()));
  }
  else
    updateTextEditPlaceholder(ui->textBrowserAircraftProgressInfo, notConnectedText);
}

void InfoController::updateAiAircraftText()
{
  Ui::MainWindow *ui = NavApp::getMainUi();
  if(NavApp::isConnected() || NavApp::isDebugMovingAircraft())
  {
    if(NavApp::isUserAircraftValid())
    {
      if(atools::gui::canTextEditUpdate(ui->textBrowserAircraftAiInfo))
      {
        // ok - scrollbars not pressed
        HtmlBuilder html(true /* backgroundColorUsed */, NavApp::isGuiStyleDark());
        html.clear();
        if(!currentSearchResult->aiAircraft.isEmpty())
        {
          int num = 1;
          for(const map::MapAiAircraft& aircraft : std::as_const(currentSearchResult->aiAircraft))
          {
            infoBuilder->aircraftText(aircraft.getAircraft(), html, num, lastSimData->getAiAircraftConst().size());

            infoBuilder->aircraftProgressText(aircraft.getAircraft(), html, &NavApp::getRouteConst());
            num++;
          }

          updateTextEdit(ui->textBrowserAircraftAiInfo, html.getHtml(), QString(), false /* scrollToTop*/, true /* keepSelection */);
        }
        else
        {
          int numAi = lastSimData->getAiAircraftConst().size();
          QString text;

          if(!(NavApp::getShownMapTypes() & map::AIRCRAFT_AI))
            text = tr("<b>AI and multiplayer aircraft are not shown on map.</b><br/>");

          text += tr("No AI or multiplayer aircraft selected.<br/>"
                     "Found %1 AI or multiplayer aircraft.").
                  arg(numAi > 0 ? QLocale().toString(numAi) : tr("no"));
          updateTextEdit(ui->textBrowserAircraftAiInfo, text, QString(), false /* scrollToTop*/, true /* keepSelection */);
        }
      }
      ui->textBrowserAircraftAiInfo->setToolTip(QString());
      ui->textBrowserAircraftAiInfo->setStatusTip(QString());
    }
    else
      updateTextEditPlaceholder(ui->textBrowserAircraftAiInfo, waitingForUpdateText.arg(getConnectionTypeText()));
  }
  else
    updateTextEditPlaceholder(ui->textBrowserAircraftAiInfo, notConnectedText);
}

void InfoController::simDataChanged(const atools::fs::sc::SimConnectData& data)
{
  if(databaseLoadStatus)
    return;

  Ui::MainWindow *ui = NavApp::getMainUi();

  if(atools::almostNotEqual(QDateTime::currentMSecsSinceEpoch(),
                            lastSimUpdate, static_cast<qint64>(MIN_SIM_UPDATE_TIME_MS)))
  {
    // Last update was more than 500 ms ago
    updateAiAirports(data);

    *lastSimData = data;
    if(data.getUserAircraftConst().isFullyValid() && ui->dockWidgetAircraft->isVisible())
    {
      if(tabHandlerAircraft->getCurrentTabId() == ic::AIRCRAFT_USER)
        updateUserAircraftText();

      if(tabHandlerAircraft->getCurrentTabId() == ic::AIRCRAFT_USER_PROGRESS)
        updateAircraftProgressText();

      if(tabHandlerAircraft->getCurrentTabId() == ic::AIRCRAFT_AI)
        updateAiAircraftText();
    }
    lastSimUpdate = QDateTime::currentMSecsSinceEpoch();
  }

  if(atools::almostNotEqual(QDateTime::currentMSecsSinceEpoch(),
                            lastSimBearingUpdate, static_cast<qint64>(MIN_SIM_UPDATE_BEARING_TIME_MS)))
  {
    // Last update was more than a second ago
    if(data.getUserAircraftConst().isFullyValid() && ui->dockWidgetInformation->isVisible())
    {
      if(tabHandlerAirportInfo->getCurrentTabId() == ic::INFO_AIRPORT_OVERVIEW)
        updateAirportInternal(false /* new */, true /* bearing change*/, false /* scrollToTop */, false /* forceWeatherUpdate */);

      if(tabHandlerInfo->getCurrentTabId() == ic::INFO_NAVAID)
        updateNavaidInternal(*currentSearchResult, true /* bearing changed */, false /* scrollToTop */, false /* forceUpdate */);

      if(tabHandlerInfo->getCurrentTabId() == ic::INFO_USERPOINT)
        updateUserpointInternal(*currentSearchResult, true /* bearing changed */, false /* scrollToTop */, false /* forceUpdate */);

      if(tabHandlerInfo->getCurrentTabId() == ic::INFO_LOGBOOK)
        updateLogEntryInternal(*currentSearchResult, true /* bearing changed */, false /* scrollToTop */, false /* forceUpdate */);
    }
    lastSimBearingUpdate = QDateTime::currentMSecsSinceEpoch();
  }
}

void InfoController::updateAiAirports(const atools::fs::sc::SimConnectData& data)
{
  if(data.getPacketId() > 0)
  {
    // Ignore weather updates
    const QList<atools::fs::sc::SimConnectAircraft>& newAiAircraft = data.getAiAircraftConst();
    QList<map::MapAiAircraft> newAiAircraftShown;

    // Find all aircraft currently shown on the page in the newly arrived ai list
    for(const map::MapAiAircraft& aircraft : std::as_const(currentSearchResult->aiAircraft))
    {
      auto it = std::find_if(newAiAircraft.constBegin(), newAiAircraft.constEnd(), [&aircraft](const SimConnectAircraft& ac) -> bool {
        return ac.getObjectId() == aircraft.getAircraft().getObjectId();
      });

      if(it != newAiAircraft.end())
        newAiAircraftShown.append(map::MapAiAircraft(*it));
    }

    // Overwite old list
    currentSearchResult->aiAircraft = newAiAircraftShown;
  }
}

void InfoController::connectedToSimulator()
{
  qDebug() << Q_FUNC_INFO;
  updateAircraftInfo();
}

void InfoController::disconnectedFromSimulator()
{
  qDebug() << Q_FUNC_INFO;
  *lastSimData = atools::fs::sc::SimConnectData();
  lastSimUpdate = 0;
  updateAircraftInfo();
}

void InfoController::updateAircraftInfo()
{
  updateUserAircraftText();
  updateAircraftProgressText();
  updateAiAircraftText();
}

void InfoController::optionsChanged(const optc::OptionChangeFlags& changeFlags)
{
  if(changeFlags.testFlag(optc::OPTION_CHANGE_TEXT_SIZES) || changeFlags.testFlag(optc::OPTION_CHANGE_UI_FONT) ||
     changeFlags.testFlag(optc::OPTION_CHANGE_UNITS))
  {
    if(changeFlags.testFlag(optc::OPTION_CHANGE_TEXT_SIZES) || changeFlags.testFlag(optc::OPTION_CHANGE_UI_FONT))
      updateTextBrowserFontSizes();

    showInformationInternal(*currentSearchResult, false /* showWindows */, false /* scrollToTop */, true /* forceUpdate */);
    updateAircraftInfo();
  }
  linkTooltipHandler->setShowTooltips(OptionData::instance().getFlags().testFlag(opts::ENABLE_TOOLTIPS_LINK));
}

void InfoController::fontChanged(const QFont& font)
{
  qDebug() << Q_FUNC_INFO;

  const QSize minSize = NavApp::getMinButtonSize();
  tabHandlerInfo->fontChanged(font, minSize);
  tabHandlerAirportInfo->fontChanged(font, minSize);
  tabHandlerAircraft->fontChanged(font, minSize);

  atools::gui::setWidgetAndIconSize({pushButtonConfig}, NavApp::getMinButtonSize());

  optionsChanged(optc::OPTION_CHANGE_ALL);
}

void InfoController::updateTextBrowserFontSizes()
{
  Ui::MainWindow *ui = NavApp::getMainUi();

  using atools::gui::setWidgetFontSize;

  int sizePercentInfo = OptionData::instance().getGuiInfoTextSize();
  setWidgetFontSize(ui->textBrowserAirportInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserRunwayInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserComInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserApproachInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserNearestInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserWeatherInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserNavaidInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserUserpointInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserAirspaceInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserLogbookInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserCenterInfo, sizePercentInfo);
  setWidgetFontSize(ui->textBrowserClientInfo, sizePercentInfo);

  int sizePercentSim = OptionData::instance().getGuiInfoSimSize();
  setWidgetFontSize(ui->textBrowserAircraftInfo, sizePercentSim);
  setWidgetFontSize(ui->textBrowserAircraftProgressInfo, sizePercentSim);
  setWidgetFontSize(ui->textBrowserAircraftAiInfo, sizePercentSim);

  // Adjust symbol sizes
  double fontPixelSize = QFontMetricsF(ui->textBrowserAirportInfo->font()).height();
  infoBuilder->setSymbolSize(QSizeF(fontPixelSize, fontPixelSize));

  fontPixelSize = atools::roundToInt(QFontMetricsF(ui->textBrowserAirportInfo->font()).height() * 1.2);
  infoBuilder->setSymbolSizeTitle(QSize(fontPixelSize, fontPixelSize));

  fontPixelSize = atools::roundToInt(QFontMetricsF(ui->textBrowserAircraftInfo->font()).height() * 1.4);
  infoBuilder->setSymbolSizeVehicle(QSize(fontPixelSize, fontPixelSize));
}

QStringList InfoController::getAirportTextFullWeb(const QString& ident) const
{
  map::MapAirport airport;
  queries->getAirportQuerySim()->getAirportByIdent(airport, ident);

  QStringList retval;
  if(airport.isValid())
  {
    map::WeatherContext weatherContext;
    NavApp::getWeatherContextHandler()->buildWeatherContextInfo(weatherContext, airport);
    const Route *route = &NavApp::getRouteConst();

    atools::util::HtmlBuilder html(mapcolors::webTableBackgroundColor, mapcolors::webTableAltBackgroundColor);
    HtmlInfoBuilder builder(queries, true /* info */, true /* print */, true /* webParam */, true /* verbose */);
    builder.airportText(airport, weatherContext, html, route);
    retval.append(html.getHtml());

    html.clear();
    builder.runwayText(airport, html, route);
    retval.append(html.getHtml());

    html.clear();
    builder.comText(airport, html, route);
    retval.append(html.getHtml());

    html.clear();
    builder.procedureText(airport, html, route);
    retval.append(html.getHtml());

    html.clear();
    builder.weatherText(weatherContext, airport, html, route);
    retval.append(html.getHtml());
  }

  return retval;
}

ic::TabInfoId InfoController::getCurrentInfoTabIndex() const
{
  return tabHandlerInfo->getCurrentTabId<ic::TabInfoId>();
}

void InfoController::setCurrentInfoTabIndex(ic::TabInfoId tabId)
{
  tabHandlerInfo->setCurrentTab(tabId);
}

ic::TabAirportInfoId InfoController::getCurrentAirportInfoTabIndex() const
{
  return tabHandlerAirportInfo->getCurrentTabId<ic::TabAirportInfoId>();
}

ic::TabAircraftId InfoController::getCurrentAircraftTabIndex() const
{
  return tabHandlerAircraft->getCurrentTabId<ic::TabAircraftId>();
}

void InfoController::setCurrentAirportInfoTabIndex(ic::TabAirportInfoId tabId)
{
  tabHandlerAirportInfo->setCurrentTab(tabId);
}

void InfoController::setCurrentAircraftTabIndex(ic::TabAircraftId tabId)
{
  tabHandlerAircraft->setCurrentTab(tabId);
}

void InfoController::resetTabLayout()
{
  tabHandlerInfo->reset();
  tabHandlerAirportInfo->reset();
  tabHandlerAircraft->reset();
}

const QBitArray& InfoController::getEnabledProgressBits() const
{
  return aircraftProgressConfig->getEnabledBits();
}

const QBitArray& InfoController::getEnabledProgressBitsWeb() const
{
  return aircraftProgressConfig->getEnabledBitsWeb();
}

void InfoController::clearTextEdit(QTextEdit *textEdit, const QString& textPlaceholder)
{
  updateTextEditPlaceholder(textEdit, textPlaceholder);
}

void InfoController::updateTextEdit(QTextEdit *textEdit, const QString& text, const QString& textPlaceholder, bool scrollToTop,
                                    bool keepSelection)
{
  if(text.isEmpty() && !textPlaceholder.isEmpty())
    updateTextEditPlaceholder(textEdit, textPlaceholder);
  else
    // Clear selection if textEdit was in anchorsClicked and removed
    atools::gui::updateTextEdit(textEdit, text, scrollToTop, keepSelection, anchorsClicked.remove(textEdit));
}

void InfoController::updateTextEditPlaceholder(QTextEdit *textEdit, const QString& text)
{
  atools::gui::updateTextEditPlaceholder(textEdit, text);
}
