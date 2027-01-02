/*****************************************************************************
* Tests the options dialog: every single option is changed, read back, saved and restored. Also tests buttons, messages
* and the effect of units, text sizes and colors.
*
* Uses the scenery library which is created by run_guitest.py for the scenario "options".
*****************************************************************************/

#include "bugtest.h"

// Has to be included before all other atools headers
#include "fs/db/databasemeta.h"

#include "app/navapp.h"
#include "common/constants.h"
#include "common/unit.h"
#include "gui/listwidgetindex.h"
#include "gui/mainwindow.h"
#include "mapgui/mapthemehandler.h"
#include "mapgui/mapwidget.h"
#include "options/optiondata.h"
#include "options/optionsdialog.h"
#include "perf/aircraftperfcontroller.h"
#include "query/airportquery.h"
#include "query/querymanager.h"
#include "route/routecontroller.h"
#include "settings/settings.h"
#include "ui_mainwindow.h"
#include "ui_optionsdialog.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::geo::Pos;
using atools::settings::Settings;

namespace {

/* Widgets which are not part of the options or are saved separately */
const QSet<QString> NO_OPTIONS({"lineEditOptionSearch", "lineEditOptionsGuiFont", "lineEditOptionsDisplayFont", "lineEditOptionsProfileFont",
                                "comboBoxOptionsGuiLanguage"});

OptionsDialog *options()
{
  return NavApp::getOptionsDialog();
}

/* Current state of a widget */
QVariant valueOf(const QWidget *widget)
{
  if(const QAbstractButton *button = qobject_cast<const QAbstractButton *>(widget))
    return button->isChecked();
  if(const QSpinBox *spin = qobject_cast<const QSpinBox *>(widget))
    return spin->value();
  if(const QDoubleSpinBox *spin = qobject_cast<const QDoubleSpinBox *>(widget))
    return spin->value();
  if(const QComboBox *combo = qobject_cast<const QComboBox *>(widget))
    return combo->currentIndex();
  if(const QLineEdit *edit = qobject_cast<const QLineEdit *>(widget))
    return edit->text();
  return QVariant();
}

void setValue(QWidget *widget, const QVariant& value)
{
  if(QAbstractButton *button = qobject_cast<QAbstractButton *>(widget))
    button->setChecked(value.toBool());
  else if(QSpinBox *spin = qobject_cast<QSpinBox *>(widget))
    spin->setValue(value.toInt());
  else if(QDoubleSpinBox *doubleSpin = qobject_cast<QDoubleSpinBox *>(widget))
    doubleSpin->setValue(value.toDouble());
  else if(QComboBox *combo = qobject_cast<QComboBox *>(widget))
    combo->setCurrentIndex(value.toInt());
  else if(QLineEdit *edit = qobject_cast<QLineEdit *>(widget))
    edit->setText(value.toString());
}

/* A value which is different to the current one */
QVariant otherValue(const QWidget *widget)
{
  if(const QAbstractButton *button = qobject_cast<const QAbstractButton *>(widget))
    return !button->isChecked();
  if(const QSpinBox *spin = qobject_cast<const QSpinBox *>(widget))
    return spin->value() < spin->maximum() ? spin->value() + 1 : spin->value() - 1;
  if(const QDoubleSpinBox *spin = qobject_cast<const QDoubleSpinBox *>(widget))
    return spin->value() + 1. < spin->maximum() ? spin->value() + 1. : spin->value() - 1.;
  if(const QComboBox *combo = qobject_cast<const QComboBox *>(widget))
    return (combo->currentIndex() + 1) % combo->count();
  return QStringLiteral("changed");
}

QList<QWidget *> optionWidgets()
{
  QList<QWidget *> result;
  const QList<QWidget *> children = options()->findChildren<QWidget *>();
  for(QWidget *widget : children)
  {
    const QString name = widget->objectName();
    if(!name.isEmpty() && !name.startsWith(QStringLiteral("qt_")) && !NO_OPTIONS.contains(name) &&
       (qobject_cast<QCheckBox *>(widget) != nullptr || qobject_cast<QRadioButton *>(widget) != nullptr ||
        qobject_cast<QAbstractSpinBox *>(widget) != nullptr || qobject_cast<QComboBox *>(widget) != nullptr ||
        qobject_cast<QLineEdit *>(widget) != nullptr))
      result.append(widget);
  }
  return result;
}

/* All check boxes of the tree views for map labels */
QList<QTreeWidgetItem *> optionItems()
{
  QList<QTreeWidgetItem *> result;
  for(QTreeWidget *tree : {options()->ui->treeWidgetOptionsDisplayTextOptionsAirport, options()->ui->treeWidgetOptionsDisplayTextOptions})
  {
    for(QTreeWidgetItemIterator it(tree); *it != nullptr; ++it)
    {
      if((*it)->childCount() == 0)
        result.append(*it);
    }
  }
  return result;
}

OptionData readWidgets()
{
  OptionData data;
  options()->widgetsToOptionData(data);
  return data;
}

/* Removes all formatting */
QString plain(const QString& html)
{
  QTextDocument document;
  document.setHtml(html);
  return document.toPlainText().replace(QChar::Nbsp, QLatin1Char(' ')).simplified();
}

QString simple(QString text)
{
  return text.replace(QChar::Nbsp, QLatin1Char(' ')).replace(QChar(0x202f), QLatin1Char(' ')).simplified();
}

RouteController *routeController()
{
  return NavApp::getRouteController();
}

/* Number of pixels on map having color */
int countPixels(const QColor& color)
{
  MapWidget *map = NavApp::getMapWidgetGui();
  map->update();
  QCoreApplication::processEvents();
  const QImage image = map->grab().toImage().convertToFormat(QImage::Format_RGB32);
  int count = 0;
  for(int y = 0; y < image.height(); y++)
  {
    for(int x = 0; x < image.width(); x++)
      count += image.pixel(x, y) == color.rgb();
  }
  return count;
}

} // namespace

