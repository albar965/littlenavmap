#!/usr/bin/env python3
"""Runs the GUI test program in separate scenarios with clean settings.

run_guitest.py <path to littlenavmap_guitest> <path to atools sources> <output folder> [scenario ...]

The program runs with own settings, log, cache and home folders. An installed Little Navmap is not touched.
Exit code is 0 if all scenarios succeeded. Screenshots and log files are always kept in the output folder.
"""
import datetime
import os
import re
import shutil
import sqlite3
import struct
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import scenerydata
import testdata

# Scenarios having the simulator database already loaded. Slowest ones first.
PROCEDURE_SCENARIOS = ("procedures", "flight", "routeflight")
TEST_SCENARIOS = ("menusmap", "menustables", "commands", "windows", "flight", "options", "menus", "scenery", "online", "web", "bugs",
                  "formats", "results", "datafiles", "procedures", "routeflight")

TIMEOUT_SECONDS = 420
PLAN = "Tutorial VFR Meythet (LFLP) to Challes-les-Eaux (LFLE).lnmpln"
ETC = Path(__file__).resolve().parents[2] / "etc"


# Name, longitude, latitude and altitude in feet
AIRPORTS = {"EDDF": ("Frankfurt", 8.57, 50.03, 364), "EDDS": ("Stuttgart", 9.22, 48.69, 1276),
            "EDDN": ("Nuremberg", 11.08, 49.50, 1046), "EDDM": ("Munich", 11.79, 48.35, 1486)}


# Waypoints between Frankfurt and Munich. The first three are connected by an airway.
WAYPOINTS = {"WAYAA": (9.0, 49.9), "WAYBB": (9.3, 49.8), "WAYCC": (9.6, 49.7), "WAYDD": (9.9, 49.6)}


# Additional data for scenario "results". Special characters, below sea level, close to the date line and pole.
# Ident, name, longitude, latitude, altitude and other values
RESULT_AIRPORTS = [
    ("KORD", "Chicago O'Hare", -87.90, 41.98, 672, dict(iata="ORD", city="Chicago", country="United States", rating=5)),
    ("EHAM", "Schiphol", 4.76, 52.31, -11, dict(iata="AMS", city="Amsterdam", country="Netherlands", rating=4)),
    ("EDDK", "K\u00f6ln/Bonn", 7.14, 50.87, 302, dict(iata="CGN", city="K\u00f6ln", country="Germany", rating=3)),
    ("TSTA", "Field 100% Grass", 20.0, 40.0, 5000, dict(longest_runway_length=1500, num_runway_light=0)),
    ("TSTB", "Under_score", 20.0, 41.0, 6000, dict(longest_runway_length=3000, is_military=1)),
    ("TSTC", "UnderXscore", 21.0, 40.0, 7000, dict(longest_runway_length=4500, is_closed=1)),
    ("NFFN", "Nadi", 177.44, -17.76, 59, dict(country="Fiji")),
    ("NSFA", "Faleolo", -172.01, -13.83, 58, dict(country="Samoa")),
    ("DLEA", "Date line east", -179.95, -16.0, 10, {}),
    ("DLWE", "Date line west", 179.90, -16.0, 10, {}),
    ("POLE", "North pole", -120.0, 88.5, 10, {}),
    ("RSTA", "Route start", 100.0, 0.0, 0, {}), ("REND", "Route end", 106.0, 0.0, 0, {})]

# Name, type, route type, minimum and maximum altitude, direction and latitude of three parallel airways from west to east
RESULT_AIRWAYS = [("V1", "V", "O", 3000, 17000, "N", 0.4), ("J1", "J", "O", 18000, 0, "F", -0.4), ("R1", "B", "R", 3000, 0, "N", 0.1)]


