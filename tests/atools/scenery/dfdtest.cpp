/* Compiler for the Navigraph database (DFD). Fills a small source database with all tables and compares the result.
 * This includes the procedure writer since one gets all its input from here. */
#include "common.h"
#include "fs/common/morareader.h"
#include <QMap>

using atools::geo::Pos;

namespace {

/* Source database. Columns are created as needed */
class Source
{
public:
  explicit Source(const QString& file) : db(file) {}

  void table(const QString& name, const QString& columns)
  {
    db.exec("create table " + name + " (" + columns + ")");
    tables.append(name);
  }

  /* "column=value;column=value". Numbers are inserted as numbers except if they start with ' */
  void row(const QString& name, const QString& values)
  {
    QStringList cols, vals;
    for(const QString& pair : values.split(';'))
    {
      QString value = pair.section('=', 1);
      bool number;
      value.toDouble(&number);
      cols.append(pair.section('=', 0, 0).trimmed());
      vals.append(number ? value : "'" + (value.startsWith('\'') ? value.mid(1) : value) + "'");
    }
    db.exec("insert into " + name + " (" + cols.join(",") + ") values (" + vals.join(",") + ")");
  }

  Db db;
  QStringList tables;
};

const char *AIRSPACE = "icao_code, area_code, airspace_center, multiple_code, time_code, seqno, boundary_via, flightlevel, latitude, "
                       "longitude, arc_origin_latitude, arc_origin_longitude, arc_distance, arc_bearing, unit_indicator_lower_limit, "
                       "lower_limit, unit_indicator_upper_limit, upper_limit, ";
const char *PROCEDURE = "area_code, airport_identifier, procedure_identifier, route_type, transition_identifier, seqno, "
                        "waypoint_identifier, waypoint_icao_code, waypoint_description_code, aircraft_category, waypoint_longitude, "
                        "waypoint_latitude, turn_direction, path_termination, recommanded_navaid, recommanded_navaid_longitude, "
                        "recommanded_navaid_latitude, theta, rho, magnetic_course, rnp, route_distance_holding_distance_time, "
                        "distance_time, altitude_description, altitude1, altitude2, transition_altitude, speed_limit_description, "
                        "speed_limit, vertical_angle, center_waypoint, center_waypoint_longitude, center_waypoint_latitude";

void createSource(Source& s)
{
  // Header and minimum altitude grid ====================
  s.table("tbl_header", "current_airac, effective_fromto");
  s.row("tbl_header", "current_airac='2613;effective_fromto=1224012127");
  QStringList mora;
  for(int i = 1; i <= 30; i++)
    mora.append(QString("mora%1").arg(i, 2, 10, QChar('0')));
  s.table("tbl_grid_mora", "starting_latitude, starting_longitude, " + mora.join(", "));
  QString moraRow("starting_latitude=50;starting_longitude=0");
  for(int i = 0; i < 30; i++)
    moraRow += ";" + mora.at(i) + "='" + (i == 1 ? QString("UNK") : QString("%1").arg(i + 10, 3, 10, QChar('0')));
  s.row("tbl_grid_mora", moraRow);

  // Airports ====================
  s.table("tbl_airports", "area_code, icao_code, airport_identifier, airport_identifier_3letter, airport_name, airport_ref_latitude, "
                          "airport_ref_longitude, elevation, transition_altitude, transition_level, longest_runway_surface_code, "
                          "iata_ata_designator");
  s.row("tbl_airports", "area_code=EUR;icao_code=ED;airport_identifier=AAAA;airport_name=FIRST INTL;airport_ref_latitude=50.0;"
                        "airport_ref_longitude=10.01;elevation=1200;transition_altitude=5000;transition_level=6000;"
                        "longest_runway_surface_code=S;iata_ata_designator=AAX");
  s.row("tbl_airports", "area_code=EUR;icao_code=ED;airport_identifier=BBBB;airport_identifier_3letter=B1B;airport_name=SECOND AFB;"
                        "airport_ref_latitude=51.0;airport_ref_longitude=12.0;elevation=300;longest_runway_surface_code=H");

  // 09/27 with displaced threshold at 27. 18R has no other end
  s.table("tbl_runways", "icao_code, airport_identifier, runway_identifier, runway_latitude, runway_longitude, runway_true_bearing, "
                         "landing_threshold_elevation, displaced_threshold_distance, runway_length, runway_width, llz_identifier");
  s.row("tbl_runways", "icao_code=ED;airport_identifier=AAAA;runway_identifier=RW09;runway_latitude=50.0;runway_longitude=10.0;"
                       "runway_true_bearing=90;landing_threshold_elevation=1200;displaced_threshold_distance=0;runway_length=6600;"
                       "runway_width=150;llz_identifier=IAA");
  s.row("tbl_runways", "icao_code=ED;airport_identifier=AAAA;runway_identifier=RW18R;runway_latitude=50.02;runway_longitude=10.0;"
                       "runway_true_bearing=180;landing_threshold_elevation=1100;displaced_threshold_distance=0;runway_length=3000;"
                       "runway_width=60");
  s.row("tbl_runways", "icao_code=ED;airport_identifier=AAAA;runway_identifier=RW27;runway_latitude=50.0;runway_longitude=10.0255;"
                       "runway_true_bearing=270;landing_threshold_elevation=1220;displaced_threshold_distance=600;runway_length=6600;"
                       "runway_width=150");
  s.row("tbl_runways", "icao_code=ED;airport_identifier=BBBB;runway_identifier=RW36;runway_latitude=51.0;runway_longitude=12.0;"
                       "runway_true_bearing=0;landing_threshold_elevation=300;displaced_threshold_distance=0;runway_length=5000;"
                       "runway_width=100");
  s.table("tbl_gate", "airport_identifier, gate_identifier, gate_latitude, gate_longitude");
  s.row("tbl_gate", "airport_identifier=AAAA;gate_identifier=A12;gate_latitude=50.001;gate_longitude=10.01");
  s.row("tbl_gate", "airport_identifier=AAAA;gate_identifier=B1;gate_latitude=50.002;gate_longitude=10.01");
  s.table("tbl_airport_communication", "airport_identifier, communication_type, communication_frequency, frequency_units, "
                                       "service_indicator, callsign");
  s.row("tbl_airport_communication", "airport_identifier=AAAA;communication_type=TWR;communication_frequency=118.705;"
                                     "frequency_units=C;callsign=FIRST TOWER");
  s.row("tbl_airport_communication", "airport_identifier=AAAA;communication_type=ATI;communication_frequency=127.5;"
                                     "frequency_units=V;callsign=FIRST ATIS");
  s.row("tbl_airport_communication", "airport_identifier=AAAA;communication_type=RDO;communication_frequency=5505;"
                                     "frequency_units=H;callsign=SHORT WAVE");

  // Navaids ====================
  s.table("tbl_vhfnavaids", "area_code, airport_identifier, icao_code, vor_identifier, vor_name, vor_frequency, navaid_class, "
                            "vor_latitude, vor_longitude, dme_ident, dme_latitude, dme_longitude, station_declination, dme_elevation, "
                            "range");
  const QString vor("area_code=EUR;icao_code=ED;vor_identifier=%1;vor_name=%1 NAME;navaid_class=%2;vor_frequency=%3;vor_latitude=50.%4;"
                    "vor_longitude=10.%4;dme_latitude=50.%4;dme_longitude=10.%4;station_declination=3;dme_elevation=%5;range=%6");
  s.row("tbl_vhfnavaids", vor.arg("VAA", "VDHW ").arg(113.1).arg(1).arg(500).arg(130));
  s.row("tbl_vhfnavaids", vor.arg("VTA", "VTLW ").arg(112.3).arg(2).arg(600).arg(40));
  s.row("tbl_vhfnavaids", vor.arg("VUN", "VDUW ").arg(114.5).arg(3).arg(700).arg(45));
  s.row("tbl_vhfnavaids", vor.arg("VOO", "V LW ").arg(115.0).arg(4).arg(0).arg(40));
  s.row("tbl_vhfnavaids", vor.arg("DME", " DTW ").arg(116.0).arg(5).arg(800).arg(25));
  s.row("tbl_vhfnavaids", vor.arg("TAC", " THW ").arg(117.0).arg(6).arg(900).arg(130));
  s.row("tbl_vhfnavaids", vor.arg("IAA", " ITW ").arg(110.3).arg(7).arg(1210).arg(18)); // Not a VOR but DME for ILS
  const char *ndbColumns = "area_code, airport_identifier, icao_code, ndb_identifier, ndb_name, ndb_frequency, navaid_class, "
                           "ndb_latitude, ndb_longitude";
  s.table("tbl_enroute_ndbnavaids", ndbColumns);
  s.table("tbl_terminal_ndbnavaids", ndbColumns);
  s.row("tbl_enroute_ndbnavaids", "area_code=EUR;icao_code=ED;ndb_identifier=NEN;ndb_name=ENROUTE;ndb_frequency=350.5;"
                                  "navaid_class=H HW ;ndb_latitude=50.5;ndb_longitude=11.5");
  s.row("tbl_terminal_ndbnavaids", "area_code=EUR;airport_identifier=AAAA;icao_code=ED;ndb_identifier=NTE;ndb_name=TERMINAL;"
                                   "ndb_frequency=401;navaid_class=H MW ;ndb_latitude=50.0;ndb_longitude=9.9");

  s.table("tbl_enroute_waypoints", "area_code, icao_code, waypoint_identifier, waypoint_name, waypoint_type, waypoint_usage, "
                                   "waypoint_latitude, waypoint_longitude");
  s.table("tbl_terminal_waypoints", "area_code, region_code, icao_code, waypoint_identifier, waypoint_name, waypoint_type, "
                                    "waypoint_latitude, waypoint_longitude");
  for(int i = 1; i <= 5; i++)
    s.row("tbl_enroute_waypoints", QString("area_code=EUR;icao_code=ED;waypoint_identifier=WPT%1;waypoint_name=POINT %1;waypoint_type=%2;"
                                           "waypoint_latitude=51.0;waypoint_longitude=1%1.0").arg(i).arg(i == 2 ? "I  " : "W  "));
  s.row("tbl_terminal_waypoints", "area_code=EUR;region_code=AAAA;icao_code=ED;waypoint_identifier=TERM1;waypoint_name=TERM1;"
                                  "waypoint_type=W  ;waypoint_latitude=50.0;waypoint_longitude=9.8");
  s.row("tbl_terminal_waypoints", "area_code=EUR;region_code=AAAA;icao_code=ED;waypoint_identifier=TERM2;waypoint_name=TERM2;"
                                  "waypoint_type=W  ;waypoint_latitude=50.0;waypoint_longitude=9.6");

  // ILS ====================
  s.table("tbl_localizers_glideslopes", "icao_code, airport_identifier, runway_identifier, llz_identifier, llz_frequency, "
                                        "ils_mls_gls_category, llz_latitude, llz_longitude, llz_bearing, llz_width, station_declination, "
                                        "gs_latitude, gs_longitude, gs_angle, gs_elevation");
  s.row("tbl_localizers_glideslopes", "icao_code=ED;airport_identifier=AAAA;runway_identifier=RW09;llz_identifier=IAA;"
                                      "llz_frequency=110.3;ils_mls_gls_category=2;llz_latitude=50.0;llz_longitude=10.03;llz_bearing=87;"
                                      "llz_width=4;station_declination=3;gs_latitude=50.001;gs_longitude=10.004;gs_angle=3.1;"
                                      "gs_elevation=1205");
  s.table("tbl_gls", "icao_code, airport_identifier, runway_identifier, gls_ref_path_identifier, gls_channel, magentic_variation, "
                     "gls_approach_slope, station_elevation, station_longitude, station_latitude, gls_approach_bearing");
  s.row("tbl_gls", "icao_code=ED;airport_identifier=AAAA;runway_identifier=RW27;gls_ref_path_identifier=G27A;gls_channel=21000;"
                   "magentic_variation=3;gls_approach_slope=3;station_elevation=1230;station_longitude=10.02;station_latitude=50.01;"
                   "gls_approach_bearing=267");
  s.table("tbl_pathpoints", "approach_procedure_ident, icao_code, approach_type_identifier, sbas_service_provider_identifier, "
                            "gnss_channel_number, glidepath_angle, ltp_ellipsoid_height, landing_threshold_longitude, "
                            "landing_threshold_latitude, flightpath_alignment_longitude, flightpath_alignment_latitude, "
                            "airport_identifier, runway_identifier");
  s.row("tbl_pathpoints", "approach_procedure_ident=R27;icao_code=ED;approach_type_identifier=LPV;sbas_service_provider_identifier=1;"
                          "gnss_channel_number=45678;glidepath_angle=3.2;ltp_ellipsoid_height=400;landing_threshold_longitude=10.0255;"
                          "landing_threshold_latitude=50.0;flightpath_alignment_longitude=10.0;flightpath_alignment_latitude=50.0;"
                          "airport_identifier=AAAA;runway_identifier=RW27");
  s.table("tbl_localizer_marker", "icao_code, airport_identifier, runway_identifier, llz_identifier, marker_type, marker_latitude, "
                                  "marker_longitude");
  for(const char *type : {"IM", "MM", "OM", "BM"})
    s.row("tbl_localizer_marker", QString("icao_code=ED;airport_identifier=AAAA;runway_identifier=RW09;llz_identifier=IAA;"
                                          "marker_type=L%1;marker_latitude=50.0;marker_longitude=9.9").arg(type));

  // Airways ====================
  s.table("tbl_enroute_airways", "route_identifier, seqno, icao_code, waypoint_identifier, waypoint_latitude, waypoint_longitude, "
                                 "waypoint_description_code, route_type, flightlevel, direction_restriction, minimum_altitude1, "
                                 "minimum_altitude2, maximum_altitude");
  const QString airway("route_identifier=%1;seqno=%2;icao_code=ED;waypoint_identifier=%3;waypoint_latitude=%4;waypoint_longitude=%5;"
                       "waypoint_description_code=%6;route_type=O;flightlevel=%7;direction_restriction=%8;minimum_altitude1=%9;"
                       "maximum_altitude=45000");
  s.row("tbl_enroute_airways", airway.arg("A1").arg(10).arg("WPT1").arg("51.0").arg("11.0").arg("E   ", "H", "F").arg(24500));
  s.row("tbl_enroute_airways", airway.arg("A1").arg(20).arg("WPT2").arg("51.0").arg("12.0").arg("E   ", "H", " ").arg(25500));
  s.row("tbl_enroute_airways", airway.arg("A1").arg(30).arg("WPT3").arg("51.0").arg("13.0").arg("EE  ", "H", " ").arg(26500));
  s.row("tbl_enroute_airways", airway.arg("A1").arg(40).arg("WPT4").arg("51.0").arg("14.0").arg("E   ", "L", "B").arg(5000));
  s.row("tbl_enroute_airways", airway.arg("A1").arg(50).arg("WPT5").arg("51.0").arg("15.0").arg("EE  ", "L", " ").arg(6000));
  s.row("tbl_enroute_airways", airway.arg("B2").arg(10).arg("VAA").arg("50.1").arg("10.1").arg("V   ", "B", " ").arg(3000));
  s.row("tbl_enroute_airways", airway.arg("B2").arg(20).arg("NEN").arg("50.5").arg("11.5").arg("NE  ", "B", " ").arg(3000));

  // Holdings and minimum sector altitude ====================
  s.table("tbl_holdings", "region_code, icao_code, waypoint_identifier, holding_name, waypoint_latitude, waypoint_longitude, "
                          "inbound_holding_course, turn_direction, leg_length, leg_time, minimum_altitude, maximum_altitude, holding_speed");
  const QString holding("region_code=%1;icao_code=ED;waypoint_identifier=%2;holding_name=%2 HOLD;waypoint_latitude=%3;waypoint_longitude=%4;"
                        "inbound_holding_course=123;turn_direction=%5;leg_time=1.5;minimum_altitude=4000;maximum_altitude=9000;"
                        "holding_speed=230");
  s.row("tbl_holdings", holding.arg("ENRT", "WPT1", "51.0", "11.0", "R"));
  s.row("tbl_holdings", holding.arg("AAAA", "VAA", "50.1", "10.1", "L"));
  s.row("tbl_holdings", holding.arg("AAAA", "VOO", "50.4", "10.4", "L"));
  s.row("tbl_holdings", holding.arg("AAAA", "NTE", "50.0", "9.9", "R"));
  QString msaColumns("icao_code, airport_identifier, msa_center, msa_center_latitude, msa_center_longitude, magnetic_true_indicator, "
                     "multiple_code, radius_limit");
  for(int i = 1; i <= 5; i++)
    msaColumns += QString(", sector_bearing_%1, sector_altitude_%1").arg(i);
  s.table("tbl_airport_msa", msaColumns);
  const QString msa("icao_code=ED;airport_identifier=AAAA;msa_center=%1;msa_center_latitude=%2;msa_center_longitude=%3;"
                    "magnetic_true_indicator=%4;multiple_code=%5;radius_limit=25;sector_bearing_1=90;sector_altitude_1=25;"
                    "sector_bearing_2=270;sector_altitude_2=41");
  s.row("tbl_airport_msa", msa.arg("VAA", "50.1", "10.1", "M", "A"));
  s.row("tbl_airport_msa", msa.arg("VOO", "50.4", "10.4", "M", "B"));
  s.row("tbl_airport_msa", msa.arg("NTE", "50.0", "9.9", "T", "C"));
  s.row("tbl_airport_msa", msa.arg("AAAA", "50.0", "10.01", "M", "D"));
  s.row("tbl_airport_msa", msa.arg("RW09", "50.0", "10.0", "M", "E"));

  // Airspaces ====================
  s.table("tbl_controlled_airspace", QString(AIRSPACE) + "controlled_airspace_name, airspace_type, airspace_classification");
  s.table("tbl_restrictive_airspace", QString(AIRSPACE) + "restrictive_airspace_name, restrictive_type, restrictive_airspace_designation");
  s.row("tbl_controlled_airspace", "controlled_airspace_name=CIRCLE;airspace_type=Z;airspace_classification=D;seqno=10;boundary_via=CE;"
                                   "arc_origin_latitude=50.0;arc_origin_longitude=10.0;arc_distance=5;multiple_code=A;time_code=H;"
                                   "lower_limit=GND;upper_limit=02500;unit_indicator_upper_limit=A");
  const QString corner("controlled_airspace_name=%1;airspace_type=%2;seqno=%3;boundary_via=%4;latitude=%5;longitude=%6;"
                       "lower_limit=FL100;unit_indicator_lower_limit=M;upper_limit=UNLTD");
  s.row("tbl_controlled_airspace", corner.arg("SQUARE", "M").arg(10).arg("G ", "50.0", "10.0"));
  s.row("tbl_controlled_airspace", corner.arg("SQUARE", "M").arg(20).arg("G ", "51.0", "10.0"));
  s.row("tbl_controlled_airspace", corner.arg("SQUARE", "M").arg(30).arg("G ", "51.0", "11.0"));
  s.row("tbl_controlled_airspace", corner.arg("SQUARE", "M").arg(40).arg("GE", "50.0", "11.0"));
  // Half circle to the north from west to east and back as straight line
  s.row("tbl_controlled_airspace", corner.arg("ARC", "W").arg(10).arg("R ", "50.0", "9.9") +
        ";arc_origin_latitude=50.0;arc_origin_longitude=10.0;arc_distance=3.86");
  s.row("tbl_controlled_airspace", corner.arg("ARC", "W").arg(20).arg("GE", "50.0", "10.1"));
  // Long rhumb line along a parallel
  s.row("tbl_controlled_airspace", corner.arg("RHUMB", "C").arg(10).arg("H ", "50.0", "0.0"));
  s.row("tbl_controlled_airspace", corner.arg("RHUMB", "C").arg(20).arg("G ", "50.0", "20.0"));
  s.row("tbl_controlled_airspace", corner.arg("RHUMB", "C").arg(30).arg("GE", "45.0", "10.0"));
  for(const QString& type : {"A", "C", "D", "M", "P", "R", "T", "W"})
    for(int i = 0; i < 3; i++)
      s.row("tbl_restrictive_airspace", QString("restrictive_airspace_name=AREA %1;restrictive_type=%1;restrictive_airspace_designation=%1-7;"
                                                "seqno=%2;boundary_via=G ;latitude=%3;longitude=%4;lower_limit=MSL;upper_limit=05000;"
                                                "unit_indicator_upper_limit=M").
            arg(type).arg(i * 10 + 10).arg(i == 1 ? "48.0" : "47.0").arg(i == 2 ? "9.0" : "8.0"));

  s.table("tbl_fir_uir", "area_code, fir_uir_identifier, fir_uir_indicator, fir_uir_name, seqno, boundary_via, fir_uir_latitude, "
                         "fir_uir_longitude, arc_origin_latitude, arc_origin_longitude, arc_distance, arc_bearing, fir_upper_limit, "
                         "uir_lower_limit, uir_upper_limit");
  const char *indicators[] = {"F", "U", "B"};
  for(int k = 0; k < 3; k++)
    for(int i = 0; i < 3; i++)
      s.row("tbl_fir_uir", QString("area_code=EUR;fir_uir_identifier=ED%1%1;fir_uir_indicator=%1;fir_uir_name=REGION %1;seqno=%2;"
                                   "boundary_via=G ;fir_uir_latitude=%3;fir_uir_longitude=%4;fir_upper_limit=FL245;uir_lower_limit=FL246;"
                                   "uir_upper_limit=UNLTD").
            arg(indicators[k]).arg(i * 10 + 10).arg(i == 1 ? "48.0" : "47.0").arg(i == 2 ? "9.0" : "8.0"));
  s.table("tbl_enroute_communication", "area_code, fir_rdo_ident, fir_uir_indicator, remote_name, communication_type, "
                                       "communication_frequency, frequency_units, service_indicator, callsign");
  for(int k = 0; k < 3; k++)
    for(const char *frequency : {"133.5", "132.25"})
      s.row("tbl_enroute_communication", QString("area_code=EUR;fir_rdo_ident=ED%1%1;fir_uir_indicator=%1;remote_name=CENTER %1;"
                                                 "communication_type=ACC;communication_frequency=%2;frequency_units=V;service_indicator=;"
                                                 "callsign=CENTER %1").arg(indicators[k]).arg(frequency));

  // Procedures ====================
  for(const char *name : {"tbl_iaps", "tbl_sids", "tbl_stars"})
    s.table(name, PROCEDURE);
  // ILS 09 with a transition using a DME arc and a missed approach with hold
  const QString leg("area_code=EUR;airport_identifier=AAAA;procedure_identifier=%1;route_type=%2;transition_identifier=%3;seqno=%4;"
                    "waypoint_identifier=%5;waypoint_icao_code=ED;waypoint_latitude=%6;waypoint_longitude=%7;"
                    "waypoint_description_code=%8;path_termination=%9;");
  s.row("tbl_iaps", leg.arg("I09", "A", "VAA").arg(10).arg("VAA", "50.1", "10.1", "V  A", "IF") + "magnetic_course=0;altitude1='05000;"
        "altitude_description=+");
  s.row("tbl_iaps", leg.arg("I09", "A", "VAA").arg(20).arg("TERM2", "50.0", "9.6", "EE B", "AF") + "magnetic_course=100;"
        "recommanded_navaid=VAA;recommanded_navaid_latitude=50.1;recommanded_navaid_longitude=10.1;theta=250.5;rho=12;turn_direction=L;"
        "altitude1='04000;altitude2='06000;altitude_description=B;speed_limit=210;speed_limit_description=-");
  s.row("tbl_iaps", leg.arg("I09", "I", "").arg(10).arg("TERM2", "50.0", "9.6", "E  I", "IF") + "magnetic_course=0;altitude1='04000;"
        "aircraft_category=C");
  s.row("tbl_iaps", leg.arg("I09", "I", "").arg(20).arg("TERM1", "50.0", "9.8", "E  F", "CF") + "magnetic_course=87;"
        "route_distance_holding_distance_time=7.7;altitude1=FL030;altitude_description=-;vertical_angle=-3;rnp=0.3");
  s.row("tbl_iaps", leg.arg("I09", "I", "").arg(30).arg("RW09", "50.0", "10.0", "GY M", "CF") + "magnetic_course=87;"
        "route_distance_holding_distance_time=7.7;altitude1='01250");
  s.row("tbl_iaps", leg.arg("I09", "I", "").arg(40).arg("NTE", "50.0", "9.9", "NYM ", "DF") + "magnetic_course=0;turn_direction=R");
  s.row("tbl_iaps", leg.arg("I09", "I", "").arg(50).arg("NTE", "50.0", "9.9", "NE H", "HM") + "magnetic_course=87;turn_direction=E;"
        "route_distance_holding_distance_time=1;distance_time=T");
  // Next procedure must not be a missed approach. Hold time and distance without indicator
  s.row("tbl_iaps", leg.arg("R27", "R", "").arg(10).arg("WPT1", "51.0", "11.0", "E  F", "IF") + "magnetic_course=0");
  s.row("tbl_iaps", leg.arg("R27", "R", "").arg(20).arg("WPT1", "51.0", "11.0", "E   ", "HF") + "magnetic_course=267;turn_direction=R;"
        "route_distance_holding_distance_time=4");
  s.row("tbl_iaps", leg.arg("R27", "R", "").arg(30).arg("RW27", "50.0", "10.0255", "GY M", "TF") + "magnetic_course=0");
  // Without area
  s.row("tbl_iaps", QString("area_code=CTL;airport_identifier=AAAA;procedure_identifier=S09;route_type=S;transition_identifier=;seqno=10"));

  // One common part, one runway and one transition
  s.row("tbl_sids", leg.arg("DEP1A", "4", "RW09").arg(10).arg("TERM1", "50.0", "9.8", "E   ", "CF") + "magnetic_course=87");
  s.row("tbl_sids", leg.arg("DEP1A", "4", "RW09").arg(20).arg("WPT1", "51.0", "11.0", "EE  ", "TF") + "magnetic_course=0");
  s.row("tbl_sids", leg.arg("DEP1A", "5", "").arg(10).arg("WPT1", "51.0", "11.0", "E   ", "IF") + "magnetic_course=0");
  s.row("tbl_sids", leg.arg("DEP1A", "5", "").arg(20).arg("WPT2", "51.0", "12.0", "EE  ", "TF") + "magnetic_course=0");
  s.row("tbl_sids", leg.arg("DEP1A", "6", "WPT3").arg(10).arg("WPT2", "51.0", "12.0", "E   ", "IF") + "magnetic_course=0");
  s.row("tbl_sids", leg.arg("DEP1A", "6", "WPT3").arg(20).arg("WPT3", "51.0", "13.0", "EE  ", "TF") + "magnetic_course=0");
  // Transition, common part and two runways
  s.row("tbl_stars", leg.arg("ARR1A", "1", "WPT3").arg(10).arg("WPT3", "51.0", "13.0", "E   ", "IF") + "magnetic_course=0");
  s.row("tbl_stars", leg.arg("ARR1A", "1", "WPT3").arg(20).arg("WPT2", "51.0", "12.0", "EE  ", "TF") + "magnetic_course=0");
  s.row("tbl_stars", leg.arg("ARR1A", "2", "").arg(10).arg("WPT2", "51.0", "12.0", "E   ", "IF") + "magnetic_course=0");
  s.row("tbl_stars", leg.arg("ARR1A", "2", "").arg(20).arg("WPT1", "51.0", "11.0", "EE  ", "TF") + "magnetic_course=0");
  for(const char *runway : {"RW09", "RW27"})
  {
    s.row("tbl_stars", leg.arg("ARR1A", "3", runway).arg(10).arg("WPT1", "51.0", "11.0", "E   ", "IF") + "magnetic_course=0");
    s.row("tbl_stars", leg.arg("ARR1A", "3", runway).arg(20).arg("TERM1", "50.0", "9.8", "EE  ", "TF") + "magnetic_course=0");
  }
}

} // namespace

