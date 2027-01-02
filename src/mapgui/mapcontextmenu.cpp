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

#include "mapgui/mapcontextmenu.h"

#include "app/navapp.h"
#include "atools.h"
#include "common/symbolpainter.h"
#include "common/unit.h"
#include "gui/actionstatesaver.h"
#include "gui/actiontextsaver.h"
#include "gui/actiontool.h"
#include "gui/contextmenutool.h"
#include "mapgui/mapmarkhandler.h"
#include "mapgui/mapscreenindex.h"
#include "mapgui/mapwidget.h"
#include "online/onlinedatacontroller.h"
#include "options/optiondata.h"
#include "query/airportquery.h"
#include "query/mapquery.h"
#include "query/querymanager.h"
#include "route/route.h"

#include <ui_mainwindow.h>

#include <QStringBuilder>

using map::MapResultIndex;
using atools::gui::ActionTool;

// Maximum number of items in disambiguation sub-menus
const static int MAX_MENU_ITEMS = 10;

// Truncate map object texts in the middle
const static int TEXT_ELIDE = 30;
const static int TEXT_ELIDE_AIRPORT_NAME = 15;

// Keeps information for each menu, action and sub-menu.
struct MapContextMenu::MenuData
{
  mc::MenuActionType actionType = mc::NONE;

  // Points to map object in "result"
  const map::MapBase *base;
};

// Default sort order for disambiguation sub-menus
const static QList<map::MapTypes> DEFAULT_TYPE_SORT(
{
  map::MARK_RANGE,
  map::MARK_DISTANCE,
  map::MARK_PATTERNS,
  map::MARK_HOLDING,
  map::MARK_MSA,
  map::AIRCRAFT,
  map::AIRCRAFT_ONLINE,
  map::AIRCRAFT_AI,
  map::LOGBOOK,
  map::USERPOINT,
  map::AIRPORT,
  map::PARKING,
  map::HELIPAD,
  map::ILS,
  map::VOR,
  map::NDB,
  map::WAYPOINT,
  map::USERPOINTROUTE,
  map::PROCEDURE_POINT,
  map::HOLDING,
  map::AIRPORT_MSA,
  map::AIRWAY,
  map::TRACK,
  map::AIRCRAFT_AI_SHIP,
  map::AIRSPACE,
});

MapContextMenu::MapContextMenu(QMainWindow *mainWindowParam, MapWidget *mapWidgetParam, const Route& routeParam)
  : mapWidget(mapWidgetParam), mainWindow(mainWindowParam), route(routeParam), mapMenu(mainWindowParam)
{
  // Do not copy and modify result set since this can break the index
  // Modify only a referencing MapResultIndex
  result = new map::MapResult;
  mapBasePos = new map::MapPos(atools::geo::EMPTY_POS);

  ui = NavApp::getMainUi();
  // Save state since widgets are shared with others
  const static QList<QAction *> ACTIONS({ui->actionMapCopyCoordinates, ui->actionMapJumpCoordinates, ui->actionMapHold,
                                         ui->actionMapAirportMsa, ui->actionMapNavaidRange, ui->actionMapRangeRings,
                                         ui->actionMapTrafficPattern, ui->actionRouteAddPos, ui->actionMapRouteAirportAlternate,
                                         ui->actionMapRouteAirportDest, ui->actionMapRouteAirportStart, ui->actionRouteAppendPos});

  // Texts with % will be replaced save them and let the ActionTextSaver restore them on return
  textSaver = new atools::gui::ActionTextSaver(ACTIONS);

  // Re-enable actions on exit to allow keystrokes
  stateSaver = new atools::gui::ActionStateSaver(ACTIONS);
}

MapContextMenu::~MapContextMenu()
{
  clear();
  delete textSaver;
  delete stateSaver;
  delete result;
  delete mapBasePos;
}

void MapContextMenu::clear()
{
  selectedBase = nullptr;
  selectedAction = nullptr;
  selectedActionType = mc::NONE;
  dataIndex.clear();
  *mapBasePos = map::MapPos(atools::geo::EMPTY_POS);
  mapMenu.clear();

  // Delete all generated action
  qDeleteAll(actionsAndMenus);
  actionsAndMenus.clear();

  result->clear();
}

int MapContextMenu::getSelectedId() const
{
  return selectedBase != nullptr ? selectedBase->id : -1;
}

const atools::geo::Pos& MapContextMenu::getPos() const
{
  return mapBasePos->position;
}

void MapContextMenu::buildMainMenu()
{
  mapMenu.clear();

  // Inherit tool tip status from well know menu
  mapMenu.setToolTipsVisible(NavApp::isMenuToolTipsVisible());

  insertInformationMenu(mapMenu);
  mapMenu.addSeparator();

  insertDepartureMenu(mapMenu);
  insertDestinationMenu(mapMenu);
  insertAlternateMenu(mapMenu);
  mapMenu.addSeparator();

  insertProcedureMenu(mapMenu);
  insertProcedureAddMenu(mapMenu);
  mapMenu.addSeparator();

  insertAddRouteMenu(mapMenu);
  insertAppendRouteMenu(mapMenu);
  mapMenu.addSeparator();

  insertDirectToMenu(mapMenu);
  mapMenu.addSeparator();

  insertEditMenu(mapMenu);
  insertRemoveMenu(mapMenu);
  mapMenu.addSeparator();

  mapMenu.addAction(ui->actionMapDragAndDropEditMode);
  mapMenu.addSeparator();

  if(!ui->actionStartDistanceMarker->text().contains('\t'))
#ifdef Q_OS_MACOS
    ui->actionStartDistanceMarker->setText(ui->actionStartDistanceMarker->text() % tr("\tCommand+Click"));
#else
    ui->actionStartDistanceMarker->setText(ui->actionStartDistanceMarker->text() % tr("\tCtrl+Click"));
#endif

  mapMenu.addAction(ui->actionStartDistanceMarker);
  insertRangeRingsMenu(mapMenu);
  insertNavaidRangeMenu(mapMenu);
  insertPatternMenu(mapMenu);
  insertHoldMenu(mapMenu);
  insertAirportMsaMenu(mapMenu);
  // insertRemoveMarkMenu(mapMenu);
  mapMenu.addSeparator();

  insertMarkAddonAirportMenu(mapMenu);
  mapMenu.addSeparator();

  insertUserpointAddMenu(mapMenu);
  mapMenu.addSeparator();

  if(NavApp::isFullScreen())
  {
    // Add menu to exit full screen
    mapMenu.addAction(ui->actionShowFullscreenMap); // connected otherwise
    mapMenu.addSeparator();
  }

  QMenu *subMenuOverlays = new QMenu(tr("M&ap Overlays"), &mapMenu);
  mapMenu.addMenu(subMenuOverlays);
  // Used directly in MapWidget::contextMenuEvent()
  subMenuOverlays->addAction(ui->actionMapOverlayOverview);
  subMenuOverlays->addAction(ui->actionMapOverlayCompass);
  subMenuOverlays->addAction(ui->actionMapOverlayScalebar);
  subMenuOverlays->addAction(ui->actionMapOverlayNavigation);
  subMenuOverlays->addAction(ui->actionMapOverlayLabelHint);
  mapMenu.addSeparator();

  // Sub menu more ========================================
  // More rarely used menu items
  QMenu *subMenuMore = new QMenu(tr("&More"), &mapMenu);
  mapMenu.addMenu(subMenuMore);
  if(visibleOnMap)
  {
    subMenuMore->addAction(ui->actionMapJumpCoordinates); // Action from main menu
    subMenuMore->addAction(ui->actionMapCopyCoordinates);
    subMenuMore->addSeparator();

    // Used directly in MapWidget::contextMenuEvent()
    subMenuMore->addAction(ui->actionMapSetHome);
    subMenuMore->addAction(ui->actionMapSetMark);
    subMenuMore->addSeparator();

    insertShowInSearchMenu(*subMenuMore);
    insertShowInRouteMenu(*subMenuMore);
    subMenuMore->addSeparator();

    insertConvertProcedureMenu(*subMenuMore);
    subMenuMore->addSeparator();
  }
  else
    // No position - no sub-menu
    subMenuMore->setDisabled(true);
}