def insert(db: sqlite3.Connection, table: str, **values):
    """Insert a row and fill all other required columns with simple values"""
    for _, name, sql_type, not_null, default, key in db.execute(f"pragma table_info({table})").fetchall():
        if name not in values and default is None and (not_null or key):
            values[name] = "" if "char" in sql_type.lower() else 1
    db.execute(f"insert into {table} ({','.join(values)}) values ({','.join('?' * len(values))})", list(values.values()))


def add_airport(db: sqlite3.Connection, i: int, ident: str, name: str, lonx: float, laty: float, altitude: int, other: dict):
    """Add an airport having one runway from west to east"""
    west, east = 2 * i - 1, 2 * i
    values = dict(airport_id=i, file_id=1, ident=ident, icao=ident, name=name, lonx=lonx, laty=laty, altitude=altitude,
                  left_lonx=lonx - 0.03, right_lonx=lonx + 0.03, top_laty=laty + 0.02, bottom_laty=laty - 0.02, mag_var=0,
                  is_closed=0, is_military=0, is_addon=0, num_runway_soft=0, num_runway_water=0, num_helipad=0,
                  num_runway_end_closed=0, longest_runway_length=10000, longest_runway_width=150, longest_runway_heading=90,
                  longest_runway_surface="C", num_approach=0)
    values.update(other)
    insert(db, "airport", **values)
    for end, runway, heading, x in ((west, "09", 90, lonx - 0.02), (east, "27", 270, lonx + 0.02)):
        insert(db, "runway_end", runway_end_id=end, name=runway, end_type="P" if end == west else "S", heading=heading,
               lonx=x, laty=laty, has_closed_markings=0, offset_threshold=0, blast_pad=0, overrun=0)
    insert(db, "runway", runway_id=i, airport_id=i, primary_end_id=west, secondary_end_id=east, surface="C", length=10000,
           width=150, heading=90, pattern_altitude=1000, altitude=altitude, lonx=lonx, laty=laty,
           primary_lonx=lonx - 0.02, primary_laty=laty, secondary_lonx=lonx + 0.02, secondary_laty=laty)


def add_result_data(db: sqlite3.Connection, atools: Path):
    """Airports, airways and radio navaids for the scenario "results" where all results are known"""
    for i, (ident, name, lonx, laty, altitude, other) in enumerate(RESULT_AIRPORTS, len(AIRPORTS) + 1):
        add_airport(db, i, ident, name, lonx, laty, altitude, other)

    waypoint_id, airway_id = 100, 100
    for name, airway_type, route_type, minimum, maximum, direction, laty in RESULT_AIRWAYS:
        for i in range(5):
            waypoint_id += 1
            lonx = 101.0 + i
            insert(db, "waypoint", waypoint_id=waypoint_id, file_id=1, ident=f"{name}{'ABCDE'[i]}", name=f"{name}{'ABCDE'[i]}",
                   region="WM", type="WN", num_victor_airway=int(airway_type in "VB"), num_jet_airway=int(airway_type in "JB"),
                   mag_var=0, lonx=lonx, laty=laty)
            if i > 0:
                airway_id += 1
                insert(db, "airway", airway_id=airway_id, airway_name=name, airway_type=airway_type, route_type=route_type,
                       airway_fragment_no=1, sequence_no=i, from_waypoint_id=waypoint_id - 1, to_waypoint_id=waypoint_id,
                       direction=direction, minimum_altitude=minimum, maximum_altitude=maximum, left_lonx=lonx - 1, top_laty=laty,
                       right_lonx=lonx, bottom_laty=laty, from_lonx=lonx - 1, from_laty=laty, to_lonx=lonx, to_laty=laty)

    for i in range(3):
        insert(db, "vor", vor_id=100 + i, file_id=1, ident=f"RV{i + 1}", name=f"Route VOR {i + 1}", region="WM", type="H",
               frequency=113000, range=130, mag_var=0, dme_only=0, lonx=101.5 + 1.5 * i, laty=0.0)
    db.executescript((atools / "resources/sql/fs/db/populate_nav_search.sql").read_text(encoding="utf-8"))


