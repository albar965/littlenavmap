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

#include "query/procedurequery.h"

#include "app/navapp.h"
#include "common/constants.h"
#include "common/proctypes.h"
#include "common/unit.h"
#include "fs/pln/flightplanconstants.h"
#include "fs/util/fsutil.h"
#include "geo/calculations.h"
#include "geo/line.h"
#include "query/airportquery.h"
#include "query/mapquery.h"
#include "query/querymanager.h"
#include "settings/settings.h"
#include "sql/sqldatabase.h"
#include "sql/sqlquery.h"
#include "sql/sqlrecord.h"

#include <QStringBuilder>

using atools::sql::SqlQuery;
using atools::geo::Pos;
using atools::geo::Line;
using atools::geo::Rect;
using atools::geo::LineString;
using atools::contains;
using atools::geo::meterToNm;
using atools::geo::opposedCourseDeg;
using atools::geo::nmToMeter;
using atools::geo::normalizeCourse;
using proc::MapProcedureLegs;
using proc::MapProcedureLeg;
using proc::MapAltRestriction;
using proc::MapSpeedRestriction;

namespace pln = atools::fs::pln;
namespace ageo = atools::geo;

ProcedureQuery::ProcedureQuery(atools::sql::SqlDatabase *sqlDbNav, const Queries *queriesParam)
  : dbNav(sqlDbNav)
{
  queries = queriesParam;
  verbose = atools::settings::Settings::instance().getAndStoreValue(lnm::OPTIONS_PROCEDURE_DEBUG, false).toBool();
}

ProcedureQuery::~ProcedureQuery()
{
  deInitQueries();
}

const proc::MapProcedureLegs *ProcedureQuery::getProcedureLegs(map::MapAirport airport, int procedureId)
{
  queries->getMapQuery()->getAirportNavReplace(airport);
  return fetchProcedureLegs(airport, procedureId);
}

const proc::MapProcedureLegs *ProcedureQuery::getTransitionLegs(map::MapAirport airport, int transitionId)
{
  queries->getMapQuery()->getAirportNavReplace(airport);
  return fetchTransitionLegs(airport, procedureIdForTransitionId(transitionId), transitionId);
}

int ProcedureQuery::procedureIdForTransitionId(int transitionId)
{
  int procedureId = -1;

  if(query::valid(Q_FUNC_INFO, procedureIdForTransQuery))
  {
    procedureIdForTransQuery->bindValue(QStringLiteral(":id"), transitionId);
    procedureIdForTransQuery->exec();
    if(procedureIdForTransQuery->next())
      procedureId = procedureIdForTransQuery->valueInt(QStringLiteral("approach_id"));
    procedureIdForTransQuery->finish();
  }
  return procedureId;
}

const proc::MapProcedureLeg *ProcedureQuery::getProcedureLeg(const map::MapAirport& airport, int procedureId, int legId)
{
#ifndef DEBUG_APPROACH_NO_CACHE
  if(procedureLegIndex.contains(legId))
  {
    // Already in index
    std::pair<int, int> val = procedureLegIndex.value(legId);

    // Ensure it is in the cache - reload if needed
    const MapProcedureLegs *legs = getProcedureLegs(airport, val.first);
    if(legs != nullptr)
      return &legs->at(procedureLegIndex.value(legId).second);
  }
  else
#endif
  {
    // Ensure it is in the cache - reload if needed
    const MapProcedureLegs *legs = getProcedureLegs(airport, procedureId);
    if(legs != nullptr && procedureLegIndex.contains(legId))
      // Use index to get leg
      return &legs->at(procedureLegIndex.value(legId).second);
  }

  if(verbose)
    qWarning() << "approach leg with id" << legId << "not found";

  return nullptr;
}

const proc::MapProcedureLeg *ProcedureQuery::getTransitionLeg(const map::MapAirport& airport, int legId)
{
#ifndef DEBUG_APPROACH_NO_CACHE
  if(transitionLegIndex.contains(legId))
  {
    // Already in index
    std::pair<int, int> val = transitionLegIndex.value(legId);

    // Ensure it is in the cache - reload if needed
    const MapProcedureLegs *legs = getTransitionLegs(airport, val.first);

    if(legs != nullptr)
      return &legs->at(transitionLegIndex.value(legId).second);
  }
  else
#endif
  {
    if(query::valid(Q_FUNC_INFO, transitionIdForLegQuery))
    {
      // Get transition ID for leg
      transitionIdForLegQuery->bindValue(QStringLiteral(":id"), legId);
      transitionIdForLegQuery->exec();
      if(transitionIdForLegQuery->next())
      {
        const MapProcedureLegs *legs = getTransitionLegs(airport, transitionIdForLegQuery->valueInt(QStringLiteral("id")));
        if(legs != nullptr && transitionLegIndex.contains(legId))
          return &legs->at(transitionLegIndex.value(legId).second);
      }
      transitionIdForLegQuery->finish();
    }
  }

  if(verbose)
    qWarning() << "transition leg with id" << legId << "not found";

  return nullptr;
}

const MapProcedureLegs *ProcedureQuery::getProcedureLegs(const map::MapAirport& airport, int procedureId, int transitionId)
{
  if(transitionId > 0)
    return getTransitionLegs(airport, transitionId);
  else
    return getProcedureLegs(airport, procedureId);
}

proc::MapProcedureLeg ProcedureQuery::buildProcedureLegEntry(const proc::MapProcedureLegs& legs, const map::MapAirport& airport)
{
  MapProcedureLeg leg;
  leg.legId = procedureLegQuery->valueInt(QStringLiteral("approach_leg_id"));
  leg.missed = procedureLegQuery->valueBool(QStringLiteral("is_missed"));
  buildLegEntry(procedureLegQuery, leg, legs, airport);
  return leg;
}

proc::MapProcedureLeg ProcedureQuery::buildTransitionLegEntry(const proc::MapProcedureLegs& legs, const map::MapAirport& airport)
{
  MapProcedureLeg leg;

  leg.legId = transitionLegQuery->valueInt(QStringLiteral("transition_leg_id"));

  // entry.dmeNavId = transitionLegQuery->value("dme_nav_id").toInt();
  // entry.dmeRadial = transitionLegQuery->value("dme_radial").toFloat();
  // entry.dmeDistance = transitionLegQuery->value("dme_distance").toFloat();
  // entry.dmeIdent = transitionLegQuery->value("dme_ident").toString();
  // if(!transitionLegQuery->isNull("dme_nav_id"))
  // {
  // entry.dme = mapQuery->getVorById(entry.dmeNavId);
  // entry.dmePos = entry.dme.position;
  // }

  leg.missed = false;
  buildLegEntry(transitionLegQuery, leg, legs, airport);
  return leg;
}

void ProcedureQuery::buildLegEntry(atools::sql::SqlQuery *query, proc::MapProcedureLeg& leg, const proc::MapProcedureLegs& legs,
                                   const map::MapAirport& airport)
{
  leg.type = proc::procedureLegEnum(query->valueStr(QStringLiteral("type")));

  leg.turnDirection = query->valueStr(QStringLiteral("turn_direction"));
  leg.arincDescrCode = query->valueStr(QStringLiteral("arinc_descr_code"), QString()).toUpper();

  leg.fixType = query->valueStr(QStringLiteral("fix_type"));
  leg.fixIdent = query->valueStr(QStringLiteral("fix_ident"));
  leg.fixAirportIdent = query->valueStr(QStringLiteral("fix_airport_ident"));
  leg.fixRegion = query->valueStr(QStringLiteral("fix_region"));
  leg.fixPos.setLonX(query->valueFloat(QStringLiteral("fix_lonx"), Pos::INVALID_VALUE));
  leg.fixPos.setLatY(query->valueFloat(QStringLiteral("fix_laty"), Pos::INVALID_VALUE));
  if(leg.fixPos.isNull(Pos::POS_EPSILON_1M)) // In case field is present but null
    leg.fixPos = Pos();

  // query->value(QStringLiteral("fix_airport_ident"));
  leg.recFixType = query->valueStr(QStringLiteral("recommended_fix_type"));
  leg.recFixIdent = query->valueStr(QStringLiteral("recommended_fix_ident"));
  leg.recFixRegion = query->valueStr(QStringLiteral("recommended_fix_region"));
  leg.recFixPos.setLonX(query->valueFloat(QStringLiteral("recommended_fix_lonx"), Pos::INVALID_VALUE));
  leg.recFixPos.setLatY(query->valueFloat(QStringLiteral("recommended_fix_laty"), Pos::INVALID_VALUE));
  if(leg.recFixPos.isNull(Pos::POS_EPSILON_1M)) // In case field is present but null
    leg.recFixPos = Pos();

  leg.flyover = query->valueBool(QStringLiteral("is_flyover"));
  leg.trueCourse = query->valueBool(QStringLiteral("is_true_course"));
  leg.course = query->valueFloat(QStringLiteral("course"));
  leg.distance = query->valueFloat(QStringLiteral("distance"));
  leg.time = query->valueFloat(QStringLiteral("time"));
  leg.theta = query->isNull(QStringLiteral("theta")) ? map::INVALID_COURSE_VALUE : query->valueFloat(QStringLiteral("theta"));
  leg.rho = query->isNull(QStringLiteral("rho")) ? map::INVALID_DISTANCE_VALUE : query->valueFloat(QStringLiteral("rho"));

  leg.calculatedDistance = 0.f;
  leg.calculatedTrueCourse = 0.f;
  leg.disabled = false;
  leg.malteseCross = false;
  leg.intercept = false;

  float alt1 = query->valueFloat(QStringLiteral("altitude1"));
  float alt2 = query->valueFloat(QStringLiteral("altitude2"));

  if(!query->isNull(QStringLiteral("alt_descriptor")) && (alt1 > 0.f || alt2 > 0.f))
  {
    QString descriptor = query->valueStr(QStringLiteral("alt_descriptor"));

    if(descriptor == QStringLiteral("A"))
    {
      if(alt2 < alt1 && alt2 > 0.f)
      {
        // Adjust ILS glide slope - workaround for missing G and I indicators

        // G Glide Slope altitude (MSL) specified in the second “Altitude” field and
        // “at” altitude specified in the first “Altitude” field on the FAF Waypoint in Precision Approach Coding
        // with electronic Glide Slope.
        // I Glide Slope Intercept Altitude specified in second “Altitude” field and
        // “at” altitude specified in first “Altitude” field on the FACF Waypoint in Precision Approach Coding
        // with electronic Glide Slope
        std::swap(alt1, alt2);
        leg.altRestriction.descriptor = MapAltRestriction::ILS_AT;
      }
      else
        leg.altRestriction.descriptor = MapAltRestriction::AT;
    }
    else if(descriptor == QStringLiteral("+"))
    {
      if(alt2 < alt1 && alt2 > 0.f)
      {
        // Adjust ILS glide slope - workaround for missing H and J indicators

        // H Glide Slope Altitude (MSL) specified in second “Altitude” field and
        // “at or above” altitude specified in first “Altitude” field on the FAF Waypoint in Precision Approach Coding
        // with electronic Glide Slope
        // J Glide Slope Intercept Altitude specified in second “Altitude” field and
        // “at or above” altitude J specified in first “Altitude” field on the FACF Waypoint in Precision Approach Coding
        // with electronic Glide Slope “At” altitude on the coded vertical angle in the
        std::swap(alt1, alt2);
        leg.altRestriction.descriptor = MapAltRestriction::ILS_AT_OR_ABOVE;
      }
      else
        leg.altRestriction.descriptor = MapAltRestriction::AT_OR_ABOVE;
    }
    else if(descriptor == QStringLiteral("-"))
      leg.altRestriction.descriptor = MapAltRestriction::AT_OR_BELOW;
    else if(descriptor == QStringLiteral("B"))
      leg.altRestriction.descriptor = MapAltRestriction::BETWEEN;
    else
      leg.altRestriction.descriptor = MapAltRestriction::AT;

    leg.altRestriction.alt1 = alt1;
    leg.altRestriction.alt2 = alt2;
  }
  else
  {
    leg.altRestriction.descriptor = MapAltRestriction::NO_ALT_RESTR;
    leg.altRestriction.alt1 = 0.f;
    leg.altRestriction.alt2 = 0.f;
  }

  if(query->hasField(QStringLiteral("speed_limit")))
  {
    float speedLimit = query->valueFloat(QStringLiteral("speed_limit"));

    if(speedLimit > 1.f)
    {
      QString type = query->valueStr(QStringLiteral("speed_limit_type"));

      leg.speedRestriction.speed = speedLimit;

      if(type == QStringLiteral("+")) // Minimum speed
        leg.speedRestriction.descriptor = MapSpeedRestriction::MIN;
      else if(type == QStringLiteral("-")) // Maximum speed
        leg.speedRestriction.descriptor = MapSpeedRestriction::MAX;
      else
        leg.speedRestriction.descriptor = MapSpeedRestriction::AT;
    }
  }
  else
  {
    leg.speedRestriction.descriptor = MapSpeedRestriction::NO_SPD_RESTR;
    leg.speedRestriction.speed = 0.f;
  }

  if(query->hasField(QStringLiteral("vertical_angle")) && !query->isNull(QStringLiteral("vertical_angle")))
    leg.verticalAngle = query->valueFloat(QStringLiteral("vertical_angle"));
  else
    leg.verticalAngle = map::INVALID_ANGLE_VALUE;

  if(query->hasField(QStringLiteral("rnp")) && !query->isNull(QStringLiteral("rnp")))
    leg.rnp = query->valueFloat(QStringLiteral("rnp"));
  else
    leg.rnp = map::INVALID_DISTANCE_VALUE;

  leg.magvar = map::INVALID_MAGVAR;

  // Use fix position if present - otherwise use airport position to get nearest fix
  Pos fixPos = leg.fixPos.isValid() ? leg.fixPos : airport.position;
  Pos recFixPos = leg.recFixPos.isValid() ? leg.recFixPos : airport.position;

  // ============================================================================================
  // Load full navaid information for fix and set fix position
  if(leg.fixType == QStringLiteral("W") || leg.fixType == QStringLiteral("TW"))
  {
    mapObjectByIdent(leg.navaids, map::WAYPOINT, leg.fixIdent, leg.fixRegion, leg.fixAirportIdent, fixPos);
    if(leg.navaids.waypoints.isEmpty() && !leg.fixAirportIdent.isEmpty())
    {
      // Try again without airport id if nothing found and airport id given
      mapObjectByIdent(leg.navaids, map::WAYPOINT, leg.fixIdent, leg.fixRegion, QString(), fixPos);
    }

    if(!leg.navaids.waypoints.isEmpty())
    {
      leg.fixPos = leg.navaids.waypoints.constFirst().position;
      leg.magvar = leg.navaids.waypoints.constFirst().magvar;
    }
  }
  else if(leg.fixType == QStringLiteral("V"))
  {
    // Get both VOR with region and ILS without region
    mapObjectByIdent(leg.navaids, map::VOR, leg.fixIdent, leg.fixRegion, QString(), fixPos);
    mapObjectByIdent(leg.navaids, map::ILS, leg.fixIdent, QString(), airport.ident, fixPos);

    // Get closest navaid ============================
    if(leg.navaids.hasVor() && leg.navaids.hasIls())
    {
      // Remove the one with is farther away from the airport or fix position
      if(leg.navaids.vors.constFirst().position.distanceMeterTo(fixPos) < leg.navaids.ils.constFirst().position.distanceMeterTo(fixPos))
        leg.navaids.clear(map::ILS); // VOR is closer
      else
        leg.navaids.clear(map::VOR); // ILS is closer
    }

    // Copy values ============================
    if(leg.navaids.hasVor())
    {
      leg.fixPos = leg.navaids.vors.constFirst().position;
      leg.magvar = leg.navaids.vors.constFirst().magvar;

      // Also update region and type if missing
      if(leg.fixRegion.isEmpty())
        leg.fixRegion = leg.navaids.vors.constFirst().region;
      if(leg.fixType.isEmpty())
        leg.fixType = QStringLiteral("V");
    }
    else if(leg.navaids.hasIls())
    {
      const map::MapIls& ils = leg.navaids.ils.constFirst();

      // For DME-distance legs (CD, VD, FD), use DME antenna position if available
      // For other leg types, use LOC antenna position
      if(atools::contains(leg.type, {proc::COURSE_TO_DME_DISTANCE,
                                     proc::HEADING_TO_DME_DISTANCE_TERMINATION,
                                     proc::TRACK_FROM_FIX_TO_DME_DISTANCE}) &&
         ils.dmePos.isValid())
        leg.fixPos = ils.dmePos;
      else
        leg.fixPos = ils.position;

      leg.magvar = ils.magvar;

      // Also update region and type if missing
      if(leg.fixRegion.isEmpty())
        leg.fixRegion = ils.region;
      if(leg.fixType.isEmpty())
        leg.fixType = QStringLiteral("L");
    }
  }
  else if(leg.fixType == QStringLiteral("N") || leg.fixType == QStringLiteral("TN"))
  {
    mapObjectByIdent(leg.navaids, map::NDB, leg.fixIdent, leg.fixRegion, QString(), fixPos);
    if(!leg.navaids.ndbs.isEmpty())
    {
      leg.fixPos = leg.navaids.ndbs.constFirst().position;
      leg.magvar = leg.navaids.ndbs.constFirst().magvar;
    }
  }
  else if(leg.fixType == QStringLiteral("R"))
  {
    // Corrected later in processDepartureRunway() and processApproachRunway()
    runwayEndByName(leg.navaids, leg.fixIdent, airport);
    leg.fixPos = leg.navaids.runwayEnds.isEmpty() ? airport.position : leg.navaids.runwayEnds.constFirst().position;
  }
  else if(leg.fixType == QStringLiteral("A"))
  {
    mapObjectByIdent(leg.navaids, map::AIRPORT, leg.fixIdent, QString(), airport.ident, fixPos);

    // Try to workaround the 4/3 three letter airport idents (K1G5 vs 1G5)
    if(leg.navaids.airports.isEmpty() && leg.fixIdent.size() == 4 &&
       (leg.fixIdent.startsWith(QStringLiteral("X")) || leg.fixIdent.startsWith(QStringLiteral("K")) ||
        leg.fixIdent.startsWith(QStringLiteral("C"))))
      mapObjectByIdent(leg.navaids, map::AIRPORT, leg.fixIdent.right(3), QString(), airport.ident, fixPos);

    if(!leg.navaids.airports.isEmpty())
    {
      leg.fixAirportIdent = leg.fixIdent = leg.navaids.airports.constFirst().ident;
      leg.fixPos = leg.navaids.airports.constFirst().position;
      leg.magvar = leg.navaids.airports.constFirst().magvar;
    }
  }
  else if(leg.fixType == QStringLiteral("L") || leg.fixType.isEmpty() /* Workaround for missing navaid type in DFD */)
  {
    mapObjectByIdent(leg.navaids, map::ILS, leg.fixIdent, QString(), airport.ident, fixPos);
    if(!leg.navaids.ils.isEmpty())
    {
      const map::MapIls& ils = leg.navaids.ils.constFirst();

      // For DME-distance legs (CD, VD, FD), use DME antenna position if available
      // For other leg types, use LOC antenna position
      if(atools::contains(leg.type, {proc::COURSE_TO_DME_DISTANCE,
                                     proc::HEADING_TO_DME_DISTANCE_TERMINATION,
                                     proc::TRACK_FROM_FIX_TO_DME_DISTANCE}) &&
         ils.dmePos.isValid())
        leg.fixPos = ils.dmePos;
      else
        leg.fixPos = ils.position;

      leg.magvar = ils.magvar;

      if(leg.fixRegion.isEmpty())
        leg.fixRegion = ils.region;
      if(leg.fixType.isEmpty())
        leg.fixType = QStringLiteral("L");
    }
    else
    {
      // Use a VOR or DME as fallback
      leg.navaids.clear();
      mapObjectByIdent(leg.navaids, map::VOR, leg.fixIdent, QString(), airport.ident, fixPos);
      if(!leg.navaids.vors.isEmpty())
      {
        leg.fixPos = leg.navaids.vors.constFirst().position;
        leg.magvar = leg.navaids.vors.constFirst().magvar;

        if(leg.fixRegion.isEmpty())
          leg.fixRegion = leg.navaids.vors.constFirst().region;
        if(leg.fixType.isEmpty())
          leg.fixType = QStringLiteral("V");
      }
      else
      {
        // Use a NDB as second fallback
        leg.navaids.clear();
        mapObjectByIdent(leg.navaids, map::NDB, leg.fixIdent, QString(), airport.ident, fixPos);
        if(!leg.navaids.ndbs.isEmpty())
        {
          leg.fixPos = leg.navaids.ndbs.constFirst().position;
          leg.magvar = leg.navaids.ndbs.constFirst().magvar;

          if(leg.fixRegion.isEmpty())
            leg.fixRegion = leg.navaids.ndbs.constFirst().region;
          if(leg.fixType.isEmpty())
            leg.fixType = QStringLiteral("N");
        }
      }
    }
  }

  // ============================================================================================
  // Load navaid information for recommended fix and set fix position
  // Also update magvar if not already set
  if(leg.recFixType == QStringLiteral("W") || leg.recFixType == QStringLiteral("TW"))
  {
    mapObjectByIdent(leg.recNavaids, map::WAYPOINT, leg.recFixIdent, leg.recFixRegion, QString(), recFixPos);
    if(!leg.recNavaids.waypoints.isEmpty())
    {
      leg.recFixPos = leg.recNavaids.waypoints.constFirst().position;

      if(!(leg.magvar < map::INVALID_MAGVAR))
        leg.magvar = leg.recNavaids.waypoints.constFirst().magvar;
    }
  }
  else if(leg.recFixType == QStringLiteral("V"))
  {
    // Get both VOR with region and ILS without region
    mapObjectByIdent(leg.recNavaids, map::VOR, leg.recFixIdent, leg.recFixRegion, QString(), recFixPos);
    mapObjectByIdent(leg.recNavaids, map::ILS, leg.recFixIdent, QString(), airport.ident, recFixPos);

    if(leg.recNavaids.hasVor() && leg.recNavaids.hasIls())
    {
      // Remove the one with is farther away from the airport or fix position
      if(leg.recNavaids.vors.constFirst().position.distanceMeterTo(recFixPos) <
         leg.recNavaids.ils.constFirst().position.distanceMeterTo(recFixPos))
        leg.recNavaids.clear(map::ILS); // VOR is closer
      else
        leg.recNavaids.clear(map::VOR); // ILS is closer
    }

    if(leg.recNavaids.hasVor())
    {
      leg.recFixPos = leg.recNavaids.vors.constFirst().position;

      if(!(leg.magvar < map::INVALID_MAGVAR))
        leg.magvar = leg.recNavaids.vors.constFirst().magvar;

      // Also update region and type if missing
      if(leg.recFixRegion.isEmpty())
        leg.recFixRegion = leg.recNavaids.vors.constFirst().region;

      if(leg.recFixType.isEmpty())
        leg.recFixType = QStringLiteral("V");
    }
    else if(leg.recNavaids.hasIls())
    {
      const map::MapIls& ils = leg.recNavaids.ils.constFirst();

      // For DME-distance legs (CD, VD, FD), use DME antenna position if available
      // For other leg types, use LOC antenna position
      if(atools::contains(leg.type, {proc::COURSE_TO_DME_DISTANCE,
                                     proc::HEADING_TO_DME_DISTANCE_TERMINATION,
                                     proc::TRACK_FROM_FIX_TO_DME_DISTANCE}) &&
         ils.dmePos.isValid())
        leg.recFixPos = ils.dmePos;
      else
        leg.recFixPos = ils.position;

      if(!(leg.magvar < map::INVALID_MAGVAR))
        leg.magvar = ils.magvar;

      // Also update region and type if missing
      if(leg.recFixRegion.isEmpty())
        leg.recFixRegion = leg.recNavaids.ils.constFirst().region;

      if(leg.recFixType.isEmpty())
        leg.recFixType = QStringLiteral("L");
    }
  }
  else if(leg.recFixType == QStringLiteral("N") || leg.recFixType == QStringLiteral("TN"))
  {
    // Try ILS/LOC with the same name first if this is a ILS/LOC approach
    // Due to an error in the DFD compiler co-located ILS/LOC and NDB always select the NDB
    // Example ENOV LDMB. LOC and NDB have name HN.
    bool foundIls = false;
    if((NavApp::isNavDataAll() || NavApp::isNavDataMixed()) && legs.hasFrequency())
    {
      mapObjectByIdent(leg.recNavaids, map::ILS, leg.recFixIdent, leg.recFixRegion, QString(), recFixPos);
      if(!leg.recNavaids.ils.isEmpty() &&
         airport.position.distanceMeterTo(leg.recNavaids.ils.constFirst().position) < atools::geo::nmToMeter(20))
      {
        const map::MapIls& ils = leg.recNavaids.ils.constFirst();

        // For DME-distance legs (CD, VD, FD), use DME antenna position if available
        // For other leg types, use LOC antenna position
        if(atools::contains(leg.type, {proc::COURSE_TO_DME_DISTANCE,
                                       proc::HEADING_TO_DME_DISTANCE_TERMINATION,
                                       proc::TRACK_FROM_FIX_TO_DME_DISTANCE}) &&
           ils.dmePos.isValid())
          leg.recFixPos = ils.dmePos;
        else
          leg.recFixPos = ils.position;

        leg.recFixType = ils.isLoc() ? QStringLiteral("L") : QStringLiteral("I");

        if(!(leg.magvar < map::INVALID_MAGVAR))
          leg.magvar = ils.magvar;

        foundIls = true;
      }
    }

    if(!foundIls)
    {
      mapObjectByIdent(leg.recNavaids, map::NDB, leg.recFixIdent, leg.recFixRegion, QString(), recFixPos);
      if(!leg.recNavaids.ndbs.isEmpty())
      {
        leg.recFixPos = leg.recNavaids.ndbs.constFirst().position;

        if(!(leg.magvar < map::INVALID_MAGVAR))
          leg.magvar = leg.recNavaids.ndbs.constFirst().magvar;
      }
    }
  }
  else if(leg.recFixType == QStringLiteral("R"))
  {
    // Corrected later for simulator runway end and offset
    runwayEndByName(leg.recNavaids, leg.recFixIdent, airport);
    leg.recFixPos = leg.recNavaids.runwayEnds.isEmpty() ? airport.position : leg.recNavaids.runwayEnds.constFirst().position;
  }
  else if(leg.recFixType == QStringLiteral("L") || leg.recFixType.isEmpty() /* Workaround for missing navaid type in DFD */)
  {
    mapObjectByIdent(leg.recNavaids, map::ILS, leg.recFixIdent, QString(), airport.ident, recFixPos);
    if(!leg.recNavaids.ils.isEmpty())
    {
      const map::MapIls& ils = leg.recNavaids.ils.constFirst();

      // For DME-distance legs (CD, VD, FD), use DME antenna position if available
      // For other leg types, use LOC antenna position
      if(atools::contains(leg.type, {proc::COURSE_TO_DME_DISTANCE,
                                     proc::HEADING_TO_DME_DISTANCE_TERMINATION,
                                     proc::TRACK_FROM_FIX_TO_DME_DISTANCE}) &&
         ils.dmePos.isValid())
        leg.recFixPos = ils.dmePos;
      else
        leg.recFixPos = ils.position;

      if(!(leg.magvar < map::INVALID_MAGVAR))
        leg.magvar = ils.magvar;

      if(leg.recFixRegion.isEmpty())
        leg.recFixRegion = ils.region;

      if(leg.recFixType.isEmpty())
        leg.recFixType = QStringLiteral("L");
    }
    else
    {
      // Use a VOR or DME as fallback
      leg.recNavaids.clear();
      mapObjectByIdent(leg.recNavaids, map::VOR, leg.recFixIdent, QString(), airport.ident, recFixPos);
      if(!leg.recNavaids.vors.isEmpty())
      {
        leg.recFixPos = leg.recNavaids.vors.constFirst().position;

        if(!(leg.magvar < map::INVALID_MAGVAR))
          leg.magvar = leg.recNavaids.vors.constFirst().magvar;

        if(leg.recFixRegion.isEmpty())
          leg.recFixRegion = leg.recNavaids.vors.constFirst().region;

        if(leg.recFixType.isEmpty())
          leg.recFixType = QStringLiteral("V");
      }
      else
      {
        // Use a NDB as second fallback
        leg.recNavaids.clear();
        mapObjectByIdent(leg.recNavaids, map::NDB, leg.recFixIdent, QString(), airport.ident, recFixPos);
        if(!leg.recNavaids.ndbs.isEmpty())
        {
          leg.recFixPos = leg.recNavaids.ndbs.constFirst().position;

          if(!(leg.magvar < map::INVALID_MAGVAR))
            leg.magvar = leg.recNavaids.ndbs.constFirst().magvar;

          if(leg.recFixRegion.isEmpty())
            leg.recFixRegion = leg.recNavaids.ndbs.constFirst().region;

          if(leg.recFixType.isEmpty())
            leg.recFixType = QStringLiteral("N");
        }
      }
    }
  }
}

