// atools.h helpers, geo independent
#include "basetest.h"
#include "atools.h"
#include "exception.h"
#include "io/binaryutil.h"
#include <QFontMetricsF>
#include <QTimeZone>

class HelperTest : public QObject
{
  Q_OBJECT
private slots:
  void rounding()
  {
    QCOMPARE(atools::roundToInt(2.5f), 3);
    QCOMPARE(atools::roundToInt(-2.5f), -3);
    QCOMPARE(atools::ceilToInt(2.1), 3);
    QCOMPARE(atools::floorToInt(-2.1), -3);
    QCOMPARE(atools::roundToPrecision(1151.f, 2), 1200);
    QCOMPARE(atools::roundToPrecision(1111.f, 2), 1100);
    QCOMPARE(atools::roundToNearest(37.f, 5.f), 35.f);
    QCOMPARE(atools::ceilToNearest(31.f, 5.f), 35.f);
    QCOMPARE(atools::floorToNearest(39.f, 5.f), 35.f);
    QCOMPARE(atools::mod(-1.f, 4.f), 3.f);
    QCOMPARE(atools::sign(-3.f), -1);
    QCOMPARE(atools::sign(0), 0);
    QCOMPARE(atools::minmax(1, 10, 20), 10);
    QCOMPARE(atools::minmax(1, 10, -20), 1);
    QVERIFY(atools::inRange(1, 10, 10));
    QVERIFY(!atools::inRange(1, 10, 11));
    // Axis steps divide range by one, two or five times power of ten
    for(float range : {10.f, 37.f, 1234.f, 56789.f})
    {
      float step = atools::calculateSteps(range, 10.f);
      double m = step / std::pow(10., std::floor(std::log10(step) + 1e-6));
      QVERIFY2(std::abs(m - 1.) < 0.01 || std::abs(m - 2.) < 0.01 || std::abs(m - 5.) < 0.01 || std::abs(m - 10.) < 0.01,
               qPrintable(QStringLiteral("range %1 step %2").arg(range).arg(step)));
      QVERIFY(range / step >= 2.f && range / step <= 25.f);
    }
  }

  void lists()
  {
    QList<int> l({10, 20, 30});
    QCOMPARE(atools::rollIndex(3, -1), 2);
    QCOMPARE(atools::rollIndex(3, -4), 2);
    QCOMPARE(atools::rollIndex(3, 3), 0);
    QCOMPARE(atools::atRollConst(l, -2), 20);
    QCOMPARE(atools::at(l, 1), 20);
    atools::insertInto(l, -5, 1);
    atools::insertInto(l, 100, 99);
    atools::insertInto(l, 1, 5);
    QCOMPARE(l, QList<int>({1, 5, 10, 20, 30, 99}));
    QCOMPARE(*atools::firstPtrOrNull(l), 1);
    // Valid index expected to give a pointer
    KNOWN_BUG("atPtrOrNull() condition is inverted");
    QVERIFY(atools::atPtrOrNull(l, 1) != nullptr);
    QCOMPARE(atools::firstOrEmpty(QList<int>()), 0);
    QCOMPARE(atools::strAt(QStringLiteral("abc"), 5), QString());
    QCOMPARE(atools::strAt(QStringLiteral("abc"), 1), QStringLiteral("b"));
    QCOMPARE(atools::charAt(QStringLiteral("abc"), -1), QChar('\0'));
    QCOMPARE(atools::atInt({QStringLiteral("1"), QStringLiteral("x")}, 0, true), 1);
    QCOMPARE(atools::atFloat({QStringLiteral("1.5")}, 0, true), 1.5f);
  }

