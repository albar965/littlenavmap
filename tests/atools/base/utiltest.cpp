// util, io, zip, settings, gpx
#include "basetest.h"
#include "atools.h"
#include "exception.h"
#include "geo/linestring.h"
#include "geo/calculations.h"
#include "util/props.h"
#include "util/properties.h"
#include "util/htmlbuilder.h"
#include "util/fileoperations.h"
#include "util/filesystemwatcher.h"
#include "util/simplecrypt.h"
#include "util/xmlstreamreader.h"
#include "util/xmlstreamwriter.h"
#include "util/version.h"
#include "util/timedcache.h"
#include "util/average.h"
#include "util/csvreader.h"
#include "util/csvfilereader.h"
#include "util/csvexporter.h"
#include "util/polygontools.h"
#include "util/heap.h"
#include "util/str.h"
#include "util/filechecker.h"
#include "util/contextsaver.h"
#include "io/binarystream.h"
#include "io/binaryutil.h"
#include "io/inireader.h"
#include "io/fileroller.h"
#include "io/tempfile.h"
#include "zip/gzip.h"
#include "zip/zipreader.h"
#include "zip/zipwriter.h"
#include "fs/gpx/gpxio.h"
#include "fs/gpx/gpxtypes.h"
#include "settings/settings.h"
#include <QRandomGenerator>
#include <QXmlStreamReader>
#include <QStandardItemModel>
#include <QTableView>
using namespace atools::util;
using namespace atools::geo;
#define S(x) QStringLiteral(x)

class UtilTest : public QObject
{
  Q_OBJECT
private slots:
  void props()
  {
    const QVariantList values({true, 5, -5, 200, -200, 40000, -40000, 70000, -70000, 5000000000LL, -5000000000LL, 1.5f, 2.25, S("Zürich"), QString(300, 'x'), QString(70000, 'y'),
                               QByteArray("\0\1\2", 3), QByteArray(300, 'b')});
    Props p;
    int key = 0;
    for(const QVariant& v : values) p.addProp(Prop(key++, v));
    p.addProp(Prop(200));
    QByteArray ba;
    { QDataStream out(&ba, QIODevice::WriteOnly); out << p; }
    Props q;
    { QDataStream in(ba); in >> q; QVERIFY(in.atEnd()); }
    QCOMPARE(q.size(), p.size());
    for(int i = 0; i < values.size(); i++)
    {
      Prop pr = q.getProp(i);
      QVERIFY(pr.isValid());
      QCOMPARE(pr.getKey(), i);
      switch(values.at(i).typeId())
      {
        case QMetaType::Bool: QCOMPARE(pr.getValueBool(), true); break;
        case QMetaType::Int: QCOMPARE(pr.getValueInt(), values.at(i).toInt()); break;
        case QMetaType::LongLong: QCOMPARE(pr.getValueLongLong(), values.at(i).toLongLong()); break;
        case QMetaType::Float: QCOMPARE(pr.getValueFloat(), values.at(i).toFloat()); break;
        case QMetaType::Double: QCOMPARE(pr.getValueDouble(), values.at(i).toDouble()); break;
        case QMetaType::QString: QCOMPARE(pr.getValueString(), values.at(i).toString()); break;
        case QMetaType::QByteArray: QCOMPARE(pr.getValueBytes(), values.at(i).toByteArray()); break;
      }
    }
    QVERIFY(!q.getProp(999).isValid());
    QVERIFY(q.contains(200));
    // Small numbers use small storage: number 5 needs less than 70000
    QByteArray b1, b2;
    { QDataStream o1(&b1, QIODevice::WriteOnly); o1 << Prop(1, 5); QDataStream o2(&b2, QIODevice::WriteOnly); o2 << Prop(1, 70000); }
    QVERIFY(b1.size() < b2.size());

    Properties pp;
    pp.setPropertyStr(S("a"), S("text")); pp.setPropertyInt(S("i"), -7); pp.setPropertyBool(S("b"), true); pp.setPropertyFloat(S("f"), 1.25f);
    pp.setPropertyStrList(S("l"), {S("x"), S("y")});
    Properties p2(pp.asByteArray()), p3;
    p3.readString(pp.writeString() + S("# comment\n"));
    for(const Properties& x : {p2, p3})
    {
      QCOMPARE(x.size(), 5);
      QCOMPARE(x.getPropertyStr(S("a")), S("text")); QCOMPARE(x.getPropertyInt(S("i")), -7); QCOMPARE(x.getPropertyBool(S("b")), true);
      QCOMPARE(x.getPropertyFloat(S("f")), 1.25f); QCOMPARE(x.getPropertyStrList(S("l")), QStringList({S("x"), S("y")}));
    }
    p3.readString(S("url=a?b=c\n"));
    KNOWN_BUG("Properties::read() cuts value at second =");
    QCOMPARE(p3.getPropertyStr(S("url")), S("a?b=c"));
  }