void ProcedureQuery::runwayEndByName(map::MapResult& result, const QString& name, const map::MapAirport& airport)
{
  Q_ASSERT(airport.navdata);
  queries->getMapQuery()->getRunwayEndByNameFuzzy(result.runwayEnds, name, airport, true /* navdata */);
}

void ProcedureQuery::runwayEndByNameSim(map::MapResult& result, const QString& name, const map::MapAirport& airport)
{
  Q_ASSERT(!airport.navdata);
  queries->getMapQuery()->getRunwayEndByNameFuzzy(result.runwayEnds, name, airport, false /* navdata */);
}

void ProcedureQuery::mapObjectByIdent(map::MapResult& result, map::MapTypes type,
                                      const QString& ident, const QString& region, const QString& airport,
                                      const Pos& sortByDistancePos)
{
  MapQuery *mapQuery = queries->getMapQuery();

  mapQuery->getMapObjectByIdent(result, type, ident, region, airport, sortByDistancePos,
                                nmToMeter(1000.f), true /* airport from nav database */);

  if(result.isEmpty(type) && !region.isEmpty())
    // Try again in 1000 nm radius by excluding the region if given
    mapQuery->getMapObjectByIdent(result, type, ident, QString(), airport, sortByDistancePos,
                                  nmToMeter(1000.f), true /* airport from nav database */);

  if(result.isEmpty(type) && !airport.isEmpty())
    // Try again in 1000 nm radius by excluding the region and airport
    mapQuery->getMapObjectByIdent(result, type, ident, QString(), QString(), sortByDistancePos,
                                  nmToMeter(1000.f), true /* airport from nav database */);

  // result always sorted by distance
}

void ProcedureQuery::processMagvar(proc::MapProcedureLegs& legs, const map::MapAirport& airport) const
{
  // Calculate average magvar for all legs
  float avgMagvar = 0.f;
  float num = 0.f;
  for(int i = 0; i < legs.size(); i++)
  {
    if(legs.at(i).magvar < map::INVALID_MAGVAR)
    {
      avgMagvar += legs.at(i).magvar;
      num++;
    }
  }

  if(num > 0)
    avgMagvar /= num;
  else
    // Use magnetic variance of the airport if nothing found
    avgMagvar = airport.magvar;

  // Assign average to legs with no magvar
  for(MapProcedureLeg& leg : legs.procedureLegs)
  {
    if(!(leg.magvar < map::INVALID_MAGVAR))
      leg.magvar = avgMagvar;
  }

  for(MapProcedureLeg& leg : legs.transitionLegs)
  {
    if(!(leg.magvar < map::INVALID_MAGVAR))
      leg.magvar = avgMagvar;
  }
}

void ProcedureQuery::updateBounding(proc::MapProcedureLegs& legs) const
{
  updateBounding(legs, legs.bounding, false /* includeRecommended */, false /* includeMissed */);
  updateBounding(legs, legs.boundingWithMissed, false /* includeRecommended */, true /* includeMissed */);
  updateBounding(legs, legs.boundingWithRecommended, true /* includeRecommended */, true /* includeMissed */);
}

void ProcedureQuery::updateBounding(proc::MapProcedureLegs& legs, atools::geo::Rect& bounding, bool includeRecommended,
                                    bool includeMissed) const
{
  for(int i = 0; i < legs.size(); i++)
  {
    const proc::MapProcedureLeg& leg = legs.at(i);

    if(!includeMissed && leg.isMissed())
      break;

    if(leg.isHold())
    {
      // Simply extend bounding by a rectangle with the radius of hold distance - assume 250 kts if time is used
      bounding.extend(Rect(leg.fixPos, leg.distance > 0 ?
                           nmToMeter(leg.distance * 2.f) :
                           nmToMeter(leg.time > 0.f ? leg.time / 60.f * 250.f : 10.f), true /* fast */));
      bounding.extend(leg.holdLine.boundingRect());
    }
    else if(leg.isProcedureTurn())
    {
      bounding.extend(leg.procedureTurnPos);

      // Approximate the extension of the turn section
      bounding.extend(leg.procedureTurnPos.endpoint(ageo::nmToMeter(8.f), leg.legTrueCourse()));
    }

    bounding.extend(leg.fixPos);
    if(includeRecommended)
      bounding.extend(leg.recFixPos);
    bounding.extend(leg.interceptPos);
    bounding.extend(leg.line.boundingRect());
    bounding.extend(leg.geometry);
  }
}

proc::MapProcedureLegs *ProcedureQuery::fetchProcedureLegs(const map::MapAirport& airport, int procedureId)
{
  Q_ASSERT(airport.navdata);

#ifndef DEBUG_APPROACH_NO_CACHE
  if(!procedureCache.contains(procedureId))
#endif
  {
#ifdef DEBUG_INFORMATION
    qDebug() << Q_FUNC_INFO << airport.ident << "procedureId" << procedureId;
#endif

    MapProcedureLegs *legs = buildProcedureLegs(airport, procedureId);
    postProcessLegs(airport, *legs, true /* addArtificialLegs */);

    for(int i = 0; i < legs->size(); i++)
      procedureLegIndex.insert(legs->at(i).legId, std::make_pair(procedureId, i));

    procedureCache.insert(procedureId, legs);
  }

  return procedureCache.object(procedureId);
}

proc::MapProcedureLegs *ProcedureQuery::fetchTransitionLegs(const map::MapAirport& airport, int procedureId, int transitionId)
{
  Q_ASSERT(airport.navdata);

  if(!query::valid(Q_FUNC_INFO, transitionLegQuery) || !query::valid(Q_FUNC_INFO, transitionQuery))
    return nullptr;

#ifndef DEBUG_APPROACH_NO_CACHE
  if(!transitionCache.contains(transitionId))
#endif
  {
#ifdef DEBUG_INFORMATION
    qDebug() << Q_FUNC_INFO << airport.ident << "procedureId" << procedureId
             << "transitionId" << transitionId;
#endif

    proc::MapProcedureLegs *legs = new proc::MapProcedureLegs;
    legs->ref.airportId = airport.id;
    legs->ref.procedureId = procedureId;
    legs->ref.transitionId = transitionId;
    legs->ref.mapType = legs->mapType;

    transitionLegQuery->bindValue(QStringLiteral(":id"), transitionId);
    transitionLegQuery->exec();
    while(transitionLegQuery->next())
    {
      legs->transitionLegs.append(buildTransitionLegEntry(*legs, airport));
      legs->transitionLegs.last().airportId = airport.id;
      legs->transitionLegs.last().procedureId = procedureId;
      legs->transitionLegs.last().transitionId = transitionId;
    }

    // Add a full copy of the approach because approach legs will be modified for different transitions
    const proc::MapProcedureLegs *procedure = buildProcedureLegs(airport, procedureId);
    legs->procedureLegs = procedure->procedureLegs;
    legs->runwayEnd = procedure->runwayEnd;
    legs->runway = procedure->runway;
    legs->type = procedure->type;
    legs->suffix = procedure->suffix;
    legs->procedureFixIdent = procedure->procedureFixIdent;
    legs->arincName = procedure->arincName;
    legs->airportIdent = procedure->airportIdent;
    legs->aircraftCategory = procedure->aircraftCategory;
    legs->gpsOverlay = procedure->gpsOverlay;
    legs->verticalAngle = procedure->verticalAngle;
    legs->rnp = procedure->rnp;
    legs->circleToLand = procedure->circleToLand;

    delete procedure;

    transitionQuery->bindValue(QStringLiteral(":id"), transitionId);
    transitionQuery->exec();
    if(transitionQuery->next())
    {
      legs->transitionType = transitionQuery->valueStr(QStringLiteral("type"));
      legs->transitionFixIdent = transitionQuery->valueStr(QStringLiteral("fix_ident"));
    }
    transitionQuery->finish();

    postProcessLegs(airport, *legs, true /*addArtificialLegs*/);

    for(int i = 0; i < legs->size(); ++i)
      transitionLegIndex.insert(legs->at(i).legId, std::make_pair(transitionId, i));

    transitionCache.insert(transitionId, legs);
  }

  return transitionCache.object(transitionId);
}

proc::MapProcedureLegs *ProcedureQuery::buildProcedureLegs(const map::MapAirport& airport, int procedureId)
{
  Q_ASSERT(airport.navdata);

  if(!query::valid(Q_FUNC_INFO, procedureLegQuery) || !query::valid(Q_FUNC_INFO, procedureQuery))
    return nullptr;

  proc::MapProcedureLegs *legs = new proc::MapProcedureLegs;
  legs->ref.airportId = airport.id;
  legs->ref.procedureId = procedureId;
  legs->ref.transitionId = -1;
  legs->ref.mapType = legs->mapType;

  // Populated when processing artifical legs
  legs->circleToLand = false;

  // Load basic approach information ======================
  procedureQuery->bindValue(QStringLiteral(":id"), procedureId);
  procedureQuery->exec();
  if(procedureQuery->next())
  {
    legs->type = procedureQuery->valueStr(QStringLiteral("type"));
    legs->suffix = procedureQuery->valueStr(QStringLiteral("suffix"));
    legs->procedureFixIdent = procedureQuery->valueStr(QStringLiteral("fix_ident"));
    legs->arincName = procedureQuery->valueStr(QStringLiteral("arinc_name"), QString());
    legs->airportIdent = procedureQuery->valueStr(QStringLiteral("airport_ident"), QString());
    legs->aircraftCategory = procedureQuery->valueStr(QStringLiteral("aircraft_category"), QString());
    legs->gpsOverlay = procedureQuery->valueBool(QStringLiteral("has_gps_overlay"), false);
    legs->verticalAngle = procedureQuery->valueBool(QStringLiteral("has_vertical_angle"), false);
    legs->rnp = procedureQuery->valueBool(QStringLiteral("has_rnp"), false);
    legs->runway = procedureQuery->valueStr(QStringLiteral("runway_name"));
  }
  procedureQuery->finish();

  // Load all legs ======================
  procedureLegQuery->bindValue(QStringLiteral(":id"), procedureId);
  procedureLegQuery->exec();
  while(procedureLegQuery->next())
  {
    legs->procedureLegs.append(buildProcedureLegEntry(*legs, airport));
    legs->procedureLegs.last().airportId = airport.id;
    legs->procedureLegs.last().procedureId = procedureId;
  }

  // Get all runway ends if they are in the database
  bool runwayFound = false;
  runwayEndIdQuery->bindValue(QStringLiteral(":id"), procedureId);
  runwayEndIdQuery->exec();
  if(runwayEndIdQuery->next())
  {
    if(!runwayEndIdQuery->isNull(QStringLiteral("runway_end_id")))
    {
      legs->runwayEnd = queries->getAirportQueryNav()->getRunwayEndById(runwayEndIdQuery->valueInt(QStringLiteral("runway_end_id")));

      // Add altitude to position since it is needed to display the first point in the SID
      legs->runwayEnd.position.setAltitude(airport.getAltitude());
      runwayFound = true;
    }
  }
  runwayEndIdQuery->finish();

  if(!runwayFound)
  {
    // Nothing found in the database - search by name fuzzy or add a dummy entry if nothing was found by name
    if(verbose)
      qWarning() << Q_FUNC_INFO << procedureId << "not found";

    map::MapResult result;
    runwayEndByName(result, legs->runway, airport);

    if(!result.runwayEnds.isEmpty())
      legs->runwayEnd = result.runwayEnds.constFirst();
  }

  return legs;
}

