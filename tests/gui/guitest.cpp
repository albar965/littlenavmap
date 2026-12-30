/*****************************************************************************
* GUI smoke test for Little Navmap based on Qt Test.
*
* Contains the whole program: main.cpp is included below and started unchanged. The test functions run in the
* event loop of the program once the startup has finished and use only menus, actions and widgets like a user does.
*
* Build with "qmake CONFIG+=guitest", run with "tests/gui/run_guitest.py".
*
* Environment variables set by run_guitest.py:
* GUITEST_SCENARIO  "start", "olddatabase" or "language_..." run the tests in this file.
*                   "bugs", "commands", "formats" and "results" run the tests in bugtest.cpp, commandtest.cpp,
*                   formattest.cpp and resulttest.cpp instead.
* GUITEST_PLAN      Flight plan file which is loaded on startup. Will be modified.
* GUITEST_OUT       Folder for screenshots
*****************************************************************************/

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>

#include "bugtest.h"

// Rename the original main function to call it below. SDL is not used - main is not a macro here.
#define main littlenavmapMain
#include "main.cpp"
#undef main

std::function<bool(QDialog *dialog)> dialogAnswer;
QStringList shownDialogTexts, startupDialogTexts, shownErrorTexts;

namespace {

struct ShownDialog
{
  QString title, text;
  bool error;
};

/* All modal and non modal dialogs which were shown and closed since last clear */
QList<ShownDialog> shownDialogs;

/* Web pages which the program tried to open. Never opened in a browser. */
QStringList openedUrls;

/* true if the test closes the main window. Questions have to be confirmed now. */
bool shuttingDown = false;

int testResult = -1;

const QString testScenario = qEnvironmentVariable("GUITEST_SCENARIO");

/* Scenarios having their own tests. All others use GuiTest. */
static const QHash<QString, QObject *(*)()> TEST_CREATORS({
  {QStringLiteral("bugs"), &createBugTest},
  {QStringLiteral("commands"), &createCommandTest},
  {QStringLiteral("formats"), &createFormatTest},
  {QStringLiteral("results"), &createResultTest},
  {QStringLiteral("menus"), &createMenuTest},
  {QStringLiteral("menusmap"), &createMenuTest},
  {QStringLiteral("menustables"), &createMenuTest},
  {QStringLiteral("procedures"), &createProcedureTest},
  {QStringLiteral("flight"), &createFlightTest},
  {QStringLiteral("routeflight"), &createRouteFlightTest},
  {QStringLiteral("web"), &createWebTest},
  {QStringLiteral("online"), &createOnlineTest},
  {QStringLiteral("scenery"), &createSceneryTest},
  {QStringLiteral("datafiles"), &createDataFileTest},
  {QStringLiteral("windows"), &createWindowTest},
  {QStringLiteral("options"), &createOptionTest}
});

QString plainText(const QString& text)
{
  return Qt::mightBeRichText(text) ? QTextDocumentFragment::fromHtml(text).toPlainText().simplified() : text.simplified();
}

void screenshot(QWidget *widget, const QString& name)
{
  static int number = 0;
  widget->grab().save(QStringLiteral("%1/%2-%3.png").arg(qEnvironmentVariable("GUITEST_OUT")).
                      arg(++number, 2, 10, QLatin1Char('0')).arg(name));
}

QMainWindow *findMainWindow()
{
  const QWidgetList widgets = QApplication::topLevelWidgets();
  for(QWidget *widget : widgets)
  {
    if(widget->inherits("MainWindow"))
      return qobject_cast<QMainWindow *>(widget);
  }
  return nullptr;
}

QDialog *findDialog()
{
  if(QDialog *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
    return dialog;

  const QWidgetList widgets = QApplication::topLevelWidgets();
  for(QWidget *widget : widgets)
  {
    QDialog *dialog = qobject_cast<QDialog *>(widget);
    if(dialog != nullptr && dialog->isVisible())
      return dialog;
  }
  return nullptr;
}

/* Dialogs which are closed by the program itself */
bool isWaitDialog(const QDialog *dialog)
{
  return dialog->inherits("atools::gui::SimpleWaitDialogWidget");
}

/* Placeholder like %1 or %dist%. Quoted ones are part of help texts. */
const QRegularExpression PLACEHOLDER(QStringLiteral("(?<![\"\u201e\u201c\u00ab\u300c])(%L?[0-9]|%[a-z]+%)"));

/* Texts having placeholders which were not replaced */
QStringList placeholderErrors;

/* Check texts of all widgets which are currently visible. Prints texts which are cut off. */
void checkVisibleTexts(QWidget *parent)
{
  static QSet<QString> cutTexts;

  const QList<QWidget *> widgets = parent->findChildren<QWidget *>();
  for(QWidget *widget : widgets)
  {
    if(!widget->isVisibleTo(parent))
      continue;

    const QLabel *label = qobject_cast<QLabel *>(widget);
    const QAbstractButton *button = qobject_cast<QAbstractButton *>(widget);
    const QGroupBox *group = qobject_cast<QGroupBox *>(widget);
    const QString text = plainText(label != nullptr ? label->text() : button != nullptr ? button->text() :
                                   group != nullptr ? group->title() : QString());
    for(const QString& str : {text, plainText(widget->toolTip())})
    {
      if(str.contains(PLACEHOLDER))
        placeholderErrors.append(widget->objectName() + QStringLiteral(": ") + str.left(150));
    }

    if(text.isEmpty() || widget->objectName().isEmpty() || widget->objectName().startsWith(QStringLiteral("qt_")))
      continue;

    // Label with word wrap or a tool button in a bar can be smaller
    const bool canBeCut = (label != nullptr && !label->wordWrap() && !Qt::mightBeRichText(label->text())) ||
                          qobject_cast<const QPushButton *>(button) != nullptr || qobject_cast<const QCheckBox *>(button) != nullptr ||
                          qobject_cast<const QRadioButton *>(button) != nullptr;
    if(canBeCut && widget->width() + 2 < widget->minimumSizeHint().width() && !cutTexts.contains(widget->objectName()))
    {
      cutTexts.insert(widget->objectName());
      fprintf(stderr, "CUT %s/%s: %s\n", qPrintable(parent->objectName()), qPrintable(widget->objectName()), text.toUtf8().constData());
    }
  }
}

/* Same as above for all pages */
void checkAllTexts(QWidget *parent)
{
  checkVisibleTexts(parent);
  const QList<QStackedWidget *> stacks = parent->findChildren<QStackedWidget *>();
  for(QStackedWidget *stack : stacks)
  {
    // Tab widgets are based on this one too
    QTabWidget *tabs = qobject_cast<QTabWidget *>(stack->parentWidget());
    const int current = stack->currentIndex();
    for(int i = 0; i < stack->count(); i++)
    {
      if(tabs != nullptr)
        tabs->setCurrentIndex(i);
      else
        stack->setCurrentIndex(i);
      QCoreApplication::sendPostedEvents();
      checkVisibleTexts(parent);
    }
    if(tabs != nullptr)
      tabs->setCurrentIndex(current);
    else
      stack->setCurrentIndex(current);
  }
}

/* Runs all the time and also inside of QDialog::exec(). Notes and closes one dialog. */
void closeDialog()
{
  QDialog *dialog = findDialog();
  if(dialog == nullptr || isWaitDialog(dialog))
    return;

  // Let the dialog paint and finish its own delayed initialization first
  static QPointer<QDialog> last;
  if(last != dialog)
  {
    last = dialog;
    return;
  }
  last.clear();

  QMessageBox *box = qobject_cast<QMessageBox *>(dialog);
  ShownDialog shown;
  shown.title = dialog->windowTitle();
  shown.text = box != nullptr ? plainText(box->text()) : QString();
  shown.error = box != nullptr && (box->icon() == QMessageBox::Critical);
  shownDialogs.append(shown);
  shownDialogTexts.append(box != nullptr ? shown.text : shown.title);
  if(shown.error)
    shownErrorTexts.append(shown.text);
  qInfo().noquote() << "GUITEST dialog" << dialog->metaObject()->className() << shown.title << shown.text;
  screenshot(dialog, QLatin1String(dialog->metaObject()->className()).toString().section(QStringLiteral("::"), -1));

  if(!shuttingDown && !TEST_CREATORS.contains(testScenario))
    checkAllTexts(dialog);

  if(dialogAnswer && dialogAnswer(dialog))
    return;

  if(box != nullptr && shuttingDown)
  {
    // Do not save files on exit but confirm everything else
    for(QMessageBox::StandardButton type : {QMessageBox::Discard, QMessageBox::Yes, QMessageBox::Ok, QMessageBox::No})
    {
      if(QAbstractButton *button = box->button(type))
      {
        button->click();
        return;
      }
    }
  }
  dialog->reject();
}

} // namespace

bool isDialogOpen()
{
  const QDialog *dialog = findDialog();
  return dialog != nullptr && !isWaitDialog(dialog);
}

// ==============================================================================================
class GuiTest :
  public QObject
{
  Q_OBJECT

public:
  /* Catches web pages which are opened by the program */
  Q_INVOKABLE void openUrl(const QUrl& url)
  {
    openedUrls.append(url.toString());
  }

private:
  QMainWindow *window = nullptr;

  QAction *action(const char *name) const
  {
    return window->findChild<QAction *>(QLatin1String(name));
  }

  static QString errors()
  {
    QStringList texts;
    for(const ShownDialog& shown : std::as_const(shownDialogs))
    {
      if(shown.error)
        texts.append(shown.text);
    }
    return texts.join(QLatin1String(" | "));
  }

private slots:
  void initTestCase()
  {
    window = findMainWindow();
    QVERIFY(window != nullptr);
    QVERIFY(window->isVisible());
    screenshot(window, QStringLiteral("started"));
  }

  void init()
  {
    if(QByteArray(QTest::currentTestFunction()) != "startupWithoutErrors" &&
       QByteArray(QTest::currentTestFunction()) != "oldDatabase")
      shownDialogs.clear();
  }

  void cleanup()
  {
    if(QTest::currentTestFailed())
      screenshot(window, QStringLiteral("FAILED-%1").arg(QLatin1String(QTest::currentTestFunction())));
    QTRY_VERIFY(findDialog() == nullptr);
    QVERIFY2(errors().isEmpty(), qPrintable(errors()));

    const QString placeholders = placeholderErrors.join(QStringLiteral(" | "));
    placeholderErrors.clear();
    QVERIFY2(placeholders.isEmpty(), qPrintable(placeholders));
  }

  // ---------------------------------------------------------------------
  /* Ensure that the translation was really loaded */
  void translation()
  {
    int translated = 0;
    for(const char *title : {"&File", "&Flight Plan", "&Map", "&View", "&Tools", "&Window", "&Help"})
    {
      const QList<QAction *> actions = window->menuBar()->actions();
      if(std::none_of(actions.begin(), actions.end(), [title](const QAction *act) {return act->text() == QLatin1String(title);}))
        translated++;
    }
    if(testScenario.startsWith(QStringLiteral("language_")))
      QVERIFY2(translated >= 4, "Menu is not translated"); // Some languages use "File" too
    else
      QVERIFY(translated <= 1);
  }

  // ---------------------------------------------------------------------
  void startupWithoutErrors()
  {
    QVERIFY2(errors().isEmpty(), qPrintable(errors()));
    QVERIFY(!window->windowTitle().isEmpty());
  }

  /* Database is older than 60 days in this scenario. The menu has to give the age in days. */
  void oldDatabase()
  {
    if(testScenario != QLatin1String("olddatabase"))
      QSKIP("Only for scenario olddatabase");

    QStringList texts;
    const QList<QAction *> actions = window->findChild<QMenu *>(QStringLiteral("menuDatabase"))->actions();
    for(const QAction *act : actions)
      texts.append(act->text());
    QVERIFY2(texts.filter(QStringLiteral("61 days old")).size() == 1, qPrintable(texts.join(QLatin1String(" | "))));
  }

  // ---------------------------------------------------------------------
  void menus()
  {
    const QList<QAction *> actions = window->menuBar()->actions();
    QVERIFY(actions.size() >= 8);
    for(QAction *act : actions)
    {
      QMenu *menu = act->menu();
      QVERIFY2(menu != nullptr, qPrintable(act->text()));
      QVERIFY2(!menu->isEmpty(), qPrintable(act->text()));
      menu->popup(window->mapToGlobal(QPoint(50, 50)));
      QTRY_VERIFY2(menu->isVisible(), qPrintable(act->text()));
      const QList<QAction *> menuActions = menu->actions();
      for(const QAction *menuAction : menuActions)
      {
        if(menuAction->text().contains(PLACEHOLDER))
          placeholderErrors.append(menuAction->text());
      }
      screenshot(menu, menu->objectName());
      menu->close();
      QTRY_VERIFY2(!menu->isVisible(), qPrintable(act->text()));
    }
  }

  // ---------------------------------------------------------------------
  void dockWindows_data()
  {
    QTest::addColumn<QString>("name");
    for(const char *name : {"dockWidgetSearch", "dockWidgetRoute", "dockWidgetInformation", "dockWidgetProfile",
                            "dockWidgetAircraft"})
      QTest::newRow(name) << QString::fromLatin1(name);
  }

  void dockWindows()
  {
    QFETCH(QString, name);
    QDockWidget *dock = window->findChild<QDockWidget *>(name);
    QVERIFY(dock != nullptr);

    if(!dock->isHidden())
      dock->toggleViewAction()->trigger();
    QTRY_VERIFY(dock->isHidden());

    dock->toggleViewAction()->trigger();
    QTRY_VERIFY(!dock->isHidden());
    dock->raise();
    QTRY_VERIFY(!dock->visibleRegion().isEmpty());

    // Show all tabs one by one
    const QList<QTabWidget *> tabWidgets = dock->findChildren<QTabWidget *>();
    for(QTabWidget *tabs : tabWidgets)
    {
      for(int i = 0; i < tabs->count(); i++)
      {
        tabs->setCurrentIndex(i);
        QTest::qWait(50);
        QCOMPARE(tabs->currentIndex(), i);
        checkVisibleTexts(dock);
      }
    }
    screenshot(dock, name);
  }

  // ---------------------------------------------------------------------
  void dialogs_data()
  {
    QTest::addColumn<QString>("name");
    for(const char *name : {"actionOptions", "actionHelpAbout", "actionRouteNewFromString", "actionConnectSimulator",
                            "actionRouteSaveAllOptions", "actionRouteDisplayOptions", "actionMapJumpCoordinates",
                            "actionMapShowSunShadingSetTime", "actionAircraftPerformanceEdit", "actionLogdataShowStatistics"})
      QTest::newRow(name) << QString::fromLatin1(name);
  }

  void dialogs()
  {
    QFETCH(QString, name);
    QAction *act = window->findChild<QAction *>(name);
    QVERIFY(act != nullptr);
    QVERIFY(act->isEnabled());

    act->trigger(); // Returns after closeDialog() for modal dialogs
    QTRY_VERIFY2(!shownDialogs.isEmpty(), "No dialog window opened");
    QVERIFY(!shownDialogs.constFirst().title.isEmpty());
  }

  // ---------------------------------------------------------------------
  /* Plan was loaded on startup from the command line. Change altitude, save and check file. */
  void flightPlan()
  {
    QTableView *table = window->findChild<QTableView *>(QStringLiteral("tableViewRoute"));
    QSpinBox *altitude = window->findChild<QSpinBox *>(QStringLiteral("spinBoxRouteAlt"));
    QVERIFY(table != nullptr);
    QVERIFY(altitude != nullptr);

    const QString filename = qEnvironmentVariable("GUITEST_PLAN");
    QFile before(filename);
    QVERIFY(before.open(QIODevice::ReadOnly));
    const QString planBefore = QString::fromUtf8(before.readAll());
    before.close();

    const qsizetype waypoints = planBefore.count(QStringLiteral("<Waypoint>"));
    QVERIFY(waypoints > 2);
    QTRY_VERIFY2(table->model()->rowCount() >= waypoints, "Flight plan not loaded");
    QCOMPARE(altitude->value(), 6500);

    altitude->setValue(7500);
    QTRY_VERIFY(window->windowTitle().contains(QLatin1Char('*')) || action("actionRouteSave")->isEnabled());
    action("actionRouteSave")->trigger();
    QVERIFY2(shownDialogs.isEmpty(), "Unexpected dialog on save");

    QFile after(filename);
    QVERIFY(after.open(QIODevice::ReadOnly));
    const QString planAfter = QString::fromUtf8(after.readAll());
    QVERIFY(planAfter.contains(QStringLiteral("<CruisingAlt>7500</CruisingAlt>")));
    QCOMPARE(planAfter.count(QStringLiteral("<Waypoint>")), waypoints);
    screenshot(window, QStringLiteral("flightplan"));
  }

  /* Ensure that map is drawn and not only a single color */
  void map()
  {
    QDockWidget *dock = window->findChild<QDockWidget *>(QStringLiteral("dockWidgetMap"));
    QVERIFY(dock != nullptr);
    const auto colors = [dock]() -> qsizetype {
                          const QImage image = dock->grab().toImage().scaled(200, 200);
                          QSet<QRgb> found;
                          for(int y = 0; y < image.height(); y++)
                            for(int x = 0; x < image.width(); x++)
                              found.insert(image.pixel(x, y));
                          return found.size();
                        };
    QTRY_VERIFY_WITH_TIMEOUT(colors() > 20, 20000);
    screenshot(dock, QStringLiteral("map"));
  }
};

// ==============================================================================================
/* Called by the application constructor */
static void startGuiTest()
{
  static GuiTest test;
  for(const char *scheme : {"http", "https", "file", "mailto"})
    QDesktopServices::setUrlHandler(QString::fromLatin1(scheme), &test, "openUrl");

  QTimer *closer = new QTimer(qApp);
  QObject::connect(closer, &QTimer::timeout, qApp, &closeDialog);
  // Many dialogs are opened by these tests
  closer->start(testScenario.startsWith(QStringLiteral("menus")) || testScenario == QLatin1String("windows") ||
                testScenario == QLatin1String("options") ? 60 : 200);

  // Wait until all startup dialogs are done
  QTimer *starter = new QTimer(qApp);
  QObject::connect(starter, &QTimer::timeout, qApp, [starter]() {
    if(!NavApp::isMainWindowVisible() || atools::gui::Application::isStartingUp() || findDialog() != nullptr)
      return;

    starter->stop();
    startupDialogTexts = shownDialogTexts;
    QObject *tests = &test;
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs); // Allows to use file dialogs
    if(TEST_CREATORS.contains(testScenario))
      tests = TEST_CREATORS.value(testScenario)();

    QStringList arguments = QCoreApplication::arguments().mid(0, 1);
    if(tests->inherits("MenuTest"))
    {
      // Triggering all commands takes long. Run at the same time in own scenario.
      for(int i = 0; i < tests->metaObject()->methodCount(); i++)
      {
        const QString name = QString::fromLatin1(tests->metaObject()->method(i).name());
        const bool isTest = i >= tests->metaObject()->methodOffset() && !name.endsWith(QStringLiteral("_data")) &&
                            !name.startsWith(QStringLiteral("init")) && !name.startsWith(QStringLiteral("cleanup"));
        if(isTest && (name == QLatin1String("menuCommands")) == (testScenario != QLatin1String("menus")))
          arguments.append(name);
      }
    }
    testResult = QTest::qExec(tests, arguments);

    shuttingDown = true;
    findMainWindow()->close();
  });
  starter->start(500);
}

Q_COREAPP_STARTUP_FUNCTION(startGuiTest)

int main(int argc, char *argv[])
{
  // Message boxes play the alert sound of the system with this event. Keep tests silent.
  QAccessible::installUpdateHandler([](QAccessibleEvent *) {
  });

  const int programResult = littlenavmapMain(argc, argv);

  // testResult is -1 if the tests did not run at all
  fprintf(stderr, "GUITEST finished: program exit code %d, failed tests %d\n", programResult, testResult);
  return programResult != 0 || testResult != 0 ? 1 : 0;
}

#include "guitest.moc"
