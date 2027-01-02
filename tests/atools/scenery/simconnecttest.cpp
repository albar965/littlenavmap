// Data packets sent between simulator, Little Navconnect, Little Xpconnect and Little Navmap
#include "common.h"
#include "fs/sc/simconnectdata.h"
#include "fs/sc/simconnectreply.h"
#include "fs/weather/metar.h"
#include <QBuffer>
#include <QTimeZone>

using namespace atools::fs::sc;
using atools::fs::weather::Metar;
using atools::geo::Pos;

class SimConnectTest : public QObject
{
  Q_OBJECT

  const QDateTime time = QDateTime(QDate(2026, 3, 1), QTime(12, 34, 56), QTimeZone::UTC);

  template<typename TYPE>
  static QByteArray bytes(TYPE& data)
  {
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    data.write(&buffer);
    return buffer.data();
  }

  template<typename TYPE>
  static bool read(TYPE& data, QByteArray content)
  {
    QBuffer buffer(&content);
    buffer.open(QIODevice::ReadOnly);
    return data.read(&buffer);
  }

  /* Different value for each field to find mixed up order */
  static void fill(SimConnectAircraft& a, int n)
  {
    a.objectId = 1000 + n;
    a.airplaneTitle = QStringLiteral("Title %1").arg(n);
    a.airplaneModel = QStringLiteral("Model %1").arg(n);
    a.airplaneReg = QStringLiteral("D-E%1").arg(n);
    a.airplaneType = QString::fromUtf8("Typ\xC3\xA4 %1").arg(n);
    a.airplaneAirline = QStringLiteral("Airline %1").arg(n);
    a.airplaneFlightnumber = QStringLiteral("Number %1").arg(n);
    a.fromIdent = QStringLiteral("EDDF");
    a.toIdent = QStringLiteral("EDDM");
    a.position = Pos(8.5f + n, 50.25f, 3000.5f);
    float value = 100.f * n;
    for(float *field : {&a.headingTrueDeg, &a.headingMagDeg, &a.groundSpeedKts, &a.indicatedSpeedKts, &a.verticalSpeedFeetPerMin,
                        &a.indicatedAltitudeFt, &a.trueAirspeedKts, &a.machSpeed})
      *field = value += 1.5f;
    a.numberOfEngines = 3;
    a.wingSpanFt = 111;
    a.modelRadiusFt = 77;
    a.deckHeight = 5;
    a.category = HELICOPTER;
    a.engineType = TURBOPROP;
    a.transponderCode = 01234;
    a.setFlags(IS_USER | ON_GROUND | SIM_MSFS_2024 | SIM_XPLANE12);
  }

  static QStringList text(const SimConnectAircraft& a)
  {
    QStringList list({a.getAirplaneTitle(), a.getAirplaneModel(), a.getAirplaneRegistration(), a.getAirplaneType(), a.getAirplaneAirline(),
                      a.getAirplaneFlightnumber(), a.fromIdent, a.toIdent, a.getTransponderCodeStr()});
    for(double v : {double(a.getId()), double(a.position.getLonX()), double(a.position.getLatY()), double(a.position.getAltitude()),
                    double(a.headingTrueDeg), double(a.headingMagDeg), double(a.groundSpeedKts), double(a.indicatedSpeedKts),
                    double(a.verticalSpeedFeetPerMin), double(a.indicatedAltitudeFt), double(a.trueAirspeedKts), double(a.machSpeed),
                    double(a.numberOfEngines), double(a.wingSpanFt), double(a.modelRadiusFt), double(a.deckHeight), double(a.category),
                    double(a.engineType), double(quint16(a.getFlags()))})
      list.append(QString::number(v, 'g', 8));
    return list;
  }

  static QList<float *> userFloats(SimConnectUserAircraft& u)
  {
    return {&u.windSpeedKts, &u.windDirectionDegT, &u.altitudeAboveGroundFt, &u.groundAltitudeFt, &u.altitudeAutopilotFt,
            &u.ambientTemperatureCelsius, &u.totalAirTemperatureCelsius, &u.seaLevelPressureMbar, &u.airplaneTotalWeightLbs,
            &u.airplaneMaxGrossWeightLbs, &u.airplaneEmptyWeightLbs, &u.fuelTotalQuantityGallons, &u.fuelTotalWeightLbs, &u.fuelFlowPPH,
            &u.fuelFlowGPH, &u.magVarDeg, &u.ambientVisibilityMeter, &u.trackMagDeg, &u.trackTrueDeg};
  }

  static QList<quint8 *> userIce(SimConnectUserAircraft& u)
  {
    return {&u.pitotIcePercent, &u.structuralIcePercent, &u.aoaIcePercent, &u.inletIcePercent, &u.propIcePercent, &u.statIcePercent,
            &u.windowIcePercent, &u.carbIcePercent};
  }