def add_menu_data(db: sqlite3.Connection, atools: Path):
    """Objects of all other types for the scenario "menus" where context menus, mouse and information are tested"""
    def geometry(count: str, points: list) -> bytes:
        return struct.pack(count, len(points)) + b"".join(struct.pack(">ff", *point) for point in points)

    # ILS on runway 09 of EDDF
    db.execute("update runway_end set ils_ident = 'IFRA' where runway_end_id = 1")
    insert(db, "ils", ils_id=1, ident="IFRA", name="ILS 09", region="ED", type="1", frequency=109500, range=27, mag_var=0,
           has_backcourse=0, gs_range=27, gs_pitch=3.0, gs_altitude=364, gs_lonx=8.555, gs_laty=50.03, loc_runway_end_id=1,
           loc_airport_ident="EDDF", loc_runway_name="09", loc_heading=90, loc_width=5, end1_lonx=8.1, end1_laty=50.06,
           end_mid_lonx=8.15, end_mid_laty=50.03, end2_lonx=8.1, end2_laty=50.0, altitude=364, lonx=8.59, laty=50.03)
    insert(db, "parking", parking_id=1, airport_id=1, type="GM", name="G", number=7, radius=90, heading=180, has_jetway=1,
           lonx=8.565, laty=50.035)
    insert(db, "start", start_id=1, airport_id=1, type="H", heading=0, number=3, altitude=364, lonx=8.575, laty=50.035)
    insert(db, "helipad", helipad_id=1, airport_id=1, start_id=1, surface="C", type="H", length=100, width=100, heading=0, is_transparent=0,
           is_closed=0, altitude=364, lonx=8.575, laty=50.035)
    db.execute("update airport set num_helipad = 1 where airport_id = 1")

    insert(db, "waypoint", waypoint_id=50, file_id=1, ident="HOLDA", name="HOLDA", region="ED", type="WN", num_victor_airway=0,
           num_jet_airway=0, mag_var=0, lonx=12.0, laty=50.6)
    insert(db, "holding", holding_id=1, file_id=1, nav_ident="HOLDA", nav_type="W", region="ED", name="HOLDA", mag_var=0, course=90,
           turn_direction="L", leg_length=5, minimum_altitude=6000, maximum_altitude=14000, speed_limit=230, lonx=12.0, laty=50.6)

    # Two sectors having 3000 and 5000 feet
    circle = [(12.6 + 0.13 * x, 49.6 + 0.083 * y) for x, y in ((0, 1), (1, 0), (0, -1), (-1, 0), (0, 1))]
    sectors = struct.pack(">B", 2) + struct.pack(">6f", 90, 3000, 12.47, 49.6, 12.6, 49.64) + \
        struct.pack(">6f", 270, 5000, 12.73, 49.6, 12.6, 49.56)
    insert(db, "airport_msa", airport_msa_id=1, file_id=1, airport_id=4, airport_ident="EDDM", nav_ident="EDDM", nav_type="A",
           region="ED", true_bearing=1, mag_var=0, left_lonx=12.47, top_laty=49.683, right_lonx=12.73, bottom_laty=49.517,
           radius=5, lonx=12.6, laty=49.6, geometry=geometry(">H", circle) + sectors)

    insert(db, "boundary", boundary_id=1, file_id=1, type="CD", name="Test CTR", com_type="T", com_frequency=118700,
           com_name="Test Tower", min_altitude_type="MSL", max_altitude_type="MSL", min_altitude=1500, max_altitude=4500,
           max_lonx=11.2, max_laty=50.8, min_lonx=10.8, min_laty=50.5,
           geometry=geometry(">I", [(10.8, 50.8), (11.2, 50.8), (11.2, 50.5), (10.8, 50.5)]))
    db.executescript((atools / "resources/sql/fs/db/populate_nav_search.sql").read_text(encoding="utf-8"))