bool MapContextMenu::alphaSort(const map::MapBase *base1, const map::MapBase *base2)
{
  // Remove & before sorting
  return QString::localeAwareCompare(mapBaseText(base1, TEXT_ELIDE_AIRPORT_NAME).replace('&', QString()),
                                     mapBaseText(base2, TEXT_ELIDE_AIRPORT_NAME).replace('&', QString())) < 0;
}

QAction *MapContextMenu::insertAction(QMenu& menu, mc::MenuActionType actionType, const QString& text,
                                      const QString& tip, const QString& key, const QIcon& icon,
                                      int index, const map::MapResultIndex& resultIndex, bool allowNoMapObject,
                                      const ActionCallback& callback)
{
  QString actionText = text;
  QIcon callbackIcon;
  QAction *action = nullptr;
  bool disable = false;

  if(callback)
    // Execute callback if not null
    callback(index, resultIndex, actionText, callbackIcon, disable);

  if(resultIndex.size() <= 1)
  {
    // Add mouse button hints only for top level menus
    if(!key.isEmpty())
      actionText += "\t" + key;
  }

  // Prepare associated menu data
  MenuData data;
  data.actionType = actionType;

  if(allowNoMapObject)
    // Click into nowhere allowed - add position
    data.base = index == -1 ? mapBasePos : resultIndex.at(index); // pointer to object in "result" field
  else
    data.base = resultIndex.ptrOrNull(index); // pointer to object in "result" field

  if(data.base != nullptr)
  {
    // Has underlying map object(s) ==========================================
    if(actionText.contains("%1"))
      // Replace %1 with map object text
      actionText = actionText.arg(atools::elideTextShortMiddle(mapBaseText(data.base, TEXT_ELIDE_AIRPORT_NAME), TEXT_ELIDE));

    QIcon actionIcon;
    if(callbackIcon.isNull())
      // Use icon from function call or generate one
      actionIcon = icon.isNull() ? mapBaseIcon(data.base, QFontMetrics(QApplication::font()).height()) : icon;
    else
      // Use icon from callback if it provided one
      actionIcon = callbackIcon;

    // Use either given or generated icon - needs main window as parent for status tip
    action = new QAction(actionIcon, actionText, mainWindow);
    action->setDisabled(disable);
  }
  else
  {
    // Has no underlying map object - click into map ==========================================
    if(actionText.contains("%1"))
    {
      if(allowNoMapObject)
        // No position is allowed - use pre-defined text instead of map feature text
        actionText = actionText.arg(tr("this position"));
      else
        // Replace %1 since menu item will be disabled anyway
        actionText = actionText.arg(QString());
    }

    // Needs main window as parent for status tip
    action = new QAction(icon, actionText, mainWindow);
    if(callback)
      // Overrides if callback is set
      action->setDisabled(disable);
    else
      // Disable if click without map object is not allowed
      action->setDisabled(!allowNoMapObject);
  }

  // Tooltip only if enabled for menus
  if(menu.toolTipsVisible())
    action->setToolTip(tip);
  action->setStatusTip(tip);

  // Action to menu - The ownership of action is *not* transferred to menu
  menu.addAction(action);

  // Action to index for later deletion - needed since parent is main window
  actionsAndMenus.append(action);

  // Insert reference data to index
  dataIndex.append(data);

  // Set index into action
  action->setData(dataIndex.size() - 1);
  return action;
}

void MapContextMenu::insertMenuOrAction(QMenu& menu, mc::MenuActionType actionType,
                                        const map::MapResultIndex& resultIndex, const QString& text,
                                        const QString& tip, const QString& key, const QIcon& icon,
                                        bool allowNoMapObject, const ActionCallback& callback)
{
  if(resultIndex.isEmpty())
    // Insert an disabled menu with base text - %1 replaced with empty string
    insertAction(menu, actionType, text, tip, key, icon, -1, resultIndex, allowNoMapObject, callback);
  else if(resultIndex.size() == 1)
    // Insert a single menu item with text
    insertAction(menu, actionType, text, tip, key, icon, 0, resultIndex, allowNoMapObject, callback);
  else
  {
    QString subText = text.contains(QStringLiteral("%1")) ? text.arg(QString()) : text;

    if(text.contains("%1"))
      subText = text.arg(QString());
    else
      subText = text;

    // Remove ellipsis before adding tab separated key shortcut
    bool ellipsis = ActionTool::hasEllipsis(subText);
    subText = ActionTool::removeEllipsis(subText);

    if(!key.isEmpty())
      subText += "\t" + key;

    // Add a sub-menu with all found entries - cut off and add "more..." if size exceeded
    // The popup menu will be deleted when that parent is destroyed
    QMenu *subMenu = new QMenu(subText, &menu);

    subMenu->setIcon(icon);
    if(menu.toolTipsVisible())
      subMenu->setToolTip(tip); // Inherit from parent menu
    subMenu->setStatusTip(tip);
    subMenu->setToolTipsVisible(menu.toolTipsVisible());
    menu.addMenu(subMenu);

    // Add menu items to sub. One for each map object in index
    for(int i = 0, idx = 0; i < resultIndex.size(); i++, idx++)
    {
      if(idx >= MAX_MENU_ITEMS)
      {
        // Overflow - create new sub-menu
        // The popup menu will be deleted when that parent is destroyed
        QMenu *subMenuMore = new QMenu(tr("&More ..."), subMenu);
        subMenu->addMenu(subMenuMore);
        subMenu->setToolTipsVisible(menu.toolTipsVisible());

        // Add for later deletion
        subMenu = subMenuMore;
        idx = 0;
      }

      // Insert related menu item for map object
      QString text = tr("%1");
      if(ellipsis)
        // Add ellipsis if there was one in the parent menu
        text = ActionTool::addEllipsis(text);

      insertAction(*subMenu, actionType, text, tip, QString(), QIcon(), i, resultIndex, allowNoMapObject, callback);
    }

    if(allowNoMapObject)
      // Add a coordinate menu item if no map object is allowed
      insertAction(*subMenu, actionType, tr("&Position %1").arg(Unit::coords(mapBasePos->position)), tip, QString(),
                   QIcon(":/littlenavmap/resources/icons/coordinate.svg"), -1, resultIndex, allowNoMapObject, callback);
  }
}

