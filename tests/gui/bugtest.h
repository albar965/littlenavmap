#ifndef BUGTEST_H
#define BUGTEST_H

#include <QStringList>

#include <functional>

class QDialog;
class QObject;

/* Defined in guitest.cpp */

/* Called for each dialog before closing it. Returns true if the dialog was answered. Can be null. */
extern std::function<bool(QDialog *dialog)> dialogAnswer;

/* Texts of all message boxes and titles of other dialogs which were closed */
extern QStringList shownDialogTexts;

/* As above but only during startup */
extern QStringList startupDialogTexts;

/* Texts of all critical message boxes */
extern QStringList shownErrorTexts;

/* true if any dialog window is open which does not close itself */
bool isDialogOpen();

/* Defined in bugtest.cpp */
QObject *createBugTest();

/* Defined in commandtest.cpp */
QObject *createCommandTest();

/* Defined in formattest.cpp */
QObject *createFormatTest();

/* Defined in resulttest.cpp */
QObject *createResultTest();

/* Defined in menutest.cpp */
QObject *createMenuTest();

#endif // BUGTEST_H