  void strings()
  {
    const QString a = QStringLiteral("a"), b = QStringLiteral("b"), c = QStringLiteral("c"), e;
    QCOMPARE(atools::strJoin({a, e, b}, QStringLiteral(", ")), QStringLiteral("a, b"));
    QCOMPARE(atools::strJoin({a, b, c}, QStringLiteral(", "), QStringLiteral(" and ")), QStringLiteral("a, b and c"));
    QCOMPARE(atools::strJoin({a, b}, QStringLiteral(", "), QStringLiteral(" and ")), QStringLiteral("a and b"));
    QCOMPARE(atools::strJoin({a}, QStringLiteral(", "), QStringLiteral(" and ")), a);
    QCOMPARE(atools::strJoin({a, e, b, c, e}, QStringLiteral(", "), QStringLiteral(" and "), QStringLiteral(".")), QStringLiteral("a, b and c."));
    QCOMPARE(atools::strJoin(QStringLiteral("P "), {a, b}, QStringLiteral(", "), QStringLiteral(" and "), QStringLiteral(".")), QStringLiteral("P a and b."));
    QCOMPARE(atools::strJoin(QStringLiteral("P "), {}, QStringLiteral(", "), QStringLiteral(" and "), QStringLiteral(".")), QString());
    QVERIFY(atools::strStartsWithAnyInList({QStringLiteral("ab"), QStringLiteral("x")}, QStringLiteral("abc")));
    QVERIFY(!atools::strStartsWithAnyInList({QStringLiteral("abcd")}, QStringLiteral("abc")));
    QVERIFY(atools::strAnyInListStartsWith({QStringLiteral("abcd")}, QStringLiteral("abc")));
    QCOMPARE(atools::splitStringAtQuotes(QStringLiteral("one \"two three\" four")),
             QStringList({QStringLiteral("one"), QStringLiteral("\"two three\""), QStringLiteral("four")}));
    QVERIFY(atools::contains(b, {"a", "b"}));
    QVERIFY(atools::strContains(QStringLiteral("xaby"), {"q", "ab"}));
    QCOMPARE(atools::normalizeStr(QString::fromUtf8("Zürich Ångström")), QStringLiteral("Zurich Angstrom"));
    const QString lng = QStringLiteral("abcdefghijklmnopqrst");
    for(int max : {5, 8, 19, 20, 30})
    {
      const QString r = atools::elideTextShort(lng, max), l = atools::elideTextShortLeft(lng, max), m = atools::elideTextShortMiddle(lng, max);
      const QString dots = atools::elidedStrDots();
      QVERIFY2(r.size() <= max && l.size() <= max && m.size() <= max + 1 /* rounded */, qPrintable(QStringLiteral("%1 %2 %3 %4").arg(max).arg(r, l, m)));
      if(max < 20)
      {
        QVERIFY(r.endsWith(dots) && lng.startsWith(r.left(r.size() - dots.size())));
        QVERIFY(l.startsWith(dots) && lng.endsWith(l.mid(dots.size())));
        QStringList parts = m.split(dots);
        QVERIFY(parts.size() == 2 && lng.startsWith(parts.at(0)) && lng.endsWith(parts.at(1)));
      }
      else
        QVERIFY(r == lng && l == lng && m == lng);
    }
    QCOMPARE(atools::elideTextLinesShort(QStringLiteral("a\nb\nc\nd"), 2).count('\n') <= 2, true);
    QCOMPARE(atools::elideTextLinesShort(QStringLiteral("a\nb"), 5), QStringLiteral("a\nb"));
    QCOMPARE(atools::blockText({a, b, c}, 2, QStringLiteral(","), QStringLiteral("\n")), QStringLiteral("a,b,\nc"));
    QCOMPARE(atools::replaceVar(QStringLiteral("x ${LANG} y"), QStringLiteral("LANG"), QStringLiteral("de")), QStringLiteral("x de y"));
    QRegularExpression re(atools::regexpFromWildcard(QStringLiteral("a*.t?t")));
    QVERIFY(re.match(QStringLiteral("abc.txt")).hasMatch());
    QVERIFY(!re.match(QStringLiteral("abcxtxt")).hasMatch());
    QCOMPARE(atools::removeNonPrintable(QStringLiteral("a\x01") + b), QStringLiteral("ab"));
    QCOMPARE(atools::capString(QStringLiteral("SAN FRANCISCO INTL")), QStringLiteral("San Francisco Intl"));
    QCOMPARE(atools::capString(QStringLiteral("LOS ANGELES VOR"), {QStringLiteral("VOR")}), QStringLiteral("Los Angeles VOR"));
  }

  void files()
  {
    QVERIFY(atools::fileEndsWithEol(resFile(QStringLiteral("h/eol.txt"), "abc\n")));
    QVERIFY(!atools::fileEndsWithEol(resFile(QStringLiteral("h/noeol.txt"), "abc")));
    QVERIFY(!atools::fileEndsWithEol(resFile(QStringLiteral("h/empty.txt"), "")));
    atools::strToFile(resFile(QStringLiteral("h/s.txt")), QString::fromUtf8("Zürich\nПривет"));
    QCOMPARE(atools::strFromFile(resFile(QStringLiteral("h/s.txt"))), QString::fromUtf8("Zürich\nПривет"));
    const QStringList probe = atools::probeFile(resFile(QStringLiteral("h/p.txt"), "One\nTWO\n"), 4);
    QCOMPARE(probe.value(0), QStringLiteral("one"));
    QCOMPARE(probe.value(1), QStringLiteral("two"));
    KNOWN_BUG("probeFile() fills up to the fixed number 6 instead of numLinesRead");
    QCOMPARE(probe.size(), 4);
    for(const QString& bad : {QStringLiteral("a<b>:c\"/\\|?*d"), QStringLiteral("  x.. ")})
    {
      QString clean = atools::cleanFilename(bad);
      QVERIFY2(!clean.contains(QRegularExpression(QStringLiteral("[<>:\"/\\\\|?*]"))), qPrintable(clean));
    }
    QVERIFY(atools::cleanFilename(QString(500, 'x')).size() <= atools::MAX_FILENAME_CHARS);
    QCOMPARE(atools::buildPath({QStringLiteral("a"), QStringLiteral("b")}), QStringLiteral("a") + QDir::separator() + QStringLiteral("b"));
    QDir().mkpath(resDir() + QStringLiteral("/h/SubDir"));
#ifndef Q_OS_WIN32
    // Joins path only on Windows
    QCOMPARE(QFileInfo(atools::buildPathNoCase({resDir(), QStringLiteral("H"), QStringLiteral("subdir")})).fileName(), QStringLiteral("SubDir"));
#endif
    QCOMPARE(QDir::fromNativeSeparators(atools::canonicalPath(resDir() + QStringLiteral("/h/../h/SubDir"))), QDir::fromNativeSeparators(atools::canonicalPath(resDir() + QStringLiteral("/h/SubDir"))));
  }

