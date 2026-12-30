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

TIMEOUT_SECONDS = 240
PLAN = "Tutorial VFR Meythet (LFLP) to Challes-les-Eaux (LFLE).lnmpln"
ETC = Path(__file__).resolve().parents[2] / "etc"


# Name, longitude, latitude and altitude in feet
AIRPORTS = {"EDDF": ("Frankfurt", 8.57, 50.03, 364), "EDDS": ("Stuttgart", 9.22, 48.69, 1276),
            "EDDN": ("Nuremberg", 11.08, 49.50, 1046), "EDDM": ("Munich", 11.79, 48.35, 1486)}


# Waypoints between Frankfurt and Munich. The first three are connected by an airway.
WAYPOINTS = {"WAYAA": (9.0, 49.9), "WAYBB": (9.3, 49.8), "WAYCC": (9.6, 49.7), "WAYDD": (9.9, 49.6)}


def insert(db: sqlite3.Connection, table: str, **values):
    """Insert a row and fill all other required columns with simple values"""
    for _, name, sql_type, not_null, default, key in db.execute(f"pragma table_info({table})").fetchall():
        if name not in values and default is None and (not_null or key):
            values[name] = "" if "char" in sql_type.lower() else 1
    db.execute(f"insert into {table} ({','.join(values)}) values ({','.join('?' * len(values))})", list(values.values()))


def create_database(settings: Path, atools: Path, simulator: str, age_days: int):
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
        west, east = 2 * i - 1, 2 * i
        insert(db, "airport", airport_id=i, file_id=1, ident=ident, icao=ident, name=name, lonx=lonx, laty=laty, altitude=altitude,
               left_lonx=lonx - 0.03, right_lonx=lonx + 0.03, top_laty=laty + 0.02, bottom_laty=laty - 0.02, mag_var=0,
               is_closed=0, is_military=0, is_addon=0, num_runway_soft=0, num_runway_water=0, num_helipad=0,
               num_runway_end_closed=0, longest_runway_length=10000, longest_runway_width=150, longest_runway_heading=90,
               longest_runway_surface="C", num_approach=int(i == 1))
        for end, runway, heading, x in ((west, "09", 90, lonx - 0.02), (east, "27", 270, lonx + 0.02)):
            insert(db, "runway_end", runway_end_id=end, name=runway, end_type="P" if end == west else "S", heading=heading,
                   lonx=x, laty=laty, has_closed_markings=0, offset_threshold=0, blast_pad=0, overrun=0)
        insert(db, "runway", runway_id=i, airport_id=i, primary_end_id=west, secondary_end_id=east, surface="C", length=10000,
               width=150, heading=90, pattern_altitude=1000, altitude=altitude, lonx=lonx, laty=laty,
               primary_lonx=lonx - 0.02, primary_laty=laty, secondary_lonx=lonx + 0.02, secondary_laty=laty)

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

    # Magnetic declination of zero for the whole world: number of values followed by floats, see MagDecReader
    count = 360 * 181
    db.execute("insert into magdecl (magdecl_id, reference_time, mag_var) values (1, 0, ?)",
               (struct.pack(">I", count) + bytes(4 * count),))

    loaded = datetime.datetime.now() - datetime.timedelta(days=age_days)
    db.execute("insert into metadata (db_version_major, db_version_minor, last_load_timestamp, data_source) values (?, ?, ?, ?)",
               (major, minor, loaded.isoformat(timespec="milliseconds"), simulator))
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
    elif scenario in ("bugs", "commands", "formats"):
        create_database(settings, atools, "MSFS24", 1)
        # Not the first start and note about donations was hidden 200 days ago
        (settings / "little_navmap.ini").write_text(
            f"[MainWindow]\nFirstApplicationStart=false\n[Options]\nDonationTimestamp={int(time.time()) - 200 * 86400}\n")

    language = scenario.partition("language_")[2] or "en_US"
    env = dict(os.environ, GUITEST_SCENARIO=scenario, GUITEST_PLAN=str(plan), GUITEST_OUT=str(folder / "screenshots"),
               QT_LOGGING_TO_CONSOLE="1", QTEST_FUNCTION_TIMEOUT="120000")
    if os.name != "nt":
        env.update(HOME=str(home), XDG_CONFIG_HOME=str(home / ".config"), XDG_CACHE_HOME=str(home / ".cache"),
                   XDG_DATA_HOME=str(home / ".local/share"))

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
               and not re.match(r"PASS.*(CommandTest::command\(|FormatTest::|GuiTest::)", line)]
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

    scenarios = ["commands", "bugs", "formats", "start", "olddatabase"] + [f"language_{language}" for language in languages]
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