void MapContextMenu::insertInformationMenu(QMenu& menu)
{
  MapResultIndex index;
  index.addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::ILS | map::HOLDING | map::AIRPORT_MSA | map::WAYPOINT | map::AIRWAY |
               map::TRACK | map::USERPOINT | map::AIRSPACE | map::AIRCRAFT | map::AIRCRAFT_AI | map::AIRCRAFT_ONLINE | map::LOGBOOK).
  sort(DEFAULT_TYPE_SORT, alphaSort);

  // Remove all online aircraft having a simulator shadow from the index for this menu item only
  // Collect shadowed online aircraft first
  OnlinedataController *onlineDataController = NavApp::getOnlinedataController();
  QSet<map::MapRef> refs;
  for(const map::MapBase *base : index)
  {
    // Check shadowed AI aircraft
    const map::MapAiAircraft *ai = base->asPtr<map::MapAiAircraft>();
    if(ai != nullptr && ai->getAircraft().isOnlineShadow())
      refs.insert(map::MapRef(onlineDataController->getShadowedOnlineAircraft(ai->getAircraft()).getId(), map::AIRCRAFT_ONLINE));
    else
    {
      // Check shadowed user aircraft
      const map::MapUserAircraft *user = base->asPtr<map::MapUserAircraft>();
      if(user != nullptr && user->getAircraft().isOnlineShadow())
        refs.insert(map::MapRef(onlineDataController->getShadowedOnlineAircraft(user->getAircraft()).getId(), map::AIRCRAFT_ONLINE));
    }
  }

  // Remove shadowed online aircraft from index
  index.erase(std::remove_if(index.begin(), index.end(), [refs](const map::MapBase *base) -> bool {
    return base != nullptr && refs.contains(base->getRef());
  }), index.end());

  insertMenuOrAction(menu, mc::INFORMATION, index, tr("&Show Information for %1"), tr("Show information for airport or navaid"),
                     tr("Click"), QIcon(":/littlenavmap/resources/icons/globals.svg"));
}

void MapContextMenu::insertProcedureMenu(QMenu& menu)
{
  // Callback to enable/disable and change text depending on state
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      if(base != nullptr && base->type == map::AIRPORT)
      {
        // This is a submenu request if size is more than one - top level menu is not requested here
        bool submenu = resultIndex.size() > 1;
        bool departure = false, destination = false, arrivalProc = false, departureProc = false, roundtrip = false;
        disable = false;
        proc::procedureFlags(route, base, &departure, &destination, nullptr, &roundtrip, &arrivalProc, &departureProc);
        if(!arrivalProc && !departureProc)
        {
          // No procedures - disable and add remark
          text.append(tr(" (no procedure)"));
          disable = true;
        }
        else
        {
          if(destination && !roundtrip)
          {
            if(arrivalProc)
              // Airport is destination and has approaches/STAR
              text = submenu ? tr("%1 - Arrival/Approach Procedures") : tr("Show Arrival/Approach &Procedures for %1");
            else
            {
              // Airport is destination and has no approaches/STAR - disable
              text = submenu ? tr("%1 (no arrival/approach)") : tr("Show Arrival/Approach &Procedures for %1 (no arrival/approach)");
              disable = true;
            }
          }

          if(departure && !roundtrip)
          {
            if(departureProc)
              // Airport is departure and has SID
              text = submenu ? tr("%1 - Departure &Procedures") : tr("Show Departure &Procedures for %1");
            else
            {
              // Airport is departure and has no SID - disable
              text = submenu ? tr("%1 (no departure)") : tr("Show Departure &Procedures for %1 (no departure)");
              disable = true;
            }
          }
        }

        // Do our own text substitution for the airport to use shorter name
        if(text.contains("%1"))
          text = text.arg(map::airportText(*base->asPtr<map::MapAirport>(), TEXT_ELIDE_AIRPORT_NAME));
      }
      else
        // No object or not an airport
        disable = true;
    };

  insertMenuOrAction(menu, mc::PROCEDURE,
                     MapResultIndex().addRef(*result, map::AIRPORT).sort(alphaSort),
                     tr("Show &Procedures for %1"), tr("Show procedures for this airport"),
                     QString(), QIcon(":/littlenavmap/resources/icons/approach.svg"), false /* allowNoMapObject */, callback);
}

