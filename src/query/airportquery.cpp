/*****************************************************************************
* Copyright 2015-2026 Alexander Barthel alex@littlenavmap.org
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*****************************************************************************/

#include "query/airportquery.h"

#include "common/constants.h"
#include "common/maptypesfactory.h"
#include "query/querymanager.h"
#include "query/querytypes.h"
#include "common/mapresult.h"
#include "fs/common/binarygeometry.h"
#include "sql/sqldatabase.h"
#include "common/maptools.h"
#include "settings/settings.h"
#include "app/navapp.h"
#include "sql/sqlutil.h"
#include "fs/util/fsutil.h"

#include <QFontMetrics>
#include <QStringBuilder>
#include <QRegularExpression>

using namespace Marble;
using namespace atools::sql;
using map::MapAirport;
using map::MapParking;
using map::MapHelipad;

namespace ageo = atools::geo;

/* maximum difference in angle for aircraft to recognize the right runway */
const static float MAX_HEADING_RUNWAY_DEVIATION_DEG = 20.f;
const static float MAX_HEADING_RUNWAY_DEVIATION_DEG_2 = 45.f;
const static float MAX_RUNWAY_DISTANCE_METER = 150.f; // First iteration
const static float MAX_RUNWAY_DISTANCE_METER_2 = 2000.f; // Second iteration if first failed

// Allow far away airport replacements in navdata
const static float MAX_FUZZY_AIRPORT_DISTANCE_METER = 5000.f;

// Allow more far away airports for same ids
const static float MAX_FUZZY_AIRPORT_DISTANCE_METER_UNIQUE = 10000.f;

inline size_t qHash(const NearestCacheKeyPosIdentDist& key, size_t seed)
{
  return qHashMulti(seed, std::get<0>(key).getLonX(), std::get<0>(key).getLatY(), std::get<1>(key), std::get<2>(key));
}

AirportQuery::AirportQuery(atools::sql::SqlDatabase *sqlDb, const Queries *queriesParam, bool nav)
  : navdata(nav), db(sqlDb), queries(queriesParam)
{
  mapTypesFactory = new MapTypesFactory();
  atools::settings::Settings& settings = atools::settings::Settings::instance();

  runwayCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "RunwayCache", 2000).toInt());
  apronCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "ApronCache", 1000).toInt());
  taxipathCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "TaxipathCache", 1000).toInt());
  parkingCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "ParkingCache", 1000).toInt());
  parkingNamesCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "ParkingNamesCache", 5000).toInt());
  startCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "StartCache", 1000).toInt());
  helipadCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "HelipadCache", 1000).toInt());
  airportIdCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "AirportIdCache", 1000).toInt());
  airportFuzzyIdCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "AirportFuzzyIdCache", 1000).toInt());
  airportIdentCache.setMaxCost(settings.getAndStoreValue(lnm::SETTINGS_MAPQUERY % "AirportIdentCache", 1000).toInt());
}

AirportQuery::~AirportQuery()
{
  deInitQueries();
  delete mapTypesFactory;
}

void AirportQuery::loadAirportProcedureCache()
{
  // Load all airport idents having procedures from navdatabase
  airportsWithProceduresIdent.clear();
  airportsWithProceduresIata.clear();

  if(navdata && NavApp::isNavDataMixed())
  {
    QString queryStr;
    if(iataCol)
      queryStr = QStringLiteral("select ident, iata from airport where num_approach > 0");
    else
      queryStr = QStringLiteral("select ident, null as iata from airport where num_approach > 0");

    SqlQuery query(db);
    query.exec(queryStr);
    while(query.next())
    {
      airportsWithProceduresIdent.insert(query.valueStr(0));
      airportsWithProceduresIata.insert(query.valueStr(1));
    }
  }
}

void AirportQuery::correctAirportProcedureFlag(MapAirport& airport)
{
  if(!airportsWithProceduresIdent.isEmpty() && hasAirportProcedures(airport.ident, airport.iata))
    airport.flags = airport.flags | map::AP_PROCEDURE;
}

bool AirportQuery::hasAirportProcedures(const QString& ident, const QString& iata)
{
  if(!ident.isEmpty() && airportsWithProceduresIdent.contains(ident))
    return true;

  if(!iata.isEmpty() && airportsWithProceduresIata.contains(iata))
    return true;

  return false;
}

void AirportQuery::getAirportAdminNamesById(int airportId, QString& city, QString& state, QString& country)
{
  if(!query::valid(Q_FUNC_INFO, airportAdminByIdQuery))
    return;

  airportAdminByIdQuery->bindValue(QStringLiteral(":airportId"), airportId);
  airportAdminByIdQuery->exec();
  if(airportAdminByIdQuery->next())
  {
    city = airportAdminByIdQuery->value(QStringLiteral("city")).toString();
    state = airportAdminByIdQuery->value(QStringLiteral("state")).toString();
    country = airportAdminByIdQuery->value(QStringLiteral("country")).toString();
  }
  airportAdminByIdQuery->finish();
}

map::MapAirport AirportQuery::getAirportById(int airportId)
{
  map::MapAirport airport;
  getAirportById(airport, airportId);
  return airport;
}

void AirportQuery::getAirportById(map::MapAirport& airport, int airportId)
{
  if(!query::valid(Q_FUNC_INFO, airportByIdQuery))
    return;

  int routeIndex = airport.routeIndex; // Remember index if set
  map::MapAirport *ap = airportIdCache.object(airportId);

  if(ap != nullptr)
    airport = *ap;
  else
  {
    ap = new map::MapAirport;

    airportByIdQuery->bindValue(QStringLiteral(":airportId"), airportId);
    airportByIdQuery->exec();
    if(airportByIdQuery->next())
      mapTypesFactory->fillAirport(airportByIdQuery->record(), *ap, true /* complete */, navdata, NavApp::isAirportDatabaseXPlane(navdata));
    airportByIdQuery->finish();

    if(!navdata)
      queries->getAirportQueryNav()->correctAirportProcedureFlag(ap);

    airport = *ap;
    airportIdCache.insert(airportId, ap);
  }

  airport.routeIndex = routeIndex;
}

map::MapAirport AirportQuery::getAirportByIdent(const QString& ident)
{
  map::MapAirport airport;
  getAirportByIdent(airport, ident);
  return airport;
}

void AirportQuery::getAirportByIdent(map::MapAirport& airport, const QString& ident)
{
  if(!query::valid(Q_FUNC_INFO, airportByIdentQuery))
    return;

  map::MapAirport *ap = airportIdentCache.object(ident);

  if(ap != nullptr)
    airport = *ap;
  else
  {
    ap = new map::MapAirport;

    airportByIdentQuery->bindValue(QStringLiteral(":ident"), ident);
    airportByIdentQuery->exec();
    if(airportByIdentQuery->next())
      mapTypesFactory->fillAirport(airportByIdentQuery->record(), *ap, true /* complete */, navdata,
                                   NavApp::isAirportDatabaseXPlane(navdata));
    airportByIdentQuery->finish();
    if(!navdata)
      queries->getAirportQueryNav()->correctAirportProcedureFlag(ap);

    airport = *ap;
    airportIdentCache.insert(ident, ap);
  }
}

QList<MapAirport> AirportQuery::getAirportsByTruncatedIdent(const QString& ident)
{
  QList<map::MapAirport> airport;
  getAirportsByTruncatedIdent(airport, ident);
  return airport;
}

void AirportQuery::getAirportsByTruncatedIdent(QList<map::MapAirport>& airports, QString ident)
{
  if(!query::valid(Q_FUNC_INFO, airportsByTruncatedIdentQuery))
    return;

  if(!ident.endsWith(QChar('%')))
    ident.append(QChar('%'));

  airportsByTruncatedIdentQuery->bindValue(QStringLiteral(":ident"), ident);
  airportsByTruncatedIdentQuery->exec();
  while(airportsByTruncatedIdentQuery->next())
  {
    map::MapAirport airport;
    mapTypesFactory->fillAirport(airportsByTruncatedIdentQuery->record(), airport, true /* complete */, navdata,
                                 NavApp::isAirportDatabaseXPlane(navdata));
    if(!navdata)
      queries->getAirportQueryNav()->correctAirportProcedureFlag(airport);
    airports.append(airport);
  }
}

