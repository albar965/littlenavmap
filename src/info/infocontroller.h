/*****************************************************************************
* Copyright 2015-2025 Alexander Barthel alex@littlenavmap.org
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

#ifndef LITTLENAVMAP_INFOCONTROLLER_H
#define LITTLENAVMAP_INFOCONTROLLER_H

#include "common/mapflags.h"
#include "common/tabindexes.h"
#include "options/optionchangeflags.h"

#include <QObject>
#include <QSet>

class AircraftProgressConfig;
class AirportQuery;
class HtmlInfoBuilder;
class InfoQuery;
class MapQuery;
class QTextBrowser;
class QTextEdit;
class Queries;

class QPushButton;
namespace map {
struct MapAirport;
struct MapResult;
}
namespace atools {

namespace sql {
class SqlRecord;
}

namespace geo {

class Rect;
class Pos;
}

namespace fs {
namespace sc {
class SimConnectData;
}
}
namespace gui {
class LinkTooltipHandler;
class TabWidgetHandler;
}
namespace util {
class HtmlBuilder;
}
}

/*
 * Takes care of the information and simulator aircraft dock windows and tabs
 */
class InfoController :
  public QObject
{
  Q_OBJECT

public:
  explicit InfoController(QWidget *parent);
  virtual ~InfoController() override;

  InfoController(const InfoController& other) = delete;
  InfoController& operator=(const InfoController& other) = delete;

  /* Populates all tabs in the information dock with the given results. Only one airport is shown
   * but multiple navaids can be shown in the tab.
   *  Raises all related windows and tabs and scrolls to top. */
  void showInformation(map::MapResult result);

  /* Update the currently shown airport information if weather data or connection status has changed.
   * Does not raise windows and does not scroll to top. */
  void updateAirport();
  void updateAirportWeather();

  /* Updates aircraft progress only. */
  void updateProgress();

  /* Update all and do not raise or scroll windows */
  void updateAllInformation();

  /* Update all forced in case userpoints or logbook entries have been changed */
  void updateAllInformationDataChanged();

  /* Update all and do not raise or scroll windows */
  void onlineClientAndAtcUpdated();

  /* Updates all online related information and does not raise windows */
  void onlineNetworkChanged();

  /* Route has changed */
  void routeChanged(bool, bool = false);

  /* Save ids of the objects shown in the tabs to content can be restored on startup */
  void saveState() const;
  void restoreState();

  /* Reload panel information which might also trigger weather reading or downloads */
  void restoreInformation();

  /* Clear all panels and result set */
  void preDatabaseLoad();
  void postDatabaseLoad();

  void styleChanged();
  void tracksChanged();

  /* Update aircraft and aircraft progress tab */
  void simDataChanged(const atools::fs::sc::SimConnectData& data);
  void connectedToSimulator();
  void disconnectedFromSimulator();

  /* Program options have changed */
  void optionsChanged(const optc::OptionChangeFlags& changeFlags);
  void fontChanged(const QFont& font);

  /* Get airport information as HTML in the string list. Order is main, runway, com, procedure and weather.
   * List is empty if airport does not exist. Uses own white background color for tables. */
  QStringList getAirportTextFullWeb(const QString& ident) const;

  void setCurrentInfoTabIndex(ic::TabInfoId tabId);
  ic::TabInfoId getCurrentInfoTabIndex() const;

  void setCurrentAirportInfoTabIndex(ic::TabAirportInfoId tabId);
  ic::TabAirportInfoId getCurrentAirportInfoTabIndex() const;

  void setCurrentAircraftTabIndex(ic::TabAircraftId tabId);
  ic::TabAircraftId getCurrentAircraftTabIndex() const;

  /* Reset all tab bars */
  void resetTabLayout();

  /* Get enabled fields in user aircraft progress tab */
  const QBitArray& getEnabledProgressBits() const;

  /* Always enables coordinate display or other required fields. */
  const QBitArray& getEnabledProgressBitsWeb() const;

signals:
  /* Emitted when the user clicks on the "Map" link in the text browsers */
  void showPos(const atools::geo::Pos& pos, float zoom, bool doubleClick);
  void showRect(const atools::geo::Rect& rect, bool doubleClick);
  void showProcedures(const map::MapAirport& airport, bool departureFilter, bool arrivalFilter);
  void showInSearch(map::MapTypes type, const atools::sql::SqlRecord& record, bool select);

  /* Enable or disable actions */
  void updateHighlightActionStates();

private:
  /* Do not update aircraft progress more than every 0.5 seconds */
  static Q_DECL_CONSTEXPR int MIN_SIM_UPDATE_TIME_MS = 500;

  /* Bearing update in information window time limit */
  static Q_DECL_CONSTEXPR int MIN_SIM_UPDATE_BEARING_TIME_MS = 1000;

  void updateAirportInternal(bool newAirport, bool bearingChange, bool scrollToTop, bool forceWeatherUpdate);
  bool updateNavaidInternal(const map::MapResult& result, bool bearingChanged, bool scrollToTop, bool forceUpdate);
  bool updateUserpointInternal(const map::MapResult& result, bool bearingChanged, bool scrollToTop, bool forceUpdate);
  bool updateLogEntryInternal(const map::MapResult& result, bool bearingChanged, bool scrollToTop, bool forceUpdate);

  /* Update font size in text browsers if options have changed */
  void updateTextBrowserFontSizes();

  /* User clicked on "Map" link in text browsers */
  void anchorClicked(const QUrl& url);
  void clearInfoTextBrowsers();
  void showInformationInternal(map::MapResult result, bool showWindows, bool scrollToTop, bool forceUpdate);
  void updateAiAirports(const atools::fs::sc::SimConnectData& data);
  void updateUserAircraftText();
  void updateAircraftProgressText();
  void updateAiAircraftText();
  void updateAircraftInfo();

  /* QTabWidget::currentChanged - update content when visible */
  void currentAircraftTabChanged(int id);
  void currentInfoTabChanged(int id);
  void currentAirportInfoTabChanged(int id);

  /* QDockWidget::visibilityChanged - update when shown */
  void visibilityChangedAircraft(bool visible);
  void visibilityChangedInfo(bool visible);

  /* Push button in progress clicked */
  void progressConfigurationClicked();

  void showProgressContextMenu(const QPoint& point);

  /* MSFS, X-Plane, etc. */
  QString getConnectionTypeText();

  /* Blue help button in information dock clicked */
  void helpInfoClicked();

  /* Blue help button in progress dock clicked */
  void helpAircraftClicked();

  /* Update a text edit and clears selection after clicking a link */
  void updateTextEdit(QTextEdit *textEdit, const QString& text, const QString& textPlaceholder, bool scrollToTop, bool keepSelection);
  void updateTextEditPlaceholder(QTextEdit *textEdit, const QString& text);
  void clearTextEdit(QTextEdit *textEdit, const QString& textPlaceholder);

  /* Text edits are stored here after anchors were clicked. Needed to clear unwanted selections after clicking a link. */
  QSet<QTextEdit *> anchorsClicked;

  QString waitingForUpdateText, notConnectedText, noAirportText, noNavaidText, noAirspaceText, noUserpointText, noLogbookText;

  bool databaseLoadStatus = false;
  atools::fs::sc::SimConnectData *lastSimData;
  qint64 lastSimUpdate = 0;
  qint64 lastSimBearingUpdate = 0;

  /* Airport and navaids that are currently shown in the tabs */
  map::MapResult *currentSearchResult, *savedSearchResult;

  QWidget *parentWidget = nullptr;
  HtmlInfoBuilder *infoBuilder = nullptr;
  Queries *queries;

  QPushButton *pushButtonConfig = nullptr;

  AircraftProgressConfig *aircraftProgressConfig;

  atools::gui::TabWidgetHandler *tabHandlerInfo = nullptr, *tabHandlerAirportInfo = nullptr, *tabHandlerAircraft = nullptr;

  /* Provide tooltips for links */
  atools::gui::LinkTooltipHandler *linkTooltipHandler = nullptr;
};

#endif // LITTLENAVMAP_INFOCONTROLLER_H