void MapContextMenu::insertProcedureAddMenu(QMenu& menu)
{
  MapResultIndex index;
  index.addRef(*result, map::PROCEDURE_POINT);

  // Erase all points which are route legs since the cannot be added - only deleted ============================
  index.erase(std::remove_if(index.begin(), index.end(), [](const map::MapBase *base) -> bool {
    return map::routeIndex(base) != -1;
  }), index.end());

  // Sort points by compound id ignoring the leg id
  std::sort(index.begin(), index.end(), [](const map::MapBase *base1, const map::MapBase *base2) -> bool {
    // The index contains only one type of PROCEDURE_POINT now
    return base1->asPtr<map::MapProcedurePoint>()->compoundId() < base2->asPtr<map::MapProcedurePoint>()->compoundId();
  });

  // Erase duplicates by compound id ignoring the leg id
  index.erase(std::unique(index.begin(), index.end(), [](const map::MapBase *base1, const map::MapBase *base2) -> bool {
    // The index contains only one type of PROCEDURE_POINT
    return base1->asPtr<map::MapProcedurePoint>()->compoundId() == base2->asPtr<map::MapProcedurePoint>()->compoundId();
  }), index.end());

  index.sort(DEFAULT_TYPE_SORT, alphaSort);

  // ==================================================
  // Callback to enable/disable and change text depending on state
  int iconSize = menu.fontMetrics().height();
  ActionCallback callback =
    [this, iconSize](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon& icon, bool& disable) -> void
    {
      // This is a submenu request if size is more than one - top level menu is not requested here
      bool submenu = resultIndex.size() > 1;
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = true;
      if(base != nullptr && base->type == map::PROCEDURE_POINT)
      {
        const map::MapProcedurePoint *pt = base->asPtr<map::MapProcedurePoint>();
        if(pt != nullptr)
        {
          const proc::MapProcedureLeg& leg = pt->getLeg();
          const proc::MapProcedureLegs *legs = pt->legs;
          if(legs != nullptr && !legs->isAnyCustom())
          {
            const Queries *queries = QueryManager::instance()->getQueriesGui();
            map::MapAirport airport = queries->getAirportQueryNav()->getAirportById(leg.airportId);
            queries->getMapQuery()->getAirportSim(airport);

            bool departure = false, destination = false;
            proc::procedureFlags(route, &airport, &departure, &destination);

            if(submenu && pt->previewAll)
              // Override icon to show color indicating procedure in multi preview
              icon = SymbolPainter::createProcedurePreviewIcon(legs->previewColor, iconSize);

            if(leg.mapType & proc::PROCEDURE_SID_ALL)
            {
              if(departure)
                text = submenu ? tr("%1") : tr("&Insert %1 into Flight Plan");
              else
                text = submenu ?
                       tr("%1 and use ") % airport.ident % tr(" as Departure") :
                       tr("&Use ") % airport.ident % tr(" and %1 as Departure");
            }
            else if(leg.mapType & proc::PROCEDURE_ARRIVAL_ALL)
            {
              if(destination)
                text = submenu ? tr("%1") : tr("&Insert %1 into Flight Plan");
              else
                text = submenu ?
                       tr("%1 and use ") % airport.ident % tr(" as Destination") :
                       tr("&Use ") % airport.ident % tr(" and %1 as Destination");
            }
            disable = false;
          }
        }
      }
    };

  insertMenuOrAction(menu, mc::PROCEDUREADD, index,
                     tr("&Insert Procedure %1 into Flight Plan"), tr("Add procedure to flight plan"),
                     QString(), QIcon(":/littlenavmap/resources/icons/approachselect.svg"), false /* allowNoMapObject */, callback);
}

void MapContextMenu::insertDepartureMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      // This is a submenu request if size is more than one - top level menu is not requested here
      bool submenu = resultIndex.size() > 1;
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      if(base != nullptr)
      {
        map::MapAirport airport;
        AirportQuery *airportQuery = QueryManager::instance()->getQueriesGui()->getAirportQuerySim();

        QString parkingText;
        QStringList otherSuffixes;
        if(base->getType() == map::HELIPAD)
        {
          // User clicked on helipad ================================
          const map::MapHelipad *helipad = base->asPtr<map::MapHelipad>();

          // Get related airport
          airport = airportQuery->getAirportById(helipad->airportId);
          parkingText = atools::elideTextShortMiddle(map::helipadText(*helipad), TEXT_ELIDE);

          map::MapStart currentStart = route.getDepartureStart();
          if(currentStart.isHelipad() && currentStart.id == helipad->startId)
          {
            // Same helipad already selected
            disable = true;
            otherSuffixes.append(tr("is start"));
          }
        }
        else if(base->getType() == map::PARKING)
        {
          // User clicked on parking ================================
          const map::MapParking *parking = base->asPtr<map::MapParking>();

          // Get related airport
          airport = airportQuery->getAirportById(parking->airportId);
          parkingText = atools::elideTextShortMiddle(map::parkingText(*parking), TEXT_ELIDE);

          map::MapParking currentParking = route.getDepartureParking();
          if(currentParking.id == parking->id)
          {
            // Same parking already selected
            disable = true;
            otherSuffixes.append(tr("is start"));
          }
        }
        else if(base->getType() == map::RUNWAYEND)
        {
          // User clicked on a runway end ================================
          const map::MapRunwayEnd *runwayEnd = base->asPtr<map::MapRunwayEnd>();

          airport = airportQuery->getAirportByRunwayEndId(runwayEnd->id);
          parkingText = map::runwayEndText(*runwayEnd) % tr(" as Start Position");

          map::MapStart currentStart = route.getDepartureStart();
          if(currentStart.isRunway() && currentStart.runwayEndId == runwayEnd->id)
          {
            // Same runway already selected
            disable = true;
            otherSuffixes.append(tr("is start"));
          }
        }
        else if(base->getType() == map::AIRPORT)
          // Clicked on airport - no parking and no helipad ========================
          airport = base->asObj<map::MapAirport>();

        bool departure, destination, alternate, roundtrip, noRunways = airport.noRunways();
        proc::procedureFlags(route, &airport, &departure, &destination, &alternate, &roundtrip);

        if(departure)
        {
          if(!parkingText.isEmpty())
            parkingText = tr("%1 ").arg(parkingText);
          if(noRunways && base->getType() == map::AIRPORT)
          {
            // Airport is already departure and has no runways - disable
            text = submenu ? tr("{parking}%1") : tr("&Select {parking}%1 as Departure");
            disable = true;
          }
          else if(base->getType() == map::AIRPORT)
            // Airport is departure and has runways - allow user to select a runway
            text = tr("&Select Departure Runway for %1");
          else
            // Select parking or helipad
            text = tr("&Select {parking}for %1");
        }
        else if(!destination)
        {
          if(!parkingText.isEmpty())
            parkingText = tr("%1 at ").arg(parkingText);
          // Normal airport in flight plan or outside - can select airport or parking/helipad
          text = submenu ? tr("{parking}%1") : tr("&Select {parking}%1 as Departure");
        }
        else
        {
          // Use text without dots since these are added by the suffix below
          text = submenu ? tr("{parking}%1") : tr("&Select {parking}%1 as Departure");
          disable = true;
        }

        // Replace or clear start text
        text.replace("{parking}", parkingText);

        // Add suffixes
        text.append(ContextMenuTool::airportItemSuffix(departure, destination, alternate, roundtrip,
                                                       base->getType() == map::AIRPORT ? noRunways : false, otherSuffixes));

        // Do our own text substitution for the airport to use shorter name
        if(text.contains("%1") && airport.isValid())
          text = text.arg(map::airportText(airport, TEXT_ELIDE_AIRPORT_NAME));

#ifdef DEBUG_INFORMATION
        qDebug() << Q_FUNC_INFO << text << "resultIndex.size()" << resultIndex.size()
                 << "noRunways" << noRunways << "departure" << departure << "destination" << destination
                 << "alternate" << alternate << "roundtrip" << roundtrip;
#endif
      }
      else
        // No object
        disable = true;
    };

  insertMenuOrAction(menu, mc::DEPARTURE,
                     MapResultIndex().addRef(*result, map::AIRPORT | map::HELIPAD | map::START | map::PARKING | map::RUNWAYEND).
                     sort(alphaSort),
                     tr("&Select %1 as Departure ..."), tr("Select departure for airport"),
                     QString(), QIcon(":/littlenavmap/resources/icons/airportroutestart.svg"), false /* allowNoMapObject */,
                     callback);
}

