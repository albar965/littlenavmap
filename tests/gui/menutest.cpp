/*****************************************************************************
* Opens all context menus, triggers all their commands and tests mouse actions, tooltips and information texts of the map.
*
* Uses the scenery library which is created by run_guitest.py for the scenario "menus". Mouse events are sent
* directly to the widgets. The mouse cursor is not moved.
*****************************************************************************/

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "app/navapp.h"
#include "common/mapmarkers.h"
#include "common/mapresult.h"
#include "fs/userdata/logdatamanager.h"
#include "fs/userdata/userdatamanager.h"
#include "geo/coordinateconverter.h"
#include "gui/mainwindow.h"
#include "info/infocontroller.h"
#include "mapgui/mapdetailhandler.h"
#include "mapgui/mapscreenindex.h"
#include "mapgui/maptooltip.h"
#include "mapgui/mapwidget.h"
#include "options/optiondata.h"
#include "profile/profilewidget.h"
#include "query/airportquery.h"
#include "query/querymanager.h"
#include "route/routecontroller.h"
#include "search/airportsearch.h"
#include "search/logdatasearch.h"
#include "search/proceduresearch.h"
#include "search/searchcontroller.h"
#include "search/userdatasearch.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"
#include "sql/sqltransaction.h"
#include "ui_mainwindow.h"
#include "userdata/userdatacontroller.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>
#include <qpa/qwindowsysteminterface.h>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::geo::Pos;
using atools::sql::SqlRecord;
using atools::sql::SqlTransaction;

namespace {

/* Menu items which are not triggered and the reason */
const QHash<QString, QString> SKIPPED({
#ifndef GUITEST_IGNORE_KNOWN_BUGS
  {"actionSearchTableCopy", "KNOWN BUG: Crash in SearchBaseTable::tableCopyClipboard()"},
#endif
});

struct MenuItem
{
  QStringList path; // Texts of all menus above and the item
  QString name; // Object name if not created dynamically
  bool enabled, checkable;

  QString text() const
  {
    return path.join(QStringLiteral(" > "));
  }
};

QString cleanText(QString text)
{
  return text.remove(QLatin1Char('&')).section(QLatin1Char('\t'), 0, 0);
}

void collectItems(const QMenu *menu, const QStringList& path, QList<MenuItem>& items)
{
  const QList<QAction *> actions = menu->actions();
  for(const QAction *action : actions)
  {
    if(action->isSeparator() || !action->isVisible())
      continue;
    const QStringList itemPath = path + QStringList(cleanText(action->text()));
    if(action->menu() != nullptr)
    {
      if(action->isEnabled())
        collectItems(action->menu(), itemPath, items);
      else
        items.append({itemPath, action->objectName(), false, false});
    }
    else
      items.append({itemPath, action->objectName(), action->isEnabled(), action->isCheckable()});
  }
}

/* Selects item like a user does by keyboard. Sub-menus have to be open to get the item as result of QMenu::exec(). */
bool selectItem(QMenu *menu, const QStringList& path)
{
  for(int i = 0; i < path.size(); i++)
  {
    const QList<QAction *> actions = menu->actions();
    QAction *found = nullptr;
    for(QAction *action : actions)
    {
      if(!action->isSeparator() && action->isEnabled() && cleanText(action->text()) == path.at(i))
      {
        found = action;
        break;
      }
    }
    if(found == nullptr)
      return false;
    menu->setActiveAction(found);
    if(i + 1 < path.size())
      menu = found->menu();
  }
  QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
  QApplication::sendEvent(menu, &press);
  return true;
}

RouteController *routeController()
{
  return NavApp::getRouteController();
}

const Route& route()
{
  return routeController()->getRouteConst();
}

QString routeText()
{
  QStringList result;
  for(int i = 0; i < route().size(); i++)
    result.append(route().value(i).isAlternate() ? QStringLiteral("(%1)").arg(route().value(i).getIdent()) : route().value(i).getIdent());
  return result.join(QLatin1Char(' '));
}

MapWidget *mapWidget()
{
  return NavApp::getMapWidgetGui();
}

MapMarkers *markers()
{
  return NavApp::getMapMarkers();
}

QString plain(const QString& html)
{
  QTextDocument document;
  document.setHtml(html);
  return document.toPlainText().replace(QChar::Nbsp, QLatin1Char(' ')).simplified();
}

bool acceptDialog(QDialog *dialog)
{
  dialog->accept();
  return true;
}

} // namespace

