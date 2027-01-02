/*****************************************************************************
* Tests of the web server, its pages, map images and the web API.
*
* The server listens on 127.0.0.1 only. A small client using QTcpSocket shows exactly what is sent.
* Expected values are taken from the test database in run_guitest.py or from files written by the test.
*****************************************************************************/

#include "bugtest.h"

#include "fs/db/databasemeta.h"

#include "app/navapp.h"
#include "common/constants.h"
#include "common/jsoninfobuilder.h"
#include "common/mapresult.h"
#include "common/infobuildertypes.h"
#include "common/unit.h"
#include "fs/sc/simconnectdata.h"
#include "fs/weather/weathernetdownload.h"
#include "fs/weather/noaaweatherdownloader.h"
#include "gui/mainwindow.h"
#include "httpserver/httplistener.h"
#include "httpserver/httprequest.h"
#include "mapgui/mappaintwidget.h"
#include "mapgui/mapscreenindex.h"
#include "mapgui/mapwidget.h"
#include "options/optiondata.h"
#include "qrcode/qrcodegenerator.h"
#include "query/querymanager.h"
#include "query/airportquery.h"
#include "route/routecontroller.h"
#include "templateengine/template.h"
#include "templateengine/templateloader.h"
#include "ui_mainwindow.h"
#include "util/htmlbuilder.h"
#include "weather/weathercontext.h"
#include "weather/weatherreporter.h"
#include "web/requesthandler.h"
#include "web/webcontroller.h"
#include "web/webmapcontroller.h"
#include "web/webtools.h"

#include <QBuffer>
#include <QDesktopServices>
#include <QDialog>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QtTest>

#ifdef GUITEST_IGNORE_KNOWN_BUGS
#define KNOWN_BUG(text)
#else
#define KNOWN_BUG(text) QEXPECT_FAIL("", text, Continue)
#endif

using atools::geo::Pos;
using atools::fs::sc::SimConnectData;

using namespace InfoBuilderTypes;

/* Has to be the same as in webcontroller.cpp */
struct Host
{
  Host(QHostAddress addrParam, QString nameParam = QString())
    : addr(addrParam), name(nameParam)
  {
  }

  QHostAddress addr;
  QString name;
};

namespace {

/* Answer of the server */
struct Reply
{
  int status = -1;
  QByteArray raw, statusLine, body;
  QMultiMap<QByteArray, QByteArray> headers; // Names in lower case

  QByteArray header(const char *name) const
  {
    return headers.value(name);
  }

  QString text() const
  {
    return QString::fromUtf8(body);
  }

  QJsonObject json() const
  {
    return QJsonDocument::fromJson(body).object();
  }

  QImage image(const char *format = nullptr) const
  {
    QImage img;
    img.loadFromData(body, format);
    return img;
  }
};

/* Read one answer from the start of the data and remove it. Status -1 if not complete. */
Reply takeReply(QByteArray& data, bool head = false)
{
  Reply reply;
  const int end = data.indexOf("\r\n\r\n");
  if(end < 0)
    return reply;

  const QList<QByteArray> lines = data.left(end).split('\n');
  reply.statusLine = lines.constFirst().trimmed();
  for(int i = 1; i < lines.size(); i++)
  {
    const int colon = lines.at(i).indexOf(':');
    reply.headers.insert(lines.at(i).left(colon).trimmed().toLower(), lines.at(i).mid(colon + 1).trimmed());
  }

  int pos = end + 4;
  if(!head && reply.header("transfer-encoding") == "chunked")
  {
    while(true)
    {
      const int lineEnd = data.indexOf("\r\n", pos);
      if(lineEnd < 0)
        return Reply();
      const int size = data.mid(pos, lineEnd - pos).toInt(nullptr, 16);
      if(data.size() < lineEnd + 2 + size + 2)
        return Reply();
      reply.body.append(data.mid(lineEnd + 2, size));
      pos = lineEnd + 2 + size + 2;
      if(size == 0)
        break;
    }
  }
  else if(!head && !reply.header("content-length").isEmpty())
  {
    const int size = reply.header("content-length").toInt();
    if(data.size() < pos + size)
      return Reply();
    reply.body = data.mid(pos, size);
    pos += size;
  }
  else
  {
    reply.body = data.mid(pos);
    pos = data.size();
  }
  reply.raw = data.left(pos);
  data.remove(0, pos);
  reply.status = reply.statusLine.split(' ').value(1).toInt();
  return reply;
}

double distanceNm(const Pos& from, const Pos& to)
{
  const double lat1 = qDegreesToRadians(double(from.getLatY())), lat2 = qDegreesToRadians(double(to.getLatY()));
  const double dLat = lat2 - lat1, dLon = qDegreesToRadians(double(to.getLonX()) - double(from.getLonX()));
  const double a = std::pow(std::sin(dLat / 2.), 2.) + std::cos(lat1) * std::cos(lat2) * std::pow(std::sin(dLon / 2.), 2.);
  return 2. * std::asin(std::sqrt(a)) * 3440.065;
}

void writeFile(const QString& name, const QByteArray& text)
{
  QDir().mkpath(QFileInfo(name).absolutePath());
  QFile file(name);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(text);
}

/* Text as shown in the browser */
QString plain(const QString& html)
{
  QTextDocument doc;
  doc.setHtml(html);
  return doc.toPlainText().simplified();
}

const Pos EDDF(8.57f, 50.03f), EDDS(9.22f, 48.69f), EDDM(11.79f, 48.35f);

} // namespace