void MapContextMenu::insertDestinationMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      if(base != nullptr && base->type == map::AIRPORT)
      {
        // This is a submenu request if size is more than one - top level menu is not requested here
        bool submenu = resultIndex.size() > 1;
        const map::MapAirport *airport = base->asPtr<map::MapAirport>();
        bool departure, destination, alternate, roundtrip, noRunways = airport->noRunways();
        proc::procedureFlags(route, base, &departure, &destination, &alternate, &roundtrip);

        if(destination)
        {
          if(noRunways)
          {
            // Airport is destination and has no runways
            text = submenu ? tr("%1") : tr("Select %1 as &Destination");
            disable = true;
          }
          else
            // Airport is destination and has runways
            text = tr("Select &Destination Runway for %1");
        }
        else if(!departure)
          // Normal airport in flight plan or outside
          text = submenu ? tr("%1") : tr("Select %1 as &Destination");
        else
        {
          // Use text without dots since these are added by the suffix below
          text = submenu ? tr("%1") : tr("Select %1 as &Destination");
          disable = true;
        }

        text.append(ContextMenuTool::airportItemSuffix(departure, destination, alternate, roundtrip, noRunways));

        // Do our own text substitution for the airport to use shorter name
        if(text.contains("%1") && base->type == map::AIRPORT)
          text = text.arg(map::airportText(*base->asPtr<map::MapAirport>(), TEXT_ELIDE_AIRPORT_NAME));

#ifdef DEBUG_INFORMATION
        qDebug() << Q_FUNC_INFO << text << "resultIndex.size()" << resultIndex.size()
                 << "noRunways" << noRunways << "departure" << departure << "destination" << destination
                 << "alternate" << alternate << "roundtrip" << roundtrip;
#endif
      }
      else
        // No object or not an airport
        disable = true;
    };

  insertMenuOrAction(menu, mc::DESTINATION,
                     MapResultIndex().addRef(*result, map::AIRPORT).sort(alphaSort),
                     tr("Select %1 as &Destination ..."), tr("Select destination for airport"),
                     QString(), QIcon(":/littlenavmap/resources/icons/airportroutedest.svg"), false /* allowNoMapObject */,
                     callback);
}

void MapContextMenu::insertAlternateMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = base == nullptr;
      if(base != nullptr)
      {
        map::MapAirport airport = base->asObj<map::MapAirport>();

        if(airport.isValid())
        {
          QStringList otherSuffix;
          if(route.getSizeWithoutAlternates() < 1)
          {
            // No route legs at all - need at least one as destination
            disable = true;
            otherSuffix.append(tr("no destination"));
          }
          else
            proc::procedureAlternateFlags(route, airport, disable);

          bool departure, destination, alternate, roundtrip, noRunways = airport.noRunways();
          proc::procedureFlags(route, base, &departure, &destination, &alternate, &roundtrip);
          text.append(ContextMenuTool::airportItemAlternateSuffix(departure, destination, alternate, roundtrip, noRunways, otherSuffix));
        }
      }
    };

  insertMenuOrAction(menu, mc::ALTERNATE, MapResultIndex().addRef(*result, map::AIRPORT).sort(alphaSort),
                     tr("Select %1 as &Alternate"), tr("Add airport as alternate to the flight plan"),
                     QString(), QIcon(":/littlenavmap/resources/icons/airportroutealt.svg"), false /* allowNoMapObject */, callback);
}

void MapContextMenu::insertDirectToMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = !visibleOnMap;
      if(!disable)
      {
        text.append(proc::procedureTextSuffixDirectTo(route, map::routeIndex(base),
                                                      base == nullptr ? nullptr : base->asPtr<map::MapAirport>(), &disable));

        if(base == nullptr)
          // Any position
          text = text.contains(QStringLiteral("%1")) ? text.arg(tr("this position")) : text;
      }
    };

  insertMenuOrAction(menu, mc::DIRECT, MapResultIndex().
                     addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINT | map::USERPOINTROUTE).
                     sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("&Direct to %1"), tr("Change flight plan to fly direct to navaid, flight plan leg or position"),
                     QString(), QIcon(":/littlenavmap/resources/icons/directto.svg"), true /* allowNoMapObject */, callback);
}

void MapContextMenu::insertEditMenu(QMenu& menu)
{
  MapResultIndex index;
  index.addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINTROUTE);

  // Erase all points having route index of -1
  index.eraseNonRouteIndexLegs();

  // Add all marker types, userpoints and logbook
  index.addRef(*result, map::MARK_RANGE | map::MARK_DISTANCE | map::MARK_HOLDING | map::MARK_PATTERNS | map::USERPOINT | map::LOGBOOK);

  index.eraseRangeMarkerAttachedToNavaid();

  index.sort(DEFAULT_TYPE_SORT, alphaSort);

  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon& icon, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = !visibleOnMap || base == nullptr;
      if(!disable && base != nullptr)
      {
        bool submenu = resultIndex.size() > 1;
        if(map::routeIndex(base) != -1)
        {
          if(canEditRouteComment(base))
          {
            // Flight plan remarks edit
            // Modify text depending on type
            if(base->getType() == map::USERPOINTROUTE)
              text = tr("Edit Flight Plan &Position %1 ...");
            else
              text = tr("Edit Flight Plan &Position Remarks for %1 ...");
          }
          else
          {
            // Plan leg cannot be edited - add reason
            bool alternate;
            proc::procedureFlags(route, base, nullptr, nullptr, &alternate);

            if(alternate)
              text = tr("Edit Flight Plan &Position (is alternate)");
            else
              text = tr("Edit Flight Plan &Position (is procedure)");
            disable = true;
          }
        }
        else
          // All other are markers
          text = submenu ? tr("&%1 ...") : tr("Edit &%1 ...");

        icon = map::mapBaseIcon(base, QFontMetrics(QApplication::font()).height());
      }
    };

  insertMenuOrAction(menu, mc::EDIT, index,
                     tr("&Edit Feature %1 ..."), tr("Edit feature"),
                     tr("Alt+Click"), QIcon(":/littlenavmap/resources/icons/edit.svg"), false /* allowNoMapObject */, callback);
}