QList<map::MapAirport> AirportQuery::getAirportsByOfficialIdent(const QString& ident, const atools::geo::Pos *pos,
                                                                float maxDistanceMeter, map::AirportQueryFlags flags)
{
  QList<map::MapAirport> airports;
  getAirportsByOfficialIdent(airports, ident, pos, maxDistanceMeter, flags);
  return airports;
}

void AirportQuery::getAirportByOfficialIdent(map::MapAirport& airport, const QString& ident, const atools::geo::Pos *pos,
                                             float maxDistanceMeter, map::AirportQueryFlags flags)
{
  QList<map::MapAirport> airports;
  getAirportsByOfficialIdent(airports, ident, pos, maxDistanceMeter, flags);
  airport = airports.isEmpty() ? map::MapAirport() : airports.constFirst();
}

MapAirport AirportQuery::getAirportByOfficialIdent(const QString& ident, const atools::geo::Pos *pos, float maxDistanceMeter,
                                                   map::AirportQueryFlags flags)
{
  QList<map::MapAirport> airports;
  getAirportsByOfficialIdent(airports, ident, pos, maxDistanceMeter, flags);
  return airports.isEmpty() ? map::MapAirport() : airports.constFirst();
}

void AirportQuery::getAirportsByOfficialIdent(QList<map::MapAirport>& airports, const QString& ident,
                                              const atools::geo::Pos *pos, float maxDistanceMeter, map::AirportQueryFlags flags)
{
  if(!query::valid(Q_FUNC_INFO, airportByOfficialQuery))
    return;

  // Use impossible value if not searching by ident since query connects with "or"
  const static QLatin1String INVALID_ID("====");

  if(!ident.isEmpty())
  {
    airportByOfficialQuery->bindValue(QStringLiteral(":ident"), flags.testFlag(map::AP_QUERY_IDENT) ? ident : INVALID_ID);

    if(icaoCol)
      airportByOfficialQuery->bindValue(QStringLiteral(":icao"), flags.testFlag(map::AP_QUERY_ICAO) ? ident : INVALID_ID);

    if(faaCol)
      airportByOfficialQuery->bindValue(QStringLiteral(":faa"), flags.testFlag(map::AP_QUERY_FAA) ? ident : INVALID_ID);

    if(iataCol)
      airportByOfficialQuery->bindValue(QStringLiteral(":iata"), flags.testFlag(map::AP_QUERY_IATA) ? ident : INVALID_ID);

    if(localCol)
      airportByOfficialQuery->bindValue(QStringLiteral(":local"), flags.testFlag(map::AP_QUERY_LOCAL) ? ident : INVALID_ID);

    airportByOfficialQuery->exec();
    while(airportByOfficialQuery->next())
    {
      map::MapAirport airport;
      mapTypesFactory->fillAirport(airportByOfficialQuery->record(), airport, true /* complete */, navdata,
                                   NavApp::isAirportDatabaseXPlane(navdata));
      if(!navdata)
        queries->getAirportQueryNav()->correctAirportProcedureFlag(airport);
      airports.append(airport);
    }
  }

  if(pos != nullptr)
  {
    maptools::sortByDistance(airports, *pos);

    if(maxDistanceMeter < map::INVALID_DISTANCE_VALUE)
      maptools::removeByDistance(airports, *pos, maxDistanceMeter);
  }
}

QString AirportQuery::getDisplayIdent(const QString& ident)
{
  QString dispIdent = getAirportByIdent(ident).displayIdent();
  return dispIdent.isEmpty() ? ident : dispIdent;
}

const MapAirport AirportQuery::getAirportFuzzy(const map::MapAirport& airport)
{
  map::MapAirport ap;
  getAirportFuzzy(ap, airport);
  return ap;
}

void AirportQuery::getAirportFuzzy(map::MapAirport& airport, const map::MapAirport airportParam)
{
  if(!airportParam.isValid())
    return;

  map::MapAirport *airportCached = airportFuzzyIdCache.object(airportParam.id);

  if(airportCached != nullptr)
    // Found in cache - copy from pointer
    airport = *airportCached;
  else
  {
    QList<map::MapAirport> airports;

    // Create new airport for caching
    airportCached = new map::MapAirport;

    // airportFrom has to be copied to avoid overwriting
    // Try exact ident match first
    map::MapAirport airportByIdent;
    getAirportByIdent(airportByIdent, airportParam.ident);

    // Try other codes if given as second attempt
    bool foundByIdent = false;
    if(airportByIdent.isValid())
    {
      airports.append(airportByIdent);
      foundByIdent = true;
    }

    // Sort by distance and remove too far away in case an ident was assigned to a new airport
    // Allow more distance if result is unique
    maptools::sortByDistance(airports, airportParam.position);
    maptools::removeByDistance(airports, airportParam.position,
                               foundByIdent ? MAX_FUZZY_AIRPORT_DISTANCE_METER_UNIQUE : MAX_FUZZY_AIRPORT_DISTANCE_METER);

    if(airports.isEmpty())
    {
      map::AirportQueryFlag flags = map::AP_QUERY_IDENT | map::AP_QUERY_ICAO | map::AP_QUERY_FAA | map::AP_QUERY_LOCAL;

      // Try ICAO first on all fields (ICAO, not IATA, FAA and local)
      if(airportParam.icao != airportParam.ident)
        getAirportsByOfficialIdent(airports, airportParam.icao, nullptr, map::INVALID_DISTANCE_VALUE, flags);

      // Try IATA next on all fields including IATA
      getAirportsByOfficialIdent(airports, airportParam.iata, nullptr, map::INVALID_DISTANCE_VALUE, flags | map::AP_QUERY_IATA);

      // Try FAA next on all fields except IATA
      getAirportsByOfficialIdent(airports, airportParam.faa, nullptr, map::INVALID_DISTANCE_VALUE, flags);

      // Try local next on all fields except IATA
      getAirportsByOfficialIdent(airports, airportParam.local, nullptr, map::INVALID_DISTANCE_VALUE, flags);
    }

    // Fall back to coordinate based search and look for centers within certain distance
    if(airports.isEmpty() && airportParam.position.isValid())
    {
      ageo::Rect rect(airportParam.position, ageo::nmToMeter(10.f), true /* fast */);

      query::fetchObjectsForRect(rect, airportByPosQuery, [&airports, this](atools::sql::SqlQuery *query) -> void {
        map::MapAirport airportByCoord;
        mapTypesFactory->fillAirport(query->record(), airportByCoord, true /* complete */,
                                     navdata, NavApp::isAirportDatabaseXPlane(navdata));
        if(!navdata)
          queries->getAirportQueryNav()->correctAirportProcedureFlag(airportByCoord);
        airports.append(airportByCoord);
      });
    }

    if(!airports.isEmpty())
    {
      // Sort by distance and remove too far away
      maptools::sortByDistance(airports, airportParam.position);
      maptools::removeByDistance(airports, airportParam.position, foundByIdent ?
                                 MAX_FUZZY_AIRPORT_DISTANCE_METER_UNIQUE : MAX_FUZZY_AIRPORT_DISTANCE_METER);

      if(!airports.isEmpty())
        // Assign to cache object
        *airportCached = airports.constFirst();
    } // else assign empty airport to indicate that is it not available

    // Can be valid or empty
    airport = *airportCached;

    // Also insert negative entries for not found
    airportFuzzyIdCache.insert(airportParam.id, airportCached);

#ifdef DEBUG_INFORMATION
    qDebug() << Q_FUNC_INFO << "Found" << *airportCached << "as replacement for" << airportParam;
#endif
  }
}

atools::geo::Pos AirportQuery::getAirportPosByIdent(const QString& ident)
{
  if(!query::valid(Q_FUNC_INFO, airportCoordsByIdentQuery))
    return atools::geo::EMPTY_POS;

  ageo::Pos pos;
  airportCoordsByIdentQuery->bindValue(0, ident);
  airportCoordsByIdentQuery->exec();
  if(airportCoordsByIdentQuery->next())
    pos = ageo::Pos(airportCoordsByIdentQuery->value(0).toFloat(), airportCoordsByIdentQuery->value(1).toFloat());
  airportCoordsByIdentQuery->finish();
  return pos;
}

