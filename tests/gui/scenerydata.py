"""Creates small flight simulator folders and all expected results for the scenario "scenery".

Used by run_guitest.py. The simulators contain only invented airports and navaids. Each check consists of a query for the
loaded scenery library and the expected rows, which are calculated here from the same input using own formulas.
"""
import json
import math
from pathlib import Path

FEET = 1 / 0.3048
CYCLE = "2401"
HEADER = f"I\n1200 Version - data cycle {CYCLE}, build 20240101, metadata TEST. Copyright (c) Test\n\n"
RUNWAY_LENGTH_TOLERANCE = 15  # Feet. The coordinates are 32 bit values


def near(value: float, tolerance: float) -> dict:
    """Number which can differ by tolerance"""
    return {"value": value, "tolerance": tolerance}


def distance_feet(lonx1, laty1, lonx2, laty2) -> float:
    """Great circle distance"""
    lon1, lat1, lon2, lat2 = (math.radians(x) for x in (lonx1, laty1, lonx2, laty2))
    a = math.sin((lat2 - lat1) / 2) ** 2 + math.cos(lat1) * math.cos(lat2) * math.sin((lon2 - lon1) / 2) ** 2
    return 2 * 6371000 * math.asin(math.sqrt(a)) * FEET


def course(lonx1, laty1, lonx2, laty2) -> float:
    lon1, lat1, lon2, lat2 = (math.radians(x) for x in (lonx1, laty1, lonx2, laty2))
    y = math.sin(lon2 - lon1) * math.cos(lat2)
    x = math.cos(lat1) * math.sin(lat2) - math.sin(lat1) * math.cos(lat2) * math.cos(lon2 - lon1)
    return math.degrees(math.atan2(y, x)) % 360


def write(path: Path, text: str):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")


class Checks:
    """Collects queries and expected rows for one simulator"""

    def __init__(self):
        self.checks = []

    def add(self, name: str, sql: str, *rows, bug: str = ""):
        self.checks.append({"name": name, "sql": sql, "rows": [list(row) for row in rows], "bug": bug})


# X-Plane ================================================================================================================

# Runway ends of TXAA: name, latitude and longitude
RW09, RW27 = ("09", 50.0, 10.0), ("27", 50.0, 10.04)
RW18, RW36 = ("18", 50.01, 10.02), ("36", 49.995, 10.02)


def runway(width, surface, shoulder, smoothness, center, edge, end1, end2, details1="0 0 0 0 0 0", details2="0 0 0 0 0 0") -> str:
    """Land runway. Details are displaced threshold, blast pad, markings, approach lights, touchdown lights and REIL"""
    return (f"100 {width} {surface} {shoulder} {smoothness} {center} {edge} 1 "
            f"{end1[0]} {end1[1]:.8f} {end1[2]:.8f} {details1} {end2[0]} {end2[1]:.8f} {end2[2]:.8f} {details2}\n")


def airport_alpha() -> str:
    """Large airport having everything"""
    return ("1 1200 0 0 TXAA ALPHA TEST AIRPORT\n"
            "1302 city Alphatown\n1302 country DEU Germany\n1302 region_code ED\n1302 icao_code TXAA\n1302 iata_code ALP\n"
            "1302 faa_code FAL\n1302 local_code LAL\n1302 transition_alt 5000\n1302 transition_level FL060\n1302 gui_label 3D\n"
            "1302 datum_lat 50.001\n1302 datum_lon 10.021\n"
            + runway(45, 1, 2, 0.25, 1, 3, RW09, RW27, "100 60 3 2 1 1", "0 0 3 8 0 0")
            + runway(30, 3, 0, 0.5, 0, 0, RW18, RW36, "0 0 1 0 0 0", "50 0 1 0 0 0")
            + "102 H1 50.00500000 10.01000000 45 20 25 2 0 0 0.25 0\n"
            "110 1 0.25 0 Main apron\n111 50.002 10.010\n111 50.002 10.015\n111 50.004 10.015\n113 50.004 10.010\n"
            "14 50.006 10.025 100 0 Tower\n"
            "21 50.0005 10.003 2 90.0 3.00 09 PAPI-4L\n"
            "1201 50.001 10.005 both 1 A1\n1201 50.001 10.035 both 2 A2\n1201 50.0 10.0 both 3 R1\n"
            "1202 1 2 twoway taxiway_E A\n1202 1 3 twoway runway 09/27\n1202 2 3 twoway taxiway_E TAXIWAY\n"
            "1300 50.003 10.012 90.0 gate heavy|jets Gate A 1\n1301 E airline dlh baw\n"
            "1300 50.003 10.013 180.0 tie_down props GA Ramp 2\n1301 A general_aviation\n"
            "1300 50.003 10.014 270.0 misc jets Cargo 3\n1301 D cargo\n"
            "1300 50.004 10.014 0.0 tie_down heavy Big GA 4\n1301 E general_aviation\n"
            "1300 50.004 10.013 0.0 misc fighters Military 5\n1301 B military\n"
            "1300 50.004 10.012 0.0 misc props Fuel station\n1301 A none\n"
            "1050 126255 ATIS\n1053 121700 Ground\n1054 118605 Alpha Tower\n1055 119000 Approach\n1056 120000 Departure\n"
            "1052 121900 Delivery\n1051 122800 Unicom\n\n")