void MapContextMenu::insertRemoveMenu(QMenu& menu)
{
  // Create index ============================
  MapResultIndex index;
  index.addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINTROUTE | map::PROCEDURE_POINT);

  // Erase all points which are not route legs ============================
  index.erase(std::remove_if(index.begin(), index.end(), [this](const map::MapBase *base) -> bool {
    return map::routeIndex(base) == -1 || (base->type != map::PROCEDURE_POINT && isProcedure(base));
  }), index.end());

  // Remove missed approach if hidden  ============================
  if(!mapWidget->getShownMapTypes().testFlag(map::MISSED_APPROACH))
  {
    index.erase(std::remove_if(index.begin(), index.end(), [this](const map::MapBase *base) -> bool {
      return isMissed(base);
    }), index.end());
  }

  // Remove alternates if hidden  ============================
  if(!mapWidget->getShownMapDisplayTypes().testFlag(map::FLIGHTPLAN_ALTERNATE))
  {
    index.erase(std::remove_if(index.begin(), index.end(), [this](const map::MapBase *base) -> bool {
      return isAlternate(base);
    }), index.end());
  }

  // Erase duplicate occasions of procedures which can appear in double used waypoints
  index.eraseDuplicateProcedures();

  // Add all marker types, userpoints and logbook
  index.addRef(*result, map::USERPOINT | map::MARK_ALL | map::LOGBOOK);

  index.sort(DEFAULT_TYPE_SORT, alphaSort);

  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon& icon, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = !visibleOnMap || base == nullptr;
      if(!disable && base != nullptr)
      {
        bool submenu = resultIndex.size() > 1;
        if(map::routeIndex(base) != -1)
        {
          if(base->type == map::PROCEDURE_POINT)
          {
            // Delete flight plan procedure
            const map::MapProcedurePoint *procPt = base->asPtr<map::MapProcedurePoint>();
            if(procPt != nullptr)
            {
              QString procName = route.getProcedureLegText(procPt->getLeg().mapType,
                                                           false /* includeRunway */, true /* missedAsApproach */,
                                                           false /* transitionAsProcedure */);
              text = tr("&Delete %1 from Flight Plan").arg(procName);
              icon = QIcon(":/littlenavmap/resources/icons/approachoff.svg");
              disable = false;
            }
          }
          else if(base != nullptr)
            // Delete flight plan leg
            text = tr("&Delete %1 from Flight Plan");
        }
        else
        {
          text = submenu ? tr("&%1") : tr("Delete &%1");
          icon = map::mapBaseIconDelete(base, QFontMetrics(QApplication::font()).height());
        }
      }
    };

  insertMenuOrAction(menu, mc::REMOVE, index,
                     tr("&Delete Feature %1"), tr("Delete feature"),
                     tr("Delete+Click"), QIcon(":/littlenavmap/resources/icons/routedeleteleg.svg"), false /* allowNoMapObject */,
                     callback);
}

void MapContextMenu::insertRangeRingsMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = !visibleOnMap;
      if(base == nullptr)
        // Any position
        text = text.contains(QStringLiteral("%1")) ? text.arg(tr("this position")) : text;
    };

  insertMenuOrAction(menu, mc::RANGERINGS, MapResultIndex().
                     addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINT).
                     sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("Add Range &Rings at %1 ..."), tr("Add range rings at this position to map"),
                     tr("Shift+Click"), QIcon(":/littlenavmap/resources/icons/rangerings.svg"), true /* allowNoMapObject */, callback);
}

void MapContextMenu::insertNavaidRangeMenu(QMenu& menu)
{
  ActionCallback callback =
    [](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = base == nullptr;

      if(base != nullptr)
      {
        int range = 0;
        if(base->type == map::VOR)
          range = base->asObj<map::MapVor>().range;
        else if(base->type == map::NDB)
          range = base->asObj<map::MapNdb>().range;

        if(range < 1)
        {
          // VOR or NDB without valid range
          text.append(tr(" (no range)"));
          disable = true;
        }
      }
    };

  insertMenuOrAction(menu, mc::NAVAIDRANGE,
                     MapResultIndex().addRef(*result, map::VOR | map::NDB).sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("Add &Navaid Range Ring for %1"), tr("Add a range ring for the radio navaid on the map"),
                     tr("Shift+Click"), QIcon(":/littlenavmap/resources/icons/navrange.svg"), false /* allowNoMapObject */, callback);
}

void MapContextMenu::insertPatternMenu(QMenu& menu)
{
  ActionCallback callback =
    [](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      if(base != nullptr)
      {
        if(base->type == map::AIRPORT)
        {
          const map::MapAirport *airport = base->asPtr<map::MapAirport>();
          if(airport->noRunways())
          {
            text = ActionTool::addTextBeforeEllipsis(text, tr(" (no runway)"));
            disable = true;
          }
          else
            disable = false;

          // Do our own text substitution for the airport to use shorter name
          if(text.contains("%1"))
            text = text.arg(map::airportText(*base->asPtr<map::MapAirport>(), TEXT_ELIDE_AIRPORT_NAME));
        }
        else
        {
          // Not an airport
          text = ActionTool::addTextBeforeEllipsis(text, tr(" (not an airport)"));
          disable = true;
        }
      }
      else
        // No object
        disable = true;
    };

  insertMenuOrAction(menu, mc::PATTERN, MapResultIndex().addRef(*result, map::AIRPORT).sort(alphaSort),
                     tr("Add &Traffic Pattern at %1 ..."), tr("Add a traffic pattern to a runway for this airport"),
                     QString(), QIcon(":/littlenavmap/resources/icons/trafficpattern.svg"), false /* allowNoMapObject */, callback);
}