  void crypt()
  {
    SimpleCrypt c(0x1234567890abcdefULL), wrong(0x1234567890abcdeeULL);
    int undetected = 0;
    for(const QString& t : {S("secret"), QString::fromUtf8("Пароль Zürich"), QString(2000, 'a')})
      for(auto comp : {SimpleCrypt::CompressionAuto, SimpleCrypt::CompressionAlways, SimpleCrypt::CompressionNever})
        for(auto prot : {SimpleCrypt::ProtectionNone, SimpleCrypt::ProtectionChecksum, SimpleCrypt::ProtectionHash})
        {
          c.setCompressionMode(comp); c.setIntegrityProtectionMode(prot);
          QString e = c.encryptToString(t);
          QVERIFY(!e.contains(t));
          QCOMPARE(c.decryptToString(e), t);
          if(prot != SimpleCrypt::ProtectionNone)
          {
            QCOMPARE(wrong.decryptToString(e), QString());
            if(int(wrong.lastError()) != int(SimpleCrypt::ErrorIntegrityFailed)) undetected++;
          }
        }
    {
      KNOWN_BUG("SimpleCrypt checksum uses const char * and stops at first null byte - compressed data is not protected");
      QCOMPARE(undetected, 0);
    }
    SimpleCrypt none;
    QCOMPARE(none.encryptToString(S("x")), QString());
    QCOMPARE(int(none.lastError()), int(SimpleCrypt::ErrorNoKeySet));
  }

  void version()
  {
    const QStringList order({S("2.8.12"), S("3.0.0.beta"), S("3.0.0.rc1"), S("3.0.0.rc2"), S("3.0.0"), S("3.0.1"), S("3.2.5"), S("3.10.0")});
    for(int i = 0; i < order.size(); i++)
      for(int j = 0; j < order.size(); j++)
        QVERIFY2((Version(order.at(i)) < Version(order.at(j))) == (i < j), qPrintable(order.at(i) + ' ' + order.at(j)));
    Version v(S("3.0.6.rc2"));
    QCOMPARE(v.getMajor(), 3); QCOMPARE(v.getMinor(), 0); QCOMPARE(v.getPatchlevel(), 6); QCOMPARE(v.getNameSubVersion(), 2);
    QVERIFY(v.isReleaseCandidate() && !v.isStable() && Version(S("3.0.6")).isStable() && Version(S("3.0.0.beta")).isBeta() && Version(S("3.0.0.develop")).isDevelop());
    QVERIFY(!Version(S("garbage")).isValid());
  }

