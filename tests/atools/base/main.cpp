#include "basetest.h"
#include <QApplication>
#include <QStandardPaths>

struct Entry { const char *name; TestCreator creator; };
static QList<Entry>& entries() { static QList<Entry> list; return list; }
TestRegistrar::TestRegistrar(const char *name, TestCreator creator) { entries().append({name, creator}); }

static QString res;
QString resDir() { return res; }
QString resFile(const QString& name, const QByteArray& content)
{
  QString path = res + '/' + name;
  QDir().mkpath(QFileInfo(path).path());
  if(!content.isNull())
  {
    QFile f(path);
    if(!f.open(QIODevice::WriteOnly) || f.write(content) != content.size()) qFatal("Cannot write test file");
  }
  return path;
}

// basetest <folder> [test class ...]
int main(int argc, char *argv[])
{
  qputenv("QT_QPA_PLATFORM", "offscreen");
  if(argc < 2) { fprintf(stderr, "Usage: basetest <empty folder for files> [TestClass ...]\n"); return 2; }
  QApplication::setOrganizationName("atools-basetest");
  QApplication::setApplicationName("basetest");
  QApplication::setApplicationVersion("1.2.3");
  QStandardPaths::setTestModeEnabled(true);
  QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
  QApplication app(argc, argv);
  res = QDir(QString::fromLocal8Bit(argv[1])).absolutePath();
  QDir().mkpath(res);
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, res);

  QStringList only = app.arguments().mid(2);
  std::sort(entries().begin(), entries().end(), [](const Entry& a, const Entry& b) {return qstrcmp(a.name, b.name) < 0;});
  int failed = 0;
  for(const Entry& e : std::as_const(entries()))
  {
    if(!only.isEmpty() && !only.contains(QString::fromLatin1(e.name))) continue;
    QScopedPointer<QObject> test(e.creator());
    failed += QTest::qExec(test.data(), {app.arguments().constFirst(), "-maxwarnings", "0", "-o", resFile("log.txt") + ",txt"});
    // Copy to standard output since Qt Test does not print there on Windows without console
    QFile log(resFile("log.txt"));
    if(log.open(QIODevice::ReadOnly)) { QByteArray text = log.readAll(); fwrite(text.constData(), 1, size_t(text.size()), stdout); }
    fflush(stdout);
  }
  printf("ALL DONE, failed %d\n", failed);
  return failed > 0;
}