class WebTest :
  public QObject
{
  Q_OBJECT

public:
  /* Catches web pages which are opened by the program */
  Q_INVOKABLE void openUrl(const QUrl& url)
  {
    openedUrls.append(url.toString());
  }

private:
  QStringList openedUrls;
  Ui::MainWindow *ui = nullptr;
  WebController *web = nullptr;
  QTemporaryDir dir;
  QString root;
  quint16 port = 0;

  static quint16 freePort()
  {
    QTcpServer server;
    server.listen(QHostAddress::LocalHost, 0);
    return server.serverPort();
  }

  /* Send bytes and wait for the given number of answers while the event loop of the program is running */
  QList<Reply> sendRaw(const QByteArray& request, int number = 1, bool head = false, bool *closed = nullptr)
  {
    QList<Reply> replies;
    QByteArray data;
    QTcpSocket socket;
    socket.setProxy(QNetworkProxy::NoProxy);
    QEventLoop loop;
    connect(&socket, &QTcpSocket::readyRead, &loop, [&]() {
      data.append(socket.readAll());
      while(replies.size() < number)
      {
        const Reply reply = takeReply(data, head);
        if(reply.status == -1)
          break;
        replies.append(reply);
      }
      if(replies.size() >= number && closed == nullptr)
        loop.quit();
    });
    connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    connect(&socket, &QTcpSocket::errorOccurred, &loop, &QEventLoop::quit);
    connect(&socket, &QTcpSocket::connected, &loop, [&]() {socket.write(request);});
    QTimer::singleShot(closed == nullptr ? 20000 : 3000, &loop, &QEventLoop::quit);
    socket.connectToHost(QHostAddress(QHostAddress::LocalHost), port);
    loop.exec();
    if(closed != nullptr)
      *closed = socket.state() == QAbstractSocket::UnconnectedState;
    while(replies.size() < number)
      replies.append(Reply());
    return replies;
  }

  Reply get(const QByteArray& path, const QByteArray& headers = QByteArray(), const QByteArray& method = "GET")
  {
    return sendRaw(method + ' ' + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n" + headers + "\r\n", 1, method == "HEAD").constFirst();
  }

  /* Session cookie as sent back by a browser */
  static QByteArray cookie(const Reply& reply)
  {
    return "Cookie: " + reply.header("set-cookie").split(';').constFirst() + "\r\n";
  }

  void start(const QString& documentRoot)
  {
    web->stopServer();
    web->setDocumentRoot(documentRoot);
    // Never listen on other interfaces
    web->listenerSettings.insert(QStringLiteral("host"), QStringLiteral("127.0.0.1"));
    port = freePort();
    web->setPort(port);
    web->startServer();
    QVERIFY(web->isListenerRunning());
    QCOMPARE(web->listener->serverAddress(), QHostAddress(QHostAddress::LocalHost));
    QCOMPARE(web->listener->serverPort(), port);
  }

  static void setAircraft(const SimConnectData& data)
  {
    NavApp::getMapPaintWidgetGui()->getScreenIndex()->updateSimData(data);
  }

  static SimConnectData aircraft()
  {
    // Speed is only set if there is a last position
    SimConnectData data = SimConnectData::buildDebugMovingAircraft(Pos(9.f, 49.f, 7000.f), Pos(8.9f, 49.f, 7000.f), false, 500.f, 150.f,
                                                                   60.f, 300.f, 0.f, 9000.f, 0.f, false, false);
    data.setPacketId(1);
    auto& user = data.getUserAircraft();
    user.windDirectionDegT = 30.f;
    user.windSpeedKts = 25.f;
    user.magVarDeg = 40.f;
    user.headingMagDeg = 77.f;
    return data;
  }

  static WeatherReporter *weather()
  {
    return NavApp::getWeatherReporter();
  }

  /* Current time as used in METAR reports */
  static QByteArray metarTime()
  {
    return QDateTime::currentDateTimeUtc().addSecs(-600).toString(QStringLiteral("ddHHmm")).toLatin1() + 'Z';
  }

private slots:
  void initTestCase()
  {
    ui = NavApp::getMainUi();
    web = NavApp::getWebController();
    QVERIFY(dir.isValid());
    QVERIFY(!web->isListenerRunning());
    QDesktopServices::setUrlHandler(QStringLiteral("http"), this, "openUrl");

    // Use local files only and never load weather from the internet
    const QString file = dir.filePath(QStringLiteral("metar.txt"));
    writeFile(file, "EDDS " + metarTime() + " 24010KT 9999 FEW030 15/10 Q1013\n");
    weather()->noaaWeather->setRequestUrl(file);
    weather()->vatsimWeather->setRequestUrl(file);
    weather()->ivaoWeather->setRequestUrl(file);
    OptionData::instanceInternal().flagsWeather = optsw::FlagsWeather();

    // Pages delivered with the program
    root = QFileInfo(QCoreApplication::applicationDirPath() + QStringLiteral("/web")).canonicalFilePath();
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/index.html")));
    start(root);
  }

  void cleanupTestCase()
  {
    web->stopServer();
    setAircraft(SimConnectData());
  }

  void init()
  {
    shownDialogTexts.clear();
    openedUrls.clear();
  }

  // Server =================================================================================
  void statusInMenu()
  {
    QVERIFY(NavApp::isWebControllerRunning());
    QVERIFY(ui->actionRunWebserver->isChecked());
    QVERIFY(ui->actionOpenWebserver->isEnabled());
    ui->actionRunWebserver->trigger();
    QVERIFY(!web->isListenerRunning());
    QVERIFY(!ui->actionRunWebserver->isChecked());
    QVERIFY(!ui->actionOpenWebserver->isEnabled());
    QCOMPARE(get("/").status, -1);
    ui->actionRunWebserver->trigger();
    QVERIFY(web->isListenerRunning());
    QCOMPARE(web->listener->serverAddress(), QHostAddress(QHostAddress::LocalHost));
    QCOMPARE(get("/").status, 200);
  }

  /* Address has to be shown if the server is limited to one interface in webserver.cfg */
  void addressIfHostIsSet()
  {
    const QUrl expected(QStringLiteral("http://127.0.0.1:%1").arg(port));
    KNOWN_BUG("No address if \"host\" is set in webserver.cfg");
    QCOMPARE(web->getUrl(true), expected);
    KNOWN_BUG("No address in options if \"host\" is set in webserver.cfg");
    QCOMPARE(web->getUrlStr().size(), 1);
#ifndef Q_OS_LINUX // Started as a separate program
    ui->actionOpenWebserver->trigger();
    KNOWN_BUG("Web page is not opened if \"host\" is set in webserver.cfg");
    QCOMPARE(openedUrls.size(), 1);
#endif
  }

  void addressText()
  {
    // Host added as done for servers listening on all interfaces
    const auto hosts = web->hosts;
    web->hosts.clear();
    web->hosts.append(Host(QHostAddress(QHostAddress::LocalHost), QStringLiteral("localhost")));
    const QString ip = QStringLiteral("http://127.0.0.1:%1").arg(port);
    QCOMPARE(web->getUrl(true).toString(), ip);
    QCOMPARE(web->getUrl(false).port(), int(port));
    const QStringList list = web->getUrlStr();
    QCOMPARE(list.size(), 1);
    QVERIFY2(list.constFirst().startsWith(QStringLiteral("1. IPv4 ")) && list.constFirst().contains(ip), qPrintable(list.constFirst()));
#ifndef Q_OS_LINUX // Started as a separate program
    openedUrls.clear();
    ui->actionOpenWebserver->trigger();
    QCOMPARE(openedUrls, QStringList(web->getUrl(false).toString()));
#endif
    web->setEncrypted(true);
    QCOMPARE(web->getUrl(true).scheme(), QStringLiteral("https"));
    web->setEncrypted(false);
    web->hosts = hosts;
  }

  void portAlreadyUsed()
  {
    web->stopServer();
    QTcpServer other;
    QVERIFY(other.listen(QHostAddress::LocalHost, 0));
    web->setPort(other.serverPort());
    QSignalSpy spy(web, &WebController::webserverStatusChanged);
    web->startServer();
    const bool running = web->isListenerRunning(), checked = ui->actionRunWebserver->isChecked(),
               deleted = web->listener == nullptr && web->requestHandler == nullptr;
    const QStringList texts = shownDialogTexts;
    const QList<QList<QVariant> > status(spy);
    other.close();
    start(root);
    QCOMPARE(get("/").status, 200);

    QVERIFY(!running);
    QVERIFY(!texts.isEmpty());
    KNOWN_BUG("Error message is shown twice if start failed");
    QCOMPARE(texts.size(), 1);
    QVERIFY(texts.constFirst().startsWith(QStringLiteral("Unable to start the server. Error:")));
    KNOWN_BUG("Server is shown as running if start failed");
    QVERIFY(status.isEmpty() || !status.constLast().constFirst().toBool());
    KNOWN_BUG("Menu item is checked if start failed");
    QVERIFY(!checked);
    KNOWN_BUG("Objects are not deleted if start failed");
    QVERIFY(deleted);
  }

  // Protocol ===============================================================================
  void protocolErrors_data()
  {
    QTest::addColumn<QByteArray>("request");
    QTest::addColumn<int>("status");
    QTest::newRow("broken first line") << QByteArray("NONSENSE\r\n\r\n") << 400;
    QTest::newRow("two words") << QByteArray("GET /\r\n\r\n") << 400;
    QTest::newRow("body too large") << QByteArray("POST / HTTP/1.1\r\nContent-Length: 17000\r\n\r\n") << 413;
    QTest::newRow("large but allowed") << "GET / HTTP/1.1\r\nX-Large: " + QByteArray(12000, 'a') + "\r\n\r\n" << 200;
  }

  void protocolErrors()
  {
    QFETCH(QByteArray, request);
    QFETCH(int, status);
    QCOMPARE(sendRaw(request).constFirst().status, status);
  }

  /* Reads the request without the server since the thread would never stop and block the program on exit */
  void largeHeaderIsRejected()
  {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    QTcpSocket client;
    client.setProxy(QNetworkProxy::NoProxy);
    client.connectToHost(QHostAddress(QHostAddress::LocalHost), server.serverPort());
    QTRY_VERIFY(server.hasPendingConnections());
    QTcpSocket *socket = server.nextPendingConnection();
    client.write("GET / HTTP/1.1\r\nX-Large: " + QByteArray(17000, 'a') + "\r\n\r\n");
    QTRY_VERIFY(socket->bytesAvailable() > 17000);

    // Same as in HttpConnectionHandler::read() but not endless
    using stefanfrings::HttpRequest;
    HttpRequest request(web->listenerSettings);
    int number = 0;
    while(socket->bytesAvailable() && request.getStatus() != HttpRequest::complete && request.getStatus() != HttpRequest::abort_size &&
          request.getStatus() != HttpRequest::abort_broken && number < 1000)
    {
      request.readFromSocket(socket);
      number++;
    }
    KNOWN_BUG("Endless loop if a line of the header is too large");
    QCOMPARE(request.getStatus(), HttpRequest::abort_size);
  }

  void connectionIsKept()
  {
    const QByteArray request("GET /refresh HTTP/1.1\r\nHost: a\r\n\r\n");
    bool closed = true;
    QCOMPARE(sendRaw(request, 1, false, &closed).constFirst().status, 200);
    QVERIFY(!closed);
    sendRaw("GET / HTTP/1.1\r\nHost: a\r\nConnection: close\r\n\r\n", 1, false, &closed);
    QVERIFY(closed);
    sendRaw("GET / HTTP/1.0\r\n\r\n", 1, false, &closed);
    QVERIFY(closed);
  }

  void severalRequestsAtOnce()
  {
    const QList<Reply> replies = sendRaw("GET /plugins HTTP/1.1\r\nHost: a\r\n\r\nGET /missing HTTP/1.1\r\nHost: a\r\n\r\n"
                                         "GET /api/sim/info HTTP/1.1\r\nHost: a\r\n\r\n", 3);
    QCOMPARE(replies.at(0).status, 200);
    QCOMPARE(replies.at(1).status, 404);
    QCOMPARE(replies.at(2).status, 200);
    QCOMPARE(replies.at(2).json().value(QStringLiteral("active")).toBool(true), false);
  }

  void severalClients()
  {
    // More than minimum number of threads
    QList<QTcpSocket *> sockets;
    QObject parent;
    for(int i = 0; i < 8; i++)
    {
      QTcpSocket *socket = new QTcpSocket(&parent);
      socket->setProxy(QNetworkProxy::NoProxy);
      connect(socket, &QTcpSocket::connected, socket, [socket, i]() {
        socket->write("GET /api/airport/info?ident=" + QByteArray(i % 2 == 0 ? "EDDF" : "EDDM") + " HTTP/1.1\r\nConnection: close\r\n\r\n");
      });
      socket->connectToHost(QHostAddress(QHostAddress::LocalHost), port);
      sockets.append(socket);
    }
    for(int i = 0; i < sockets.size(); i++)
    {
      QTRY_COMPARE_WITH_TIMEOUT(sockets.at(i)->state(), QAbstractSocket::UnconnectedState, 15000);
      QByteArray data = sockets.at(i)->readAll();
      QCOMPARE(takeReply(data).json().value(QStringLiteral("ident")).toString(), i % 2 == 0 ? QStringLiteral("EDDF") : QStringLiteral("EDDM"));
    }
  }

  // Files and pages ========================================================================
  void staticFiles_data()
  {
    QTest::addColumn<QString>("path");
    QTest::addColumn<QByteArray>("type");
    QTest::newRow("svg") << "/images/littlenavmap.svg" << QByteArray("image/svg+xml");
    QTest::newRow("css") << "/javascript_and_css/legacy/styles.css" << QByteArray("text/css");
    QTest::newRow("js") << "/javascript_and_css/legacy/scripts.js" << QByteArray("text/javascript");
  }

  void staticFiles()
  {
    QFETCH(QString, path);
    QFETCH(QByteArray, type);
    const Reply reply = get(path.toUtf8());
    QCOMPARE(reply.status, 200);
    QVERIFY2(reply.header("content-type").startsWith(type), reply.header("content-type").constData());
    QFile file(root + path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(reply.body, file.readAll());
    // Same from cache
    QCOMPARE(get(path.toUtf8()).body, reply.body);
  }

  /* maxAge=3600000 ms in group "static" of webserver.cfg */
  void staticFilesMaximumAge()
  {
    const QByteArray cache = get("/images/littlenavmap.svg").header("cache-control");
    KNOWN_BUG("Group \"static\" of webserver.cfg is ignored");
    QCOMPARE(cache, QByteArray("max-age=3600"));
  }

  void missingAndForbidden_data()
  {
    QTest::addColumn<QByteArray>("path");
    QTest::addColumn<int>("status");
    QTest::addColumn<QString>("text");
    QTest::newRow("missing") << QByteArray("/missing.html") << 404 << "Error 404: Not found.";
    QTest::newRow("missing file") << QByteArray("/images/missing.svg") << 404 << "Error 404: Not found.";
    QTest::newRow("parent") << QByteArray("/../little_navmap.ini") << 403 << "Error 403: Forbidden.";
    QTest::newRow("encoded parent") << QByteArray("/%2e%2e/little_navmap.ini") << 403 << "Error 403: Forbidden.";
    QTest::newRow("encoded slash") << QByteArray("/images/..%2f..%2fx") << 403 << "Error 403: Forbidden.";
  }

  void missingAndForbidden()
  {
    QFETCH(QByteArray, path);
    QFETCH(int, status);
    QFETCH(QString, text);
    const Reply reply = get(path);
    QCOMPARE(reply.status, status);
    QVERIFY2(plain(reply.text()).contains(text), qPrintable(plain(reply.text())));
    QCOMPARE(reply.header("content-type"), QByteArray("text/html; charset=UTF-8"));
    QVERIFY(reply.text().contains(QApplication::applicationVersion()));
  }

  void allPagesWithoutPlaceholders()
  {
    // Files of plugins and frames are included
    QDirIterator it(root, {QStringLiteral("*.html")}, QDir::Files, QDirIterator::Subdirectories);
    static const QRegularExpression VARIABLE(QStringLiteral("\\{(application\\w+|helpUrl|\\w+refreshsel|aircraft\\w*Text|flightplanText|"
                                                            "airport\\w*Text|errorText|if \\w+|end \\w+)\\}"));
    int number = 0;
    while(it.hasNext())
    {
      const QString path = it.next().mid(root.size());
      if(path == QStringLiteral("/error.html") || path.contains(QStringLiteral("plugins")))
        continue;
      const Reply reply = get(QUrl::toPercentEncoding(path, "/"));
      QVERIFY2(reply.status == 200, qPrintable(path));
      QCOMPARE(reply.header("content-type"), QByteArray("text/html; charset=UTF-8"));
      const QRegularExpressionMatch match = VARIABLE.match(reply.text());
      QVERIFY2(!match.hasMatch(), qPrintable(path + QStringLiteral(" ") + match.captured()));
      number++;
    }
    QVERIFY(number >= 6);
  }

  void plugins()
  {
    const Reply reply = get("/plugins");
    QCOMPARE(reply.status, 200);
    QCOMPARE(reply.header("content-type"), QByteArray("text/plain"));
    QStringList names = reply.text().split('/'), expected = QDir(root + QStringLiteral("/plugins")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    names.sort();
    expected.sort();
    QCOMPARE(names, expected);
  }

  // Pages with own templates ===============================================================
  void ownPages()
  {
    const QString own = QDir(dir.path()).canonicalPath() + QStringLiteral("/own");
    writeFile(own + QStringLiteral("/index.html"), "main {applicationName}");
    writeFile(own + QStringLiteral("/sub/index.html"), "sub {applicationVersion}");
    writeFile(own + QStringLiteral("/error.html"), "own {statuscode} {statustext}");
    writeFile(own + QStringLiteral("/lang.html"), "default");
    writeFile(own + QStringLiteral("/lang-de.html"), "deutsch");
    writeFile(own + QStringLiteral("/lang-fr_CA.html"), "quebec");
    writeFile(own + QStringLiteral("/refresh.html"), "{aircraftrefreshsel}{flightplanrefreshsel}{maprefreshsel}{progressrefreshsel}");
    writeFile(own + QStringLiteral("/file name.txt"), "text \xC3\xA4");
    writeFile(own + QStringLiteral("/airport.html"),
              "{if hasError}ERR {errorText}{end hasError}{if hasAirport}OK {airportText}|{airportRunwayText}|{airportComText}|"
              "{airportProcedureText}|{airportWeatherText}{end hasAirport}");
    writeFile(own + QStringLiteral("/state.html"), "{aircraftText}@@@{aircraftProgressText}@@@{flightplanText}");
    start(own);

    QCOMPARE(get("/").text(), QStringLiteral("main ") + QCoreApplication::applicationName());
    QCOMPARE(get("/sub").text(), QStringLiteral("sub ") + QApplication::applicationVersion());
    QCOMPARE(get("/sub/").text(), QStringLiteral("sub ") + QApplication::applicationVersion());
    QCOMPARE(get("/x.html").text(), QStringLiteral("own 404 Not found."));
    QCOMPARE(get("/file%20name.txt").body, QByteArray("text \xC3\xA4"));
    QCOMPARE(get("/lang.html").text(), QStringLiteral("default"));
    QCOMPARE(get("/lang.html", "Accept-Language: de-DE,de;q=0.9,en;q=0.8\r\n").text(), QStringLiteral("deutsch"));
    QCOMPARE(get("/lang.html", "Accept-Language: es,en;q=0.8\r\n").text(), QStringLiteral("default"));
  }

  void refreshIsKeptInSession()
  {
    const Reply first = get("/refresh?aircraftrefresh=5&flightplanrefresh=30&maprefresh=0&progressrefresh=120");
    QVERIFY(first.header("set-cookie").startsWith("lnmSessionid="));
    static const QRegularExpression SELECTED(QStringLiteral("value=\"(\\d+)\" selected"));
    const auto selected = [](const Reply& reply) -> QString {
                            QStringList values;
                            QRegularExpressionMatchIterator it = SELECTED.globalMatch(reply.text());
                            while(it.hasNext())
                              values.append(it.next().captured(1));
                            return values.join(' ');
                          };
    QCOMPARE(selected(get("/refresh.html", cookie(first))), QStringLiteral("5 30 0 120"));
    // Only one is changed
    get("/refresh?maprefresh=15", cookie(first));
    QCOMPARE(selected(get("/refresh.html", cookie(first))), QStringLiteral("5 30 15 120"));
    // New and unknown session have default values
    QCOMPARE(selected(get("/refresh.html")), QStringLiteral("0 0 0 0"));
    const Reply unknown = get("/refresh.html", "Cookie: lnmSessionid=unknown\r\n");
    QCOMPARE(selected(unknown), QStringLiteral("0 0 0 0"));
    QVERIFY(!unknown.header("set-cookie").contains("unknown"));
  }

  void airportPage()
  {
    QCOMPARE(get("/airport.html").text(), QString());
    const Reply first = get("/airport.html?airportident=edds");
    QVERIFY(first.text().startsWith(QStringLiteral("OK ")));
    const QStringList parts = first.text().split('|');
    QCOMPARE(parts.size(), 5);
    QVERIFY(plain(parts.at(0)).contains(QStringLiteral("Stuttgart")));
    QVERIFY(plain(parts.at(1)).contains(QStringLiteral("09")) && plain(parts.at(1)).contains(QStringLiteral("27")));
    QVERIFY(plain(parts.at(2)).contains(QLocale().toString(118.8, 'f', 3)));
    // Last airport is shown again
    QVERIFY(plain(get("/airport.html", cookie(first)).text()).contains(QStringLiteral("Stuttgart")));
    QVERIFY(plain(get("/airport.html?airportident=EDDF", cookie(first)).text()).contains(QStringLiteral("(EDDF)")));
    QVERIFY(!plain(get("/airport.html", cookie(first)).text()).contains(QStringLiteral("Stuttgart")));
    QCOMPARE(get("/airport.html?airportident=ZZZZ").text(), QStringLiteral("ERR No airport found for ZZZZ."));
  }

  /* Text from the address must not become a part of the page */
  void airportPageShowsTextOnly()
  {
    const QString text = get("/airport.html?airportident=%3Cscript%3Ealert(1)%3C/script%3E").text();
    QVERIFY(text.startsWith(QStringLiteral("ERR No airport found for ")));
    KNOWN_BUG("HTML from the address is inserted into the page");
    QVERIFY(!text.contains(QStringLiteral("<script>"), Qt::CaseInsensitive));
  }

  void aircraftAndFlightplanPage()
  {
    NavApp::getRouteController()->loadFlightplanRouteStrCmdOrDataExchange(QStringLiteral("EDDF VOA EDDM"));
    setAircraft(aircraft());
    const QStringList parts = get("/state.html").text().split(QStringLiteral("@@@"));
    QVERIFY(parts.size() == 3);
    const QString page = plain(parts.join(' '));
    QVERIFY(page.contains(QStringLiteral("N12345")));
    for(const char *ident : {"EDDF", "VOA", "EDDM"})
      QVERIFY2(parts.constLast().contains(QLatin1String(ident)), ident);
    QVERIFY2(page.contains(QLocale().toString(7000).simplified()), qPrintable(page));
    setAircraft(SimConnectData());
    QVERIFY(!get("/state.html").text().contains(QStringLiteral("N12345")));
  }

  void ownPagesDone()
  {
    start(root);
  }

  // Map images =============================================================================
  void mapImage_data()
  {
    QTest::addColumn<QByteArray>("parameters");
    QTest::addColumn<QByteArray>("format");
    QTest::addColumn<Pos>("center");
    QTest::newRow("current") << QByteArray("") << QByteArray("jpeg") << Pos();
    QTest::newRow("jpg") << QByteArray("&format=jpg&quality=50") << QByteArray("jpeg") << Pos();
    QTest::newRow("png") << QByteArray("&format=png") << QByteArray("png") << Pos();
    QTest::newRow("position") << QByteArray("&lon=9.5&lat=49.5&distance=50") << QByteArray("jpeg") << Pos(9.5f, 49.5f);
    QTest::newRow("airport") << QByteArray("&airport=EDDS&distance=20") << QByteArray("jpeg") << EDDS;
    QTest::newRow("rectangle") << QByteArray("&leftlon=9&toplat=50&rightlon=11&bottomlat=49") << QByteArray("jpeg") << Pos(10.f, 49.5f);
    QTest::newRow("flight plan") << QByteArray("&route") << QByteArray("jpeg") << Pos(10.18f, 49.19f);
    QTest::newRow("session airport") << QByteArray("&session&mapcmd=airport&airport=edds&distance=20") << QByteArray("jpeg") << EDDS;
    QTest::newRow("session center") << QByteArray("&session&mapcmd=center&lon=9.5&lat=49.5") << QByteArray("jpeg") << Pos(9.5f, 49.5f);
  }

  void mapImage()
  {
    QFETCH(QByteArray, parameters);
    QFETCH(QByteArray, format);
    QFETCH(Pos, center);
    const Reply reply = get("/mapimage?width=320&height=240" + parameters);
    QCOMPARE(reply.status, 200);
    QCOMPARE(reply.header("content-type"), "image/" + format);
    QCOMPARE(reply.image(format.constData()).size(), QSize(320, 240));
    if(center.isValid())
      QVERIFY2(distanceNm(NavApp::getMapPaintWidgetWeb()->getCenterPos(), center) < 5.,
               qPrintable(QString::number(distanceNm(NavApp::getMapPaintWidgetWeb()->getCenterPos(), center))));
  }

  void mapImageAirportLowerCase()
  {
    const Reply reply = get("/mapimage?width=320&height=240&airport=edds");
    KNOWN_BUG("Airport is only found in upper case if not using a session");
    QCOMPARE(reply.status, 200);
  }

  void mapImageUnknownFormat()
  {
    const Reply reply = get("/mapimage?width=320&height=240&format=gif");
    QCOMPARE(reply.status, 200);
    KNOWN_BUG("Empty reply for unknown format instead of default");
    QCOMPARE(reply.image().size(), QSize(320, 240));
    KNOWN_BUG("Content type is missing for unknown format");
    QCOMPARE(reply.header("content-type"), QByteArray("image/jpeg"));
  }

  void mapImageAircraft()
  {
    Reply reply = get("/mapimage?width=320&height=240&user&distance=30");
    QCOMPARE(reply.status, 404);
    QCOMPARE(reply.image("jpeg").size(), QSize(320, 240));
    setAircraft(aircraft());
    const Reply first = get("/mapimage?width=320&height=240&user&distance=30");
    // Any other image copies the state of the program window to the web map
    get("/mapimage?width=320&height=240");
    const Reply second = get("/mapimage?width=320&height=240&user&distance=30");
    const Pos center = NavApp::getMapPaintWidgetWeb()->getCenterPos();
    setAircraft(SimConnectData());
    get("/mapimage?width=320&height=240");
    KNOWN_BUG("Position of the user aircraft is read before copying it from the program window");
    QCOMPARE(first.status, 200);
    QCOMPARE(second.status, 200);
    QVERIFY(distanceNm(center, Pos(9.f, 49.f)) < 2.);
  }

  void mapImageErrors_data()
  {
    QTest::addColumn<QByteArray>("parameters");
    QTest::newRow("unknown airport") << QByteArray("&airport=ZZZZ");
    QTest::newRow("session unknown airport") << QByteArray("&session&mapcmd=airport&airport=ZZZZ");
    QTest::newRow("unknown command") << QByteArray("&session&mapcmd=nonsense");
  }

  void mapImageErrors()
  {
    QFETCH(QByteArray, parameters);
    const Reply reply = get("/mapimage?width=320&height=240" + parameters);
    QCOMPARE(reply.status, 404);
    QCOMPARE(reply.image("jpeg").size(), QSize(320, 240));
  }

  void mapImageAirportErrorText()
  {
    const MapPixmap pixmap = web->getWebMapController()->getPixmapObject(320, 240, web::AIRPORT, QStringLiteral("ZZZZ"), 50.f);
    KNOWN_BUG("Error message for unknown airport is never used");
    QCOMPARE(pixmap.error, QStringLiteral("Airport ZZZZ not found"));
  }

  /* Move and zoom keep the state in the session */
  void mapImageSession()
  {
    const QByteArray image("/mapimage?width=320&height=240&session&mapcmd=");
    const auto center = []() -> Pos {return NavApp::getMapPaintWidgetWeb()->getCenterPos();};
    const auto distance = []() -> double {return NavApp::getMapPaintWidgetWeb()->distance();};
    const Reply first = get(image + "center&lon=9.5&lat=49.5&distance=50");
    const QByteArray session = cookie(first);
    const double dist = distance();
    const auto move = [&](const char *command) -> Pos {
                        get(image + command, session);
                        return center();
                      };
    QVERIFY(move("right").getLonX() > 9.6f);
    QVERIFY(distanceNm(move("left"), Pos(9.5f, 49.5f)) < 3.);
    QVERIFY(move("up").getLatY() > 49.6f);
    QVERIFY(distanceNm(move("down"), Pos(9.5f, 49.5f)) < 3.);
    move("out");
    const double out = distance();
    QVERIFY(out > dist * 1.2);
    move("in");
    QVERIFY(distance() < out / 1.2);
    // Another session does not disturb
    get(image + "center&lon=11&lat=48.5&distance=50");
    QVERIFY(distanceNm(move(""), Pos(9.5f, 49.5f)) < 3.);
  }

  // Web API ================================================================================
  void apiPaths_data()
  {
    QTest::addColumn<QByteArray>("path");
    QTest::addColumn<QByteArray>("method");
    QTest::addColumn<int>("status");
    QTest::addColumn<QString>("text");
    QTest::newRow("no action") << QByteArray("/api/airport") << QByteArray("GET") << 404 << "Not found";
    QTest::newRow("unknown action") << QByteArray("/api/airport/nonsense") << QByteArray("GET") << 400 << "Action not found/failed";
    QTest::newRow("unknown controller") << QByteArray("/api/nonsense/info") << QByteArray("GET") << 400 << "Controller not found";
    QTest::newRow("unknown airport") << QByteArray("/api/airport/info?ident=ZZZZ") << QByteArray("GET") << 404 << "Airport not found";
    QTest::newRow("no airport") << QByteArray("/api/airport/info") << QByteArray("GET") << 404 << "Airport not found";
    QTest::newRow("options") << QByteArray("/api/airport/info") << QByteArray("OPTIONS") << 200 << "";
  }

  void apiPaths()
  {
    QFETCH(QByteArray, path);
    QFETCH(QByteArray, method);
    QFETCH(int, status);
    QFETCH(QString, text);
    const Reply reply = get(path, QByteArray(), method);
    QCOMPARE(reply.status, status);
    QCOMPARE(reply.text(), text);
    QCOMPARE(reply.header("access-control-allow-origin"), QByteArray("*"));
  }

  void apiAirport()
  {
    const Reply reply = get("/api/airport/info?ident=edds");
    QCOMPARE(reply.status, 200);
    QVERIFY(reply.header("content-type").startsWith("application/json"));
    const QJsonObject json = reply.json();
    const auto text = [&json](const char *key) -> QString {return json.value(QLatin1String(key)).toString();};
    const auto number = [&json](const char *key) -> double {return json.value(QLatin1String(key)).toDouble(-999.);};
    const auto list = [&json](const char *key) -> QStringList {
                        QStringList values;
                        for(const QJsonValue& value : json.value(QLatin1String(key)).toArray())
                          values.append(value.toString());
                        return values;
                      };
    QCOMPARE(text("ident"), QStringLiteral("EDDS"));
    QCOMPARE(text("icao"), QStringLiteral("EDDX"));
    QCOMPARE(text("iata"), QStringLiteral("STR"));
    QCOMPARE(text("city"), QStringLiteral("Stuttgart"));
    QCOMPARE(text("country"), QStringLiteral("Germany"));
    QCOMPARE(json.value(QStringLiteral("closed")).toBool(true), false);
    QCOMPARE(number("rating"), 4.);
    QCOMPARE(number("transitionAltitude"), 5000.);
    QCOMPARE(number("longestRunwayLength"), 10000.);
    QCOMPARE(number("longestRunwayWidth"), 150.);
    QCOMPARE(text("longestRunwaySurface"), QStringLiteral("C"));
    QVERIFY(text("longestRunwayHeading").contains(QStringLiteral("90")));
    const QJsonObject position = json.value(QStringLiteral("position")).toObject();
    QVERIFY(std::abs(position.value(QStringLiteral("lat")).toDouble() - 48.69) < 0.0001);
    QVERIFY(std::abs(position.value(QStringLiteral("lon")).toDouble() - 9.22) < 0.0001);
    const QJsonObject parking = json.value(QStringLiteral("parking")).toObject();
    QCOMPARE(parking.value(QStringLiteral("gates")).toInt(), 5);
    QCOMPARE(parking.value(QStringLiteral("jetWays")).toInt(), 2);
    QCOMPARE(parking.value(QStringLiteral("gaRamps")).toInt(), 7);
    QVERIFY(!parking.contains(QStringLiteral("cargo")));
    const QJsonObject com = json.value(QStringLiteral("com")).toObject();
    QCOMPARE(com.value(QStringLiteral("Tower:")).toInt(), 118800);
    QCOMPARE(com.value(QStringLiteral("ATIS:")).toInt(), 126125);
    QCOMPARE(com.size(), 2);
    QVERIFY(list("facilities").contains(QStringLiteral("Avgas")));
    QVERIFY(!list("facilities").contains(QStringLiteral("Jetfuel")));
    QVERIFY(list("runways").contains(QStringLiteral("Hard")));
    QVERIFY(!list("runways").contains(QStringLiteral("Water")));
    // Daylight around noon in UTC
    const QTime sunrise = QTime::fromString(text("sunrise")), sunset = QTime::fromString(text("sunset"));
    QVERIFY(sunrise.isValid() && sunset.isValid());
    const int noon = (sunrise.msecsSinceStartOfDay() + sunset.msecsSinceStartOfDay()) / 60000 / 2;
    // Local noon is 37 minutes earlier in the east. Equation of time is up to 17 minutes.
    QVERIFY2(std::abs(noon - (720 - 37)) < 20, qPrintable(QString::number(noon)));
  }

  void apiAirportWeather_data()
  {
    QTest::addColumn<QString>("source");
    QTest::newRow("activesky") << "activesky";
    QTest::newRow("noaa") << "noaa";
    QTest::newRow("vatsim") << "vatsim";
    QTest::newRow("ivao") << "ivao";
    QTest::newRow("simulator") << "simulator";
  }

  void apiAirportWeather()
  {
    QFETCH(QString, source);
    const JsonInfoBuilder builder(nullptr);
    map::MapAirport airport;
    map::WeatherContext context;
    QueryManager::instance()->getQueriesGui()->getAirportQuerySim()->getAirportByIdent(airport, QStringLiteral("EDDS"));
    QVERIFY(airport.isValid());
    const AirportInfoData data {airport, context};
    atools::fs::weather::Metar& metar = source == QStringLiteral("activesky") ? context.activeSkyMetar :
                                        source == QStringLiteral("noaa") ? context.noaaMetar :
                                        source == QStringLiteral("vatsim") ? context.vatsimMetar :
                                        source == QStringLiteral("ivao") ? context.ivaoMetar : context.simMetar;
    const auto result = [&]() -> QJsonObject {
                          return QJsonDocument::fromJson(builder.airport(data)).object().value(QStringLiteral("metar")).toObject();
                        };
    const bool activeSky = source == QStringLiteral("activesky"), ivao = source == QStringLiteral("ivao");
    if(activeSky)
      KNOWN_BUG("Active Sky is shown if there is no weather");
    QCOMPARE(result().contains(source), false);

    const QString station = QString::fromLatin1("EDDS " + metarTime() + " 24010KT 9999 FEW030 15/10 Q1013");
    metar.setMetarForStation(station);
    if(activeSky)
      KNOWN_BUG("Active Sky is missing if there is weather");
    QCOMPARE(result().value(source).toObject().value(QStringLiteral("station")).toString(), station);

    if(!activeSky)
    {
      metar = atools::fs::weather::Metar();
      const QString nearest = QString::fromLatin1("EDDM " + metarTime() + " 10005KT 9999 FEW030 15/10 Q1013");
      metar.setMetarForNearest(nearest);
      if(ivao)
        KNOWN_BUG("Nearest weather is missing for IVAO");
      QCOMPARE(result().value(source).toObject().value(QStringLiteral("nearest")).toString(), nearest);
    }
  }

  void apiSimulator()
  {
    QCOMPARE(get("/api/sim/info").json(), QJsonObject({{QStringLiteral("active"), false}}));
    setAircraft(aircraft());
    const QJsonObject json = get("/api/sim/info").json();
    setAircraft(SimConnectData());
    const auto number = [&json](const char *key) -> double {return json.value(QLatin1String(key)).toDouble(-999.);};
    QCOMPARE(json.value(QStringLiteral("active")).toBool(), true);
    QCOMPARE(number("indicated_speed"), 150.);
    QCOMPARE(number("true_airspeed"), 160.);
    QCOMPARE(number("ground_speed"), 170.);
    QCOMPARE(number("vertical_speed"), 500.);
    QCOMPARE(number("indicated_altitude"), 7000.);
    QCOMPARE(number("heading"), 77.);
    QCOMPARE(number("wind_speed"), 25.);
    // True 30 degree and variation 40 degree east
    QCOMPARE(number("wind_direction"), 350.);
    QCOMPARE(json.value(QStringLiteral("position")).toObject().value(QStringLiteral("lat")).toDouble(), 49.);
    QCOMPARE(json.value(QStringLiteral("position")).toObject().value(QStringLiteral("lon")).toDouble(), 9.);
  }

  void apiUserInterface()
  {
    MapWidget *map = NavApp::getMapWidgetGui();
    map->centerPosOnMap(Pos(10.f, 49.f));
    const QJsonObject json = get("/api/ui/info").json();
    QCOMPARE(json.value(QStringLiteral("zoom_ui")).toInt(), map->zoom());
    QVERIFY(json.value(QStringLiteral("distance_ui")).toDouble() > 0.);
    // North, east, south and west
    const QJsonArray rect = json.value(QStringLiteral("latLonRect_ui")).toArray();
    QCOMPARE(rect.size(), 4);
    QVERIFY(rect.at(0).toDouble() > 49. && rect.at(2).toDouble() < 49.);
    QVERIFY(rect.at(1).toDouble() > 10. && rect.at(3).toDouble() < 10.);
  }

  void apiMapImage()
  {
    const QByteArray path("/api/map/image?width=256&height=256&detailfactor=10&quality=80&leftlon=9&toplat=50&rightlon=11&bottomlat=49&format=");
    Reply reply = get(path + "png");
    QCOMPARE(reply.status, 200);
    QCOMPARE(reply.header("content-type"), QByteArray("image/png"));
    QCOMPARE(reply.image("png").size(), QSize(256, 256));
    QVERIFY(reply.headers.contains("image-attributions"));
    reply = get(path + "jpg");
    QCOMPARE(reply.image("jpeg").size(), QSize(256, 256));
    reply = get(path + "gif");
    KNOWN_BUG("Success and an empty image are sent for unknown format");
    QVERIFY(reply.status >= 400);
    reply = get("/api/map/image?width=256&height=256&format=jpg");
    KNOWN_BUG("Status 0 is sent if rectangle is missing");
    QVERIFY(reply.status >= 400);
  }

  void apiMapFeatures()
  {
    const Reply reply = get("/api/map/features?leftlon=8.3&toplat=50.2&rightlon=9.7&bottomlat=49.55&detailfactor=15");
    KNOWN_BUG("Status 0 is sent for map features");
    QCOMPARE(reply.status, 200);
    const QJsonObject json = reply.json();
    const auto idents = [&json](const char *type) -> QStringList {
                          QStringList values;
                          const QJsonObject object = json.value(QLatin1String(type)).toObject();
                          for(const QJsonValue& value : object.value(QStringLiteral("result")).toArray())
                            values.append(value.toObject().value(QStringLiteral("ident")).toString());
                          if(object.value(QStringLiteral("count")).toInt(-1) != values.size())
                            values.append(QStringLiteral("wrong count"));
                          values.sort();
                          return values;
                        };
    QVERIFY2(idents("airports").contains(QStringLiteral("EDDF")), reply.body.left(300).constData());
    // Longitude is 9.9 degree
    KNOWN_BUG("Features outside of the rectangle are returned");
    QVERIFY(!idents("waypoints").contains(QStringLiteral("WAYDD")));
    for(const char *ident : {"WAYAA", "WAYBB", "WAYCC"})
      QVERIFY2(idents("waypoints").contains(QLatin1String(ident)), reply.body.right(600).constData());
    QVERIFY(!idents("ndbs").contains(QStringLiteral("wrong count")) && !idents("vors").contains(QStringLiteral("wrong count")));
  }

  void apiMapFeature_data()
  {
    QTest::addColumn<int>("type");
    QTest::addColumn<QString>("list");
    QTest::addColumn<QString>("ident");
    QTest::addColumn<double>("lon");
    QTest::newRow("airport") << int(map::AIRPORT) << "airports" << "EDDF" << 8.57;
    QTest::newRow("VOR") << int(map::VOR) << "vors" << "VOA" << 10.2;
    QTest::newRow("NDB") << int(map::NDB) << "ndbs" << "NDA" << 10.5;
    QTest::newRow("waypoint") << int(map::WAYPOINT) << "waypoints" << "WAYAA" << 9.;
  }

  void apiMapFeature()
  {
    QFETCH(int, type);
    QFETCH(QString, list);
    QFETCH(QString, ident);
    QFETCH(double, lon);
    const Reply reply = get("/api/map/feature?object_id=1&type_id=" + QByteArray::number(type));
    KNOWN_BUG("Status 0 is sent for map feature");
    QCOMPARE(reply.status, 200);
    const QJsonArray array = reply.json().value(list).toObject().value(QStringLiteral("result")).toArray();
    QCOMPARE(array.size(), 1);
    const QJsonObject object = array.at(0).toObject();
    QCOMPARE(object.value(QStringLiteral("ident")).toString(), ident);
    QCOMPARE(object.value(QStringLiteral("object_id")).toInt(), 1);
    QCOMPARE(object.value(QStringLiteral("type_id")).toInt(), type);
    QVERIFY(std::abs(object.value(QStringLiteral("position")).toObject().value(QStringLiteral("lon")).toDouble() - lon) < 0.0001);
  }

  // Templates ==============================================================================
  void templates()
  {
    using stefanfrings::Template;
    Template vars(QStringLiteral("{a} {b} {a}"), QStringLiteral("test"));
    QCOMPARE(vars.setVariable(QStringLiteral("a"), QStringLiteral("{a}")), 2); // Not replaced again
    QCOMPARE(QString(vars), QStringLiteral("{a} {b} {a}"));
    QCOMPARE(vars.setVariable(QStringLiteral("x"), QStringLiteral("1")), 0);

    const QString text(QStringLiteral("{if x}yes{else x}no{end x}-{ifnot x}not{end x}"));
    Template yes(text, QStringLiteral("test")), no(text, QStringLiteral("test"));
    yes.setCondition(QStringLiteral("x"), true);
    no.setCondition(QStringLiteral("x"), false);
    QCOMPARE(QString(yes), QStringLiteral("yes-"));
    QCOMPARE(QString(no), QStringLiteral("no-not"));

    Template rows(QStringLiteral("[{loop row}<{row.name}>{else row}empty{end row}]"), QStringLiteral("test")), empty(rows);
    rows.loop(QStringLiteral("row"), 3);
    for(int i = 0; i < 3; i++)
      rows.setVariable(QStringLiteral("row%1.name").arg(i), QString::number(i * 10));
    QCOMPARE(QString(rows), QStringLiteral("[<0><10><20>]"));
    empty.loop(QStringLiteral("row"), 0);
    QCOMPARE(QString(empty), QStringLiteral("[empty]"));
  }

  // QR code ================================================================================
  void qrCode()
  {
    atools::qrcode::QrCodeGenerator generator;
    // Version 1 has 21 modules. 14 bytes are the maximum for medium error correction.
    const int border = 1, modules = 21 + 2 * border, scale = 10;
    const QImage image = generator.generateQr(QStringLiteral("http://1.2.3.4"), modules * scale, border);
    QCOMPARE(image.size(), QSize(modules * scale, modules * scale));
    const auto dark = [&](int x, int y) -> bool {
                        return qGray(image.pixel((x + border) * scale + scale / 2, (y + border) * scale + scale / 2)) < 128;
                      };
    // Finder patterns in three corners as defined by ISO 18004
    for(const QPoint& corner : {QPoint(0, 0), QPoint(14, 0), QPoint(0, 14)})
    {
      for(int y = 0; y < 7; y++)
        for(int x = 0; x < 7; x++)
        {
          const int ring = std::max(std::abs(x - 3), std::abs(y - 3));
          QCOMPARE(dark(corner.x() + x, corner.y() + y), ring != 2);
        }
    }
    // Timing pattern
    for(int i = 8; i < 13; i++)
      QCOMPARE(dark(i, 6), i % 2 == 0);
    QVERIFY(dark(8, 13));
    QVERIFY(qGray(image.pixel(2, 2)) > 200);

    // One byte more needs the next version having 25 modules
    const QString svg = generator.generateSvgQr(QStringLiteral("http://1.2.3.45"), 1);
    QVERIFY2(svg.contains(QStringLiteral("viewBox=\"0 0 27 27\"")), qPrintable(svg.left(300)));
  }

  void qrCodeDialog()
  {
    web->hosts.append(Host(QHostAddress(QHostAddress::LocalHost), QStringLiteral("localhost")));
    QString text;
    dialogAnswer = [&text](QDialog *dialog) -> bool {
                     for(const QLabel *label : dialog->findChildren<QLabel *>())
                       text += label->text();
                     return false;
                   };
    ui->actionOpenWebserverQrCode->trigger();
    dialogAnswer = nullptr;
    web->hosts.clear();
    QCOMPARE(shownDialogTexts.size(), 1);
    QVERIFY2(text.contains(QStringLiteral(":%1").arg(port)), qPrintable(text));
  }

  // Encrypted ==============================================================================
  void encryptedPage()
  {
    if(!QSslSocket::supportsSsl())
      QSKIP("No SSL");
    web->stopServer();
    web->setEncrypted(true);
    port = freePort();
    web->setPort(port);
    web->startServer();
    const bool running = web->isListenerRunning();
    QByteArray data;
    if(running)
    {
      QCOMPARE(web->listener->serverAddress(), QHostAddress(QHostAddress::LocalHost));
      QSslSocket socket;
      socket.setProxy(QNetworkProxy::NoProxy);
      socket.setPeerVerifyMode(QSslSocket::VerifyNone); // Certificate is self signed
      QEventLoop loop;
      connect(&socket, &QSslSocket::encrypted, &loop, [&socket]() {socket.write("GET /plugins HTTP/1.1\r\nConnection: close\r\n\r\n");});
      connect(&socket, &QSslSocket::readyRead, &loop, [&]() {data.append(socket.readAll());});
      connect(&socket, &QSslSocket::disconnected, &loop, &QEventLoop::quit);
      connect(&socket, &QSslSocket::errorOccurred, &loop, &QEventLoop::quit);
      QTimer::singleShot(10000, &loop, &QEventLoop::quit);
      socket.connectToHostEncrypted(QStringLiteral("127.0.0.1"), port);
      loop.exec();
    }
    web->stopServer();
    web->setEncrypted(false);
    start(root);
    QVERIFY(running);
    QCOMPARE(takeReply(data).status, 200);
  }
};

QObject *createWebTest()
{
  return new WebTest;
}

#include "webtest.moc"