atools::geo::Pos AirportQuery::getAirportPosByIdentOrIcao(const QString& identOrIcao)
{
  if(!query::valid(Q_FUNC_INFO, airportCoordsByIdentOrIcaoQuery))
    return atools::geo::EMPTY_POS;

  ageo::Pos pos;
  airportCoordsByIdentOrIcaoQuery->bindValue(0, identOrIcao);
  if(icaoCol)
    airportCoordsByIdentOrIcaoQuery->bindValue(1, identOrIcao);
  airportCoordsByIdentOrIcaoQuery->exec();
  if(airportCoordsByIdentOrIcaoQuery->next())
    pos = ageo::Pos(airportCoordsByIdentOrIcaoQuery->value(0).toFloat(), airportCoordsByIdentOrIcaoQuery->value(1).toFloat());
  airportCoordsByIdentOrIcaoQuery->finish();
  return pos;
}

bool AirportQuery::hasProcedures(const map::MapAirport& airport) const
{
  return hasQueryByAirportId(*airportProcByIdQuery, airport.id);
}

bool AirportQuery::hasArrivalProcedures(const map::MapAirport& airport) const
{
  return hasQueryByAirportId(*procArrivalByAirportIdQuery, airport.id);
}

bool AirportQuery::hasDepartureProcedures(const map::MapAirport& airport) const
{
  return hasQueryByAirportId(*procDepartureByAirportIdQuery, airport.id);
}

bool AirportQuery::hasQueryByAirportId(atools::sql::SqlQuery& query, int airportId) const
{
  bool retval = false;
  query.bindValue(QStringLiteral(":airportId"), airportId);
  query.exec();
  if(query.next())
    retval = true;

  query.finish();
  return retval;
}

void AirportQuery::getAirportRegion(map::MapAirport& airport)
{
  if(!airport.region.isEmpty())
    return;

  // Use smallest manhattan distance to airport
  SqlQuery query(db);
  query.prepare(QStringLiteral("select w.region from waypoint w "
                               "where w.region is not null "
                               "order by (abs(:lonx - w.lonx) + abs(:laty - w.laty)) limit 1"));

  query.bindValue(QStringLiteral(":lonx"), airport.position.getLonX());
  query.bindValue(QStringLiteral(":laty"), airport.position.getLatY());

  query.exec();
  if(query.next())
    airport.region = query.valueStr(0);
  query.finish();
}

map::MapRunwayEnd AirportQuery::getRunwayEndById(int runwayEndId)
{
  map::MapRunwayEnd end;
  if(!query::valid(Q_FUNC_INFO, runwayEndByIdQuery))
    return end;

  runwayEndByIdQuery->bindValue(QStringLiteral(":runwayEndId"), runwayEndId);
  runwayEndByIdQuery->exec();
  if(runwayEndByIdQuery->next())
    mapTypesFactory->fillRunwayEnd(runwayEndByIdQuery->record(), end, navdata);
  runwayEndByIdQuery->finish();
  return end;
}

map::MapRunwayEnd AirportQuery::getOpposedRunwayEnd(int airportId, const map::MapRunwayEnd& runwayEnd)
{
  const QList<map::MapRunway> *runways = getRunways(airportId);
  if(runways != nullptr)
  {
    for(const map::MapRunway& runway : *runways)
    {
      if(runway.primaryEndId == runwayEnd.id)
        return getRunwayEndById(runway.secondaryEndId);

      if(runway.secondaryEndId == runwayEnd.id)
        return getRunwayEndById(runway.primaryEndId);
    }
  }
  return map::MapRunwayEnd();
}

map::MapAirport AirportQuery::getAirportByRunwayEndId(int runwayEndId)
{
  if(query::valid(Q_FUNC_INFO, airportIdByRunwayEndIdQuery))
  {
    int id = -1;
    airportIdByRunwayEndIdQuery->bindValue(QStringLiteral(":runwayEndId"), runwayEndId);
    airportIdByRunwayEndIdQuery->exec();
    if(airportIdByRunwayEndIdQuery->next())
      id = airportIdByRunwayEndIdQuery->valueInt(0);
    airportIdByRunwayEndIdQuery->finish();

    if(id != -1)
      return getAirportById(id);
  }

  return map::MapAirport();
}

map::MapRunway AirportQuery::getRunwayById(int runwayId)
{
  map::MapRunway runway;
  if(query::valid(Q_FUNC_INFO, runwayByIdQuery))
  {
    runwayByIdQuery->bindValue(QStringLiteral(":runwayId"), runwayId);
    runwayByIdQuery->exec();
    if(runwayByIdQuery->next())
      mapTypesFactory->fillRunway(runwayByIdQuery->record(), runway, false /* overview */);
    runwayByIdQuery->finish();
  }

  return runway;
}

map::MapRunway AirportQuery::getRunwayByEndId(int runwayEndId)
{
  map::MapRunway runway;
  if(query::valid(Q_FUNC_INFO, runwayIdByEndIdQuery))
  {
    runwayIdByEndIdQuery->bindValue(QStringLiteral(":runwayEndId"), runwayEndId);
    runwayIdByEndIdQuery->exec();
    if(runwayIdByEndIdQuery->next())
      runway = getRunwayById(runwayIdByEndIdQuery->valueInt("runway_id"));
    runwayIdByEndIdQuery->finish();
  }

  return runway;
}

void AirportQuery::getRunwayEndByNames(map::MapResult& result, const QString& runwayName, const QString& airportIdent)
{
  for(const QString& rname : atools::fs::util::runwayNameZeroPrefixVariants(runwayName))
  {
    runwayEndByNames(result, rname, airportIdent);
    if(!result.runwayEnds.isEmpty())
      return;
  }
}

void AirportQuery::runwayEndByNames(map::MapResult& result, const QString& runwayName, const QString& airportIdent)
{
  if(!query::valid(Q_FUNC_INFO, runwayEndByNameQuery))
    return;

  QString rname(runwayName);
  if(rname.startsWith(QStringLiteral("RW")))
    rname.remove(0, 2);

  runwayEndByNameQuery->bindValue(QStringLiteral(":name"), rname);
  runwayEndByNameQuery->bindValue(QStringLiteral(":airport"), airportIdent);
  runwayEndByNameQuery->exec();
  while(runwayEndByNameQuery->next())
  {
    map::MapRunwayEnd end;
    mapTypesFactory->fillRunwayEnd(runwayEndByNameQuery->record(), end, navdata);
    result.runwayEnds.append(end);
  }
}

const QList<map::MapApron> *AirportQuery::getAprons(int airportId)
{
  if(!query::valid(Q_FUNC_INFO, apronQuery))
    return nullptr;

  if(!apronCache.contains(airportId))
  {
    apronQuery->bindValue(QStringLiteral(":airportId"), airportId);
    apronQuery->exec();

    QList<map::MapApron> *aprons = new QList<map::MapApron>;
    while(apronQuery->next())
    {
      map::MapApron ap;

      ap.id = apronQuery->valueInt(QStringLiteral("apron_id"));
      ap.surface = apronQuery->value(QStringLiteral("surface")).toString();

      if(!apronQuery->isNull(QStringLiteral("geometry")))
      {
        QByteArray bytes = apronQuery->value(QStringLiteral("geometry")).toByteArray();

        if(!bytes.isEmpty())
        {
          // X-Plane specific - contains bezier points for apron and taxiways.
          atools::fs::common::XpGeometry geo(bytes);
          ap.geometry = geo.getGeometry();

          if(!ap.geometry.boundary.isEmpty())
            // Set position to first for validity check
            ap.position = ap.geometry.boundary.constFirst().node;
        }
      }

      // Decode vertices into a position list - FSX/P3D
      if(!apronQuery->isNull(QStringLiteral("vertices")))
      {
        QByteArray bytes = apronQuery->value(QStringLiteral("vertices")).toByteArray();

        if(!bytes.isEmpty())
        {
          atools::fs::common::BinaryGeometry geo(bytes);
          geo.swapGeometry(ap.vertices);

          // Set position to first for validity check
          if(!ap.vertices.isEmpty())
            ap.position = ap.vertices.constFirst();
        }
      }

      aprons->append(ap);
    }

    // Revert apron drawing order for X-Plane - draw last in file first
    if(NavApp::isAirportDatabaseXPlane(navdata))
      std::reverse(aprons->begin(), aprons->end());

    apronCache.insert(airportId, aprons);
  }

  return apronCache.object(airportId);
}