def add_web_data(db: sqlite3.Connection):
    """Values of airports for the scenario "web" where the replies of the web server are tested"""
    db.execute("update airport set iata = 'STR', icao = 'EDDX', city = 'Stuttgart', country = 'Germany', rating = 4, tower_frequency = 118800, "
               "atis_frequency = 126125, num_parking_gate = 5, num_jetway = 2, num_parking_ga_ramp = 7, num_parking_cargo = 0, "
               "has_avgas = 1, has_jetfuel = 0, transition_altitude = 5000 where ident = 'EDDS'")
    insert(db, "com", com_id=1, airport_id=2, type="T", frequency=118800, name="Stuttgart")


def add_diagram_data(db: sqlite3.Connection):
    """Airport diagram of EDDS having apron, taxiways, parking and runway details for the scenario "windows"."""
    # Apron south of the runway. Taxiway A from west to east and closed taxiway B from north to south.
    apron = [(9.210, 48.680), (9.220, 48.680), (9.220, 48.684), (9.210, 48.684)]
    insert(db, "apron", apron_id=1, airport_id=2, surface="C", is_draw_surface=1, is_draw_detail=1,
           vertices=struct.pack(">I", len(apron)) + b"".join(struct.pack(">ff", *point) for point in apron))
    for i, (name, path_type, from_lonx, from_laty, to_lonx, to_laty) in enumerate((
            ("A", "T", 9.205, 48.687, 9.235, 48.687), ("B", "CLOSED", 9.230, 48.681, 9.230, 48.685)), 1):
        insert(db, "taxi_path", taxi_path_id=i, airport_id=2, type=path_type, surface="C", width=100, name=name, is_draw_surface=1,
               is_draw_detail=1, start_type="N", end_type="N", start_lonx=from_lonx, start_laty=from_laty, end_lonx=to_lonx,
               end_laty=to_laty)
    for i, (parking_type, lonx) in enumerate((("GM", 9.211), ("RGA", 9.213), ("RC", 9.215), ("RMC", 9.217), ("FUEL", 9.219)), 10):
        insert(db, "parking", parking_id=i, airport_id=2, type=parking_type, name="P", number=i, radius=60, heading=180, has_jetway=0,
               lonx=lonx, laty=48.682)
    db.execute("update airport set num_parking_gate = 1, num_apron = 1, num_taxi_path = 2 where airport_id = 2")
    # Runway 09/27
    db.execute("update runway_end set offset_threshold = 1000, blast_pad = 500, overrun = 0 where runway_end_id = 3")
    db.execute("update runway_end set offset_threshold = 0, blast_pad = 0, overrun = 700, has_closed_markings = 1 where runway_end_id = 4")