def airport_bravo(name: str, altitude: int) -> str:
    return (f"1 {altitude} 0 0 TXBB {name}\n"
            + runway(20, 4, 0, 0.25, 0, 0, ("04", 50.5, 11.0), ("22", 50.51, 11.015)) + "\n")


# Seaplane base having a runway 01/19, heliport, closed and military airport. Old frequencies having only two digits.
AIRPORT_WATER = ("16 0 0 0 TXCC Charlie Seaplane Base\n101 60 1 01 51.00000000 11.00000000 19 51.01500000 11.00500000\n"
                 "54 11860 TWR\n\n")
AIRPORT_HELI = "17 330 0 0 TXHH [H] Hotel Clinic\n102 H1 51.20000000 11.20000000 90 15 15 1 0 0 0.25 0\n\n"
AIRPORT_CLOSED = "1 100 0 0 TXXX [X] Closed Field\n" + runway(20, 5, 0, 0.25, 0, 0, ("09", 51.4, 11.4), ("27", 51.4, 11.41)) + "\n"
AIRPORT_MILITARY = "1 200 0 0 TXMM Mike AFB\n" + runway(40, 2, 1, 0.25, 0, 2, ("12", 51.6, 11.6), ("30", 51.59, 11.63)) + "\n"

FIXES = {"FIXAA": (50.2, 10.5), "FIXBB": (50.4, 11.0), "FIXCC": (50.6, 11.5), "FIXDD": (50.8, 12.0)}
TERMINAL_FIXES = {"DEP01": (50.0, 10.1), "DEP02": (50.1, 10.2), "IAF27": (50.05, 10.4), "FAF27": (50.0, 10.2),
                  "ARR01": (50.3, 10.3), "ARR02": (50.1, 9.9), "MIS01": (50.0, 9.8)}


def cifp(row: str, sequence: int, route_type: str, ident: str, transition: str, fix: str, path: str, *, section="PC", description="    ",
         turn="", rnp="", navaid="", navaid_section="  ", theta="", rho="", mag_course="", length="", alt_type="", alt1="", alt2="",
         speed_type="", speed="", angle="", center="", center_section="  ", gps="") -> str:
    region, navaid_region, center_region = ("ED" if x else "" for x in (fix, navaid, center))
    fields = [f"{row}:{sequence:03}", route_type, ident, transition, fix, region, section[0] if fix else " ",
              section[1] if fix else " ", description, turn, rnp, path, "", navaid, navaid_region, navaid_section[0], navaid_section[1],
              "", theta, rho, mag_course, length, alt_type, alt1, alt2, "", speed_type, speed, angle, "", center, center_region,
              center_section[0], center_section[1], "", gps, "", ""]
    assert len(fields) == 38
    return ",".join(fields) + ";\n"


def procedures() -> str:
    """SIDs, STARs and approaches of TXAA. Altitudes in feet, course, distance and time multiplied by 10"""
    text = ""
    # SID with a transition for two runways and a common route
    text += cifp("SID", 10, "4", "DEPA1A", "RW09", "", "CA", mag_course="0900", alt_type="+", alt1="01700")
    text += cifp("SID", 20, "4", "DEPA1A", "RW09", "DEP01", "CF", description="EY  ", mag_course="0900", length="0050", alt_type="+",
                 alt1="03000", speed_type="-", speed="210", navaid="ALF", navaid_section="D ", theta="0950", rho="0043")
    text += cifp("SID", 10, "4", "DEPA1A", "RW27", "DEP02", "DF", description="E   ", turn="R", rnp="010", alt_type="B", alt1="FL100",
                 alt2="05000")
    text += cifp("SID", 10, "5", "DEPA1A", "ALL", "DEP01", "IF", description="E   ")
    text += cifp("SID", 20, "5", "DEPA1A", "ALL", "DEP02", "TF", description="EE  ", rnp="013")
    text += cifp("SID", 10, "6", "DEPA1A", "FIXAA", "DEP02", "IF", description="E   ")
    text += cifp("SID", 20, "6", "DEPA1A", "FIXAA", "FIXAA", "TF", section="EA", description="EE  ")
    # STAR with a transition
    text += cifp("STAR", 10, "4", "ARRB2", "FIXBB", "FIXBB", "IF", section="EA", description="E   ")
    text += cifp("STAR", 20, "4", "ARRB2", "FIXBB", "ARR01", "TF", description="EE  ")
    text += cifp("STAR", 10, "5", "ARRB2", "RW27", "ARR01", "IF", description="E   ")
    text += cifp("STAR", 20, "5", "ARRB2", "RW27", "ARR02", "TF", description="E   ", alt_type="-", alt1="08000")
    text += cifp("STAR", 30, "5", "ARRB2", "RW27", "IAF27", "HM", description="EE H", turn="L", mag_course="2700", length="T010")
    # Flight management system STAR which has other letters
    text += cifp("STAR", 10, "F", "FMSC3", "FIXCC", "FIXCC", "IF", section="EA", description="E   ")
    text += cifp("STAR", 20, "F", "FMSC3", "FIXCC", "ARR01", "TF", description="EE  ")
    text += cifp("STAR", 10, "M", "FMSC3", "ALL", "ARR01", "IF", description="E   ")
    text += cifp("STAR", 20, "M", "FMSC3", "ALL", "ARR02", "TF", description="EE  ")
    # ILS 27 with a transition and a missed approach
    text += cifp("APPCH", 10, "A", "I27", "IAF27", "IAF27", "IF", description="E  A", alt_type="+", alt1="04000")
    text += cifp("APPCH", 20, "A", "I27", "IAF27", "FAF27", "AF", description="E  B", turn="R", navaid="ALF", navaid_section="D ",
                 theta="0800", rho="0085", mag_course="0600")
    text += cifp("APPCH", 10, "I", "I27", "", "FAF27", "IF", description="E  F", alt_type="G", alt1="03000", alt2="02990", gps="0")
    text += cifp("APPCH", 20, "I", "I27", "", "RW27", "CF", section="PG", description="GY M", mag_course="2700", length="0062",
                 alt1="01250", angle="-300", navaid="IALF", navaid_section="PI", gps="0")
    text += cifp("APPCH", 30, "I", "I27", "", "MIS01", "DF", description="E M ", alt_type="C", alt2="05000", gps="0")
    text += cifp("APPCH", 40, "I", "I27", "", "MIS01", "HF", description="EE  ", turn="R", mag_course="0900", length="0040", gps="0")
    # NDB approach not having any vertical angle or final approach fix. Use as overlay is allowed.
    text += cifp("APPCH", 10, "N", "N09-A", "", "NAL", "IF", section="PN", description="N   ", gps="1")
    text += cifp("APPCH", 20, "N", "N09-A", "", "RW09", "CF", section="PG", description="G  M", mag_course="0900", length="0030", gps="1")
    return text


