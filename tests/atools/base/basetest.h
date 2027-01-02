#ifndef BASETEST_H
#define BASETEST_H
#include <QtTest>
#include <cmath>

/* Folder for all files written by the tests. First command line argument. */
QString resDir();
QString resFile(const QString& name, const QByteArray& content = QByteArray());

/* Register test class in main() */
typedef QObject *(*TestCreator)();
struct TestRegistrar { TestRegistrar(const char *name, TestCreator creator); };
#define REGISTER_TEST(CLASS) static TestRegistrar registrar ## CLASS(#CLASS, []() -> QObject * {return new CLASS;});

/* Known bug: Shows as XFAIL now and as XPASS (test failure) once corrected */
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)

/* Compare with tolerance and message */
#define NEAR(actual, expected, tolerance) \
  QVERIFY2(std::abs(double(actual) - double(expected)) <= double(tolerance), \
           qPrintable(QStringLiteral("%1: actual %2 expected %3").arg(QStringLiteral(#actual)).arg(double(actual), 0, 'g', 12).arg(double(expected), 0, 'g', 12)))
#endif