void ProcedureQuery::postProcessLegs(const map::MapAirport& airport, proc::MapProcedureLegs& legs, bool addArtificialLegs) const
{
  // Clear lists so this method can run twice on a legs object
  for(MapProcedureLeg& leg : legs.procedureLegs)
  {
    leg.displayText.clear();
    leg.remarks.clear();
    leg.geometry.clear();
    leg.line.setPos1(Pos());
    leg.line.setPos2(Pos());
  }

  for(MapProcedureLeg& leg : legs.transitionLegs)
  {
    leg.displayText.clear();
    leg.remarks.clear();
    leg.geometry.clear();
    leg.line.setPos1(Pos());
    leg.line.setPos2(Pos());
  }

  // Update the mapTypes
  assignType(legs);

  // Set the force altitude flag for FAF and FACF
  processAltRestrictions(legs);

  processMagvar(legs, airport);

  // Prepare all leg coordinates and fill line
  processLegs(legs);

  // Add artificial legs (not in the database) that end at or start before the runway
  processArtificialLegs(legs, airport, addArtificialLegs);

  // Calculate intercept terminators
  processCourseInterceptLegs(legs);

  // Align approach runway according to displaced threshold, set runwayApproachPos and correct following missed leg
  // Either sim or nav coordinates depending on exact runway name match
  processApproachRunway(legs, airport);

  // Add additional geometry to have departure partially aligned with runway
  processDepartureRunway(legs, airport);

  // fill distance and course as well as geometry field
  processLegsDistanceAndCourse(legs);

  // Correct overlapping conflicting altitude restrictions
  processLegsFixRestrictions(legs, airport);

  // Update bounding rectangle
  updateBounding(legs);

  // Collect leg errors to procedure error
  processLegErrors(legs);

  // Check which leg is used to draw the Maltesian cross
  processLegsFafAndFacf(legs);
}

void ProcedureQuery::processArtificialLegs(proc::MapProcedureLegs& legs, const map::MapAirport& airport, bool addArtificialLegs) const
{
  if(!legs.isEmpty() && addArtificialLegs)
  {
    if(!legs.transitionLegs.isEmpty() && !legs.procedureLegs.isEmpty())
    {
      // ====================================================================================
      // Insert leg between procedure and transition and add new one to procedure
      if(legs.mapType & proc::PROCEDURE_SID_ALL)
      {
        MapProcedureLeg& firstTransLeg = legs.transitionLegs.first();
        MapProcedureLeg& lastApprLeg = legs.procedureLegs.last();

        if((firstTransLeg.fixIdent != lastApprLeg.fixIdent || firstTransLeg.fixRegion != lastApprLeg.fixRegion) &&
           firstTransLeg.isInitialFix() &&
           contains(lastApprLeg.type, {proc::COURSE_TO_FIX, proc::CUSTOM_APP_RUNWAY, proc::CUSTOM_DEP_END,
                                       proc::DIRECT_TO_FIX, proc::TRACK_TO_FIX}))
        {
          // Correct previous and last position
          firstTransLeg.line.setPos1(firstTransLeg.fixPos);
          lastApprLeg.line.setPos2(lastApprLeg.fixPos);

          // Insert a new leg
          MapProcedureLeg leg = firstTransLeg;
          leg.type = proc::DIRECT_TO_FIX;
          leg.mapType = proc::PROCEDURE_SID;
          leg.line = Line(lastApprLeg.line.getPos2(), firstTransLeg.line.getPos1());
          leg.turnDirection.clear();
          leg.displayText.clear();
          leg.remarks.clear();

          leg.transitionId = -1;
          leg.legId = TRANS_CONNECT_LEG_ID_BASE + leg.legId;

          legs.procedureLegs.append(leg);
        }
      }

      // ====================================================================================
      // Insert between transition and procedure and add new one to transition
      if(legs.mapType & proc::PROCEDURE_STAR_ALL)
      {
        MapProcedureLeg& lastTransLeg = legs.transitionLegs.last();
        MapProcedureLeg& firstApprLeg = legs.procedureLegs.first();

        if((lastTransLeg.fixIdent != firstApprLeg.fixIdent || lastTransLeg.fixRegion != firstApprLeg.fixRegion) &&
           firstApprLeg.isInitialFix() &&
           contains(lastTransLeg.type, {proc::COURSE_TO_FIX, proc::CUSTOM_APP_RUNWAY, proc::CUSTOM_DEP_END,
                                        proc::DIRECT_TO_FIX, proc::TRACK_TO_FIX}))
        {
          // Correct previous and last position
          lastTransLeg.line.setPos2(lastTransLeg.fixPos);
          firstApprLeg.line.setPos1(firstApprLeg.fixPos);

          // Insert a new leg - create a copy of the successor
          MapProcedureLeg leg = firstApprLeg;
          leg.type = proc::DIRECT_TO_FIX;
          leg.mapType = proc::PROCEDURE_STAR_TRANSITION;
          leg.line = Line(lastTransLeg.line.getPos2(), firstApprLeg.line.getPos1());
          leg.turnDirection.clear();
          leg.displayText.clear();
          leg.remarks.clear();

          leg.transitionId = legs.transitionLegs.constLast().transitionId;
          leg.legId = TRANS_CONNECT_LEG_ID_BASE + leg.legId;

          legs.transitionLegs.append(leg);
        }
      } // if(legs.mapType & proc::PROCEDURE_STAR_ALL)
    } // if(!legs.transitionLegs.isEmpty() && !legs.approachLegs.isEmpty())

    // ====================================================================================
    // Add legs that connect airport center or runway to departure runway
    if(legs.mapType & proc::PROCEDURE_SID_ALL)
    {
      // Get right departure runway point
      map::MapRunway runwaySim;
      map::MapRunwayEnd runwayEndSim;
      fetchRunwaysSim(runwaySim, runwayEndSim, airport, legs.runwayEnd);
      Pos runwayPos = runwaySim.getDeparturePosition(runwayEndSim.secondary);

      // legs.runwayEnd might be invalid when loading SID procedures having ALL or BXX runway designators
      // Use airport - the runway position will be added later
      if(!runwayPos.isValid())
        runwayPos = airport.position;

      if(runwayPos.isValid())
      {
        proc::MapProcedureLegList& legList = legs.procedureLegs.isEmpty() ? legs.transitionLegs : legs.procedureLegs;

        if(!legList.isEmpty())
        {
          // Runway to initial fix - create artificial vector leg ==================
          if(legList.constFirst().isInitialFix() && legList.constFirst().fixType != QStringLiteral("R"))
          {
            // Convert IF back into a point
            legList.first().line.setPos1(legList.constFirst().line.getPos2());

            // Connect runway and initial fix
            proc::MapProcedureLeg startLeg = createStartLeg(legs.constFirst(), legs, {});
            startLeg.type = proc::VECTORS;
            startLeg.line = Line(runwayPos, legs.constFirst().line.getPos1());
            startLeg.mapType = legs.procedureLegs.isEmpty() ? proc::PROCEDURE_SID_TRANSITION : proc::PROCEDURE_SID;
            legList.prepend(startLeg);
          }

          // Add runway fix to departure
          proc::MapProcedureLeg runwayLeg = createRunwayLeg(legList.constFirst(), legs);
          runwayLeg.type = proc::DIRECT_TO_RUNWAY;
          runwayLeg.altRestriction.alt1 = airport.position.getAltitude(); // At 50ft above threshold
          runwayLeg.line = Line(runwayPos);
          runwayLeg.mapType = legs.procedureLegs.isEmpty() ? proc::PROCEDURE_SID_TRANSITION : proc::PROCEDURE_SID;
          runwayLeg.distance = 0.f;
          runwayLeg.course = map::INVALID_COURSE_VALUE;

          legList.prepend(runwayLeg);
        }
      }
    } // if(legs.mapType & proc::PROCEDURE_SID_ALL)
    else
    {
      // ====================================================================================
      // Add an artificial initial fix if first leg is no intital fix to keep all consistent ========================
      // if(!proc::procedureLegFixAtStart(legs.constFirst().type) && !legs.constFirst().line.isPoint())
      if(!legs.constFirst().isInitialFix() && !legs.constFirst().line.isPoint())
      {
        proc::MapProcedureLeg startLeg = createStartLeg(legs.constFirst(), legs, {tr("Start")});
        startLeg.type = proc::START_OF_PROCEDURE;
        startLeg.line = Line(legs.constFirst().line.getPos1());

        if(legs.mapType & proc::PROCEDURE_STAR_TRANSITION)
        {
          startLeg.mapType = proc::PROCEDURE_STAR_TRANSITION;
          legs.transitionLegs.prepend(startLeg);
        }
        else if(legs.mapType & proc::PROCEDURE_STAR)
        {
          startLeg.mapType = proc::PROCEDURE_STAR;
          legs.procedureLegs.prepend(startLeg);
        }
        else if(legs.mapType & proc::PROCEDURE_TRANSITION)
        {
          startLeg.mapType = proc::PROCEDURE_TRANSITION;
          legs.transitionLegs.prepend(startLeg);
        }
        else if(legs.mapType & proc::PROCEDURE_APPROACH)
        {
          startLeg.mapType = proc::PROCEDURE_APPROACH;
          legs.procedureLegs.prepend(startLeg);
        }
      }
    } // if(legs.mapType & proc::PROCEDURE_SID_ALL) else

    // ====================================================================================
    // Add circle to land or straight in leg
    if(legs.mapType & proc::PROCEDURE_APPROACH_ALL_MISSED)
    {
      for(int i = 0; i < legs.size() - 1; i++)
      {
        // Look for the transition from approach to missed ====================================
        proc::MapProcedureLeg& leg = legs[i];
        if(leg.isApproach() && legs.at(i + 1).isMissed())
        {
          if(leg.fixType != QStringLiteral("R")) // Not a runway?
          {
            // Airport but no runway if name is empty - set to CTL approach
            legs.circleToLand = legs.runwayEnd.name.isEmpty();

            // Not a runway fix and runway reference is valid - add own runway fix
            // This is a circle to land approach
            proc::MapProcedureLeg runwayLeg = createRunwayLeg(leg, legs);
            runwayLeg.type = legs.circleToLand ? proc::CIRCLE_TO_LAND : proc::STRAIGHT_IN;

            // At 50ft above threshold
            // TODO this does not consider displaced thresholds
            runwayLeg.altRestriction.alt1 = airport.position.getAltitude() + 50.f;

            runwayLeg.line = Line(leg.line.getPos2(), legs.runwayEnd.position);
            runwayLeg.mapType = proc::PROCEDURE_APPROACH;

            int insertPosition = i + 1 - legs.transitionLegs.size();

            if(atools::inRange(legs.procedureLegs, insertPosition - 1))
            {
              // Fix threshold altitude since it might be above the last altitude restriction
              const proc::MapAltRestriction& lastAltRestr = legs.procedureLegs.at(insertPosition - 1).altRestriction;
              if(lastAltRestr.descriptor == proc::MapAltRestriction::AT)
              {
                if(verbose)
                  qWarning() << Q_FUNC_INFO << "Leg altitude below airport altitude" << airport.ident << runwayLeg.fixIdent
                             << "rwleg.altRestriction.alt1" << runwayLeg.altRestriction.alt1 << "lastAltRestr.alt1" << lastAltRestr.alt1;

                runwayLeg.altRestriction.alt1 = std::min(runwayLeg.altRestriction.alt1, lastAltRestr.alt1);
              }
            }

            atools::insertInto(legs.procedureLegs, insertPosition, runwayLeg);

            // Coordinates for missed after CTL legs are already correct since this new leg is missing when the
            // coordinates are calculated
            // proc::MapProcedureLeg& mapLeg = legs[insertPosition + 1];
            // mapLeg.line.setPos1(rwleg.line.getPos1());
          }
          break;
        }
      }
    }

    // ====================================================================================
    // Add vector legs between manual and next one that do not overlap

    // Process in flying order
    for(int i = legs.size() - 2; i >= 0; i--)
    {
      // Look for the transition from approach to missed
      proc::MapProcedureLeg& prevLeg = legs[i];
      proc::MapProcedureLeg& nextLeg = legs[i + 1];

      if(nextLeg.isInitialFix() &&
         (prevLeg.type == proc::COURSE_TO_ALTITUDE ||
          prevLeg.type == proc::FIX_TO_ALTITUDE ||
          prevLeg.type == proc::HEADING_TO_ALTITUDE_TERMINATION ||
          prevLeg.type == proc::FROM_FIX_TO_MANUAL_TERMINATION ||
          prevLeg.type == proc::HEADING_TO_MANUAL_TERMINATION))
      {
        qDebug() << Q_FUNC_INFO << prevLeg;
        proc::MapProcedureLeg vectorLeg;
        vectorLeg.airportId = legs.ref.airportId;
        vectorLeg.procedureId = legs.ref.procedureId;
        vectorLeg.transitionId = legs.ref.transitionId;

        // Belongs to the same part of the procedure as the next leg
        vectorLeg.mapType = nextLeg.mapType;
        vectorLeg.type = proc::VECTORS;

        // Use a generated id base on the previous leg id
        vectorLeg.legId = VECTOR_LEG_ID_BASE + nextLeg.legId;

        vectorLeg.altRestriction.descriptor = proc::MapAltRestriction::NO_ALT_RESTR;
        // geometry is populated later

        vectorLeg.fixPos = nextLeg.fixPos;
        vectorLeg.line = Line(prevLeg.line.getPos2(), nextLeg.line.getPos2());
        nextLeg.line.setPos1(nextLeg.line.getPos2());
        vectorLeg.time = 0.f;
        vectorLeg.theta = map::INVALID_COURSE_VALUE;
        vectorLeg.rho = map::INVALID_DISTANCE_VALUE;
        vectorLeg.magvar = nextLeg.magvar;
        vectorLeg.missed = nextLeg.missed;
        vectorLeg.flyover = vectorLeg.trueCourse = vectorLeg.intercept = vectorLeg.disabled = vectorLeg.malteseCross = false;

        // Index above covers both lists - transition is first except for departures
        if(nextLeg.isAnyTransition())
          atools::insertInto(legs.transitionLegs, legs.mapType & proc::PROCEDURE_SID_ALL ? i + 1 - legs.procedureLegs.size() : i + 1, vectorLeg);
        else
          atools::insertInto(legs.procedureLegs, legs.mapType & proc::PROCEDURE_SID_ALL ? i + 1 : i + 1 - legs.transitionLegs.size(), vectorLeg);
      } // if(nextLeg.type == proc::INITIAL_FIX && ...
    } // for(int i = legs.size() - 2; i >= 0; i--)
  } // if(!legs.isEmpty() && addArtificialLegs)
}

void ProcedureQuery::postProcessLegsForRoute(proc::MapProcedureLegs& starLegs, const proc::MapProcedureLegs& procedureLegs,
                                             const map::MapAirport& airport)
{
  bool changed = false;

  // From procedure start to end
  for(int i = 0; i < starLegs.size(); i++)
  {
    proc::MapProcedureLeg& curLeg = starLegs[i];
    const proc::MapProcedureLeg *nextLeg = i < starLegs.size() - 1 ? &starLegs.at(i + 1) : nullptr;

    if(nextLeg == nullptr && !procedureLegs.isEmpty())
      // Attach manual leg to arrival - otherwise to airport
      nextLeg = &procedureLegs.constFirst();

    if(contains(curLeg.type, {proc::FROM_FIX_TO_MANUAL_TERMINATION, proc::HEADING_TO_MANUAL_TERMINATION}))
    {
      qDebug() << Q_FUNC_INFO << "Correcting manual termination";
      if(nextLeg != nullptr)
        // Adjust geometry and attach it to the next approach leg
        curLeg.line = Line(curLeg.line.getPos1(), nextLeg->line.getPos1());
      else
      {
        // if(starLegs.runwayEnd.isValid())
        // curLeg.line = Line(curLeg.line.getPos1(), starLegs.runwayEnd.position);
        if(airport.isValid())
          // Attach end to airport
          curLeg.line = Line(curLeg.line.getPos1(), airport.position);
        else
          // Use fix position as last resort
          curLeg.line = Line(curLeg.line.getPos1(), curLeg.fixPos);
      }
      // geometry is updated in processLegsDistanceAndCourse
      // curLeg.geometry.clear();
      // curLeg.geometry << curLeg.line.getPos1() << curLeg.line.getPos2();

      // Clear ident to avoid display
      curLeg.fixIdent.clear();
      curLeg.fixAirportIdent.clear();
      curLeg.fixRegion.clear();
      curLeg.fixType.clear();

      changed = true;

      qDebug() << Q_FUNC_INFO << "Corrected manual termination" << curLeg.line << curLeg.geometry;
    }
  }

  if(changed)
  {
    // Update distances and bounding rectangle
    processLegsDistanceAndCourse(starLegs);
    updateBounding(starLegs);
  }
}

bool ProcedureQuery::doesRunwayMatchSidOrStar(const proc::MapProcedureLegs& procedure, const QString& runway)
{
  return doesSidStarRunwayMatch(runway, procedure.arincName, {runway}) ||
         atools::fs::util::runwayEqual(runway, procedure.arincName, true /* fuzzy */);
}

void ProcedureQuery::processLegErrors(proc::MapProcedureLegs& legs) const
{
  legs.hasError = legs.hasHardError = false;

  for(int i = 1; i < legs.size(); i++)
  {
    legs.hasError |= legs.at(i).hasErrorRef();
    legs.hasHardError |= legs.at(i).hasHardErrorRef();
  }
}

void ProcedureQuery::processLegsFixRestrictions(proc::MapProcedureLegs& legs, const map::MapAirport& airport) const
{
  const map::MapAirport airportSim = queries->getMapQuery()->getAirportSim(airport);
  float airportAlt = airportSim.isValid() ? airportSim.position.getAltitude() : airport.position.getAltitude();

  for(int i = 1; i < legs.size(); i++)
  {
    proc::MapProcedureLeg& leg = legs[i];

    // FEP has altitude above TDZ - ignore this here
    if(leg.isFinalEndpointFix())
      leg.altRestriction.descriptor = proc::MapAltRestriction::NO_ALT_RESTR;

    // Test if MAP is below airport altitude
    if(leg.isMissedApproachPoint() && leg.altRestriction.alt1 < airportAlt)
    {
      if(verbose)
        qWarning() << Q_FUNC_INFO << "MAP altitude below airport altitude" << airport.ident << leg.fixIdent
                   << " leg.altRestriction.alt1" << leg.altRestriction.alt1 << "airportAlt" << airportAlt;
      leg.altRestriction.alt1 = std::ceil(airportAlt);
    }
  }

  for(int i = 1; i < legs.size(); i++)
  {
    proc::MapProcedureLeg& leg = legs[i];
    proc::MapProcedureLeg& prevLeg = legs[i - 1];

    if(prevLeg.isTransition() && leg.isApproach() && leg.isInitialFix() && leg.fixIdent == prevLeg.fixIdent)
    {
      // Found the connection between transition and approach
      if(leg.altRestriction.isValid() && prevLeg.altRestriction.isValid() &&
         atools::almostEqual(leg.altRestriction.alt1, prevLeg.altRestriction.alt1))
        // Use restriction of the initial fix - erase restriction of the transition leg
        prevLeg.altRestriction.descriptor = proc::MapAltRestriction::NO_ALT_RESTR;

      if(leg.speedRestriction.isValid() && prevLeg.speedRestriction.isValid() &&
         atools::almostEqual(leg.speedRestriction.speed, prevLeg.speedRestriction.speed))
        // Use speed of the initial fix - erase restriction of the transition leg
        prevLeg.speedRestriction.descriptor = proc::MapSpeedRestriction::NO_SPD_RESTR;
    }

    if(prevLeg.isApproach() && leg.isMissed() && prevLeg.altRestriction.isValid() && prevLeg.altRestriction.alt1 < airportAlt)
    {
      // Last leg before missed approach - usually runway
      // Correct restriction to used simulator airport where it is wrongly below airport altitude for some
      if(verbose)
        qWarning() << Q_FUNC_INFO << "Final leg altitude below airport altitude" << airport.ident << prevLeg.fixIdent
                   << " prevLeg.altRestriction.alt1" << prevLeg.altRestriction.alt1 << "airportAlt" << airportAlt;
      prevLeg.altRestriction.alt1 = std::ceil(airportAlt);
    }
  }
}