const QList<map::MapParking> *AirportQuery::getParkingsForAirport(int airportId)
{
  if(!query::valid(Q_FUNC_INFO, parkingQuery))
    return nullptr;

  if(!parkingCache.contains(airportId))
  {
    parkingQuery->bindValue(QStringLiteral(":airportId"), airportId);
    parkingQuery->exec();

    QList<map::MapParking> *parkings = new QList<map::MapParking>;
    while(parkingQuery->next())
    {
      map::MapParking p;

      // Vehicle paths are filtered out in the compiler
      mapTypesFactory->fillParking(parkingQuery->record(), p);
      parkings->append(p);
    }
    parkingCache.insert(airportId, parkings);
  }

  return parkingCache.object(airportId);
}

const QList<map::MapStart> *AirportQuery::getStartPositionsForAirport(int airportId)
{
  if(!query::valid(Q_FUNC_INFO, startQuery))
    return nullptr;

  if(!startCache.contains(airportId))
  {
    startQuery->bindValue(QStringLiteral(":airportId"), airportId);
    startQuery->exec();

    QList<map::MapStart> *starts = new QList<map::MapStart>;
    while(startQuery->next())
    {
      map::MapStart p;
      mapTypesFactory->fillStart(startQuery->record(), p);
      starts->append(p);
    }
    startCache.insert(airportId, starts);
  }

  return startCache.object(airportId);
}

void AirportQuery::getStartByNameAndPos(map::MapStart& start, int airportId, const QString& runwayEndName, const ageo::Pos& position)
{
  for(const QString& rname : atools::fs::util::runwayNameZeroPrefixVariants(runwayEndName))
  {
    startByNameAndPos(start, airportId, rname, position);
    if(start.isValid())
      break;
  }
}

void AirportQuery::startByNameAndPos(map::MapStart& start, int airportId, const QString& runwayEndName, const ageo::Pos& position)
{
  // Get runway number for the first part of the query fetching start positions (before union)
  int number = runwayEndName.toInt();

  // No need to create a permanent query here since it is called rarely
  SqlQuery query(db);
  query.prepare(QStringLiteral("select start_id, airport_id, runway_end_id, type, heading, number, runway_name, "
                               "altitude, lonx, laty from ("
                               // Get start positions by number
                               "select s.start_id, s.airport_id, s.runway_end_id, s.type, s.heading, s.number, s.runway_name, "
                               "s.altitude, s.lonx, s.laty "
                               "from start s where s.airport_id = :airportId and s.number = :number "
                               "union "
                               // Get runway start positions by runway name
                               "select s.start_id, s.airport_id, s.runway_end_id, s.type, s.heading, s.number, s.runway_name, "
                               "s.altitude, s.lonx, s.laty "
                               "from start s "
                               "where s.airport_id = :airportId and s.runway_name = :runwayName)"));

  query.bindValue(QStringLiteral(":number"), number);
  query.bindValue(QStringLiteral(":runwayName"), runwayEndName);
  query.bindValue(QStringLiteral(":airportId"), airportId);
  query.exec();

  // Get all start positions
  QList<map::MapStart> starts;
  while(query.next())
  {
    map::MapStart s;
    mapTypesFactory->fillStart(query.record(), s);
    starts.append(s);
  }

  if(!starts.isEmpty())
  {
    // Now find the nearest since number is not unique for helipads and runways
    map::MapStart minStart;
    float minDistance = map::INVALID_DISTANCE_VALUE;
    for(const map::MapStart& s : std::as_const(starts))
    {
      float dist = position.distanceMeterTo(s.position);

      if(dist < minDistance)
      {
        minDistance = dist;
        minStart = s;
      }
    }
    start = minStart;
  }
  else
    start = map::MapStart();
}

void AirportQuery::getStartByRunwayEndId(map::MapStart& start, int runwayEndId)
{
  if(!query::valid(Q_FUNC_INFO, startByRunwayEndIdQuery))
    return;

  startByRunwayEndIdQuery->bindValue(QStringLiteral(":runwayEndId"), runwayEndId);
  startByRunwayEndIdQuery->exec();

  if(startByRunwayEndIdQuery->next())
    mapTypesFactory->fillStart(startByRunwayEndIdQuery->record(), start);
  startByRunwayEndIdQuery->finish();
}

void AirportQuery::getStartById(map::MapStart& start, int startId)
{
  if(!query::valid(Q_FUNC_INFO, startByIdQuery))
    return;

  startByIdQuery->bindValue(QStringLiteral(":startId"), startId);
  startByIdQuery->exec();

  if(startByIdQuery->next())
    mapTypesFactory->fillStart(startByIdQuery->record(), start);
  startByIdQuery->finish();
}

void AirportQuery::getParkingByNameNumberSuffix(QList<map::MapParking>& parkings, int airportId, const QString& name, int number,
                                                const QString& suffix)
{
  SqlQuery *query = parkingTypeNumberQuery;
  bool hasSuffix = false;
  if(!suffix.isEmpty() && parkingTypeNumberSuffixQuery != nullptr)
  {
    // Separate suffix currently only used by MSFS
    query = parkingTypeNumberSuffixQuery;
    hasSuffix = true;
  }

  if(!query::valid(Q_FUNC_INFO, query))
    return;

  query->bindValue(QStringLiteral(":airportId"), airportId);
  if(name.isEmpty())
    // Use "like "%" if name is empty
    query->bindValue(QStringLiteral(":name"), QStringLiteral("%"));
  else
    query->bindValue(QStringLiteral(":name"), name);
  query->bindValue(QStringLiteral(":number"), number);

  if(hasSuffix)
    query->bindValue(QStringLiteral(":suffix"), suffix.isEmpty() ? QStringLiteral("%") : suffix);

  query->exec();

  while(query->next())
  {
    map::MapParking parking;
    mapTypesFactory->fillParking(query->record(), parking);
    parkings.append(parking);
  }
}

void AirportQuery::getParkingByName(QList<map::MapParking>& parkings, int airportId, const QString& name,
                                    const ageo::Pos& sortByDistancePos)
{
  if(!query::valid(Q_FUNC_INFO, parkingNameQuery))
    return;

  parkingNameQuery->bindValue(QStringLiteral(":airportId"), airportId);
  if(name.isEmpty())
    // Use "like "%" if name is empty
    parkingNameQuery->bindValue(QStringLiteral(":name"), QStringLiteral("%"));
  else
    parkingNameQuery->bindValue(QStringLiteral(":name"), name);
  parkingNameQuery->exec();

  while(parkingNameQuery->next())
  {
    map::MapParking parking;
    mapTypesFactory->fillParking(parkingNameQuery->record(), parking);
    parkings.append(parking);
  }
  maptools::sortByDistance(parkings, sortByDistancePos);
}

QString AirportQuery::parkingReplaceKeywords(QString parkingName, bool erase)
{
  const auto& replacements = map::parkingKeywords();
  parkingName.replace('_', ' ');
  // parkingName.replace('-', ' ');

  if(erase)
  {
    for(const auto& str : replacements)
      parkingName.remove(str.first);
  }
  else
  {
    for(const auto& str : replacements)
      parkingName.replace(str.first, str.second);
  }
  return parkingName.simplified();
}

QString AirportQuery::parkingNameForSize(const map::MapParking& parking, const QFontMetrics& metrics, float width, bool fast)
{
  QString text;
  if(parking.number != -1)
    // FSX/P3D style names =========
    text = map::parkingName(parking.name) % QStringLiteral(" ") % QLocale().toString(parking.number) % parking.suffix;
  else if(!parking.name.isEmpty())
    // X-Plane style names =========
    text = parking.name;

  auto key = std::make_pair(atools::roundToInt(width), text);

  if(!fast && !parkingNamesCache.contains(key))
  {
    // Try to extract and/or shorten keywords and numbers =============
    QString shortText = text;
    if(width > 0.f)
    {
      if(metrics.horizontalAdvance(shortText) > width)
      {
        // "Gate A 11" to "G A 11"
        shortText = parkingReplaceKeywords(text, false);

        if(metrics.horizontalAdvance(shortText) > width)
        {
          // "Gate A 11" to "A 11"
          shortText = parkingReplaceKeywords(text, true);

          if(metrics.horizontalAdvance(shortText) > width)
          {
            // "A 11" to "A11"
            shortText = parkingCompressDigits(shortText);

            if(metrics.horizontalAdvance(shortText) > width)
              // "A11" to "11"
              shortText = parkingExtractNumber(shortText);
          }
        }
      }

      if(shortText.isEmpty())
        // Nothing found elide original text
        shortText = atools::elidedText(metrics, text, Qt::ElideRight, width);
      else if(metrics.horizontalAdvance(shortText) > width)
        // Shortened but still too long
        shortText = atools::elidedText(metrics, shortText, Qt::ElideRight, width);

      shortText = shortText.simplified();

      // Clear if only a dot or ellipse
      if(shortText == atools::elidedStrDot() || shortText == atools::elidedStrDots())
        shortText.clear();
    }
    else
      shortText = atools::elideTextShort(text, 30);

    parkingNamesCache.insert(key, new QString(shortText));
  }

  QString *retval = parkingNamesCache.object(key);
  return retval != nullptr ? *retval : QString();
}