  SimConnectData packet()
  {
    SimConnectData data;
    data.setPacketId(4711);
    data.setPacketTimestamp(time);
    SimConnectUserAircraft& user = data.getUserAircraft();
    fill(user, 1);
    float value = 1000.f;
    for(float *field : userFloats(user))
      *field = value += 0.25f;
    quint8 ice = 10;
    for(quint8 *field : userIce(user))
      *field = ice++;
    user.setDateTime(time.addSecs(3600), time);
    for(int i = 2; i < 5; i++)
    {
      SimConnectAircraft ai;
      fill(ai, i);
      data.getAiAircraft().append(ai);
    }
    Metar metar("EDDF", Pos(8.5f, 50.f, 300.f), time, QString());
    metar.setMetarForStation("EDDF 011220Z 27010KT CAVOK 10/05 Q1013");
    metar.setMetarForNearest("EDDS 011220Z 28010KT CAVOK 11/05 Q1014");
    metar.setMetarForInterpolated("XXXX 011220Z 29010KT CAVOK 12/05 Q1015");
    data.metars.append(metar);
    return data;
  }

private slots:
  void dataPacket()
  {
    SimConnectData out = packet(), in;
    QVERIFY(read(in, bytes(out)));
    COMPARE(in.getStatus(), OK);
    COMPARE(in.getPacketId(), 4711);
    COMPARE(in.getPacketTimestamp(), time);
    COMPARE(text(in.getUserAircraft()), text(out.getUserAircraft()));
    const QList<float *> isValues = userFloats(in.getUserAircraft()), shouldValues = userFloats(out.getUserAircraft());
    for(int i = 0; i < isValues.size(); i++)
      QVERIFY2(*isValues.at(i) == *shouldValues.at(i), qPrintable(QString::number(i)));
    const QList<quint8 *> isIce = userIce(in.getUserAircraft()), shouldIce = userIce(out.getUserAircraft());
    for(int i = 0; i < isIce.size(); i++)
      QVERIFY2(*isIce.at(i) == *shouldIce.at(i), qPrintable(QString::number(i)));
    COMPARE(in.getUserAircraft().getZuluTime(), time);
    COMPARE(in.getUserAircraft().getLocalTime(), time.addSecs(3600));
    COMPARE(int(in.getAiAircraft().size()), 3);
    for(int i = 0; i < 3; i++)
      COMPARE(text(in.getAiAircraft().at(i)), text(out.getAiAircraft().at(i)));
    in.updateIndexesAndKeys();
    COMPARE(in.getAiAircraftConstById(1003)->getAirplaneTitle(), QString("Title 3"));
    QVERIFY(in.getAiAircraftConstById(5) == nullptr);
  }

  void weatherInDataPacket()
  {
    SimConnectData out = packet(), in;
    QVERIFY(read(in, bytes(out)));
    COMPARE(int(in.getMetars().size()), 1);
    const Metar& metar = in.getMetars().constFirst();
    COMPARE(metar.getRequestIdent(), QString("EDDF"));
    COMPARE(metar.getRequestPos(), Pos(8.5f, 50.f, 300.f));
    QVERIFY(metar.getStationMetar().startsWith("EDDF 011220Z 27010KT"));
    QVERIFY(metar.getNearestMetar().startsWith("EDDS 011220Z 28010KT"));
    QVERIFY(metar.getInterpolatedMetar().contains("29010KT"));
    KNOWN("simconnectdata.cpp read(): 32 bit overflow when converting the time of the weather report to milliseconds");
    COMPARE(metar.getTimestamp(), time);
  }

  void withoutUserAircraft()
  {
    SimConnectData out, in;
    out.setPacketId(3);
    out.setPacketTimestamp(time);
    QVERIFY(read(in, bytes(out)));
    QVERIFY(!in.isUserAircraftValid());
    COMPARE(int(in.getAiAircraft().size()), 0);
  }

  /* Data arrives in small pieces from the network */
  void partialPacket()
  {
    SimConnectData out = packet(), in;
    const QByteArray content = bytes(out);
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    int numRead = 0;
    for(int i = 0; i < content.size(); i++)
    {
      const qint64 pos = buffer.pos();
      buffer.seek(i);
      buffer.write(content.constData() + i, 1);
      buffer.seek(pos);
      if(in.read(&buffer))
      {
        numRead++;
        COMPARE(i, int(content.size()) - 1);
      }
      COMPARE(in.getStatus(), OK);
    }
    COMPARE(numRead, 1);
    COMPARE(text(in.getUserAircraft()), text(out.getUserAircraft()));
  }

  void wrongPacket()
  {
    SimConnectData out = packet();
    QByteArray content = bytes(out);
    content[0] = char(content.at(0) + 1);
    SimConnectData magic;
    QVERIFY(!read(magic, content));
    COMPARE(magic.getStatus(), INVALID_MAGIC_NUMBER);
    COMPARE(magic.getStatusText(), QString("Invalid magic number"));
    content = bytes(out);
    content[11] = char(content.at(11) + 1); // Magic number and size before
    SimConnectData version;
    QVERIFY(!read(version, content));
    COMPARE(version.getStatus(), VERSION_MISMATCH);
  }