void ProcedureQuery::processLegsFafAndFacf(proc::MapProcedureLegs& legs) const
{
  if(legs.mapType & proc::PROCEDURE_APPROACH_ALL_MISSED)
  {
    int fafIndex = map::INVALID_INDEX_VALUE, facfIndex = map::INVALID_INDEX_VALUE;

    for(int i = 0; i < legs.size(); i++)
    {
      const proc::MapProcedureLeg& leg = legs.at(i);
      if(leg.isFinalApproachCourseFix() && leg.altRestriction.descriptor != proc::MapAltRestriction::ILS_AT &&
         leg.altRestriction.descriptor != proc::MapAltRestriction::ILS_AT_OR_ABOVE)
        facfIndex = i;
      if(leg.isFinalApproachFix() && leg.altRestriction.descriptor != proc::MapAltRestriction::ILS_AT &&
         leg.altRestriction.descriptor != proc::MapAltRestriction::ILS_AT_OR_ABOVE)
        fafIndex = i;
    }

    if(fafIndex < map::INVALID_INDEX_VALUE && facfIndex < map::INVALID_INDEX_VALUE)
      legs[fafIndex].malteseCross = true;
    else if(facfIndex < map::INVALID_INDEX_VALUE)
      legs[facfIndex].malteseCross = true;
    else if(fafIndex < map::INVALID_INDEX_VALUE)
      legs[fafIndex].malteseCross = true;
  }
}

void ProcedureQuery::fetchRunwaysSim(map::MapRunway& runwaySim, map::MapRunwayEnd& runwayEndSim, const map::MapAirport& airport,
                                     const map::MapRunwayEnd& runwayEnd) const
{
  // Try runway positions from simulator first using non-fuzzy search ==============================
  map::MapAirport airportSim = queries->getMapQuery()->getAirportSim(airport);
  runwayEndSim = queries->getAirportQuerySim()->getRunwayEndByName(airportSim.id, runwayEnd.name);
  runwaySim = queries->getAirportQuerySim()->getRunwayByEndId(runwayEndSim.id);

  // Fall back to navdata or whatever the airport is or if runway is too far away (1 NM) ========================================
  if(!runwaySim.isValid() || !runwayEndSim.isValid() || runwayEndSim.position.distanceMeterTo(runwayEnd.position) > ageo::nmToMeter(1.f))
  {
    runwaySim = queries->getAirportQuery(airport.navdata)->getRunwayByEndId(runwayEnd.id);
    runwayEndSim = runwayEnd;
  }
}

QString ProcedureQuery::bestAirportIdent(const map::MapAirport& airport)
{
  if(airport.xplane)
  {
    // ICAO is mostly identical to ident except for small fields
    if(!airport.icao.isEmpty())
      return airport.icao;

    if(!airport.faa.isEmpty())
      return airport.faa;

    if(!airport.local.isEmpty())
      return airport.local;
  }

  // Otherwise internal id
  return airport.ident;
}

void ProcedureQuery::processApproachRunway(proc::MapProcedureLegs& legs, const map::MapAirport& airport) const
{
  // Custom approaches are built in createCustomApproach() and are  not processed here
  if(legs.mapType & proc::PROCEDURE_APPROACH)
  {
    // Look for runway
    proc::MapProcedureLegList& legList = legs.procedureLegs;
    for(int i = 0; i < legList.size(); i++)
    {
      proc::MapProcedureLeg& leg = legList[i];
      proc::MapProcedureLeg *nextLeg = i < legList.size() - 1 ? &legList[i + 1] : nullptr;

      // Last runway point if this has a runway and is the last leg or the next is missed (end of approach)
      // Runway name is empty in case of circle-to-land or straight-in
      if(leg.navaids.hasRunwayEnds() && !leg.navaids.runwayEnds.constFirst().name.isEmpty() && (nextLeg == nullptr || nextLeg->isMissed()))
      {
        // Get corrected position and adjust line - geometry is corrected later
        fetchRunwaysSim(legs.runwaySim, legs.runwayEndSim, airport, leg.navaids.runwayEnds.constFirst());

        leg.fixPos = legs.getApproachPosition();
        leg.line.setPos2(leg.fixPos);
        leg.runwaySim = true;

        // Correct next missed approach leg
        if(nextLeg != nullptr && nextLeg->isMissed())
          nextLeg->line.setPos1(leg.fixPos);

#ifdef DEBUG_INFORMATION
        qDebug() << Q_FUNC_INFO << "Corrected runway position for offset" << leg;
#endif
        break;
      }
    }
  }
}

void ProcedureQuery::processDepartureRunway(proc::MapProcedureLegs& legs, const map::MapAirport& airport) const
{
  // Custom departure don't need alignment to runway and are built in createCustomDeparture() and are  not processed here
  if(legs.mapType & proc::PROCEDURE_SID_ALL && !legs.isEmpty())
  {
    // First leg is always "proceed to runway" containing the runway
    // Runway name is empty in case of circle-to-land or straight-in or SID for multiple runways (ALL, BXX, etc.)
    MapProcedureLeg& firstLeg = legs[0];
    if(firstLeg.navaids.hasRunwayEnds() && !firstLeg.navaids.runwayEnds.constFirst().name.isEmpty() && legs.procedureLegs.size() > 1)
    {
      proc::MapProcedureLeg& leg = legs.procedureLegs[1];

      // Get corrected position and adjust line - geometry is corrected later
      fetchRunwaysSim(legs.runwaySim, legs.runwayEndSim, airport, firstLeg.navaids.runwayEnds.constFirst());
      leg.runwaySim = true;

      leg.fixPos = legs.getDeparturePosition();
      leg.line.setPos1(leg.fixPos);

      if(firstLeg.type == proc::DIRECT_TO_RUNWAY)
      {
        // All positions point to the runway
        firstLeg.line.setPos1(leg.fixPos);
        firstLeg.line.setPos2(leg.fixPos);
        firstLeg.fixPos = leg.fixPos;
      }

#ifdef DEBUG_INFORMATION
      qDebug() << Q_FUNC_INFO << "Corrected runway position for departure" << legs.procedureLegs.at(1);
#endif
    }
  }
}

void ProcedureQuery::calcLegDistanceAndCourse(proc::MapProcedureLeg& leg) const
{
  int size = leg.geometry.size();
  if(size > 1)
    leg.calculatedTrueCourse = normalizeCourse(leg.geometry.at(size - 2).angleDegTo(leg.geometry.at(size - 1)));

  leg.calculatedDistance = meterToNm(leg.geometry.lengthMeter());
}

void ProcedureQuery::processLegsDistanceAndCourse(proc::MapProcedureLegs& legs) const
{
  legs.transitionDistance = 0.f;
  legs.procedureDistance = 0.f;
  legs.missedDistance = 0.f;

  for(int i = 0; i < legs.size(); i++)
  {
    proc::MapProcedureLeg& leg = legs[i];
    proc::ProcedureLegType type = leg.type;
    const proc::MapProcedureLeg *prevLeg = i > 0 ? &legs[i - 1] : nullptr;
    bool departureLeg = leg.runwaySim && legs.getDeparturePositionOther().isValid();

    leg.geometry.clear();

    if(!leg.line.isValid() && verbose)
      qWarning() << "leg line for leg is invalid" << leg;
    // ================================================================================================
    else if(leg.isInitialFix())
    {
      leg.calculatedDistance = 0.f;
      leg.calculatedTrueCourse = map::INVALID_COURSE_VALUE;
      leg.geometry << leg.line.getPos1() << leg.line.getPos2();
    }
    else if(type == proc::START_OF_PROCEDURE)
    {
      if(leg.mapType & proc::PROCEDURE_SID_ALL)
      {
        // START_OF_PROCEDURE is an actual leg for departure where it connects runway and initial fix
        leg.calculatedDistance = meterToNm(leg.line.lengthMeter());
        leg.calculatedTrueCourse = normalizeCourse(leg.line.angleDeg());
      }
      else
      {
        leg.calculatedDistance = 0.f;
        leg.calculatedTrueCourse = map::INVALID_COURSE_VALUE;
      }
      leg.geometry << leg.line.getPos1() << leg.line.getPos2();
    }
    // ================================================================================================
    else if(contains(type, {proc::ARC_TO_FIX, proc::CONSTANT_RADIUS_ARC}))
    {
      if(leg.recFixPos.isValid())
      {
        Line line;
        if(leg.correctedArc && type == proc::ARC_TO_FIX && prevLeg != nullptr)
          // Arc entry with stub
          line = Line(leg.interceptPos, leg.line.getPos2());
        else
          line = leg.line;

        adaptMissedToMissedApproachPoint(legs, &line, i);

        // Build geometry
        ageo::calcArcLength(line, leg.recFixPos, leg.turnDirection == QStringLiteral("L"), &leg.calculatedDistance, &leg.geometry);

        leg.calculatedDistance = meterToNm(leg.calculatedDistance);
        leg.calculatedTrueCourse = map::INVALID_COURSE_VALUE;

        if(leg.correctedArc && type == proc::ARC_TO_FIX && prevLeg != nullptr)
        {
          // Corrected first position of DME arc - adjust geometry and distance for entry segment
          leg.geometry.prepend(prevLeg->line.getPos2());
          leg.calculatedDistance += meterToNm(prevLeg->line.getPos2().distanceMeterTo(leg.interceptPos));
        }
      }
      else
      {
        leg.calculatedDistance = meterToNm(leg.line.lengthMeter());
        leg.calculatedTrueCourse = normalizeCourse(leg.line.angleDeg());
        leg.geometry << leg.line.getPos1() << leg.line.getPos2();

        if(verbose)
          qWarning() << "ARC_TO_FIX or CONSTANT_RADIUS_ARC has invalid recommended fix" << leg;
      }
    }
    // ================================================================================================
    else if(type == proc::COURSE_TO_FIX || type == proc::CUSTOM_APP_RUNWAY || type == proc::CUSTOM_DEP_END)
    {
      const proc::MapProcedureLeg *prevLeg2 = i > 1 ? &legs[i - 2] : nullptr;
      if(prevLeg2 != nullptr && prevLeg != nullptr && prevLeg->disabled)
        // Previous IF leg is disabled because of intercept. Use leg before.
        // Adapt geometry accordingly to use intercept position as starting point
        leg.geometry << prevLeg2->line.getPos2() << leg.line.getPos2();
      else
      {
        if(leg.interceptPos.isValid())
          // Calculate all values based on intercept position
          leg.geometry << leg.line.getPos1() << leg.interceptPos << leg.line.getPos2();
        else if(prevLeg != nullptr)
          leg.geometry << prevLeg->line.getPos2() << leg.line.getPos1() << leg.line.getPos2();
      }

      adaptMissedToMissedApproachPoint(legs, nullptr, i);

      if(departureLeg)
      {
        // Remove duplicates to get correct insert position
        leg.geometry.removeDuplicates();
        leg.geometry.insert(1, legs.getDeparturePositionOther());
      }

      // Calculate distance based on geometry and course based on last segment in geometry
      calcLegDistanceAndCourse(leg);
    }
    // ================================================================================================
    else if(type == proc::PROCEDURE_TURN)
    {
      // Distance is towards turn point
      leg.calculatedDistance = meterToNm(leg.line.lengthMeter());

      // Course from fix to turn point
      leg.calculatedTrueCourse = normalizeCourse(leg.course + (leg.turnDirection == QStringLiteral("L") ? -45.f : 45.f) + leg.magvar);

      leg.geometry << leg.line.getPos1() << leg.line.getPos2();
    }
    // ================================================================================================
    else if(contains(type, {proc::COURSE_TO_ALTITUDE, proc::FIX_TO_ALTITUDE,
                            proc::HEADING_TO_ALTITUDE_TERMINATION,
                            proc::FROM_FIX_TO_MANUAL_TERMINATION, proc::HEADING_TO_MANUAL_TERMINATION}))
    {
      adaptMissedToMissedApproachPoint(legs, nullptr, i);

      leg.geometry << leg.line.getPos1() << leg.line.getPos2();

      if(departureLeg)
        leg.geometry.insert(1, legs.getDeparturePositionOther());

      // Calculate distance based on geometry and course based on last segment in geometry
      calcLegDistanceAndCourse(leg);
    }
    // ================================================================================================
    else if(type == proc::TRACK_FROM_FIX_FROM_DISTANCE)
    {
      adaptMissedToMissedApproachPoint(legs, nullptr, i);

      leg.calculatedTrueCourse = normalizeCourse(leg.line.angleDeg());
      leg.geometry << leg.line.getPos1() << leg.line.getPos2();
      if(departureLeg)
      {
        leg.geometry.insert(1, legs.getDeparturePositionOther());

        // Calculate distance based on geometry and course based on last segment in geometry
        calcLegDistanceAndCourse(leg);
      }

      // Leave distance given by procedure leg
      leg.calculatedDistance = leg.distance;
    }
    // ================================================================================================
    else if(contains(type, {proc::HOLD_TO_MANUAL_TERMINATION, proc::HOLD_TO_FIX, proc::HOLD_TO_ALTITUDE}))
    {
      leg.calculatedDistance = meterToNm(leg.line.lengthMeter());
      leg.calculatedTrueCourse = leg.legTrueCourse();
      leg.geometry << leg.line.getPos1() << leg.line.getPos2();

      float segmentLength;
      if(leg.time > 0.f)
        // 3.5 nm per minute
        segmentLength = leg.time * 3.5f;
      else if(leg.distance > 0.f)
        segmentLength = leg.distance;
      else
        segmentLength = 3.5f;

      leg.holdLine.setPos2(leg.line.getPos1());
      leg.holdLine.setPos1(leg.line.getPos1().endpoint(nmToMeter(segmentLength), opposedCourseDeg(leg.calculatedTrueCourse)));
    }
    // ================================================================================================
    else if(contains(type, {proc::TRACK_FROM_FIX_TO_DME_DISTANCE, proc::COURSE_TO_DME_DISTANCE,
                            proc::HEADING_TO_DME_DISTANCE_TERMINATION,
                            proc::COURSE_TO_RADIAL_TERMINATION, proc::HEADING_TO_RADIAL_TERMINATION,
                            proc::DIRECT_TO_FIX, proc::TRACK_TO_FIX, proc::VECTORS,
                            proc::COURSE_TO_INTERCEPT, proc::HEADING_TO_INTERCEPT,
                            proc::DIRECT_TO_RUNWAY, proc::CUSTOM_DEP_RUNWAY, proc::CIRCLE_TO_LAND, proc::STRAIGHT_IN}))
    {
      adaptMissedToMissedApproachPoint(legs, nullptr, i);

      leg.geometry << leg.line.getPos1() << leg.line.getPos2();
      if(departureLeg)
        leg.geometry.insert(1, legs.getDeparturePositionOther());

      // Calculate distance based on geometry and course based on last segment in geometry
      calcLegDistanceAndCourse(leg);
    }

    if(prevLeg != nullptr && !leg.intercept && leg.isInitialFix())
    {
      if(leg.disabled)
        // Leg is a disabled IF after a intercept - no distance
        leg.calculatedDistance = 0.f;
      else
      {
        // Add distance from any existing gaps, bows or turns except for intercept legs
        // Use first position (MAP) of last leg for circle-to-land approaches
        Pos lastPos = (prevLeg->isCircleToLand() || prevLeg->isStraightIn()) &&
                      leg.isMissed() ? prevLeg->line.getPos1() : prevLeg->line.getPos2();
        leg.calculatedDistance += meterToNm(lastPos.distanceMeterTo(leg.line.getPos1()));
      }
    }

    if(leg.calculatedDistance >= map::INVALID_DISTANCE_VALUE / 2)
      leg.calculatedDistance = 0.f;
    if(leg.calculatedTrueCourse >= map::INVALID_COURSE_VALUE / 2)
      leg.calculatedTrueCourse = map::INVALID_COURSE_VALUE;

    if(leg.isAnyTransition())
      legs.transitionDistance += leg.calculatedDistance;

    if(leg.isApproach() || leg.isStar() || leg.isSid())
      legs.procedureDistance += leg.calculatedDistance;

    if(leg.isMissed())
      legs.missedDistance += leg.calculatedDistance;

    leg.geometry.removeDuplicates();
  }
}

void ProcedureQuery::adaptMissedToMissedApproachPoint(proc::MapProcedureLegs& legs, atools::geo::Line *line, int i) const
{
  proc::MapProcedureLeg& leg = legs[i];
  const proc::MapProcedureLeg *prevLeg = i > 0 ? &legs[i - 1] : nullptr;

  // If this is the transition from approach to missed and the last leg is from MAP to runway
  if(prevLeg != nullptr && !prevLeg->isMissed() && prevLeg->isStraightIn() && leg.isMissed())
  {
    // Find the missed approach point by going back
    for(int idx = i; idx >= 0; --idx)
    {
      if(legs.at(idx).isMissedApproachPoint())
      {
        // Set the start of the missed approach to the MAP
        leg.line.setPos1(legs.at(idx).line.getPos2());

        if(line != nullptr)
          *line = leg.line;
      }
    }
  }
}

