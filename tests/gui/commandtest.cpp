/*****************************************************************************
* Triggers all menu items and buttons of the main window one by one. Runs inside of the whole program like guitest.cpp.
*
* The test does not know what a command has to do. It fails if the program crashes, hangs, closes the main window or
* shows an error message. All dialog windows are closed with "Cancel" or "No" by guitest.cpp.
*****************************************************************************/

#include "bugtest.h"

#include "app/navapp.h"
#include "fs/userdata/logdatamanager.h"
#include "fs/userdata/userdatamanager.h"
#include "gui/mainwindow.h"
#include "route/routecontroller.h"
#include "search/logdatasearch.h"
#include "search/searchcontroller.h"
#include "search/userdatasearch.h"
#include "sql/sqldatabase.h"
#include "sql/sqlrecord.h"
#include "sql/sqltransaction.h"

#include <QtTest/QtTest>
#include <QtWidgets/QtWidgets>

using atools::sql::SqlRecord;
using atools::sql::SqlTransaction;

/* Commands which are not triggered and the reason */
static const QHash<QString, QString> SKIPPED({
  {"actionExit", "Closes the program"},
  {"actionRunWebserver", "Opens a network port and can show a firewall question"},
  {"actionOpenWebserver", "Needs the web server"},
  {"actionOpenWebserverQrCode", "Needs the web server"},
  {"actionRouteSaveAll", "Can write into folders of installed simulators"},
  {"actionInstallXpconnect", "Writes into the X-Plane folder"},
  {"actionRouteDownloadTracks", "Needs the internet"},
  {"actionRouteDownloadTracksNow", "Needs the internet"},
  {"actionHelpCheckUpdates", "Needs the internet"},
#ifndef GUITEST_IGNORE_KNOWN_BUGS
  // Known bugs - remove line once fixed
  {"actionSearchTableCopy", "KNOWN BUG: Crash in SearchBaseTable::tableCopyClipboard(), \"locale\" is used after leaving the block"},
#endif
#ifndef Q_OS_LINUX
  {"actionPrintMap", "Print dialog of the system cannot be closed by the test"},
  {"actionPrintFlightplan", "Print dialog of the system cannot be closed by the test"},
#endif
});

// ==============================================================================================
class CommandTest :
  public QObject
{
  Q_OBJECT

private:
  MainWindow *window = nullptr;
  int numTriggered = 0, numDisabled = 0, numNotConnected = 0;

  /* Load plan again if a command removed it and select first row in all tables to enable as many commands as possible */
  void prepare()
  {
    if(NavApp::getRouteController()->getRouteConst().size() < 3)
      NavApp::getRouteController()->loadFlightplanRouteStrCmdOrDataExchange(QStringLiteral("EDDF EDDS EDDN"));

    const QList<QTableView *> tables = window->findChildren<QTableView *>();
    for(QTableView *table : tables)
    {
      if(table->model() != nullptr && table->model()->rowCount() > 0 && table->selectionModel() != nullptr &&
         !table->selectionModel()->hasSelection())
        table->selectRow(0);
    }
  }

private slots:
  void initTestCase()
  {
    window = NavApp::getMainWindow();

    // One entry for user features and logbook
    for(atools::sql::DataManagerBase *manager :
        std::initializer_list<atools::sql::DataManagerBase *>({NavApp::getUserdataManager(), NavApp::getLogdataManager()}))
    {
      SqlRecord record = manager->getEmptyRecord();
      if(record.contains("departure_ident"))
      {
        record.setValue("departure_ident", "EDDF");
        record.setValue("destination_ident", "EDDS");
        record.setValue("departure_time", QDateTime(QDate(2026, 1, 1), QTime(10, 0)));
      }
      else
      {
        record.setValue("type", "Bookmark");
        record.setValue("name", "Test");
        record.setValue("last_edit_timestamp", QDateTime(QDate(2026, 1, 1), QTime(10, 0)));
        record.setValue("lonx", 8.6);
        record.setValue("laty", 50.);
      }
      SqlTransaction transaction(manager->getDatabase());
      manager->insertOneRecord(record);
      transaction.commit();
    }
    NavApp::getUserdataSearch()->refreshData(false, false, true);
    NavApp::getLogdataSearch()->refreshData(false, false, true);
  }

  void command_data()
  {
    QTest::addColumn<QAction *>("action");
    const QList<QAction *> actions = window->findChildren<QAction *>(QRegularExpression(QStringLiteral("^action[A-Z]")));
    QSet<QString> names;
    for(QAction *action : actions)
    {
      if(!names.contains(action->objectName()))
        QTest::newRow(qPrintable(action->objectName())) << action;
      names.insert(action->objectName());
    }
  }

  void command()
  {
    QFETCH(QAction *, action);
    const QString name = action->objectName();
    if(SKIPPED.contains(name))
      QSKIP(qPrintable(SKIPPED.value(name)));

    if(!action->isSignalConnected(QMetaMethod::fromSignal(&QAction::triggered)) &&
       !action->isSignalConnected(QMetaMethod::fromSignal(&QAction::toggled)) && !action->isCheckable())
    {
      numNotConnected++; // Used in context menus only
      return;
    }

    prepare();
    if(!action->isEnabled())
    {
      numDisabled++;
      return;
    }

    // Allows to find command after a crash
    fprintf(stderr, "COMMAND %s\n", qPrintable(name));
    fflush(stderr);

    numTriggered++;
    shownErrorTexts.clear();
    const bool toggle = action->isCheckable() && (action->actionGroup() == nullptr || !action->actionGroup()->isExclusive());
    for(int i = 0; i < (toggle ? 2 : 1); i++)
    {
      action->trigger();
      QTest::qWait(20);
      QTRY_VERIFY2(!isDialogOpen(), "Dialog window does not close");
      QVERIFY2(shownErrorTexts.isEmpty(), qPrintable(shownErrorTexts.join(QStringLiteral(" | "))));
      QVERIFY(window->isVisible());
    }
  }

  void cleanupTestCase()
  {
    fprintf(stderr, "GUITEST commands: %d triggered, %d disabled, %d only for context menus, %d skipped\n",
            numTriggered, numDisabled, numNotConnected, static_cast<int>(SKIPPED.size()));
    QVERIFY(numTriggered > 200);
  }
};

QObject *createCommandTest()
{
  return new CommandTest;
}

#include "commandtest.moc"