// ==============================================================================================
class MenuTest :
  public QObject
{
  Q_OBJECT

private:
  Ui::MainWindow *ui = nullptr;
  AirportQuery *airportQuery = nullptr;
  QTimer menuTimer;
  QList<MenuItem> menuItems; // Items of last opened menu
  QStringList selectPath; // Item to select in next menu. Closes menu if empty.
  bool menuShown = false, menuSelected = false;
  QString clipboard;

  /* Called while menu is open */
  void answerMenu()
  {
    QMenu *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    if(menu == nullptr || menuShown)
      return;
    menuShown = true;
    menuItems.clear();
    collectItems(menu, QStringList(), menuItems);
    if(selectPath.isEmpty())
      menu->close();
    else
    {
      menuSelected = selectItem(menu, selectPath);
      if(!menuSelected)
        menu->close();
    }
  }

  // Map ------------------------------------------------------------------------------
  void sendMouse(QEvent::Type type, const QPoint& point, Qt::MouseButton button, Qt::MouseButtons buttons,
                 Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    QMouseEvent event(type, QPointF(point), QPointF(mapWidget()->mapToGlobal(point)), button, buttons, modifiers);
    QApplication::sendEvent(mapWidget(), &event);
  }

  void move(const QPoint& point, Qt::MouseButtons buttons = Qt::NoButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    // Map ignores movements if window is in background
    if(!mapWidget()->isActiveWindow())
      QWindowSystemInterface::handleFocusWindowChanged<QWindowSystemInterface::SynchronousDelivery>(
        NavApp::getMainWindow()->windowHandle());
    sendMouse(QEvent::MouseMove, point, Qt::NoButton, buttons, modifiers);
  }

  void press(const QPoint& point, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    sendMouse(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, modifiers);
  }

  void release(const QPoint& point, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    sendMouse(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, modifiers);
  }

  void click(const QPoint& point, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    move(point, Qt::NoButton, modifiers);
    press(point, modifiers);
    release(point, modifiers);
  }

  static void pressKey(Qt::Key key)
  {
    QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
    QApplication::sendEvent(mapWidget(), &event);
  }

  static void turnWheel(const QPoint& point, int angle, Qt::KeyboardModifiers modifiers)
  {
    QWheelEvent event(QPointF(point), QPointF(mapWidget()->mapToGlobal(point)), QPoint(), QPoint(0, angle), Qt::NoButton, modifiers,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(mapWidget(), &event);
  }

  void drag(const QPoint& from, const QPoint& to)
  {
    move(from);
    press(from);
    move((from + to) / 2, Qt::LeftButton);
    move(to, Qt::LeftButton);
    release(to);
  }

  static QPoint point(const Pos& pos)
  {
    return mapWidget()->getScreenPoint(pos);
  }

  /* Object is not in the center */
  static void showMap(const Pos& pos, float distanceKm)
  {
    MapWidget *map = mapWidget();
    map->centerPosOnMap(Pos(pos.getLonX() + distanceKm / 3000.f, pos.getLatY() + distanceKm / 5000.f));
    map->setDistanceToMap(distanceKm, false);
    // Objects are loaded and added to the index while drawing
    QCoreApplication::processEvents();
    map->repaint();
    QCoreApplication::processEvents();
    map->repaint();
  }

  // Menus ------------------------------------------------------------------------------
  /* Opens menu for widget "map" or name of a widget and selects item if path is not empty. Returns false if menu was not opened. */
  bool openMenu(const QString& widget, const QPoint& pos, const QStringList& path = QStringList())
  {
    selectPath = path;
    menuShown = menuSelected = false;
    if(widget == QLatin1String("map") || widget == QLatin1String("profile"))
    {
      QWidget *receiver = widget == QLatin1String("map") ? static_cast<QWidget *>(mapWidget()) : NavApp::getMainWindow()->profileWidget;
      QContextMenuEvent event(QContextMenuEvent::Mouse, pos, receiver->mapToGlobal(pos));
      QApplication::sendEvent(receiver, &event);
    }
    else
    {
      QWidget *receiver = NavApp::getMainWindow()->findChild<QWidget *>(widget);
      if(receiver != nullptr)
        emit receiver->customContextMenuRequested(pos);
    }
    return menuShown;
  }

  /* Position of row and column in table */
  QPoint cell(const QString& widget, int row, const QString& header = QString())
  {
    QTableView *view = NavApp::getMainWindow()->findChild<QTableView *>(widget);
    int column = view->horizontalHeader()->logicalIndex(0);
    for(int i = 0; i < view->model()->columnCount() && !header.isEmpty(); i++)
    {
      if(view->model()->headerData(i, Qt::Horizontal).toString().simplified() == header)
        column = i;
    }
    const QModelIndex index = view->model()->index(row, column);
    view->scrollTo(index);
    return view->visualRect(index).center();
  }

  /* Path of first enabled item containing the text */
  QStringList itemPath(const QString& text) const
  {
    for(const MenuItem& item : menuItems)
    {
      if(item.enabled && item.text().contains(text))
        return item.path;
    }
    return QStringList();
  }

  QString allItems() const
  {
    QStringList texts;
    for(const MenuItem& item : menuItems)
      texts.append((item.enabled ? QString() : QStringLiteral("(off) ")) + item.text());
    return texts.join(QStringLiteral(" | "));
  }

  /* Opens the menu, looks for text and opens it again to select this item */
  bool selectInMenu(const QString& widget, const QPoint& pos, const QString& text)
  {
    if(!openMenu(widget, pos))
      return false;
    const QStringList path = itemPath(text);
    if(path.isEmpty())
    {
      qWarning().noquote() << "GUITEST no item" << text << "in" << allItems();
      return false;
    }
    return openMenu(widget, pos, path) && menuSelected;
  }

  /* All places having a context menu. Fills widget and position. */
  bool preparePlace(QString place, QString& widget, QPoint& pos)
  {
    pos = QPoint();

    // Keep flight plan if starting with "again"
    const bool keep = place.startsWith(QStringLiteral("again "));
    if(keep)
      place = place.section(QLatin1Char(' '), 1);
    else
      loadRoute(QStringLiteral("EDDF WAYAA WAYBB WAYCC VOA NDA EDDM"));
    if(!keep)
      routeController()->routeAddAlternate(airportQuery->getAirportByIdent(QStringLiteral("EDDN")));
    markers()->clear();
    addUserData();
    mapWidget()->cancelDragAll();
    dialogAnswer = nullptr;
    // Objects which are selected in the search are always shown on the map
    for(QTableView *view : {ui->tableViewAirportSearch, ui->tableViewNavSearch, ui->tableViewUserdata, ui->tableViewLogdata})
      view->clearSelection();

    const QString type = place.section(QLatin1Char(' '), 0, 0), object = place.section(QLatin1Char(' '), 1);
    widget = type;
    if(type == QLatin1String("map"))
    {
      static const QHash<QString, std::tuple<float, float, float> > POSITIONS({
        {"airport", {11.79f, 48.35f, 50.f}}, {"alternate", {11.08f, 49.50f, 50.f}}, {"other airport", {9.22f, 48.69f, 50.f}},
        {"VOR", {10.2f, 49.5f, 50.f}}, {"NDB", {10.5f, 49.2f, 50.f}},
        {"waypoint", {9.3f, 49.8f, 50.f}}, {"airway", {9.12f, 49.86f, 50.f}}, {"ILS", {8.15f, 50.03f, 50.f}},
        {"holding", {12.0f, 50.6f, 50.f}}, {"MSA", {12.6f, 49.6f, 50.f}}, {"airspace", {11.0f, 50.65f, 50.f}},
        {"parking", {8.565f, 50.035f, 2.f}}, {"helipad", {8.575f, 50.035f, 2.f}}, {"runway end", {8.55f, 50.03f, 2.f}},
        {"userpoint", {12.5f, 48.9f, 50.f}}, {"range rings", {13.f, 49.f, 50.f}}, {"measurement line", {13.f, 49.f, 50.f}},
        {"hold marker", {13.f, 49.f, 50.f}}, {"traffic pattern", {11.79f, 48.35f, 20.f}}, {"nothing", {13.f, 48.f, 50.f}},
        {"far away", {13.f, 48.f, 15000.f}}});
      if(!POSITIONS.contains(object))
        return false;
      const auto [lonx, laty, distance] = POSITIONS.value(object);
      const Pos position(lonx, laty);
      if(object == QLatin1String("range rings"))
        addRangeMarker(position);
      else if(object == QLatin1String("measurement line"))
        addDistanceMarker(position, Pos(13.2f, 49.1f));
      else if(object == QLatin1String("hold marker"))
        addHoldingMarker(position);
      showMap(position, distance);
      pos = point(position);
      return mapWidget()->rect().contains(pos);
    }

    if(type.startsWith(QStringLiteral("tableView")) && type != QLatin1String("tableViewRoute"))
    {
      ui->tabWidgetSearch->setCurrentWidget(type == QLatin1String("tableViewAirportSearch") ? ui->tabAirportSearch :
                                            type == QLatin1String("tableViewNavSearch") ? ui->tabNavIdSearch :
                                            type == QLatin1String("tableViewUserdata") ? ui->tabUserdataSearch : ui->tabLogdataSearch);
      NavApp::getMainWindow()->findChild<QTableView *>(type)->clearSelection();
      // Commands above can set filters
      if(type == QLatin1String("tableViewUserdata"))
        NavApp::getUserdataSearch()->resetSearch();
      else if(type == QLatin1String("tableViewLogdata"))
        NavApp::getLogdataSearch()->resetSearch();
    }
    if(type.startsWith(QStringLiteral("tableView")))
    {
      QTableView *view = NavApp::getMainWindow()->findChild<QTableView *>(type);
      if(object == QLatin1String("all"))
      {
        view->selectAll();
        pos = cell(type, 0);
      }
      else if(object == QLatin1String("destination"))
        pos = cell(type, 0, QStringLiteral("Destination Ident"));
      else
      {
        // Number or ident
        bool ok;
        int row = object.toInt(&ok);
        for(int i = 0; i < view->model()->rowCount() && !ok; i++)
        {
          for(int column = 0; column < view->model()->columnCount() && !ok; column++)
          {
            if(view->model()->index(i, column).data().toString() == object)
            {
              row = i;
              pos = view->visualRect(view->model()->index(i, column)).center();
              ok = true;
            }
          }
        }
        if(!ok)
          return false;
        view->selectRow(row);
        if(pos.isNull())
          pos = cell(type, row);
      }
      return view->model()->rowCount() > 0;
    }
    if(type == QLatin1String("treeWidgetApproachSearch"))
    {
      const map::MapAirport airport = airportQuery->getAirportByIdent(QStringLiteral("EDDF"));
      NavApp::getSearchController()->getProcedureSearch()->showProcedures(airport, false, false);
      pos = ui->treeWidgetApproachSearch->visualItemRect(ui->treeWidgetApproachSearch->topLevelItem(0)).center();
      return ui->treeWidgetApproachSearch->topLevelItemCount() > 0;
    }
    if(type == QLatin1String("profile"))
    {
      ui->dockWidgetProfile->show();
      ui->dockWidgetProfile->raise();
      QCoreApplication::processEvents();
      pos = NavApp::getMainWindow()->profileWidget->rect().center();
      return true;
    }
    // Can be hidden by first menu item
    ui->statusBar->show();
    pos = QPoint(5, 5);
    return true;
  }

  /* 0 = all, 1 = only map, 2 = all except map */
  static void addPlaces(int part = 0)
  {
    QTest::addColumn<QString>("place");
    for(const char *place : {
          "map airport", "map alternate", "map other airport", "map VOR", "map NDB", "map waypoint", "map airway", "map ILS", "map holding",
          "map MSA", "map airspace", "map parking", "map helipad", "map runway end", "map userpoint", "map range rings",
          "map measurement line", "map hold marker", "map nothing", "map far away",
          "tableViewRoute 0", "tableViewRoute 2", "tableViewRoute 4", "tableViewRoute 6", "tableViewRoute 7", "tableViewRoute all",
          "tableViewAirportSearch 0", "tableViewAirportSearch all", "tableViewNavSearch 0", "tableViewNavSearch all",
          "tableViewUserdata 0", "tableViewUserdata all", "tableViewLogdata 0", "tableViewLogdata destination", "tableViewLogdata all",
          "treeWidgetApproachSearch", "profile", "statusBar", "textBrowserAircraftProgressInfo"})
    {
      // Allows to run only one place for debugging
      if(qEnvironmentVariableIsSet("GUITEST_PLACE") && qEnvironmentVariable("GUITEST_PLACE") != QString::fromLatin1(place))
        continue;
      if(part == 0 || (part == 1) == QByteArray(place).startsWith("map "))
        QTest::newRow(place) << QString::fromLatin1(place);
    }
  }

  // Data ------------------------------------------------------------------------------
  static bool loadRoute(const QString& text)
  {
    routeController()->loadFlightplanRouteStrCmdOrDataExchange(text);
    return routeText() == text;
  }

  static void addRangeMarker(const Pos& pos)
  {
    map::RangeMarker marker;
    marker.id = markers()->getNextMapMarkerId();
    marker.position = pos;
    marker.text = QStringLiteral("Label");
    marker.ranges = {2., 4.};
    marker.color = Qt::red;
    markers()->addRangeMark(marker);
  }

  static void addDistanceMarker(const Pos& from, const Pos& to)
  {
    map::DistanceMarker marker;
    marker.id = markers()->getNextMapMarkerId();
    marker.from = from;
    marker.to = marker.position = to;
    marker.color = Qt::red;
    marker.nav.magvar = 0.f;
    marker.text = QStringLiteral("Line");
    markers()->addDistanceMark(marker);
  }

  static void addHoldingMarker(const Pos& pos)
  {
    map::HoldingMarker marker;
    marker.id = markers()->getNextMapMarkerId();
    marker.position = marker.holding.position = pos.alt(7000.f);
    marker.holding.courseTrue = 90.f;
    marker.holding.nav.magvar = 0.f;
    // Not initialized by the program
    marker.holding.turnLeft = true;
    marker.holding.time = 1.f;
    marker.holding.speedLimit = marker.holding.minAltititude = marker.holding.maxAltititude = 0.f;
    marker.holding.length = 4.f;
    marker.holding.speedKts = 200.f;
    markers()->addHoldingMark(marker);
  }

  /* One userpoint and one flight. Restores them if deleted by a command. */
  static void addUserData()
  {
    bool changed = false;
    for(atools::sql::DataManagerBase *manager :
        std::initializer_list<atools::sql::DataManagerBase *>({NavApp::getUserdataManager(), NavApp::getLogdataManager()}))
    {
      atools::sql::SqlQuery query(QStringLiteral("select count(1) from ") + manager->tableName, manager->getDatabase());
      query.exec();
      query.next();
      const int count = query.valueInt(0);
      query.finish();
      if(count == 1)
        continue;

      changed = true;
      {
        SqlTransaction transaction(manager->getDatabase());
        query.exec(QStringLiteral("delete from ") + manager->tableName);
        transaction.commit();
      }
      SqlRecord record = manager->getEmptyRecord();
      if(record.contains("departure_ident"))
      {
        record.setValue("departure_ident", "EDDF");
        record.setValue("departure_name", "Frankfurt");
        record.setValue("departure_lonx", 8.57);
        record.setValue("departure_laty", 50.03);
        record.setValue("departure_time", QDateTime(QDate(2026, 1, 1), QTime(10, 0)));
        record.setValue("destination_ident", "EDDS");
        record.setValue("destination_name", "Stuttgart");
        record.setValue("destination_lonx", 9.22);
        record.setValue("destination_laty", 48.69);
        record.setValue("distance", 84.);
        record.setValue("aircraft_type", "C172");
      }
      else
      {
        record.setValue("type", "Bookmark");
        record.setValue("name", "Test point");
        record.setValue("ident", "UPT");
        record.setValue("description", "Text of point");
        record.setValue("visible_from", 250);
        record.setValue("last_edit_timestamp", QDateTime(QDate(2026, 1, 1), QTime(10, 0)));
        record.setValue("lonx", 12.5);
        record.setValue("laty", 48.9);
      }
      SqlTransaction transaction(manager->getDatabase());
      manager->insertOneRecord(record);
      transaction.commit();
    }
    if(changed)
    {
      NavApp::getUserdataSearch()->refreshData(false, false, true);
      NavApp::getLogdataSearch()->refreshData(false, false, true);
      // Clear cached objects of map
      emit NavApp::getUserdataController()->userdataChanged();
    }
  }

private slots:
  void initTestCase()
  {
    ui = NavApp::getMainUi();
    airportQuery = QueryManager::instance()->getQueriesGui()->getAirportQuerySim();
    clipboard = QGuiApplication::clipboard()->text();
    connect(&menuTimer, &QTimer::timeout, this, &MenuTest::answerMenu);
    menuTimer.start(10);

    ui->dockWidgetSearch->show();
    ui->dockWidgetSearch->raise();
    ui->actionMapProjectionMercator->trigger();
    for(QAction *action : {ui->actionMapShowVor, ui->actionMapShowNdb, ui->actionMapShowWp, ui->actionMapShowVictorAirways,
                           ui->actionMapShowAirports, ui->actionMapShowIls, ui->actionMapShowHolding, ui->actionMapShowAirportMsa,
                           ui->actionShowAirspaces, ui->actionMapShowRoute, ui->actionMapShowAlternate})
    {
      if(!action->isChecked())
        action->trigger();
    }
    QVERIFY(ui->actionShowAirspaces->isChecked());
  }

  void init()
  {
    markers()->clear();
    mapWidget()->cancelDragAll();
    mapWidget()->noInfoClick = false;
    ui->actionMapDragAndDropEditMode->setChecked(true);
    dialogAnswer = nullptr;
    shownDialogTexts.clear();
    shownErrorTexts.clear();
  }

  void cleanup()
  {
    QTRY_VERIFY(!isDialogOpen());
    QVERIFY(QApplication::activePopupWidget() == nullptr);
  }

  void cleanupTestCase()
  {
    // Commands above copy texts
    QGuiApplication::clipboard()->setText(clipboard);
  }

  // Menus ===============================================================================
  void menuTexts_data()
  {
    addPlaces();
  }

  void menuTexts()
  {
    QFETCH(QString, place);
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(place, widget, pos));
    QVERIFY(openMenu(widget, pos));
    QVERIFY(!menuItems.isEmpty());
    fprintf(stderr, "MENU %s: %s\n", qPrintable(place), allItems().toUtf8().constData());

    static const QRegularExpression PLACEHOLDER(QStringLiteral("%L?[0-9]"));
    QSet<QString> texts;
    for(const MenuItem& item : std::as_const(menuItems))
    {
      QVERIFY2(!item.path.constLast().trimmed().isEmpty(), qPrintable(allItems()));
      QVERIFY2(!item.text().contains(PLACEHOLDER), qPrintable(item.text()));
      // Text for object is empty if disabled or if objects are in the sub-menu
      if(item.enabled && item.path.size() == 1)
        QVERIFY2(!item.text().contains(QStringLiteral("  ")), qPrintable(item.text()));
      QVERIFY2(!texts.contains(item.text()), qPrintable(item.text()));
      texts.insert(item.text());
    }
  }

  void menuCommands_data()
  {
    // Divided into two scenarios which run at the same time
    addPlaces(qEnvironmentVariable("GUITEST_SCENARIO") == QLatin1String("menusmap") ? 1 : 2);
  }

  /* Triggers all enabled items of the menu one after the other */
  void menuCommands()
  {
    QFETCH(QString, place);
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(place, widget, pos));
    QVERIFY(openMenu(widget, pos));
    const QList<MenuItem> items = menuItems;
    int number = 0;
    for(const MenuItem& item : items)
    {
      // Menus are not available while measuring - see also mouse tests
      if(!item.enabled || SKIPPED.contains(item.name) || item.name == QLatin1String("actionStartDistanceMarker"))
        continue;

      QVERIFY(preparePlace(place, widget, pos));
      // Allows to find command after a crash
      fprintf(stderr, "COMMAND %s: %s\n", qPrintable(place), item.text().toUtf8().constData());
      fflush(stderr);
      shownErrorTexts.clear();
      for(int i = 0; i < (item.checkable && !item.path.constLast().contains(QStringLiteral("Statusbar")) ? 2 : 1); i++)
      {
        QVERIFY2(openMenu(widget, pos, item.path), qPrintable(item.text()));
        QVERIFY2(menuSelected, qPrintable(item.text() + QStringLiteral(" not found in ") + allItems()));
        QTRY_VERIFY2(!isDialogOpen(), qPrintable(item.text()));
        QVERIFY2(shownErrorTexts.isEmpty(), qPrintable(item.text() + QStringLiteral(": ") + shownErrorTexts.join(QStringLiteral(" | "))));
      }
      number++;
    }
    QVERIFY(number > 0);
  }

  /* No word twice in a row like in "Edit Userpoint Userpoint UPT" and only one "..." */
  void menuWords_data()
  {
    addPlaces();
  }

  void menuWords()
  {
    QFETCH(QString, place);
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(place, widget, pos));
    QVERIFY(openMenu(widget, pos));
    static const QRegularExpression TWICE(QStringLiteral("\\b(\\w+( Entry)?) \\1\\b"));
    QStringList errors;
    for(const MenuItem& item : std::as_const(menuItems))
    {
      if((item.text().contains(TWICE) && !item.text().startsWith(QStringLiteral("Add Userpoint"))) || item.text().count(QStringLiteral("...")) > 1)
        errors.append(item.text());
    }
    if(place.startsWith(QStringLiteral("tableViewUserdata")) || place.startsWith(QStringLiteral("tableViewLogdata")))
      KNOWN_BUG("Type is shown twice in SearchBaseTable::contextMenu()");
    else if(place == QLatin1String("map airport") || place == QLatin1String("map far away"))
      KNOWN_BUG("Text of disabled item has \"...\" twice in MapContextMenu::insertDepartureMenu()");
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QStringLiteral(" | "))));
  }

  // Results of menu commands ===============================================================
  void menuChangesPlan_data()
  {
    QTest::addColumn<QString>("place");
    QTest::addColumn<QString>("plan");
    QTest::addColumn<QString>("item");
    QTest::addColumn<QString>("result");
    const auto row = [](const char *place, const char *plan, const char *item, const char *result) {
                       QTest::newRow(qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(place), QLatin1String(item))))
                         << place << plan << item << result;
                     };
    row("map other airport", "EDDF VOA EDDM", "as Alternate", "EDDF VOA EDDM (EDDS)");
    row("map other airport", "EDDF VOA EDDM", "Append Airport", "EDDF VOA EDDM EDDS");
    row("map other airport", "EDDF VOA EDDM", "Add Airport", "EDDF EDDS VOA EDDM");
    row("map VOR", "EDDF VOA EDDM", "Delete VOR", "EDDF EDDM");
    row("map NDB", "EDDF VOA EDDM", "Add NDB", "EDDF VOA NDA EDDM");
    row("map NDB", "EDDF VOA EDDM", "Append NDB", "EDDF VOA EDDM NDA");
    row("map waypoint", "EDDF VOA EDDM", "Add Waypoint", "EDDF WAYBB VOA EDDM");
    row("map userpoint", "EDDF EDDM", "Append Userpoint", "EDDF EDDM UPT");
    row("map airport", "EDDF VOA EDDM", "Delete Airport", "EDDF VOA");
    row("tableViewRoute 1", "EDDF VOA NDA EDDM", "Delete selected", "EDDF NDA EDDM");
    row("tableViewRoute 1", "EDDF VOA NDA EDDM", "Legs Down", "EDDF NDA VOA EDDM");
    row("tableViewRoute 2", "EDDF VOA NDA EDDM", "Legs Up", "EDDF NDA VOA EDDM");
    row("tableViewAirportSearch EDDS", "EDDF VOA EDDM", "Append", "EDDF VOA EDDM EDDS");
    row("tableViewAirportSearch EDDS", "EDDF VOA EDDM", "as Alternate", "EDDF VOA EDDM (EDDS)");
    row("tableViewNavSearch NDA", "EDDF VOA EDDM", "Add ", "EDDF VOA NDA EDDM");
    row("tableViewUserdata 0", "EDDF EDDM", "Append", "EDDF EDDM UPT");
  }

  void menuChangesPlan()
  {
    QFETCH(QString, place);
    QFETCH(QString, plan);
    QFETCH(QString, item);
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(place, widget, pos));
    QVERIFY(loadRoute(plan));
    QVERIFY(preparePlace(QStringLiteral("again ") + place, widget, pos));
    QVERIFY(selectInMenu(widget, pos, item));
    QTEST(routeText(), "result");

    // Undo and redo
    const QString changed = routeText();
    routeController()->undoStack->undo();
    QCOMPARE(routeText(), plan);
    routeController()->undoStack->redo();
    QCOMPARE(routeText(), changed);
  }

  void menuAddsMarkers()
  {
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(QStringLiteral("map VOR"), widget, pos));
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Add Navaid Range Ring")));
    QCOMPARE(markers()->getRangeMarkers().size(), 1);
    QCOMPARE(markers()->getRangeMarkers().first().ranges, QList<double>({130.}));
    QVERIFY(markers()->getRangeMarkers().first().position.distanceMeterTo(Pos(10.2f, 49.5f)) < 10.f);
    QVERIFY(markers()->getRangeMarkers().first().text.contains(QStringLiteral("VOA")));

    QVERIFY(preparePlace(QStringLiteral("map MSA"), widget, pos));
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Add MSA Diagram")));
    QCOMPARE(markers()->getMsaMarkers().size(), 1);
    QCOMPARE(markers()->getMsaMarkers().first().msa.altitudes, QList<float>({3000.f, 5000.f}));

    QVERIFY(preparePlace(QStringLiteral("map waypoint"), widget, pos));
    dialogAnswer = acceptDialog;
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Add Holding")));
    QCOMPARE(markers()->getHoldingMarkers().size(), 1);
    QVERIFY(markers()->getHoldingMarkers().first().position.distanceMeterTo(Pos(9.3f, 49.8f)) < 10.f);

    QVERIFY(preparePlace(QStringLiteral("map waypoint"), widget, pos));
    dialogAnswer = acceptDialog;
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Add Range Rings")));
    QCOMPARE(markers()->getRangeMarkers().size(), 1);
    QVERIFY(markers()->getRangeMarkers().first().position.distanceMeterTo(Pos(9.3f, 49.8f)) < 10.f);

    QVERIFY(preparePlace(QStringLiteral("map airport"), widget, pos));
    dialogAnswer = acceptDialog;
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Add Traffic Pattern")));
    QCOMPARE(markers()->getPatternMarkers().size(), 1);
    QCOMPARE(markers()->getPatternMarkers().first().airportIdent, QStringLiteral("EDDM"));
  }

  void menuDeletesMarkers_data()
  {
    QTest::addColumn<QString>("place");
    for(const char *place : {"map range rings", "map measurement line", "map hold marker"})
      QTest::newRow(place) << QString::fromLatin1(place);
  }

  void menuDeletesMarkers()
  {
    QFETCH(QString, place);
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(place, widget, pos));
    QVERIFY(markers()->hasAnyMarkers());
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Delete ")));
    QVERIFY(!markers()->hasAnyMarkers());
  }

  void menuShowsObject()
  {
    QString widget;
    QPoint pos;
    // Search
    QVERIFY(preparePlace(QStringLiteral("map other airport"), widget, pos));
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("in Search")));
    QTRY_COMPARE(ui->tableViewAirportSearch->model()->rowCount(), 1);
    QCOMPARE(ui->tabWidgetSearch->currentWidget(), ui->tabAirportSearch);
    NavApp::getSearchController()->getAirportSearch()->resetSearch();

    // Flight plan table
    QVERIFY(preparePlace(QStringLiteral("map VOR"), widget, pos));
    ui->tableViewRoute->clearSelection();
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Select Leg")));
    QCOMPARE(ui->tableViewRoute->selectionModel()->selectedRows().size(), 1);
    QCOMPARE(ui->tableViewRoute->selectionModel()->selectedRows().constFirst().row(), 4);

    // Center for distance search
    QVERIFY(preparePlace(QStringLiteral("map nothing"), widget, pos));
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Set Center")));
    QVERIFY(mapWidget()->getSearchMarkPos().distanceMeterTo(Pos(13.f, 48.f)) < 1000.f);

    // Coordinates as text
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("More > Copy")));
    const QString text = QGuiApplication::clipboard()->text();
    QVERIFY2(text.contains(QLatin1Char('N')) && text.contains(QLatin1Char('E')), qPrintable(text));

    // Table shows position on map
    QVERIFY(preparePlace(QStringLiteral("tableViewAirportSearch EDDS"), widget, pos));
    mapWidget()->centerPosOnMap(Pos(60.f, 0.f));
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("on Map")));
    QTRY_VERIFY(mapWidget()->rect().contains(point(Pos(9.22f, 48.69f))));
  }

  void menuFiltersSearch()
  {
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(QStringLiteral("tableViewAirportSearch EDDS"), widget, pos));
    QCOMPARE(ui->tableViewAirportSearch->model()->rowCount(), 4);
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("including")));
    QTRY_COMPARE(ui->tableViewAirportSearch->model()->rowCount(), 1);
    QVERIFY(selectInMenu(widget, QPoint(5, 5), QStringLiteral("Reset Search")));
    QTRY_COMPARE(ui->tableViewAirportSearch->model()->rowCount(), 4);

    QVERIFY(preparePlace(QStringLiteral("tableViewUserdata 0"), widget, pos));
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("excluding")));
    QTRY_COMPARE(ui->tableViewUserdata->model()->rowCount(), 0);
    NavApp::getUserdataSearch()->resetSearch();
    QTRY_COMPARE(ui->tableViewUserdata->model()->rowCount(), 1);
  }

  // Mouse ===============================================================================
  void mouseChangesPlan_data()
  {
    QTest::addColumn<QString>("plan");
    QTest::addColumn<int>("modifiers");
    QTest::addColumn<QPointF>("from");
    QTest::addColumn<QPointF>("to"); // Same as from for a click
    QTest::addColumn<QString>("result");
    const QPointF vor(10.2, 49.5), ndb(10.5, 49.2), airport(9.22, 48.69), leg(10.35, 49.35);
    const int add = Qt::ControlModifier | Qt::AltModifier, append = Qt::AltModifier | Qt::ShiftModifier,
              remove = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier;
    QTest::newRow("add") << "EDDF VOA EDDM" << add << ndb << ndb << "EDDF VOA NDA EDDM";
    QTest::newRow("append") << "EDDF VOA EDDM" << append << airport << airport << "EDDF VOA EDDM EDDS";
    QTest::newRow("delete") << "EDDF VOA NDA EDDM" << remove << vor << vor << "EDDF NDA EDDM";
    QTest::newRow("drag leg") << "EDDF VOA NDA EDDM" << 0 << leg << airport << "EDDF VOA EDDS NDA EDDM";
    QTest::newRow("drag waypoint") << "EDDF VOA EDDM" << 0 << vor << ndb << "EDDF NDA EDDM";
    QTest::newRow("drag destination") << "EDDF VOA EDDM" << 0 << QPointF(11.79, 48.35) << airport << "EDDF VOA EDDS";
    QTest::newRow("click only") << "EDDF VOA EDDM" << 0 << vor << vor << "EDDF VOA EDDM";
  }

  void mouseChangesPlan()
  {
    QFETCH(QString, plan);
    QFETCH(int, modifiers);
    QFETCH(QPointF, from);
    QFETCH(QPointF, to);
    QVERIFY(loadRoute(plan));
    showMap(Pos(10.2f, 49.2f), 250.f);
    const QPoint pointFrom = point(Pos(from.x(), from.y())), pointTo = point(Pos(to.x(), to.y()));
    QVERIFY(mapWidget()->rect().contains(pointFrom) && mapWidget()->rect().contains(pointTo));
    if(from == to)
      click(pointFrom, Qt::KeyboardModifiers(modifiers));
    else
      drag(pointFrom, pointTo);
    QTEST(routeText(), "result");
    QCOMPARE(mapWidget()->mouseState, ms::MouseStates(ms::DRAG_NONE));
  }

  void dragToFreePosition()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF VOA EDDM")));
    showMap(Pos(10.2f, 49.2f), 250.f);
    const Pos target(9.9f, 48.9f);
    drag(point(Pos(10.2f, 49.5f)), point(target));
    QCOMPARE(route().size(), 3);
    QVERIFY(route().value(1).getMapType() == map::USERPOINTROUTE);
    QVERIFY(route().value(1).getPosition().distanceMeterTo(target) < 1500.f);
  }

  void dragMarkers()
  {
    routeController()->newFlightplan();
    const Pos from(13.f, 49.f), to(13.4f, 49.2f);
    addRangeMarker(from);
    showMap(from, 200.f);
    drag(point(from), point(to));
    QCOMPARE(markers()->getRangeMarkers().size(), 1);
    QVERIFY(markers()->getRangeMarkers().first().position.distanceMeterTo(to) < 1000.f);

    markers()->clear();
    addHoldingMarker(from);
    showMap(from, 200.f);
    drag(point(from), point(to));
    QCOMPARE(markers()->getHoldingMarkers().size(), 1);
    QVERIFY(markers()->getHoldingMarkers().first().position.distanceMeterTo(to) < 1000.f);
    QCOMPARE(markers()->getHoldingMarkers().first().position.getAltitude(), 7000.f);

    // Both ends of line
    markers()->clear();
    addDistanceMarker(from, Pos(13.6f, 48.6f));
    showMap(from, 200.f);
    drag(point(Pos(13.6f, 48.6f)), point(to));
    QVERIFY(markers()->getDistanceMarkers().first().to.distanceMeterTo(to) < 1000.f);
    QVERIFY(markers()->getDistanceMarkers().first().from.distanceMeterTo(from) < 10.f);
    showMap(from, 200.f);
    drag(point(from), point(Pos(12.6f, 48.6f)));
    QVERIFY(markers()->getDistanceMarkers().first().from.distanceMeterTo(Pos(12.6f, 48.6f)) < 1000.f);
    QVERIFY(markers()->getDistanceMarkers().first().to.distanceMeterTo(to) < 1000.f);
  }

  /* Escape key and right button restore the old position */
  void cancelDrag_data()
  {
    QTest::addColumn<bool>("escape");
    QTest::newRow("escape") << true;
    QTest::newRow("right button") << false;
  }

  void cancelDrag()
  {
    QFETCH(bool, escape);
    routeController()->newFlightplan();
    const Pos from(13.f, 49.f), to(13.4f, 49.2f);
    addRangeMarker(from);
    showMap(from, 200.f);
    move(point(from));
    press(point(from));
    move(point(to), Qt::LeftButton);
    QVERIFY(markers()->getRangeMarkers().first().position.distanceMeterTo(to) < 1000.f);
    if(escape)
      pressKey(Qt::Key_Escape);
    else
      sendMouse(QEvent::MouseButtonPress, point(to), Qt::RightButton, Qt::LeftButton | Qt::RightButton);
    QVERIFY(markers()->getRangeMarkers().first().position.distanceMeterTo(from) < 10.f);
    release(point(to));
    QVERIFY(markers()->getRangeMarkers().first().position.distanceMeterTo(from) < 10.f);
    QCOMPARE(mapWidget()->mouseState, ms::MouseStates(ms::DRAG_NONE));
  }

  void dragUserpoint()
  {
    routeController()->newFlightplan();
    addUserData();
    const Pos from(12.5f, 48.9f), to(12.8f, 49.1f);
    showMap(from, 200.f);
    drag(point(from), point(to));
    atools::sql::SqlQuery query(QStringLiteral("select lonx, laty from userdata"), NavApp::getUserdataManager()->getDatabase());
    query.exec();
    QVERIFY(query.next());
    QVERIFY(Pos(query.valueFloat(0), query.valueFloat(1)).distanceMeterTo(to) < 1000.f);
    query.finish();
    NavApp::getUserdataManager()->undo();
  }

  void measureDistance()
  {
    routeController()->newFlightplan();
    const Pos from(10.2f, 49.5f), to(13.f, 49.f);
    showMap(Pos(11.5f, 49.2f), 250.f);
    dialogAnswer = acceptDialog;
    move(point(from), Qt::NoButton, Qt::ControlModifier);
    press(point(from), Qt::ControlModifier);
    move(point(to), Qt::LeftButton, Qt::ControlModifier);
    release(point(to), Qt::ControlModifier);
    QCOMPARE(markers()->getDistanceMarkers().size(), 1);
    const map::DistanceMarker marker = markers()->getDistanceMarkers().first();
    QVERIFY(marker.from.distanceMeterTo(from) < 10.f); // Attached to VOR
    QVERIFY(marker.text.contains(QStringLiteral("VOA")));
    QVERIFY(marker.to.distanceMeterTo(to) < 1500.f);
    QVERIFY(std::abs(marker.getDistanceMeter() - from.distanceMeterTo(to)) < 1500.f);

    // From menu: line starts where the mouse button is pressed next
    markers()->clear();
    QVERIFY(selectInMenu(QStringLiteral("map"), point(to), QStringLiteral("Start Distance")));
    QCOMPARE(mapWidget()->mouseState, ms::MouseStates(ms::DRAG_DIST_PRE));
    drag(point(from), point(to));
    QCOMPARE(markers()->getDistanceMarkers().size(), 1);
    QVERIFY(markers()->getDistanceMarkers().first().from.distanceMeterTo(from) < 10.f);
    QVERIFY(!ui->actionStartDistanceMarker->isChecked());

    // Escape stops it
    markers()->clear();
    QVERIFY(selectInMenu(QStringLiteral("map"), point(to), QStringLiteral("Start Distance")));
    pressKey(Qt::Key_Escape);
    release(point(to));
    QVERIFY(!ui->actionStartDistanceMarker->isChecked());
    QVERIFY(!markers()->hasDistanceMarkers());
  }

  void clickWithModifier()
  {
    routeController()->newFlightplan();
    addUserData();
    const Pos vor(10.2f, 49.5f), other(11.08f, 49.5f), userpoint(12.5f, 48.9f);
    showMap(Pos(10.9f, 49.3f), 250.f);
    click(point(vor), Qt::ShiftModifier);
    QCOMPARE(markers()->getRangeMarkers().size(), 1);
    QCOMPARE(markers()->getRangeMarkers().first().ranges, QList<double>({130.}));
    markers()->clear();
    dialogAnswer = acceptDialog;
    click(point(other), Qt::ShiftModifier);
    dialogAnswer = nullptr;
    QCOMPARE(markers()->getRangeMarkers().size(), 1);
    QVERIFY(markers()->getRangeMarkers().first().position.distanceMeterTo(other) < 10.f);
    markers()->clear();

    shownDialogTexts.clear();
    click(point(userpoint), Qt::AltModifier);
    QCOMPARE(shownDialogTexts.size(), 1); // Edit
    shownDialogTexts.clear();
    click(point(vor), Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(shownDialogTexts.size(), 1); // Add
  }

  void wheelAndDoubleClick()
  {
    routeController()->newFlightplan();
    const Pos pos(11.79f, 48.35f);
    showMap(pos, 400.f);
    // Go to one of the fixed zoom steps first
    turnWheel(point(pos), 120, Qt::NoModifier);
    const QPoint before = point(pos);
    const double distance = mapWidget()->distance();
    turnWheel(before, 120, Qt::NoModifier);
    QVERIFY(mapWidget()->distance() < distance);
    // Object stays below cursor
    QVERIFY2((point(pos) - before).manhattanLength() < 12, qPrintable(QStringLiteral("%1").arg((point(pos) - before).manhattanLength())));
    turnWheel(before, -120, Qt::NoModifier);
    QVERIFY2(std::abs(mapWidget()->distance() - distance) < distance * 0.05,
             qPrintable(QStringLiteral("%1 %2").arg(mapWidget()->distance()).arg(distance)));

    const int level = NavApp::getMapDetailHandler()->getDetailLevel();
    turnWheel(before, 120, Qt::ControlModifier);
    QCOMPARE(NavApp::getMapDetailHandler()->getDetailLevel(), level + 1);
    turnWheel(before, -120, Qt::ControlModifier);
    QCOMPARE(NavApp::getMapDetailHandler()->getDetailLevel(), level);

    showMap(pos, 400.f);
    sendMouse(QEvent::MouseButtonDblClick, point(pos), Qt::LeftButton, Qt::LeftButton);
    QVERIFY(mapWidget()->distance() < 50.);
    QVERIFY((point(pos) - mapWidget()->rect().center()).manhattanLength() < 100);
    release(mapWidget()->rect().center());
  }

  void clickShowsInformation()
  {
    routeController()->newFlightplan();
    showMap(Pos(10.2f, 49.5f), 50.f);
    ui->textBrowserNavaidInfo->clear();
    click(point(Pos(10.2f, 49.5f)));
    QTRY_VERIFY(ui->textBrowserNavaidInfo->toPlainText().contains(QStringLiteral("VOA")));
  }

  /* Pressing escape without any drag operation must not disable the next click */
  void clickAfterEscape()
  {
    routeController()->newFlightplan();
    showMap(Pos(10.5f, 49.2f), 50.f);
    ui->textBrowserNavaidInfo->clear();
    pressKey(Qt::Key_Escape);
    click(point(Pos(10.5f, 49.2f)));
    QTest::qWait(100);
    KNOWN_BUG("Escape changes state in MapWidget::keyPressEvent() even if nothing is dragged");
    QVERIFY(ui->textBrowserNavaidInfo->toPlainText().contains(QStringLiteral("NDA")));
  }

  // Information ===============================================================================
  void information_data()
  {
    QTest::addColumn<QString>("place");
    QTest::addColumn<QString>("browser"); // Empty if not shown in information window
    QTest::addColumn<QStringList>("both"); // Expected in tooltip and information
    QTest::addColumn<QStringList>("info"); // Only in information
    const QLocale locale;
    const auto number = [&locale](double value, int precision = 0) -> QString {return locale.toString(value, 'f', precision);};
    QTest::newRow("airport") << "map airport" << "textBrowserAirportInfo" << QStringList({"Munich (EDDM)", number(1486) + " ft"})
                             << QStringList({"Longest Runway Length: " + number(10000) + " ft"});
    QTest::newRow("VOR") << "map VOR" << "textBrowserNavaidInfo"
                         << QStringList({"Test Vor (VOA)", number(112.5, 2) + " MHz", "130 NM"}) << QStringList({"Region: ED"});
    QTest::newRow("NDB") << "map NDB" << "textBrowserNavaidInfo"
                         << QStringList({"NDB: Test Ndb (NDA)", number(350., 1) + " kHz", "50 NM"}) << QStringList({"Region: ED"});
    QTest::newRow("waypoint") << "map waypoint" << "textBrowserNavaidInfo" << QStringList({"Waypoint: WAYBB"}) << QStringList({"Y163"});
    QTest::newRow("airway") << "map airway" << "textBrowserNavaidInfo" << QStringList({"Airway: Y163", number(5000)})
                            << QStringList({"WAYAA", "WAYCC"});
    QTest::newRow("ILS") << "map ILS" << "textBrowserNavaidInfo"
                         << QStringList({"IFRA", number(109.5, 2) + " MHz", "EDDF, 09"}) << QStringList({"27 NM"});
    QTest::newRow("holding") << "map holding" << "textBrowserNavaidInfo"
                             << QStringList({"HOLDA", "Turn: Left", "Speed limit: 230 kts",
                                             number(6000) + " to " + number(14000) + " ft"}) << QStringList();
    QTest::newRow("MSA") << "map MSA" << "textBrowserNavaidInfo" << QStringList({"MSA at Airport EDDM", number(5., 1) + " NM"}) << QStringList();
    QTest::newRow("airspace") << "map airspace" << "textBrowserAirspaceInfo"
                              << QStringList({"Test CTR", number(1500) + " ft", number(4500) + " ft", number(118.7, 3)})
                              << QStringList({"Test Tower"});
    QTest::newRow("parking") << "map parking" << "" << QStringList({"Gate 7", "Has Jetway"}) << QStringList();
    QTest::newRow("helipad") << "map helipad" << "" << QStringList({"Helipad 3", "Concrete"}) << QStringList();
    QTest::newRow("userpoint") << "map userpoint" << "textBrowserUserpointInfo"
                               << QStringList({"UPT", "Bookmark", "Test point", "Text of point"}) << QStringList({"250 NM"});
    QTest::newRow("range rings") << "map range rings" << "" << QStringList({"Label", "Radii: 2 and 4 NM"}) << QStringList();
    QTest::newRow("measurement line") << "map measurement line" << "" << QStringList({"Label: Line", number(9.9, 1) + " NM", number(53) + "\u00b0T"}) << QStringList();
    QTest::newRow("hold marker") << "map hold marker" << "" << QStringList({number(7000) + " ft", "200 kts"}) << QStringList();
  }

  void information()
  {
    QFETCH(QString, place);
    QFETCH(QString, browser);
    QFETCH(QStringList, both);
    QFETCH(QStringList, info);
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(place, widget, pos));
    // Click on flight plan or userpoint starts dragging otherwise
    ui->actionMapDragAndDropEditMode->setChecked(false);

    QHelpEvent event(QEvent::ToolTip, pos, mapWidget()->mapToGlobal(pos));
    QApplication::sendEvent(mapWidget(), &event);
    const QString tooltip = plain(QToolTip::text());
    mapWidget()->hideTooltip();
    fprintf(stderr, "TOOLTIP %s: %s\n", qPrintable(place), tooltip.toUtf8().constData());
    QString text;
    QTextBrowser *textBrowser = nullptr;
    if(!browser.isEmpty())
    {
      textBrowser = NavApp::getMainWindow()->findChild<QTextBrowser *>(browser);
      textBrowser->clear();
      click(pos);
      QTest::qWait(50);
      text = plain(textBrowser->toHtml());
      fprintf(stderr, "INFO %s: %s\n", qPrintable(place), text.toUtf8().constData());
    }

    QStringList missing;
    for(const QString& expected : std::as_const(both))
    {
      if(!tooltip.contains(plain(expected)))
        missing.append(QStringLiteral("tooltip: ") + expected);
      if(textBrowser != nullptr && !text.contains(plain(expected)))
        missing.append(QStringLiteral("information: ") + expected);
    }
    for(const QString& expected : std::as_const(info))
    {
      if(!text.contains(plain(expected)))
        missing.append(QStringLiteral("information: ") + expected);
    }
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(" | "))));
    if(textBrowser == nullptr)
      return;

    // Click all links. Object has to be visible after clicking on "Map".
    static const QRegularExpression LINK(QStringLiteral("href=\"(lnm://[^\"]+)\""));
    QStringList links;
    QRegularExpressionMatchIterator it = LINK.globalMatch(textBrowser->toHtml());
    while(it.hasNext())
      links.append(it.next().captured(1).replace(QStringLiteral("&amp;"), QStringLiteral("&")));
    links.removeDuplicates();
    QVERIFY(!links.isEmpty());
    bool shown = false;
    for(const QString& link : std::as_const(links))
    {
      if(link.contains(QStringLiteral("filepath")))
        continue;
      fprintf(stderr, "LINK %s\n", qPrintable(link));
      mapWidget()->centerPosOnMap(Pos(60.f, 0.f));
      NavApp::getMainWindow()->infoController->anchorClicked(QUrl(link));
      QTest::qWait(20);
      shown |= mapWidget()->centerLongitude() < 50.;
      QVERIFY2(shownErrorTexts.isEmpty(), qPrintable(link));
    }
    QVERIFY(shown);
  }

  /* Unit of altitude has to be shown for true and magnetic bearing */
  void msaUnits()
  {
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(QStringLiteral("map MSA"), widget, pos));
    ui->textBrowserNavaidInfo->clear();
    click(pos);
    QTRY_VERIFY(ui->textBrowserNavaidInfo->toPlainText().contains(QStringLiteral("MSA")));
    const QString text = plain(ui->textBrowserNavaidInfo->toHtml());
    KNOWN_BUG("Missing parentheses in HtmlInfoBuilder::airportMsaTextInternal()");
    QVERIFY2(text.contains(QStringLiteral("\u00b0T, ft")), qPrintable(text));
  }

  void holdingTurnOnce()
  {
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(QStringLiteral("map holding"), widget, pos));
    ui->textBrowserNavaidInfo->clear();
    click(pos);
    QTRY_VERIFY(ui->textBrowserNavaidInfo->toPlainText().contains(QStringLiteral("Turn:")));
    KNOWN_BUG("Turn direction is added twice in HtmlInfoBuilder::holdingTextInternal()");
    QCOMPARE(ui->textBrowserNavaidInfo->toPlainText().count(QStringLiteral("Turn:")), 1);
  }

  void logbookInformation()
  {
    addUserData();
    QString widget;
    QPoint pos;
    QVERIFY(preparePlace(QStringLiteral("tableViewLogdata 0"), widget, pos));
    QVERIFY(selectInMenu(widget, pos, QStringLiteral("Show Information")));
    const QString text = plain(ui->textBrowserLogbookInfo->toHtml());
    fprintf(stderr, "INFO logbook: %s\n", text.toUtf8().constData());
    for(const char *expected : {"EDDF to EDDS", "Frankfurt (EDDF)", "Stuttgart (EDDS)", "84 NM", "C172"})
      QVERIFY2(text.contains(QString::fromLatin1(expected)), expected);
  }
};

QObject *createMenuTest()
{
  return new MenuTest;
}

#include "menutest.moc"
