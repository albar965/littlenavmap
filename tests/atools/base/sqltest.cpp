// sql: util, query, record, script, transaction, export, data manager including undo
#include "basetest.h"
#include "atools.h"
#include "exception.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"
#include "sql/sqlscript.h"
#include "sql/sqltransaction.h"
#include "sql/sqlutil.h"
#include "sql/sqlexport.h"
#include "sql/sqlcolumn.h"
#include "sql/datamanagerbase.h"
#include <QTextStream>
#include <QAction>
#include <QRandomGenerator>
using namespace atools::sql;
#define S(x) QStringLiteral(x)

class SqlTest : public QObject
{
  Q_OBJECT
  SqlDatabase *db = nullptr;

  QStringList rows(const QString& sql)
  {
    QStringList l;
    SqlQuery q(sql, db); q.exec();
    while(q.next()) { QStringList r; for(int i = 0; i < q.record().count(); i++) r.append(q.isNull(i) ? S("NULL") : q.valueStr(i)); l.append(r.join('|')); }
    return l;
  }
  void script(const QString& s) { QString c(s); QTextStream t(&c); SqlScript(db, false).executeScript(t); }

private slots:
  void initTestCase()
  {
    QFile::remove(resDir() + S("/s.sqlite"));
    SqlDatabase::addDatabase(S("QSQLITE"), S("base"));
    db = new SqlDatabase(S("base"));
    db->setDatabaseName(resDir() + S("/s.sqlite"));
    db->open();
  }
  void cleanupTestCase() { db->close(); delete db; SqlDatabase::removeDatabase(S("base")); }

  void scripts()
  {
    script(S("-- comment ; here\ncreate table a (id integer primary key, -- c\n t text, /* block ; */ n double);\n/* x\n y */ insert into a values(1, 'x;--y/*z*/', 1.5);\n"
             "insert into a values(2, 'it''s \"q\"', null); insert into a (t) values('a  b');"));
    QCOMPARE(rows(S("select id, t, n from a order by id")), QStringList({S("1|x;--y/*z*/|1.5"), S("2|it's \"q\"|NULL"), S("3|a  b|NULL")}));
    bool thrown = false; try { script(S("insert into nothing values(1);")); } catch(const std::exception&) { thrown = true; } QVERIFY(thrown);
    script(S("update a set t = 'one\ntwo' where id = 3;"));
    {
      KNOWN_BUG("SqlScript adds a space after a line break inside a string literal");
      QCOMPARE(rows(S("select t from a where id = 3")), QStringList({S("one\ntwo")}));
    }
    script(S("update a set t = 'last' where id = 3"));
    KNOWN_BUG("SqlScript ignores silently a last statement without semicolon");
    QCOMPARE(rows(S("select t from a where id = 3")), QStringList({S("last")}));
  }

  void util()
  {
    db->commit();
    SqlUtil u(db);
    script(S("create table b (b_id integer primary key, name varchar(10), v integer); insert into b values(1,'A',10); insert into b values(5,'B',20); insert into b values(7,'B',null); create table empty (x integer);"));
    QVERIFY(u.hasTable(S("b")) && !u.hasTable(S("bb")) && u.hasTableAndColumn(S("b"), S("v")) && !u.hasTableAndColumn(S("b"), S("w")) && u.hasTableAndRows(S("b")) && !u.hasTableAndRows(S("empty")));
    QCOMPARE(u.rowCount(S("b")), 3); QCOMPARE(u.rowCount(S("b"), S("name = 'B'")), 2);
    QVERIFY(u.hasRows(S("b"), S("v = 20")) && !u.hasRows(S("b"), S("v = 21")));
    QCOMPARE(u.getMaxId(S("b"), S("b_id")), 7); QCOMPARE(u.getMaxId(S("empty")), 0);
    QCOMPARE(u.getTableColumnAndDistinctRows(S("b"), S("name")), 2);
    QCOMPARE(u.buildColumnList(S("b"), {S("v")}), QStringList({S("b_id"), S("name")}));
    QCOMPARE(u.buildColumnListIf(S("b"), {S("v"), S("zz")}), QStringList({S("v")}));
    QSet<int> ids; u.getIds(ids, S("b"), S("b_id"), S("name = 'B'")); QCOMPARE(ids, QSet<int>({5, 7}));
    QCOMPARE(u.getValueInt(S("select v from b where b_id = 5")), 20); QCOMPARE(u.getValueInt(S("select v from b where b_id = 99"), -3), -3); QCOMPARE(u.getValueStr(S("select name from b where b_id = 1")), S("A"));
    QVERIFY(u.addColumnIf(S("b"), S("w"), S("integer"))); QVERIFY(!u.addColumnIf(S("b"), S("w"), S("integer")));
    // Insert and update statements
    { SqlQuery q(db); q.prepare(u.buildInsertStatement(S("b"))); q.bindValue(S(":b_id"), 8); q.bindValue(S(":name"), S("C")); q.bindValue(S(":v"), 1); q.bindValue(S(":w"), 2); q.exec(); QCOMPARE(q.numRowsAffected(), 1); }
    { SqlQuery q(db); q.prepare(u.buildUpdateStatement(S("b"), S("b_id = :id"), {S("b_id")})); q.bindValue(S(":id"), 8); q.bindValue(S(":name"), S("D")); q.bindValue(S(":v"), 3); q.bindValue(S(":w"), 4); q.exec(); }
    QCOMPARE(rows(S("select * from b where b_id = 8")), QStringList({S("8|D|3|4")}));
    u.updateColumnInTable(S("b"), S("b_id"), {S("v")}, {S("w")}, [](const SqlQuery& f, SqlQuery& t) -> bool { if(f.isNull(S("v"))) return false; t.bindValue(S(":w"), f.valueInt(S("v")) * 2); return true; });
    QCOMPARE(rows(S("select b_id, w from b order by b_id")), QStringList({S("1|20"), S("5|40"), S("7|NULL"), S("8|6")}));
    script(S("create table c as select * from b where 0;"));
    { SqlQuery f(u.buildSelectStatement(S("b")), db); f.exec(); SqlQuery t(db); t.prepare(u.buildInsertStatement(S("c"))); QCOMPARE(SqlUtil::copyResultValues(f, t), 4); }
    QCOMPARE(rows(S("select * from c")), rows(S("select * from b")));
    QCOMPARE(u.bindAndExec(S("delete from c where v > :x"), S(":x"), 9), 2);
    QCOMPARE(SqlColumn::getColumnList({SqlColumn(S("a"), S("A")), SqlColumn(S("b"), S("B"))}).count(','), 1);
  }