void MapContextMenu::insertHoldMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = !visibleOnMap;
      if(base == nullptr)
        text = tr("Add &Holding at this position ...");
    };

  insertMenuOrAction(menu, mc::HOLDING, MapResultIndex().
                     addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINT | map::USERPOINTROUTE).
                     sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("Add &Holding at %1 ..."), tr("Add a holding pattern on the map at a position or a navaid"),
                     QString(), QIcon(":/littlenavmap/resources/icons/enroutehold.svg"), true /* allowNoMapObject */, callback);
}

void MapContextMenu::insertAirportMsaMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString&, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = !visibleOnMap || base == nullptr;
    };

  insertMenuOrAction(menu, mc::AIRPORT_MSA, MapResultIndex().addRef(*result, map::AIRPORT_MSA).
                     sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("Add &MSA Diagram at %1"), tr("Add a MSA sector diagram on the map at an airport or a navaid"),
                     QString(), QIcon(":/littlenavmap/resources/icons/msa.svg"), false /* allowNoMapObject */, callback);
}

void MapContextMenu::insertAddRouteMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      if(base == nullptr)
        // Modify text only
        text = tr("Add Position to Flight &Plan");
      disable = !visibleOnMap;
    };

  insertMenuOrAction(menu, mc::ADDROUTE,
                     MapResultIndex().
                     addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINT).
                     sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("Add %1 to Flight &Plan"), tr("Add airport, navaid or position to the nearest flight plan leg"),
#ifdef Q_OS_MACOS
                     tr("Command+Alt+Click"),
#else
                     tr("Ctrl+Alt+Click"),
#endif
                     QIcon(":/littlenavmap/resources/icons/routeadd.svg"), true /* allowNoMapObject */, callback);
}

void MapContextMenu::insertAppendRouteMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      if(base == nullptr)
        // Modify text only
        text = tr("Append Position to &Flight Plan");
      disable = !visibleOnMap;
    };

  insertMenuOrAction(menu, mc::APPENDROUTE,
                     MapResultIndex().
                     addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINT).
                     sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("Append %1 to &Flight Plan"), tr("Append airport, navaid or position to the end of the flight plan"),
                     tr("Shift+Alt+Click"), QIcon(":/littlenavmap/resources/icons/routeadd.svg"), true /* allowNoMapObject */, callback);
}

void MapContextMenu::insertConvertProcedureMenu(QMenu& menu)
{
  // Create index ============================
  MapResultIndex index;
  index.addRef(*result, map::PROCEDURE_POINT);

  // Erase all points which are not route legs and are not procedure points ============================
  index.erase(std::remove_if(index.begin(), index.end(), [this](const map::MapBase *base) -> bool {
    return map::routeIndex(base) == -1 || (base->type != map::PROCEDURE_POINT && isProcedure(base));
  }), index.end());

  // Erase duplicate occasions of procedures which can appear in double used waypoints
  index.eraseDuplicateProcedures(true /* base */);

  index.sort(DEFAULT_TYPE_SORT, alphaSort);

  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = true;
      if(base != nullptr && base->type == map::PROCEDURE_POINT)
      {
        const map::MapProcedurePoint *procPt = base->asPtr<map::MapProcedurePoint>();
        if(procPt != nullptr)
        {
          proc::MapProcedureTypes baseType = procPt->legs->getProcedureTypeBase();

          // Get two names in case of converting approach. Then also convert the STAR as well
          QString procName1, procName2;
          if(baseType == proc::PROCEDURE_APPROACH && route.hasAnyStarProcedure())
            procName2 = route.getProcedureLegText(proc::PROCEDURE_STAR, false /* includeRunway */,
                                                  true /* missedAsApproach */, true /* transitionAsProcedure */);

          procName1 = route.getProcedureLegText(baseType, false /* includeRunway */,
                                                true /* missedAsApproach */, true /* transitionAsProcedure */);
          text = text.arg(atools::strJoin({procName1, procName2}, tr(", "), tr(" and ")));
          disable = false;
        }
      }

      if(disable)
        text = text.arg(tr("Procedure"));
    };

  insertMenuOrAction(menu, mc::CONVERTPROCEDURE, index,
                     tr("&Convert %1 to &Waypoints"), tr("Convert the procedure to waypoints which allows editing"),
                     QString(), QIcon(":/littlenavmap/resources/icons/approachconvert.svg"), false /* allowNoMapObject */,
                     callback);

}

void MapContextMenu::insertMarkAddonAirportMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString&, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = !visibleOnMap || base == nullptr;
    };

  insertMenuOrAction(menu, mc::MARKAIRPORTADDON,
                     MapResultIndex().
                     addRef(*result, map::AIRPORT).
                     sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("&Mark %1 as Add-on"), tr("Create a userpoint highlighting the airport as add-on"),
                     QString(), QIcon(":/littlenavmap/resources/icons/airportaddon.svg"), false /* allowNoMapObject */,
                     callback);
}

void MapContextMenu::insertUserpointAddMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      if(base == nullptr)
        // Modify text only
        text = tr("Add &Userpoint this position ...");
      disable = !visibleOnMap;
    };

  insertMenuOrAction(menu, mc::USERPOINTADD,
                     MapResultIndex().
                     addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINT).
                     sort(DEFAULT_TYPE_SORT, alphaSort),
                     tr("Add &Userpoint %1 ..."), tr("Add a userpoint at this position"),
#ifdef Q_OS_MACOS
                     tr("Command+Shift+Click"),
#else
                     tr("Ctrl+Shift+Click"),
#endif
                     QIcon(":/littlenavmap/resources/icons/userdata_add.svg"), true /* allowNoMapObject */,
                     callback);
}

void MapContextMenu::insertShowInRouteMenu(QMenu& menu)
{
  MapResultIndex index;
  index.addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINTROUTE).
  sort(DEFAULT_TYPE_SORT, alphaSort);

  // Erase all waypoints which are not part of the flight plan
  index.erase(std::remove_if(index.begin(), index.end(), [](const map::MapBase *base) -> bool {
    return map::routeIndex(base) == -1;
  }), index.end());

  insertMenuOrAction(menu, mc::SHOWINROUTE, index,
                     tr("Select Leg %1 in &Flight Plan"), tr("Select the related flight plan leg for a navaid or airport"),
                     QString(), QIcon(":/littlenavmap/resources/icons/routeselect.svg"), false);

}