QString AirportQuery::parkingCompressDigits(const QString& parkingName)
{
  QStringList strings = parkingName.split(' ');
  for(int i = 0; i < strings.size(); i++)
  {
    QString& str = strings[i];

    if(i > 0)
    {
      bool ok;
      str.toUInt(&ok);

      if(ok)
      {
        QString& prev = strings[i - 1];
        str = prev % str;
        prev.clear();
      }
    }
  }
  strings.removeAll(QString());
  return strings.join(' ');
}

QString AirportQuery::parkingExtractNumber(const QString& parkingName)
{
  QString number;
  for(int i = parkingName.size() - 1; i >= 0; i--)
  {
    QChar c = parkingName.at(i);
    if(c.isDigit())
      number.prepend(c);
    else if(!number.isEmpty())
      break;
  }
  return number.simplified();
}

const QList<map::MapHelipad> *AirportQuery::getHelipads(int airportId)
{
  if(!query::valid(Q_FUNC_INFO, helipadQuery))
    return nullptr;

  if(!helipadCache.contains(airportId))
  {
    helipadQuery->bindValue(QStringLiteral(":airportId"), airportId);
    helipadQuery->exec();

    QList<map::MapHelipad> *helipads = new QList<map::MapHelipad>;
    while(helipadQuery->next())
    {
      map::MapHelipad hp;
      mapTypesFactory->fillHelipad(helipadQuery->record(), hp);
      helipads->append(hp);
    }
    helipadCache.insert(airportId, helipads);
  }

  return helipadCache.object(airportId);
}

const map::MapHelipad AirportQuery::getHelipadForStart(const map::MapStart& start)
{
  const QList<map::MapHelipad> *helipads = getHelipads(start.airportId);
  if(helipads != nullptr)
  {
    for(const map::MapHelipad& helipad : *helipads)
    {
      if(helipad.startId == start.id)
        return helipad;
    }
  }
  return map::MapHelipad();
}

const map::MapResultIndex *AirportQuery::getNearestAirportObjects(const atools::geo::Pos& pos, float distanceNm)
{
  const NearestCacheKeyPosIdentDist key(pos, QString(), distanceNm);

  map::MapResultIndex *resultIndex = nearestAirportObjectCache.object(key);

  if(resultIndex == nullptr)
  {
    map::MapResult result;
    // Create a rectangle that roughly covers the requested region
    ageo::Rect rect(pos, ageo::nmToMeter(distanceNm), true /* fast */);

    // Fetch nearest airports ============================================
    query::fetchObjectsForRect(rect, airportByPosQuery, [this, &result](atools::sql::SqlQuery *query) -> void {
      map::MapAirport airport;
      mapTypesFactory->fillAirport(query->record(), airport, true /* complete */, navdata, NavApp::isAirportDatabaseXPlane(navdata));
      result.airports.append(airport);
    });

    // Fetch nearest parking ============================================
    query::fetchObjectsForRect(rect, airportParkingQuery, [this, &result](atools::sql::SqlQuery *query) -> void {
      map::MapParking parking;
      mapTypesFactory->fillParking(query->record(), parking);
      result.parkings.append(parking);
    });

    // Fetch nearest start positions ============================================
    query::fetchObjectsForRect(rect, airportStartQuery, [this, &result](atools::sql::SqlQuery *query) -> void {
      map::MapStart start;
      mapTypesFactory->fillStart(query->record(), start);
      result.starts.append(start);
    });

    resultIndex = new map::MapResultIndex;
    resultIndex->add(result);

    // Remove all that are too far away
    resultIndex->remove(pos, distanceNm);

    // Sort the rest by distance
    resultIndex->sort(pos);

    nearestAirportObjectCache.insert(key, resultIndex);
  }

  return nearestAirportObjectCache.object(key);
}

const map::MapResultIndex *AirportQuery::getNearestProcAirports(const atools::geo::Pos& pos, const QString& ident, float distanceNm)
{
  const map::MapResultIndex *nearest = nearestProcAirportsInternal(pos, ident, distanceNm);
  if(nearest == nullptr || nearest->size() < 5)
    nearest = nearestProcAirportsInternal(pos, ident, distanceNm * 4.f);
  return nearest;
}

const map::MapResultIndex *AirportQuery::nearestProcAirportsInternal(const atools::geo::Pos& pos, const QString& ident, float distanceNm)
{
  const NearestCacheKeyPosIdentDist key(pos, ident, distanceNm);

  map::MapResultIndex *resultIndex = nearestAirportProcCache.object(key);

  if(resultIndex == nullptr)
  {
    map::MapResult result;
    // Create a rectangle that roughly covers the requested region
    ageo::Rect rect(pos, ageo::nmToMeter(distanceNm), true /* fast */);

    query::fetchObjectsForRect(rect, airportByRectAndProcQuery, [this, &result, ident](atools::sql::SqlQuery *query) -> void {
      map::MapAirport airport;
      mapTypesFactory->fillAirport(query->record(), airport, true /* complete */, navdata, NavApp::isAirportDatabaseXPlane(navdata));
      if(airport.ident != ident)
      {
        if(!navdata)
          queries->getAirportQueryNav()->correctAirportProcedureFlag(airport);
        if(airport.procedure())
          result.airports.append(airport);
      }
    });

    resultIndex = new map::MapResultIndex;
    resultIndex->add(result);

    // Remove all that are too far away
    resultIndex->remove(pos, distanceNm);

    // Sort the rest by distance
    resultIndex->sort(pos);

    nearestAirportProcCache.insert(key, resultIndex);
  }

  return nearestAirportProcCache.object(key);
}

void AirportQuery::bestRunwayEndAndAirport(map::MapRunwayEnd& runwayEnd, map::MapAirport& airport,
                                           const map::MapResultIndex& runwayAirports, const ageo::Pos& pos, float heading,
                                           float maxDistanceMeter, float maxHeadingDeviationDeg)
{
  map::MapRunway runway;
  ageo::LineDistance result;

  // Loop through the mixed list of distance ordered runways and airports - nearest is first
  for(const map::MapBase *base : runwayAirports)
  {
    float distanceMeter = 0.f;

    // Check if runway exceeds maximum distance ==========================
    const map::MapRunway *rw = base->asPtr<map::MapRunway>();
    if(rw != nullptr)
    {
      pos.distanceMeterToLine(rw->primaryPosition, rw->secondaryPosition, result);
      distanceMeter = std::abs(result.distance);

      if(distanceMeter < maxDistanceMeter)
      {
        // Get best matching runway end =========================
        map::MapRunwayEnd primaryEnd = getRunwayEndById(rw->primaryEndId);
        map::MapRunwayEnd secondaryEnd = getRunwayEndById(rw->secondaryEndId);

        if(maxHeadingDeviationDeg < map::INVALID_HEADING_VALUE)
        {
          // Check if either primary or secondary end matches by heading for fixed wing aircraft
          if(ageo::angleAbsDiff(heading, primaryEnd.heading) < maxHeadingDeviationDeg)
            runwayEnd = primaryEnd;
          else if(ageo::angleAbsDiff(heading, secondaryEnd.heading) < maxHeadingDeviationDeg)
            runwayEnd = secondaryEnd;
        }
        else
          // Ignore heading and look for nearest runway end for this runway
          runwayEnd = primaryEnd.position.distanceMeterTo(pos) < secondaryEnd.position.distanceMeterTo(pos) ?
                      primaryEnd : secondaryEnd;

        if(runwayEnd.isValid())
        {
          // Distance is within limits and runway end found
          runway = *rw;
          qDebug() << Q_FUNC_INFO << "Found" << runwayEnd.name << runwayEnd << atools::geo::meterToNm(distanceMeter) << "NM";
          break;
        }
      }
      else
      {
        // Maximum distance exceeded - everything else (either airport or runway) is more far away
        qDebug() << Q_FUNC_INFO << "Distance exceeded"
                 << atools::geo::meterToNm(distanceMeter) << "<" << atools::geo::meterToNm(maxDistanceMeter);
        break;
      }

    } // if(rw != nullptr)
    else if(!(maxHeadingDeviationDeg < map::INVALID_HEADING_VALUE))
    {
      // Heading not given look for airports as well
      // Check if airport exceeds maximum distance ==========================
      const map::MapAirport *ap = base->asPtr<map::MapAirport>();
      if(ap != nullptr)
      {
        // Check airports for helicopters - list contains only runway-less airports
        distanceMeter = ap->position.distanceMeterTo(pos);
        if(distanceMeter < maxDistanceMeter)
        {
          // Distance is within limits and airport found
          airport = *ap;
          qDebug() << Q_FUNC_INFO << "Found" << airport.ident << airport << atools::geo::meterToNm(distanceMeter) << "NM";
          break;
        }
        else
        {
          // Maximum distance exceeded - everything else (airport or runway) is more far away
          qDebug() << Q_FUNC_INFO << "Distance exceeded"
                   << atools::geo::meterToNm(distanceMeter) << "<" << atools::geo::meterToNm(maxDistanceMeter);
          break;
        }
      }
    }
  } // for(const map::MapBase *base : runwayAirports)

  if(runwayEnd.isValid())
    // Get airport for runway end
    getAirportById(airport, runway.airportId);
  else if(airport.isValid())
    // No runway end but airport found - make airport object complete
    getAirportById(airport, airport.id);
}