class DfdTest : public QObject
{
  Q_OBJECT

private slots:
  void initTestCase()
  {
    try
    {
      compile();
    }
    catch(std::exception& e)
    {
      QFAIL(e.what());
    }
  }

  void metadata()
  {
    QCOMPARE(db->s("select airac_cycle from metadata"), "2613");
    QCOMPARE(db->s("select valid_through from metadata"), "1224012127");
    QCOMPARE(db->s("select title from scenery_area"), "Navigraph");
  }

  void mora()
  {
    atools::fs::common::MoraReader reader(**db);
    QVERIFY(reader.readFromTable());
    // Coordinates are the top left corner of the cell. Value is in hundreds of feet
    QCOMPARE(reader.getMoraFt(0, 51), 10);
    QCOMPARE(reader.getMoraFt(1, 51), int(atools::fs::common::MoraReader::UNKNOWN));
    QCOMPARE(reader.getMoraFt(29, 51), 39);
    QCOMPARE(reader.getMoraFt(30, 51), int(atools::fs::common::MoraReader::OCEAN));
    QCOMPARE(reader.getMoraFt(0, 50), int(atools::fs::common::MoraReader::OCEAN));
  }

  void airports()
  {
    QCOMPARE(db->list("select ident, iata, name, country, region, is_military, altitude, transition_altitude, transition_level "
                      "from airport order by airport_id"),
             QStringList({"AAAA|AAX|First Intl|EUR|ED|0|1200|5000|6000", "B1B|NULL|Second AFB|EUR|ED|1|300|NULL|NULL"}));
    QCOMPARE(db->list("select num_runways, num_runway_hard, num_runway_soft, num_runway_end_ils, longest_runway_length, "
                      "longest_runway_width, longest_runway_heading, num_parking_gate, num_com from airport "
                      "order by airport_id"),
             QStringList({"2|1|1|1|6600|150|90|2|3", "1|1|0|0|5000|100|0|0|0"}));
    KNOWN("Number of procedures is overwritten by each table in ProcedureWriter::finish()");
    QCOMPARE(db->i("select num_approach from airport where ident = 'AAAA'"), 3 + 3 + 4);
    QCOMPARE(db->list("select ident from airport_file order by ident"), QStringList({"AAAA", "B1B"}));
    NEAR(db->f("select mag_var from airport where ident = 'AAAA'"), 4., 1.5);
    // Rectangle includes all runways
    QCOMPARE(db->i("select count(1) from airport a join runway r on a.airport_id = r.airport_id "
                   "where min(r.primary_lonx, r.secondary_lonx) < a.left_lonx or max(r.primary_lonx, r.secondary_lonx) > a.right_lonx or "
                   "min(r.primary_laty, r.secondary_laty) < a.bottom_laty or max(r.primary_laty, r.secondary_laty) > a.top_laty"), 0);
  }

