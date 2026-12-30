/*****************************************************************************
* Tests windows and functions which are not covered by the other tests: printing, elevation profile, touch navigation,
* aircraft performance files, random flights, flight plan table, multiexport, edit dialogs, GPX, map markers, messages,
* route description errors, symbols and airport diagram.
*
* Uses the scenery library which is created by run_guitest.py for the scenario "windows". Files are written only into
* a temporary folder and nothing is printed. The mouse cursor is not moved.
*****************************************************************************/

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "app/navapp.h"
#include "common/constants.h"
#include "common/dirtool.h"
#include "common/mapcolors.h"
#include "common/mapmarkers.h"
#include "common/mapmarkertypes.h"
#include "common/mapresult.h"
#include "common/symbolpainter.h"
#include "common/unit.h"
#include "db/databasemanager.h"
#include "fs/gpx/gpxio.h"
#include "fs/perf/aircraftperf.h"
#include "fs/pln/flightplan.h"
#include "fs/userdata/logdatamanager.h"
#include "fs/userdata/userdatamanager.h"
#include "fs/weather/metarindex.h"
#include "fs/weather/metarparser.h"
#include "fs/weather/noaaweatherdownloader.h"
#include "geo/calculations.h"
#include "gui/choicedialog.h"
#include "gui/mainwindow.h"
#include "gui/messagesettings.h"
#include "gui/textdialog.h"
#include "logbook/logdatacontroller.h"
#include "logbook/logdatadialog.h"
#include "logbook/logstatisticsdialog.h"
#include "mapgui/mapwidget.h"
#include "options/optiondata.h"
#include "options/optionsdialog.h"
#include "perf/aircraftperfcontroller.h"
#include "perf/perfmergedialog.h"
#include "print/printdialog.h"
#include "print/printsupport.h"
#include "profile/profileoptions.h"
#include "profile/profilescrollarea.h"
#include "profile/profilewidget.h"
#include "query/airportquery.h"
#include "query/querymanager.h"
#include "route/routecontroller.h"
#include "routeexport/routeexport.h"
#include "routeexport/routeexportformat.h"
#include "routeexport/routemultiexportdialog.h"
#include "routestring/routestringreader.h"
#include "search/airportsearch.h"
#include "search/logdatasearch.h"
#include "search/randomdestinationairportpickingbycriteria.h"
#include "search/searchcontroller.h"
#include "search/userdatasearch.h"
#include "settings/settings.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"
#include "sql/sqltransaction.h"
#include "ui_logdatadialog.h"
#include "ui_logstatisticsdialog.h"
#include "ui_mainwindow.h"
#include "ui_perfmergedialog.h"
#include "ui_printdialog.h"
#include "ui_routemultiexportdialog.h"
#include "ui_userdatadialog.h"
#include "userdata/userdatacontroller.h"
#include "userdata/userdatadialog.h"
#include "util/htmlbuilder.h"
#include "weather/weatherreporter.h"
#include "zip/gzip.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>
#include <QPrinter>
#include <qpa/qwindowsysteminterface.h>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::fs::perf::AircraftPerf;
using atools::geo::LineString;
using atools::geo::Pos;
using atools::settings::Settings;
using atools::sql::SqlQuery;
using atools::sql::SqlRecord;
using atools::sql::SqlTransaction;

namespace {

/* Installs a function answering dialogs as long as the object exists */
struct Answer
{
  explicit Answer(const std::function<bool(QDialog *)>& function)
  {
    dialogAnswer = function;
  }

  ~Answer()
  {
    dialogAnswer = nullptr;
  }

};

MainWindow *mainWindow()
{
  return NavApp::getMainWindow();
}

RouteController *routeController()
{
  return NavApp::getRouteController();
}

const Route& route()
{
  return routeController()->getRouteConst();
}

MapWidget *mapWidget()
{
  return NavApp::getMapWidgetGui();
}

/* Idents of all waypoints. Alternates in parentheses. */
QString routeText()
{
  QStringList result;
  for(int i = 0; i < route().size(); i++)
    result.append(route().value(i).isAlternate() ? QStringLiteral("(%1)").arg(route().value(i).getIdent()) : route().value(i).getIdent());
  return result.join(QLatin1Char(' '));
}

bool loadRoute(const QString& text)
{
  routeController()->loadFlightplanRouteStrCmdOrDataExchange(text);
  return routeText() == text;
}

/* Removes all formatting */
QString plain(const QString& html)
{
  QTextDocument document;
  document.setHtml(html);
  return document.toPlainText().replace(QChar::Nbsp, QLatin1Char(' ')).simplified();
}

bool clickButton(QDialog *dialog, QDialogButtonBox::StandardButton type)
{
  if(QMessageBox *box = qobject_cast<QMessageBox *>(dialog))
  {
    if(box->button(static_cast<QMessageBox::StandardButton>(type)) == nullptr)
      return false;
    box->button(static_cast<QMessageBox::StandardButton>(type))->click();
    return true;
  }
  const QList<QDialogButtonBox *> boxes = dialog->findChildren<QDialogButtonBox *>();
  for(const QDialogButtonBox *buttons : boxes)
  {
    if(buttons->button(type) != nullptr)
    {
      buttons->button(type)->click();
      return true;
    }
  }
  return false;
}

/* Selects file or folder. Returns false if not a file dialog. */
bool selectFile(QDialog *dialog, const QString& path)
{
  QFileDialog *files = qobject_cast<QFileDialog *>(dialog);
  if(files == nullptr)
    return false;
  const QFileInfo info(path);
  files->setDirectory(info.isDir() ? info.absoluteFilePath() : info.absolutePath());
  files->findChild<QLineEdit *>()->setText(info.isDir() ? QString() : info.absoluteFilePath());
  files->QDialog::accept();
  return true;
}

QByteArray readFile(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeFile(const QString& path, const QByteArray& content)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

bool isNear(double value, double expected, double tolerance)
{
  if(std::abs(value - expected) <= tolerance)
    return true;
  fprintf(stderr, "GUITEST value %f is not near to %f\n", value, expected);
  return false;
}

/* Not empty and not filled by a single color */
bool hasDrawing(const QImage& image)
{
  for(int y = 0; y < image.height(); y++)
  {
    for(int x = 0; x < image.width(); x++)
    {
      if(image.pixel(x, y) != image.pixel(0, 0))
        return true;
    }
  }
  return false;
}

SqlRecord recordById(atools::sql::DataManagerBase *manager, int id)
{
  return manager->getRecord(id);
}

int insertRecord(atools::sql::DataManagerBase *manager, const std::function<void(SqlRecord&)>& change)
{
  SqlRecord record = manager->getEmptyRecord();
  // Always set by the program and needed for undo
  if(record.contains("last_edit_timestamp"))
    record.setValue("last_edit_timestamp", QDateTime(QDate(2026, 1, 1), QTime(10, 0)));
  change(record);
  {
    SqlTransaction transaction(manager->getDatabase());
    manager->insertOneRecord(record);
    transaction.commit();
  }
  SqlQuery query(QStringLiteral("select max(%1) from %2").arg(manager->idColumnName, manager->tableName), manager->getDatabase());
  query.exec();
  query.next();
  const int id = query.valueInt(0);
  query.finish();
  return id;
}

/* All columns having different values */
QStringList changedColumns(const SqlRecord& before, const SqlRecord& after)
{
  QStringList result;
  const QStringList names = before.fieldNames();
  for(const QString& name : names)
  {
    if(before.isNull(name) != after.isNull(name) || before.valueStr(name) != after.valueStr(name))
      result.append(name);
  }
  result.sort();
  return result;
}

} // namespace

/* Program crashes in some tests as long as the bugs are not fixed. Set GUITEST_CRASHING=1 to run these. */
bool testCrashing()
{
  return qEnvironmentVariableIntValue("GUITEST_CRASHING") == 1;
}

/* Program bug which cannot be tested since it stops all: AirportSearch::dataRandomAirportsReceived() deletes the progress dialog. This
 * crashes now and then if called by the event loop inside of QProgressDialog::setValue(). This loop is only used for modal dialogs. */
class ProgressNotModal :
  public QObject
{
public:
  ProgressNotModal()
  {
    if(!testCrashing())
      qApp->installEventFilter(this);
  }

  virtual bool eventFilter(QObject *object, QEvent *event) override
  {
    if(event->type() == QEvent::Show)
    {
      if(QProgressDialog *progress = qobject_cast<QProgressDialog *>(object))
        progress->setWindowModality(Qt::NonModal);
    }
    return false;
  }
};

// ==============================================================================================
class WindowTest :
  public QObject
{
  Q_OBJECT

private:
  Ui::MainWindow *ui = nullptr;
  QTemporaryDir dir;
  QTimer menuTimer;
  QStringList menuTexts; // Items of last opened menu
  QString selectText; // Item to select in next menu. Closes menu if empty.
  QString clipboard;

  /* Called while menu is open */
  void answerMenu()
  {
    QMenu *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    if(menu == nullptr)
      return;
    menuTexts.clear();
    QAction *found = nullptr;
    const QList<QAction *> actions = menu->actions();
    for(QAction *action : actions)
    {
      if(action->isSeparator() || !action->isVisible())
        continue;
      const QString text = action->text().remove(QLatin1Char('&'));
      menuTexts.append(text);
      if(!selectText.isEmpty() && action->isEnabled() && text.contains(selectText))
        found = action;
    }
    if(found == nullptr)
      menu->close();
    else
    {
      menu->setActiveAction(found);
      QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
      QApplication::sendEvent(menu, &press);
    }
  }

  static void setUnits(opts::UnitDist dist, opts::UnitAlt alt, opts::UnitFuelAndWeight fuel)
  {
    OptionData& options = OptionData::instanceInternal();
    options.unitDist = dist;
    options.unitAlt = alt;
    options.unitFuelWeight = fuel;
    Unit::optionsChanged(optc::OPTION_CHANGE_ALL);
  }

  // Map ------------------------------------------------------------------------------
  static void sendMouse(QWidget *widget, QEvent::Type type, const QPoint& point, Qt::MouseButton button, Qt::MouseButtons buttons)
  {
    QMouseEvent event(type, QPointF(point), QPointF(widget->mapToGlobal(point)), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(widget, &event);
  }

  static void move(QWidget *widget, const QPoint& point, Qt::MouseButtons buttons = Qt::NoButton)
  {
    // Map ignores movements if window is in background
    if(!widget->isActiveWindow())
      QWindowSystemInterface::handleFocusWindowChanged<QWindowSystemInterface::SynchronousDelivery>(mainWindow()->windowHandle());
    sendMouse(widget, QEvent::MouseMove, point, Qt::NoButton, buttons);
  }

  static void drag(QWidget *widget, const QPoint& from, const QPoint& to)
  {
    move(widget, from);
    sendMouse(widget, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    move(widget, (from + to) / 2, Qt::LeftButton);
    move(widget, to, Qt::LeftButton);
    sendMouse(widget, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
  }

  static void showMap(const Pos& pos, float distanceKm)
  {
    MapWidget *map = mapWidget();
    map->centerPosOnMap(pos);
    map->setDistanceToMap(distanceKm, false);
    // Objects are loaded and added to the index while drawing
    for(int i = 0; i < 2; i++)
    {
      QCoreApplication::processEvents();
      map->repaint();
    }
  }

  // Print ------------------------------------------------------------------------------
  Ui::PrintDialog *printUi() const
  {
    return mainWindow()->printSupport->printDialog->ui;
  }

  /* Selects options in print dialog and returns text of document */
  QString documentText(const QStringList& options)
  {
    const QList<QCheckBox *> boxes = mainWindow()->printSupport->printDialog->findChildren<QCheckBox *>();
    int numSelected = 0;
    for(QCheckBox *box : boxes)
    {
      const QString name = box->objectName().remove(QStringLiteral("checkBoxPrint"));
      box->setChecked(options.contains(name));
      numSelected += options.contains(name);
    }
    if(numSelected != options.size())
      return QStringLiteral("wrong option");
    // Same as done before opening the dialog
    mainWindow()->printSupport->printDialog->setRouteTableColumns(routeController()->getAllRouteColumns());
    printUi()->tableWidgetPrintFlightplanCols->selectAll();
    PrintSupport *print = mainWindow()->printSupport;
    print->printDialog->saveState(); // Done by all buttons. Takes over the selected columns.
    print->createFlightplanDocuments();
    return print->printDocument->toPlainText().replace(QChar::Nbsp, QLatin1Char(' '));
  }

  /* PDF file instead of a printer */
  QString setPdfPrinter(const QString& name)
  {
    PrintSupport *print = mainWindow()->printSupport;
    print->deletePrinter();
    print->printer = new QPrinter(QPrinter::ScreenResolution);
    print->printer->setOutputFormat(QPrinter::PdfFormat);
    const QString path = dir.filePath(name);
    print->printer->setOutputFileName(path);
    return path;
  }

  // Aircraft performance ------------------------------------------------------------------------------
  static AircraftPerfController *perfController()
  {
    return NavApp::getAircraftPerfController();
  }

  static AircraftPerf createPerf(const QString& name, float factor)
  {
    AircraftPerf perf;
    perf.resetToDefault(QStringLiteral("MSFS"));
    perf.setName(name);
    perf.setAircraftType(QStringLiteral("C172"));
    perf.setJetFuel(false);
    perf.setFuelAsVolume(false);
    perf.setUsableFuel(1000.f * factor);
    perf.setTaxiFuel(10.f * factor);
    perf.setReserveFuel(100.f * factor);
    perf.setExtraFuel(50.f * factor);
    perf.setContingencyFuel(5.f * factor);
    perf.setClimbSpeed(80.f * factor);
    perf.setClimbVertSpeed(500.f * factor);
    perf.setClimbFuelFlow(90.f * factor);
    perf.setCruiseSpeed(110.f * factor);
    perf.setCruiseFuelFlow(60.f * factor);
    perf.setDescentSpeed(100.f * factor);
    perf.setDescentVertSpeed(400.f * factor);
    perf.setDescentFuelFlow(30.f * factor);
    perf.setAlternateSpeed(105.f * factor);
    perf.setAlternateFuelFlow(55.f * factor);
    return perf;
  }

  static void usePerf(const AircraftPerf& perf)
  {
    *perfController()->perf = perf;
    perfController()->changed = false;
    perfController()->currentFilename.clear();
  }

  /* Merges file into current performance. Button is "Copy", "Merge" or "Ignore". */
  static void mergeFile(const QString& file, const QString& button)
  {
    Answer answer([&](QDialog *dialog) -> bool {
      if(selectFile(dialog, file))
        return true;
      if(qobject_cast<PerfMergeDialog *>(dialog) == nullptr)
        return false;
      dialog->findChild<QPushButton *>(QStringLiteral("pushButton") + button)->click();
      return clickButton(dialog, QDialogButtonBox::Ok);
    });
    perfController()->loadAndMerge();
  }

  // Route string ------------------------------------------------------------------------------
  static QStringList routeMessages(const QString& text, rs::RouteStringOption options, bool *ok = nullptr,
                                   atools::fs::pln::Flightplan *plan = nullptr)
  {
    RouteStringReader reader(routeController()->getFlightplanEntryBuilder());
    atools::fs::pln::Flightplan flightplan;
    const bool result = reader.createRouteFromString(text, options, plan != nullptr ? plan : &flightplan);
    if(ok != nullptr)
      *ok = result;
    QStringList messages;
    const QStringList all = reader.getAllMessages();
    for(const QString& message : all)
    {
      if(!message.isEmpty())
        messages.append(plain(message));
    }
    return messages;
  }

private slots:
  void initTestCase()
  {
    ui = NavApp::getMainUi();
    QVERIFY(dir.isValid());
    clipboard = QGuiApplication::clipboard()->text();
    connect(&menuTimer, &QTimer::timeout, this, &WindowTest::answerMenu);
    menuTimer.start(10);
    // Never download weather
    OptionData::instanceInternal().flagsWeather = optsw::WEATHER_INFO_FS;
    ui->actionMapProjectionMercator->trigger();
    for(QAction *action : {ui->actionMapShowVor, ui->actionMapShowNdb, ui->actionMapShowWp, ui->actionMapShowAirports, ui->actionMapShowRoute})
    {
      if(!action->isChecked())
        action->trigger();
    }
  }

  void init()
  {
    dialogAnswer = nullptr;
    selectText.clear();
    menuTexts.clear();
    shownDialogTexts.clear();
    shownErrorTexts.clear();
    NavApp::getMapMarkers()->clear();
    setUnits(opts::DIST_NM, opts::ALT_FT, opts::FUEL_WEIGHT_GAL_LBS);
  }

  void cleanup()
  {
    dialogAnswer = nullptr;
    QTRY_VERIFY(!isDialogOpen());
    QVERIFY(QApplication::activePopupWidget() == nullptr);
    // Cursor has to be restored by the program
    QVERIFY(QGuiApplication::overrideCursor() == nullptr);
  }

  void cleanupTestCase()
  {
    menuTimer.stop();
    QGuiApplication::clipboard()->setText(clipboard);
  }

  // Print ===============================================================================
  void printOptions_data()
  {
    QTest::addColumn<QStringList>("options");
    QTest::addColumn<QStringList>("texts");
    QTest::newRow("nothing") << QStringList() << QStringList();
    QTest::newRow("header") << QStringList("Header") << QStringList("Flight Plan File:");
    QTest::newRow("flight plan") << QStringList("Flightplan") << QStringList("WAYBB");
    QTest::newRow("fuel") << QStringList("Fuel") << QStringList("Aircraft Performance");
    QTest::newRow("departure") << QStringList("DepartureOverview") << QStringList("Departure Airport");
    QTest::newRow("departure runways") << QStringList({"DepartureRunways", "DepartureDetailRunways", "DepartureSoftRunways"})
                                       << QStringList({"Departure Airport Runways", "09"});
    QTest::newRow("departure COM") << QStringList("DepartureCom") << QStringList("Departure Airport COM Frequencies");
    QTest::newRow("departure procedures") << QStringList("DepartureAppr") << QStringList({"Departure Airport Procedures", "SIDAA"});
    QTest::newRow("departure weather") << QStringList("DepartureWeather") << QStringList("Departure Airport Weather");
    QTest::newRow("destination") << QStringList("DestinationOverview") << QStringList("Destination Airport");
    QTest::newRow("destination runways") << QStringList("DestinationRunways") << QStringList("Destination Airport Runways");
    QTest::newRow("destination COM") << QStringList("DestinationCom") << QStringList("Destination Airport COM Frequencies");
    QTest::newRow("destination procedures") << QStringList("DestinationAppr") << QStringList("Destination Airport Procedures");
    QTest::newRow("destination weather") << QStringList("DestinationWeather") << QStringList("Destination Airport Weather");
  }

  /* Each option adds its own chapter and no other one */
  void printOptions()
  {
    QFETCH(QStringList, options);
    QFETCH(QStringList, texts);
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA WAYBB EDDM")));
    static const QStringList CHAPTERS({"Flight Plan File:", "WAYBB", "Departure Airport Runways", "Departure Airport COM Frequencies",
                                       "Departure Airport Procedures", "Departure Airport Weather", "Destination Airport Runways",
                                       "Destination Airport COM Frequencies", "Destination Airport Procedures", "Destination Airport Weather"});
    const QString text = documentText(options);
    QVERIFY2(text.contains(QStringLiteral("Version")), qPrintable(text)); // Footer
    for(const QString& str : std::as_const(texts))
      QVERIFY2(text.contains(str), qPrintable(str + QStringLiteral(" not in ") + text));
    for(const QString& chapter : CHAPTERS)
      QVERIFY2(text.contains(chapter) == texts.contains(chapter), qPrintable(chapter + QStringLiteral(" in ") + text));
    mainWindow()->printSupport->deleteFlightplanDocuments();
  }

  /* Weather chapter does not depend on the overview */
  void printWeather()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA WAYBB EDDM")));
    const auto weather = [](const QString& text) {
                           return text.mid(text.indexOf(QStringLiteral("Departure Airport Weather"))).section(QStringLiteral("Little Navmap"), 0, 0).
                                  simplified();
                         };
    // Downloaded weather. Nothing is loaded if list is not empty.
    const QDateTime time = QDateTime::currentDateTimeUtc();
    QString metars = time.toString(QStringLiteral("yyyy/MM/dd hh:mm")) + QStringLiteral("\nEDDF ") +
                     time.toString(QStringLiteral("ddhhmm")) + QStringLiteral("Z 24010KT 9999 FEW030 10/05 Q1015\n");
    QTextStream stream(&metars);
    atools::fs::weather::MetarIndex *index = NavApp::getWeatherReporter()->noaaWeather->metarIndex;
    QCOMPARE(index->read(stream, QString(), false), 1);
    auto& flags = OptionData::instanceInternal().flagsWeather;
    const auto backup = flags;
    flags.setFlag(optsw::WEATHER_INFO_NOAA, true);
    const QString with = weather(documentText({"DepartureOverview", "DepartureWeather"}));
    const QString without = weather(documentText({"DepartureWeather"}));
    flags = backup;
    index->clear();
    QVERIFY2(with.contains(QStringLiteral("240")), qPrintable(with));
    KNOWN_BUG("Weather is only loaded for the overview in PrintSupport::addAirport()");
    QCOMPARE(without, with);
    mainWindow()->printSupport->deleteFlightplanDocuments();
  }

  void printColumns()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA EDDM")));
    PrintDialog *print = mainWindow()->printSupport->printDialog;
    const QStringList columns = routeController()->getAllRouteColumns();
    print->setRouteTableColumns(columns);
    QTableWidget *table = printUi()->tableWidgetPrintFlightplanCols;
    QCOMPARE(table->rowCount(), columns.size());
    table->clearSelection();
    table->setSelectionMode(QAbstractItemView::MultiSelection);
    table->selectRow(0);
    table->selectRow(2);
    print->saveState();
    QCOMPARE(print->getSelectedRouteTableColumns().count(true), 2);

    QTextDocument document;
    QTextCursor cursor(&document);
    routeController()->flightplanTableAsTextTable(cursor, print->getSelectedRouteTableColumns(), 10.f);
    QCOMPARE(document.rootFrame()->childFrames().size(), 1);
    const QTextTable *textTable = qobject_cast<QTextTable *>(document.rootFrame()->childFrames().constFirst());
    QVERIFY(textTable != nullptr);
    QCOMPARE(textTable->rows(), 4); // Header and three waypoints
    QCOMPARE(textTable->columns(), 2);
    QStringList first;
    for(int row = 0; row < textTable->rows(); row++)
      first.append(textTable->cellAt(row, 0).firstCursorPosition().block().text());
    QCOMPARE(first, QStringList({"Ident", "EDDF", "WAYAA", "EDDM"}));
    table->selectAll();
  }

  /* Print button and preview are available if no column is selected */
  void printTableWithoutColumns()
  {
    if(!testCrashing())
      QSKIP("Program crashes in RouteController::flightplanTableAsTextTable()");
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA EDDM")));
    PrintDialog *print = mainWindow()->printSupport->printDialog;
    print->setRouteTableColumns(routeController()->getAllRouteColumns());
    QTableWidget *table = printUi()->tableWidgetPrintFlightplanCols;
    table->clearSelection();
    print->saveState();
    QCOMPARE(print->getSelectedRouteTableColumns().count(true), 0);
    QTextDocument document;
    QTextCursor cursor(&document);
    routeController()->flightplanTableAsTextTable(cursor, print->getSelectedRouteTableColumns(), 10.f);
    QVERIFY(document.isEmpty());
    table->selectAll();
    print->saveState();
  }

  void printTextSize()
  {
    PrintSupport *print = mainWindow()->printSupport;
    QTextDocument *document = new QTextDocument;
    print->deleteFlightplanDocuments();
    print->printDocument = document;
    QFont font;
    font.setPointSizeF(10.);
    print->printDocumentFont = font;
    print->setPrintTextSize(150);
    QCOMPARE(document->defaultFont().pointSizeF(), 15.);
    font.setPixelSize(20);
    print->printDocumentFont = font;
    print->setPrintTextSize(150);
    KNOWN_BUG("Percent is rounded to 1 in PrintSupport::setPrintTextSize()");
    QCOMPARE(document->defaultFont().pixelSize(), 30);
    print->deleteFlightplanDocuments();
  }

  void printFiles()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA WAYBB EDDM")));
    PrintSupport *print = mainWindow()->printSupport;
    const auto numPages = [](const QString& file) {
                            const QByteArray content = readFile(file);
                            return content.startsWith("%PDF") ? content.count("/Type /Page\n") + content.count("/Type /Page ") : -1;
                          };
    // Flight plan having all chapters in one or more pages
    const QStringList options({"Header", "Flightplan", "DepartureOverview", "DestinationOverview", "DepartureRunways"});
    documentText(options);
    QString file = setPdfPrinter(QStringLiteral("flightplan.pdf"));
    print->paintRequestedFlightplan(nullptr);
    print->deleteFlightplanDocuments();
    print->deletePrinter();
    const int pages = numPages(file);
    QVERIFY2(pages >= 1, qPrintable(QString::number(pages)));

    documentText(options + QStringList("NewPage"));
    file = setPdfPrinter(QStringLiteral("flightplan_pages.pdf"));
    print->paintRequestedFlightplan(nullptr);
    print->deleteFlightplanDocuments();
    print->deletePrinter();
    QVERIFY2(numPages(file) >= options.size(), qPrintable(QString::number(numPages(file))));

    // Map fills one page
    showMap(Pos(10.f, 49.5f), 300.f);
    file = setPdfPrinter(QStringLiteral("map.pdf"));
    print->paintRequestedMap(nullptr);
    print->deletePrinter();
    QCOMPARE(numPages(file), 1);
    QVERIFY(readFile(file).size() > 10000);
    QVERIFY(!mapWidget()->isPrinting());
  }

  // Flight plan table ===============================================================================
  void tableAsCsv()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA EDDM")));
    const QString remark = QStringLiteral("One; \"two\"\nthree, four");
    route().getFlightplanConst();
    routeController()->route.getFlightplan()[1].setComment(remark);
    const QString csv = routeController()->getFlightplanTableAsCsv();
    routeController()->route.getFlightplan()[1].setComment(QString());

    // Simple parser
    QList<QStringList> rows({QStringList(QString())});
    bool quoted = false;
    const QChar separator = csv.contains(QLatin1Char(';')) && csv.section(QLatin1Char('\n'), 0, 0).count(QLatin1Char(';')) > 5 ?
                            QLatin1Char(';') : QLatin1Char(',');
    for(int i = 0; i < csv.size(); i++)
    {
      const QChar c = csv.at(i);
      if(c == QLatin1Char('"'))
      {
        if(quoted && i + 1 < csv.size() && csv.at(i + 1) == QLatin1Char('"'))
          rows.last().last().append(csv.at(++i));
        else
          quoted = !quoted;
      }
      else if(!quoted && c == separator)
        rows.last().append(QString());
      else if(!quoted && c == QLatin1Char('\n'))
        rows.append(QStringList(QString()));
      else
        rows.last().last().append(c);
    }
    if(rows.constLast().size() == 1)
      rows.removeLast();
    QCOMPARE(rows.size(), 4);
    for(const QStringList& row : std::as_const(rows))
      QCOMPARE(row.size(), ui->tableViewRoute->model()->columnCount());
    QCOMPARE(rows.at(1).constFirst(), QStringLiteral("EDDF"));
    QCOMPARE(rows.at(2).constFirst(), QStringLiteral("WAYAA"));
    QVERIFY(rows.at(2).contains(remark));
    QVERIFY2(rows.at(2).contains(QLocale().toString(9., 'f', 8)), qPrintable(rows.at(2).join(QStringLiteral(" | "))));
  }