def create_database(settings: Path, atools: Path, simulator: str, age_days: int, scenario: str = ""):
    """Create a scenery library having the given age and four airports with one runway. EDDF has a SID with a transition."""
    header = (atools / "src/fs/db/databasemeta.h").read_text(encoding="utf-8")
    major, minor = (int(re.search(rf"DB_VERSION_{name} = (\d+);", header)[1]) for name in ("MAJOR", "MINOR"))

    folder = settings / "little_navmap_db"
    folder.mkdir(parents=True)
    db = sqlite3.connect(folder / f"little_navmap_{simulator.lower()}.sqlite")
    for script in ("create_boundary_schema", "create_nav_schema", "create_ap_schema", "create_meta_schema"):
        db.executescript((atools / f"resources/sql/fs/db/{script}.sql").read_text(encoding="utf-8"))

    insert(db, "scenery_area", scenery_area_id=1, number=1, layer=1, title="Test", local_path="test")
    insert(db, "bgl_file", bgl_file_id=1, scenery_area_id=1, filename="test.bgl", filepath="test.bgl")
    for i, (ident, (name, lonx, laty, altitude)) in enumerate(AIRPORTS.items(), 1):
        add_airport(db, i, ident, name, lonx, laty, altitude, dict(num_approach=int(i == 1)))

    for i, (ident, (lonx, laty)) in enumerate(WAYPOINTS.items(), 1):
        insert(db, "waypoint", waypoint_id=i, file_id=1, ident=ident, name=ident, region="ED", type="WN", num_victor_airway=1,
               num_jet_airway=0, mag_var=0, lonx=lonx, laty=laty)
    insert(db, "vor", vor_id=1, file_id=1, ident="VOA", name="Test VOR", region="ED", type="H", frequency=112500, range=130,
           mag_var=0, dme_only=0, lonx=10.2, laty=49.5)
    insert(db, "ndb", ndb_id=1, file_id=1, ident="NDA", name="Test NDB", region="ED", type="HH", frequency=35000, range=50,
           mag_var=0, lonx=10.5, laty=49.2)
    fixes = list(WAYPOINTS.values())
    for i in (1, 2):
        (from_lonx, from_laty), (to_lonx, to_laty) = fixes[i - 1:i + 1]
        insert(db, "airway", airway_id=i, airway_name="Y163", airway_type="B", airway_fragment_no=1, sequence_no=i,
               from_waypoint_id=i, to_waypoint_id=i + 1, direction="N", minimum_altitude=5000, maximum_altitude=0,
               left_lonx=from_lonx, top_laty=from_laty, right_lonx=to_lonx, bottom_laty=to_laty,
               from_lonx=from_lonx, from_laty=from_laty, to_lonx=to_lonx, to_laty=to_laty)

    # SID runway 09, ONEAA, TWOAA with transition TWOAA, ENDAA
    insert(db, "approach", approach_id=1, airport_id=1, runway_end_id=1, airport_ident="EDDF", runway_name="09", arinc_name="RW09",
           type="GPS", suffix="D", has_gps_overlay=1, fix_type="WAYPOINT", fix_ident="SIDAA")
    insert(db, "transition", transition_id=1, approach_id=1, type="F", fix_type="WAYPOINT", fix_ident="TWOAA")
    for i, (table, fix) in enumerate((("approach", "ONEAA"), ("approach", "TWOAA"),
                                      ("transition", "TWOAA"), ("transition", "ENDAA")), 1):
        required = {"approach": {"is_missed": 0}, "transition": {}}[table]
        insert(db, f"{table}_leg", **{f"{table}_leg_id": i, f"{table}_id": 1}, type="TF", fix_type="WAYPOINT", fix_ident=fix,
               fix_lonx=8.6 + i / 10, fix_laty=50.03, is_flyover=0, is_true_course=0, **required)

    if scenario == "results":
        add_result_data(db, atools)
    elif scenario.startswith("menus") or scenario in ("windows", "options"):
        add_menu_data(db, atools)
    elif scenario == "web":
        add_web_data(db)
    elif scenario in PROCEDURE_SCENARIOS:
        testdata.add_procedure_data(insert, db, atools)
    if scenario == "windows":
        add_diagram_data(db)

    # Magnetic declination of zero for the whole world: number of values followed by floats, see MagDecReader
    count = 360 * 181
    db.execute("insert into magdecl (magdecl_id, reference_time, mag_var) values (1, 0, ?)",
               (struct.pack(">I", count) + bytes(4 * count),))

    loaded = datetime.datetime.now() - datetime.timedelta(days=age_days)
    db.execute("insert into metadata (db_version_major, db_version_minor, last_load_timestamp, data_source) values (?, ?, ?, ?)",
               (major, minor, loaded.isoformat(timespec="milliseconds"), simulator))
    if scenario in PROCEDURE_SCENARIOS:
        db.execute("update metadata set has_sid_star = 1")
    db.commit()
    db.close()