  void caches()
  {
    TimedCache<int, QString> t(1);
    t.insert(1, S("a"));
    QVERIFY(t.contains(1)); QCOMPARE(*t.value(1), S("a")); QVERIFY(t.value(2) == nullptr);
    QTest::qWait(1200);
    QVERIFY(t.isTimedOut(1)); QCOMPARE(t.valueCopyAndTimeout(1), S("a")); QCOMPARE(t.size(), 0);

    MovingAverage a(5);
    QList<float> last;
    int wrong = 0;
    for(int i = 0; i < 40; i++)
    {
      float x = float(i * i % 37);
      a.addSample(x); last.append(x); if(last.size() > 5) last.removeFirst();
      double sum = 0.; for(float f : last) sum += f;
      if(std::abs(a.getAverage() - sum / last.size()) > 0.001) wrong++;
    }
    KNOWN_BUG("MovingAverage skips an index when resetting the counter - oldest value is not replaced");
    QCOMPARE(wrong, 0);
    MovingAverageTime mt(1000);
    mt.startSamples(1000);
    for(int i = 1; i <= 20; i++) mt.addSamples(10.f, 20.f, 1000 + i * 100);
    float a1, a2; mt.getAverages(a1, a2);
    NEAR(a1, 10., 0.01); NEAR(a2, 20., 0.01);

    Heap<int, float> h(10);
    for(int i : {5, 1, 4, 2, 3}) h.push(i, float(i));
    h.change(5, 0.5f); h.changeOrPush(6, 0.1f);
    QList<int> out; while(!h.isEmpty()) out.append(h.popData());
    QCOMPARE(out, QList<int>({6, 5, 1, 2, 3, 4}));
    Str<4> s(S("ABCDEF"));
    QCOMPARE(QString(s.getString()), S("ABC"));
    bool flag = false; { ContextSaverBool c(flag); QVERIFY(flag); } QVERIFY(!flag);
  }

  void csv()
  {
    CsvReader r;
    r.readCsvLine(S("a, b ,\"c,d\",\"e \"\"f\"\"\",,g"));
    QCOMPARE(r.getValues(), QStringList({S("a"), S("b"), S("c,d"), S("e \"f\""), S(""), S("g")}));
    r.reset();
    CsvFileReader f;
    f.readCsvFile(resFile(S("u/x.csv"), "1,\"two\nlines\",3\n4,5,6\n"));
    QCOMPARE(f.getValues().size(), 2);
    QCOMPARE(f.getValues().at(0), QStringList({S("1"), S("two\nlines"), S("3")}));

    QStandardItemModel m(2, 3);
    m.setHorizontalHeaderLabels({S("A"), S("B"), S("C")});
    for(int row = 0; row < 2; row++) for(int c = 0; c < 3; c++) m.setItem(row, c, new QStandardItem(QStringLiteral("%1;%2").arg(row).arg(c)));
    QTableView v; v.setModel(&m);
    CsvExporter e(&v); e.setHeader(true);
    QStringList lines = e.exportTable().split('\n', Qt::SkipEmptyParts);
    QCOMPARE(lines, QStringList({S("A;B;C"), S("\"0;0\";\"0;1\";\"0;2\""), S("\"1;0\";\"1;1\";\"1;2\"")}));
    QCOMPARE(e.getNumRowsExported(), 2);
    v.setColumnHidden(1, true); v.selectRow(1); e.setHeader(false);
    QCOMPARE(e.exportTableSelection().trimmed(), S("\"1;0\";\"1;2\""));
  }