  void runways()
  {
    const QString ends("select p.name, s.name, r.length, r.width, r.heading, s.heading, r.altitude, p.offset_threshold, s.offset_threshold, "
                       "p.is_landing, s.is_landing, s.has_closed_markings, p.ils_ident from runway r "
                       "join runway_end p on p.runway_end_id = r.primary_end_id "
                       "join runway_end s on s.runway_end_id = r.secondary_end_id order by r.runway_id");
    // Runways without other end get one which is closed
    QCOMPARE(db->list(ends), QStringList({"09|27|6600|150|90|270|1210|0|600|1|1|0|IAA", "18R|36L|3000|60|180|0|1100|0|0|1|0|1|NULL",
                                          "36|18|5000|100|0|180|300|0|0|1|0|1|NULL"}));
    // End is moved by the displaced threshold
    NEAR(db->f("select primary_lonx from runway where runway_id = 1"), 10., 0.00001);
    NEAR(db->f("select secondary_lonx from runway where runway_id = 1"), 10.0255 + 0.00255, 0.00005);
    NEAR(db->f("select secondary_laty from runway where runway_id = 2"), 50.02 - 914.4 / 111195., 0.0001);
    QCOMPARE(db->i("select count(1) from start"), 6);
  }

  void parkingAndCom()
  {
    QCOMPARE(db->list("select name, number, has_jetway from parking order by name"), QStringList({"A12|-1|0", "B1|-1|0"}));
    QCOMPARE(db->list("select type, frequency, name from com order by type"),
             QStringList({"ATIS|127500|FIRST ATIS", "RDO|5505|SHORT WAVE", "T|118705|FIRST TOWER"}));
    QCOMPARE(db->list("select tower_frequency, atis_frequency, awos_frequency from airport order by airport_id"),
             QStringList({"118705|127500|NULL", "NULL|NULL|NULL"}));
  }