AIRSPACES = """* Comment
AC D
AN ALPHA CTR * not a comment
AH 2500 ft MSL
AL SFC
DP 50:06:00 N 009:54:00 E
DP 50:06:00 N 010:12:00 E
DP 49:54:00 N 010:12:00 E
DP 49:54:00 N 009:54:00 E

AC R
AN ED-R 99
AH FL195
AL 1000 AGL
V X=51:00:00 N 010:00:00 E
DC 6
"""
AIRSPACES_OTHER = """AC Q
AN Danger other
AH UNL
AL 900 ft MSL
DP 52:00:00 N 010:00:00 E
DP 52:00:00 N 010:30:00 E
DP 52:30:00 N 010:30:00 E

AC P
AN Metric
AH 2000 M MSL
AL 300 M AGL
DP 53:00:00 N 010:00:00 E
DP 53:00:00 N 010:30:00 E
DP 53:30:00 N 010:30:00 E
"""


def navaids(alpha_ils: tuple) -> str:
    laty, lonx = alpha_ils
    return HEADER + (
        "2 50.10000000 10.05000000 0 350 25 0.0 NAL TXAA ED ALPHA NDB\n"
        "2 50.70000000 12.10000000 0 415 75 0.0 NEN ENRT ED ENROUTE LOW NDB\n"
        "3 50.00200000 10.02200000 1210 11230 25 2.500 ALF TXAA ED ALPHA VOR/DME\n"
        "3 50.90000000 12.50000000 900 11570 130 -3.000 VTC ENRT ED CENTRAL VORTAC\n"
        "3 50.95000000 12.90000000 0 10860 40 1.000 VOL ENRT ED LONELY HILL VOR\n"
        # Magnetic course 267.5 and true course 270
        f"4 {laty:.8f} {lonx:.8f} 1200 11030 18 {267 * 360 + 270.0:.3f} IALF TXAA ED 27 ILS-cat-II\n"
        "5 49.99400000 10.02000000 1200 10950 18 180.000 LALF TXAA ED 18 LOC\n"
        "6 50.00100000 10.03700000 1205 11030 10 300270.000 IALF TXAA ED 27 GS\n"
        "7 50.00000000 10.13000000 1100 0 0 270.000 ---- TXAA ED 27 OM\n"
        "8 50.00000000 10.05500000 1150 0 0 270.000 ---- TXAA ED 27 MM\n"
        "9 50.00000000 10.04500000 1190 0 0 270.000 ---- TXAA ED 27 IM\n"
        "12 50.00110000 10.03710000 1207 11030 25 0.000 IALF TXAA ED ALPHA DME-ILS\n"
        "12 50.00200000 10.02200000 1210 11230 25 0.000 ALF TXAA ED ALPHA DME\n"
        "13 51.10000000 12.20000000 1500 11380 40 0.000 DON ENRT ED STAND ALONE DME\n"
        "14 50.00000000 9.99900000 1200 43210 0.0 90.000 W09A TXAA ED 09 LPV\n"
        "16 50.00000000 10.00000000 1200 43210 50.0 350090.000 W09A TXAA ED 09 WAAS\n"
        "99\n")