  void html()
  {
    HtmlBuilder h(false, false);
    h.p(S("a<b")).b(S("x")).table().row2(S("N"), S("V"));
    QCOMPARE(h.getTableRows(), 1);
    h.tableEnd();
    // Well formed
    QXmlStreamReader x(S("<r>") + QString(h.getHtml()).replace(S("&nbsp;"), S(" ")) + S("</r>"));
    while(!x.atEnd()) x.readNext();
    QVERIFY2(!x.hasError(), qPrintable(x.errorString() + h.getHtml()));
    QVERIFY(h.getHtml().contains(S("a&lt;b")));
    QCOMPARE(h.clear().getHtml(), QString());
    QCOMPARE(h.tableIf().tableEndIf().getHtml(), QString());

    QXmlStreamReader j(S("<r>") + HtmlBuilder::joinP(QStringList({S("a"), S("b")})) + S("</r>"));
    while(!j.atEnd()) j.readNext();
    KNOWN_BUG("HtmlBuilder::joinP() uses <p/> instead of </p> as separator");
    QVERIFY(!j.hasError());

    HtmlBuilder v(true, false);
    v.table().row2Var(S("a"), 1).row2Var(S("b"), 2);
    KNOWN_BUG("HtmlBuilder::row2Var() counts rows twice - background does not alternate");
    QCOMPARE(v.getTableRows(), 2);
    HtmlBuilder e(false, false);
    e.table().row2Error(S("n"), S("v"), html::NONE, QColor(1, 2, 3));
    KNOWN_BUG("HtmlBuilder::row2Error() passes background as text color");
    QVERIFY(e.getHtml().contains(S("background-color:#010203")) || e.getHtml().contains(S("bgcolor=\"#010203\"")));
    QCOMPARE(HtmlBuilder::toEntities(QString::fromUtf8("a€")), S("a&#8364;"));
    HtmlBuilder link(false, false);
    QVERIFY(link.text(S("see https://a.b/c now"), html::AUTOLINK).getHtml().contains(S("href=\"https://a.b/c\"")));
  }

  void polygon()
  {
    // y goes down on screen. Right, down, left is clockwise
    QPolygonF cw({QPointF(0, 0), QPointF(10, 0), QPointF(10, 10), QPointF(0, 10)});
    QPolygonF ccw = cw; std::reverse(ccw.begin(), ccw.end());
    QCOMPARE(int(getPolygonOrientation(cw)), int(CLOCKWISE));
    QCOMPARE(int(getPolygonOrientation(ccw)), int(COUNTERCLOCKWISE));
    QCOMPARE(int(getPolygonOrientation(QPolygonF({QPointF(0, 0), QPointF(1, 1)}))), int(INVALID_TOO_SMALL));
    // All rotations and additional points on edges, compared with sign of area
    QRandomGenerator r(8);
    int wrong = 0, wrongCollinear = 0;
    for(int n = 0; n < 2000; n++)
    {
      QPolygonF p;
      int cnt = 3 + r.bounded(8);
      double off = r.bounded(6.28);
      for(int i = 0; i < cnt; i++) p << QPointF(100. + cos(off + i * 2 * M_PI / cnt) * (20. + r.bounded(60.)), 100. + sin(off + i * 2 * M_PI / cnt) * (20. + r.bounded(60.)));
      if(cnt < 5) continue;
      double area = 0.; for(int i = 0; i < cnt; i++) { QPointF a = p.at(i), b = p.at((i + 1) % cnt); area += a.x() * b.y() - b.x() * a.y(); }
      if((getPolygonOrientation(p) == CLOCKWISE) != (area > 0.)) wrong++;
    }
    for(int shift = 0; shift < 6; shift++)
    {
      // Rectangle having additional points on upper and lower edge
      QList<QPointF> l({QPointF(105, 5), QPointF(110, 5), QPointF(120, 5), QPointF(120, 30), QPointF(110, 30), QPointF(105, 30)});
      std::rotate(l.begin(), l.begin() + shift, l.end());
      if(getPolygonOrientation(QPolygonF(l)) != CLOCKWISE) wrongCollinear++;
      std::reverse(l.begin(), l.end());
      if(getPolygonOrientation(QPolygonF(l)) != COUNTERCLOCKWISE) wrongCollinear++;
    }
    qInfo() << "orientation wrong" << wrong << "collinear" << wrongCollinear << "of 12";
    QCOMPARE(wrong, 0);
    KNOWN_BUG("findCornerPoint() compares y with x - wrong orientation for points on a horizontal edge");
    QCOMPARE(wrongCollinear, 0);

    // Lines fully in screen
    QRectF screen(0, 0, 100, 100);
    PolygonLineDistances d = PolygonLineDistance::getLongPolygonLines(QPolygonF({QPointF(10, 10), QPointF(90, 10), QPointF(90, 50), QPointF(10, 50)}), screen, 5, 0.f);
    QVERIFY(!d.isEmpty()); NEAR(d.constFirst().getLength(), 80., 0.01);
    // Large polygon: One line crosses the screen but no line is fully inside
    d = PolygonLineDistance::getLongPolygonLines(QPolygonF({QPointF(-500, 50), QPointF(600, 50), QPointF(600, 900), QPointF(-500, 900)}), screen, 5, 0.f);
    bool valid = false; for(const PolygonLineDistance& l : std::as_const(d)) valid |= l.isValid();
    KNOWN_BUG("getLongPolygonLines() fallback for lines touching the screen is never used - no airspace label if all lines leave the screen");
    QVERIFY(valid);
  }