void ProcedureQuery::processLegs(proc::MapProcedureLegs& legs) const
{
  // Intercept 30 for localizers and 30-45 for others

  // Leg will be drawn from lastPos to curPos
  Pos lastPos;

  // Iterate from start of procedure to end. E.g. from IF to airport for approaches and STAR and
  // From airport to last fix for SID
  for(int i = 0; i < legs.size(); ++i)
  {
    if(legs.mapType & proc::PROCEDURE_SID_ALL && i == 0)
      lastPos = legs.runwayEnd.position;

    Pos curPos;
    proc::MapProcedureLeg& leg = legs[i];
    proc::ProcedureLegType type = leg.type;
    const proc::MapProcedureLeg *prevLeg = i > 0 ? &legs.at(i - 1) : nullptr;

    // ===========================================================
    if(type == proc::ARC_TO_FIX)
    {
      curPos = leg.fixPos;
      if(leg.rho < map::INVALID_DISTANCE_VALUE && leg.theta < map::INVALID_COURSE_VALUE)
      {
        // Check if first leg position matches distance to navaid - modify entry point to match distance if not
        if(lastPos.isValid() && atools::almostNotEqual(leg.rho, meterToNm(lastPos.distanceMeterTo(leg.recFixPos)), 0.5f))
        {
          // Get point at correct distance to navaid between fix and recommended fix
          leg.interceptPos = leg.recFixPos.endpoint(nmToMeter(leg.rho), leg.recFixPos.angleDegTo(lastPos));
          leg.correctedArc = true;
        }

        leg.displayText << (leg.recFixIdent % tr("/") % Unit::distNm(leg.rho, true, 20, true) % tr("/") % proc::radialText(leg.theta));

        if(leg.rho > 0.f)
          leg.remarks << tr("DME %1").arg(Unit::distNm(leg.rho, true, 20, true));
      }
      else if(verbose)
        qWarning() << Q_FUNC_INFO << "leg line type" << leg.type << "fix" << leg.fixIdent << "invalid rho or theta"
                   << "procedureId" << leg.procedureId << "transitionId" << leg.transitionId << "legId" << leg.legId;

    }
    // ===========================================================
    else if(type == proc::COURSE_TO_FIX || type == proc::CUSTOM_APP_RUNWAY || type == proc::CUSTOM_DEP_END)
    {
      // Calculate the leading extended position to the fix - this is the from position
      Pos extended = leg.fixPos.endpoint(nmToMeter(leg.distance > 0 ? leg.distance : 1.f /* Fix for missing dist */),
                                         opposedCourseDeg(leg.legTrueCourse()));

      ageo::LineDistance result;
      lastPos.distanceMeterToLine(extended, leg.fixPos, result);

      // Check if lines overlap or are close to each other.
      // Connect if close to each other - if not calculate an intercept position
      if(std::abs(result.distance) > nmToMeter(1.f))
      {
        // Extended position leading towards the fix which is far away from last fix - calculate an intercept position
        float legCourse = leg.legTrueCourse();

        // Calculate course difference between last leg and this one
        float lastLegCourse = map::INVALID_COURSE_VALUE;

        if(prevLeg != nullptr)
        {
          if(prevLeg->isInitialFix())
          {
            // Initial fix has no valid course - assume course to center of next leg line
            Pos center = extended.interpolate(leg.fixPos, 0.5f);
            lastLegCourse = prevLeg->fixPos.angleDegTo(center);
          }
          else if(prevLeg->isCircular())
          {
            // Calculate an geometry approximation and get the course from the last line in the geometry
            LineString lastGeometry;
            ageo::calcArcLength(prevLeg->line, prevLeg->recFixPos, prevLeg->turnDirection == QStringLiteral("L"),
                                nullptr, &lastGeometry);
            if(lastGeometry.size() >= 2)
              lastLegCourse =
                lastGeometry.at(lastGeometry.size() - 2).angleDegTo(lastGeometry.at(lastGeometry.size() - 1));
          }

          if(!(lastLegCourse < map::INVALID_COURSE_VALUE))
            // No circular or too small geometry - use default line
            lastLegCourse = prevLeg->line.angleDeg();
        }
        float courseDiff = map::INVALID_COURSE_VALUE;
        if(lastLegCourse < map::INVALID_COURSE_VALUE / 2)
          courseDiff = ageo::angleAbsDiff(legCourse, lastLegCourse);

        Pos intersect;

#ifndef DEBUG_DRAW_ALWAYS_BOW
        // Check if this is a reversal maneuver which should be connected with a bow instead of an intercept
        // Always intercept if course could not be calculated (e.g. first procedure leg)
        // Everything bigger than 150 degree is considered a reversal - draw bow instead of intercept
        if(courseDiff < 150. || !(courseDiff < map::INVALID_COURSE_VALUE))
        {
          // Try left or right intercept
          Pos intr1 = Pos::intersectingRadials(extended, legCourse, lastPos, legCourse - 45.f);
          Pos intr2 = Pos::intersectingRadials(extended, legCourse, lastPos, legCourse + 45.f);

          // Use whatever course is shorter - calculate distance to interception candidates
          float dist1 = intr1.distanceMeterTo(lastPos);
          float dist2 = intr2.distanceMeterTo(lastPos);
          if(dist1 < dist2)
            intersect = intr1;
          else
            intersect = intr2;
        }
#endif

        if(intersect.isValid())
        {
          intersect.distanceMeterToLine(extended, leg.fixPos, result);

          if(result.status == ageo::ALONG_TRACK)
          {
            // Leg intercepted - set point for drawing
            leg.interceptPos = intersect;
          }
          else if(result.status == ageo::AFTER_END)
          {
            // Fly to fix - end of leg

            if(contains(leg.turnDirection, {QStringLiteral("L"), QStringLiteral("R")}))
            {
              float extDist = extended.distanceMeterTo(lastPos);
              if(extDist > nmToMeter(1.f))
                // Draw large bow to extended position or allow intercept of leg
                lastPos = extended;
            }
            // else turn
          }
          else if(result.status == ageo::BEFORE_START)
          {
            // Fly to start of leg
            lastPos = extended;
          }
          else if(verbose)
            qWarning() << Q_FUNC_INFO << "leg line type" << leg.type << "fix" << leg.fixIdent
                       << "invalid cross track"
                       << "approachId" << leg.procedureId
                       << "transitionId" << leg.transitionId << "legId" << leg.legId;
        } // intersect.isValid()
        else
        {
          // No intercept point in reasonable distance found
          float extDist = extended.distanceMeterTo(lastPos);
          if(extDist > nmToMeter(1.f))
            // Draw large bow to extended position or allow intercept of leg
            lastPos = extended;
        }
      } // if(std::abs(result.distance) > nmToMeter(1.f))

      if(leg.interceptPos.isValid())
        // Add intercept for display
        leg.displayText << tr("Intercept") << tr("Course to Fix");

      curPos = leg.fixPos;
    }
    // ===========================================================
    else if(leg.isInitialFix() || contains(type, {proc::DIRECT_TO_FIX, proc::START_OF_PROCEDURE, proc::TRACK_TO_FIX,
                                                  proc::CONSTANT_RADIUS_ARC, proc::VECTORS, proc::DIRECT_TO_RUNWAY, proc::CUSTOM_DEP_RUNWAY,
                                                  proc::CIRCLE_TO_LAND, proc::STRAIGHT_IN}))
    {
      curPos = leg.fixPos;
    }
    // ===========================================================
    else if(type == proc::PROCEDURE_TURN)
    {
      float course;
      if(leg.turnDirection == QStringLiteral("L"))
        // Turn right and then turn 180 deg left
        course = leg.legTrueCourse() - 45.f;
      else
        // Turn left and then turn 180 deg right
        course = leg.legTrueCourse() + 45.f;

      // Shorten leg to get roughly the turn zone from fix
      // ARINC: A speed of 210 knots, ground speed, will be used to compute distance based on time (3.5 NM per minute).
      // On Course Reversal Path Terminators, if no time or distance is specified, a minimum distance of 4.3 NM
      // will be used prior to turning inbound.
      // Note: time is not given in Navigraph nor X-Plane - ignore it here
      // leg.procedureTurnPos = leg.fixPos.endpoint(nmToMeter(std::max(leg.distance, 4.3f)), course);
      leg.procedureTurnPos = leg.fixPos.endpoint(nmToMeter(std::max(leg.distance - 2.f, 4.3f)), course);
      lastPos = leg.fixPos;

      // Make next leg (usually CA) a bit longer - distance is omitted anyway
      // Final of procedure turn towards the runway is around 2.1 NM
      curPos = leg.procedureTurnPos.endpoint(nmToMeter(1.5f), course);
    }
    // ===========================================================
    else if(contains(type, {proc::COURSE_TO_ALTITUDE, proc::FIX_TO_ALTITUDE, proc::HEADING_TO_ALTITUDE_TERMINATION}))
    {
      // Use fixed distance value
      Pos start = lastPos.isValid() ? lastPos : leg.fixPos;

      if(!start.isValid() && legs.mapType & proc::PROCEDURE_SID_ALL && legs.runwayEnd.isValid())
        start = legs.runwayEnd.position;

      // Get runway position considering offset threshold
      Pos runwayPos;
      float altDiffFt = map::INVALID_ALTITUDE_VALUE;

      // Only for first SID legs - "proceed to runway" is not added yet
      if(!leg.isMissed() && legs.mapType & proc::PROCEDURE_SID_ALL && i == 0)
      {
        // Get opposite runway end
        map::MapRunway runway = queries->getAirportQuery(legs.runwayEnd.navdata)->getRunwayByEndId(legs.runwayEnd.id);
        if(runway.isValid())
          runwayPos = legs.runwayEnd.secondary ? runway.primaryPosition : runway.secondaryPosition;

        // Calculate altitude difference
        float prevAltFt = legs.runwayEnd.isValid() ? legs.runwayEnd.position.getAltitude() : map::INVALID_ALTITUDE_VALUE;
        altDiffFt = prevAltFt < map::INVALID_ALTITUDE_VALUE ? leg.altRestriction.alt1 - prevAltFt : leg.altRestriction.alt1;
      }

      // Assumptions: 150 kts ~ 2.5 NM per min
      // Climb 1500 ft/min = 2.5 NM ~ 1500 / 2.5 = 600 ft / NM
      if(runwayPos.isValid() && altDiffFt < map::INVALID_ALTITUDE_VALUE)
        // Use calculated value based on altitude difference
        curPos = runwayPos.endpoint(nmToMeter(altDiffFt / 600.f), leg.legTrueCourse());
      else
        curPos = start.endpoint(nmToMeter(2.f), leg.legTrueCourse());

      if(!lastPos.isValid())
        lastPos = start;

      leg.displayText << tr("Altitude");
    }
    // ===========================================================
    else if(contains(type, {proc::COURSE_TO_RADIAL_TERMINATION, proc::HEADING_TO_RADIAL_TERMINATION}))
    {
      bool valid = false;
      Pos intersect;
      Line parallel;

      if(leg.theta < map::INVALID_COURSE_VALUE)
      {
        // Distance to recommended fix for radial
        float distToRecMeter = lastPos.distanceMeterTo(leg.recFixPos);

        // Create a course line from start position with the given course
        Line crsLine(lastPos, distToRecMeter * 10.f, leg.legTrueCourse());

        // Create base distance for parallel line after turn to leg course
        float parallelDist = 0.f;
        if(leg.turnDirection == QStringLiteral("L"))
          parallelDist = nmToMeter(2.f);
        else if(leg.turnDirection == QStringLiteral("R"))
          parallelDist = nmToMeter(-2.f);

        // Now create parallel lines based on the course line until a valid intersection with the radial can be found
        // Move parallel one step away from course line and lengthen parallel a bit for each iteration
        float ext = 0.f;
        for(int j = 0; j < 5; j++)
        {
          parallel = crsLine.parallel(parallelDist).extended(ext, ext);
          intersect = Pos::intersectingRadials(parallel.getPos1(), parallel.angleDeg(), leg.recFixPos, leg.theta + leg.magvar);

          // Need maximum of 200 NM and minimum of 1.5 NM distance to the navaid from the intersection point
          if(intersect.isValid() && intersect.distanceMeterTo(leg.recFixPos) < nmToMeter(200.f) &&
             intersect.distanceMeterTo(leg.recFixPos) > nmToMeter(1.5f))
          {
            valid = true;
            break;
          }
          // Move away from base
          parallelDist *= 1.2f;

          // Make half a NM longer
          ext += 0.5f;
        }
      }

      if(valid)
      {
        lastPos = parallel.getPos1();
        curPos = intersect;
        leg.displayText << (leg.recFixIdent % tr("/") % proc::radialText(leg.theta));
      }
      else
      {
        curPos = lastPos;
        if(verbose)
          qWarning() << Q_FUNC_INFO << "leg line type" << type << "fix" << leg.fixIdent << "no intersectingRadials found"
                     << "approachId" << leg.procedureId << "transitionId" << leg.transitionId << "legId" << leg.legId;
      }
    }
    // ===========================================================
    else if(type == proc::TRACK_FROM_FIX_FROM_DISTANCE)
    {
      if(!lastPos.isValid())
        lastPos = leg.fixPos;

      curPos = leg.fixPos.endpoint(nmToMeter(leg.distance), leg.legTrueCourse());

      leg.displayText << (leg.fixIdent % tr("/") % Unit::distNm(leg.distance, true, 20, true) % tr("/") %
                          QLocale().toString(leg.course, 'f', 0) % (leg.trueCourse ? tr("°T") : tr("°M")));
    }
    // ===========================================================
    else if(contains(type, {proc::TRACK_FROM_FIX_TO_DME_DISTANCE, proc::COURSE_TO_DME_DISTANCE,
                            proc::HEADING_TO_DME_DISTANCE_TERMINATION}))
    {
      Pos start, center;
      if(type == proc::TRACK_FROM_FIX_TO_DME_DISTANCE)
      {
        // Leg that has a fix as origin
        start = leg.fixPos;
        center = leg.recFixPos.isValid() ? leg.recFixPos : leg.fixPos;
      }
      else
      {
        // These legs usually have no fix - use last position
        start = lastPos.isValid() ? lastPos : (leg.fixPos.isValid() ? leg.fixPos : leg.recFixPos);

        // Recommended is DME navaid - use if available
        center = leg.recFixPos.isValid() ? leg.recFixPos : leg.fixPos;
      }

      // Distance from fix to navaid
      float distMeter = start.distanceMeterTo(center);

      // Requested DME distance
      float legDistMeter = nmToMeter(leg.distance);

      // Create a extended line to calculate the intersection with the DME distance
      Line line(start, start.endpoint(distMeter + legDistMeter * 4, leg.legTrueCourse()));

      if(!lastPos.isValid())
        lastPos = start;

      Pos intersect = line.intersectionWithCircle(center, legDistMeter, 10.f);
      if(intersect.isValid())
        curPos = intersect;
      else
      {
        curPos = center;
        if(verbose)
          qWarning() << Q_FUNC_INFO << "leg line type" << type << "fix" << leg.fixIdent << "no intersectionWithCircle found"
                     << "approachId" << leg.procedureId << "transitionId" << leg.transitionId << "legId" << leg.legId;
      }

      leg.displayText << (leg.recFixIdent % tr("/") % Unit::distNm(leg.distance, true, 20, true) % tr("/") %
                          QLocale().toString(leg.course, 'f', 0) % (leg.trueCourse ? tr("°T") : tr("°M")));
    }
    // ===========================================================
    else if(contains(type, {proc::FROM_FIX_TO_MANUAL_TERMINATION, proc::HEADING_TO_MANUAL_TERMINATION}))
    {
      if(leg.fixPos.isValid())
      {
        if(leg.course > 0)
          // Use an extended line from fix with the given course as geometry
          curPos = leg.fixPos.endpoint(nmToMeter(leg.distance > 0.f ? leg.distance : 3.f),
                                       leg.legTrueCourse());
        else
          curPos = leg.fixPos;
      }
      else
        // Use an extended line from last position with the given course as geometry
        curPos = lastPos.endpoint(nmToMeter(leg.distance > 0.f ? leg.distance : 3.f), leg.legTrueCourse());

      // Geometry might be changed later in postProcessLegsForRoute()

      // Do not draw ident for manual legs
      leg.fixIdent.clear();
      leg.fixAirportIdent.clear();
      leg.fixRegion.clear();
      leg.fixType.clear();

      leg.displayText << tr("Manual");
    }
    // ===========================================================
    else if(type == proc::HOLD_TO_ALTITUDE)
    {
      curPos = leg.fixPos;
      leg.displayText << tr("Altitude");
    }
    // ===========================================================
    else if(type == proc::HOLD_TO_FIX)
    {
      curPos = leg.fixPos;
      leg.displayText << tr("Single");
    }
    // ===========================================================
    else if(type == proc::HOLD_TO_MANUAL_TERMINATION)
    {
      curPos = leg.fixPos;
      leg.displayText << tr("Manual");
    }

    // Processed later: COURSE_TO_INTERCEPT

    if(legs.mapType & proc::PROCEDURE_SID_ALL && i == 0)
      // First leg of a SID start at runway end
      leg.line = Line(legs.runwayEnd.position, curPos);
    else
      leg.line = Line(lastPos.isValid() ? lastPos : curPos, curPos);

    if(!leg.line.isValid() && verbose)
      qWarning() << Q_FUNC_INFO << "leg line type" << type << "fix" << leg.fixIdent << "invalid line"
                 << "approachId" << leg.procedureId << "transitionId" << leg.transitionId << "legId" << leg.legId;
    lastPos = curPos;
  }
}

void ProcedureQuery::processCourseInterceptLegs(proc::MapProcedureLegs& legs) const
{
  for(int i = 0; i < legs.size(); ++i)
  {
    proc::MapProcedureLeg& leg = legs[i];
    proc::MapProcedureLeg *prevLeg = i > 0 ? &legs[i - 1] : nullptr;
    proc::MapProcedureLeg *nextLeg = i < legs.size() - 1 ? &legs[i + 1] : nullptr;
    proc::MapProcedureLeg *secondNextLeg = i < legs.size() - 2 ? &legs[i + 2] : nullptr;

    if(contains(leg.type, {proc::COURSE_TO_INTERCEPT, proc::HEADING_TO_INTERCEPT}) && nextLeg != nullptr)
    {
      proc::MapProcedureLeg *next = nextLeg->isInitialFix() ? secondNextLeg : nextLeg;

      if(nextLeg->isInitialFix())
        // Do not show the cut-off initial fix
        nextLeg->disabled = true;

      if(next != nullptr)
      {
        bool nextIsCircular = next->isCircular();
        Pos start = prevLeg != nullptr ? prevLeg->line.getPos2() : leg.fixPos;

        if(prevLeg != nullptr && (prevLeg->isCircleToLand() || prevLeg->isStraightIn()) && leg.isMissed())
          // Use first position (MAP) of last leg for circle-to-land approaches
          start = prevLeg->line.getPos1();

        Pos intersect;
        if(nextIsCircular)
        {
          Line line(start, start.endpoint(nmToMeter(200), leg.legTrueCourse()));
          intersect = line.intersectionWithCircle(next->recFixPos, nmToMeter(next->rho), 20);
        }
        else
          intersect = Pos::intersectingRadials(start, leg.legTrueCourse(), next->line.getPos1(),
                                               // Leg might have no course and calculated is not available yet
                                               atools::almostEqual(next->course, 0.f) ||
                                               !(next->course < map::INVALID_COURSE_VALUE) ?
                                               next->line.angleDeg() : next->legTrueCourse());

        leg.line.setPos1(start);

        if(intersect.isValid() && intersect.distanceMeterTo(start) < nmToMeter(200.f))
        {
          ageo::LineDistance result;

          next->line.distanceMeterToLine(intersect, result);

          if(result.status == ageo::ALONG_TRACK)
          {
            // Intercepting the next leg
            next->intercept = true;
            next->line.setPos1(intersect);

            leg.line.setPos2(intersect);
            leg.displayText << tr("Intercept");

            if(nextIsCircular && next->rho < map::INVALID_DISTANCE_VALUE)
              leg.displayText << (next->recFixIdent % tr("/") % Unit::distNm(next->rho, true, 20, true));
            else
              leg.displayText << tr("Leg");
          }
          else if(result.status == ageo::BEFORE_START)
          {
            // Link directly to start of next leg
            next->intercept = true;
            leg.line.setPos2(next->line.getPos1());
            leg.displayText << tr("Intercept");
          }
          else if(result.status == ageo::AFTER_END)
          {
            // Link directly to end of next leg
            next->intercept = true;
            leg.line.setPos2(next->line.getPos2());
            next->line.setPos1(next->line.getPos2());
            next->line.setPos2(next->line.getPos2());
            leg.displayText << tr("Intercept");
          }
          else if(verbose)
            qWarning() << Q_FUNC_INFO << "leg line type" << leg.type << "fix" << leg.fixIdent
                       << "invalid cross track"
                       << "approachId" << leg.procedureId
                       << "transitionId" << leg.transitionId << "legId" << leg.legId;

        }
        else
        {
          if(verbose)
            qWarning() << Q_FUNC_INFO << "leg line type" << leg.type << "fix" << leg.fixIdent
                       << "no intersectingRadials/intersectionWithCircle found"
                       << "approachId" << leg.procedureId << "transitionId" << leg.transitionId << "legId" << leg.legId;

          leg.displayText << tr("Intercept") << tr("Leg");
          leg.line.setPos2(next->line.getPos1());
        }
      }
    }
  }
}

void ProcedureQuery::initQueries()
{
  deInitQueries();

  procedureLegQuery = new SqlQuery(dbNav);
  procedureLegQuery->prepare("select * from approach_leg where approach_id = :id "
                             "order by approach_leg_id");

  transitionLegQuery = new SqlQuery(dbNav);
  transitionLegQuery->prepare("select * from transition_leg where transition_id = :id "
                              "order by transition_leg_id");

  transitionIdForLegQuery = new SqlQuery(dbNav);
  transitionIdForLegQuery->prepare("select transition_id as id from transition_leg where transition_leg_id = :id");

  procedureIdForTransQuery = new SqlQuery(dbNav);
  procedureIdForTransQuery->prepare("select approach_id from transition where transition_id = :id");

  runwayEndIdQuery = new SqlQuery(dbNav);
  runwayEndIdQuery->prepare("select e.runway_end_id from approach a "
                            "join runway_end e on a.runway_end_id = e.runway_end_id where approach_id = :id");

  transitionQuery = new SqlQuery(dbNav);
  transitionQuery->prepare("select type, fix_ident from transition where transition_id = :id");

  procedureQuery = new SqlQuery(dbNav);
  procedureIdByNameQuery = new SqlQuery(dbNav);

  if(dbNav->record("approach").contains("arinc_name"))
  {
    procedureQuery->prepare("select type, arinc_name, airport_ident, suffix, has_gps_overlay, fix_ident, runway_name "
                            "from approach where approach_id = :id");

    procedureIdByNameQuery->prepare("select approach_id, arinc_name, airport_ident, suffix, runway_name from approach "
                                    "where fix_ident like :fixident and type like :type and airport_ident = :apident");

    procedureIdByArincNameQuery = new SqlQuery(dbNav);
    procedureIdByArincNameQuery->prepare("select approach_id, suffix, arinc_name, airport_ident, runway_name from approach "
                                         "where arinc_name like :arincname and airport_ident = :apident");
  }
  else
  {
    procedureQuery->prepare("select type, airport_ident, suffix, has_gps_overlay, fix_ident, runway_name "
                            "from approach where approach_id = :id");

    procedureIdByNameQuery->prepare("select approach_id, airport_ident, suffix, runway_name from approach "
                                    "where fix_ident like :fixident and type like :type and airport_ident = :apident");

    // Leave ARINC name query as null
  }

  transitionIdByNameQuery = new SqlQuery(dbNav);
  transitionIdByNameQuery->prepare("select transition_id from transition where fix_ident like :fixident and "
                                   "type like :type and approach_id = :apprid");

  // Get transition from given SID/STAR/approach by last or first waypoint ident
  QString transQueryStr("select tl.transition_id from transition_leg tl where tl.transition_leg_id in "
                        "(select %1(transition_leg_id) "
                        " from transition_leg l join transition t on t.transition_id = l.transition_id "
                        " where t.approach_id = :apprid group by t.transition_id) and tl.fix_ident like :fixident");
  sidTransIdByWpQuery = new SqlQuery(dbNav);
  sidTransIdByWpQuery->prepare(transQueryStr.arg("max"));

  starTransIdByWpQuery = new SqlQuery(dbNav);
  starTransIdByWpQuery->prepare(transQueryStr.arg("min"));

  transitionIdsForProcedureQuery = new SqlQuery(dbNav);
  transitionIdsForProcedureQuery->prepare("select transition_id from transition where approach_id = :id");

  // First and last fixes ====================
  firstFixForProcedureQuery = new SqlQuery(dbNav);
  firstFixForProcedureQuery->prepare("select fix_ident from approach_leg "
                                     "where approach_id = :id group by approach_id having min(approach_leg_id)");

  lastFixForProcedureQuery = new SqlQuery(dbNav);
  lastFixForProcedureQuery->prepare("select fix_ident from approach_leg "
                                    "where approach_id = :id and is_missed = 0 group by approach_id having max(approach_leg_id)");

  firstFixForTransitionQuery = new SqlQuery(dbNav);
  firstFixForTransitionQuery->prepare("select fix_ident from transition_leg "
                                      "where transition_id = :id group by transition_id having min(transition_leg_id)");

  lastFixForTransitionQuery = new SqlQuery(dbNav);
  lastFixForTransitionQuery->prepare("select fix_ident from transition_leg "
                                     "where transition_id = :id group by transition_id having max(transition_leg_id)");
}