void AirportQuery::getRunwaysAndAirports(map::MapResultIndex& runwayAirports, const ageo::Rect& rect, const ageo::Pos& pos, bool noRunway)
{
  // Collect all objects first since index keeps pointers which are invalid once the lists grow
  map::MapResult result;

  // Get runways within rectangle =====================
  SqlQuery query(db);
  query.prepare("select * from runway where lonx between :leftx and :rightx and laty between :bottomy and :topy");

  for(const ageo::Rect& splitRect : rect.splitAtAntiMeridian())
  {
    query::bindRect(splitRect, &query);
    query.exec();

    while(query.next())
    {
      map::MapRunway runway;
      mapTypesFactory->fillRunway(query.record(), runway, true /* overview */);
      result.runways.append(runway);
    }
  }

  // Get airports without runways within rectangle too =====================
  if(noRunway)
  {
    query.prepare(QStringLiteral("select ") % airportOverviewColumns(db).join(QStringLiteral(", ")) % QStringLiteral(" from airport ") %
                  QStringLiteral(
                    "where lonx between :leftx and :rightx and laty between :bottomy and :topy and longest_runway_length = 0"));

    bool xp = NavApp::isAirportDatabaseXPlane(navdata /* navdata */);
    for(const ageo::Rect& splitRect : rect.splitAtAntiMeridian())
    {
      query::bindRect(splitRect, &query);
      query.exec();

      while(query.next())
      {
        map::MapAirport airport;
        mapTypesFactory->fillAirport(query.record(), airport, false /* complete */, navdata, xp);
        if(!navdata)
          queries->getAirportQueryNav()->correctAirportProcedureFlag(airport);
        result.airports.append(airport);
      }
    }
  }

  runwayAirports.add(result);

  // Sort by distance to airport or runway line nearest at beginning of list
  runwayAirports.sort(pos);
}

const QList<map::MapTaxiPath> *AirportQuery::getTaxiPaths(int airportId)
{
  if(!query::valid(Q_FUNC_INFO, taxiparthQuery))
    return nullptr;

  if(!taxipathCache.contains(airportId))
  {
    taxiparthQuery->bindValue(QStringLiteral(":airportId"), airportId);
    taxiparthQuery->exec();

    QList<map::MapTaxiPath> *tps = new QList<map::MapTaxiPath>;
    while(taxiparthQuery->next())
    {
      map::MapTaxiPath taxiPath;
      mapTypesFactory->fillTaxiPath(taxiparthQuery->record(), taxiPath);
      tps->append(taxiPath);
    }
    taxipathCache.insert(airportId, tps);
  }

  return taxipathCache.object(airportId);
}

const QList<map::MapRunway> *AirportQuery::getRunways(int airportId)
{
  if(!query::valid(Q_FUNC_INFO, runwaysByAirportIdQuery))
    return nullptr;

  if(!runwayCache.contains(airportId))
  {
    runwaysByAirportIdQuery->bindValue(QStringLiteral(":airportId"), airportId);
    runwaysByAirportIdQuery->exec();

    QList<map::MapRunway> *runways = new QList<map::MapRunway>;
    while(runwaysByAirportIdQuery->next())
    {
      map::MapRunway runway;
      mapTypesFactory->fillRunway(runwaysByAirportIdQuery->record(), runway, false);
      runways->append(runway);
    }

    // Sort to draw the hard/better runways last on top of other grass, turf, etc.
    using namespace std::placeholders;
    std::sort(runways->begin(), runways->end(), std::bind(&AirportQuery::runwayCompare, this, _1, _2));

    runwayCache.insert(airportId, runways);
  }

  return runwayCache.object(airportId);
}

QStringList AirportQuery::getRunwayNames(int airportId)
{
  const QList<map::MapRunway> *aprunways = getRunways(airportId);
  QStringList runwayNames;
  if(aprunways != nullptr)
  {
    for(const map::MapRunway& runway : *aprunways)
      runwayNames << runway.primaryName << runway.secondaryName;
    runwayNames.sort();
  }
  return runwayNames;
}

map::MapRunwayEnd AirportQuery::getRunwayEndByName(int airportId, const QString& runway)
{
  map::MapRunwayEnd end;
  for(const QString& rname : atools::fs::util::runwayNameZeroPrefixVariants(runway))
  {
    end = runwayEndByName(airportId, rname);
    if(end.isValid())
      break;
  }
  return end;
}

map::MapRunwayEnd AirportQuery::runwayEndByName(int airportId, const QString& runway)
{
  const QList<map::MapRunway> *aprunways = getRunways(airportId);
  if(aprunways != nullptr)
  {
    for(const map::MapRunway& mr : *aprunways)
    {
      if(atools::fs::util::runwayEqual(mr.primaryName, runway, false /* fuzzy */))
        return getRunwayEndById(mr.primaryEndId);

      if(atools::fs::util::runwayEqual(mr.secondaryName, runway, false /* fuzzy */))
        return getRunwayEndById(mr.secondaryEndId);
    }
  }
  return map::MapRunwayEnd();
}

bool AirportQuery::getBestRunwayEndForPosAndCourse(map::MapRunwayEnd& runwayEnd, map::MapAirport& airport, const ageo::Pos& pos,
                                                   float trackTrue, bool helicopter)
{
  qDebug() << Q_FUNC_INFO << "pos" << pos << "trackTrue" << trackTrue << "helicopter" << helicopter;

  runwayEnd.reset();
  airport.reset();

  // Get all airports without runways and runways nearby ordered by distance between pos and runway line
  // Use inflated rectangle for query
  map::MapResultIndex runwayAirports;
  getRunwaysAndAirports(runwayAirports, ageo::Rect(pos, MAX_RUNWAY_DISTANCE_METER_2, true /* fast */), pos, true /* noRunway */);
  qDebug() << Q_FUNC_INFO << "Found" << runwayAirports.size() << "runways and/or airports";

  if(!runwayAirports.isEmpty())
  {
    // Get closest airport and runway that matches heading closely - first iteration
    // Heading is ignored for helicopter
    // Airport is also returned if runway end was found
    bestRunwayEndAndAirport(runwayEnd, airport, runwayAirports, pos, trackTrue,
                            MAX_RUNWAY_DISTANCE_METER, helicopter ? map::INVALID_HEADING_VALUE : MAX_HEADING_RUNWAY_DEVIATION_DEG);

    if(!airport.isValid())
    {
      // Get closest airport and runway that matches heading with larger distance and tolerances - second iteration
      qDebug() << Q_FUNC_INFO << "No airport found. Second iteration.";
      runwayEnd.reset();
      airport.reset();
      bestRunwayEndAndAirport(runwayEnd, airport, runwayAirports, pos, trackTrue,
                              MAX_RUNWAY_DISTANCE_METER_2, helicopter ? map::INVALID_HEADING_VALUE : MAX_HEADING_RUNWAY_DEVIATION_DEG_2);
    }

    if(airport.isValid())
      qDebug() << Q_FUNC_INFO << "Found airport" << airport.ident << airport;

    if(runwayEnd.isValid())
      qDebug() << Q_FUNC_INFO << "Found runway end" << runwayEnd.name << runwayEnd;
  }

  return airport.isValid();
}