  void xml()
  {
    QString text;
    {
      XmlStreamWriter w(&text);
      w.writeStartDocument(S("Root")); w.writeStartElement(S("Sub"));
      w.writeTextElement(S("Int"), 5); w.writeTextElement(S("Float"), 1.5f); w.writeTextElement(S("Bool"), true); w.writeTextElement(S("Str"), S("a<b"));
      w.writeEndElement(); w.writeEndDocument();
    }
    XmlStreamReader r(text);
    r.readUntilElement(S("Sub"));
    QStringList found;
    while(r.readNextStartElement())
    {
      found.append(r.name().toString());
      if(r.name() == S("Int")) QCOMPARE(r.readElementTextInt(), 5);
      else if(r.name() == S("Float")) QCOMPARE(r.readElementTextFloat(), 1.5f);
      else if(r.name() == S("Bool")) QCOMPARE(r.readElementTextBool(), true);
      else if(r.name() == S("Str")) QCOMPARE(r.readElementTextStr(), S("a<b"));
      else r.skipCurrentElement();
    }
    QCOMPARE(found, QStringList({S("Int"), S("Float"), S("Bool"), S("Str")}));

    XmlStreamReader a(S("<x a=\"5\" b=\"True\" c=\"true\" d=\"1.5\"/>"));
    a.readNextStartElement();
    QCOMPARE(a.readAttributeInt(S("a")), 5); QCOMPARE(a.readAttributeInt(S("z"), 7), 7); QCOMPARE(a.readAttributeFloat(S("d")), 1.5f);
    QCOMPARE(a.readAttributeBool(S("c")), true);
    KNOWN_BUG("readAttributeBool() is case sensitive unlike readElementTextBool()");
    QCOMPARE(a.readAttributeBool(S("b")), true);
    // Error has file name
    QString msg;
    try { XmlStreamReader b(S("<x><y></x>"), S("myfile.xml")); while(b.readNextStartElement()) ; b.readNextStartElement(); } catch(const std::exception& e) { msg = QString::fromUtf8(e.what()); }
    QVERIFY(!msg.isEmpty());
    KNOWN_BUG("XmlStreamReader::checkError() ignores the given file name");
    QVERIFY2(msg.contains(S("myfile.xml")), qPrintable(msg));
    // Missing element has to end with exception and not with an endless loop
    bool thrown = false;
    try { XmlStreamReader c(S("<Other><a/></Other>")); c.readUntilElement(S("Wanted")); } catch(const std::exception&) { thrown = true; }
    QVERIFY(thrown);
  }