void ProcedureQuery::deInitQueries()
{
  procedureCache.clear();
  transitionCache.clear();
  procedureLegIndex.clear();
  transitionLegIndex.clear();

  ATOOLS_DELETE(procedureLegQuery);
  ATOOLS_DELETE(transitionLegQuery);
  ATOOLS_DELETE(transitionIdForLegQuery);
  ATOOLS_DELETE(procedureIdForTransQuery);
  ATOOLS_DELETE(runwayEndIdQuery);
  ATOOLS_DELETE(transitionQuery);
  ATOOLS_DELETE(procedureQuery);
  ATOOLS_DELETE(procedureIdByNameQuery);
  ATOOLS_DELETE(procedureIdByArincNameQuery);
  ATOOLS_DELETE(transitionIdByNameQuery);
  ATOOLS_DELETE(sidTransIdByWpQuery);
  ATOOLS_DELETE(starTransIdByWpQuery);
  ATOOLS_DELETE(transitionIdsForProcedureQuery);
  ATOOLS_DELETE(firstFixForProcedureQuery);
  ATOOLS_DELETE(lastFixForProcedureQuery);
  ATOOLS_DELETE(firstFixForTransitionQuery);
  ATOOLS_DELETE(lastFixForTransitionQuery);
}

void ProcedureQuery::clearFlightplanProcedureProperties(QHash<QString, QString>& properties, const proc::MapProcedureTypes& type)
{
  if(type & proc::PROCEDURE_SID)
  {
    properties.remove(pln::SID);
    properties.remove(pln::SID_RW);
    properties.remove(pln::SID_TYPE);
    properties.remove(pln::DEPARTURE_CUSTOM_DISTANCE);
  }

  if(type & proc::PROCEDURE_SID_TRANSITION)
  {
    properties.remove(pln::SID_TRANS);
    properties.remove(pln::SID_TRANS_WP);
  }

  if(type & proc::PROCEDURE_STAR)
  {
    properties.remove(pln::STAR);
    properties.remove(pln::STAR_RW);
  }

  if(type & proc::PROCEDURE_STAR_TRANSITION)
  {
    properties.remove(pln::STAR_TRANS);
    properties.remove(pln::STAR_TRANS_WP);
  }

  if(type & proc::PROCEDURE_TRANSITION)
  {
    properties.remove(pln::TRANSITION);
    properties.remove(pln::TRANSITION_TYPE);
    properties.remove(pln::TRANSITION_WP);
  }

  if(type & proc::PROCEDURE_APPROACH)
  {
    properties.remove(pln::APPROACH);
    properties.remove(pln::APPROACH_ARINC);
    properties.remove(pln::APPROACH_TYPE);
    properties.remove(pln::APPROACH_RW);
    properties.remove(pln::APPROACH_SUFFIX);
    properties.remove(pln::APPROACH_CUSTOM_DISTANCE);
    properties.remove(pln::APPROACH_CUSTOM_ALTITUDE);
    properties.remove(pln::APPROACH_CUSTOM_OFFSET);
  }
}

void ProcedureQuery::fillFlightplanProcedureProperties(QHash<QString, QString>& properties,
                                                       const proc::MapProcedureLegs& approachLegs,
                                                       const proc::MapProcedureLegs& starLegs,
                                                       const proc::MapProcedureLegs& sidLegs)
{
  if(!sidLegs.isEmpty())
  {
    if(sidLegs.isCustomDeparture())
    {
      properties.insert(pln::DEPARTURE_CUSTOM_DISTANCE, QString::number(sidLegs.customDistance, 'f', 2));
      properties.insert(pln::SID_TYPE, sidLegs.type);
    }

    if(!sidLegs.transitionFixIdent.isEmpty())
    {
      properties.insert(pln::SID_TRANS, sidLegs.transitionFixIdent);
      properties.remove(pln::SID_TRANS_WP); // Remove waypoint since transition name is now known
    }

    if(!sidLegs.procedureFixIdent.isEmpty())
      properties.insert(pln::SID, sidLegs.procedureFixIdent);

    if(!sidLegs.runway.isEmpty())
      properties.insert(pln::SID_RW, sidLegs.runway);
  }

  if(!starLegs.isEmpty())
  {
    if(!starLegs.transitionFixIdent.isEmpty())
    {
      properties.insert(pln::STAR_TRANS, starLegs.transitionFixIdent);
      properties.remove(pln::STAR_TRANS_WP); // Remove waypoint since transition name is now known
    }

    if(!starLegs.isEmpty() && !starLegs.procedureFixIdent.isEmpty())
    {
      properties.insert(pln::STAR, starLegs.procedureFixIdent);
      properties.insert(pln::STAR_RW, starLegs.runwayEnd.name);
    }
  }

  if(!approachLegs.isEmpty())
  {
    if(approachLegs.isCustomApproach())
    {
      properties.insert(pln::APPROACH_CUSTOM_DISTANCE, QString::number(approachLegs.customDistance, 'f', 2));
      properties.insert(pln::APPROACH_CUSTOM_ALTITUDE, QString::number(approachLegs.customAltitude, 'f', 2));
      properties.insert(pln::APPROACH_CUSTOM_OFFSET, QString::number(approachLegs.customOffset, 'f', 2));
    }

    if(!approachLegs.transitionFixIdent.isEmpty())
    {
      properties.insert(pln::TRANSITION, approachLegs.transitionFixIdent);
      properties.insert(pln::TRANSITION_TYPE, approachLegs.transitionType);
    }

    if(!approachLegs.procedureFixIdent.isEmpty())
    {
      properties.insert(pln::APPROACH, approachLegs.procedureFixIdent);
      properties.insert(pln::APPROACH_ARINC, approachLegs.arincName);
      properties.insert(pln::APPROACH_TYPE, approachLegs.type);
      properties.insert(pln::APPROACH_RW, approachLegs.runway);
      properties.insert(pln::APPROACH_SUFFIX, approachLegs.suffix);
    }
  }
}

proc::MapProcedureTypes ProcedureQuery::getMissingProcedures(QHash<QString, QString>& properties,
                                                             const proc::MapProcedureLegs& procedureLegs,
                                                             const proc::MapProcedureLegs& starLegs,
                                                             const proc::MapProcedureLegs& sidLegs)
{
  proc::MapProcedureTypes missing = proc::PROCEDURE_NONE;

  if(!sidLegs.isCustomDeparture())
  {
    if(!properties.value(pln::SID).isEmpty() && sidLegs.procedureLegs.isEmpty())
      missing |= proc::PROCEDURE_SID;

    if(!properties.value(pln::SID_TRANS).isEmpty() && sidLegs.transitionLegs.isEmpty())
      missing |= proc::PROCEDURE_SID_TRANSITION;
  }

  if(!properties.value(pln::STAR).isEmpty() && starLegs.procedureLegs.isEmpty())
    missing |= proc::PROCEDURE_STAR;

  if(!properties.value(pln::STAR_TRANS).isEmpty() && starLegs.transitionLegs.isEmpty())
    missing |= proc::PROCEDURE_STAR_TRANSITION;

  if(!procedureLegs.isCustomApproach())
  {
    if(!properties.value(pln::APPROACH).isEmpty() && procedureLegs.procedureLegs.isEmpty())
      missing |= proc::PROCEDURE_APPROACH;

    if(!properties.value(pln::TRANSITION).isEmpty() && procedureLegs.transitionLegs.isEmpty())
      missing |= proc::PROCEDURE_TRANSITION;
  }

  return missing;
}

int ProcedureQuery::getSidId(map::MapAirport departure, const QString& sid, const QString& runway, bool strict)
{
  queries->getMapQuery()->getAirportNavReplace(departure);

  int sidApprId = -1;
  // Get a SID id =================================================================
  if(!sid.isEmpty())
  {
    procedureIdByNameQuery->bindValue(QStringLiteral(":fixident"), sid);
    procedureIdByNameQuery->bindValue(QStringLiteral(":type"), QStringLiteral("GPS"));
    procedureIdByNameQuery->bindValue(QStringLiteral(":apident"), bestAirportIdent(departure));

    sidApprId = findProcedureId(departure, procedureIdByNameQuery, QStringLiteral("D"), runway, strict);

    if(sidApprId == -1)
      // Try again without runway
      sidApprId = findProcedureId(departure, procedureIdByNameQuery, QStringLiteral("D"), QString(), strict);

    if(sidApprId == -1 && verbose)
      qWarning() << "Loading of SID" << sid << "failed";
  }
  return sidApprId;
}

int ProcedureQuery::getSidTransitionId(map::MapAirport departure, const QString& sidTrans, int sidId, bool strict)
{
  queries->getMapQuery()->getAirportNavReplace(departure);

  int sidTransId = -1;
  // Get a SID transition id =================================================================
  if(!sidTrans.isEmpty() && sidId != -1)
  {
    transitionIdByNameQuery->bindValue(QStringLiteral(":fixident"), sidTrans);
    transitionIdByNameQuery->bindValue(QStringLiteral(":type"), QStringLiteral("%"));
    transitionIdByNameQuery->bindValue(QStringLiteral(":apprid"), sidId);

    sidTransId = findTransitionId(departure, transitionIdByNameQuery, strict);
    if(sidTransId == -1 && verbose)
      qWarning() << "Loading of SID transition" << sidTrans << "failed";
  }

  return sidTransId;
}

int ProcedureQuery::getSidTransitionIdByWp(map::MapAirport departure, const QString& transWaypoint, int sidId, bool strict)
{
  queries->getMapQuery()->getAirportNavReplace(departure);

  int sidTransId = -1;
  // Get a SID transition id =================================================================
  if(!transWaypoint.isEmpty() && sidId != -1)
  {
    sidTransIdByWpQuery->bindValue(QStringLiteral(":fixident"), transWaypoint);
    sidTransIdByWpQuery->bindValue(QStringLiteral(":apprid"), sidId);

    sidTransId = findTransitionId(departure, sidTransIdByWpQuery, strict);
    if(sidTransId == -1 && verbose)
      qWarning() << "Loading of SID transition by waypoint" << transWaypoint << "failed";
  }

  return sidTransId;
}

int ProcedureQuery::getStarId(map::MapAirport destination, const QString& star, const QString& runway, bool strict)
{
  queries->getMapQuery()->getAirportNavReplace(destination);

  int starId = -1;
  // Get a STAR id =================================================================
  if(!star.isEmpty())
  {
    procedureIdByNameQuery->bindValue(QStringLiteral(":fixident"), star);
    procedureIdByNameQuery->bindValue(QStringLiteral(":type"), QStringLiteral("GPS"));
    procedureIdByNameQuery->bindValue(QStringLiteral(":apident"), bestAirportIdent(destination));

    starId = findProcedureId(destination, procedureIdByNameQuery, QStringLiteral("A"), runway, strict);

    if(starId == -1)
      // Try again without runway
      starId = findProcedureId(destination, procedureIdByNameQuery, QStringLiteral("A"), QString(), strict);

    if(starId == -1 && verbose)
      qWarning() << "Loading of STAR" << star << "failed";
  }
  return starId;
}

int ProcedureQuery::getStarTransitionId(map::MapAirport destination, const QString& starTrans, int starId, bool strict)
{
  queries->getMapQuery()->getAirportNavReplace(destination);

  int starTransId = -1;
  // Get a STAR transition id =================================================================
  if(!starTrans.isEmpty() && starId != -1)
  {
    transitionIdByNameQuery->bindValue(QStringLiteral(":fixident"), starTrans);
    transitionIdByNameQuery->bindValue(QStringLiteral(":type"), QStringLiteral("%"));
    transitionIdByNameQuery->bindValue(QStringLiteral(":apprid"), starId);

    starTransId = findTransitionId(destination, transitionIdByNameQuery, strict);
    if(starTransId == -1 && verbose)
      qWarning() << "Loading of STAR transition" << starTrans << "failed";
  }
  return starTransId;
}

int ProcedureQuery::getApprOrStarTransitionIdByWp(map::MapAirport destination, const QString& transWaypoint, int starId, bool strict)
{
  queries->getMapQuery()->getAirportNavReplace(destination);

  int starTransId = -1;
  // Get a STAR transition id =================================================================
  if(!transWaypoint.isEmpty() && starId != -1)
  {
    starTransIdByWpQuery->bindValue(QStringLiteral(":fixident"), transWaypoint);
    starTransIdByWpQuery->bindValue(QStringLiteral(":apprid"), starId);

    starTransId = findTransitionId(destination, starTransIdByWpQuery, strict);
    if(starTransId == -1 && verbose)
      qWarning() << "Loading of STAR transition by waypoint" << transWaypoint << "failed";
  }
  return starTransId;
}

int ProcedureQuery::getApproachId(map::MapAirport destination, const QString& arincName, const QString& runway)
{
  int approachId = -1;
  queries->getMapQuery()->getAirportNavReplace(destination);

  if(destination.isValid())
  {
    procedureIdByArincNameQuery->bindValue(QStringLiteral(":arincname"), arincName);
    procedureIdByArincNameQuery->bindValue(QStringLiteral(":apident"), bestAirportIdent(destination));

    approachId = findProcedureId(destination, procedureIdByArincNameQuery, QString(), runway, false);

    if(approachId == -1)
    {
      // Try again with variants of the ARINC approach name in case the runway was renamed
      QStringList variants = atools::fs::util::arincNameNameVariants(arincName);
      if(!variants.isEmpty())
        variants.removeFirst();

      qDebug() << Q_FUNC_INFO << "Nothing found for ARINC" << arincName << "trying" << variants;

      for(const QString& variant : std::as_const(variants))
      {
        procedureIdByArincNameQuery->bindValue(QStringLiteral(":arincname"), variant);

        approachId = findProcedureId(destination, procedureIdByArincNameQuery, QString(), runway, false);
        if(approachId != -1)
          break;
      }
    }
  }
  return approachId;
}

int ProcedureQuery::getTransitionId(map::MapAirport destination, const QString& fixIdent, const QString& type, int approachId)
{
  int transitionId = -1;
  queries->getMapQuery()->getAirportNavReplace(destination);

  if(destination.isValid())
  {
    transitionIdByNameQuery->bindValue(QStringLiteral(":fixident"), fixIdent);
    transitionIdByNameQuery->bindValue(QStringLiteral(":type"), type.isEmpty() ? QStringLiteral("%") : type);
    transitionIdByNameQuery->bindValue(QStringLiteral(":apprid"), approachId);

    transitionId = findTransitionId(destination, transitionIdByNameQuery, false);
  }
  return transitionId;
}

void ProcedureQuery::getProcedureFirstLastWp(QString& firstFix, QString& lastFix, int procedureId)
{
  if(!query::valid(Q_FUNC_INFO, firstFixForProcedureQuery) || !query::valid(Q_FUNC_INFO, lastFixForProcedureQuery))
    return;

  firstFixForProcedureQuery->bindValue(QStringLiteral(":id"), procedureId);
  firstFixForProcedureQuery->exec();
  if(firstFixForProcedureQuery->next())
    firstFix = firstFixForProcedureQuery->valueStr(QStringLiteral("fix_ident"));
  firstFixForProcedureQuery->finish();

  lastFixForProcedureQuery->bindValue(QStringLiteral(":id"), procedureId);
  lastFixForProcedureQuery->exec();
  if(lastFixForProcedureQuery->next())
    lastFix = lastFixForProcedureQuery->valueStr(QStringLiteral("fix_ident"));
  lastFixForProcedureQuery->finish();
}

void ProcedureQuery::getTransitionFirstLastWp(QString& firstFix, QString& lastFix, int transitionId)
{
  if(!query::valid(Q_FUNC_INFO, firstFixForTransitionQuery) || !query::valid(Q_FUNC_INFO, lastFixForTransitionQuery))
    return;

  firstFixForTransitionQuery->bindValue(QStringLiteral(":id"), transitionId);
  firstFixForTransitionQuery->exec();
  if(firstFixForTransitionQuery->next())
    firstFix = firstFixForTransitionQuery->valueStr(QStringLiteral("fix_ident"));
  firstFixForTransitionQuery->finish();

  lastFixForTransitionQuery->bindValue(QStringLiteral(":id"), transitionId);
  lastFixForTransitionQuery->exec();
  if(lastFixForTransitionQuery->next())
    lastFix = lastFixForTransitionQuery->valueStr(QStringLiteral("fix_ident"));
  lastFixForTransitionQuery->finish();
}