/* Compare runways to put betters ones (hard surface, longer) at the end of a list */
bool AirportQuery::runwayCompare(const map::MapRunway& r1, const map::MapRunway& r2)
{
  // The value returned indicates whether the element passed as first argument is
  // considered to go before the second
  int s1 = map::surfaceQuality(r1.surface);
  int s2 = map::surfaceQuality(r2.surface);
  if(s1 == s2)
    return r1.length < r2.length;
  else
    return s1 < s2;
}

QStringList AirportQuery::airportColumns(const atools::sql::SqlDatabase *db)
{
  // Common select statements
  QStringList airportQueryBase({
    "airport_id",
    "ident",
    "name",
    "rating",
    "has_avgas",
    "has_jetfuel", "has_tower_object",
    "tower_frequency", "atis_frequency", "awos_frequency", "asos_frequency", "unicom_frequency",
    "is_closed", "is_military", "is_addon",
    "num_apron", "num_taxi_path",
    "num_parking_gate", "num_parking_ga_ramp", "num_parking_cargo", "num_parking_mil_cargo", "num_parking_mil_combat",
    "num_runway_end_vasi", "num_runway_end_als", "num_runway_end_closed",
    "num_approach", "num_runway_hard", "num_runway_soft", "num_runway_water", "num_runway_light", "num_runway_end_ils",
    "num_helipad",
    "longest_runway_length", "longest_runway_heading",
    "mag_var",
    "tower_lonx", "tower_laty",
    "altitude",
    "lonx", "laty",
    "left_lonx", "top_laty", "right_lonx", "bottom_laty"
  });

  SqlUtil util(db);
  SqlRecord aprec = db->record("airport");
  if(aprec.contains("icao") && util.hasRows("airport", "icao is not null"))
    airportQueryBase.append("icao");
  if(aprec.contains("iata") && util.hasRows("airport", "iata is not null"))
    airportQueryBase.append("iata");
  if(aprec.contains("faa") && util.hasRows("airport", "faa is not null"))
    airportQueryBase.append("faa");
  if(aprec.contains("local") && util.hasRows("airport", "local is not null"))
    airportQueryBase.append("local");
  if(aprec.contains("region"))
    airportQueryBase.append("region");
  if(aprec.contains("flatten"))
    airportQueryBase.append("flatten");
  if(aprec.contains("is_3d"))
    airportQueryBase.append("is_3d");
  if(aprec.contains("transition_altitude"))
    airportQueryBase.append("transition_altitude");
  if(aprec.contains("transition_level"))
    airportQueryBase.append("transition_level");
  if(aprec.contains("type"))
    airportQueryBase.append("type");
  return airportQueryBase;
}

QStringList AirportQuery::airportOverviewColumns(const atools::sql::SqlDatabase *db)
{
  // Common select statements
  QStringList airportQueryBase({
    "airport_id", "ident", "name",
    "has_avgas", "has_jetfuel",
    "tower_frequency",
    "is_closed", "is_military", "is_addon", "rating",
    "num_runway_hard", "num_runway_soft", "num_runway_water", "num_helipad",
    "longest_runway_length", "longest_runway_heading", "mag_var",
    "lonx", "laty", "left_lonx", "top_laty", "right_lonx", "bottom_laty "
  });

  SqlRecord airportRec = db->record("airport");
  if(airportRec.contains("region"))
    airportQueryBase.append("region");
  if(airportRec.contains("is_3d"))
    airportQueryBase.append("is_3d");

  if(airportRec.contains("icao"))
    airportQueryBase.append("icao");
  if(airportRec.contains("iata"))
    airportQueryBase.append("iata");
  if(airportRec.contains("faa"))
    airportQueryBase.append("faa");
  if(airportRec.contains("local"))
    airportQueryBase.append("local");

  return airportQueryBase;
}