  void files()
  {
    const QString from = resDir() + S("/u/from"), to = resDir() + S("/u/to");
    QDir(to).removeRecursively();
    resFile(S("u/from/a.txt"), "1"); resFile(S("u/from/sub/b.txt"), "2"); resFile(S("u/from/sub/deep/c.txt"), "3");
    FileOperations op;
    op.copyDirectory(from, to);
    QVERIFY2(!op.hasErrors(), qPrintable(op.getErrors().join(' ')));
    QVERIFY(QFile::exists(to + S("/a.txt")) && QFile::exists(to + S("/sub/deep/c.txt")));
    QCOMPARE(op.getFilesProcessed(), 3);
    op.copyDirectory(from, to);
    QVERIFY(op.hasErrors()); // Files exist
    op.copyDirectory(from, to, true);
    QVERIFY(!op.hasErrors());
    op.removeDirectory(to);
    QVERIFY(!op.hasErrors()); QVERIFY(!QDir(to).exists()); QVERIFY(QFile::exists(from + S("/a.txt")));
    QVERIFY(!op.canRemoveDir(QDir::homePath())); QVERIFY(!op.canRemoveDir(QDir::rootPath()));

    for(int i = 0; i < 5; i++) { QString f = resFile(S("u/roll.log"), QByteArray::number(i)); atools::io::FileRoller(3).rollFile(f); }
    QCOMPARE(atools::strFromFile(resDir() + S("/u/roll.log.1")), S("4"));
    QCOMPARE(atools::strFromFile(resDir() + S("/u/roll.log.3")), S("2"));
    QVERIFY(!QFile::exists(resDir() + S("/u/roll.log.4")));
    QString temp;
    { atools::io::TempFile t(QByteArray("abc"), S(".x")); temp = t.getFilePath(); QCOMPARE(atools::strFromFile(temp), S("abc")); }
    QVERIFY(!QFile::exists(temp));
    FileChecker c;
    QVERIFY(!c.isValid()); QVERIFY(c.checkFile(QString(), from + S("/a.txt"), false)); QVERIFY(!c.checkFile(QString(), from, false)); { FileChecker c2; QVERIFY(c2.checkDir(QString(), from, false)); }
  }

  void watcher()
  {
    QString f = resFile(S("u/watch.txt"), QByteArray(200, 'a'));
    FileSystemWatcher w(nullptr, false);
    w.setMinFileSize(100); w.setDelayMs(100);
    QSignalSpy spy(&w, &FileSystemWatcher::filesUpdated);
    w.setFilenameAndStart(f);
    QTest::qWait(300);
    QCOMPARE(spy.count(), 0);
    resFile(S("u/watch.txt"), QByteArray(300, 'b'));
    QVERIFY(spy.wait(5000));
    QCOMPARE(QFileInfo(spy.constFirst().constFirst().toStringList().constFirst()).fileName(), S("watch.txt"));
    // Too small is ignored
    QTest::qWait(300); spy.clear();
    resFile(S("u/watch.txt"), "x");
    QVERIFY(!spy.wait(800));
    resFile(S("u/watch.txt"), QByteArray(400, 'c'));
    QVERIFY(spy.wait(12000));
    w.stopWatching(); spy.clear();
    resFile(S("u/watch.txt"), QByteArray(500, 'd'));
    QVERIFY(!spy.wait(500));
  }

  void binary()
  {
    QByteArray ba;
    { QDataStream o(&ba, QIODevice::WriteOnly); o.setByteOrder(QDataStream::LittleEndian); o << qint8(-5) << qint16(-300) << qint32(-70000) << qint64(-5000000000LL) << quint8(250) << quint16(60000) << quint32(4000000000U); }
    ba.append("abc\0xyz\0\0\0", 10);
    QFile f(resFile(S("u/bin.dat"), ba)); QVERIFY(f.open(QIODevice::ReadOnly));
    atools::io::BinaryStream s(&f);
    QCOMPARE(s.readByte(), qint8(-5)); QCOMPARE(s.readShort(), qint16(-300)); QCOMPARE(s.readInt(), -70000); QCOMPARE(s.readLong(), -5000000000LL);
    QCOMPARE(s.readUByte(), quint8(250)); QCOMPARE(s.readUShort(), quint16(60000)); QCOMPARE(s.readUInt(), 4000000000U);
    qint64 pos = s.tellg();
    QCOMPARE(s.readString(atools::io::LATIN1), S("abc"));
    QCOMPARE(s.tellg(), pos + 4);
    QCOMPARE(s.readString(6, atools::io::UTF8), S("xyz"));
    QCOMPARE(s.getFileSize(), qint64(ba.size()));
    s.seekg(1); QCOMPARE(s.readShort(), qint16(-300));
    s.seekg(ba.size());
    bool thrown = false; try { s.readInt(); } catch(const std::exception&) { thrown = true; }
    QVERIFY(thrown);
    f.close();
    QCOMPARE((atools::io::readList<quint16, quint8>(atools::io::writeList<quint16, quint8>({3, 1, 2}))), QList<quint16>({1, 2, 3}));
  }