void ProcedureQuery::createCustomApproach(proc::MapProcedureLegs& legs, const map::MapAirport& airportSim,
                                          const map::MapRunwayEnd& runwayEndSim, float finalLegDistance, float entryAltitude,
                                          float offsetAngle)
{
  float finalCourseTrue = runwayEndSim.heading + offsetAngle;
  float airportAltitude = airportSim.position.getAltitude();

  legs.mapType = proc::PROCEDURE_APPROACH;
  fetchRunwaysSim(legs.runwaySim, legs.runwayEndSim, airportSim, runwayEndSim);
  Pos initialFixPos = legs.getApproachPosition().endpoint(ageo::nmToMeter(finalLegDistance), ageo::opposedCourseDeg(finalCourseTrue));

  // Create procedure ========================================
  legs.ref.runwayEndId = runwayEndSim.id;
  legs.ref.airportId = airportSim.id;
  legs.ref.procedureId = CUSTOM_APPROACH_ID;
  legs.ref.mapType = proc::PROCEDURE_APPROACH;
  legs.procedureFixIdent = airportSim.ident + runwayEndSim.name;
  legs.type = atools::fs::pln::APPROACH_TYPE_CUSTOM;
  legs.runwayEnd = runwayEndSim;
  legs.runway = runwayEndSim.name;
  legs.procedureDistance = finalLegDistance;
  legs.customDistance = finalLegDistance;
  legs.customAltitude = entryAltitude;
  legs.customOffset = offsetAngle;
  legs.gpsOverlay = legs.hasError = legs.hasHardError = legs.circleToLand = legs.verticalAngle = legs.rnp = false;
  legs.transitionDistance = legs.missedDistance = 0.f;
  legs.bounding = legs.runwaySim.bounding();
  legs.bounding.extend(initialFixPos);
  legs.boundingWithRecommended = legs.boundingWithMissed = legs.bounding;

  // Create an initial fix leg at the given distance =======================
  proc::MapProcedureLeg startLeg;
  startLeg.fixType = QStringLiteral("CST");
  startLeg.fixIdent = QObject::tr("RW%1+%2").arg(runwayEndSim.name).arg(atools::roundToInt(finalLegDistance));
  startLeg.fixRegion = airportSim.region;
  startLeg.fixPos = initialFixPos;
  startLeg.line = Line(initialFixPos);
  startLeg.geometry = LineString(initialFixPos);
  startLeg.altRestriction.descriptor = proc::MapAltRestriction::AT;
  startLeg.altRestriction.alt1 = atools::roundToNearest(airportAltitude, 10.f) + entryAltitude; // Round approach to nearest 10 ft / meter
  startLeg.type = proc::CUSTOM_APP_START;
  startLeg.mapType = proc::PROCEDURE_APPROACH;
  startLeg.course = 0.f;
  startLeg.calculatedTrueCourse = map::INVALID_COURSE_VALUE;
  startLeg.distance = startLeg.calculatedDistance = 0.f;
  startLeg.time = 0.f;
  startLeg.theta = map::INVALID_COURSE_VALUE;
  startLeg.rho = map::INVALID_DISTANCE_VALUE;
  startLeg.magvar = airportSim.magvar;
  startLeg.missed = startLeg.flyover = startLeg.trueCourse = startLeg.intercept = startLeg.disabled = startLeg.malteseCross = false;
  legs.procedureLegs.append(startLeg);

  // Create the runway leg ================================================
  proc::MapProcedureLeg runwayLeg;
  runwayLeg.fixType = QStringLiteral("R");
  runwayLeg.fixIdent = QStringLiteral("RW") % runwayEndSim.name;
  runwayLeg.fixRegion = airportSim.region;
  runwayLeg.fixPos = legs.getApproachPosition();
  runwayLeg.runwaySim = true;
  runwayLeg.line = Line(initialFixPos, runwayLeg.fixPos);
  runwayLeg.geometry = LineString(initialFixPos, runwayLeg.fixPos);
  runwayLeg.navaids.runwayEnds.append(runwayEndSim);
  runwayLeg.altRestriction.descriptor = proc::MapAltRestriction::AT;
  runwayLeg.altRestriction.alt1 = airportAltitude;
  runwayLeg.type = proc::CUSTOM_APP_RUNWAY;
  runwayLeg.mapType = proc::PROCEDURE_APPROACH;
  runwayLeg.course = ageo::normalizeCourse(finalCourseTrue - airportSim.magvar);
  runwayLeg.calculatedTrueCourse = finalCourseTrue;
  runwayLeg.distance = runwayLeg.calculatedDistance = finalLegDistance;
  runwayLeg.time = 0.f;
  runwayLeg.theta = map::INVALID_COURSE_VALUE;
  runwayLeg.rho = map::INVALID_DISTANCE_VALUE;
  runwayLeg.magvar = airportSim.magvar;
  runwayLeg.missed = runwayLeg.flyover = runwayLeg.trueCourse = runwayLeg.intercept = runwayLeg.disabled = runwayLeg.malteseCross = false;
  legs.procedureLegs.append(runwayLeg);
}

void ProcedureQuery::createCustomDeparture(proc::MapProcedureLegs& legs, const map::MapAirport& airportSim,
                                           const map::MapRunwayEnd& runwayEndSim, float distance)
{
  fetchRunwaysSim(legs.runwaySim, legs.runwayEndSim, airportSim, runwayEndSim);
  Pos endFixPos = runwayEndSim.position.endpoint(ageo::nmToMeter(distance), runwayEndSim.heading);

  // Create procedure ========================================
  legs.ref.runwayEndId = runwayEndSim.id;
  legs.ref.airportId = airportSim.id;
  legs.ref.procedureId = CUSTOM_DEPARTURE_ID;
  legs.ref.mapType = proc::PROCEDURE_SID;
  legs.procedureFixIdent = airportSim.ident + runwayEndSim.name;
  legs.type = atools::fs::pln::SID_TYPE_CUSTOM;
  legs.runwayEnd = runwayEndSim;
  legs.runway = runwayEndSim.name;
  legs.mapType = proc::PROCEDURE_SID;
  legs.procedureDistance = distance;
  legs.customDistance = distance;
  legs.customAltitude = 0.f;
  legs.customOffset = 0.f;
  legs.gpsOverlay = legs.hasError = legs.hasHardError = legs.circleToLand = legs.verticalAngle = legs.rnp = false;
  legs.transitionDistance = legs.missedDistance = 0.f;
  legs.bounding = Rect(endFixPos);
  legs.bounding.extend(runwayEndSim.position);
  legs.boundingWithRecommended = legs.boundingWithMissed = legs.bounding;

  // Create the runway leg ================================================
  proc::MapProcedureLeg runwayLeg;
  runwayLeg.fixType = QStringLiteral("R");
  runwayLeg.fixIdent = QStringLiteral("RW") % runwayEndSim.name;
  runwayLeg.fixRegion = airportSim.region;
  runwayLeg.fixPos = runwayEndSim.position;
  runwayLeg.line = Line(runwayEndSim.position);
  runwayLeg.geometry = LineString(runwayEndSim.position);
  runwayLeg.navaids.runwayEnds.append(runwayEndSim);
  runwayLeg.altRestriction.descriptor = proc::MapAltRestriction::AT;
  runwayLeg.altRestriction.alt1 = airportSim.position.getAltitude();
  runwayLeg.type = proc::CUSTOM_DEP_RUNWAY;
  runwayLeg.mapType = proc::PROCEDURE_SID;
  runwayLeg.course = 0.f;
  runwayLeg.calculatedTrueCourse = map::INVALID_COURSE_VALUE;
  runwayLeg.distance = runwayLeg.calculatedDistance = 0.f;
  runwayLeg.time = 0.f;
  runwayLeg.theta = map::INVALID_COURSE_VALUE;
  runwayLeg.rho = map::INVALID_DISTANCE_VALUE;
  runwayLeg.magvar = airportSim.magvar;
  runwayLeg.missed = runwayLeg.flyover = runwayLeg.trueCourse = runwayLeg.intercept = runwayLeg.disabled = runwayLeg.malteseCross = false;
  legs.procedureLegs.append(runwayLeg);

  // Create an initial fix leg at the given distance =======================
  proc::MapProcedureLeg endLeg;
  endLeg.fixType = QStringLiteral("CST");
  endLeg.fixIdent = QObject::tr("RW%1+%2").arg(runwayEndSim.name).arg(atools::roundToInt(distance));
  endLeg.fixRegion = airportSim.region;
  endLeg.fixPos = endFixPos;
  endLeg.line = Line(runwayEndSim.position, endFixPos);
  endLeg.geometry = LineString(runwayEndSim.position, endFixPos);
  endLeg.altRestriction.descriptor = proc::MapAltRestriction::NO_ALT_RESTR;
  endLeg.altRestriction.alt1 = 0.f;
  endLeg.runwaySim = true;
  endLeg.type = proc::CUSTOM_DEP_END;
  endLeg.mapType = proc::PROCEDURE_SID;
  endLeg.course = ageo::normalizeCourse(runwayEndSim.heading - airportSim.magvar);
  endLeg.calculatedTrueCourse = runwayEndSim.heading;
  endLeg.distance = endLeg.calculatedDistance = distance;
  endLeg.time = 0.f;
  endLeg.theta = map::INVALID_COURSE_VALUE;
  endLeg.rho = map::INVALID_DISTANCE_VALUE;
  endLeg.magvar = airportSim.magvar;
  endLeg.missed = endLeg.flyover = endLeg.trueCourse = endLeg.intercept = endLeg.disabled = endLeg.malteseCross = false;
  legs.procedureLegs.append(endLeg);
}

void ProcedureQuery::createCustomApproach(proc::MapProcedureLegs& procedure, const map::MapAirport& airport,
                                          const QString& runwayEnd, float finalLegDistance, float entryAltitude, float offsetAngle)
{
  // Custom approaches use the simulator airport
  map::MapResult result;
  runwayEndByNameSim(result, runwayEnd, airport);
  if(!result.runwayEnds.isEmpty())
    createCustomApproach(procedure, airport, result.runwayEnds.constFirst(), finalLegDistance, entryAltitude, offsetAngle);
}

void ProcedureQuery::createCustomDeparture(proc::MapProcedureLegs& procedure, const map::MapAirport& airport,
                                           const QString& runwayEnd, float distance)
{
  // Custom approaches use the simulator airport
  map::MapResult result;
  runwayEndByNameSim(result, runwayEnd, airport);
  if(!result.runwayEnds.isEmpty())
    createCustomDeparture(procedure, airport, result.runwayEnds.constFirst(), distance);
}

void ProcedureQuery::clearCache()
{
  qDebug() << Q_FUNC_INFO;

  procedureCache.clear();
  transitionCache.clear();
  procedureLegIndex.clear();
  transitionLegIndex.clear();
}

const QList<int> ProcedureQuery::getTransitionIdsForProcedure(int procedureId)
{
  QList<int> transitionIds;

  if(!query::valid(Q_FUNC_INFO, transitionIdsForProcedureQuery))
    return transitionIds;

  transitionIdsForProcedureQuery->bindValue(QStringLiteral(":id"), procedureId);
  transitionIdsForProcedureQuery->exec();

  while(transitionIdsForProcedureQuery->next())
    transitionIds.append(transitionIdsForProcedureQuery->valueInt(QStringLiteral("transition_id")));
  return transitionIds;
}

QString ProcedureQuery::runwayErrorString(const QString& runway)
{
  return runway.isEmpty() ? tr("no runway") : tr("runway %1").arg(runway);
}

void ProcedureQuery::getLegsForFlightplanProperties(const QHash<QString, QString>& properties,
                                                    const map::MapAirport& departure, const map::MapAirport& destination,
                                                    proc::MapProcedureLegs& approachLegs,
                                                    proc::MapProcedureLegs& starLegs, proc::MapProcedureLegs& sidLegs,
                                                    QStringList& errors, bool autoresolveTransition)
{
  errors.clear();
  MapQuery *mapQuery = queries->getMapQuery();
  map::MapAirport departAirportNav = mapQuery->getAirportNav(departure);
  map::MapAirport destAirportNav = mapQuery->getAirportNav(destination);

  // Fetch ids by various (fuzzy) queries from database ==========================================================
  int sidId = -1, sidTransId = -1, approachId = -1, starId = -1, starTransId = -1, transitionId = -1;

  // SID procedure ================================================================================================
  if(properties.contains(pln::DEPARTURE_CUSTOM_DISTANCE) && properties.value(pln::SID_TYPE) == atools::fs::pln::SID_TYPE_CUSTOM)
  {
    // Departure runway procedure
    map::MapAirport departureSim = mapQuery->getAirportSim(departure);

    if(departureSim.isValid())
      createCustomDeparture(sidLegs, departureSim, properties.value(pln::SID_RW),
                            properties.value(pln::DEPARTURE_CUSTOM_DISTANCE).toFloat());
    sidId = sidLegs.isEmpty() ? -1 : CUSTOM_DEPARTURE_ID;
  }
  else
  {
    // Get a SID id (approach and transition) =================================================================
    // Get a SID id =================================================================
    if(properties.contains(pln::SID))
    {
      if(departAirportNav.isValid())
        sidId = getSidId(departAirportNav, properties.value(pln::SID), properties.value(pln::SID_RW), true);

      if(sidId == -1)
        errors.append(tr("SID %1 from %2").arg(properties.value(pln::SID), runwayErrorString(properties.value(pln::SID_RW))));
    }

    // Get a SID transition id =================================================================
    if(sidId != -1)
    {
      if(departAirportNav.isValid())
      {
        if(properties.contains(pln::SID_TRANS))
        {
          // Load by transition name
          sidTransId = getSidTransitionId(departAirportNav, properties.value(pln::SID_TRANS), sidId, true);
          if(sidTransId == -1)
            errors.append(tr("SID transition %1").arg(properties.value(pln::SID_TRANS)));
        }
        else if(autoresolveTransition && properties.contains(pln::SID_TRANS_WP))
        {
          // SIDTRANSWP is a potential transition waypoint
          // Need to check here since flight plan loader cannot distinguish between SID or transition wp
          const QString transWp = properties.value(pln::SID_TRANS_WP);

          // Check if last waypoint is already a part of the procedure - otherwise look for matching transition
          const proc::MapProcedureLegs *tempSidLegs = getProcedureLegs(departAirportNav, sidId);
          if(procedureValid(tempSidLegs, nullptr) && !tempSidLegs->isEmpty() && tempSidLegs->constLast().fixIdent != transWp)
          {
            sidTransId = getSidTransitionIdByWp(departAirportNav, transWp, sidId, true);

            if(sidTransId == -1 && verbose)
              // Do not warn user
              qWarning() << Q_FUNC_INFO << "Error loading SID transition waypoint" << transWp;
          }
        }
      }
    }
  }

  // Approach procedure ================================================================================================
  // Get an procedure id by ARINC name =================================================================
  if(properties.contains(pln::APPROACH_ARINC) && !properties.value(pln::APPROACH_ARINC).isEmpty() &&
     procedureIdByArincNameQuery != nullptr)
  {
    // Use ARINC name which is more specific - potential source is new X-Plane FMS file
    QString arincName = properties.value(pln::APPROACH_ARINC);

    approachId = getApproachId(destAirportNav, arincName, properties.value(pln::APPROACH_RW));

    if(approachId == -1)
      errors.append(tr("Approach %1 to %2").arg(properties.value(pln::APPROACH_ARINC),
                                                runwayErrorString(properties.value(pln::APPROACH_RW))));
  }

  if(approachId == -1 && (properties.contains(pln::APPROACH) || properties.contains(pln::APPROACH_TYPE)))
  {
    // Nothing found by ARINC id but type and fix name given try this next

    // Get an approach id by name or type =================================================================

    // Use approach name
    QString type = properties.value(pln::APPROACH_TYPE);
    if(type == atools::fs::pln::APPROACH_TYPE_CUSTOM)
    {
      // Arrival runway procedure
      map::MapAirport destinationSim = mapQuery->getAirportSim(destination);

      if(destinationSim.isValid())
        createCustomApproach(approachLegs, destinationSim, properties.value(pln::APPROACH_RW),
                             properties.value(pln::APPROACH_CUSTOM_DISTANCE).toFloat(),
                             properties.value(pln::APPROACH_CUSTOM_ALTITUDE).toFloat(),
                             properties.value(pln::APPROACH_CUSTOM_OFFSET).toFloat());
      approachId = approachLegs.isEmpty() ? -1 : CUSTOM_APPROACH_ID;
    }
    else
    {
      QString appr = properties.value(pln::APPROACH);

      if(appr.isEmpty())
        appr = QStringLiteral("%");

      if(type.isEmpty())
        type = QStringLiteral("%");

      procedureIdByNameQuery->bindValue(QStringLiteral(":fixident"), appr);
      procedureIdByNameQuery->bindValue(QStringLiteral(":type"), type);
      procedureIdByNameQuery->bindValue(QStringLiteral(":apident"), bestAirportIdent(destAirportNav));

      if(destAirportNav.isValid())
        approachId = findProcedureId(destAirportNav, procedureIdByNameQuery,
                                     properties.value(pln::APPROACH_SUFFIX),
                                     properties.value(pln::APPROACH_RW), false);
    }

    if(approachId == -1)
      errors.append(tr("Approach %1 to %2").
                    arg(properties.value(pln::APPROACH), runwayErrorString(properties.value(pln::APPROACH_RW))));
  }

  // Get a transition id =================================================================
  if(properties.contains(pln::TRANSITION) && approachId != -1)
  {
    transitionId = getTransitionId(destAirportNav, properties.value(pln::TRANSITION),
                                   properties.value(pln::TRANSITION_TYPE), approachId);

    if(transitionId == -1)
      errors.append(tr("Transition %1").arg(properties.value(pln::TRANSITION)));
  }

  // Take approach runway if STAR has no one assigned to get the mathching star in case of ambiguities
  QString starRw = properties.value(pln::STAR_RW);
  if(starRw.isEmpty())
    starRw = properties.value(pln::APPROACH_RW);

  // STAR ================================================================================================
  // Get a STAR id =================================================================
  if(properties.contains(pln::STAR))
  {
    if(destAirportNav.isValid())
      starId = getStarId(destAirportNav, properties.value(pln::STAR), starRw, false);

    if(starId == -1)
      errors.append(tr("STAR %1 to %2").arg(properties.value(pln::STAR), runwayErrorString(starRw)));
  }

  // Get a STAR transition id =================================================================
  if(starId != -1)
  {
    if(destAirportNav.isValid())
    {
      if(properties.contains(pln::STAR_TRANS))
      {
        // Get STAR by name
        starTransId = getStarTransitionId(destAirportNav, properties.value(pln::STAR_TRANS), starId);
        if(starTransId == -1)
          errors.append(tr("STAR transition %1").arg(properties.value(pln::STAR_TRANS)));
      }
      else if(autoresolveTransition && properties.contains(pln::STAR_TRANS_WP))
      {
        // Try to get STAR by a list of potential starting points to workaround wrong PLN files
        const proc::MapProcedureLegs *legs = getProcedureLegs(destAirportNav, starId);
        const QStringList strings = properties.value(pln::STAR_TRANS_WP).split(atools::fs::pln::PROPERTY_LIST_SEP);
        for(const QString& transWp : strings)
        {
          if(procedureValid(legs, nullptr) && !legs->isEmpty() && legs->constFirst().fixIdent != transWp)
            starTransId = getApprOrStarTransitionIdByWp(destAirportNav, transWp, starId);

          if(starTransId != -1)
            break;
        }

        if(starTransId == -1 && verbose)
          // Do not warn user
          qWarning() << Q_FUNC_INFO << "Error loading STAR transition waypoint(s)" << properties.value(pln::STAR_TRANS_WP);
      }
    }
  }

  // Get approach transition if missing and requested - have approach but no transition
  if(autoresolveTransition && transitionId == -1 && approachId != -1)
  {
    if(starId != -1)
    {
      // Try first by last STAR waypoint
      const proc::MapProcedureLegs *tempStarLegs = getProcedureLegs(destAirportNav, starId);
      if(procedureValid(tempStarLegs, &errors) && !tempStarLegs->isEmpty() && !tempStarLegs->constLast().fixIdent.isEmpty())
        transitionId = getApprOrStarTransitionIdByWp(destAirportNav, tempStarLegs->constLast().fixIdent, approachId);
    }

    // Try by property of last waypoint before destination (not including approach waypoints)
    if(transitionId == -1 && !properties.value(atools::fs::pln::TRANSITION_WP).isEmpty())
      transitionId = getApprOrStarTransitionIdByWp(destAirportNav, properties.value(atools::fs::pln::TRANSITION_WP), approachId);
  }

  // =================================================================================================
  // Fetch procedure structures by id from database  =============================================

  // Fetch SID and  transition ========================================================================
  QString sidRw = properties.value(pln::SID_RW);
  if(sidTransId != -1) // Fetch and copy SID and transition together (here from cache)
  {
    const proc::MapProcedureLegs *legs = getTransitionLegs(departAirportNav, sidTransId);
    if(procedureValid(legs, &errors))
    {
      if(!sidRw.isEmpty() && !doesRunwayMatchSidOrStar(*legs, sidRw))
        errors.append(tr("SID %1 is using an invalid runway %2").arg(properties.value(pln::SID), runwayErrorString(sidRw)));
      else
      {
        sidLegs = *legs;
        // Assign runway to the legs copy if procedure has parallel or all runway reference
        insertSidStarRunway(sidLegs, sidRw);
      }
    }
    else if(verbose)
      qWarning() << Q_FUNC_INFO << "legs not found for" << departAirportNav.id << sidTransId;
  }
  else if(sidId != -1 && sidId != CUSTOM_DEPARTURE_ID) // Fetch and copy SID only from cache
  {
    const proc::MapProcedureLegs *legs = getProcedureLegs(departAirportNav, sidId);
    if(procedureValid(legs, &errors))
    {
      if(!sidRw.isEmpty() && !doesRunwayMatchSidOrStar(*legs, sidRw))
        errors.append(tr("SID %1 is using an invalid runway %2").arg(properties.value(pln::SID), runwayErrorString(sidRw)));
      else
      {
        sidLegs = *legs;
        // Assign runway to the legs copy if procedure has parallel or all runway reference
        insertSidStarRunway(sidLegs, sidRw);
      }
    }
    else if(verbose)
      qWarning() << Q_FUNC_INFO << "legs not found for" << departAirportNav.id << sidId;
  }

  // Fetch Approach and  transition ========================================================================
  if(transitionId != -1) // Fetch and copy transition together with approach (here from cache)
  {
    const proc::MapProcedureLegs *legs = getTransitionLegs(destAirportNav, transitionId);
    if(procedureValid(legs, &errors))
      approachLegs = *legs;
    else if(verbose)
      qWarning() << Q_FUNC_INFO << "legs not found for" << destAirportNav.id << transitionId;
  }
  else if(approachId != -1 && approachId != CUSTOM_APPROACH_ID) // Fetch and copy approach only from cache
  {
    const proc::MapProcedureLegs *legs = getProcedureLegs(destAirportNav, approachId);
    if(procedureValid(legs, &errors))
      approachLegs = *legs;
    else if(verbose)
      qWarning() << Q_FUNC_INFO << "legs not found for" << destAirportNav.id << approachId;
  }

  // Fetch STAR and transition ========================================================================
  if(starTransId != -1)
  {
    const proc::MapProcedureLegs *legs = getTransitionLegs(destAirportNav, starTransId);
    if(procedureValid(legs, &errors))
    {
      if(!starRw.isEmpty() && !doesRunwayMatchSidOrStar(*legs, starRw))
        errors.append(tr("STAR %1 is using an invalid runway %2").arg(properties.value(pln::STAR), runwayErrorString(starRw)));
      else
      {
        starLegs = *legs;
        // Assign runway if procedure has parallel or all runway reference
        insertSidStarRunway(starLegs, starRw);
      }
    }
    else if(verbose)
      qWarning() << Q_FUNC_INFO << "legs not found for" << destAirportNav.id << starTransId;
  }
  else if(starId != -1)
  {
    const proc::MapProcedureLegs *legs = getProcedureLegs(destAirportNav, starId);
    if(procedureValid(legs, &errors))
    {
      if(!starRw.isEmpty() && !doesRunwayMatchSidOrStar(*legs, starRw))
        errors.append(tr("STAR %1 is using an invalid runway %2").arg(properties.value(pln::STAR), runwayErrorString(starRw)));
      else
      {
        starLegs = *legs;
        // Assign runway if procedure has parallel or all runway reference
        insertSidStarRunway(starLegs, starRw);
      }
    }
    else if(verbose)
      qWarning() << Q_FUNC_INFO << "legs not found for" << destAirportNav.id << starId;
  }

  if(!errors.isEmpty() && verbose)
    qWarning() << Q_FUNC_INFO << errors;
}