  void dates()
  {
    QDateTime ref(QDate(2025, 3, 15), QTime(12, 0), QTimeZone::UTC);
    QCOMPARE(atools::correctDate(15, 11, 0, ref), QDateTime(QDate(2025, 3, 15), QTime(11, 0), QTimeZone::UTC));
    QCOMPARE(atools::correctDate(15, 13, 0, ref), QDateTime(QDate(2025, 2, 15), QTime(13, 0), QTimeZone::UTC));
    // Day 30 does not exist in February
    QCOMPARE(atools::correctDate(30, 1, 0, ref), QDateTime(QDate(2025, 1, 30), QTime(1, 0), QTimeZone::UTC));
    // Year change
    ref = QDateTime(QDate(2025, 1, 1), QTime(0, 10), QTimeZone::UTC);
    QCOMPARE(atools::correctDate(31, 23, 50, ref), QDateTime(QDate(2024, 12, 31), QTime(23, 50), QTimeZone::UTC));
    QVERIFY(!atools::correctDate(32, 0, 0, ref).isValid());

    // X-Plane: days are zero based in both functions callers. 0 is the first of January
    int year = QDate::currentDate().year();
    QDateTime local, utc;
    atools::buildDateUtcAndLocal(local, utc, 31, 3600.f, 30, 23.f * 3600.f, 30.f);
    QCOMPARE(local.date(), QDate(year, 2, 1));
    QCOMPARE(utc, QDateTime(QDate(year, 1, 31), QTime(23, 0), QTimeZone::UTC));
    QCOMPARE(local.offsetFromUtc(), 7200);
    QCOMPARE(local.toUTC(), utc);
    // UTC date missing in X-Plane 11
    atools::buildDateUtcAndLocal(local, utc, 31, 3600.f, std::numeric_limits<int>::max(), 23.f * 3600.f, 30.f);
    KNOWN_BUG("buildDateUtcAndLocal() passes zero based day to correctDateLocal() which needs a one based - one day off");
    QCOMPARE(local.date(), QDate(year, 2, 1));
    QCOMPARE(local.offsetFromUtc(), 7200);
    // One based day
    atools::correctDateLocal(local, utc, 32, 3600.f, 23.f * 3600.f, 30.f);
    QCOMPARE(local.date(), QDate(year, 2, 1));
    QCOMPARE(utc, QDateTime(QDate(year, 1, 31), QTime(23, 0), QTimeZone::UTC));
    atools::correctDateLocal(local, utc, 32, 22.f * 3600.f, 3.f * 3600.f, -75.f);
    QCOMPARE(local.offsetFromUtc(), -5 * 3600);
    QCOMPARE(utc, QDateTime(QDate(year, 2, 2), QTime(3, 0), QTimeZone::UTC));
  }

  void font()
  {
    QFontMetricsF m{QFont()};
    const QString text = QStringLiteral("The quick brown fox jumps");
    for(Qt::TextElideMode mode : {Qt::ElideLeft, Qt::ElideMiddle, Qt::ElideRight})
      for(float w : {30.f, 60.f, 100.f})
        QVERIFY(m.horizontalAdvance(atools::elidedText(m, text, mode, w)) <= w + 1.);
    QCOMPARE(atools::elidedText(m, text, Qt::ElideRight, 10000.f), text);
    const QStringList lines = atools::wrapText({QStringLiteral("aaa"), QStringLiteral("bbb"), QStringLiteral("ccc")}, QFontMetrics(QFont()), 1000, QStringLiteral(" "));
    QCOMPARE(lines.size(), 1);
    QCOMPARE(atools::wrapText({QStringLiteral("aaa"), QStringLiteral("bbb"), QStringLiteral("ccc")}, QFontMetrics(QFont()), 1, QStringLiteral(" ")).size(), 3);
  }
};
REGISTER_TEST(HelperTest)
#include "helpertest.moc"