  void ini()
  {
    atools::io::IniReader r;
    r.setCommentCharacters({S("//"), S(";")}); r.setPreserveCase(true);
    r.read(resFile(S("u/a.ini"), "; c\n[Main]\nKey=Value // c\nEmpty=\nurl=a=b\n\n[Two]\nKey=5\n"));
    { KNOWN_BUG("AbstractIniReader trims before removing the comment"); QCOMPARE(r.getValueString(S("Main"), S("Key")), S("Value")); }
    QCOMPARE(r.getValueString(S("Main"), S("url")), S("a=b"));
    QCOMPARE(r.getValue(S("Two"), S("Key")).toInt(), 5);
    QVERIFY(r.getValueString(S("Two"), S("None")).isEmpty());
  }

  void zip()
  {
    QByteArray data; for(int i = 0; i < 50000; i++) data.append(char(i * 7 % 251));
    QByteArray z = atools::zip::gzipCompress(data);
    QVERIFY(z.size() < data.size()); QVERIFY(atools::zip::isGzipCompressed(z)); QVERIFY(!atools::zip::isGzipCompressed(data));
    QCOMPARE(atools::zip::gzipDecompress(z), data);
    QByteArray out; QVERIFY(!atools::zip::gzipDecompress(z.left(z.size() / 2), out)); QVERIFY(!atools::zip::gzipDecompress(data, out));
    QCOMPARE(atools::zip::gzipDecompressIf(data, QString()), data); QCOMPARE(atools::zip::gzipDecompressIf(z, QString()), data);
    const QString file = resDir() + S("/u/t.zip"), dir = resDir() + S("/u/unzip");
    { atools::zip::ZipWriter w(file); w.setCreationPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); w.addDirectory(S("d")); w.addFile(S("d/a.bin"), data); w.addFile(QString::fromUtf8("ü.txt"), QByteArray("u")); w.close(); QCOMPARE(int(w.status()), int(atools::zip::ZipWriter::NoError)); }
    atools::zip::ZipReader r(file);
    QCOMPARE(r.count(), 3); QCOMPARE(r.fileData(S("d/a.bin")), data);
#ifdef Q_OS_WIN32
    { KNOWN_BUG("ZipReader::fileData() compares UTF-8 names as local 8 bit"); QCOMPARE(r.fileData(QString::fromUtf8("ü.txt")), QByteArray("u")); }
#endif
    QVERIFY(r.fileInfoList().constFirst().isDir);
    { KNOWN_BUG("permissionsToMode() uses WriteUser instead of ExeUser - folder of the archive cannot be opened on Linux"); QVERIFY(r.fileInfoList().constFirst().permissions.testFlag(QFile::ExeOwner)); }
#ifdef Q_OS_WIN32
    QDir(dir).removeRecursively(); QDir().mkpath(dir);
    QVERIFY(r.extractAll(dir));
    QFile f(dir + S("/d/a.bin")); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), data);