bool ProcedureQuery::procedureValid(const proc::MapProcedureLegs *legs, QStringList *errors)
{
  if(legs != nullptr)
  {
    if(legs->hasHardError)
    {
      if(errors != nullptr)
        errors->append(tr("Procedure %1 %2 in scenery library has errors").arg(legs->type, legs->procedureFixIdent));
    }
    else
      // Usable
      return true;
  }
  else
  {
    if(errors != nullptr)
      errors->append(tr("Procedure not found in scenery library"));
  }
  return false;
}

QString ProcedureQuery::getCustomDepartureRunway(const QHash<QString, QString>& properties)
{
  if(properties.value(pln::SID_TYPE) == atools::fs::pln::SID_TYPE_CUSTOM)
    return properties.value(pln::SID_RW);
  else
    return QString();
}

QString ProcedureQuery::getCustomApprochRunway(const QHash<QString, QString>& properties)
{
  if(properties.value(pln::APPROACH_TYPE) == atools::fs::pln::APPROACH_TYPE_CUSTOM)
    return properties.value(pln::APPROACH_RW);
  else
    return QString();
}

QString ProcedureQuery::getSidAndTransition(const QHash<QString, QString>& properties, QString& runway)
{
  QString retval;
  if(properties.contains(pln::SID))
    retval += properties.value(pln::SID);

  if(properties.contains(pln::SID_TRANS))
    retval.append(QStringLiteral(".") % properties.value(pln::SID_TRANS));

  runway = properties.value(pln::SID_RW);

  return retval;
}

QString ProcedureQuery::getStarAndTransition(const QHash<QString, QString>& properties, QString& runway)
{
  QString retval;
  if(properties.contains(pln::STAR))
    retval += properties.value(pln::STAR);

  if(properties.contains(pln::STAR_TRANS))
    retval.append(QStringLiteral(".") % properties.value(pln::STAR_TRANS));

  runway = properties.value(pln::STAR_RW);

  return retval;
}

QString ProcedureQuery::getApproachAndTransitionArinc(const QHash<QString, QString>& properties)
{
  QString retval;
  if(properties.contains(pln::APPROACH_ARINC))
  {
    retval = properties.value(pln::APPROACH_ARINC);

    QString trans = properties.value(pln::TRANSITION);
    if(!trans.isEmpty())
      retval.prepend(trans % '.');
  }
  return retval;
}

void ProcedureQuery::getApproachAndTransitionDisplay(const QHash<QString, QString>& properties, QString& approach, QString& arinc,
                                                     QString& transition, QString& runway)
{
  approach = proc::procedureType(properties.value(pln::APPROACH_TYPE));
  if(!approach.isEmpty())
  {
    QString suffix = properties.value(pln::APPROACH_SUFFIX);
    if(!suffix.isEmpty())
      approach.append('-' % suffix);

    approach += ' ' % properties.value(pln::APPROACH);
    transition = properties.value(pln::TRANSITION);
    runway = properties.value(pln::APPROACH_RW);
    arinc = properties.value(pln::APPROACH_ARINC);
  }
}

int ProcedureQuery::findTransitionId(const map::MapAirport& airport, atools::sql::SqlQuery *query, bool strict)
{
  return findProcedureLegId(airport, query, QString(), QString(), true, strict);
}

int ProcedureQuery::findProcedureId(const map::MapAirport& airport, atools::sql::SqlQuery *query,
                                    const QString& suffix, const QString& runway, bool strict)
{
  int id = findProcedureLegId(airport, query, suffix, runway, false, strict);
  if(id == -1 && !runway.isEmpty())
  {
    // Try again with runway variants in case runway was renamed and runway is required
    QStringList variants = atools::fs::util::runwayNameVariants(runway);

    if(!variants.isEmpty())
      // Remove original since this was already queried
      variants.removeFirst();

    qDebug() << Q_FUNC_INFO << "Nothing found for runway" << runway << "trying" << variants;

    for(const QString& rw : std::as_const(variants))
    {
      if((id = findProcedureLegId(airport, query, suffix, rw, false, strict)) != -1)
        return id;
    }
  }
  return id;
}

bool ProcedureQuery::doesRunwayMatch(const QString& runway, const QString& runwayFromQuery,
                                     const QString& arincName, const QStringList& airportRunways,
                                     bool matchEmptyRunway)
{
  if(runway.isEmpty() && !matchEmptyRunway)
    // Nothing to match - get all procedures
    return true;

  if(atools::fs::util::runwayEqual(runway, runwayFromQuery, false /* fuzzy */))
    return true;

  return doesSidStarRunwayMatch(runway, arincName, airportRunways);
}

bool ProcedureQuery::doesSidStarRunwayMatch(const QString& runway, const QString& arincName, const QStringList& airportRunways)
{
  if(atools::fs::util::hasSidStarAllRunways(arincName))
    // SID or STAR for all runways - otherwise arinc name will not match anyway
    return true;

  if(atools::fs::util::hasSidStarParallelRunways(arincName))
  {
    // Check which runways are assigned from values like "RW12B"
    QString rwBaseName = arincName.mid(2, 2);
    bool airportHasRw = atools::fs::util::runwayContains(airportRunways, runway, false /* fuzzy */);

    if(airportHasRw && atools::fs::util::runwayEqual(runway, rwBaseName % QStringLiteral("L"), false /* fuzzy */))
      return true;

    if(airportHasRw && atools::fs::util::runwayEqual(runway, rwBaseName % QStringLiteral("R"), false /* fuzzy */))
      return true;

    if(airportHasRw && atools::fs::util::runwayEqual(runway, rwBaseName % QStringLiteral("C"), false /* fuzzy */))
      return true;
  }

  return false;
}

QString ProcedureQuery::anyMatchingRunwayForSidStar(const QString& arincName, const QStringList& airportRunways)
{
  if(atools::fs::util::hasSidStarParallelRunways(arincName))
  {
    // Check which runways are assigned from values like "RW12B"
    QString rwBaseName = arincName.mid(2, 2);

    for(const QString& aprw:airportRunways)
    {
      if(aprw == rwBaseName % QStringLiteral("L"))
        return aprw;

      if(aprw == rwBaseName % QStringLiteral("R"))
        return aprw;

      if(aprw == rwBaseName % QStringLiteral("C"))
        return aprw;
    }
  }

  return airportRunways.isEmpty() ? QString() : airportRunways.constFirst();
}

void ProcedureQuery::insertSidStarRunway(proc::MapProcedureLegs& legs, const QString& runway)
{
  if(legs.hasSidOrStarMultipleRunways())
  {
    QStringList runwayNames = queries->getAirportQueryNav()->getRunwayNames(legs.ref.airportId);
    if(runway.isEmpty())
      // Assign first matching runway for this sid if not assigned yet
      legs.runway = anyMatchingRunwayForSidStar(legs.arincName, runwayNames);
    else
      // Assign given runway
      legs.runway = atools::fs::util::runwayBestFitFromList(runway, runwayNames);

    legs.runwayEnd = queries->getAirportQueryNav()->getRunwayEndByName(legs.ref.airportId, legs.runway);

    if(legs.runwayEnd.isValid())
    {
      // Check for any legs of type runway and assign runway.
      for(int i = 0; i < legs.procedureLegs.size(); i++)
      {
        MapProcedureLeg& leg = legs.procedureLegs[i];
        if(leg.fixType == QStringLiteral("R") && leg.fixIdent == QStringLiteral("RW"))
        {
          // Update data for unknown runway to known runway
          leg.fixIdent = QStringLiteral("RW") % legs.runway;
          leg.fixPos = legs.runwayEnd.position;
          leg.line = Line(legs.runwayEnd.position);
          leg.geometry = LineString(legs.runwayEnd.position);
          leg.navaids.runwayEnds.clear();
          leg.navaids.runwayEnds.append(legs.runwayEnd);
        }
      }

      // Re-calculate all legs, positions and distances again
      postProcessLegs(queries->getAirportQueryNav()->getAirportById(legs.ref.airportId), legs, false /*addArtificialLegs*/);
    }
    else if(verbose)
      qWarning() << Q_FUNC_INFO << "Cannot get runway for" << legs.runway;
  }
}

int ProcedureQuery::findProcedureLegId(const map::MapAirport& airport, atools::sql::SqlQuery *query,
                                       const QString& suffix, const QString& runway,
                                       bool transition, bool strict)
{
  QStringList airportRunways = queries->getAirportQueryNav()->getRunwayNames(airport.id);

  if(!query::valid(Q_FUNC_INFO, query))
    return -1;

  int procedureId = -1;
  QList<int> ids;
  query->exec();
  while(query->next())
  {
    // Compare the suffix manually since the ifnull function makes the query unstable (did not work with undo)
    if(!transition && (suffix != query->valueStr(QStringLiteral("suffix")) ||
                       // Runway will be compared directly to the approach and not the airport runway
                       !doesRunwayMatch(runway, query->valueStr(QStringLiteral("runway_name")),
                                        query->valueStr(QStringLiteral("arinc_name"), QString()),
                                        airportRunways, false /* Match empty rw */)))
      continue;

    ids.append(query->valueInt(transition ? QStringLiteral("transition_id") : QStringLiteral("approach_id")));
  }
  query->finish();

  if(!strict)
  {
    if(ids.isEmpty())
    {
      // Nothing found - try again ignoring the suffix
      query->exec();
      while(query->next())
      {
        // Compare the suffix manually since the ifnull function makes the query unstable (did not work with undo)
        if(!transition && // Runway will be compared directly to the approach and not the airport runway
           !doesRunwayMatch(runway, query->valueStr(QStringLiteral("runway_name")), query->valueStr(QStringLiteral("arinc_name")),
                            airportRunways, false /* Match empty rw */))
          continue;

        ids.append(query->valueInt(transition ? QStringLiteral("transition_id") : QStringLiteral("approach_id")));
      }
      query->finish();
    }
  }

  if(ids.size() > 1 && runway.isEmpty())
  {
    // Runway is empty and found more than one - try to load a circle-to-land approach or SID/STAR without runway
    bool found = false;
    query->exec();
    while(query->next())
    {
      // Compare the suffix manually since the ifnull function makes the query unstable (did not work with undo)
      if(!transition && (suffix != query->valueStr(QStringLiteral("suffix")) ||
                         // Runway will be compared directly to the approach and not the airport runway
                         // The method will check here if the runway in the query result is empty
                         !doesRunwayMatch(runway, query->valueStr(QStringLiteral("runway_name")),
                                          query->valueStr(QStringLiteral("arinc_name"), QString()),
                                          airportRunways, true /* Match empty rw */)))
        continue;

      if(!found)
      {
        // Found something - clear all previous results
        ids.clear();
        found = true;
      }

      ids.append(query->valueInt(transition ? QStringLiteral("transition_id") : QStringLiteral("approach_id")));
    }
    query->finish();
  }

  // Choose first procedure
  if(procedureId == -1 && !ids.isEmpty())
    procedureId = ids.constFirst();

  return procedureId;
}

void ProcedureQuery::processAltRestrictions(proc::MapProcedureLegs& procedure) const
{
  if(procedure.mapType & proc::PROCEDURE_APPROACH)
  {
    bool force = false;
    // Start at end of procedure (runway)
    for(int i = procedure.procedureLegs.size() - 1; i >= 0; i--)
    {
      const MapProcedureLeg next = procedure.procedureLegs.value(i + 1);
      MapProcedureLeg& leg = procedure.procedureLegs[i];
      if(next.isValid() && next.isVerticalAngleValid())
        // Do not force altitude if next (right) leg has a required vertical angle
        // Real altitude is calculated by angle and not by altitude restriction
        leg.altRestriction.forceFinal = false;
      else
      {
        // Force altitude down to lowest of altitude restriction
        force |= (leg.isFinalApproachCourseFix() || leg.isFinalApproachFix()) && !leg.isMissed() &&
                 leg.mapType == proc::PROCEDURE_APPROACH && leg.altRestriction.isValid() &&
                 contains(leg.altRestriction.descriptor, {proc::MapAltRestriction::AT,
                                                          proc::MapAltRestriction::AT_OR_ABOVE,
                                                          proc::MapAltRestriction::ILS_AT,
                                                          proc::MapAltRestriction::ILS_AT_OR_ABOVE});

        // Force lowest restriction altitude for FAF and FACF
        leg.altRestriction.forceFinal = force;
      }

      // Disabled to force FACF and FAF down to lowest restriction level again
      // Stop if there was already a fix - this will prefer FAF before FACF
      // if(force)
      // break;
    }
  }
}

void ProcedureQuery::assignType(proc::MapProcedureLegs& procedure) const
{
  if(NavApp::hasSidStarInDatabase() && procedure.type == QStringLiteral("GPS") &&
     (procedure.suffix == QStringLiteral("A") || procedure.suffix == QStringLiteral("D")) && procedure.gpsOverlay)
  {
    if(procedure.suffix == QStringLiteral("A"))
    {
      if(!procedure.procedureLegs.isEmpty())
      {
        procedure.mapType = proc::PROCEDURE_STAR;
        for(MapProcedureLeg& leg : procedure.procedureLegs)
          leg.mapType = proc::PROCEDURE_STAR;
      }

      if(!procedure.transitionLegs.isEmpty())
      {
        procedure.mapType |= proc::PROCEDURE_STAR_TRANSITION;
        for(MapProcedureLeg& leg : procedure.transitionLegs)
          leg.mapType = proc::PROCEDURE_STAR_TRANSITION;
      }
    }
    else if(procedure.suffix == QStringLiteral("D"))
    {
      if(!procedure.procedureLegs.isEmpty())
      {
        procedure.mapType = proc::PROCEDURE_SID;
        for(MapProcedureLeg& leg : procedure.procedureLegs)
          leg.mapType = proc::PROCEDURE_SID;
      }

      if(!procedure.transitionLegs.isEmpty())
      {
        procedure.mapType |= proc::PROCEDURE_SID_TRANSITION;
        for(MapProcedureLeg& leg : procedure.transitionLegs)
          leg.mapType = proc::PROCEDURE_SID_TRANSITION;
      }
    }
  }
  else
  {
    if(!procedure.procedureLegs.isEmpty())
    {
      procedure.mapType = proc::PROCEDURE_APPROACH;
      for(MapProcedureLeg& leg : procedure.procedureLegs)
        leg.mapType = leg.missed ? proc::PROCEDURE_MISSED : proc::PROCEDURE_APPROACH;
    }

    if(!procedure.transitionLegs.isEmpty())
    {
      procedure.mapType |= proc::PROCEDURE_TRANSITION;
      for(MapProcedureLeg& leg : procedure.transitionLegs)
        leg.mapType = proc::PROCEDURE_TRANSITION;
    }
  }
  procedure.ref.mapType = procedure.mapType;
}

/* Create proceed to runway entry based on information in given leg and the runway end information
 *  in the given legs */
proc::MapProcedureLeg ProcedureQuery::createRunwayLeg(const proc::MapProcedureLeg& leg, const proc::MapProcedureLegs& legs) const
{
  proc::MapProcedureLeg rwleg;
  rwleg.airportId = legs.ref.airportId;
  rwleg.procedureId = legs.ref.procedureId;
  rwleg.transitionId = legs.ref.transitionId;

  // Use a generated id base on the previous leg id
  rwleg.legId = RUNWAY_LEG_ID_BASE + leg.legId;

  rwleg.altRestriction.descriptor = proc::MapAltRestriction::AT;
  rwleg.altRestriction.alt2 = 0.f;
  // geometry is populated later
  rwleg.fixType = QStringLiteral("R");
  rwleg.fixIdent = QStringLiteral("RW") % legs.runwayEnd.name;
  rwleg.fixPos = legs.runwayEnd.position;
  rwleg.time = 0.f;
  rwleg.theta = map::INVALID_COURSE_VALUE;
  rwleg.rho = map::INVALID_DISTANCE_VALUE;
  rwleg.magvar = leg.magvar;
  rwleg.distance = meterToNm(rwleg.line.lengthMeter());
  rwleg.course = normalizeCourse(rwleg.line.angleDeg() - rwleg.magvar);
  rwleg.navaids.runwayEnds.append(legs.runwayEnd);
  rwleg.missed = rwleg.flyover = rwleg.trueCourse = rwleg.intercept = rwleg.disabled = rwleg.malteseCross = false;

  return rwleg;
}

/* Create start of procedure entry based on information in given leg */
proc::MapProcedureLeg ProcedureQuery::createStartLeg(const proc::MapProcedureLeg& leg,
                                                     const proc::MapProcedureLegs& legs,
                                                     const QStringList& displayText) const
{
  proc::MapProcedureLeg sleg;
  sleg.airportId = legs.ref.airportId;
  sleg.procedureId = legs.ref.procedureId;
  sleg.transitionId = legs.ref.transitionId;

  // Use a generated id base on the previous leg id
  sleg.legId = START_LEG_ID_BASE + leg.legId;
  sleg.displayText.append(displayText);
  // geometry is populated later

  sleg.fixPos = leg.fixPos;
  sleg.fixIdent = leg.fixIdent;
  sleg.fixAirportIdent = leg.fixAirportIdent;
  sleg.fixRegion = leg.fixRegion;
  sleg.fixType = leg.fixType;
  sleg.navaids = leg.navaids;

  // Correct distance is calculated in the RouteLeg to get a transition from route to procedure
  sleg.time = 0.f;
  sleg.theta = map::INVALID_COURSE_VALUE;
  sleg.rho = map::INVALID_DISTANCE_VALUE;
  sleg.magvar = leg.magvar;
  sleg.distance = 0.f;
  sleg.course = 0.f;
  sleg.missed = sleg.flyover = sleg.trueCourse = sleg.intercept = sleg.disabled = sleg.malteseCross = false;

  return sleg;
}
