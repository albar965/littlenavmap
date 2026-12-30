#include "tests.h"
#include <QApplication>
#include <QByteArray>
#include <QStandardPaths>
#include <cstdio>
#include <vector>
#include <cstring>

static bool verbose = false;
static void quiet(QtMsgType t, const QMessageLogContext&, const QString& m)
{
  if(verbose || t == QtFatalMsg)
    fprintf(stderr, "%s\n", m.toUtf8().constData());
}

/* First argument can be the name of one group: bgl, database, files, dfd, simconnect */
int main(int argc, char **argv)
{
  Q_INIT_RESOURCE(atools);
  verbose = qEnvironmentVariableIsSet("SCENERY_VERBOSE");
  QStandardPaths::setTestModeEnabled(true);
  QCoreApplication::setOrganizationName("atools-test");
  QCoreApplication::setApplicationName("scenerytest");
  QApplication app(argc, argv);
  if(!verbose)
    qInstallMessageHandler(quiet);
  struct { const char *name; int (*run)(int, char **); } groups[] = {
    {"bgl", runBglTest}, {"database", runDatabaseTest}, {"files", runSceneFilesTest}, {"dfd", runDfdTest},
    {"simconnect", runSimConnectTest}};
  const char *only = nullptr;
  std::vector<char *> args{argv[0]};
  for(int i = 1; i < argc; i++)
  {
    bool isGroup = false;
    for(auto& g : groups)
      isGroup |= i == 1 && strcmp(argv[i], g.name) == 0;
    if(isGroup) only = argv[i]; else args.push_back(argv[i]);
  }
  int failed = 0;
  for(auto& g : groups)
    if(only == nullptr || strcmp(only, g.name) == 0)
    {
      // Results as one text file for each group
      std::vector<char *> a = args;
      QByteArray opt("-o"), file = QByteArray(g.name) + ".txt,txt";
      a.push_back(opt.data());
      a.push_back(file.data());
      failed += g.run(int(a.size()), a.data());
    }
  return failed;
}