  void vor()
  {
    QCOMPARE(db->list("select ident, type, frequency, channel, range, dme_only, dme_altitude, mag_var from vor order by vor_id"),
             QStringList({"VAA|H|113100|NULL|130|0|500|3", "VTA|VTL|112300|70X|40|0|600|3", "VUN|L|114500|NULL|45|0|700|3",
                          "VOO|L|115000|NULL|40|0|NULL|3", "DME|T|116000|NULL|25|1|800|3", "TAC|TC|117000|117X|130|0|900|3"}));
  }

  void ndbAndWaypoint()
  {
    QCOMPARE(db->list("select n.ident, n.type, n.frequency, n.range, a.ident from ndb n left join airport a on a.airport_id = n.airport_id "
                      "order by n.ident"), QStringList({"NEN|H|35050|50|NULL", "NTE|MH|40100|25|AAAA"}));
    QCOMPARE(db->list("select w.ident, w.type, a.ident from waypoint w left join airport a on a.airport_id = w.airport_id "
                      "where w.type like 'W%' order by w.ident"),
             QStringList({"TERM1|WN|AAAA", "TERM2|WN|AAAA", "WPT1|WN|NULL", "WPT2|WU|NULL", "WPT3|WN|NULL", "WPT4|WN|NULL", "WPT5|WN|NULL"}));
    // Only for airways and procedures
    QCOMPARE(db->list("select ident, type, artificial from waypoint where type not like 'W%' order by ident"),
             QStringList({"NEN|N|1", "NTE|N|2", "VAA|V|1"}));
    NEAR(db->f("select mag_var from waypoint where ident = 'WPT1'"), 4., 1.5);
    QCOMPARE(db->list("select type, heading, altitude from marker order by marker_id"),
             QStringList({"INNER|90|1200", "MIDDLE|90|1200", "OUTER|90|1200", "BACKCOURSE|90|1200"}));
  }