  void transaction()
  {
    db->commit();
    { SqlTransaction t(db); db->exec(S("delete from b")); }
    QCOMPARE(rows(S("select count(1) from b")), QStringList({S("4")}));
    { SqlTransaction t(db); db->exec(S("delete from b where b_id = 8")); t.commit(); }
    QCOMPARE(rows(S("select count(1) from b")), QStringList({S("3")}));
    try { SqlTransaction t(db); db->exec(S("delete from b")); throw atools::Exception(S("x")); } catch(const std::exception&) { }
    QCOMPARE(rows(S("select count(1) from b")), QStringList({S("3")}));
  }

  void record()
  {
    SqlRecord r; r.appendField(S("a"), QMetaType::fromType<int>()); r.appendFieldAndValue(S("b"), S("x")); r.setValue(S("a"), 5);
    QCOMPARE(r.valueInt(S("a")), 5); QCOMPARE(r.valueStr(S("b")), S("x")); QCOMPARE(r.valueInt(S("zz"), 9), 9); QVERIFY(r.contains(S("a")) && !r.contains(S("zz")));
    r.setNull(S("a")); QVERIFY(r.isNull(S("a")));
    r.remove(S("a")); QCOMPARE(r.fieldNames(), QStringList({S("b")}));
    bool thrown = false; try { r.value(S("zz")); } catch(const std::exception&) { thrown = true; } QVERIFY(thrown);
  }

  void exporting()
  {
    SqlExport e;
    QCOMPARE(e.getResultSetRow(QVariantList({1, S("a,b"), S("q\"r"), QVariant(), 1.5, S("x\ny"), S(" ")})), S("1,\"a,b\",\"q\"\"r\",,1.500000,\"x\ny\",\" \"\n"));
    QCOMPARE(e.getResultSetHeader(QStringList({S("a"), S("b,c")})), S("a,\"b,c\"\n"));
    { KNOWN_BUG("SqlExport::getResultSetHeader() does not quote the first column"); QCOMPARE(e.getResultSetHeader(QStringList({S("a,b"), S("c")})), S("\"a,b\",c\n")); }
    QString out; QTextStream t(&out);
    e.setMaxValues(2); SqlQuery q(S("select b_id from b order by b_id"), db); q.exec();
    e.printResultSet(q, t); t.flush();
    KNOWN_BUG("SqlExport::printResultSet() writes one row more than setMaxValues()");
    QCOMPARE(out, S("b_id\n1\n5\n"));
  }