#endif
  }

  void gpx()
  {
    using namespace atools::fs::gpx;
    GpxData g;
    TrailPoints t1, t2;
    for(int i = 0; i < 10; i++) t1.append(TrailPoint(PosD(10. + i, 50., 1000. * i), 1700000000000LL + i * 1500));
    for(int i = 0; i < 5; i++) t2.append(TrailPoint(PosD(30. + i, 40., 500.), 1700001000000LL + i));
    g.appendTrailPoints(t1); g.appendTrailPoints(t2);
    GpxIO io; GpxData b;
    io.loadGpxGz(b, io.saveGpxGz(g));
    QCOMPARE(b.getTrails().size(), 2); QCOMPARE(b.getTrails().at(0).size(), 10); QCOMPARE(b.getNumPoints(), 15);
    for(int i = 0; i < 10; i++)
    {
      const TrailPoint p = b.getTrails().at(0).at(i);
      NEAR(p.getLonX(), 10. + i, 1e-6); NEAR(p.getAltitude(), 1000. * i, 0.1); QCOMPARE(p.getTimestampMs(), 1700000000000LL + i * 1500);
    }
    NEAR(b.getMaxTrailAltitude(), 9000., 0.1); NEAR(b.getMinTrailAltitude(), 0., 0.1);
    NEAR(b.getTrailRect().getWest(), 10., 1e-5); NEAR(b.getTrailRect().getEast(), 34., 1e-5);
    NEAR(b.getTrailRect(5).getWest(), 19., 100.);
    KNOWN_BUG("GpxData::getTrailRect(num) includes one point too much");
    NEAR(b.getTrailRect(5).getWest(), 30., 1e-5);
    io.saveGpx(resFile(S("u/t.gpx")), g);
    QVERIFY(GpxIO::isGpxFile(resDir() + S("/u/t.gpx")));
    // Foreign file: no name for second point, no elevation
    GpxData x;
    io.loadGpxStr(x, S("<?xml version=\"1.0\"?><gpx version=\"1.1\"><metadata><name>m</name></metadata><rte><rtept lat=\"50\" lon=\"8\"><name>AAA</name></rtept>"
                       "<rtept lat=\"51\" lon=\"9\"></rtept></rte><trk><trkseg><trkpt lat=\"1\" lon=\"2\"/></trkseg></trk></gpx>"));
    QCOMPARE(x.getFlightplan().size(), 2); QCOMPARE(x.getFlightplan().at(0).getIdent(), S("AAA")); QCOMPARE(x.getNumPoints(), 1);
    KNOWN_BUG("GpxIO uses name and altitude of the previous point if missing");
    QVERIFY2(x.getFlightplan().at(1).getIdent() != S("AAA"), "Name of the previous point is used");
  }

  void settings()
  {
    using atools::settings::Settings;
    Settings::setOverridePath(resDir() + S("/settings"));
    QDir().mkpath(resDir() + S("/settings"));
    Settings& s = Settings::instance();
    QVERIFY2(QDir::cleanPath(QFileInfo(Settings::getFilename()).absoluteFilePath()).startsWith(resDir(), Qt::CaseInsensitive), qPrintable(Settings::getFilename()));
    s.setValue(S("T/f"), 1.23456f); s.setValue(S("T/d"), 1.23456789012345); s.setValue(S("T/i"), -5); s.setValue(S("T/b"), true);
    s.setValue(S("T/l"), QStringList({S("a"), S("b")})); s.setValue(S("T/e"), QStringList()); s.setValue(S("T/big"), 1.e-9);
    Settings::syncSettings();
    QSettings raw(Settings::getFilename(), QSettings::IniFormat);
    QCOMPARE(raw.value(S("T/i")).toInt(), -5);
    NEAR(s.valueFloat(S("T/f")), 1.23456, 1e-6); NEAR(s.valueDouble(S("T/d")), 1.23456789012345, 1e-15); QCOMPARE(s.valueInt(S("T/i")), -5); QVERIFY(s.valueBool(S("T/b")));
    QCOMPARE(s.valueStrList(S("T/l")), QStringList({S("a"), S("b")})); QVERIFY(s.valueStrList(S("T/e"), {S("x")}).isEmpty());
    QCOMPARE(s.getAndStoreValue(S("T/new"), 9).toInt(), 9); QVERIFY(s.contains(S("T/new")));
    s.remove(S("T/new")); QVERIFY(!s.contains(S("T/new")));
    QCOMPARE(s.valueInt(S("T/none"), 3), 3);
    Settings::shutdown();
    QCOMPARE(Settings::instance().valueInt(S("T/i")), -5);
  }
};
REGISTER_TEST(UtilTest)
#include "utiltest.moc"