void MapContextMenu::insertShowInSearchMenu(QMenu& menu)
{
  ActionCallback callback =
    [this](int index, const map::MapResultIndex& resultIndex, QString& text, QIcon&, bool& disable) -> void {
      const map::MapBase *base = resultIndex.ptrOrNull(index);
      disable = !visibleOnMap || base == nullptr;

      if(base != nullptr && base->type == map::AIRCRAFT)
      {
        // Add shadowed online aircraft for user
        const map::MapUserAircraft *userAircraft = base->asPtr<map::MapUserAircraft>();
        if(userAircraft != nullptr)
        {
          if(userAircraft->getAircraft().isOnlineShadow())
          {
            atools::fs::sc::SimConnectAircraft shadowedOnlineAircraft =
              NavApp::getOnlinedataController()->getShadowedOnlineAircraft(userAircraft->getAircraft());

            if(shadowedOnlineAircraft.isValid())
              text = tr("&Show %1 in Search").arg(map::aircraftTextShort(shadowedOnlineAircraft));
            else
              disable = true;
          }
          else
            disable = true;

          if(disable)
            text = tr("&Show in Search");
        }
      }
    };

  MapResultIndex index;
  index.addRef(*result, map::AIRPORT | map::VOR | map::NDB | map::WAYPOINT | map::USERPOINT | map::AIRSPACE |
               map::AIRCRAFT | map::AIRCRAFT_ONLINE | map::LOGBOOK).sort(DEFAULT_TYPE_SORT, alphaSort);

  // Erase all non-online airspaces and aircraft which are not online client shadows
  index.erase(std::remove_if(index.begin(), index.end(), [](const map::MapBase *base) -> bool {
    if(base->getType() == map::AIRSPACE)
      return !map::MapAirspaceSources(base->asPtr<map::MapAirspace>()->src).testFlag(map::AIRSPACE_SRC_ONLINE);

    return false;
  }), index.end());

  insertMenuOrAction(menu, mc::SHOWINSEARCH, index,
                     tr("&Show %1 in Search"), tr("Show the airport, navaid, userpoint or other object in the search window"),
                     QString(), QIcon(":/littlenavmap/resources/icons/search.svg"), false, callback);
}

bool MapContextMenu::exec(QPoint menuPos, QPoint point)
{
  clear();

  const MapScreenIndex *screenIndex = mapWidget->getScreenIndex();

  // ===================================================================================
  // Build menu - add actions

  if(!point.isNull() && !mapWidget->noRender())
    // Cursor can be outside of map region
    mapBasePos->position = mapWidget->getGeoPos(point);

  visibleOnMap = mapBasePos->position.isValid();

  // Get objects near position =============================================================
  map::MapObjectQueryTypes queryType = map::QUERY_MARK | map::QUERY_PREVIEW_PROC_POINTS | map::QUERY_PROC_RECOMMENDED;

  // Fetch alternates only if enabled on map
  if(mapWidget->getShownMapDisplayTypes().testFlag(map::FLIGHTPLAN_ALTERNATE))
    queryType |= map::QUERY_ALTERNATE;

  screenIndex->getAllNearest(point, OptionData::instance().getMapClickSensitivity(), *result, queryType);

  result->moveOnlineAirspacesToFront();

  // Disable all general menu items that depend on position ===========================
  ui->actionMapSetMark->setEnabled(visibleOnMap);
  ui->actionMapSetHome->setEnabled(visibleOnMap);
  ui->actionMapJumpCoordinates->setEnabled(visibleOnMap);

  // Copy coordinates ===================
  ui->actionMapCopyCoordinates->setEnabled(visibleOnMap);
  if(visibleOnMap)
    ui->actionMapCopyCoordinates->setText(ui->actionMapCopyCoordinates->text().arg(Unit::coords(mapBasePos->position)));

  // Enable or disable map marks ===========================
  ui->actionMapRangeRings->setEnabled(visibleOnMap);

  // Build the menu =============================================================
  // The result must not be modified after building the menu because objects are referenced via dataIndex by pointers
  buildMainMenu();

  // Show the menu ------------------------------------------------
  NavApp::applyStyleSheetMenu(&mapMenu);
  selectedAction = mapMenu.exec(menuPos + QPoint(3, 3));

  if(selectedAction != nullptr)
  {
    // A menu items was clicked ===============================
    qDebug() << Q_FUNC_INFO << "selectedAction text" << selectedAction->text() << "name" << selectedAction->objectName();

    if(!selectedAction->data().isNull())
    {
      MenuData data = dataIndex.value(selectedAction->data().toInt());
      selectedActionType = data.actionType;
      selectedBase = data.base;
      selectedRouteIndex = map::routeIndex(data.base);
    }

    qDebug() << Q_FUNC_INFO << "selectedActionType" << selectedActionType;
    if(selectedBase != nullptr)
      qDebug() << Q_FUNC_INFO << "selectedBase" << *selectedBase;

    return true;
  }
  else
    // Nothing clicked ==============================
    qDebug() << Q_FUNC_INFO << "null";

  return false;
}

bool MapContextMenu::canEditRouteComment(const map::MapBase *base) const
{
  if(base != nullptr)
  {
    int routeIndex = map::routeIndex(base);
    return routeIndex != -1 && route.canEditComment(routeIndex);
  }
  return false;
}

bool MapContextMenu::canEditRoutePoint(const map::MapBase *base) const
{
  if(base != nullptr)
  {
    int routeIndex = map::routeIndex(base);
    return routeIndex != -1 && route.canEditPoint(routeIndex);
  }
  return false;
}

QString MapContextMenu::procedureName(const map::MapBase *base) const
{
  if(base != nullptr)
  {
    int routeIndex = map::routeIndex(base);
    if(routeIndex != -1)
    {
      const RouteLeg& leg = route.value(routeIndex);
      if(leg.isAnyProcedure())
        return route.getProcedureLegText(leg.getProcedureType(),
                                         false /* includeRunway */, true /* missedAsApproach */, false /* transitionAsProcedure */);
    }
  }
  return QString();
}

bool MapContextMenu::isProcedure(const map::MapBase *base) const
{
  int routeIndex = map::routeIndex(base);
  if(routeIndex != -1)
    return route.value(routeIndex).isAnyProcedure();
  return false;
}

bool MapContextMenu::isAlternate(const map::MapBase *base) const
{
  int routeIndex = map::routeIndex(base);
  if(routeIndex != -1)
    return route.value(routeIndex).isAlternate();
  return false;
}

bool MapContextMenu::isMissed(const map::MapBase *base) const
{
  int routeIndex = map::routeIndex(base);
  if(routeIndex != -1)
    return route.value(routeIndex).isMissed();
  return false;
}
