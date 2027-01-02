#pragma once
#include "bglwriter.h"
#include "tests.h"
#include "fs/navdatabase.h"
#include "fs/navdatabaseerrors.h"
#include "fs/navdatabaseoptions.h"
#include "fs/navdatabaseprogress.h"
#include "geo/pos.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"
#include <QTemporaryDir>
#include <QtTest>

#define KNOWN(what) QEXPECT_FAIL("", what, Continue)
#define COMPARE(a, b) QCOMPARE(a, b)
#define NEAR(a, b, eps) QVERIFY2(std::abs(double(a) - double(b)) <= (eps), \
                                 qPrintable(QString("%1: actual %2 expected %3").arg(#a).arg(double(a), 0, 'g', 10).arg(double(b), 0, 'g', 10)))

/* SQLite database in memory (or file) which is closed and removed at the end */
class Db
{
public:
  explicit Db(const QString& file = ":memory:");
  ~Db();
  atools::sql::SqlDatabase& operator*() { return *db; }
  atools::sql::SqlDatabase *operator->() { return db; }
  QVariant v(const QString& sql);          // First column of first row
  QString s(const QString& sql) { return v(sql).toString(); }
  int i(const QString& sql) { return v(sql).toInt(); }
  double f(const QString& sql) { return v(sql).toDouble(); }
  QStringList list(const QString& sql);    // All columns joined by | one string for each row. NULL for null
  void exec(const QString& sql);
private:
  QString name;
  atools::sql::SqlDatabase *db;
};

void writeFile(const QString& path, const QByteArray& data);
inline QString feet(double m) { return QString::number(std::lround(m / 0.3048)); }
inline int ft(double m) { return int(std::lround(m / 0.3048)); }

QByteArray magdecFile(int numLon);

/* Folder of a pretended FSX or P3D with a scenery.cfg */
struct FakeSim
{
  QTemporaryDir dir;
  QString cfg;
  int num = 0;
  bool magdec = true; // Write a file for the magnetic variation
  FakeSim();
  QString path(const QString& p) const { return dir.path() + "/" + p; }
  void area(const QString& title, const QString& local, const QMap<QString, QByteArray>& files, bool active = true);
  atools::fs::NavDatabaseOptions options(atools::fs::FsPaths::SimulatorType type = atools::fs::FsPaths::FSX);
  atools::fs::ResultFlags compile(Db& db, atools::fs::NavDatabaseOptions& opts, atools::fs::NavDatabaseErrors& errors);
  atools::fs::ResultFlags compile(Db& db);
};