  void tableAsHtml()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA EDDM")));
    const QString html = routeController()->getFlightplanTableAsHtml(20.f, false);
    QTextDocument document;
    document.setHtml(html);
    const QTextTable *table = nullptr;
    const QList<QTextFrame *> frames = document.rootFrame()->childFrames();
    for(const QTextFrame *frame : frames)
    {
      if(qobject_cast<const QTextTable *>(frame) != nullptr)
        table = qobject_cast<const QTextTable *>(frame);
    }
    QVERIFY(table != nullptr);
    QCOMPARE(table->rows(), 4);
    // First column has the icon
    QStringList idents;
    for(int row = 0; row < 4; row++)
      idents.append(table->cellAt(row, 1).firstCursorPosition().block().text());
    QCOMPARE(idents, QStringList({"Ident", "EDDF", "WAYAA", "EDDM"}));
    QCOMPARE(html.count(QStringLiteral("<th")), html.count(QStringLiteral("<td")) / 3);
    QVERIFY(routeController()->getFlightplanTableAsHtmlDoc(20.f).contains(QStringLiteral("</html>")));
  }

  void insertFlightplan_data()
  {
    QTest::addColumn<int>("before");
    QTest::addColumn<QString>("expected");
    QTest::addColumn<QString>("undoText");
    QTest::newRow("before departure") << 0 << "EDDN WAYCC EDDS EDDF WAYAA EDDM" << "Insert";
    QTest::newRow("before waypoint") << 1 << "EDDF EDDN WAYCC EDDS WAYAA EDDM" << "Insert";
    QTest::newRow("before destination") << 2 << "EDDF WAYAA EDDN WAYCC EDDS EDDM" << "Insert";
    QTest::newRow("append") << 3 << "EDDF WAYAA EDDM EDDN WAYCC EDDS" << "Append";
  }

  void insertFlightplan()
  {
    QFETCH(int, before);
    QFETCH(QString, expected);
    QFETCH(QString, undoText);
    const QString file = dir.filePath(QStringLiteral("insert.lnmpln"));
    QVERIFY(loadRoute(QStringLiteral("EDDN WAYCC EDDS")));
    QVERIFY(routeController()->saveFlightplanLnmAs(file));
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA EDDM")));
    QVERIFY(routeController()->insertFlightplan(file, before));
    QCOMPARE(routeText(), expected);
    QCOMPARE(route().getFlightplanConst().getDepartureIdent(), expected.section(QLatin1Char(' '), 0, 0));
    QCOMPARE(route().getFlightplanConst().getDestinationIdent(), expected.section(QLatin1Char(' '), -1));

    // New legs are selected
    QSet<int> selected;
    const QModelIndexList indexes = ui->tableViewRoute->selectionModel()->selectedRows();
    for(const QModelIndex& index : indexes)
      selected.insert(index.row());
    QCOMPARE(selected, QSet<int>({before, before + 1, before + 2}));

    const QString text = routeController()->undoStack->undoText();
    routeController()->undoStack->undo();
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYAA EDDM"));
    // Text before destination is right by chance
    if(before != 2)
      KNOWN_BUG("Texts \"Insert\" and \"Append\" are swapped in RouteController::insertFlightplan()");
    QVERIFY2(text.contains(undoText), qPrintable(text));
  }

  void insertBrokenFlightplan()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA EDDM")));
    const QString file = dir.filePath(QStringLiteral("broken.lnmpln"));
    QVERIFY(writeFile(file, "<?xml version=\"1.0\"?><LittleNavmap><Flightplan>"));
    QVERIFY(!routeController()->insertFlightplan(file, 1));
    QCOMPARE(shownDialogTexts.size(), 1);
    QCOMPARE(routeText(), QStringLiteral("EDDF WAYAA EDDM"));
  }

  void labelLinks()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA EDDM")));
    const auto center = []() {return Pos(mapWidget()->centerLongitude(), mapWidget()->centerLatitude());};
    routeController()->flightplanLabelLinkActivated(QStringLiteral("lnm://showdestination"));
    QTRY_VERIFY(center().distanceMeterTo(Pos(11.79f, 48.35f)) < 3000.f);
    routeController()->flightplanLabelLinkActivated(QStringLiteral("lnm://showdeparture"));
    QTRY_VERIFY(center().distanceMeterTo(Pos(8.57f, 50.03f)) < 3000.f);
  }

  // Elevation profile ===============================================================================
  void profileKeys()
  {
    QVERIFY(prepareProfile());
    ProfileScrollArea *area = mainWindow()->profileWidget->scrollArea;
    const auto key = [area](int code) {
                       QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier);
                       QApplication::sendEvent(area->viewport, &event);
                     };
    QSlider *horizontal = ui->horizontalSliderProfileZoom, *vertical = ui->verticalSliderProfileZoom;
    const int viewWidth = area->viewport->width();
    for(int i = 0; i < 3; i++)
      key(Qt::Key_Plus);
    QCOMPARE(horizontal->value(), 4);
    QCOMPARE(mainWindow()->profileWidget->width(), viewWidth * 4);
    key(Qt::Key_Minus);
    QCOMPARE(horizontal->value(), 3);
    key(Qt::Key_Asterisk);
    QCOMPARE(vertical->value(), 2);
    QCOMPARE(mainWindow()->profileWidget->height(), area->viewport->height() * 2);

    key(Qt::Key_Home);
    QCOMPARE(area->horizScrollBar->value(), 0);
    key(Qt::Key_PageDown);
    QCOMPARE(area->horizScrollBar->value(), area->horizScrollBar->pageStep());
    key(Qt::Key_End);
    QCOMPARE(area->horizScrollBar->value(), viewWidth * 2);
    key(Qt::Key_PageUp);
    QCOMPARE(area->horizScrollBar->value(), viewWidth * 2 - area->horizScrollBar->pageStep());
    key(Qt::Key_Slash);
    QCOMPARE(vertical->value(), 1);
    key(Qt::Key_0);
    QCOMPARE(horizontal->value(), 1);
  }

  void profileWheel()
  {
    QVERIFY(prepareProfile());
    ProfileScrollArea *area = mainWindow()->profileWidget->scrollArea;
    const auto wheel = [area](const QPoint& point, int angle, Qt::KeyboardModifiers modifiers) {
                         QWheelEvent event(QPointF(point), QPointF(area->viewport->mapToGlobal(point)), QPoint(), QPoint(0, angle),
                                           Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
                         QApplication::sendEvent(area->viewport, &event);
                       };
    const QPoint middle = area->viewport->rect().center();
    wheel(middle, 120, Qt::NoModifier);
    QCOMPARE(ui->horizontalSliderProfileZoom->value(), 2);
    QCOMPARE(ui->verticalSliderProfileZoom->value(), 1);
#ifndef Q_OS_MACOS
    wheel(middle, 120, Qt::ShiftModifier);
    QCOMPARE(ui->horizontalSliderProfileZoom->value(), 2);
    QCOMPARE(ui->verticalSliderProfileZoom->value(), 2);
#endif
    // Small steps of a touchpad are added
    wheel(middle, 40, Qt::NoModifier);
    wheel(middle, 40, Qt::NoModifier);
    QCOMPARE(ui->horizontalSliderProfileZoom->value(), 2);
    wheel(middle, 40, Qt::NoModifier);
    QCOMPARE(ui->horizontalSliderProfileZoom->value(), 3);

    OptionData::instanceInternal().flags.setFlag(opts::GUI_REVERSE_WHEEL, true);
    wheel(middle, 120, Qt::NoModifier);
    OptionData::instanceInternal().flags.setFlag(opts::GUI_REVERSE_WHEEL, false);
    QCOMPARE(ui->horizontalSliderProfileZoom->value(), 2);

    // Position below the mouse remains when zooming at the right side
    ProfileWidget *profile = mainWindow()->profileWidget;
    const QPoint right(area->viewport->width() * 3 / 4, middle.y());
    const auto distance = [&]() {
                            profile->repaint(); // Updates scale
                            Pos pos;
                            float result = 0.f;
                            profile->calculateDistancesAndPos(right.x() + area->getOffset().x(), pos, nullptr, &result);
                            return result;
                          };
    const float before = distance();
    wheel(right, 120, Qt::NoModifier);
    QCOMPARE(ui->horizontalSliderProfileZoom->value(), 3);
    QVERIFY(isNear(distance(), before, 8.));
  }

  void profileMouse()
  {
    QVERIFY(prepareProfile());
    ProfileWidget *profile = mainWindow()->profileWidget;
    ProfileScrollArea *area = profile->scrollArea;
    const QPoint middle = area->viewport->rect().center();

    // Cannot move if not zoomed
    drag(area->viewport, middle, middle - QPoint(50, 0));
    QCOMPARE(area->horizScrollBar->value(), 0);
    ui->horizontalSliderProfileZoom->setValue(3);
    const int start = area->horizScrollBar->value();
    drag(area->viewport, middle, middle - QPoint(50, 0));
    const int moved = area->horizScrollBar->value();
    QVERIFY(std::abs(moved - start - 50) <= 1);
    move(area->viewport, middle);
    QCOMPARE(area->horizScrollBar->value(), moved);

    // Double click shows place on the map
    ui->horizontalSliderProfileZoom->setValue(1);
    profile->repaint();
    const int x = profile->waypointX.at(1); // WAYAA
    sendMouse(area->viewport, QEvent::MouseButtonDblClick, QPoint(x, middle.y()), Qt::LeftButton, Qt::LeftButton);
    QTRY_VERIFY2(Pos(mapWidget()->centerLongitude(), mapWidget()->centerLatitude()).distanceMeterTo(Pos(9.f, 49.9f)) < 5000.f,
                 qPrintable(Pos(mapWidget()->centerLongitude(), mapWidget()->centerLatitude()).toString()));
    sendMouse(area->viewport, QEvent::MouseButtonRelease, QPoint(x, middle.y()), Qt::LeftButton, Qt::NoButton);
  }

  void profileTooltip()
  {
    QVERIFY(prepareProfile());
    ProfileWidget *profile = mainWindow()->profileWidget;
    ProfileScrollArea *area = profile->scrollArea;
    optsp::DisplayOptionsProfile& options = profile->profileOptions->displayOptions;
    const optsp::DisplayOptionsProfile optionsBackup = options;
    options.setFlag(optsp::PROFILE_TOOLTIP, true);
    const Pos departure(8.57f, 50.03f), destination(11.79f, 48.35f), first(9.f, 49.9f), last(9.9f, 49.6f);
    const float total = atools::geo::meterToNm(departure.distanceMeterTo(first) + first.distanceMeterTo(last) +
                                               last.distanceMeterTo(destination));
    // Middle between WAYAA and WAYDD
    const int x = (profile->waypointX.at(1) + profile->waypointX.at(2)) / 2;
    const float expected = atools::geo::meterToNm(departure.distanceMeterTo(first) + first.distanceMeterTo(last) / 2.f);
    move(profile, QPoint(x, profile->height() / 2));
    QVERIFY(area->isTooltipVisible());
    const QString text = plain(area->tooltipLabel->text());
    QVERIFY2(text.contains(QStringLiteral("to WAYDD")), qPrintable(text));
    const QRegularExpressionMatch match = QRegularExpression(QStringLiteral("^([0-9.,]+)\\D+([0-9.,]+) NM")).match(text);
    QVERIFY2(match.hasMatch(), qPrintable(text));
    QVERIFY(isNear(QLocale().toDouble(match.captured(1)), expected, 1.5));
    QVERIFY(isNear(QLocale().toDouble(match.captured(2)), total - expected, 1.5));
    QVERIFY(profile->rubberBand->isVisible());

    // Has to be inside of the window at both sides
    for(int side : {1, profile->width() - 2})
    {
      move(profile, QPoint(side, profile->height() / 2));
      const QRect label(area->viewport->mapFromGlobal(area->tooltipLabel->mapToGlobal(QPoint(0, 0))), area->tooltipLabel->size());
      QVERIFY2(area->viewport->rect().adjusted(-1, -1, 1, 1).contains(label),
               qPrintable(QStringLiteral("%1 %2 %3").arg(side).arg(label.left()).arg(label.right())));
    }
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(profile, &leave);
    QVERIFY(!area->isTooltipVisible());

    options.setFlag(optsp::PROFILE_TOOLTIP, false);
    move(profile, QPoint(x, profile->height() / 2));
    const bool visible = area->isTooltipVisible();
    options = optionsBackup;
    QVERIFY(!visible);
    QApplication::sendEvent(profile, &leave);
  }

  void profileButtons()
  {
    QVERIFY(prepareProfile());
    ProfileScrollArea *area = mainWindow()->profileWidget->scrollArea;
    area->showScrollbarsToggled(false);
    QCOMPARE(area->scrollArea->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
    area->showScrollbarsToggled(true);
    QCOMPARE(area->scrollArea->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOn);
    area->showZoomToggled(false);
    QCOMPARE(ui->splitterProfile->sizes().constLast(), 0);
    area->showZoomToggled(true);
    QVERIFY(ui->splitterProfile->sizes().constLast() > 0);
    ui->horizontalSliderProfileZoom->setValue(3);
    ui->verticalSliderProfileZoom->setValue(3);
    area->expandWidget();
    QCOMPARE(ui->horizontalSliderProfileZoom->value(), 1);
    QCOMPARE(ui->verticalSliderProfileZoom->value(), 1);
  }

  // Map ===============================================================================
  void touchAreas_data()
  {
    QTest::addColumn<int>("column");
    QTest::addColumn<int>("row");
    QTest::addColumn<QString>("effect");
    QTest::newRow("zoom in") << 0 << 0 << "in";
    QTest::newRow("up") << 1 << 0 << "north";
    QTest::newRow("zoom out") << 2 << 0 << "out";
    QTest::newRow("left") << 0 << 1 << "west";
    QTest::newRow("center") << 1 << 1 << "none";
    QTest::newRow("right") << 2 << 1 << "east";
    QTest::newRow("back") << 0 << 2 << "back";
    QTest::newRow("down") << 1 << 2 << "south";
    QTest::newRow("forward") << 2 << 2 << "forward";
  }

  void touchAreas()
  {
    QFETCH(int, column);
    QFETCH(int, row);
    QFETCH(QString, effect);
    MapWidget *map = mapWidget();
    OptionData& options = OptionData::instanceInternal();
    const opts::MapNavigation navigation = options.mapNavigation;
    // History having three places. The second one is shown.
    showMap(Pos(11.f, 49.f), 200.f);
    map->history.clear();
    // Entries are merged if added too fast
    for(float lonx : {9.f, 10.f, 11.f})
      map->history.entries.append(atools::gui::MapPosHistoryEntry(Pos(lonx, 49.f), map->distance(), 1000));
    map->history.currentIndex = 2;
    map->historyBack();
    QCoreApplication::processEvents();
    const double lonx = map->centerLongitude(), laty = map->centerLatitude(), distance = map->distance();
    QVERIFY2(isNear(lonx, 10., 0.1), qPrintable(QString::number(lonx)));

    // The navigation buttons of the map cover the right side and get the click first
    const bool buttons = ui->actionMapOverlayNavigation->isChecked();
    ui->actionMapOverlayNavigation->setChecked(false);
    options.mapNavigation = opts::MAP_NAV_TOUCHSCREEN;
    const QPoint point(map->width() * (column * 2 + 1) / 20 + (column == 1 ? map->width() * 7 / 20 : column == 2 ? map->width() * 14 / 20 : 0),
                       map->height() * (row * 2 + 1) / 20 + (row == 1 ? map->height() * 7 / 20 : row == 2 ? map->height() * 14 / 20 : 0));
    move(map, point);
    sendMouse(map, QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton);
    sendMouse(map, QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton);
    // Some movements are animated and change the zoom distance on the way
    double last[3] = {0., 0., 0.};
    int numSame = 0;
    QTest::qWaitFor([&]() {
      const double now[3] = {map->centerLongitude(), map->centerLatitude(), map->distance()};
      numSame = std::equal(now, now + 3, last) ? numSame + 1 : 0;
      std::copy(now, now + 3, last);
      QTest::qWait(50);
      return numSame >= 8;
    }, 10000);
    options.mapNavigation = navigation;
    ui->actionMapOverlayNavigation->setChecked(buttons);

    const double lonxNew = map->centerLongitude(), latyNew = map->centerLatitude(), distanceNew = map->distance();
    const QString text = QStringLiteral("%1 %2 %3 before %4").arg(lonxNew).arg(latyNew).arg(distanceNew).arg(distance);
    QString result = QStringLiteral("none");
    if(distanceNew < distance * 0.95)
      result = QStringLiteral("in");
    else if(distanceNew > distance * 1.05)
      result = QStringLiteral("out");
    else if(isNear(lonxNew, 9., 0.05) && isNear(latyNew, 49., 0.05))
      result = QStringLiteral("back");
    else if(isNear(lonxNew, 11., 0.05) && isNear(latyNew, 49., 0.05))
      result = QStringLiteral("forward");
    else if(lonxNew < lonx - 0.05)
      result = QStringLiteral("west");
    else if(lonxNew > lonx + 0.05)
      result = QStringLiteral("east");
    else if(latyNew > laty + 0.05)
      result = QStringLiteral("north");
    else if(latyNew < laty - 0.05)
      result = QStringLiteral("south");
    QVERIFY2(result == effect, qPrintable(result + QLatin1Char(' ') + text));
  }

  void selectionMenu_data()
  {
    QTest::addColumn<QString>("select");
    QTest::addColumn<QString>("expected");
    QTest::newRow("VOR") << "VOA" << "EDDF VOA EDDM";
    QTest::newRow("userpoint") << "SECOND" << "EDDF SECOND EDDM";
    QTest::newRow("position") << "Position" << QString();
    QTest::newRow("cancel") << "Cancel" << "EDDF EDDM";
    QTest::newRow("escape") << QString() << "EDDF EDDM";
  }

  /* Drags flight plan line to a place having several objects */
  void selectionMenu()
  {
    QFETCH(QString, select);
    QFETCH(QString, expected);
    const Pos pos(10.2f, 49.5f);
    {
      SqlTransaction transaction(NavApp::getUserdataManager()->getDatabase());
      SqlQuery(NavApp::getUserdataManager()->getDatabase()).exec(QStringLiteral("delete from userdata"));
      transaction.commit();
    }
    for(const char *name : {"First", "Second"})
      insertRecord(NavApp::getUserdataManager(), [&](SqlRecord& record) {
        record.setValue("type", "Bookmark");
        record.setValue("name", QString::fromLatin1(name));
        record.setValue("ident", QString::fromLatin1(name).toUpper());
        record.setValue("visible_from", 250);
        record.setValue("last_edit_timestamp", QDateTime(QDate(2026, 1, 1), QTime(10, 0)));
        record.setValue("lonx", pos.getLonX());
        record.setValue("laty", pos.getLatY());
      });
    NavApp::getUserdataSearch()->refreshData(false, false, true);
    emit NavApp::getUserdataController()->userdataChanged();
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDM")));
    ui->actionMapDragAndDropEditMode->setChecked(true);
    showMap(Pos(10.25f, 49.4f), 100.f);
    // Point on the flight plan line but not near an object
    const Pos from = Pos(8.57f, 50.03f).interpolate(Pos(11.79f, 48.35f), 0.52f);
    selectText = select;
    drag(mapWidget(), mapWidget()->getScreenPoint(from), mapWidget()->getScreenPoint(pos));
    QVERIFY2(menuTexts.size() >= 5, qPrintable(menuTexts.join(QStringLiteral(" | ")) + routeText()));
    QCOMPARE(menuTexts.filter(QStringLiteral("VOA")).size(), 1);
    QVERIFY2(menuTexts.filter(QStringLiteral("FIRST")).size() == 1, qPrintable(menuTexts.join(QStringLiteral(" | "))));
    QCOMPARE(menuTexts.filter(QStringLiteral("SECOND")).size(), 1);
    QVERIFY(menuTexts.constLast().contains(QStringLiteral("Cancel")));
    if(!expected.isEmpty())
      QCOMPARE(routeText(), expected);
    else
    {
      QCOMPARE(route().size(), 3);
      QCOMPARE(route().value(1).getMapType(), map::USERPOINTROUTE);
      QVERIFY(route().value(1).getPosition().distanceMeterTo(pos) < 500.f);
    }
    mapWidget()->cancelDragAll();
  }

  // Aircraft performance ===============================================================================
  void performanceFile()
  {
    const QString file = dir.filePath(QStringLiteral("saved.lnmperf"));
    const AircraftPerf perf = createPerf(QStringLiteral("Save \u00e4\u00f6\u00fc <&>"), 1.f);
    usePerf(perf);
    perfController()->changed = true;
    {
      Answer answer([&](QDialog *dialog) -> bool {return selectFile(dialog, file);});
      QVERIFY(perfController()->saveAs());
    }
    QVERIFY(!perfController()->hasChanged());
    usePerf(createPerf(QStringLiteral("Other"), 2.f));
    perfController()->loadFile(file, false);
    QCOMPARE(perfController()->perf->getName(), perf.getName());
    QCOMPARE(perfController()->perf->getAircraftType(), QStringLiteral("C172"));
    QCOMPARE(perfController()->perf->getCruiseSpeed(), 110.f);
    QCOMPARE(perfController()->perf->getUsableFuel(), 1000.f);
    QCOMPARE(perfController()->perf->getDescentVertSpeed(), 400.f);
    QCOMPARE(perfController()->getCurrentFilename(), file);
    QVERIFY(shownErrorTexts.isEmpty());

    // Question for changes when loading. Cancel keeps values.
    perfController()->changed = true;
    perfController()->perf->setCruiseSpeed(123.f);
    shownDialogTexts.clear();
    perfController()->loadFile(file, false);
    QVERIFY(shownDialogTexts.join(QLatin1Char(' ')).contains(QStringLiteral("Aircraft Performance has been changed.")));
    QCOMPARE(perfController()->perf->getCruiseSpeed(), 123.f);
    perfController()->changed = false;
  }

  void performanceBrokenFile()
  {
    const QString file = dir.filePath(QStringLiteral("broken.lnmperf"));
    QVERIFY(writeFile(file, "<?xml version=\"1.0\"?><LittleNavmap><AircraftPerf>"));
    usePerf(createPerf(QStringLiteral("Current"), 1.f));
    perfController()->loadFile(file, false);
    QCOMPARE(shownDialogTexts.size(), 1);
    // Default is used after an error
    QCOMPARE(perfController()->perf->getName(), QStringLiteral("Example Performance Profile"));
    usePerf(createPerf(QStringLiteral("Current"), 1.f));

    // Same file for merging. Exception leaves the function and would terminate the program.
    bool exception = false;
    try
    {
      mergeFile(file, QStringLiteral("Copy"));
    }
    catch(...)
    {
      exception = true;
    }
    QCOMPARE(perfController()->perf->getName(), QStringLiteral("Current"));
    KNOWN_BUG("Exception is not handled in AircraftPerfController::loadAndMerge()");
    QVERIFY(!exception);
  }

  void performanceMerge_data()
  {
    QTest::addColumn<QString>("button");
    QTest::addColumn<double>("factor"); // Current has factor one and file has factor three
    QTest::addColumn<bool>("changed");
    QTest::newRow("copy") << "Copy" << 3. << true;
    QTest::newRow("merge") << "Merge" << 2. << true;
    QTest::newRow("ignore") << "Ignore" << 1. << false;
  }

  void performanceMerge()
  {
    QFETCH(QString, button);
    QFETCH(double, factor);
    QFETCH(bool, changed);
    const QString file = dir.filePath(QStringLiteral("merge.lnmperf"));
    createPerf(QStringLiteral("File"), 3.f).saveXml(file);
    usePerf(createPerf(QStringLiteral("Current"), 1.f));
    mergeFile(file, button);
    const AircraftPerf *perf = perfController()->perf;
    const AircraftPerf expected = createPerf(QString(), static_cast<float>(factor));
    QCOMPARE(perf->getName(), changed ? QStringLiteral("File") : QStringLiteral("Current"));
    QCOMPARE(perf->getUsableFuel(), expected.getUsableFuel());
    QCOMPARE(perf->getTaxiFuel(), expected.getTaxiFuel());
    QCOMPARE(perf->getReserveFuel(), expected.getReserveFuel());
    QCOMPARE(perf->getExtraFuel(), expected.getExtraFuel());
    QCOMPARE(perf->getContingencyFuel(), expected.getContingencyFuel());
    QCOMPARE(perf->getClimbSpeed(), expected.getClimbSpeed());
    QCOMPARE(perf->getClimbVertSpeed(), expected.getClimbVertSpeed());
    QCOMPARE(perf->getClimbFuelFlow(), expected.getClimbFuelFlow());
    QCOMPARE(perf->getCruiseSpeed(), expected.getCruiseSpeed());
    QCOMPARE(perf->getCruiseFuelFlow(), expected.getCruiseFuelFlow());
    QCOMPARE(perf->getDescentSpeed(), expected.getDescentSpeed());
    QCOMPARE(perf->getDescentVertSpeed(), expected.getDescentVertSpeed());
    QCOMPARE(perf->getDescentFuelFlow(), expected.getDescentFuelFlow());
    QCOMPARE(perf->getAlternateSpeed(), expected.getAlternateSpeed());
    QCOMPARE(perf->getAlternateFuelFlow(), expected.getAlternateFuelFlow());
    QCOMPARE(perfController()->hasChanged(), changed);
    perfController()->changed = false;
  }

  /* Changes made before must not get lost */
  void performanceMergeKeepsChanged()
  {
    const QString file = dir.filePath(QStringLiteral("merge.lnmperf"));
    createPerf(QStringLiteral("File"), 3.f).saveXml(file);
    usePerf(createPerf(QStringLiteral("Current"), 1.f));
    perfController()->changed = true;
    mergeFile(file, QStringLiteral("Ignore"));
    KNOWN_BUG("Change flag is cleared in AircraftPerfController::loadAndMerge()");
    QVERIFY(perfController()->hasChanged());
    perfController()->changed = false;
  }

  void performanceMergeUnits_data()
  {
    QTest::addColumn<bool>("fileVolume");
    QTest::addColumn<bool>("currentVolume");
    QTest::newRow("lbs to lbs") << false << false;
    QTest::newRow("lbs to gal") << false << true;
    QTest::newRow("gal to lbs") << true << false;
    QTest::newRow("gal to gal") << true << true;
  }

  void performanceMergeUnits()
  {
    QFETCH(bool, fileVolume);
    QFETCH(bool, currentVolume);
    const QString file = dir.filePath(QStringLiteral("units.lnmperf"));
    AircraftPerf from = createPerf(QStringLiteral("File"), 1.f), current = createPerf(QStringLiteral("Current"), 1.f);
    from.setFuelAsVolume(fileVolume);
    from.setUsableFuel(fileVolume ? 100.f : 600.f); // Avgas has 6 lbs per gallon
    from.saveXml(file);
    current.setFuelAsVolume(currentVolume);
    usePerf(current);
    mergeFile(file, QStringLiteral("Copy"));
    QCOMPARE(perfController()->perf->useFuelAsVolume(), currentVolume);
    if(fileVolume)
      KNOWN_BUG("File using gallons is not converted in AircraftPerfController::loadAndMerge()");
    QVERIFY(isNear(perfController()->perf->getUsableFuel(), currentVolume ? 100. : 600., 1.));
    perfController()->changed = false;
  }

  void performanceCreate()
  {
    usePerf(createPerf(QStringLiteral("Current"), 1.f));
    // Cancel
    perfController()->create();
    QCOMPARE(perfController()->perf->getName(), QStringLiteral("Current"));
    Answer answer([](QDialog *dialog) -> bool {
      QLineEdit *edit = dialog->findChild<QLineEdit *>(QStringLiteral("lineEditName"));
      if(edit == nullptr)
        return false;
      edit->setText(QStringLiteral("Created"));
      return clickButton(dialog, QDialogButtonBox::Ok);
    });
    perfController()->create();
    QCOMPARE(perfController()->perf->getName(), QStringLiteral("Created"));
    QVERIFY(perfController()->hasChanged());
    QVERIFY(perfController()->getCurrentFilename().isEmpty());
    perfController()->changed = false;
  }

  // Random flight ===============================================================================
  void randomFlightSearch()
  {
    // List is always sorted. Additional value at the end shows reading behind the array.
    std::pair<int, Pos> data(1, Pos(8.57f, 50.03f));
    int none = 0;
    RandomDestinationAirportPickingByCriteria::initStatics(0, 1);
    RandomDestinationAirportPickingByCriteria::initData(&data, 0, &none, 0);
    RandomDestinationAirportPickingByCriteria picking(0, 0, 0);
    QStringList errors;
    for(int size = 0; size <= 40; size++)
    {
      std::vector<int> values;
      for(int i = 0; i < size; i++)
        values.push_back(i * 10);
      values.push_back(-5);
      values.resize(100, -5);
      for(int i = 0; i < size; i++)
      {
        if(picking.binary_search(i * 10, values.data(), size) != i)
          errors.append(QStringLiteral("%1 of %2").arg(i).arg(size));
      }
      QCOMPARE(picking.binary_search(5, values.data(), size), -1);
    }
    KNOWN_BUG("Wrong index in RandomDestinationAirportPickingByCriteria::binary_search()");
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QStringLiteral(", "))));
  }

  void randomFlight_data()
  {
    QTest::addColumn<int>("choice");
    QTest::addColumn<int>("minimum");
    QTest::addColumn<int>("maximum");
    QTest::addColumn<QStringList>("expected");
    // Distances in NM: EDDF-EDDS 84, EDDF-EDDN 103, EDDF-EDDM 163, EDDS-EDDN 88, EDDS-EDDM 105, EDDN-EDDM 74
    QTest::newRow("all") << 0 << 150 << 200 << QStringList({"EDDF EDDM", "EDDM EDDF"});
    QTest::newRow("fixed departure") << 1 << 95 << 110 << QStringList("EDDF EDDN");
    QTest::newRow("fixed destination") << 2 << 80 << 95 << QStringList("EDDS EDDN");
    QTest::newRow("nothing found") << 0 << 500 << 600 << QStringList();
  }

  void randomFlight()
  {
    QFETCH(int, choice);
    QFETCH(int, minimum);
    QFETCH(int, maximum);
    QFETCH(QStringList, expected);
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDN")));
    ui->dockWidgetSearch->show();
    ui->tabWidgetSearch->setCurrentWidget(ui->tabAirportSearch);
    AirportSearch *search = NavApp::getSearchController()->getAirportSearch();
    search->resetSearch();
    ui->spinBoxAirportFlightplanMaxSearch->setValue(maximum);
    ui->spinBoxAirportFlightplanMinSearch->setValue(minimum);
    ui->spinBoxAirportFlightplanMaxSearch->setValue(maximum);
    bool done = false;
    int again = 0;
    Answer answer([&](QDialog *dialog) -> bool {
      if(auto *choices = qobject_cast<atools::gui::ChoiceDialog *>(dialog))
      {
        choices->getButtonById(choice)->setChecked(true);
        choices->accept();
        return true;
      }
      if(qobject_cast<QProgressDialog *>(dialog) != nullptr)
        return true; // Closed by program
      if(expected.size() == 1 && again++ > 0)
        done = true; // No further ones after rejecting the only one
      QMessageBox *box = qobject_cast<QMessageBox *>(dialog);
      if(box == nullptr)
        return false;
      if(box->button(QMessageBox::Yes) == nullptr)
      {
        done = true;
        return false;
      }
      done = true;
      return clickButton(dialog, QDialogButtonBox::Yes);
    });
    ProgressNotModal progressNotModal;
    search->randomFlightClicked(true);
    QTRY_VERIFY_WITH_TIMEOUT(done && search->randomFlightSearchProgress == nullptr, 10000);
    if(expected.isEmpty())
    {
      QVERIFY(shownDialogTexts.constLast().startsWith(QStringLiteral("No (further) airports satisfying your criteria")));
      QCOMPARE(routeText(), QStringLiteral("EDDF EDDN"));
    }
    else
      QVERIFY2(expected.contains(routeText()), qPrintable(routeText()));
    QVERIFY(ui->pushButtonAirportFlightplanSearch->isEnabled());
  }

  /* "Search again" must not find the same flight again */
  void randomFlightAgain()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDN")));
    AirportSearch *search = NavApp::getSearchController()->getAirportSearch();
    ui->spinBoxAirportFlightplanMinSearch->setValue(60);
    ui->spinBoxAirportFlightplanMaxSearch->setValue(200);
    QStringList found;
    bool done = false;
    Answer answer([&](QDialog *dialog) -> bool {
      if(auto *choices = qobject_cast<atools::gui::ChoiceDialog *>(dialog))
      {
        choices->getButtonById(1)->setChecked(true); // EDDF is departure
        choices->accept();
        return true;
      }
      if(qobject_cast<QProgressDialog *>(dialog) != nullptr)
        return true;
      if(QMessageBox *box = qobject_cast<QMessageBox *>(dialog))
      {
        if(box->button(QMessageBox::No) != nullptr)
        {
          found.append(plain(box->text()).section(QStringLiteral("Direct"), 0, 0).trimmed());
          return clickButton(dialog, QDialogButtonBox::No);
        }
      }
      done = true;
      return false;
    });
    ProgressNotModal progressNotModal;
    search->randomFlightClicked(true);
    QTRY_VERIFY_WITH_TIMEOUT(done && search->randomFlightSearchProgress == nullptr, 20000);
    QCOMPARE(QSet<QString>(found.constBegin(), found.constEnd()).size(), 3); // EDDS, EDDN and EDDM
    QVERIFY2(found.size() == 3, qPrintable(found.join(QStringLiteral(" | "))));
    QCOMPARE(routeText(), QStringLiteral("EDDF EDDN"));
  }

  // Multiexport ===============================================================================
  void multiExport()
  {
    QVERIFY(loadRoute(QStringLiteral("EDDF WAYAA EDDM")));
    RouteExport *routeExport = mainWindow()->routeExport;
    RouteExportFormatMap *formats = routeExport->exportFormatMap;
    const RouteExportFormatMap backup(*formats);
    const QString folder = dir.filePath(QStringLiteral("export")), missing = dir.filePath(QStringLiteral("missing"));
    QDir().mkpath(folder);
    const QList<rexp::RouteExportFormatType> keys = formats->keys(); // Map is changed in loop
    for(rexp::RouteExportFormatType type : keys)
      formats->setSelected(type, false);
    const QList<rexp::RouteExportFormatType> types({rexp::PLN, rexp::FMS11, rexp::FLP});
    for(rexp::RouteExportFormatType type : types)
    {
      formats->setSelected(type, true);
      formats->updatePath(type, folder);
    }
    QCOMPARE(formats->getSelected().size(), 3);

    // Nothing is exported if one path is wrong
    formats->updatePath(rexp::FMS11, missing);
    routeExport->routeMultiExport();
    QCOMPARE(shownDialogTexts.size(), 1);
    QVERIFY(shownDialogTexts.constFirst().contains(QStringLiteral("The following export formats have an invalid path or filename pattern:")));
    QVERIFY(QDir(folder).isEmpty(QDir::Files));

    formats->updatePath(rexp::FMS11, folder);
    {
      Answer answer([](QDialog *dialog) -> bool {
        // Questions about cycle or missing values
        for(QDialogButtonBox::StandardButton button : {QDialogButtonBox::Save, QDialogButtonBox::Yes, QDialogButtonBox::Ok})
        {
          if(clickButton(dialog, button))
            return true;
        }
        return false;
      });
      routeExport->routeMultiExport();
    }
    const QStringList files = QDir(folder).entryList(QDir::Files, QDir::Name);
    *formats = backup;
    QVERIFY2(files.size() == 3, qPrintable(files.join(QStringLiteral(" | ")) + shownDialogTexts.join(QStringLiteral(" | "))));
    for(const QString& file : files)
      QVERIFY2(readFile(folder + QLatin1Char('/') + file).contains("WAYAA"), qPrintable(file));
    QVERIFY(!QFileInfo::exists(missing));
  }

  void multiExportDialog()
  {
    RouteExport *routeExport = mainWindow()->routeExport;
    RouteExportFormatMap *formats = routeExport->exportFormatMap;
    RouteMultiExportDialog *dialog = routeExport->multiExportDialog;
    const RouteExportFormatMap backup(*formats);
    const QString folder = dir.filePath(QStringLiteral("multi")), missing = dir.filePath(QStringLiteral("nofolder"));
    QDir().mkpath(folder);
    const auto open = [&](QDialogButtonBox::StandardButton button, const std::function<void()>& function) {
                        Answer answer([&](QDialog *shown) -> bool {
                          if(shown == dialog)
                          {
                            function();
                            dialog->ui->buttonBoxRouteExport->button(button)->click();
                            return true;
                          }
                          return selectFile(shown, folder);
                        });
                        dialog->exec();
                      };
    // Canceled changes are not used
    const QString oldPath = formats->value(rexp::PLN).getPath();
    open(QDialogButtonBox::Cancel, [&]() {
      dialog->formatMapDialog->updatePath(rexp::PLN, missing);
      dialog->formatMapDialog->setSelected(rexp::PLN, true);
    });
    QCOMPARE(formats->value(rexp::PLN).getPath(), oldPath);

    int row = -1;
    QStringList menu;
    open(QDialogButtonBox::Ok, [&]() {
      const QAbstractItemModel *model = dialog->ui->tableViewRouteExport->model();
      QVERIFY(model->rowCount() > 20);
      dialog->ui->tableViewRouteExport->selectRow(3);
      row = 3;
      emit dialog->ui->tableViewRouteExport->customContextMenuRequested(QPoint());
      menu = menuTexts;
      dialog->formatMapDialog->updatePath(rexp::PLN, folder);
      dialog->formatMapDialog->updatePattern(rexp::PLN, QStringLiteral("test.pln"));
      dialog->selectForExport(rexp::PLN, true);
    });
    const RouteExportFormat changed = formats->value(rexp::PLN);
    QCOMPARE(row, 3);
    QVERIFY2(menu.size() >= 10, qPrintable(menu.join(QStringLiteral(" | "))));
    QCOMPARE(QDir::fromNativeSeparators(changed.getPath()), folder);
    QCOMPARE(changed.getPattern(), QStringLiteral("test.pln"));
    QVERIFY(changed.isSelected());
    QVERIFY(changed.isPathValid());

    // Select folder by file dialog in the row of this format and reset everything
    {
      bool started = false;
      Answer answer([&](QDialog *shown) -> bool {
        if(shown != dialog)
          return selectFile(shown, folder);
        // File dialog has to be opened by the event loop of the dialog and not here since it would block the one closing dialogs
        if(!started)
          QTimer::singleShot(0, dialog, [&]() {
            dialog->selectPath(rexp::FMS11, 0);
            dialog->resetPattern(rexp::PLN, 1);
            dialog->resetPath(rexp::PLN, 1);
            dialog->ui->buttonBoxRouteExport->button(QDialogButtonBox::Ok)->click();
          });
        started = true;
        return true;
      });
      dialog->exec();
    }
    QCOMPARE(QDir::fromNativeSeparators(formats->value(rexp::FMS11).getPath()), folder);
    QCOMPARE(formats->value(rexp::PLN).getPatternOrDefault(), changed.getDefaultPattern());
    QCOMPARE(formats->value(rexp::PLN).getPath(), changed.getDefaultPath());
    *formats = backup;
  }

  // Userpoints ===============================================================================
  void userpointAdd()
  {
    UserdataController *controller = NavApp::getUserdataController();
    setUnits(opts::DIST_KM, opts::ALT_METER, opts::FUEL_WEIGHT_GAL_LBS);
    Answer answer([](QDialog *dialog) -> bool {
      UserdataDialog *user = qobject_cast<UserdataDialog *>(dialog);
      if(user == nullptr)
        return false;
      Ui::UserdataDialog *edit = user->ui;
      // Reset clears old values
      edit->lineEditUserdataName->setText(QStringLiteral("old"));
      edit->spinBoxUserdataAltitude->setValue(99);
      user->resetClicked();
      if(!edit->lineEditUserdataName->text().isEmpty() || edit->spinBoxUserdataAltitude->value() != 0)
        return false;
      edit->comboBoxUserdataType->setCurrentText(QStringLiteral("POI"));
      edit->lineEditUserdataName->setText(QStringLiteral("Added"));
      edit->lineEditUserdataIdent->setText(QStringLiteral("ADD"));
      edit->lineEditUserdataRegion->setText(QStringLiteral("ED"));
      edit->lineEditUserdataTags->setText(QStringLiteral("Tag"));
      edit->plainTextEditUserdataDescription->setPlainText(QStringLiteral("Line one\nLine two"));
      edit->spinBoxUserdataVisible->setValue(100);
      edit->spinBoxUserdataAltitude->setValue(1000);
      edit->checkBoxUserdataTemp->setChecked(true);
      return clickButton(dialog, QDialogButtonBox::Ok);
    });
    controller->addUserpoint(-1, Pos(10.5f, 49.25f));
    SqlQuery query(QStringLiteral("select max(userdata_id) from userdata"), NavApp::getUserdataManager()->getDatabase());
    query.exec();
    QVERIFY(query.next());
    const SqlRecord record = recordById(NavApp::getUserdataManager(), query.valueInt(0));
    query.finish();
    QCOMPARE(record.valueStr("name"), QStringLiteral("Added"));
    QCOMPARE(record.valueStr("type"), QStringLiteral("POI"));
    QCOMPARE(record.valueStr("ident"), QStringLiteral("ADD"));
    QCOMPARE(record.valueStr("region"), QStringLiteral("ED"));
    QCOMPARE(record.valueStr("tags"), QStringLiteral("Tag"));
    QCOMPARE(record.valueStr("description"), QStringLiteral("Line one\nLine two"));
    QVERIFY(record.valueBool("temp"));
    QVERIFY(isNear(record.valueDouble("visible_from"), 54., 0.6)); // 100 km
    QVERIFY(isNear(record.valueDouble("altitude"), 3280.84, 1.)); // 1000 m
    QVERIFY(isNear(record.valueDouble("lonx"), 10.5, 0.0005));
    QVERIFY(isNear(record.valueDouble("laty"), 49.25, 0.0005));
  }

  void userpointEditMultiple()
  {
    QList<int> ids;
    for(int i = 0; i < 2; i++)
      ids.append(insertRecord(NavApp::getUserdataManager(), [i](SqlRecord& record) {
        record.setValue("type", "Bookmark");
        record.setValue("name", QStringLiteral("Name %1").arg(i));
        record.setValue("ident", QStringLiteral("ID%1").arg(i));
        record.setValue("region", QStringLiteral("R%1").arg(i));
        record.setValue("description", QStringLiteral("Description %1").arg(i));
        record.setValue("tags", QStringLiteral("Tags %1").arg(i));
        record.setValue("visible_from", 100 + i);
        record.setValue("altitude", 1000 + i);
        record.setValue("import_file_path", QStringLiteral("file%1.csv").arg(i));
        record.setValue("temp", 1);
        record.setValue("lonx", 12. + i);
        record.setValue("laty", 48. + i);
      }));
    const SqlRecord first = recordById(NavApp::getUserdataManager(), ids.at(0)), second = recordById(NavApp::getUserdataManager(), ids.at(1));
    Answer answer([](QDialog *dialog) -> bool {
      UserdataDialog *user = qobject_cast<UserdataDialog *>(dialog);
      if(user == nullptr)
        return false;
      // Only fields having a checked box are used
      user->ui->checkBoxUserdataTags->setChecked(true);
      user->ui->lineEditUserdataTags->setText(QStringLiteral("New"));
      user->ui->lineEditUserdataName->setText(QStringLiteral("Unused"));
      return clickButton(dialog, QDialogButtonBox::Ok);
    });
    NavApp::getUserdataController()->editUserpoints(ids);
    const SqlRecord firstNew = recordById(NavApp::getUserdataManager(), ids.at(0)), secondNew = recordById(NavApp::getUserdataManager(), ids.at(1));
    QCOMPARE(firstNew.valueStr("tags"), QStringLiteral("New"));
    QCOMPARE(secondNew.valueStr("tags"), QStringLiteral("New"));
    KNOWN_BUG("Flag for temporary points is lost in UserdataDialog::dialogToRecord()");
    QCOMPARE(changedColumns(first, firstNew), QStringList({"last_edit_timestamp", "tags"}));
    QCOMPARE(secondNew.valueStr("name"), second.valueStr("name"));
    QCOMPARE(secondNew.valueStr("import_file_path"), second.valueStr("import_file_path"));
    QCOMPARE(secondNew.valueStr("lonx"), second.valueStr("lonx"));
  }

  void userpointDialogLabels()
  {
    UserdataDialog dialog(mainWindow(), ud::EDIT_ONE, NavApp::getUserdataIcons());
    dialog.ui->labelUserdataLastChangeDateTime->setText(QStringLiteral("before"));
    SqlRecord record = NavApp::getUserdataManager()->getEmptyRecord();
    record.setValue("lonx", 10.);
    record.setValue("laty", 50.);
    dialog.setRecord(record);
    KNOWN_BUG("Text \"-\" is set for the wrong label in UserdataDialog::recordToDialog()");
    QCOMPARE(dialog.ui->labelUserdataLastChangeDateTime->text(), QStringLiteral("-"));

    // Wrong coordinates cannot be saved
    dialog.ui->lineEditUserdataLatLon->setText(QStringLiteral("nothing"));
    dialog.coordsEdited(QString());
    QVERIFY(!dialog.ui->buttonBoxUserdata->button(QDialogButtonBox::Ok)->isEnabled());
    dialog.ui->lineEditUserdataLatLon->setText(QStringLiteral("N50 0 0 E10 0 0"));
    dialog.coordsEdited(QString());
    QVERIFY(dialog.ui->buttonBoxUserdata->button(QDialogButtonBox::Ok)->isEnabled());
  }

  // Logbook ===============================================================================
  int addFlight(int number)
  {
    return insertRecord(NavApp::getLogdataManager(), [number](SqlRecord& record) {
      record.setValue("aircraft_name", QStringLiteral("Aircraft %1").arg(number));
      record.setValue("aircraft_type", QStringLiteral("T%1").arg(number));
      record.setValue("aircraft_registration", QStringLiteral("REG%1").arg(number));
      record.setValue("flightplan_number", QStringLiteral("NUM%1").arg(number));
      record.setValue("flightplan_cruise_altitude", 10000 + number);
      record.setValue("flightplan_file", QStringLiteral("plan%1.lnmpln").arg(number));
      record.setValue("performance_file", QStringLiteral("perf%1.lnmperf").arg(number));
      record.setValue("block_fuel", 300 + number);
      record.setValue("trip_fuel", 200 + number);
      record.setValue("used_fuel", 100 + number);
      record.setValue("grossweight", 5000 + number);
      record.setValue("is_jetfuel", 1);
      record.setValue("distance", 80 + number);
      record.setValue("distance_flown", 90 + number);
      record.setValue("departure_ident", "EDDF");
      record.setValue("departure_name", "Frankfurt");
      record.setValue("departure_runway", "09");
      record.setValue("departure_lonx", 8.57);
      record.setValue("departure_laty", 50.03);
      record.setValue("departure_alt", 364);
      record.setValue("departure_time", "2026-01-01T10:00:00.000+01:00");
      record.setValue("departure_time_sim", "2025-07-02T05:30:00.000Z");
      record.setValue("destination_ident", "EDDS");
      record.setValue("destination_name", "Stuttgart");
      record.setValue("destination_runway", "27");
      record.setValue("destination_lonx", 9.22);
      record.setValue("destination_laty", 48.69);
      record.setValue("destination_alt", 1276);
      record.setValue("destination_time", "2026-01-01T11:00:00.000+01:00");
      record.setValue("destination_time_sim", "2025-07-02T07:15:00.000Z");
      record.setValue("description", QStringLiteral("Text %1").arg(number));
      record.setValue("simulator", QStringLiteral("SIM%1").arg(number));
      record.setValue("route_string", QStringLiteral("ROUTE%1").arg(number));
      record.setValue("flightplan", QByteArray("plan"));
      record.setValue("aircraft_perf", QByteArray("perf"));
      record.setValue("aircraft_trail", QByteArray("trail"));
    });
  }

  void logbookEditMultiple()
  {
    const QList<int> ids({addFlight(1), addFlight(2)});
    const SqlRecord first = recordById(NavApp::getLogdataManager(), ids.at(0)), second = recordById(NavApp::getLogdataManager(), ids.at(1));
    Answer answer([](QDialog *dialog) -> bool {
      LogdataDialog *log = qobject_cast<LogdataDialog *>(dialog);
      if(log == nullptr)
        return false;
      log->ui->checkBoxFlightSimulator->setChecked(true);
      log->ui->lineEditFlightSimulator->setText(QStringLiteral("New"));
      log->ui->checkBoxDestination->setChecked(true);
      log->ui->lineEditDestination->setText(QStringLiteral("EDDM"));
      log->ui->lineEditAircraftName->setText(QStringLiteral("Unused"));
      return clickButton(dialog, QDialogButtonBox::Ok);
    });
    NavApp::getLogdataController()->editLogEntries(ids);
    const QStringList columns({"destination_alt", "destination_ident", "destination_laty", "destination_lonx", "destination_name", "simulator"});
    const SqlRecord firstNew = recordById(NavApp::getLogdataManager(), ids.at(0)), secondNew = recordById(NavApp::getLogdataManager(), ids.at(1));
    QCOMPARE(changedColumns(first, firstNew), columns);
    QCOMPARE(changedColumns(second, secondNew), columns);
    QCOMPARE(secondNew.valueStr("simulator"), QStringLiteral("New"));
    QCOMPARE(secondNew.valueStr("destination_name"), QStringLiteral("Munich"));
    QVERIFY(isNear(secondNew.valueDouble("destination_lonx"), 11.79, 0.001));
  }

  void logbookEditOne()
  {
    setUnits(opts::DIST_KM, opts::ALT_METER, opts::FUEL_WEIGHT_LITER_KG);
    const int id = addFlight(0);
    const SqlRecord before = recordById(NavApp::getLogdataManager(), id);
    Answer answer([](QDialog *dialog) -> bool {
      LogdataDialog *log = qobject_cast<LogdataDialog *>(dialog);
      if(log == nullptr)
        return false;
      Ui::LogdataDialog *edit = log->ui;
      edit->lineEditAircraftName->setText(QStringLiteral("Changed"));
      log->resetClicked();
      if(edit->lineEditAircraftName->text() != QStringLiteral("Aircraft 0"))
        return false;
      edit->spinBoxFuelBlock->setValue(1000);
      edit->spinBoxFlightDistance->setValue(1000);
      edit->spinBoxFlightCruiseAltitude->setValue(1000);
      edit->spinBoxFuelGrossweight->setValue(1000);
      edit->lineEditDepartureRunway->setText(QStringLiteral("27"));
      return clickButton(dialog, QDialogButtonBox::Ok);
    });
    NavApp::getLogdataController()->editLogEntries({id});
    const SqlRecord after = recordById(NavApp::getLogdataManager(), id);
    QVERIFY(isNear(after.valueDouble("block_fuel"), 2204.6, 1.)); // kg to lbs
    QVERIFY(isNear(after.valueDouble("grossweight"), 2204.6, 1.));
    QVERIFY(isNear(after.valueDouble("distance"), 539.96, 1.)); // km to NM
    QVERIFY(isNear(after.valueDouble("flightplan_cruise_altitude"), 3280.8, 1.)); // m to ft
    // Values which were not changed. Weights are rounded to one kg.
    QVERIFY(isNear(after.valueDouble("used_fuel"), 100., 1.2));
    QCOMPARE(after.valueStr("departure_runway"), QStringLiteral("27"));
    for(const char *name : {"aircraft_name", "aircraft_type", "aircraft_registration", "flightplan_number", "departure_ident",
                            "departure_name", "destination_ident", "destination_name", "destination_runway", "description", "simulator",
                            "route_string", "is_jetfuel", "flightplan", "aircraft_perf", "aircraft_trail"})
      QVERIFY2(after.valueStr(name) == before.valueStr(name), name);
    for(const char *name : {"departure_time", "departure_time_sim", "destination_time", "destination_time_sim"})
      QVERIFY2(QDateTime::fromString(after.valueStr(name), Qt::ISODateWithMs) == QDateTime::fromString(before.valueStr(name), Qt::ISODateWithMs),
               qPrintable(after.valueStr(name) + QStringLiteral(" instead of ") + before.valueStr(name)));
  }

  /* Selected unit is used for the numbers after reset */
  void logbookResetUnits()
  {
    LogdataDialog dialog(mainWindow(), ld::EDIT_ONE);
    dialog.ui->comboBoxFuelUnits->setCurrentIndex(0);
    dialog.setRecord(recordById(NavApp::getLogdataManager(), addFlight(0)));
    QCOMPARE(dialog.ui->spinBoxFuelBlock->value(), 300);
    dialog.ui->comboBoxFuelUnits->setCurrentIndex(1);
    const int gallon = dialog.ui->spinBoxFuelBlock->value();
    QVERIFY(isNear(gallon, 300. / 6.7, 1.)); // Jet fuel
    dialog.resetClicked();
    const int expected = dialog.ui->comboBoxFuelUnits->currentIndex() == 1 ? gallon : 300;
    KNOWN_BUG("Values in lbs are shown as gallons after LogdataDialog::resetClicked()");
    QCOMPARE(dialog.ui->spinBoxFuelBlock->value(), expected);
  }

  /* File name for saving an attached flight plan */
  void logbookPlanFilename()
  {
    atools::fs::pln::Flightplan plan;
    for(const char *ident : {"EDDF", "EDDM"})
    {
      atools::fs::pln::FlightplanEntry entry;
      entry.setPosition(Pos(10.f, 50.f));
      entry.setIdent(QString::fromLatin1(ident));
      plan.append(entry);
    }
    const QString pattern = atools::fs::pln::pattern::DEPARTIDENT % QStringLiteral(" ") % atools::fs::pln::pattern::DESTIDENT %
                            QStringLiteral(" ") % atools::fs::pln::pattern::AIRCRAFTTYPE;
    QCOMPARE(atools::fs::pln::Flightplan::getFilenamePattern(pattern, QString(), QString(), QStringLiteral("EDDF"), QString(),
                                                             QStringLiteral("EDDM"), QStringLiteral("B738"), QStringLiteral(".lnmpln"), 0),
             QStringLiteral("EDDF EDDM B738.lnmpln"));
    KNOWN_BUG("Aircraft type and suffix are swapped in Flightplan::getFilenamePattern()");
    QCOMPARE(plan.getFilenamePattern(pattern, QStringLiteral(".lnmpln"), QString(), QStringLiteral("B738"), false),
             QStringLiteral("EDDF EDDM B738.lnmpln"));
  }

  void logbookAirportStatus()
  {
    LogdataDialog dialog(mainWindow(), ld::EDIT_ONE);
    dialog.setRecord(recordById(NavApp::getLogdataManager(), addFlight(0)));
    dialog.ui->lineEditDeparture->setText(QStringLiteral("EDDM"));
    dialog.departureAirportUpdated();
    QVERIFY2(plain(dialog.ui->labelDepartureStatus->text()).contains(QStringLiteral("Munich")), qPrintable(dialog.ui->labelDepartureStatus->text()));
    dialog.ui->lineEditDeparture->setText(QStringLiteral("XXXX"));
    dialog.departureAirportUpdated();
    const QString unknown = plain(dialog.ui->labelDepartureStatus->text());
    QVERIFY2(!unknown.isEmpty() && !unknown.contains(QStringLiteral("Munich")), qPrintable(unknown));
    // Files
    const QString file = dir.filePath(QStringLiteral("attached.lnmpln"));
    QVERIFY(writeFile(file, "test"));
    dialog.ui->lineEditFlightPlanFile->setText(dir.filePath(QStringLiteral("none.lnmpln")));
    dialog.flightplanFileUpdated();
    const QString missing = plain(dialog.ui->labelFlightPlanFileStatus->text());
    dialog.ui->lineEditFlightPlanFile->setText(file);
    dialog.flightplanFileUpdated();
    QVERIFY(!missing.isEmpty());
    QVERIFY(plain(dialog.ui->labelFlightPlanFileStatus->text()) != missing);
  }

  void logbookStatisticsCopy()
  {
    addFlight(5);
    LogStatisticsDialog dialog(mainWindow(), NavApp::getLogdataController());
    dialog.show();
    dialogAnswer = [&dialog](QDialog *shown) -> bool {return shown == &dialog;};
    QCoreApplication::processEvents();
    QAbstractButton *copy = nullptr;
    const QList<QAbstractButton *> buttons = dialog.ui->buttonBoxLogStats->buttons();
    for(QAbstractButton *button : buttons)
    {
      if(dialog.ui->buttonBoxLogStats->standardButton(button) == QDialogButtonBox::NoButton)
        copy = button;
    }
    QVERIFY(copy != nullptr);
    dialog.ui->tabWidget->setCurrentIndex(0);
    // Clipboard of the system can be used by other programs and scenarios at the same time
    const QMimeData *data = nullptr;
    for(int i = 0; i < 10 && (data == nullptr || !data->hasHtml() || !data->hasText()); i++)
    {
      if(i > 0)
        QTest::qWait(100);
      copy->click();
      data = QGuiApplication::clipboard()->mimeData();
    }
    QVERIFY(data != nullptr && data->hasHtml() && data->hasText());
    QVERIFY(!data->text().simplified().isEmpty());

    dialog.ui->tabWidget->setCurrentIndex(1);
    const int column = dialog.ui->tableViewLogStatsGrouped->model()->columnCount();
    const int numLines = dialog.ui->tableViewLogStatsGrouped->model()->rowCount() + 1;
    QStringList lines;
    for(int i = 0; i < 10 && lines.size() != numLines; i++)
    {
      copy->click();
      lines = QGuiApplication::clipboard()->text().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
      if(lines.size() != numLines)
        QTest::qWait(100);
    }
    QCOMPARE(lines.size(), numLines);
    QVERIFY(column > 1);
    dialogAnswer = nullptr;
    dialog.accept();
  }

  // GPX ===============================================================================
  void gpxLoadAndSave()
  {
    const QString file = dir.filePath(QStringLiteral("trail.gpx")), saved = dir.filePath(QStringLiteral("saved"));
    const QByteArray gpx("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                         "<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n<trk><name>\xc3\xa4</name><trkseg>\n"
                         "<trkpt lat=\"50.0\" lon=\"9.0\"><ele>1000</ele><time>2026-01-01T10:00:00Z</time></trkpt>\n"
                         "<trkpt lat=\"50.1\" lon=\"9.1\"><ele>1100</ele><time>2026-01-01T10:01:00Z</time></trkpt>\n"
                         "<trkpt lat=\"50.2\" lon=\"9.2\"><ele>1200</ele><time>2026-01-01T10:02:00Z</time></trkpt>\n"
                         "</trkseg></trk></gpx>\n");
    QVERIFY(writeFile(file, gpx));
    SqlRecord record = NavApp::getLogdataManager()->getEmptyRecord();
    {
      Answer answer([&file](QDialog *dialog) -> bool {return selectFile(dialog, file);});
      NavApp::getLogdataController()->gpxAdd(&record, mainWindow());
    }
    QCOMPARE(atools::zip::gzipDecompress(record.value("aircraft_trail").toByteArray()), gpx);

    // Name without extension
    {
      Answer answer([&saved](QDialog *dialog) -> bool {
        QFileDialog *files = qobject_cast<QFileDialog *>(dialog);
        if(files == nullptr)
          return clickButton(dialog, QDialogButtonBox::Ok);
        files->setDirectory(QFileInfo(saved).absolutePath());
        files->findChild<QLineEdit *>()->setText(QFileInfo(saved).fileName());
        files->QDialog::accept();
        return true;
      });
      NavApp::getLogdataController()->gpxSaveAs(&record, mainWindow());
    }
    const QStringList files = QDir(dir.path()).entryList({QStringLiteral("saved.*")}, QDir::Files);
    QVERIFY2(files.filter(QStringLiteral(".lnmperf")).size() + files.size() >= 1, qPrintable(files.join(QLatin1Char(' '))));
    QString savedFile;
    for(const QString& name : files)
    {
      if(!name.endsWith(QStringLiteral(".lnmperf")))
        savedFile = name;
    }
    QCOMPARE(readFile(dir.filePath(savedFile)).replace("\r\n", "\n"), gpx);
    KNOWN_BUG("Wrong default extension in LogdataController::gpxSaveAs()");
    QCOMPARE(savedFile, QStringLiteral("saved.gpx"));
  }

  void gpxTrail()
  {
    const QString file = dir.filePath(QStringLiteral("trail.gpx")), empty = dir.filePath(QStringLiteral("notrack.gpx")),
                  wrong = dir.filePath(QStringLiteral("wrong.gpx"));
    QVERIFY(QFileInfo::exists(file));
    mainWindow()->trailLoadGpxFile(file, true);
    QCOMPARE(mapWidget()->getAircraftTrailSize(), 3);

    // Question if there is already one. Default answer is no.
    mainWindow()->trailLoadGpxFile(file, false);
    QVERIFY2(shownDialogTexts.join(QLatin1Char(' ')).contains(QStringLiteral("Replace the current user aircraft trail?")),
             qPrintable(shownDialogTexts.join(QLatin1Char(' '))));
    shownDialogTexts.clear();
    QVERIFY(writeFile(wrong, "no xml"));
    mainWindow()->trailLoadGpxFile(wrong, true);
    QCOMPARE(shownDialogTexts.size(), 1);
    QVERIFY(shownDialogTexts.constFirst().endsWith(QStringLiteral("is no valid GPX file.")));
    shownDialogTexts.clear();
    QVERIFY(writeFile(empty, "<?xml version=\"1.0\"?>\n<gpx version=\"1.1\"></gpx>\n"));
    mainWindow()->trailLoadGpxFile(empty, true);
    QCOMPARE(shownDialogTexts.size(), 1);
    QVERIFY(shownDialogTexts.constFirst().endsWith(QStringLiteral("does not contain track points.")));
  }

  // Map markers ===============================================================================
  static map::MapNav createNav()
  {
    map::MapNav nav;
    nav.reset();
    nav.type = map::VOR;
    nav.ident = QStringLiteral("VOA");
    nav.vorVortac = true;
    nav.vorDme = false;
    nav.magvar = 2.f;
    return nav;
  }

  static void fillMarkers(MapMarkers& markers)
  {
    map::RangeMarker range;
    range.id = markers.getNextMapMarkerId();
    range.position = Pos(10.f, 49.f, 100.f);
    range.text = QStringLiteral("Rings \u00e4 <&>");
    range.ranges = {2.5, 40., 100.};
    range.nav = createNav();
    range.attachedToNavaid = true;
    range.manualLabel = false;
    range.color = QColor(1, 2, 3);
    markers.addRangeMark(range);

    map::DistanceMarker line;
    line.id = markers.getNextMapMarkerId();
    line.from = Pos(10.f, 50.f);
    line.to = line.position = Pos(-11.f, 51.f);
    line.text = QStringLiteral("Line");
    line.nav = createNav();
    line.manualLabel = false;
    line.color = QColor(4, 5, 6);
    markers.addDistanceMark(line);

    map::HoldingMarker holding;
    holding.id = markers.getNextMapMarkerId();
    holding.position = holding.holding.position = Pos(9.f, 48.f, 7000.f);
    holding.text = QStringLiteral("Hold");
    holding.holding.name = QStringLiteral("Name");
    holding.holding.turnLeft = true;
    holding.holding.time = 1.5f;
    holding.holding.speedKts = 210.f;
    holding.holding.courseTrue = 123.f;
    holding.holding.nav = createNav();
    holding.holding.color = QColor(7, 8, 9);
    markers.addHoldingMark(holding);

    map::PatternMarker pattern;
    pattern.id = markers.getNextMapMarkerId();
    pattern.position = Pos(8.5f, 50.f, 1364.f);
    pattern.airportIdent = QStringLiteral("EDDF");
    pattern.runwayName = QStringLiteral("09");
    pattern.nav = createNav();
    pattern.color = QColor(10, 11, 12);
    pattern.turnRight = true;
    pattern.base45Degree = false;
    pattern.showEntryExit = true;
    pattern.runwayLength = 9999;
    pattern.downwindParallelDistance = 1.5f;
    pattern.finalDistance = 2.5f;
    pattern.departureDistance = 0.5f;
    pattern.courseTrue = 91.f;
    markers.addPatternMark(pattern);

    map::MsaMarker msa;
    msa.id = markers.getNextMapMarkerId();
    msa.position = msa.msa.position = Pos(12.6f, 49.6f);
    msa.msa.airportIdent = QStringLiteral("EDDM");
    msa.msa.nav = createNav();
    msa.msa.radius = 25.f;
    msa.msa.trueBearing = true;
    msa.msa.bearings = {90.f, 270.f};
    msa.msa.altitudes = {3000.f, 5000.f};
    msa.msa.geometry = LineString({Pos(12.f, 49.f), Pos(13.f, 49.f), Pos(13.f, 50.f)});
    msa.msa.labelPositions = LineString({Pos(12.5f, 49.5f), Pos(12.7f, 49.5f)});
    msa.msa.bearingEndPos = LineString({Pos(12.f, 49.5f), Pos(13.f, 49.5f)});
    markers.addMsaMark(msa);
  }

  static bool isNav(const map::MapNav& nav)
  {
    return nav.type == map::VOR && nav.ident == QStringLiteral("VOA") && nav.vorVortac && !nav.vorDme && !nav.vorTacan && !nav.vorDmeOnly &&
           nav.magvar == 2.f;
  }

  /* Empty if equal to the values above */
  static QStringList checkMarkers(const MapMarkers& markers)
  {
    if(markers.getRangeMarkers().size() != 1 || markers.getDistanceMarkers().size() != 1 || markers.getHoldingMarkers().size() != 1 ||
       markers.getPatternMarkers().size() != 1 || markers.getMsaMarkers().size() != 1)
      return {QStringLiteral("number")};
    QStringList errors;
    const auto check = [&errors](bool ok, const char *text) {
                         if(!ok)
                           errors.append(QString::fromLatin1(text));
                       };
    const map::RangeMarker& range = markers.getRangeMarkers().first();
    check(range.position == Pos(10.f, 49.f, 100.f), "range position");
    check(range.text == QStringLiteral("Rings \u00e4 <&>"), "range text");
    check(range.ranges == QList<double>({2.5, 40., 100.}), "ranges");
    check(isNav(range.nav), "range nav");
    check(range.attachedToNavaid, "range attached");
    check(!range.manualLabel, "range label");
    check(range.color == QColor(1, 2, 3), "range color");
    const map::DistanceMarker& line = markers.getDistanceMarkers().first();
    check(line.from == Pos(10.f, 50.f) && line.to == Pos(-11.f, 51.f), "line position");
    check(line.text == QStringLiteral("Line"), "line text");
    check(isNav(line.nav), "line nav");
    check(!line.manualLabel, "line label");
    check(line.color == QColor(4, 5, 6), "line color");
    const map::HoldingMarker& holding = markers.getHoldingMarkers().first();
    check(holding.position == Pos(9.f, 48.f, 7000.f) && holding.holding.position == holding.position, "holding position");
    check(holding.text == QStringLiteral("Hold") && holding.holding.name == QStringLiteral("Name"), "holding text");
    check(holding.holding.turnLeft && holding.holding.time == 1.5f && holding.holding.speedKts == 210.f && holding.holding.courseTrue == 123.f,
          "holding values");
    check(isNav(holding.holding.nav), "holding nav");
    check(holding.holding.color == QColor(7, 8, 9), "holding color");
    const map::PatternMarker& pattern = markers.getPatternMarkers().first();
    check(pattern.position == Pos(8.5f, 50.f, 1364.f), "pattern position");
    check(pattern.airportIdent == QStringLiteral("EDDF") && pattern.runwayName == QStringLiteral("09"), "pattern text");
    check(isNav(pattern.nav), "pattern nav");
    check(pattern.color == QColor(10, 11, 12), "pattern color");
    check(pattern.turnRight && !pattern.base45Degree && pattern.showEntryExit && pattern.runwayLength == 9999, "pattern flags");
    check(pattern.downwindParallelDistance == 1.5f && pattern.finalDistance == 2.5f && pattern.departureDistance == 0.5f &&
          pattern.courseTrue == 91.f, "pattern distances");
    const map::MsaMarker& msa = markers.getMsaMarkers().first();
    check(msa.position == Pos(12.6f, 49.6f) && msa.msa.position == msa.position, "MSA position");
    check(msa.msa.airportIdent == QStringLiteral("EDDM") && msa.msa.radius == 25.f && msa.msa.trueBearing, "MSA values");
    check(isNav(msa.msa.nav), "MSA nav");
    check(msa.msa.bearings == QList<float>({90.f, 270.f}) && msa.msa.altitudes == QList<float>({3000.f, 5000.f}), "MSA sectors");
    check(msa.msa.geometry.size() >= 3 && msa.msa.labelPositions.size() == 2 && msa.msa.bearingEndPos.size() == 2, "MSA geometry");
    return errors;
  }

  void markersFile()
  {
    const QString file = dir.filePath(QStringLiteral("markers.lnmmarker"));
    MapMarkers markers, restored;
    fillMarkers(markers);
    QCOMPARE(checkMarkers(markers), QStringList());
    markers.save(file, 0);
    QVERIFY(MapMarkers::isMarkersFile(file));
    QVERIFY(!MapMarkers::isMarkersFile(dir.filePath(QStringLiteral("trail.gpx"))));
    restored.restore(file);
    QCOMPARE(checkMarkers(restored).join(QStringLiteral(", ")), QString());

    // Backup
    markers.save(file, 2);
    markers.save(file, 2);
    QVERIFY(QDir(dir.path()).entryList({QStringLiteral("markers*")}, QDir::Files).size() >= 2);
  }

  /* Old settings used binary data */
  void markersSettings()
  {
    MapMarkers markers, restored;
    fillMarkers(markers);
    Settings& settings = Settings::instance();
    settings.setValueVar(lnm::MAP_RANGEMARKERS, QVariant::fromValue(QList<map::RangeMarker>({markers.getRangeMarkers().first()})));
    settings.setValueVar(lnm::MAP_DISTANCEMARKERS, QVariant::fromValue(QList<map::DistanceMarker>({markers.getDistanceMarkers().first()})));
    settings.setValueVar(lnm::MAP_PATTERNMARKERS, QVariant::fromValue(QList<map::PatternMarker>({markers.getPatternMarkers().first()})));
    settings.setValueVar(lnm::MAP_HOLDING_MARKERS, QVariant::fromValue(QList<map::HoldingMarker>({markers.getHoldingMarkers().first()})));
    settings.setValueVar(lnm::MAP_AIRPORT_MSA_MARKERS, QVariant::fromValue(QList<map::MsaMarker>({markers.getMsaMarkers().first()})));
    restored.restoreFromSettings();
    for(const QString& key : {lnm::MAP_RANGEMARKERS, lnm::MAP_DISTANCEMARKERS, lnm::MAP_PATTERNMARKERS, lnm::MAP_HOLDING_MARKERS,
                              lnm::MAP_AIRPORT_MSA_MARKERS})
      settings.remove(key);
    QCOMPARE(checkMarkers(restored).join(QStringLiteral(", ")), QString());

    // Streams used for this format
    QByteArray bytes;
    {
      QDataStream out(&bytes, QIODevice::WriteOnly);
      out << markers.getRangeMarkers().first() << markers.getDistanceMarkers().first() << markers.getPatternMarkers().first()
          << markers.getHoldingMarkers().first() << markers.getMsaMarkers().first();
    }
    map::RangeMarker range;
    map::DistanceMarker line;
    map::PatternMarker pattern;
    map::HoldingMarker holding;
    map::MsaMarker msa;
    QDataStream in(&bytes, QIODevice::ReadOnly);
    in >> range >> line >> pattern >> holding >> msa;
    QCOMPARE(in.status(), QDataStream::Ok);
    QVERIFY(in.atEnd());
    MapMarkers streamed;
    range.id = 1;
    line.id = 2;
    pattern.id = 3;
    holding.id = 4;
    msa.id = 5;
    streamed.addRangeMark(range);
    streamed.addDistanceMark(line);
    streamed.addPatternMark(pattern);
    streamed.addHoldingMark(holding);
    streamed.addMsaMark(msa);
    // Radio navaid is not a part of the old format for all types
    QCOMPARE(checkMarkers(streamed).join(QStringLiteral(", ")), QStringLiteral("range nav, range attached, range label, line nav, line label, holding text, pattern nav"));
  }

  void markersSelection()
  {
    MapMarkers *current = NavApp::getMapMarkers();
    MapMarkers markers;
    fillMarkers(markers);
    fillMarkers(*current);
    // Only range rings and patterns are added
    {
      Answer answer([](QDialog *dialog) -> bool {
        auto *choice = qobject_cast<atools::gui::ChoiceDialog *>(dialog);
        if(choice == nullptr)
          return false;
        for(int id = 0; id < 5; id++)
          choice->getButtonById(id)->setChecked(id == 0 || id == 3);
        choice->accept();
        return true;
      });
      mainWindow()->copyMarkersSelection(markers, true /* append */, false);
    }
    QCOMPARE(current->getRangeMarkers().size(), 2);
    QCOMPARE(current->getPatternMarkers().size(), 2);
    QCOMPARE(current->getDistanceMarkers().size(), 1);
    QCOMPARE(current->getHoldingMarkers().size(), 1);
    QCOMPARE(current->getMsaMarkers().size(), 1);

    // Cancel
    mainWindow()->copyMarkersSelection(markers, false, false);
    QCOMPARE(current->getRangeMarkers().size(), 2);
    // Replace without question
    mainWindow()->copyMarkersSelection(markers, false, true);
    QCOMPARE(checkMarkers(*current), QStringList());
    shownDialogTexts.clear();
    mainWindow()->copyMarkersSelection(MapMarkers(), false, false);
    QCOMPARE(shownDialogTexts, QStringList(QStringLiteral("File is valid but empty.")));
    current->clear(map::MARK_RANGE);
    QVERIFY(!current->hasRangeMarkers() && current->hasMsaMarkers());
    current->clear();
    QVERIFY(!current->hasAnyMarkers());
  }

  // Messages and folders ===============================================================================
  void resetMessages()
  {
    Settings& settings = Settings::instance();
    // All are used with "Do not show this dialog again"
    const QStringList keys({lnm::ACTIONS_SHOW_DELETE_TRAIL, lnm::ACTIONS_SHOW_QUIT, lnm::ACTIONS_SHOW_REPLACE_TRAIL,
                            lnm::ACTIONS_SHOW_DATABASE_OLD, lnm::ACTIONS_SHOW_ROUTE_ERROR, lnm::ACTIONS_SHOW_NAVDATA_WARNING,
                            lnm::ACTIONS_SHOW_TRAIL_NUM_SHOWN, lnm::ACTIONS_SHOW_OPTIONS_RELOAD_SCENERY_LIBRARY,
                            lnm::ACTIONS_SHOW_EXPORT_WRONG_DATABASE});
    for(const QString& key : keys)
      settings.setValue(key, false);
    messages::resetEssentialMessages();
    QVERIFY(settings.valueBool(lnm::ACTIONS_SHOW_DATABASE_OLD));
    QVERIFY(!settings.valueBool(lnm::ACTIONS_SHOW_QUIT));
    messages::resetAllMessages();
    QStringList missing;
    for(const QString& key : keys)
    {
      if(!settings.valueBool(key, true))
        missing.append(key);
      settings.setValue(key, true);
    }
    KNOWN_BUG("ACTIONS_SHOW_EXPORT_WRONG_DATABASE is missing in messages::resetAllMessages()");
    QCOMPARE(missing, QStringList());
  }

  void textDialog()
  {
    TextDialog dialog(mainWindow(), QStringLiteral("Title"));
    dialog.setHtmlMessage(QStringLiteral("<b>Bold</b> text"), false);
    dialog.setNotShowAgainCheckBoxVisible(true);
    dialog.setNotShowAgainCheckBoxText(QStringLiteral("Not again"));
    QVERIFY(!dialog.isNotShowAgainChecked());
    QCheckBox *box = dialog.findChild<QCheckBox *>();
    QCOMPARE(box->text(), QStringLiteral("Not again"));
    box->setChecked(true);
    QVERIFY(dialog.isNotShowAgainChecked());
    const QList<QPushButton *> buttons = dialog.findChildren<QPushButton *>();
    for(QPushButton *button : buttons)
    {
      if(button->text().contains(QStringLiteral("Clipboard")))
        button->click();
    }
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    QCOMPARE(plain(data->hasHtml() ? data->html() : data->text()), QStringLiteral("Bold text"));
  }

  void createFolders()
  {
    // Keep settings which are changed by the function
    OptionsDialog *optionsDialog = NavApp::getOptionsDialog();
    const OptionData backup = OptionData::instance();
    const RouteExportFormatMap formats(*mainWindow()->routeExport->exportFormatMap);
    Settings& settings = Settings::instance();
    const QString folder = dir.filePath(QStringLiteral("documents"));
    QDir().mkpath(folder);
    DirTool tool(mainWindow(), folder, QStringLiteral("Test"), QStringLiteral("TestDirTool"));
    bool complete = true, created = true;
    tool.runIfMissing(true /* manual */, complete, created); // Question is rejected
    QVERIFY(!complete && !created);
    QVERIFY(QDir(folder).isEmpty());
    QVERIFY(shownDialogTexts.size() == 1);
    {
      Answer answer([](QDialog *dialog) -> bool {return clickButton(dialog, QDialogButtonBox::Yes);});
      tool.runIfMissing(true, complete, created);
    }
    QVERIFY(created);
    const QString top = folder + QStringLiteral("/Test Files");
    QCOMPARE(QDir::fromNativeSeparators(tool.getApplicationDir()), top);
    QCOMPARE(QDir(top).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name),
             QStringList({"Aircraft Performance", "Airports", "Flight Plans", "GLOBE Elevation Data", "Map Markers", "Map Themes",
                          "User Airspaces", "Window Layouts"}));
    QVERIFY(QFileInfo(top + QStringLiteral("/GLOBE Elevation Data/all10")).isDir());
    QCOMPARE(QDir::fromNativeSeparators(settings.valueStr("AircraftPerformance/FileDialogDir")), top + QStringLiteral("/Aircraft Performance"));
    tool.runIfMissing(true, complete, created);
    QVERIFY(complete && !created);

    // File having the name of a folder
    QVERIFY(QDir().rmdir(top + QStringLiteral("/Airports")));
    QVERIFY(writeFile(top + QStringLiteral("/Airports"), "file"));
    QVERIFY(!tool.createAllDirs());
    QCOMPARE(tool.errors.size(), 1);
    QVERIFY(tool.errors.constFirst().endsWith(QStringLiteral("File with same name already exists.")));

    settings.remove("AircraftPerformance/FileDialogDir");
    settings.remove("WindowLayout/FileDialogDir");
    settings.remove("Map/MarkersFileDialogDir");
    OptionData::instanceInternal() = backup;
    optionsDialog->optionDataToWidgets(backup);
    *mainWindow()->routeExport->exportFormatMap = formats;
  }

  /* Text of the question and action have to fit */
  void navigraphQuestion()
  {
    DatabaseManager *manager = NavApp::getDatabaseManager();
    QAction *current = nullptr;
    for(QAction *action : {manager->navDbActionAll, manager->navDbActionMixed, manager->navDbActionOff})
    {
      if(action->isChecked())
        current = action;
    }
    QVERIFY(current != nullptr);
    // Message for this correction recommends menu item "Do not use Navigraph Database"
    navdb::Correction correction = navdb::CORRECT_XP_CYCLE_NAV_NEWER;
    manager->correctSceneryOptions(correction);
    const bool off = manager->navDbActionOff->isChecked();
    current->setChecked(true);
    manager->switchNavFromMainMenu();
    KNOWN_BUG("No. 19: \"Use Navigraph for Navaids and Procedures\" is selected instead");
    QVERIFY(off);
  }

  /* No. 37 */
  void airportTextIdent()
  {
    map::MapAirport airport;
    airport.id = 1;
    airport.ident = QStringLiteral("K1");
    airport.xplane = true; // Other simulators use only the internal ident
    airport.icao = QStringLiteral("KABC");
    airport.name = QStringLiteral("Very long name of an airport");
    airport.position = Pos(10.f, 50.f);
    QCOMPARE(map::airportText(airport, 100, true), QStringLiteral("Airport Very long name of an airport (K1, KABC)"));
    QCOMPARE(map::airportText(airport, 100, false), QStringLiteral("Airport Very long name of an airport (KABC)"));
    QVERIFY(map::airportText(airport, 10, false).size() < 30);
  }

  // Route description ===============================================================================
  void routeString_data()
  {
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("ok");
    QTest::addColumn<QString>("message");
    QTest::addColumn<QString>("plan");
    const auto row = [](const char *name, const char *text, bool ok, const char *message, const char *plan) {
                       QTest::newRow(name) << QString::fromLatin1(text) << ok << QString::fromLatin1(message) << QString::fromLatin1(plan);
                     };
    row("one airport", "EDDF", false, "Need at least departure and destination.", "");
    row("unknown departure", "XXXX WAYAA EDDM", false, "Required departure airport XXXX not found.", "");
    row("unknown destination", "EDDF WAYAA XXXX", false, "Required destination airport XXXX not found.", "");
    row("unknown waypoint", "EDDF NOTHERE EDDM", true, "Nothing found for NOTHERE. Ignoring.", "EDDF EDDM");
    row("unknown departure runway", "EDDF/18 WAYAA EDDM", true, "Runway 18 not found for departure airport EDDF. Ignoring runway.",
        "EDDF WAYAA EDDM");
    row("unknown destination runway", "EDDF WAYAA EDDM/18", true, "Runway 18 not found for destination airport EDDM. Ignoring runway.",
        "EDDF WAYAA EDDM");
    row("runway not matching SID", "EDDF/27 SIDAA WAYDD EDDM", true, "Runway 27 does not match SID SIDAA at departure airport EDDF. Ignoring runway.",
        "EDDF WAYDD EDDM");
    row("departure time", "EDDF1200 WAYAA EDDM", true, "Ignoring time specification \"1200\" for departure airport EDDF1200.", "EDDF WAYAA EDDM");
    row("plain SID", "EDDF SID WAYAA EDDM", true, "Replacing plain SID instruction with DCT (direct).", "EDDF WAYAA EDDM");
    row("plain STAR", "EDDF WAYAA STAR EDDM", true, "Replacing STAR instruction with DCT (direct).", "EDDF WAYAA EDDM");
    row("speed at waypoint", "EDDF WAYAA/N0450F350 EDDM", true,
        "Ignoring speed and altitude at waypoint WAYAA. If necessary, adjust your cruising altitude manually.", "EDDF WAYAA EDDM");
    row("no waypoint before airway", "EDDF Y163 WAYCC EDDM", true, "No waypoint before airway Y163. Ignoring flight plan segment.",
        "EDDF WAYCC EDDM");
    row("no waypoint after airway", "EDDF WAYAA Y163 EDDM", true, "No waypoint after airway Y163. Ignoring flight plan segment.",
        "EDDF WAYAA EDDM");
    row("wrong start of airway", "EDDF WAYDD Y163 WAYAA EDDM", true, "No waypoint WAYDD found at airway Y163. Ignoring flight plan segment.",
        "EDDF WAYDD WAYAA EDDM");
    row("wrong end of airway", "EDDF WAYAA Y163 WAYDD EDDM", true, "Waypoint WAYDD not found in airway Y163. Ignoring flight plan segment.",
        "EDDF WAYAA WAYDD EDDM");
    row("airway", "EDDF WAYAA Y163 WAYCC EDDM", true, "", "EDDF WAYAA WAYBB WAYCC EDDM");
    row("cruise altitude", "EDDF N0100F090 WAYAA EDDM", true, "Using cruise altitude 9,000 ft for flight plan.", "EDDF WAYAA EDDM");
    row("alternate", "EDDF WAYAA EDDM EDDN", true, "Alternate airport is EDDN.", "EDDF WAYAA EDDM EDDN");
    row("two alternates", "EDDF WAYAA EDDM EDDN EDDS", true, "Alternate airports are EDDN and EDDS.", "EDDF WAYAA EDDM EDDN EDDS");
    row("SID", "EDDF/09 SIDAA WAYDD EDDM", true, "Depart using SID SIDAA and runway 09.", "EDDF WAYDD EDDM");
    row("takeoff and landing", "EDDF/27 WAYAA EDDM/09", true, "Land at runway 09.", "EDDF WAYAA EDDM");
    row("airports", "EDDF WAYAA EDDM", true, "Flight plan from Frankfurt (EDDF) to Munich (EDDM).", "EDDF WAYAA EDDM");
    row("number of waypoints", "EDDF WAYAA EDDM", true, "Found 3 waypoints: EDDF WAYAA EDDM.", "EDDF WAYAA EDDM");
    row("coordinates", "EDDF 4930N01030E EDDM", true, "Found 3 waypoints: EDDF 4930N01030E EDDM.", "EDDF 4930N01030E EDDM");
  }

  void routeString()
  {
    QFETCH(QString, text);
    QFETCH(bool, ok);
    QFETCH(QString, message);
    QFETCH(QString, plan);
    bool result = false;
    atools::fs::pln::Flightplan flightplan;
    const QStringList messages = routeMessages(text, rs::RouteStringOption(rs::READ_ALTERNATES | rs::REPORT), &result, &flightplan);
    const QString all = messages.join(QStringLiteral(" | "));
    QVERIFY2(result == ok, qPrintable(all));
    message.replace(QStringLiteral("9,000"), QLocale().toString(9000)).replace(QChar::Nbsp, QLatin1Char(' '));
    if(message.isEmpty())
      QVERIFY2(!all.contains(QStringLiteral("gnoring")), qPrintable(all));
    else
      QVERIFY2(messages.contains(message), qPrintable(all));
    if(ok)
    {
      QStringList idents;
      for(const atools::fs::pln::FlightplanEntry& entry : std::as_const(flightplan))
        idents.append(entry.getIdent());
      QCOMPARE(idents.join(QLatin1Char(' ')), plan);
      // Procedures are not a part of the waypoint list
      QCOMPARE(flightplan.getPropertiesConst().value(atools::fs::pln::SID), text.contains(QStringLiteral("SIDAA")) ? QStringLiteral("SIDAA") :
               text.startsWith(QStringLiteral("EDDF/27")) ? QStringLiteral("EDDF27") : QString()); // Departure from runway without SID
    }
  }

  /* Used for tracks which have no airports */
  void routeStringWithoutAirports()
  {
    bool ok = false;
    atools::fs::pln::Flightplan flightplan;
    routeMessages(QStringLiteral("WAYAA WAYDD"), rs::TRACK_DEFAULTS, &ok, &flightplan);
    QVERIFY(ok);
    QCOMPARE(flightplan.size(), 2);
    QCOMPARE(flightplan.getDepartureIdent(), QStringLiteral("WAYAA"));
    QCOMPARE(flightplan.getDestinationIdent(), QStringLiteral("WAYDD"));
    const QStringList messages = routeMessages(QStringLiteral("NOTHERE WAYDD"), rs::TRACK_DEFAULTS, &ok);
    QVERIFY(!ok);
    QVERIFY2(messages.contains(QStringLiteral("First item NOTHERE not found as waypoint, VOR or NDB.")),
             qPrintable(messages.join(QStringLiteral(" | "))));
  }

  // Symbols ===============================================================================
  void symbols()
  {
    AirportQuery *query = QueryManager::instance()->getQueriesGui()->getAirportQuerySim();
    const map::MapAirport airport = query->getAirportByIdent(QStringLiteral("EDDF"));
    map::MapAirport closed = airport, water = airport, empty = airport;
    closed.flags = static_cast<map::MapAirportFlag>(airport.flags | map::AP_CLOSED);
    water.flags = static_cast<map::MapAirportFlag>(map::AP_WATER | map::AP_TOWER);
    empty.flags = map::AP_NONE;
    map::MapVor vor, vortac, dme;
    vor.vorType = vortac.vorType = dme.vorType = QStringLiteral("H");
    vor.dmeOnly = vor.hasDme = vor.tacan = vor.vortac = false;
    vortac.dmeOnly = vortac.tacan = false;
    vortac.hasDme = vortac.vortac = true;
    dme.dmeOnly = dme.hasDme = true;
    dme.tacan = dme.vortac = false;
    map::MapAirway victor, jet;
    victor.airwayTrackType = map::AIRWAY_VICTOR;
    jet.airwayTrackType = map::AIRWAY_JET;
    map::MapHelipad helipad;
    helipad.surface = QStringLiteral("C");
    helipad.helipadType = QStringLiteral("H");
    helipad.length = helipad.width = 100;
    helipad.heading = 0.f;
    helipad.closed = helipad.transparent = false;

    QHash<QString, QImage> images;
    const auto add = [&images](const char *name, const QIcon& icon) {
                       images.insert(QString::fromLatin1(name), icon.pixmap(QSize(32, 32)).toImage());
                     };
    add("airport", SymbolPainter::createAirportIcon(airport, 32));
    add("closed", SymbolPainter::createAirportIcon(closed, 32));
    add("water", SymbolPainter::createAirportIcon(water, 32));
    add("no facilities", SymbolPainter::createAirportIcon(empty, 32));
    add("VOR", SymbolPainter::createVorIcon(vor, 32, false));
    add("VORTAC", SymbolPainter::createVorIcon(vortac, 32, false));
    add("DME", SymbolPainter::createVorIcon(dme, 32, false));
    add("VOR dark", SymbolPainter::createVorIcon(vor, 32, true));
    add("NDB", SymbolPainter::createNdbIcon(32, false));
    add("victor", SymbolPainter::createAirwayIcon(victor, 32, false));
    add("jet", SymbolPainter::createAirwayIcon(jet, 32, false));
    add("waypoint", SymbolPainter::createWaypointIcon(32));
    add("red waypoint", SymbolPainter::createWaypointIcon(32, Qt::red));
    add("userpoint", SymbolPainter::createUserpointIcon(32));
    add("procedure point", SymbolPainter::createProcedurePointIcon(32));
    add("procedure preview", SymbolPainter::createProcedurePreviewIcon(Qt::green, 32));
    add("helipad", SymbolPainter::createHelipadIcon(helipad, 32));
    add("trail", SymbolPainter::createAircraftTrailIcon(32, QPen(Qt::blue, 3)));
    for(auto it = images.constBegin(); it != images.constEnd(); ++it)
    {
      QVERIFY2(!it.value().isNull() && hasDrawing(it.value()), qPrintable(it.key()));
      for(auto other = images.constBegin(); other != images.constEnd(); ++other)
        QVERIFY2(it.key() == other.key() || it.value() != other.value(), qPrintable(it.key() + QStringLiteral(" and ") + other.key()));
    }
  }

  void windBarbs_data()
  {
    QTest::addColumn<double>("wind");
    QTest::addColumn<bool>("use50");
    QTest::addColumn<QList<int> >("expected");
    QTest::newRow("4") << 4. << true << QList<int>();
    QTest::newRow("5") << 5. << true << QList<int>({5});
    QTest::newRow("15") << 15. << true << QList<int>({10, 5});
    QTest::newRow("65") << 65. << true << QList<int>({50, 10, 5});
    QTest::newRow("65 lines only") << 65. << false << QList<int>({10, 10, 10, 10, 10, 10, 5});
    QTest::newRow("120") << 120. << true << QList<int>({50, 50, 10, 10});
  }

  void windBarbs()
  {
    QFETCH(double, wind);
    QFETCH(bool, use50);
    QFETCH(QList<int>, expected);
    float length = 10.f;
    QCOMPARE(SymbolPainter().calculateWindBarbs(length, 2.f, static_cast<float>(wind), use50), expected);
    QCOMPARE(length, 10.f + expected.size() * 3.f);
  }

  /* Line points to the direction where the wind comes from */
  void windPointer()
  {
    for(int direction : {0, 90, 180, 270})
    {
      QImage image(101, 101, QImage::Format_RGB32);
      image.fill(Qt::white);
      {
        QPainter painter(&image);
        SymbolPainter().drawWindBarbs(&painter, 25.f, 0.f, direction, 50.f, 50.f, 20.f, false, false, false, false);
      }
      const QPoint offset(direction == 90 ? 15 : direction == 270 ? -15 : 0, direction == 0 ? -15 : direction == 180 ? 15 : 0);
      QVERIFY2(image.pixelColor(QPoint(50, 50) + offset) == mapcolors::weatherWindColor, qPrintable(QString::number(direction)));
      QVERIFY2(image.pixelColor(QPoint(50, 50) - offset) == QColor(Qt::white), qPrintable(QString::number(direction)));
    }
  }

  void weatherIcons()
  {
    QHash<QString, QImage> images;
    for(const char *text : {"24010KT CAVOK 15/05 Q1013", "24010KT 9999 OVC020 15/05 Q1013", "24010KT 2000 OVC006 15/05 Q1013", "24010KT 0200 OVC001 05/05 Q1013"})
    {
      atools::fs::weather::MetarParser metar(QStringLiteral("EDDF 121250Z ") + QString::fromLatin1(text));
      metar.parse();
      const QImage image = SymbolPainter::createAirportWeatherIcon(metar, 32.f).pixmap(QSize(32, 32)).toImage();
      QVERIFY2(hasDrawing(image), text);
      images.insert(QString::fromLatin1(text), image);
    }
    // VFR, MVFR, IFR and LIFR have different colors
    for(auto it = images.constBegin(); it != images.constEnd(); ++it)
    {
      for(auto other = images.constBegin(); other != images.constEnd(); ++other)
        QVERIFY2(it.key() == other.key() || it.value() != other.value(), qPrintable(it.key() + QStringLiteral(" and ") + other.key()));
    }
  }

  // Airport diagram ===============================================================================
  void airportDiagram_data()
  {
    QTest::addColumn<int>("option"); // Zero if drawn always
    QTest::addColumn<double>("lonx");
    QTest::addColumn<double>("laty");
    QTest::newRow("runway") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_RUNWAY) << 9.2262 << 48.69;
    QTest::newRow("blast pad") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_RUNWAY) << 9.1983 << 48.6901;
    QTest::newRow("overrun") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_RUNWAY) << 9.2418 << 48.6901;
    QTest::newRow("apron") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_APRON) << 9.2183 << 48.6834;
    QTest::newRow("taxiway") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_TAXI) << 9.2333 << 48.6871;
    QTest::newRow("closed taxiway") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_TAXI) << 9.2300 << 48.6830;
    QTest::newRow("gate") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_PARKING) << 9.21115 << 48.6820;
    QTest::newRow("ramp") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_PARKING) << 9.21315 << 48.6820;
    QTest::newRow("fuel") << static_cast<int>(optsd::ITEM_AIRPORT_DETAIL_PARKING) << 9.21915 << 48.6820;
  }

  /* Object disappears at its place if option is switched off and all others remain */
  void airportDiagram()
  {
    QFETCH(int, option);
    QFETCH(double, lonx);
    QFETCH(double, laty);
    QVERIFY(loadRoute(QStringLiteral("EDDF EDDM")));
    OptionData& options = OptionData::instanceInternal();
    const auto backup = options.displayOptionsAirport;
    // Names of taxiways and parking can hide other objects
    options.displayOptionsAirport = optsd::ITEM_AIRPORT_DETAIL_RUNWAY | optsd::ITEM_AIRPORT_DETAIL_TAXI |
                                    optsd::ITEM_AIRPORT_DETAIL_APRON | optsd::ITEM_AIRPORT_DETAIL_PARKING;
    showMap(Pos(9.22f, 48.687f), 3.f);
    const QImage with = mapWidget()->grab().toImage();
    options.displayOptionsAirport.setFlag(static_cast<optsd::DisplayOptionsAirport>(option), false);
    mapWidget()->update();
    const QImage without = mapWidget()->grab().toImage();
    options.displayOptionsAirport = backup;

    const double ratio = mapWidget()->devicePixelRatioF();
    const auto pixel = [ratio](const QImage& image, double x, double y) {
                         const QPoint point = (QPointF(mapWidget()->getScreenPoint(Pos(x, y))) * ratio).toPoint();
                         return image.rect().contains(point) ? image.pixelColor(point) : QColor();
                       };
    QVERIFY2(pixel(with, lonx, laty).isValid(), "outside");
    QVERIFY2(pixel(with, lonx, laty) != pixel(without, lonx, laty), qPrintable(pixel(with, lonx, laty).name()));
    // Place without any object
    QCOMPARE(pixel(with, 9.2262, 48.6795), pixel(without, 9.2262, 48.6795));
  }

  /* Taxiway and parking names, tower, etc. */
  void airportDiagramTexts()
  {
    OptionData& options = OptionData::instanceInternal();
    const auto backup = options.displayOptionsAirport;
    for(const optsd::DisplayOptionsAirport option : {optsd::ITEM_AIRPORT_DETAIL_TAXI_NAME, optsd::ITEM_AIRPORT_DETAIL_TAXI_LINE})
    {
      options.displayOptionsAirport = optsd::ITEM_AIRPORT_DETAIL_RUNWAY | optsd::ITEM_AIRPORT_DETAIL_TAXI | option;
      showMap(Pos(9.22f, 48.687f), 1.5f);
      const QImage with = mapWidget()->grab().toImage();
      options.displayOptionsAirport.setFlag(option, false);
      mapWidget()->update();
      const QImage without = mapWidget()->grab().toImage();
      options.displayOptionsAirport = backup;
      QVERIFY2(with != without, qPrintable(QString::number(static_cast<int>(option))));
    }
  }

private:
  bool prepareProfile()
  {
    if(!loadRoute(QStringLiteral("EDDF WAYAA WAYDD EDDM")))
      return false;
    ui->dockWidgetProfile->show();
    ui->dockWidgetProfile->raise();
    ProfileWidget *profile = mainWindow()->profileWidget;
    QTest::qWait(100);
    // Elevation is calculated in background and the profile shows the previous flight plan until this is done
    profile->preRouteCalc();
    profile->waypointX.clear();
    profile->updateTimeout();
    if(!QTest::qWaitFor([profile]() {
      return profile->widgetVisible && profile->hasValidRouteForDisplay() && profile->waypointX.size() >= 4;
    }, 20000))
      return false;
    QTest::qWait(300);
    profile->scrollArea->expandWidget();
    profile->repaint();
    return profile->waypointX.size() >= 4;
  }

};

QObject *createWindowTest()
{
  return new WindowTest;
}

#include "windowtest.moc"
