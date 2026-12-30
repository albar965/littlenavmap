#include "common.h"
#include "exception.h"
using atools::sql::SqlDatabase;
using atools::sql::SqlQuery;
using namespace atools::fs;

Db::Db(const QString& file)
{
  static int n = 0;
  name = QString("scn%1").arg(n++);
  SqlDatabase::addDatabase("QSQLITE", name);
  db = new SqlDatabase(name);
  db->setDatabaseName(file);
  db->open();
}
Db::~Db()
{
  if(db->isOpen())
    db->close();
  delete db;
  SqlDatabase::removeDatabase(name);
}
void Db::exec(const QString& sql) { SqlQuery q(db); q.exec(sql); }
QVariant Db::v(const QString& sql)
{
  SqlQuery q(db);
  q.exec(sql);
  return q.next() ? q.value(0) : QVariant("no row");
}
QStringList Db::list(const QString& sql)
{
  SqlQuery q(db);
  q.exec(sql);
  QStringList r;
  while(q.next())
  {
    QStringList l;
    for(int i = 0; i < q.record().count(); i++)
      l.append(q.value(i).isNull() ? "NULL" : q.value(i).toString());
    r.append(l.join('|'));
  }
  return r;
}
void writeFile(const QString& path, const QByteArray& data)
{
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  if(!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
    qFatal("Cannot write %s", qPrintable(path));
}
QByteArray magdecFile(int numLon)
{
  Bytes b;
  b.u8(1).zero(0x7f).u16(numLon).u16(181).u8(1).u8(1).u16(0x2006);
  for(int i = 0; i < 360 * 181; i++)
    b.u16(619);
  return b.d;
}
FakeSim::FakeSim()
{
  cfg = "[General]\nTitle=Test\nDescription=Test\nClean_on_Exit=TRUE\n";
}
void FakeSim::area(const QString& title, const QString& local, const QMap<QString, QByteArray>& files, bool active)
{
  num++;
  cfg += QString("\n[Area.%1]\nTitle=%2\nLocal=%3\nLayer=%4\nActive=%5\nRequired=FALSE\nRemote=\n").
         arg(num, 3, 10, QChar('0')).arg(title, local).arg(num).arg(active ? "TRUE" : "FALSE");
  QDir().mkpath(path(local + "/scenery"));
  for(auto it = files.begin(); it != files.end(); ++it)
    writeFile(path(local + "/scenery/" + it.key()), it.value());
}
NavDatabaseOptions FakeSim::options(FsPaths::SimulatorType type)
{
  NavDatabaseOptions o;
  o.setSimulatorType(type);
  o.setBasepath(dir.path());
  o.setSceneryFile(path("scenery.cfg"));
  o.setReadInactive(false);
  o.setReadAddOnXml(false); // Never look into the folders of an installed simulator
  o.setDeletes(true);
  o.setDeduplicate(true);
  o.setResolveAirways(true);
  o.setWriteIncompleteObjects(true);
  o.setCallDefaultCallback(false);
  o.setProgressCallback([](const NavDatabaseProgress&) { return false; });
  return o;
}
ResultFlags FakeSim::compile(Db& db, NavDatabaseOptions& opts, NavDatabaseErrors& errors)
{
  writeFile(path("scenery.cfg"), cfg.toLocal8Bit());
  // Missing magdec.bgl is an error message. World set for the whole world with 3.4 degrees east = 65536 * 3.4 / 360
  // Use folder created by area(). Having "scenery" and "Scenery" on Linux gives random results since any of them is used.
  const QString magdecPath = path(QFileInfo::exists(path("Scenery/Base/scenery")) ? "Scenery/Base/scenery/magdec.bgl" :
                                  "Scenery/Base/Scenery/magdec.bgl");
  if(magdec && !QFile::exists(magdecPath))
    writeFile(magdecPath, magdecFile(360));
  NavDatabase nav(opts, *db, &errors, "test");
  try
  {
    return nav.compileDatabase();
  }
  catch(std::exception& e)
  {
    qWarning() << "EXCEPTION" << e.what();
    throw;
  }
}
ResultFlags FakeSim::compile(Db& db)
{
  NavDatabaseOptions o = options();
  NavDatabaseErrors e;
  return compile(db, o, e);
}