  void ils()
  {
    QCOMPARE(db->list("select i.ident, i.type, i.frequency, round(i.gs_pitch, 2), round(i.loc_heading), i.loc_runway_name, e.name, i.dme_altitude, "
                      "i.perf_indicator, i.provider from ils i left join runway_end e on e.runway_end_id = i.loc_runway_end_id "
                      "order by i.ident"),
             QStringList({"G27A|G|21000|3|270|27|27|NULL|NULL|NULL", "IAA|2|110300|3.1|90|09|09|1210|NULL|NULL",
                          "R27|T|45678|3.2|270|27|27|NULL|LPV|EGNOS"}));
    // Beam points against the heading, away from the runway
    NEAR(db->f("select end_mid_laty from ils where ident = 'IAA'"), 50., 0.02);
    QVERIFY(db->f("select end_mid_lonx from ils where ident = 'IAA'") < 9.9);
    QVERIFY(db->f("select end_mid_lonx from ils where ident = 'G27A'") > 10.1);
    QVERIFY(db->f("select abs(end1_laty - end2_laty) from ils where ident = 'IAA'") > 0.01);
  }

  void airways()
  {
    QCOMPARE(db->list("select a.airway_name, a.airway_type, a.route_type, a.airway_fragment_no, a.sequence_no, f.ident, t.ident, a.direction, "
                      "a.minimum_altitude, a.maximum_altitude from airway a join waypoint f on f.waypoint_id = a.from_waypoint_id "
                      "join waypoint t on t.waypoint_id = a.to_waypoint_id order by a.airway_id"),
             QStringList({"A1|J|O|1|1|WPT1|WPT2|F|24500|45000", "A1|J|O|1|2|WPT2|WPT3|N|25500|45000", "A1|V|O|2|1|WPT4|WPT5|B|5000|45000",
                          "B2|B|O|1|1|VAA|NEN|N|3000|45000"}));
    QCOMPARE(db->list("select round(left_lonx, 3), round(top_laty, 3), round(right_lonx, 3), round(bottom_laty, 3) from airway where airway_name = 'B2'"),
             QStringList({"10.1|50.5|11.5|50.1"}));
  }