  void undo()
  {
    db->commit();
    const QString create = resFile(S("sc.sql"), "create table point (point_id integer primary key, name varchar(50), val integer, data blob);");
    const QString undoSql = resFile(S("su.sql"), "create table undo_data (undo_data_id integer primary key, undo_group_id integer not null, undo_type varchar(1) not null, point_id integer, name varchar(50), val integer, data blob);\n"
                                                 "create table undo_current (undo_group_id integer not null);\ninsert into undo_current (undo_group_id) values(0);");
    const QString drop = resFile(S("sd.sql"), "drop table if exists point; drop table if exists undo_data; drop table if exists undo_current;");
    DataManagerBase m(db, S("point"), S("point_id"), {create}, undoSql, drop);
    QVERIFY(!m.hasSchema()); m.createSchema(false); QVERIFY(m.hasSchema() && !m.hasData() && m.hasUndoSchema() && m.isUndoActive());
    m.setTextSuffix(S("Point"), S("Points"));
    QAction ua, ra; m.setActions(&ua, &ra);
    QVERIFY(!ua.isEnabled() && !ra.isEnabled() && !m.canUndo() && !m.canRedo());
    const QString sel = S("select * from point order by point_id");

    // Random operations compared with recorded states =================
    QRandomGenerator r(4711);
    QList<QStringList> states({rows(sel)});
    for(int i = 0; i < 60; i++)
    {
      QSet<int> ids; for(const QString& s : rows(S("select point_id from point"))) if(r.bounded(3) == 0) ids.insert(s.toInt());
      SqlRecord rec = m.getEmptyRecord(); rec.setValue(S("name"), QStringLiteral("n%1").arg(i)); rec.setValue(S("val"), i);
      if(i % 7 == 0) rec.setValue(S("data"), QByteArray("\0\1\2", 3));
      int op = r.bounded(6);
      if(op <= 1 || ids.isEmpty()) m.insertOneRecord(rec);
      else if(op == 2) m.insertRecords({rec, rec, rec});
      else if(op == 3) { SqlRecord up; up.appendFieldAndValue(S("name"), QStringLiteral("u%1").arg(i)); m.updateRecords(up, ids); }
      else if(op == 4) m.updateField(S("val"), ids, i + 1000);
      else if(r.bounded(3) == 0) m.deleteAllRows(); else m.deleteRows(ids);
      states.append(rows(sel));
    }
    for(int round = 0; round < 2; round++)
    {
      for(int i = states.size() - 2; i >= 0; i--) { QVERIFY(m.canUndo()); m.undo(); QCOMPARE(rows(sel), states.at(i)); }
      QVERIFY(!m.canUndo() && m.canRedo() && !ua.isEnabled() && ra.isEnabled());
      for(int i = 1; i < states.size(); i++) { QVERIFY(m.canRedo()); m.redo(); QCOMPARE(rows(sel), states.at(i)); }
      QVERIFY(m.canUndo() && !m.canRedo());
    }
    // New instance reads the state from the database
    for(int i = 0; i < 5; i++) m.undo();
    { DataManagerBase m2(db, S("point"), S("point_id"), {create}, undoSql, drop); QVERIFY(m2.canUndo() && m2.canRedo()); m2.redo(); QCOMPARE(rows(sel), states.at(states.size() - 5)); m2.undo(); }
    // Change truncates redo
    SqlRecord rec = m.getEmptyRecord(); rec.setValue(S("name"), S("x")); m.insertOneRecord(rec);
    QVERIFY(!m.canRedo());
    m.clearUndoRedoData(); QVERIFY(!m.canUndo() && !m.canRedo());

    // Texts
    m.deleteAllRows(); m.clearUndoRedoData();
    m.insertRecords({rec, rec, rec}); QCOMPARE(m.undoStepName(), S("Undo adding of 3 Points")); QCOMPARE(m.getUndoStepCount(), 3); QCOMPARE(ua.text(), S("&Undo adding of 3 Points"));
    m.updateField(S("val"), {m.getCurrentId(), m.getCurrentId() - 1}, 5); QCOMPARE(m.undoStepName(), S("Undo editing of two Points"));
    m.deleteOneRow(m.getCurrentId()); QCOMPARE(m.undoStepName(), S("Undo deleting of one Point"));
    m.undo(); QCOMPARE(m.redoStepName(), S("Redo deleting of one Point"));
    bool thrown = false; try { m.deleteAllRows(S("point")); } catch(const std::exception&) { thrown = true; } QVERIFY(thrown);

    // Bulk insert
    m.clearUndoRedoData();
    int before = m.rowCount();
    { DataManagerUndoHandler h(&m, m.getCurrentId() + 1); db->exec(S("insert into point (name) values('b1')")); db->exec(S("insert into point (name) values('b2')")); h.inserted(); h.inserted(); h.finish(); }
    QCOMPARE(m.rowCount(), before + 2); QCOMPARE(m.getUndoStepCount(), 2);
    m.undo(); QCOMPARE(m.rowCount(), before); m.redo(); QCOMPARE(m.rowCount(), before + 2);

    // Maximum number of steps
    m.clearUndoRedoData(); m.setMaximumUndoSteps(20);
    for(int i = 0; i < 200; i++) m.insertOneRecord(rec);
    int steps = 0; while(m.canUndo() && steps < 300) { m.undo(); steps++; }
    QVERIFY2(steps >= 20 && steps <= 32, qPrintable(QString::number(steps)));

    // Given id - "If id is not -1 given id will be used"
    m.insertOneRecord(rec, 5000); QVERIFY(m.hasRecord(5000));
    SqlRecord withId = m.getRecord(5000);
    try { m.insertOneRecord(withId, 6000); } catch(const std::exception&) { db->rollback(); }
    KNOWN_BUG("insertOneRecord() ignores the given id if the record has one, against its description");
    QVERIFY(m.hasRecord(6000));
  }
};
REGISTER_TEST(SqlTest)
#include "sqltest.moc"