def create_xplane(folder: Path, version: int) -> dict:
    """Create X-Plane folder and return checks"""
    checks = Checks()
    default, custom = folder / "Resources/default data", folder / "Custom Data"

    # Airports ==========================================================
    addon = folder / "Custom Scenery"
    header = "I\n1200 Version\n\n"
    airports = [airport_alpha(), airport_bravo("Bravo default", 500), AIRPORT_WATER, AIRPORT_HELI, AIRPORT_CLOSED, AIRPORT_MILITARY]
    if version == 12:
        write(folder / "Global Scenery/Global Airports/Earth nav data/apt.dat", header + "".join(airports) + "99\n")
    else:
        write(addon / "Global Airports/Earth nav data/apt.dat", header + "".join(airports[:2]) + "99\n")
        # Default for Alpha has to be ignored
        write(folder / "Resources/default scenery/default apt dat/Earth nav data/apt.dat",
              header + airport_alpha().replace("ALPHA TEST", "WRONG") + "".join(airports[2:]) + "99\n")
    write(addon / "Bravo Addon/Earth nav data/apt.dat", header + airport_bravo("Bravo addon", 555) + "99\n")
    write(addon / "Disabled/Earth nav data/apt.dat", header + airport_bravo("Disabled", 1).replace("TXBB", "TXDD") + "99\n")
    write(addon / "scenery_packs.ini", "I\n1000 Version\nSCENERY\n\nSCENERY_PACK Custom Scenery/Bravo Addon/\n"
          "SCENERY_PACK_DISABLED Custom Scenery/Disabled/\n"
          + ("SCENERY_PACK *GLOBAL_AIRPORTS*\n" if version == 12 else "SCENERY_PACK Custom Scenery/Global Airports/\n"))

    # Navaids ==========================================================
    write(default / "earth_nav.dat", navaids((50.0, 9.995)))
    # Corrected position of the localizer
    write(folder / ("Global Scenery" if version == 12 else "Custom Scenery") / "Global Airports/Earth nav data/earth_nav.dat",
          navaids((50.0, 9.990)).split("5 49.99")[0] + "6 50.00100000 10.03700000 1205 11030 10 300270.000 IALF TXAA ED 27 GS\n"
          "12 50.00110000 10.03710000 1207 11030 25 0.000 IALF TXAA ED ALPHA DME-ILS\n99\n")
    write(custom / "user_nav.dat", HEADER + "3 52.00000000 13.00000000 0 11000 130 0.000 USV ENRT ED MY OWN VOR\n99\n")

    # Waypoint type 82 is "R"
    write(default / "earth_fix.dat", HEADER + "".join(f"{laty:.8f} {lonx:.8f} {ident} ENRT ED 82 Name of {ident}\n"
                                                      for ident, (laty, lonx) in FIXES.items())
          + "".join(f"{laty:.8f} {lonx:.8f} {ident} TXAA ED 16963\n" for ident, (laty, lonx) in TERMINAL_FIXES.items()) + "99\n")
    write(custom / "user_fix.dat", HEADER + "52.50000000 13.50000000 MYFIX ENRT ZZ\n99\n")

    # Y1: FIXAA - FIXBB - VOR ALF, second segment is stored reversed. T2 and Z9 share a segment. One way for Z9
    write(default / "earth_awy.dat", HEADER + "FIXAA ED 11 FIXBB ED 11 N 1 50 180 Y1\nVTC ED 3 FIXBB ED 11 N 1 60 195 Y1\n"
          "FIXBB ED 11 FIXCC ED 11 F 2 245 600 Z9-T2\nFIXCC ED 11 FIXDD ED 11 F 2 255 600 Z9\nFIXCC ED 11 NEN ED 2 B 2 265 460 T2\n99\n")
    write(default / "earth_hold.dat", HEADER + "FIXAA ED ENRT 11 107.0 1.0 0.0 R 6000 14000 230\nALF ED TXAA 3 271.5 0.0 4.0 L 3000 0 0\n"
          "ALF ED TXAA 3 271.5 0.0 4.0 L 3000 0 0\nNAL ED TXAA 2 90.0 1.5 0.0 R 2500 5000 210\n99\n")
    write(default / "earth_msa.dat", HEADER + "3 ALF ED TXAA M 270 076 25 090 053 25 000 000 0\n"
          "1 TXAA ED TXAA T 000 041 15 000 000 0\n3 ALF ED NOAP M 000 041 15 000 000 0\n99\n")
    grid = ["000"] * 30
    grid[10], grid[11] = "043", "117"  # Starts at 0 degree longitude: east of 10 and 11 degree
    write(default / "earth_mora.dat", HEADER + "50 0 " + " ".join(grid) + "\n99\n")
    write(default / "CIFP/TXAA.dat", procedures())
    write(default / "airspaces/airspace.txt", AIRSPACES)
    write(default / "airspaces/other.txt", AIRSPACES_OTHER)
    write(folder / "Output/FMS plans/.keep", "")

    # Expected results =========================================================================
    length09, heading09 = distance_feet(10.0, 50.0, 10.04, 50.0), course(10.0, 50.0, 10.04, 50.0)
    length18 = distance_feet(10.02, 50.01, 10.02, 49.995)

    checks.add("airports", "select ident, name, altitude, is_closed, is_military, is_addon, num_runways from airport order by ident",
               ("TXAA", "Alpha Test Airport", 1200, 0, 0, 0, 2), ("TXBB", "Bravo Addon", 555, 0, 0, 1, 1),
               ("TXCC", "Charlie Seaplane Base", 0, 0, 0, 0, 1), ("TXHH", "Hotel Clinic", 330, 0, 0, 0, 0),
               ("TXMM", "Mike AFB", 200, 0, 1, 0, 1), ("TXXX", "Closed Field", 100, 1, 0, 0, 1))
    checks.add("airport details", "select icao, iata, faa, local, city, country, region, transition_altitude, transition_level, is_3d, lonx, laty, "
               "has_avgas, has_jetfuel from airport where ident = 'TXAA'",
               ("TXAA", "ALP", "FAL", "LAL", "Alphatown", "Germany", "ED", 5000, 6000, 1, 10.021, 50.001, 1, 1))
    checks.add("airport frequencies", "select tower_frequency, atis_frequency, unicom_frequency, num_com from airport where ident = 'TXAA'",
               (118605000, 126255000, 122800000, 7))
    checks.add("airport counts", "select num_runway_hard, num_runway_soft, num_runway_water, num_runway_light, num_runway_end_vasi, num_runway_end_als, "
               "num_runway_end_ils, num_apron, num_taxi_path, num_helipad, num_starts, num_parking_gate, num_parking_ga_ramp, num_parking_cargo, "
               "rating from airport where ident = 'TXAA'", (1, 1, 0, 1, 1, 2, 1, 1, 2, 1, 5, 1, 2, 1, 5))
    checks.add("airport largest parking", "select largest_parking_gate, largest_parking_ramp from airport where ident = 'TXAA'", ("GH", "RGAL"),
               bug="XpAirportReader::finishStartupLocation() keeps the smallest instead of the largest parking")
    checks.add("airport longest runway", "select longest_runway_length, longest_runway_width, longest_runway_heading, longest_runway_surface "
               "from airport where ident = 'TXAA'",
               (near(length09, RUNWAY_LENGTH_TOLERANCE), near(45 * FEET, 1), near(heading09, 0.1), "A"))
    checks.add("airport rectangle", "select left_lonx, right_lonx, top_laty, bottom_laty from airport where ident = 'TXAA'",
               (10.0, 10.04, 50.01, 49.995))
    checks.add("airport tower", "select has_tower_object, tower_lonx, tower_laty from airport where ident = 'TXAA'", (1, 10.025, 50.006))
    checks.add("country by position", "select country from airport where ident = 'TXMM'", ("Germany",))
    checks.add("runways", "select e1.name, e2.name, r.surface, r.length, r.width, r.heading, r.edge_light, r.center_light, r.shoulder, r.smoothness, "
               "r.lonx, r.laty from runway r join airport a using (airport_id) join runway_end e1 on e1.runway_end_id = r.primary_end_id "
               "join runway_end e2 on e2.runway_end_id = r.secondary_end_id where a.ident = 'TXAA' order by 1",
               ("09", "27", "A", near(length09, RUNWAY_LENGTH_TOLERANCE), near(45 * FEET, 0.1), near(heading09, 0.1), "H", "M", "C", 0.25,
                near(10.02, 1e-5), near(50.0, 1e-5)),
               ("18", "36", "G", near(length18, RUNWAY_LENGTH_TOLERANCE), near(30 * FEET, 0.1), near(180, 0.1), None, None, None, 0.5,
                near(10.02, 1e-5), near(50.0025, 1e-5)))
    checks.add("runway ends", "select e.name, e.end_type, e.offset_threshold, e.blast_pad, e.app_light_system_type, e.has_reils, e.has_touchdown_lights, "
               "e.left_vasi_type, e.left_vasi_pitch, e.heading, e.lonx, e.laty from runway_end e join start s using (runway_end_id) "
               "join airport a using (airport_id) where a.ident = 'TXAA' order by 1",
               ("09", "P", near(100 * FEET, 0.1), near(60 * FEET, 0.1), "ALSF2", 1, 1, "PAPI4", 3, near(heading09, 0.1), 10.0, 50.0),
               ("18", "P", 0, 0, None, 0, 0, None, None, near(180, 0.1), 10.02, 50.01),
               ("27", "S", 0, 0, "MALSR", 0, 0, None, None, near(heading09 + 180, 0.1), 10.04, 50.0),
               ("36", "S", near(50 * FEET, 0.1), 0, None, 0, 0, None, None, near(0, 0.1), 10.02, 49.995))
    checks.add("water runway", "select r.surface, r.shoulder, r.edge_light, a.num_runway_water, a.longest_runway_surface, a.tower_frequency "
               "from runway r join airport a using (airport_id) where a.ident = 'TXCC'", ("W", None, None, 1, "W", 118600),
               bug="XpAirportReader::bindRunway() reads the shoulder of water runways from the runway number. 01/19 gets asphalt")
    checks.add("helipads", "select a.ident, h.surface, h.length, h.width, h.heading, h.lonx, h.laty, s.type, s.runway_name from helipad h "
               "join airport a using (airport_id) join start s using (start_id) order by 1",
               ("TXAA", "C", near(20 * FEET, 0.1), near(25 * FEET, 0.1), 45, 10.01, 50.005, "H", "01"),
               ("TXHH", "A", near(15 * FEET, 0.1), near(15 * FEET, 0.1), 90, 11.2, 51.2, "H", "01"),
               bug="XpAirportReader::bindHelipad() uses the index rw::SURFACE instead of hp::SURFACE and reads the latitude")
    checks.add("parking", "select name, type, heading from parking order by name",
               ("Big GA 4", "RGAL", 0), ("Cargo 3", "RC", 270), ("Fuel station", "FUEL", 0),
               ("GA Ramp 2", "RGAS", 180), ("Gate A 1", "GH", 90), ("Military 5", "RM", 0),
               bug="XpAirportReader::writeStartupLocationMetadata() appends H instead of L for large general aviation ramps")
    checks.add("parking airlines", "select airline_codes like '%DLH%', airline_codes like '%BAW%' from parking where name = 'Gate A 1'", (1, 1),
               bug="XpAirportReader::writeStartupLocationMetadata() reads only the first of the airline codes separated by space")
    checks.add("military parking", "select num_parking_mil_cargo + num_parking_mil_combat from airport where ident = 'TXAA'", (1,),
               bug="Military parking has type RM but XpAirportReader::finishStartupLocation() counts only types starting with RMC")
    # Position is moved backwards by the radius of 100 feet
    checks.add("parking position", "select radius, lonx, laty from parking where name = 'Gate A 1'",
               (100, near(10.012 - 100 / distance_feet(10, 50.003, 11, 50.003), 1e-5), near(50.003, 1e-5)))
    checks.add("frequencies", "select c.type, c.frequency, c.name from com c join airport using (airport_id) where ident = 'TXAA' order by frequency",
               ("T", 118605000, "Alpha Tower"), ("A", 119000000, "Approach"), ("D", 120000000, "Departure"), ("G", 121700000, "Ground"),
               ("C", 121900000, "Delivery"), ("UC", 122800000, "Unicom"), ("ATIS", 126255000, "ATIS"))
    checks.add("taxiways", "select name, start_lonx, start_laty, end_lonx, end_laty from taxi_path order by taxi_path_id",
               ("A", 10.005, 50.001, 10.035, 50.001), ("", 10.035, 50.001, 10.0, 50.0))
    checks.add("aprons", "select surface, length(geometry) > 32 from apron", ("A", 1))

    checks.add("waypoints", "select ident, name, region, airport_ident, arinc_type, lonx, laty, num_victor_airway, num_jet_airway from waypoint "
               "where ident like 'FIX%' or ident in ('MYFIX', 'DEP01') order by ident",
               ("DEP01", "", "ED", "TXAA", "CB", 10.1, 50.0, 0, 0),
               ("FIXAA", "Name of FIXAA", "ED", "", "R", 10.5, 50.2, 1, 0), ("FIXBB", "Name of FIXBB", "ED", "", "R", 11.0, 50.4, 2, 2),
               ("FIXCC", "Name of FIXCC", "ED", "", "R", 11.5, 50.6, 0, 4), ("FIXDD", "Name of FIXDD", "ED", "", "R", 12.0, 50.8, 0, 1),
               ("MYFIX", "", "ZZ", "", None, 13.5, 52.5, 0, 0))
    checks.add("vor", "select ident, name, region, type, frequency, range, mag_var, dme_only, dme_altitude, channel, airport_ident, lonx, laty from vor "
               "order by ident",
               ("ALF", "ALPHA", "ED", "T", 112300, 25, 2.5, 0, 1210, None, "TXAA", 10.022, 50.002),
               ("DON", "STAND ALONE", "ED", "L", 113800, 40, 0, 1, 1500, None, "", 12.2, 51.1),
               ("USV", "MY OWN", "ED", "H", 110000, 130, 0, 0, None, None, "", 13.0, 52.0),
               ("VOL", "LONELY HILL", "ED", "L", 108600, 40, 1, 0, None, None, "", 12.9, 50.95),
               ("VTC", "CENTRAL", "ED", "VTH", 115700, 130, -3, 0, 900, "104X", "", 12.5, 50.9))
    checks.add("file of navaids", "select v.ident, f.filename from vor v join bgl_file f on f.bgl_file_id = v.file_id where v.ident in ('DON', 'VTC') "
               "order by 1", ("DON", "earth_nav.dat"), ("VTC", "earth_nav.dat"),
               bug="XpNavReader::read() swaps the parameters file and DME only when calling writeVor() for a stand-alone DME")
    checks.add("ndb", "select ident, name, region, type, frequency, range, airport_ident, lonx, laty from ndb order by ident",
               ("NAL", "ALPHA", "ED", "MH", 35000, 25, "TXAA", 10.05, 50.1), ("NEN", "ENROUTE LOW", "ED", "HH", 41500, 75, "", 12.1, 50.7))
    checks.add("markers", "select type, heading, altitude, lonx from marker order by lonx",
               ("INNER", 270, 1190, 10.045), ("MIDDLE", 270, 1150, 10.055), ("OUTER", 270, 1100, 10.13))
    checks.add("ils", "select i.ident, i.frequency, i.range, i.loc_heading, i.gs_pitch, i.gs_altitude, i.gs_lonx, i.dme_altitude, "
               "i.dme_lonx, i.loc_runway_name, e.name, i.laty from ils i left join runway_end e on e.runway_end_id = i.loc_runway_end_id "
               "where i.type <> 'T' order by i.ident",
               ("IALF", 110300, 18, near(270, 0.01), 3, 1205, 10.037, 1207, 10.0371, "27", "27", 50.0),
               ("LALF", 109500, 18, 180, None, None, None, None, None, "18", "18", 49.994))
    checks.add("ils category", "select ident, type from ils where type <> 'T' order by ident", ("IALF", "2"), ("LALF", "0"),
               bug="" if version == 11 else "XpNavReader::updateIlsGlideslope() uses the name of the last localizer in file and not of the own one")
    checks.add("ils correction", "select lonx from ils where ident = 'IALF'", (9.990,),
               bug="" if version == 11 else "XpDataCompiler::compileLocalizers() does not look in Global Scenery used by X-Plane 12")
    checks.add("rnv approach path", "select ident, type, frequency, provider, perf_indicator, gs_pitch, loc_heading, lonx from ils where type = 'T'",
               ("W09A", "T", 43210, "WAAS", "LPV", 3.5, 90, 10.0))

    airway = ("select airway_name, airway_type, w1.ident, w2.ident, direction, minimum_altitude, maximum_altitude from airway a "
              "join waypoint w1 on w1.waypoint_id = a.from_waypoint_id join waypoint w2 on w2.waypoint_id = a.to_waypoint_id where airway_name = ")
    checks.add("airway with reversed segment", airway + "'Y1' order by sequence_no",
               ("Y1", "V", "FIXAA", "FIXBB", "N", 5000, 18000), ("Y1", "V", "FIXBB", "VTC", "N", 6000, 19500))
    checks.add("one way airway", airway + "'Z9' order by sequence_no",
               ("Z9", "J", "FIXBB", "FIXCC", "F", 24500, 60000), ("Z9", "J", "FIXCC", "FIXDD", "F", 25500, 60000))
    checks.add("airway with two directions", airway + "'T2' order by sequence_no",
               ("T2", "J", "FIXBB", "FIXCC", "F", 24500, 60000), ("T2", "J", "FIXCC", "NEN", "B", 26500, 46000))
    checks.add("radio navaids of airways", "select w.ident, w.type, coalesce(v.ident, n.ident) from waypoint w "
               "left join vor v on w.type = 'V' and v.vor_id = w.nav_id left join ndb n on w.type = 'N' and n.ndb_id = w.nav_id "
               "where w.artificial = 1 order by 1", ("NEN", "N", "NEN"), ("VTC", "V", "VTC"))
    checks.add("holdings", "select nav_ident, nav_type, airport_ident, course, turn_direction, leg_time, leg_length, minimum_altitude, maximum_altitude, "
               "speed_limit, lonx, laty from holding order by nav_ident",
               ("ALF", "V", "TXAA", 271.5, "L", 0, 4, 3000, 0, 0, 10.022, 50.002), ("FIXAA", "W", None, 107, "R", 1, 0, 6000, 14000, 230, 10.5, 50.2),
               ("NAL", "N", "TXAA", 90, "R", 1.5, 0, 2500, 5000, 210, 10.05, 50.1))
    checks.add("minimum sector altitudes", "select nav_ident, nav_type, airport_ident, radius, true_bearing, mag_var, lonx, laty from airport_msa "
               "order by nav_ident", ("ALF", "V", "TXAA", 25, 0, 2.5, 10.022, 50.002), ("TXAA", "A", "TXAA", 15, 1, near(4, 2), 10.021, 50.001))
    checks.add("mora", "select lonx_columns, laty_rows, length(geometry) >= 129600 from mora_grid", (360, 180, 1))

    # Procedures ==============================================================================
    procedure = "from approach a left join runway_end e using (runway_end_id) where a.airport_ident = 'TXAA' and "
    legs = ("select l.type, l.fix_type, l.fix_ident, l.course, l.distance, l.time, l.alt_descriptor, l.altitude1, l.altitude2, l.is_flyover, "
            "l.is_missed, l.turn_direction, l.speed_limit, l.speed_limit_type, l.rnp from approach_leg l join approach a using (approach_id) where ")
    transition_legs = ("select l.type, l.fix_type, l.fix_ident from transition_leg l join transition t using (transition_id) "
                       "join approach a using (approach_id) where ")
    checks.add("sid and star", "select a.suffix, a.type, a.has_gps_overlay, a.fix_ident, a.arinc_name, a.runway_name, e.name " + procedure +
               "a.suffix in ('A', 'D') and a.type = 'GPS' and a.fix_ident <> 'FMSC3' order by 1, 5",
               ("A", "GPS", 1, "ARRB2", "RW27", "27", "27"), ("D", "GPS", 1, "DEPA1A", "RW09", "09", "09"),
               ("D", "GPS", 1, "DEPA1A", "RW27", "27", "27"))
    checks.add("sid legs runway 09 with common route", legs + "a.fix_ident = 'DEPA1A' and a.runway_name = '09' order by l.approach_leg_id",
               ("CA", None, "", 90, 0, 0, "+", 1700, 0, 0, 0, None, None, None, None),
               ("CF", "TW", "DEP01", 90, 5, 0, "+", 3000, 0, 1, 0, None, 210, "-", None),
               ("TF", "TW", "DEP02", 0, 0, 0, "A", 0, 0, 0, 0, None, None, None, near(0.001, 1e-6)))
    checks.add("sid legs runway 27", legs + "a.fix_ident = 'DEPA1A' and a.runway_name = '27' order by l.approach_leg_id limit 1",
               ("DF", "TW", "DEP02", 0, 0, 0, "B", 10000, 5000, 0, 0, "R", None, None, 1))
    checks.add("recommended navaid", "select recommended_fix_type, recommended_fix_ident, recommended_fix_region, theta, rho from approach_leg "
               "where fix_ident = 'DEP01' and type = 'CF'", ("V", "ALF", "ED", 95, 4.3))
    checks.add("sid transition for each runway", "select t.fix_ident, t.type, a.runway_name from transition t join approach a using (approach_id) "
               "where a.fix_ident = 'DEPA1A' order by 3", ("FIXAA", "F", "09"), ("FIXAA", "F", "27"))
    checks.add("sid transition legs", transition_legs + "a.fix_ident = 'DEPA1A' and a.runway_name = '27' order by l.transition_leg_id",
               ("IF", "TW", "DEP02"), ("TF", "W", "FIXAA"))
    checks.add("star legs", legs + "a.fix_ident = 'ARRB2' order by l.approach_leg_id",
               ("IF", "TW", "ARR01", 0, 0, 0, "A", 0, 0, 0, 0, None, None, None, None),
               ("TF", "TW", "ARR02", 0, 0, 0, "-", 8000, 0, 0, 0, None, None, None, None),
               ("HM", "TW", "IAF27", 270, 0, 1, "A", 0, 0, 0, 0, "L", None, None, None))
    checks.add("star transition legs", transition_legs + "a.fix_ident = 'ARRB2' order by l.transition_leg_id",
               ("IF", "W", "FIXBB"), ("TF", "TW", "ARR01"))
    checks.add("fms star", "select a.fix_ident, a.arinc_name, t.fix_ident from approach a left join transition t using (approach_id) "
               "where a.fix_ident = 'FMSC3'", ("FMSC3", "ALL", "FIXCC"),
               bug="FMS_STAR_ENROUTE_TRANSITION is missing in STAR_TRANS in procedurewriter.cpp. Transitions are loaded as own STARs")
    checks.add("approaches", "select a.type, a.suffix, a.arinc_name, a.runway_name, e.name, a.has_gps_overlay " + procedure +
               "a.type <> 'GPS' order by 1", ("ILS", "", "I27", "27", "27", 0), ("NDB", "A", "N09-A", "09", "09", 1))
    checks.add("approach final fix", "select fix_ident, fix_type, fix_region from approach where type = 'ILS'", ("FAF27", "TW", "ED"))
    checks.add("approach without final fix", "select fix_ident, fix_type, fix_region from approach where type = 'NDB'", ("NAL", "TN", "ED"),
               bug="ProcedureWriter::writeApproach() compares curRouteType instead of curRowCode. Approach gets own name as fix")
    checks.add("approach vertical angle", "select type, coalesce(has_vertical_angle, 0) from approach where type <> 'GPS' order by 1",
               ("ILS", 1), ("NDB", 0),
               bug="ProcedureWriter::finishProcedure() treats a missing vertical angle as a valid one")
    checks.add("ils legs", legs + "a.type = 'ILS' order by l.approach_leg_id",
               ("IF", "TW", "FAF27", 0, 0, 0, "A", 3000, 2990, 0, 0, None, None, None, None),
               ("CF", "R", "RW27", 270, 6.2, 0, "A", 1250, 0, 0, 0, None, None, None, None),
               ("DF", "TW", "MIS01", 0, 0, 0, "+", 5000, 0, 0, 1, None, None, None, None),
               ("HF", "TW", "MIS01", 90, 4, 0, "A", 0, 0, 0, 1, "R", None, None, None))
    checks.add("ils leg details", "select vertical_angle, approach_fix_type, recommended_fix_type, recommended_fix_ident from approach_leg "
               "where fix_ident = 'RW27'", (-3, "M", "L", "IALF"))
    checks.add("arc transition", "select t.type, t.fix_ident, t.dme_ident, t.dme_region, t.dme_radial, t.dme_distance from transition t "
               "join approach a using (approach_id) where a.type = 'ILS'", ("D", "IAF27", "ALF", "ED", 80, 8.5))

    # Airspaces ==============================================================================
    radius = 6 / 60
    checks.add("airspaces", "select name, type, min_altitude_type, min_altitude, max_altitude_type, max_altitude, min_lonx, max_lonx, min_laty, max_laty "
               "from boundary where name <> 'Metric' order by name",
               ("ALPHA CTR * not a comment", "CD", "AGL", 0, "MSL", 2500, 9.9, 10.2, 49.9, 50.1),
               ("Danger other", "DA", "MSL", 900, "UL", 100000, 10.0, 10.5, 52.0, 52.5),
               ("ED-R 99", "R", "AGL", 1000, "MSL", 19500, near(10 - radius / math.cos(math.radians(51)), 1e-3),
                near(10 + radius / math.cos(math.radians(51)), 1e-3), near(51 - radius, 1e-3), near(51 + radius, 1e-3)))

    checks.add("airspace altitude in meter", "select type, min_altitude_type, min_altitude, max_altitude_type, max_altitude from boundary "
               "where name = 'Metric'", ("P", "AGL", near(300 * FEET, 1), "MSL", near(2000 * FEET, 1)),
               bug="AirspaceReaderOpenAir::bindAltitude() compares with M but the expression MATCH_ALT also captures the space. No conversion")

    checks.add("metadata", "select airac_cycle, data_source from metadata", (CYCLE, f"XP{version}"))
    checks.add("no temporary tables", "select count(1) from sqlite_master where name like 'tmp_%'", (0,))
    return {"path": str(folder), "checks": checks.checks}


def create_scenery(folder: Path, home: Path) -> dict:
    """Create all simulators in folder and files in the home directory used to find them. Returns environment variables"""
    data = {"XP12": create_xplane(folder / "X-Plane 12", 12), "XP11": create_xplane(folder / "X-Plane 11", 11)}
    for path in (home, home / ".x-plane", home / "Library/Preferences"):  # Windows, Linux and macOS
        for version in (11, 12):
            write(path / f"x-plane_install_{version}.txt", f"{(folder / f'X-Plane {version}').as_posix()}/\n")
    write(folder / "expected.json", json.dumps(data, indent=1))
    # These folders are used on Windows to find simulators
    return {name: str(home) for name in ("LOCALAPPDATA", "APPDATA", "PROGRAMDATA", "ALLUSERSPROFILE")} | \
        {"GUITEST_SCENERY": str(folder / "expected.json")}