  void holdings()
  {
    QCOMPARE(db->list("select h.nav_ident, h.nav_type, h.vor_type, h.vor_dme_only, h.vor_has_dme, h.airport_ident, a.ident, h.course, "
                      "h.turn_direction, h.leg_time, h.minimum_altitude, h.speed_limit from holding h "
                      "left join airport a on a.airport_id = h.airport_id order by h.holding_id"),
             QStringList({"WPT1|W|NULL|NULL|NULL|NULL|NULL|123|R|1.5|4000|230", "VAA|V|H|0|1|AAAA|AAAA|123|L|1.5|4000|230",
                          "VOO|V|L|0|0|AAAA|AAAA|123|L|1.5|4000|230", "NTE|N|NULL|NULL|NULL|AAAA|AAAA|123|R|1.5|4000|230"}));
  }

  void msa()
  {
    QCOMPARE(db->list("select multiple_code, nav_type, nav_ident, airport_ident, radius, true_bearing from airport_msa order by multiple_code"),
             QStringList({"A|V|VAA|AAAA|25|0", "B|V|VOO|AAAA|25|0", "C|N|NTE|AAAA|25|1", "D|A|AAAA|AAAA|25|0", "E|R|09|AAAA|25|0"}));
    QCOMPARE(db->i("select count(1) from airport_msa where geometry is null or right_lonx <= left_lonx or top_laty <= bottom_laty"), 0);
    KNOWN("VOR type is read as a number in DfdCompiler::writeAirportMsa()");
    QCOMPARE(db->s("select vor_type from airport_msa where nav_ident = 'VAA'"), "H");
    KNOWN("Flag for DME is inverted in DfdCompiler::writeAirportMsa()");
    QCOMPARE(db->i("select vor_has_dme from airport_msa where nav_ident = 'VAA'"), 1);
    KNOWN("Flag for DME is inverted in DfdCompiler::writeAirportMsa()");
    QCOMPARE(db->i("select vor_has_dme from airport_msa where nav_ident = 'VOO'"), 0);
  }