void AirportQuery::initQueries()
{
  // Common where clauses
  static const QString whereRect("lonx between :leftx and :rightx and laty between :bottomy and :topy");
  static const QString whereLimit(" limit " % QString::number(map::MAX_MAP_OBJECTS));

  const QStringList airportQueryBase = airportColumns(db);
  const QStringList airportQueryBaseOverview = airportOverviewColumns(db);

  QString parkingQueryBase("parking_id, airport_id, type, name, airline_codes, number, radius, heading, has_jetway, lonx, laty ");
  bool parkingHasSuffix = db->record("parking").contains("suffix");
  if(parkingHasSuffix)
    parkingQueryBase.append(", suffix ");

  deInitQueries();

  airportByIdQuery = new SqlQuery(db);
  airportByIdQuery->prepare("select " % airportQueryBase.join(", ") % " from airport where airport_id = :airportId");

  airportAdminByIdQuery = new SqlQuery(db);
  airportAdminByIdQuery->prepare("select city, state, country from airport where airport_id = :airportId");

  airportProcByIdQuery = new SqlQuery(db);
  airportProcByIdQuery->prepare("select 1 from approach where airport_id = :airportId limit 1");

  // STAR and approach - "not SID"
  procArrivalByAirportIdQuery = new SqlQuery(db);
  procArrivalByAirportIdQuery->prepare("select 1 from approach where airport_id = :airportId and  "
                                       "not (type = 'GPS' and suffix = 'D' and has_gps_overlay == 1) limit 1");

  // SID only
  procDepartureByAirportIdQuery = new SqlQuery(db);
  procDepartureByAirportIdQuery->prepare("select 1 from approach "
                                         "where airport_id = :airportId and type = 'GPS' and suffix = 'D' and has_gps_overlay == 1 limit 1");

  airportByIdentQuery = new SqlQuery(db);
  airportByIdentQuery->prepare("select " % airportQueryBase.join(", ") % " from airport where ident = :ident");

  airportsByTruncatedIdentQuery = new SqlQuery(db);
  airportsByTruncatedIdentQuery->prepare("select " % airportQueryBase.join(", ") % " from airport where ident like :ident");

  icaoCol = airportQueryBase.contains("icao");
  iataCol = airportQueryBase.contains("iata");
  faaCol = airportQueryBase.contains("faa");
  localCol = airportQueryBase.contains("local");

  QString sql("select " % airportQueryBase.join(", ") % " from airport where ");

  QStringList idents(" ident like :ident ");
  if(icaoCol)
    idents += " icao like :icao ";

  if(iataCol)
    idents += " iata like :iata ";

  if(faaCol)
    idents += " faa like :faa ";

  if(localCol)
    idents += " local like :local ";

  airportByOfficialQuery = new SqlQuery(db);
  airportByOfficialQuery->prepare(sql % idents.join(" or "));

  airportByPosQuery = new SqlQuery(db);
  airportByPosQuery->prepare("select " % airportQueryBase.join(", ") % " from airport  where " % whereRect % whereLimit);

  airportCoordsByIdentQuery = new SqlQuery(db);
  airportCoordsByIdentQuery->prepare("select lonx, laty from airport where ident = ? ");

  airportCoordsByIdentOrIcaoQuery = new SqlQuery(db);
  if(icaoCol)
    airportCoordsByIdentOrIcaoQuery->prepare("select lonx, laty from airport where ident = ? or icao = ? ");
  else
    airportCoordsByIdentOrIcaoQuery->prepare("select lonx, laty from airport where ident = ? ");

  airportByRectAndProcQuery = new SqlQuery(db);
  airportByRectAndProcQuery->prepare("select " % airportQueryBase.join(", ") % " from airport where " % whereRect %
                                     " and num_approach > 0 " % whereLimit);

  QString runwayEndQueryBase("e.runway_end_id, e.end_type, e.name, e.heading, e.left_vasi_pitch, e.right_vasi_pitch, e.is_pattern, "
                             "e.left_vasi_type, e.right_vasi_type, e.lonx, e.laty ");
  if(db->record("runway_end").contains("altitude"))
    runwayEndQueryBase.append(", e.altitude ");

  runwayEndByIdQuery = new SqlQuery(db);
  runwayEndByIdQuery->prepare("select " % runwayEndQueryBase % " from runway_end e where e.runway_end_id = :runwayEndId");

  runwayEndByNameQuery = new SqlQuery(db);
  runwayEndByNameQuery->prepare(
    "select " % runwayEndQueryBase %
    "from runway r join runway_end e on (r.primary_end_id = e.runway_end_id or r.secondary_end_id = e.runway_end_id) "
    "join airport a on r.airport_id = a.airport_id where e.name = :name and a.ident = :airport");

  runwayIdByEndIdQuery = new SqlQuery(db);
  runwayIdByEndIdQuery->prepare("select runway_id from runway "
                                "where primary_end_id = :runwayEndId or secondary_end_id = :runwayEndId");

  airportIdByRunwayEndIdQuery = new SqlQuery(db);
  airportIdByRunwayEndIdQuery->prepare("select airport_id from runway "
                                       "where primary_end_id = :runwayEndId or secondary_end_id = :runwayEndId");

  // Runways > 4000 feet for simplyfied runway overview
  runwayOverviewQuery = new SqlQuery(db);
  runwayOverviewQuery->prepare(
    "select length, heading, lonx, laty, primary_lonx, primary_laty, secondary_lonx, secondary_laty "
    "from runway where airport_id = :airportId and length > 4000 " % whereLimit);

  apronQuery = new SqlQuery(db);
  apronQuery->prepare("select * from apron where airport_id = :airportId");

  parkingQuery = new SqlQuery(db);
  parkingQuery->prepare("select " % parkingQueryBase % " from parking where airport_id = :airportId");

  // Start positions ordered by type (runway, helipad) and name
  startQuery = new SqlQuery(db);
  startQuery->prepare("select s.start_id, s.airport_id, s.runway_end_id, s.type, s.heading, s.number, s.runway_name, "
                      "s.altitude, s.lonx, s.laty "
                      "from start s where s.airport_id = :airportId order by s.type desc, s.runway_name");

  startByIdQuery = new SqlQuery(db);
  startByIdQuery->prepare("select start_id, airport_id, s.runway_end_id, type, heading, number, runway_name, altitude, lonx, laty "
                          "from start s where start_id = :startId");

  startByRunwayEndIdQuery = new SqlQuery(db);
  startByRunwayEndIdQuery->prepare("select start_id, airport_id, s.runway_end_id, type, heading, number, runway_name, altitude, lonx, laty "
                                   "from start s where runway_end_id = :runwayEndId");

  parkingTypeNumberQuery = new SqlQuery(db);
  parkingTypeNumberQuery->prepare("select " % parkingQueryBase %
                                  " from parking where airport_id = :airportId and name like :name and number = :number "
                                  " order by radius desc");

  if(parkingHasSuffix)
  {
    parkingTypeNumberSuffixQuery = new SqlQuery(db);
    parkingTypeNumberSuffixQuery->prepare("select " % parkingQueryBase %
                                          " from parking where airport_id = :airportId and name like :name and number = :number and "
                                          " suffix = :suffix order by radius desc");
  }

  parkingNameQuery = new SqlQuery(db);
  parkingNameQuery->prepare("select " % parkingQueryBase % " from parking where airport_id = :airportId and name like :name"
                                                           " order by radius desc");

  helipadQuery = new SqlQuery(db);
  helipadQuery->prepare(
    "select h.helipad_id, h.start_id, h.surface, h.type, h.length, h.width, h.airport_id, "
    " h.heading, h.is_transparent, h.is_closed, h.lonx, h.laty, s.number as start_number, s.runway_name as start_name "
    " from helipad h "
    " left outer join start s on s.start_id = h.start_id "
    " where h.airport_id = :airportId");

  taxiparthQuery = new SqlQuery(db);
  taxiparthQuery->prepare(
    "select type, surface, width, name, is_draw_surface, start_type, end_type, "
    "start_lonx, start_laty, end_lonx, end_laty "
    "from taxi_path where airport_id = :airportId");

  // Runway joined with both runway ends
  const QString runwayQuery("select r.*, p.name as primary_name, s.name as secondary_name, "
                            "p.name as primary_name, s.name as secondary_name, "
                            "r.primary_end_id, r.secondary_end_id, "
                            "r.edge_light, r.center_light, "
                            "p.offset_threshold as primary_offset_threshold,  p.has_closed_markings as primary_closed_markings, "
                            "s.offset_threshold as secondary_offset_threshold,  s.has_closed_markings as secondary_closed_markings,"
                            "p.blast_pad as primary_blast_pad,  p.overrun as primary_overrun, "
                            "s.blast_pad as secondary_blast_pad,  s.overrun as secondary_overrun,"
                            "r.primary_lonx, r.primary_laty, r.secondary_lonx, r.secondary_laty "
                            "from runway r "
                            "join runway_end p on r.primary_end_id = p.runway_end_id "
                            "join runway_end s on r.secondary_end_id = s.runway_end_id");

  runwaysByAirportIdQuery = new SqlQuery(db);
  runwaysByAirportIdQuery->prepare(runwayQuery % " where r.airport_id = :airportId");

  runwayByIdQuery = new SqlQuery(db);
  runwayByIdQuery->prepare(runwayQuery % " where r.runway_id = :runwayId");

  airportParkingQuery = new SqlQuery(db);
  airportParkingQuery->prepare("select * from parking where " % whereRect % whereLimit);

  airportStartQuery = new SqlQuery(db);
  airportStartQuery->prepare("select * from start where " % whereRect % whereLimit);

  loadAirportProcedureCache();
}

void AirportQuery::deInitQueries()
{
  runwayCache.clear();
  apronCache.clear();
  taxipathCache.clear();
  parkingCache.clear();
  parkingNamesCache.clear();
  startCache.clear();
  helipadCache.clear();
  airportIdentCache.clear();
  airportIdCache.clear();
  airportFuzzyIdCache.clear();
  airportsWithProceduresIdent.clear();
  airportsWithProceduresIata.clear();
  nearestAirportProcCache.clear();

  ATOOLS_DELETE(runwayOverviewQuery);
  ATOOLS_DELETE(apronQuery);
  ATOOLS_DELETE(parkingQuery);
  ATOOLS_DELETE(startQuery);
  ATOOLS_DELETE(startByIdQuery);
  ATOOLS_DELETE(startByRunwayEndIdQuery);
  ATOOLS_DELETE(parkingTypeNumberQuery);
  ATOOLS_DELETE(parkingTypeNumberSuffixQuery);
  ATOOLS_DELETE(parkingNameQuery);
  ATOOLS_DELETE(helipadQuery);
  ATOOLS_DELETE(taxiparthQuery);
  ATOOLS_DELETE(runwaysByAirportIdQuery);
  ATOOLS_DELETE(airportByIdQuery);
  ATOOLS_DELETE(airportAdminByIdQuery);
  ATOOLS_DELETE(airportProcByIdQuery);
  ATOOLS_DELETE(procDepartureByAirportIdQuery);
  ATOOLS_DELETE(procArrivalByAirportIdQuery);
  ATOOLS_DELETE(airportByIdentQuery);
  ATOOLS_DELETE(airportsByTruncatedIdentQuery);
  ATOOLS_DELETE(airportByOfficialQuery);
  ATOOLS_DELETE(airportByPosQuery);
  ATOOLS_DELETE(airportParkingQuery);
  ATOOLS_DELETE(airportStartQuery);
  ATOOLS_DELETE(airportCoordsByIdentQuery);
  ATOOLS_DELETE(airportCoordsByIdentOrIcaoQuery);
  ATOOLS_DELETE(airportByRectAndProcQuery);
  ATOOLS_DELETE(runwayEndByIdQuery);
  ATOOLS_DELETE(runwayEndByNameQuery);
  ATOOLS_DELETE(airportIdByRunwayEndIdQuery);
  ATOOLS_DELETE(runwayByIdQuery);
  ATOOLS_DELETE(runwayIdByEndIdQuery);
}