def run(scenario: str, program: Path, atools: Path, out: Path) -> tuple:
    folder = out / scenario
    shutil.rmtree(folder, ignore_errors=True)
    settings, home = folder / "settings", folder / "home"
    for path in (settings, home, folder / "screenshots"):
        path.mkdir(parents=True)

    plan = folder / "plan.lnmpln"
    shutil.copy(ETC / PLAN, plan)

    if scenario == "olddatabase":
        create_database(settings, atools, "XP12", 61)
    elif scenario in TEST_SCENARIOS:
        create_database(settings, atools, "MSFS24", 1, scenario)
        # Not the first start and note about donations was hidden 200 days ago
        (settings / "little_navmap.ini").write_text(
            f"[MainWindow]\nFirstApplicationStart=false\n[Options]\nDonationTimestamp={int(time.time()) - 200 * 86400}\n"
            # No update check in the internet at startup
            + (f"[Update]\nLastCheckTimestamp={int(time.time())}\n" if scenario in ("web", "online") else ""))

    language = scenario.partition("language_")[2] or "en_US"
    env = dict(os.environ, GUITEST_SCENARIO=scenario, GUITEST_PLAN=str(plan), GUITEST_OUT=str(folder / "screenshots"),
               QT_LOGGING_TO_CONSOLE="1", QTEST_FUNCTION_TIMEOUT="120000")
    if os.name != "nt":
        env.update(HOME=str(home), XDG_CONFIG_HOME=str(home / ".config"), XDG_CACHE_HOME=str(home / ".cache"),
                   XDG_DATA_HOME=str(home / ".local/share"))

    if scenario in ("scenery", "datafiles"):
        env.update(scenerydata.create_scenery(folder / "simulators", home))

    command = [str(program), "--settings-path", str(settings), "--log-path", str(folder / "log"),
               "--cache-path", str(folder / "cache"), "--language", language, "--flight-plan", str(plan),
               "--no-data-exchange"]  # Allow several instances
    console = folder / "console.txt"
    with open(console, "wb") as stream:
        try:
            code = subprocess.run(command, cwd=program.parent, env=env, stdout=stream, stderr=subprocess.STDOUT,
                                  timeout=TIMEOUT_SECONDS).returncode
        except subprocess.TimeoutExpired:
            code = f"none, stopped after {TIMEOUT_SECONDS} seconds"

    text = console.read_text(encoding="utf-8", errors="replace")
    report = [f"===== Scenario {scenario}, exit code {code}"]
    report += [line for line in text.splitlines()
               if re.match(r"(PASS|FAIL!|XFAIL|XPASS|SKIP|QFATAL|Totals|\s+(Loc:|Actual|Expected)|GUITEST|.*GUITEST |CUT)", line)
               and not re.match(r"PASS.*(CommandTest::command\(|(?!CommandTest|BugTest)\w+Test::)", line)]
    commands = re.findall(r"^COMMAND (\w+)", text, re.M)
    if commands and "GUITEST finished" not in text:
        report.append(f"FAIL!  : Program crashed or stopped responding after command {commands[-1]}")
    # Program has to finish normally after the tests to detect crashes on exit
    return code == 0 and "GUITEST finished: program exit code 0, failed tests 0" in text, "\n".join(report)


def main() -> int:
    program, atools, out = (Path(arg).resolve() for arg in sys.argv[1:4])
    # Translations are found by the name of the program
    translations = program.parent / "translations"
    languages = []
    for file in sorted(translations.glob("littlenavmap_*.qm")):
        language = file.stem.partition("_")[2]
        if not language.startswith("guitest"):
            shutil.copy(file, translations / f"{program.stem}_{language}.qm")
            languages.append(language)

    scenarios = [*TEST_SCENARIOS, "start", "olddatabase"] + [f"language_{language}" for language in languages]
    if len(sys.argv) > 4:
        scenarios = sys.argv[4:]
    with ThreadPoolExecutor(max_workers=4) as pool:
        results = list(pool.map(lambda scenario: run(scenario, program, atools, out), scenarios))
    for _, report in results:
        print(report)
    failed = [scenario for scenario, (ok, _) in zip(scenarios, results) if not ok]
    print("FAILED scenarios: " + ", ".join(failed) if failed else "All scenarios succeeded")
    return 1 if failed else 0


if __name__ == "__main__":
    # Console on Windows does not support all languages
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