  void airspaces()
  {
    const QString query("select name, type, min_altitude_type, min_altitude, max_altitude_type, max_altitude from boundary where %1 "
                        "order by boundary_id");
    QCOMPARE(db->list(query.arg("name in ('CIRCLE', 'SQUARE', 'RHUMB') or name like 'ARC%'")),
             QStringList({"CIRCLE|CD|AGL|0|AGL|2500", "SQUARE|T|MSL|10000|UL|100000", "ARC (TCA)|GCA|MSL|10000|UL|100000",
                          "RHUMB|C|MSL|10000|UL|100000"}));
    QCOMPARE(db->list("select multiple_code, time_code from boundary where name = 'CIRCLE'"), QStringList({"A|H"}));
    QCOMPARE(db->list("select type, restrictive_type, restrictive_designation, min_altitude_type, min_altitude, max_altitude_type, "
                      "max_altitude from boundary where name like 'AREA%' order by boundary_id"),
             QStringList({"AL|A|A-7|MSL|0|MSL|5000", "CN|C|C-7|MSL|0|MSL|5000", "DA|D|D-7|MSL|0|MSL|5000", "M|M|M-7|MSL|0|MSL|5000",
                          "P|P|P-7|MSL|0|MSL|5000", "R|R|R-7|MSL|0|MSL|5000", "TR|T|T-7|MSL|0|MSL|5000", "W|W|W-7|MSL|0|MSL|5000"}));
  }

  void airspaceGeometry_data()
  {
    QTest::addColumn<double>("west");
    QTest::addColumn<double>("north");
    QTest::addColumn<double>("east");
    QTest::addColumn<double>("south");
    const double lat = 5. / 60., lon = lat / std::cos(50. * M_PI / 180.);
    QTest::newRow("CIRCLE") << 10. - lon << 50. + lat << 10. + lon << 50. - lat;
    QTest::newRow("SQUARE") << 10. << 51. << 11. << 50.;
    QTest::newRow("ARC (TCA)") << 9.9 << 50.0643 << 10.1 << 50.;
    QTest::newRow("RHUMB") << 0. << 50. << 20. << 45.;
  }

  void airspaceGeometry()
  {
    QFETCH(double, west);
    QFETCH(double, north);
    QFETCH(double, east);
    QFETCH(double, south);
    const QString where(QString(" from boundary where name = '%1'").arg(QTest::currentDataTag()));
    NEAR(db->f("select min_lonx" + where), west, 0.002);
    NEAR(db->f("select max_laty" + where), north, 0.002);
    NEAR(db->f("select max_lonx" + where), east, 0.002);
    NEAR(db->f("select min_laty" + where), south, 0.002);
    // Rhumb line needs points between
    if(QString(QTest::currentDataTag()) == "RHUMB")
      QVERIFY(db->i("select length(geometry)" + where) > 10 * 8);
    if(QString(QTest::currentDataTag()) == "SQUARE")
      QCOMPARE(db->i("select length(geometry)" + where), 4 + 4 * 8);
  }