// ==============================================================================================
class OptionTest :
  public QObject
{
  Q_OBJECT

private:
  Ui::OptionsDialog *ui = nullptr;
  OptionData startData;
  QTemporaryDir dir;

  QMessageBox::StandardButton messageButton = QMessageBox::NoButton; // Answer for next message boxes
  std::function<bool(QDialog *)> otherAnswer; // For all other dialogs

  void click(QDialogButtonBox::StandardButton button, QMessageBox::StandardButton answer = QMessageBox::NoButton)
  {
    messageButton = answer;
    shownDialogTexts.clear();
    options()->buttonBoxClicked(ui->buttonBoxOptions->button(button));
    // Changed signal is queued partially
    QCoreApplication::processEvents();
    shownDialogTexts.removeAll(options()->windowTitle());
    messageButton = QMessageBox::NoButton;
  }

  void showOptions(const OptionData& data)
  {
    options()->optionDataToWidgets(data);
    // Not done by the program, see KNOWN_BUG in value()
    ui->checkBoxOptionsMapClickUserAircraft->setChecked(data.displayClickOptions.testFlag(optsd::CLICK_AIRCRAFT_USER));
    ui->checkBoxOptionsMapClickAiAircraft->setChecked(data.displayClickOptions.testFlag(optsd::CLICK_AIRCRAFT_AI));
  }

  void open()
  {
    if(!options()->isVisible())
      options()->show();
  }

  /* Folder or file dialog selects path */
  void selectPath(const QString& path)
  {
    otherAnswer = [path](QDialog *dialog) -> bool {
                    QFileDialog *files = qobject_cast<QFileDialog *>(dialog);
                    if(files == nullptr)
                      return false;
                    const QFileInfo info(path);
                    files->setDirectory(info.isDir() ? info.absoluteFilePath() : info.absolutePath());
                    // List of files is loaded in background
                    files->findChild<QLineEdit *>()->setText(info.isDir() ? QString() : info.absoluteFilePath());
                    files->QDialog::accept();
                    return true;
                  };
  }

  QString createFile(const QString& name, const QByteArray& content = QByteArrayLiteral("test"))
  {
    const QString path = dir.filePath(name);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if(file.open(QIODevice::WriteOnly))
      file.write(content);
    return path;
  }

private slots:
  void initTestCase()
  {
    ui = options()->ui;
    // Keys are loaded when showing the dialog
    OptionData::instanceInternal().mapThemeKeys = NavApp::getMapThemeHandler()->getMapThemeKeys();
    startData = OptionData::instance();
    QVERIFY(!startData.mapThemeKeys.isEmpty());
    dialogAnswer = [this](QDialog *dialog) -> bool {
                     if(dialog == options())
                       return true; // Leave open
                     QMessageBox *box = qobject_cast<QMessageBox *>(dialog);
                     if(box != nullptr && box->text().contains(QStringLiteral("Error downloading or reading wind data")))
                     {
                       // Changed addresses are used by a timer which can show this message at any time later
                       shownDialogTexts.removeLast();
                       if(box->icon() == QMessageBox::Critical)
                         shownErrorTexts.removeLast();
                       return false;
                     }
                     if(box != nullptr && box->button(messageButton) != nullptr)
                     {
                       box->button(messageButton)->click();
                       return true;
                     }
                     return otherAnswer ? otherAnswer(dialog) : false;
                   };
  }

  void init()
  {
    otherAnswer = nullptr;
    messageButton = QMessageBox::NoButton;
    OptionData::instanceInternal() = startData;
    showOptions(startData);
    *options()->savedOptionData = startData;
    shownDialogTexts.clear();
  }

  void cleanup()
  {
    if(options()->isVisible())
      click(QDialogButtonBox::Close, QMessageBox::No);
    QVERIFY(!options()->isVisible());
    if(OptionData::instance() != startData)
    {
      OptionData::instanceInternal() = startData;
      options()->optionDataToWidgets(startData);
      emit options()->optionsChanged(optc::OPTION_CHANGE_ALL);
    }
  }

  void cleanupTestCase()
  {
    dialogAnswer = nullptr;
  }

  // Values ===============================================================================
  void value_data()
  {
    QTest::addColumn<QString>("name");
    const QList<QWidget *> widgets = optionWidgets();
    QVERIFY2(widgets.size() > 200, qPrintable(QString::number(widgets.size())));
    for(const QWidget *widget : widgets)
      QTest::newRow(qPrintable(widget->objectName())) << widget->objectName();
  }

  /* Change of a single widget is noticed, passed to the program and shown again */
  void value()
  {
    QFETCH(QString, name);
    QWidget *widget = options()->findChild<QWidget *>(name);
    const OptionData before = readWidgets();
    const QVariant oldValue = valueOf(widget);
    // One radio button is always on
    if(qobject_cast<QRadioButton *>(widget) != nullptr && oldValue.toBool())
    {
      QRadioButton *other = nullptr;
      const QList<QRadioButton *> buttons = widget->parentWidget()->findChildren<QRadioButton *>(Qt::FindDirectChildrenOnly);
      for(QRadioButton *button : buttons)
      {
        if(button != widget)
          other = button;
      }
      QVERIFY(other != nullptr);
      other->setChecked(true);
      QVERIFY(!valueOf(widget).toBool());
    }
    else
      setValue(widget, otherValue(widget));
    const QVariant newValue = valueOf(widget);
    QVERIFY2(newValue != oldValue, qPrintable(oldValue.toString()));

    const OptionData changed = readWidgets();
    QVERIFY(changed != before);

    // Undo and restore from data
    options()->optionDataToWidgets(before);
    if(name == QLatin1String("checkBoxOptionsMapClickUserAircraft") || name == QLatin1String("checkBoxOptionsMapClickAiAircraft"))
      KNOWN_BUG("Aircraft click options are not updated from options");
    QCOMPARE(valueOf(widget), oldValue);
    setValue(widget, oldValue);
    options()->optionDataToWidgets(changed);
    if(name == QLatin1String("checkBoxOptionsMapClickUserAircraft") || name == QLatin1String("checkBoxOptionsMapClickAiAircraft"))
      KNOWN_BUG("Aircraft click options are not updated from options");
    QCOMPARE(valueOf(widget), newValue);
    setValue(widget, oldValue);
  }

  /* As above for all check boxes in tree views */
  void labels()
  {
    const QList<QTreeWidgetItem *> items = optionItems();
    QVERIFY2(items.size() > 40, qPrintable(QString::number(items.size())));
    const OptionData before = readWidgets();
    QStringList errors;
    for(QTreeWidgetItem *item : items)
    {
      const Qt::CheckState oldState = item->checkState(0), newState = oldState == Qt::Checked ? Qt::Unchecked : Qt::Checked;
      const QString text = (item->parent() != nullptr ? item->parent()->text(0) + QStringLiteral(" > ") : QString()) + item->text(0);
      item->setCheckState(0, newState);
      const OptionData changed = readWidgets();
      if(changed == before)
        errors.append(text + QStringLiteral(" not read"));
      options()->optionDataToWidgets(before);
      if(item->checkState(0) != oldState)
        errors.append(text + QStringLiteral(" not reset"));
      options()->optionDataToWidgets(changed);
      if(item->checkState(0) != newState)
        errors.append(text + QStringLiteral(" not set"));
      options()->optionDataToWidgets(before);
      QCOMPARE(readWidgets() == before, true);
    }
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QStringLiteral(" | "))));
  }

  /* Table shows a message if there are no map themes needing a key. The program crashes when reading this table. */
  void noMapThemeKeys()
  {
    OptionData data = startData;
    data.mapThemeKeys.clear();
    options()->optionDataToWidgets(data);
    QCOMPARE(ui->tableWidgetOptionsMapKeys->rowCount(), 1); // Message

    // Set GUITEST_CRASHING=1 to run this. Program crashes as long as the bug is not fixed
    const bool run = qEnvironmentVariableIntValue("GUITEST_CRASHING") == 1;
    KNOWN_BUG("Missing column is read in OptionsDialog::widgetToMapThemeKeys()");
    QVERIFY(run && readWidgets().mapThemeKeys.isEmpty());
  }

  /* Change everything at once and simulate a restart */
  void restart()
  {
    QHash<QString, QVariant> expected;
    const QList<QWidget *> widgets = optionWidgets();
    for(QWidget *widget : widgets)
      setValue(widget, otherValue(widget));
    const QList<QTreeWidgetItem *> items = optionItems();
    QList<Qt::CheckState> states;
    for(QTreeWidgetItem *item : items)
    {
      item->setCheckState(0, item->checkState(0) == Qt::Checked ? Qt::Unchecked : Qt::Checked);
      states.append(item->checkState(0));
    }
    // Other widgets can depend on each other
    for(const QWidget *widget : widgets)
      expected.insert(widget->objectName(), valueOf(widget));
    options()->flightplanColor = QColor(1, 2, 3);
    options()->trailColor = QColor(4, 5, 6);
    options()->highlightProfileColor = QColor(7, 8, 9);
    options()->addDatabaseTableItem(ui->tableWidgetOptionsDatabaseInclude, dir.filePath(QStringLiteral("include")));

    options()->widgetsToOptionData(OptionData::instanceInternal());
    const OptionData changed = OptionData::instance();
    options()->saveState();

    // Back to old values
    showOptions(startData);
    ui->tableWidgetOptionsDatabaseInclude->setRowCount(0);
    options()->restoreState();
    QStringList errors;
    for(const QWidget *widget : widgets)
    {
      if(valueOf(widget) != expected.value(widget->objectName()))
        errors.append(QStringLiteral("%1 %2 instead of %3").arg(widget->objectName(), valueOf(widget).toString(),
                                                                expected.value(widget->objectName()).toString()));
    }
    for(int i = 0; i < items.size(); i++)
    {
      if(items.at(i)->checkState(0) != states.at(i))
        errors.append(items.at(i)->text(0));
    }
    const bool equal = OptionData::instance() == changed;
    const QColor color = OptionData::instance().getFlightplanColor(), trailColor = OptionData::instance().getTrailColor();
    const QStringList include = OptionData::instance().getDatabaseInclude();

    ui->tableWidgetOptionsDatabaseInclude->setRowCount(0);
    OptionData::instanceInternal() = startData;
    showOptions(startData);
    options()->saveState();
    options()->restoreState();
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QStringLiteral(" | "))));
    QCOMPARE(color, QColor(1, 2, 3));
    QCOMPARE(trailColor, QColor(4, 5, 6));
    QCOMPARE(include, QStringList(QDir::toNativeSeparators(dir.filePath(QStringLiteral("include")))));
    QVERIFY(equal);
  }

  // Buttons ===============================================================================
  void closeWithoutChange()
  {
    open();
    click(QDialogButtonBox::Close);
    QVERIFY(!options()->isVisible());
    QVERIFY2(shownDialogTexts.isEmpty(), qPrintable(shownDialogTexts.join(QStringLiteral(" | "))));
  }

  void closeWithChange()
  {
    const int size = startData.getGuiInfoTextSize();
    open();
    ui->spinBoxOptionsGuiInfoText->setValue(size + 10);

    // Keeps dialog open
    click(QDialogButtonBox::Close, QMessageBox::Cancel);
    QCOMPARE(shownDialogTexts, QStringList(QStringLiteral("Apply option changes?")));
    QVERIFY(options()->isVisible());
    QCOMPARE(ui->spinBoxOptionsGuiInfoText->value(), size + 10);
    QCOMPARE(OptionData::instance().getGuiInfoTextSize(), size);

    // Reject change
    click(QDialogButtonBox::Close, QMessageBox::No);
    QVERIFY(!options()->isVisible());
    QCOMPARE(OptionData::instance().getGuiInfoTextSize(), size);
    open();
    QCOMPARE(ui->spinBoxOptionsGuiInfoText->value(), size);

    // Use change
    ui->spinBoxOptionsGuiInfoText->setValue(size + 10);
    click(QDialogButtonBox::Close, QMessageBox::Yes);
    QVERIFY(!options()->isVisible());
    QCOMPARE(OptionData::instance().getGuiInfoTextSize(), size + 10);
    open();
    QCOMPARE(ui->spinBoxOptionsGuiInfoText->value(), size + 10);
  }

  /* A rejected change of these options must not show up again */
  void rejectAircraftClick()
  {
    open();
    const bool state = ui->checkBoxOptionsMapClickUserAircraft->isChecked();
    ui->checkBoxOptionsMapClickUserAircraft->setChecked(!state);
    click(QDialogButtonBox::Close, QMessageBox::No);
    open();
    KNOWN_BUG("Aircraft click options are not updated from options");
    QCOMPARE(ui->checkBoxOptionsMapClickUserAircraft->isChecked(), state);
    ui->checkBoxOptionsMapClickUserAircraft->setChecked(state);
  }

  /* Nothing is asked for changes which were already applied */
  void closeAfterApply()
  {
    const int size = startData.getGuiInfoTextSize();
    open();
    ui->spinBoxOptionsGuiInfoText->setValue(size + 10);
    click(QDialogButtonBox::Apply);
    QVERIFY(shownDialogTexts.isEmpty());
    QCOMPARE(OptionData::instance().getGuiInfoTextSize(), size + 10);
    click(QDialogButtonBox::Close, QMessageBox::No);
    QVERIFY(shownDialogTexts.isEmpty());
    QVERIFY(!options()->isVisible());
    QCOMPARE(OptionData::instance().getGuiInfoTextSize(), size + 10);
  }

  void resetButton()
  {
    open();
    const int size = startData.getGuiInfoTextSize();
    ui->spinBoxOptionsGuiInfoText->setValue(size + 10);
    options()->flightplanColor = QColor(1, 2, 3);
    click(QDialogButtonBox::Reset, QMessageBox::No);
    QCOMPARE(shownDialogTexts, QStringList(QStringLiteral("Reset all option changes?")));
    QCOMPARE(ui->spinBoxOptionsGuiInfoText->value(), size + 10);
    click(QDialogButtonBox::Reset, QMessageBox::Yes);
    QCOMPARE(ui->spinBoxOptionsGuiInfoText->value(), size);
    QCOMPARE(options()->flightplanColor, startData.getFlightplanColor());
    QVERIFY(options()->isVisible());
  }

  void defaultsButton()
  {
    open();
    const OptionData defaults;
    ui->spinBoxOptionsGuiInfoText->setValue(defaults.getGuiInfoTextSize() + 30);
    ui->comboBoxOptionsUnitDistance->setCurrentIndex(1);
    ui->lineEditOptionsWeatherNoaaStationsUrl->setText(QStringLiteral("changed"));
    options()->mapFont = options()->profileFont = options()->guiFont = QFont(QStringLiteral("Courier New"), 20).toString();
    options()->trailColor = QColor(1, 2, 3);
    click(QDialogButtonBox::RestoreDefaults, QMessageBox::Yes);
    QCOMPARE(shownDialogTexts, QStringList(QStringLiteral("Reset all options back to default?")));
    QCOMPARE(ui->spinBoxOptionsGuiInfoText->value(), defaults.getGuiInfoTextSize());
    QCOMPARE(ui->comboBoxOptionsUnitDistance->currentIndex(), 0);
    QCOMPARE(ui->lineEditOptionsWeatherNoaaStationsUrl->text(), OptionData::WEATHER_NOAA_DEFAULT_URL);
    QCOMPARE(options()->trailColor, defaults.getTrailColor());
    QCOMPARE(options()->mapFont, QString());
    QCOMPARE(options()->profileFont, QString());
    QCOMPARE(options()->guiFont, QString());
    // Nothing is used until confirmed
    QCOMPARE(OptionData::instance().getGuiInfoTextSize(), startData.getGuiInfoTextSize());
  }

  // Effects ===============================================================================
  void units_data()
  {
    QTest::addColumn<QString>("widget");
    QTest::addColumn<int>("index");
    QTest::addColumn<QString>("value");
    QTest::addColumn<QString>("expected");
    // 100 NM, ft, kts, 1000 fpm, lbs or gal
    const auto row = [](const char *widget, int index, const char *value, const QString& expected) {
                       QTest::addRow("%s %d", value, index) << QString::fromLatin1(widget) << index << QString::fromLatin1(value) << expected;
                     };
    row("comboBoxOptionsUnitDistance", 0, "distance", QStringLiteral("100 NM"));
    row("comboBoxOptionsUnitDistance", 1, "distance", QStringLiteral("185 km"));
    row("comboBoxOptionsUnitDistance", 2, "distance", QStringLiteral("115 mi"));
    row("comboBoxOptionsUnitShortDistance", 0, "short", QStringLiteral("100 ft"));
    row("comboBoxOptionsUnitShortDistance", 1, "short", QStringLiteral("30 m"));
    row("comboBoxOptionsUnitAlt", 0, "altitude", QStringLiteral("10,000 ft"));
    row("comboBoxOptionsUnitAlt", 1, "altitude", QStringLiteral("3,048 m"));
    row("comboBoxOptionsUnitSpeed", 0, "speed", QStringLiteral("100 kts"));
    row("comboBoxOptionsUnitSpeed", 1, "speed", QStringLiteral("185 km/h"));
    row("comboBoxOptionsUnitSpeed", 2, "speed", QStringLiteral("115 mph"));
    row("comboBoxOptionsUnitVertSpeed", 0, "vertical", QStringLiteral("1,000 fpm"));
    row("comboBoxOptionsUnitVertSpeed", 1, "vertical", QStringLiteral("5.08 m/s"));
    row("comboBoxOptionsUnitFuelWeight", 0, "weight", QStringLiteral("100 lbs"));
    row("comboBoxOptionsUnitFuelWeight", 1, "weight", QStringLiteral("45 kg"));
    row("comboBoxOptionsUnitFuelWeight", 0, "volume", QStringLiteral("100 gal"));
    row("comboBoxOptionsUnitFuelWeight", 1, "volume", QStringLiteral("379 l"));
    row("comboBoxOptionsUnitCoords", 1, "coordinates", QStringLiteral("50.5000\u00b0 N 8.2500\u00b0 W"));
    row("comboBoxOptionsUnitCoords", 3, "coordinates", QStringLiteral("50.5 -8.25"));
    row("comboBoxOptionsUnitCoords", 4, "coordinates", QStringLiteral("-8.25 50.5"));
  }

  void units()
  {
    QFETCH(QString, widget);
    QFETCH(int, index);
    QFETCH(QString, value);
    QFETCH(QString, expected);
    open();
    options()->findChild<QComboBox *>(widget)->setCurrentIndex(index);
    click(QDialogButtonBox::Apply);
    QString text;
    if(value == QLatin1String("distance"))
      text = Unit::distNm(100.f);
    else if(value == QLatin1String("short"))
      text = Unit::distShortFeet(100.f);
    else if(value == QLatin1String("altitude"))
      text = Unit::altFeet(10000.f);
    else if(value == QLatin1String("speed"))
      text = Unit::speedKts(100.f);
    else if(value == QLatin1String("vertical"))
      text = Unit::speedVertFpm(1000.f);
    else if(value == QLatin1String("weight"))
      text = Unit::weightLbs(100.f);
    else if(value == QLatin1String("volume"))
      text = Unit::volGallon(100.f);
    else if(value == QLatin1String("coordinates"))
      text = Unit::coords(Pos(-8.25f, 50.5f));
    // Test program can use other separators than the ones above
    expected.replace(QLatin1Char('.'), QLatin1Char('#')).replace(QStringLiteral(","), QLocale().groupSeparator()).
    replace(QStringLiteral("#"), QLocale().decimalPoint());
    QCOMPARE(simple(text), simple(expected));
  }

  /* Units are used in all windows after pressing "Apply" */
  void unitsInWindows()
  {
    Ui::MainWindow *mainUi = NavApp::getMainUi();
    routeController()->loadFlightplanRouteStrCmdOrDataExchange(QStringLiteral("EDDF EDDM"));
    open();
    ui->comboBoxOptionsUnitDistance->setCurrentIndex(1);
    ui->comboBoxOptionsUnitAlt->setCurrentIndex(1);
    click(QDialogButtonBox::Apply);
    QCOMPARE(ui->doubleSpinBoxOptionsMapZoomShowMap->suffix().trimmed(), QStringLiteral("km"));
    QCOMPARE(ui->spinBoxOptionsRouteGroundBuffer->suffix().trimmed(), QStringLiteral("m"));
    QCOMPARE(mainUi->spinBoxRouteAlt->suffix().trimmed(), QStringLiteral("m"));
    QStringList headers;
    const QAbstractItemModel *model = mainUi->tableViewRoute->model();
    for(int i = 0; i < model->columnCount(); i++)
      headers.append(model->headerData(i, Qt::Horizontal).toString().simplified());
    QVERIFY2(headers.contains(QStringLiteral("Distance km")), qPrintable(headers.join(QStringLiteral(" | "))));
    QVERIFY(mainUi->labelRouteInfo->text().contains(QStringLiteral("km")));
    // Value is not changed according to help text
    QCOMPARE(ui->doubleSpinBoxOptionsMapZoomShowMap->value(), static_cast<double>(startData.getMapZoomShowClick()));
  }

  void zoomDistance()
  {
    // Zoom distance is used in the selected unit
    MapWidget *map = NavApp::getMapWidgetGui();
    open();
    ui->comboBoxOptionsUnitDistance->setCurrentIndex(1);
    ui->doubleSpinBoxOptionsMapZoomShowMap->setValue(100.);
    ui->checkBoxOptionsMapZoomAvoidBlurred->setChecked(false);
    click(QDialogButtonBox::Apply);
    map->showPos(Pos(10.f, 50.f), 0.f, true /* doubleClick */);
    // Marble allows only integer zoom values
    QVERIFY2(std::abs(map->distance() - 100.) < 1.5, qPrintable(QString::number(map->distance())));
  }

  void textSize_data()
  {
    QTest::addColumn<QString>("option");
    QTest::addColumn<QString>("widget");
    QTest::newRow("flight plan table") << "spinBoxOptionsGuiRouteText" << "tableViewRoute";
    QTest::newRow("search table") << "spinBoxOptionsGuiSearchText" << "tableViewAirportSearch";
    QTest::newRow("airport information") << "spinBoxOptionsGuiInfoText" << "textBrowserAirportInfo";
    QTest::newRow("aircraft information") << "spinBoxOptionsGuiSimInfoText" << "textBrowserAircraftInfo";
    QTest::newRow("performance report") << "spinBoxOptionsGuiAircraftPerf" << "textBrowserAircraftPerformanceReport";
    QTest::newRow("flight plan header") << "spinBoxOptionsGuiRouteInfoText" << "labelRouteInfo";
    QTest::newRow("remarks") << "spinBoxOptionsGuiRouteRemarksText" << "plainTextEditRouteRemarks";
  }

  void textSize()
  {
    QFETCH(QString, option);
    QFETCH(QString, widget);
    const QWidget *view = NavApp::getMainWindow()->findChild<QWidget *>(widget);
    QVERIFY(view != nullptr);
    QSpinBox *spin = options()->findChild<QSpinBox *>(option);
    open();
    QList<double> sizes;
    for(int percent : {100, 200})
    {
      spin->setValue(percent);
      QCOMPARE(spin->value(), percent);
      click(QDialogButtonBox::Apply);
      sizes.append(view->font().pointSizeF());
    }
    QVERIFY2(std::abs(sizes.at(1) / sizes.at(0) - 2.) < 0.1,
             qPrintable(QStringLiteral("%1 %2").arg(sizes.at(0)).arg(sizes.at(1))));
  }

  /* Color is selected in a dialog and used for the flight plan line on map */
  void flightplanColor()
  {
    const QColor color(12, 234, 56);
    routeController()->loadFlightplanRouteStrCmdOrDataExchange(QStringLiteral("EDDF EDDM"));
    MapWidget *map = NavApp::getMapWidgetGui();
    map->centerPosOnMap(Pos(10.2f, 49.2f));
    map->setDistanceToMap(300.f, false);
    QCoreApplication::processEvents();
    QCOMPARE(countPixels(color), 0);

    otherAnswer = [&color](QDialog *dialog) -> bool {
                    QColorDialog *colors = qobject_cast<QColorDialog *>(dialog);
                    if(colors == nullptr)
                      return false;
                    colors->setCurrentColor(color);
                    colors->accept();
                    return true;
                  };
    open();
    ui->checkBoxOptionsMapFlightplanTransparent->setChecked(false);
    ui->pushButtonOptionsDisplayFlightplanColor->click();
    QCOMPARE(options()->flightplanColor, color);
    click(QDialogButtonBox::Apply);
    const int thin = countPixels(color);
    QVERIFY2(thin > 200, qPrintable(QString::number(thin)));

    // Double thickness
    ui->spinBoxOptionsDisplayThicknessFlightplan->setValue(ui->spinBoxOptionsDisplayThicknessFlightplan->value() * 2);
    click(QDialogButtonBox::Apply);
    const int thick = countPixels(color);
    QVERIFY2(thick > thin * 3 / 2, qPrintable(QStringLiteral("%1 %2").arg(thin).arg(thick)));

    // Cancel in color dialog keeps color
    otherAnswer = nullptr;
    ui->pushButtonOptionsDisplayFlightplanColor->click();
    QCOMPARE(options()->flightplanColor, color);
  }

  void colorButtons()
  {
    int number = 0;
    otherAnswer = [&number](QDialog *dialog) -> bool {
                    QColorDialog *colors = qobject_cast<QColorDialog *>(dialog);
                    if(colors == nullptr)
                      return false;
                    colors->setCurrentColor(QColor(number, 100, 200));
                    colors->accept();
                    return true;
                  };
    open();
    const QList<std::pair<QPushButton *, QColor *> > buttons({
      {ui->pushButtonOptionsDisplayFlightplanColor, &options()->flightplanColor},
      {ui->pushButtonOptionsDisplayFlightplanOutlineColor, &options()->flightplanOutlineColor},
      {ui->pushButtonOptionsDisplayFlightplanProcedureColor, &options()->flightplanProcedureColor},
      {ui->pushButtonOptionsDisplayFlightplanActiveColor, &options()->flightplanActiveColor},
      {ui->pushButtonOptionsDisplayFlightplanPassedColor, &options()->flightplanPassedColor},
      {ui->pushButtonOptionsDisplayTrailColor, &options()->trailColor},
      {ui->pushButtonOptionsMapHighlightFlightPlanColor, &options()->highlightFlightplanColor},
      {ui->pushButtonOptionsMapHighlightSearchColor, &options()->highlightSearchColor},
      {ui->pushButtonOptionsMapHighlightProfileColor, &options()->highlightProfileColor}});
    ui->checkBoxOptionsMapFlightplanDimPassed->setChecked(true);
    ui->checkBoxOptionsMapFlightplanHighlightActive->setChecked(true);
    options()->updateFlightplanColorWidgets();
    for(const auto& [button, color] : buttons)
    {
      number++;
      // Buttons can be disabled by other options
      const bool enabled = button->isEnabled();
      button->setEnabled(true);
      button->click();
      button->setEnabled(enabled);
      QVERIFY2(*color == QColor(number, 100, 200), qPrintable(button->objectName()));
    }
    const OptionData data = readWidgets();
    QCOMPARE(data.getFlightplanColor(), QColor(1, 100, 200));
    QCOMPARE(data.getFlightplanOutlineColor(), QColor(2, 100, 200));
    QCOMPARE(data.getFlightplanProcedureColor(), QColor(3, 100, 200));
    QCOMPARE(data.getFlightplanActiveSegmentColor(), QColor(4, 100, 200));
    QCOMPARE(data.getFlightplanPassedSegmentColor(), QColor(5, 100, 200));
    QCOMPARE(data.getTrailColor(), QColor(6, 100, 200));
    QCOMPARE(data.getHighlightFlightplanColor(), QColor(7, 100, 200));
    QCOMPARE(data.getHighlightSearchColor(), QColor(8, 100, 200));
    QCOMPARE(data.getHighlightProfileColor(), QColor(9, 100, 200));
  }

  void fonts()
  {
    // Use any font which is not the default one
    QString family;
    const QStringList families = QFontDatabase::families();
    for(const QString& name : families)
    {
      if(QFontDatabase::isSmoothlyScalable(name) && QFontDatabase::isFixedPitch(name) && name != QApplication::font().family() &&
         !QFontDatabase::isPrivateFamily(name))
        family = name;
    }
    QVERIFY(!family.isEmpty());
    QFont font(family, 40);
    otherAnswer = [&font](QDialog *dialog) -> bool {
                    QFontDialog *fontDialog = qobject_cast<QFontDialog *>(dialog);
                    if(fontDialog == nullptr)
                      return false;
                    fontDialog->setCurrentFont(font);
                    fontDialog->accept();
                    return true;
                  };
    messageButton = QMessageBox::Ok;
    const auto pointSize = [](const QString& text) {
                             QFont result;
                             result.fromString(text);
                             return result.pointSize();
                           };
    options()->selectMapFontClicked();
    QCOMPARE(pointSize(options()->mapFont), 40);
    QVERIFY2(ui->lineEditOptionsDisplayFont->text().contains(family), qPrintable(ui->lineEditOptionsDisplayFont->text()));
    options()->selectProfileFontClicked();
    QCOMPARE(pointSize(options()->profileFont), 40);
    shownDialogTexts.clear();
    options()->selectGuiFontClicked();
    QCOMPARE(pointSize(options()->guiFont), 30); // Limited
    QVERIFY(shownDialogTexts.join(QLatin1Char(' ')).contains(QStringLiteral("Font too large for user interface")));

    options()->resetMapFontClicked();
    options()->resetProfileFontClicked();
    options()->resetGuiFontClicked();
    QCOMPARE(options()->mapFont + options()->profileFont + options()->guiFont, QString());
  }

  // Pages ===============================================================================
  void pages()
  {
    QCOMPARE(ui->listWidgetOptionPages->count(), ui->stackedWidgetOptions->count());
    open();
    for(int i = 0; i < ui->listWidgetOptionPages->count(); i++)
    {
      ui->listWidgetOptionPages->setCurrentRow(i);
      QCOMPARE(ui->stackedWidgetOptions->currentIndex(), i);
      QVERIFY(!ui->listWidgetOptionPages->item(i)->text().isEmpty());
      openedPage(i);
      if(QTest::currentTestFailed())
        return;
    }
  }

  void search()
  {
    open();
    const auto visiblePages = [this]() {
                                QStringList names;
                                for(int i = 0; i < ui->listWidgetOptionPages->count(); i++)
                                {
                                  if(!ui->listWidgetOptionPages->item(i)->isHidden())
                                    names.append(ui->listWidgetOptionPages->item(i)->text());
                                }
                                return names;
                              };
    const int all = visiblePages().size();
    ui->listWidgetOptionPages->setCurrentRow(3);
    const auto enter = [this](const QString& text) {
                         ui->lineEditOptionSearch->setText(text);
                         emit ui->lineEditOptionSearch->textEdited(text);
                       };
    enter(QStringLiteral("GLOBE"));
    const QStringList found = visiblePages();
    QVERIFY2(!found.isEmpty() && found.size() < all, qPrintable(found.join(QStringLiteral(" | "))));
    enter(QStringLiteral("xyzxyz"));
    QCOMPARE(visiblePages(), QStringList());
    enter(QString());
    QCOMPARE(visiblePages().size(), all);
    QCOMPARE(ui->listWidgetOptionPages->currentRow(), 3);
  }

  // Files and messages ===============================================================================
  void sceneryFolders()
  {
    const QString folder = dir.filePath(QStringLiteral("scenery")), file = createFile(QStringLiteral("exclude/test.bgl"));
    QDir().mkpath(folder);
    open();
    selectPath(folder);
    options()->addDatabaseIncludeDirClicked();
    options()->addDatabaseExcludeDirClicked();
    options()->addDatabaseAddOnExcludePathClicked();
    selectPath(file);
    options()->addDatabaseExcludeFileClicked();
    otherAnswer = nullptr;
    options()->addDatabaseIncludeDirClicked(); // Canceled
    const OptionData data = readWidgets();
    const QString nativeFolder = QDir::toNativeSeparators(folder), nativeFile = QDir::toNativeSeparators(file);
    QCOMPARE(data.getDatabaseInclude(), QStringList(nativeFolder));
    QCOMPARE(data.getDatabaseExclude(), QStringList({nativeFolder, nativeFile}));
    QCOMPARE(data.getDatabaseExcludeAddon(), QStringList(nativeFolder));

    // Remove
    QVERIFY(!ui->pushButtonOptionsDatabaseRemoveExclude->isEnabled());
    ui->tableWidgetOptionsDatabaseExclude->selectRow(0);
    QVERIFY(ui->pushButtonOptionsDatabaseRemoveExclude->isEnabled());
    ui->pushButtonOptionsDatabaseRemoveExclude->click();
    QCOMPARE(readWidgets().getDatabaseExclude(), QStringList(nativeFile));
    ui->tableWidgetOptionsDatabaseInclude->selectAll();
    options()->removeDatabaseIncludePathClicked();
    ui->tableWidgetOptionsDatabaseExcludeAddon->selectAll();
    options()->removeDatabaseAddOnExcludePathClicked();
    QVERIFY(readWidgets().getDatabaseInclude().isEmpty());
    QVERIFY(readWidgets().getDatabaseExcludeAddon().isEmpty());
  }

  void pathMessages()
  {
    const QString file = createFile(QStringLiteral("weather.txt"), QByteArrayLiteral("no weather")), folder = dir.path(),
                  missing = dir.filePath(QStringLiteral("missing"));
    // Active Sky
    const auto activeSky = [this](const QString& path) {
                             ui->lineEditOptionsWeatherAsnPath->setText(path);
                             options()->updateWeatherButtonState();
                             options()->updateActiveSkyPathStatus();
                             return plain(ui->labelOptionsWeatherAsnPathState->text());
                           };
    QCOMPARE(activeSky(missing), QStringLiteral("File does not exist."));
    QCOMPARE(activeSky(folder), QStringLiteral("Is not a file."));
    QCOMPARE(activeSky(file), QStringLiteral("Is not an Active Sky weather snapshot file."));
    QVERIFY(activeSky(createFile(QStringLiteral("current_wx_snapshot.txt"),
                                 QByteArrayLiteral("EDDF::EDDF 121250Z 24005KT CAVOK 15/05 Q1013::TAF::WINDS\n"
                                                   "EDDM::EDDM 121250Z 24005KT CAVOK 15/05 Q1013::TAF::WINDS\n"))).
            startsWith(QStringLiteral("Weather snapshot file is valid.")));
    QVERIFY(activeSky(QString()).startsWith(QStringLiteral("No Active Sky weather snapshot")));

    // X-Plane
    const auto xplane = [this](const QString& path) {
                          ui->lineEditOptionsWeatherXplanePath->setText(path);
                          options()->updateXplane11PathStatus();
                          return plain(ui->labelOptionsWeatherXplanePathState->text());
                        };
    QCOMPARE(xplane(missing), QStringLiteral("File does not exist."));
    QCOMPARE(xplane(folder), QStringLiteral("Is not a file."));
    QCOMPARE(xplane(file), QStringLiteral("Weather file is valid. Using selected for X-Plane 11."));
    QCOMPARE(xplane(QString()), QStringLiteral("Using default weather from X-Plane 11 base path."));

    // GLOBE elevation data
    const auto globe = [this](const QString& path) {
                         ui->lineEditCacheOfflineDataPath->setText(path);
                         ui->radioButtonCacheUseOffineElevation->setChecked(true);
                         options()->updateCacheElevationStates();
                         return plain(ui->labelCacheGlobePathState->text());
                       };
    QCOMPARE(globe(missing), QStringLiteral("Directory does not exist."));
    QCOMPARE(globe(file), QStringLiteral("Is not a directory."));
    QCOMPARE(globe(folder), QStringLiteral("No valid GLOBE data found."));
    QCOMPARE(globe(QString()), QStringLiteral("No directory selected."));

    // Folder of web server
    const auto web = [this](const QString& path) {
                       ui->lineEditOptionsWebDocroot->setText(path);
                       options()->updateWebDocrootStatus();
                       return plain(ui->labelOptionWebDocrootStatus->text());
                     };
    QVERIFY(web(missing) != QStringLiteral("Document root is valid."));
    QVERIFY(web(folder) != QStringLiteral("Document root is valid."));
    createFile(QStringLiteral("index.html"));
    QCOMPARE(web(folder), QStringLiteral("Document root is valid."));
    web(QString());
  }

  void selectFiles()
  {
    const QString file = createFile(QStringLiteral("selected.txt")), folder = dir.filePath(QStringLiteral("selected"));
    QDir().mkpath(folder);
    const auto check = [this](const QString& path, const std::function<void()>& function, const QLineEdit *edit) {
                         selectPath(path);
                         function();
                         if(edit->text() != QDir::toNativeSeparators(path))
                           return false;
                         // Cancel does not change it
                         otherAnswer = nullptr;
                         function();
                         return edit->text() == QDir::toNativeSeparators(path);
                       };
    QVERIFY(check(file, []() {options()->selectActiveSkyPathClicked();}, ui->lineEditOptionsWeatherAsnPath));
    QVERIFY(check(file, []() {options()->selectXplane11PathClicked();}, ui->lineEditOptionsWeatherXplanePath));
    QVERIFY(check(folder, []() {options()->selectXplane12PathClicked();}, ui->lineEditOptionsWeatherXplane12Path));
    QVERIFY(check(file, []() {options()->weatherXplane11WindPathSelectClicked();}, ui->lineEditOptionsWeatherXplaneWind));
    QVERIFY(check(folder, []() {options()->offlineDataSelectClicked();}, ui->lineEditCacheOfflineDataPath));
    QVERIFY(check(folder, []() {options()->mapThemeDirSelectClicked();}, ui->lineEditCacheMapThemeDir));
    QVERIFY(check(folder, []() {options()->selectWebDocrootClicked();}, ui->lineEditOptionsWebDocroot));
  }

  void flightplanNames()
  {
    const auto example = [this]() {return plain(ui->labelOptionsRouteFilenameExample->text());};
    options()->flightplanPatternShortClicked();
    QCOMPARE(ui->lineEditOptionsRouteFilename->text(), atools::fs::pln::pattern::SHORT);
    QVERIFY2(example().contains(QStringLiteral("EDDF")) && example().contains(QStringLiteral("LIRF")), qPrintable(example()));
    options()->flightplanPatternLongClicked();
    const QString longExample = example();
    QVERIFY(longExample.contains(QStringLiteral("Frankfurt am Main")));
    options()->flightplanPatternFullClicked();
    QVERIFY(example() != longExample);
    QVERIFY(!example().contains(QLatin1Char('%')));

    ui->lineEditOptionsRouteFilename->setText(QStringLiteral("a?b"));
    options()->updateFlightplanExample();
    KNOWN_BUG("Invalid characters are already removed in Flightplan::getFilenamePattern()");
    QVERIFY2(example().contains(QStringLiteral("Pattern contains invalid characters")), qPrintable(example()));
    ui->lineEditOptionsRouteFilename->clear();
    options()->updateFlightplanExample();
    QVERIFY2(example().startsWith(QStringLiteral("Pattern is empty. Using default")), qPrintable(example()));
  }

  void onlineUpdateRate_data()
  {
    QTest::addColumn<QString>("url");
    QTest::addColumn<bool>("official");
    QTest::newRow("VATSIM") << "https://data.vatsim.net/v3/vatsim-data.json" << true;
    QTest::newRow("IVAO") << "https://api.ivao.aero/v2/tracker/whazzup" << true;
    QTest::newRow("own server") << "http://localhost/whazzup.txt" << false;
  }

  void onlineUpdateRate()
  {
    QFETCH(QString, url);
    QFETCH(bool, official);
    ui->radioButtonOptionsOnlineCustom->setChecked(true);
    ui->lineEditOptionsOnlineWhazzupUrl->setText(url);
    ui->spinBoxOptionsOnlineUpdate->setValue(20);
    const int minimum = ui->spinBoxOptionsOnlineUpdate->value();
    QVERIFY(minimum < 120);
    messageButton = QMessageBox::Ok;
    options()->checkOfficialOnlineUrls();
    if(official)
    {
      QCOMPARE(shownDialogTexts.size(), 1);
      QVERIFY(shownDialogTexts.constFirst().startsWith(QStringLiteral("Do not use an update period smaller than 120 seconds")));
      QCOMPARE(ui->spinBoxOptionsOnlineUpdate->value(), 120);
    }
    else
    {
      QCOMPARE(shownDialogTexts.size(), 0);
      QCOMPARE(ui->spinBoxOptionsOnlineUpdate->value(), minimum);
    }
  }

  void enabledWidgets()
  {
    ui->radioButtonOptionsOnlineNone->setChecked(true);
    options()->updateOnlineWidgetStatus();
    QVERIFY(!ui->lineEditOptionsOnlineStatusUrl->isEnabled() && !ui->lineEditOptionsOnlineWhazzupUrl->isEnabled());
    ui->radioButtonOptionsOnlineCustomStatus->setChecked(true);
    options()->updateOnlineWidgetStatus();
    QVERIFY(ui->lineEditOptionsOnlineStatusUrl->isEnabled() && !ui->lineEditOptionsOnlineWhazzupUrl->isEnabled());
    ui->radioButtonOptionsOnlineCustom->setChecked(true);
    options()->updateOnlineWidgetStatus();
    QVERIFY(!ui->lineEditOptionsOnlineStatusUrl->isEnabled() && ui->lineEditOptionsOnlineWhazzupUrl->isEnabled());

    ui->checkBoxOptionsSimCenterLeg->setChecked(false);
    ui->checkBoxOptionsSimZoomOnTakeoff->setChecked(true);
    options()->updateWhileFlyingWidgets(false);
    QVERIFY(ui->spinBoxOptionsSimZoomOnTakeoff->isEnabled() && !ui->spinBoxOptionsSimCenterLegZoom->isEnabled());
    ui->checkBoxOptionsSimCenterLeg->setChecked(true);
    options()->updateWhileFlyingWidgets(false);
    QVERIFY(!ui->spinBoxOptionsSimZoomOnTakeoff->isEnabled() && ui->spinBoxOptionsSimCenterLegZoom->isEnabled());
  }

  void mapboxStyle_data()
  {
    QTest::addColumn<QString>("url");
    QTest::addColumn<QString>("token");
    QTest::addColumn<QString>("message");
    QTest::newRow("valid") << " mapbox://styles/someone/abc123 " << "key" << QString();
    QTest::newRow("wrong start") << "https://styles/someone/abc123" << "key" << "Style URL has to start with \"mapbox://styles/\".";
    QTest::newRow("no user") << "mapbox://styles/" << "key" << "Mapbox Username not found in URL.";
    QTest::newRow("no style") << "mapbox://styles/someone" << "key" << "Mapbox User Style not found in URL.";
    QTest::newRow("no token") << "mapbox://styles/someone/abc123" << QString() << "Mapbox Token is empty.";
  }

  /* Text dialog having two input fields */
  void mapboxStyle()
  {
    QFETCH(QString, url);
    QFETCH(QString, token);
    QFETCH(QString, message);
    QTableWidget *table = ui->tableWidgetOptionsMapKeys;
    table->setRowCount(0);
    for(const char *key : {"Mapbox Username", "Mapbox User Style", "Mapbox Token"})
    {
      table->insertRow(table->rowCount());
      table->setItem(table->rowCount() - 1, 0, new QTableWidgetItem(QString::fromLatin1(key)));
      table->setItem(table->rowCount() - 1, 1, new QTableWidgetItem(QStringLiteral("old")));
    }
    QString oldText;
    otherAnswer = [&](QDialog *dialog) -> bool {
                    const QList<QLineEdit *> edits = dialog->findChildren<QLineEdit *>();
                    if(edits.size() != 2)
                      return false;
                    oldText = dialog->findChild<QLineEdit *>(QStringLiteral("lineEdit"))->text();
                    dialog->findChild<QLineEdit *>(QStringLiteral("lineEdit"))->setText(url);
                    dialog->findChild<QLineEdit *>(QStringLiteral("lineEdit2"))->setText(token);
                    dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
                    return true;
                  };
    options()->mapboxUserMapClicked();
    QStringList values;
    for(int row = 0; row < table->rowCount(); row++)
      values.append(table->item(row, 1)->text());
    QCOMPARE(oldText, QStringLiteral("mapbox://styles/old/old"));
    if(message.isEmpty())
    {
      QCOMPARE(shownDialogTexts.size(), 1);
      QCOMPARE(values, QStringList({"someone", "abc123", "key"}));
    }
    else
    {
      QVERIFY2(shownDialogTexts.size() == 2, qPrintable(shownDialogTexts.join(QStringLiteral(" | "))));
      QCOMPARE(shownDialogTexts.constLast(), message);
      QCOMPARE(values, QStringList({"old", "old", "old"}));
    }
  }

private:
  /* All widgets of the page are inside and none is hidden behind another one */
  void openedPage(int page)
  {
    QCoreApplication::processEvents();
    QWidget *widget = ui->stackedWidgetOptions->widget(page);
    QVERIFY(widget->isVisible());
    QVERIFY(!widget->grab().isNull());
  }

};

QObject *createOptionTest()
{
  return new OptionTest;
}

#include "optiontest.moc"