  void longTexts()
  {
    SimConnectData out = packet(), in;
    out.getUserAircraft().airplaneTitle = QString(400, 'x');
    out.getUserAircraft().airplaneModel = QString(400, QChar(0xE4)); // Two bytes in UTF-8
    QVERIFY(read(in, bytes(out)));
    COMPARE(in.getUserAircraft().getAirplaneTitle(), QString(255, 'x'));
    COMPARE(in.getUserAircraft().getAirplaneRegistration(), QString("D-E1"));
    COMPARE(in.getUserAircraft().getAirplaneModel().left(127), QString(127, QChar(0xE4)));
    KNOWN("simconnectdatabase.cpp writeString(): long texts are cut in the middle of a character");
    COMPARE(in.getUserAircraft().getAirplaneModel(), QString(127, QChar(0xE4)));
  }

  void reply()
  {
    SimConnectReply out, in, empty;
    out.setPacketId(12);
    out.setPacketTimestamp(time);
    out.setCommand(CMD_WEATHER_REQUEST);
    WeatherRequest request;
    request.setStation("EDDF");
    request.setPosition(Pos(8.5f, 50.f, 300.f));
    out.setWeatherRequest(request);
    QVERIFY(read(in, bytes(out)));
    COMPARE(in.getPacketId(), 12);
    QVERIFY(in.getCommand() == CMD_WEATHER_REQUEST);
    COMPARE(in.getWeatherRequest().getStation(), QString("EDDF"));
    COMPARE(in.getWeatherRequest().getPosition(), Pos(8.5f, 50.f, 300.f));
    out.setWeatherRequest(WeatherRequest());
    QVERIFY(read(empty, bytes(out)));
    QVERIFY(!empty.getWeatherRequest().isValid());
    KNOWN("simconnectreply.cpp read(): time is sent in seconds but read as milliseconds");
    COMPARE(in.getPacketTimestamp(), time);
  }

  void names_data()
  {
    QTest::addColumn<QString>("type");
    QTest::addColumn<QString>("model");
    QTest::addColumn<QString>("expected");
    QTest::newRow("msfs 2024") << "ATCCOM.ATC_NAME CESSNA.0.text" << "ATCCOM.AC_MODEL C172.0.text" << "Cessna|C172";
    QTest::newRow("msfs 2020") << "ATCCOM.AC_NAME_PIPER.0.txt" << "ATCCOM.ATC_MODEL_PA28.0.txt" << "Piper|PA28";
    QTest::newRow("generic") << "$$:Generic" << "ATCCOM.UNKNOWN" << "|";
    QTest::newRow("plain") << "Beechcraft" << "BE58" << "Beechcraft|BE58";
  }

  void names()
  {
    QFETCH(QString, type);
    QFETCH(QString, model);
    QFETCH(QString, expected);
    SimConnectAircraft a;
    a.airplaneType = type;
    a.airplaneModel = model;
    a.cleanAircraftNames();
    COMPARE(a.getAirplaneType() + "|" + a.getAirplaneModel(), expected);
  }

  void sizes()
  {
    SimConnectAircraft a;
    a.engineType = JET;
    COMPARE(a.getModelSize(), 120); // Radius 60 for jets
    a.wingSpanFt = 1000;
    COMPARE(a.getModelSize(), 300);
    a.engineType = TURBOPROP;
    COMPARE(a.getModelSize(), 170);
    a.engineType = PISTON;
    COMPARE(a.getModelSize(), 120);
    a.category = CARRIER;
    COMPARE(a.getModelSize(), 1000);
    a.wingSpanFt = 0;
    COMPARE(a.getModelRadiusCorrected(), 500);
    COMPARE(a.getTransponderCodeStr(), QString());
    a.transponderCode = 7;
    COMPARE(a.getTransponderCodeStr(), QString("0007"));
  }

  /* 60 lbs and 10 gal in 30 minutes */
  void fuelFlow()
  {
    SimConnectUserAircraft past, now;
    past.fuelTotalWeightLbs = 360.f;
    past.fuelTotalQuantityGallons = 60.f;
    past.setDateTime(time, time);
    now.fuelTotalWeightLbs = 300.f;
    now.fuelTotalQuantityGallons = 50.f;
    now.setDateTime(time.addSecs(1800), time.addSecs(1800));
    COMPARE(now.getTravelingTimeMinutes(past), 30);
    NEAR(now.getAverageFuelFlowPPH(past), 120., 0.01);
    NEAR(now.getAverageFuelFlowGPH(past), 20., 0.01);
    NEAR(now.getAverageFuelFlowPPH(now), 0., 0.);
    float ratio = 0.f;
    QVERIFY(!now.isJetfuel(ratio));
    NEAR(ratio, 6., 0.01);
    now.fuelTotalWeightLbs = 335.f; // 6.7 lbs per gallon
    QVERIFY(now.isJetfuel(ratio));
  }
};

int runSimConnectTest(int c, char **v) { SimConnectTest t; return QTest::qExec(&t, c, v); }
#include "simconnecttest.moc"