  void flightInformationRegions()
  {
    // Two for each region. Old type for center and new type for FIR and UIR
    QCOMPARE(db->list("select name, type, min_altitude, max_altitude, com_type, com_frequency, com_name from boundary "
                      "where name like 'REGION%' order by name, type"),
             QStringList({"REGION B|FIR|0|24500|CTR|132250|CENTER B", "REGION B|UIR|24600|100000|CTR|132250|CENTER B",
                          "REGION B (FIR)|C|0|24500|CTR|132250|CENTER B", "REGION B (UIR)|C|24600|100000|CTR|132250|CENTER B",
                          "REGION F|FIR|0|24500|CTR|132250|CENTER F", "REGION F (FIR)|C|0|24500|CTR|132250|CENTER F",
                          "REGION U|UIR|24600|100000|CTR|132250|CENTER U", "REGION U (UIR)|C|24600|100000|CTR|132250|CENTER U"}));
  }

  void approaches()
  {
    QCOMPARE(db->list("select a.arinc_name, a.type, a.runway_name, a.fix_ident, a.fix_type, a.has_rnp, a.aircraft_category, a.has_gps_overlay "
                      "from approach a where suffix is null or suffix not in ('A', 'D') order by a.approach_id"),
             QStringList({"I09|ILS|09|TERM1|W|1|C|0", "R27|RNAV|27|WPT1|W|NULL|NULL|0"}));
    // Navigraph runways are linked too
    QCOMPARE(db->s("select e.name from approach a join runway_end e on e.runway_end_id = a.runway_end_id where a.arinc_name = 'I09'"), "09");
    QCOMPARE(db->list("select l.fix_ident, l.type, l.is_missed, l.is_flyover, l.course, round(l.distance, 2), l.time, l.alt_descriptor, l.altitude1, "
                      "l.turn_direction, l.vertical_angle, l.fix_type from approach_leg l join approach a on a.approach_id = l.approach_id "
                      "where a.arinc_name = 'I09' order by l.approach_leg_id"),
             QStringList({"TERM2|IF|0|0|0|0|0|A|4000|NULL|NULL|W", "TERM1|CF|0|0|87|7.7|0|-|3000|NULL|-3|W",
                          "RW09|CF|0|0|87|7.7|0|A|1250|NULL|NULL|R", "NTE|DF|1|1|0|0|0|A|0|R|NULL|N",
                          "NTE|HM|1|0|87|0|1|A|0|B|NULL|N"}));
    // Distance is used if time is too long for a hold
    QCOMPARE(db->list("select l.fix_ident, l.type, l.is_missed, l.distance, l.time from approach_leg l "
                      "join approach a on a.approach_id = l.approach_id where a.arinc_name = 'R27' order by l.approach_leg_id"),
             QStringList({"WPT1|IF|0|0|0", "WPT1|HF|0|4|0", "RW27|TF|0|0|0"}));
  }

  void transitions()
  {
    QCOMPARE(db->list("select t.type, t.fix_ident, t.fix_type, t.dme_ident, t.dme_radial, t.dme_distance, a.arinc_name from transition t "
                      "join approach a on a.approach_id = t.approach_id where a.arinc_name = 'I09'"),
             QStringList({"D|VAA|V|VAA|250.5|12|I09"}));
    QCOMPARE(db->list("select l.fix_ident, l.type, l.alt_descriptor, l.altitude1, l.altitude2, l.speed_limit, l.speed_limit_type, "
                      "l.recommended_fix_ident, l.recommended_fix_type, l.theta, l.rho, l.turn_direction from transition_leg l "
                      "join transition t on t.transition_id = l.transition_id where t.fix_ident = 'VAA' order by l.transition_leg_id"),
             QStringList({"VAA|IF|+|5000|0|NULL|NULL|NULL|NULL|NULL|NULL|NULL",
                          "TERM2|AF|B|4000|6000|210|-|VAA|V|250.5|12|L"}));
  }

  void sidAndStar()
  {
    const QString legs("select a.suffix, a.runway_name, a.fix_ident, group_concat(l.fix_ident, ' ') from approach a "
                       "join (select * from approach_leg order by approach_leg_id) l on l.approach_id = a.approach_id "
                       "where a.suffix in ('A', 'D') group by a.approach_id order by a.approach_id");
    // Parts are joined without repeating the first waypoint. STAR is written for each runway
    QCOMPARE(db->list(legs), QStringList({"D|09|DEP1A|TERM1 WPT1 WPT2", "A|09|ARR1A|WPT2 WPT1 TERM1", "A|27|ARR1A|WPT2 WPT1 TERM1"}));
    QCOMPARE(db->list("select a.suffix, a.runway_name, t.fix_ident, group_concat(l.fix_ident, ' ') from transition t "
                      "join approach a on a.approach_id = t.approach_id "
                      "join (select * from transition_leg order by transition_leg_id) l on l.transition_id = t.transition_id "
                      "where a.suffix in ('A', 'D') group by t.transition_id order by t.transition_id"),
             QStringList({"D|09|WPT3|WPT2 WPT3", "A|09|WPT3|WPT3 WPT2", "A|27|WPT3|WPT3 WPT2"}));
  }

private:
  void compile()
  {
    QVERIFY(dir.isValid());
    QString file = dir.filePath("source.sqlite");
    {
      Source source(file);
      createSource(source);
      source.db->commit();
      // Mistakes in the test data must not be hidden
      for(const QString& table : source.tables)
        QVERIFY2(source.db.i("select count(1) from " + table) > 0, qPrintable(table));
    }
    db.reset(new Db(dir.filePath("result.sqlite")));

    atools::fs::NavDatabaseOptions options;
    options.setSimulatorType(atools::fs::FsPaths::NAVIGRAPH);
    options.setSourceDatabase(file);
    options.setDeduplicate(true);
    options.setCallDefaultCallback(false);
    options.setProgressCallback([](const atools::fs::NavDatabaseProgress&) { return false; });
    atools::fs::NavDatabaseErrors errors;
    atools::fs::NavDatabase nav(options, **db, &errors, "test");
    QCOMPARE(int(nav.compileDatabase()), int(atools::fs::COMPILE_NONE));
    QCOMPARE(errors.getTotalErrors(), 0);
  }

  QTemporaryDir dir;
  QScopedPointer<Db> db;
};

int runDfdTest(int argc, char **argv)
{
  DfdTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "dfdtest.moc"
