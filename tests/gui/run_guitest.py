#!/usr/bin/env python3
"""Runs the GUI test program in separate scenarios with clean settings.

run_guitest.py <path to littlenavmap_guitest> <path to atools sources> <output folder>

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
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

TIMEOUT_SECONDS = 240
PLAN = "Tutorial VFR Meythet (LFLP) to Challes-les-Eaux (LFLE).lnmpln"
ETC = Path(__file__).resolve().parents[2] / "etc"


def create_old_database(settings: Path, atools: Path, age_days: int):
    """Create a X-Plane 12 scenery library having one airport and the given age"""
    header = (atools / "src/fs/db/databasemeta.h").read_text(encoding="utf-8")
    major, minor = (int(re.search(rf"DB_VERSION_{name} = (\d+);", header)[1]) for name in ("MAJOR", "MINOR"))

    folder = settings / "little_navmap_db"
    folder.mkdir(parents=True)
    db = sqlite3.connect(folder / "little_navmap_xp12.sqlite")
    for script in ("create_boundary_schema", "create_nav_schema", "create_ap_schema", "create_meta_schema"):
        db.executescript((atools / f"resources/sql/fs/db/{script}.sql").read_text(encoding="utf-8"))

    # Fill all required columns of the airport with simple values
    values = {"ident": "TEST", "name": "Test Airport", "lonx": 9.0, "laty": 50.0}
    for _, name, sql_type, not_null, _, key in db.execute("pragma table_info(airport)").fetchall():
        if name not in values and (not_null or key):
            values[name] = "" if "char" in sql_type.lower() else 1
    db.execute(f"insert into airport ({','.join(values)}) values ({','.join('?' * len(values))})", list(values.values()))

    # Magnetic declination of zero for the whole world: number of values followed by floats, see MagDecReader
    count = 360 * 181
    db.execute("insert into magdecl (magdecl_id, reference_time, mag_var) values (1, 0, ?)",
               (struct.pack(">I", count) + bytes(4 * count),))

    loaded = datetime.datetime.now() - datetime.timedelta(days=age_days)
    db.execute("insert into metadata (db_version_major, db_version_minor, last_load_timestamp, data_source) values (?, ?, ?, ?)",
               (major, minor, loaded.isoformat(timespec="milliseconds"), "XP12"))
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
        create_old_database(settings, atools, 61)

    env = dict(os.environ, GUITEST_SCENARIO=scenario, GUITEST_PLAN=str(plan), GUITEST_OUT=str(folder / "screenshots"),
               QT_LOGGING_TO_CONSOLE="1", QTEST_FUNCTION_TIMEOUT="120000")
    if os.name != "nt":
        env.update(HOME=str(home), XDG_CONFIG_HOME=str(home / ".config"), XDG_CACHE_HOME=str(home / ".cache"),
                   XDG_DATA_HOME=str(home / ".local/share"))

    command = [str(program), "--settings-path", str(settings), "--log-path", str(folder / "log"),
               "--cache-path", str(folder / "cache"), "--language", "en_US", "--flight-plan", str(plan),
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
               if re.match(r"(PASS|FAIL!|XFAIL|SKIP|QFATAL|Totals|\s+(Loc:|Actual|Expected)|GUITEST|.*GUITEST )", line)]
    # Program has to finish normally after the tests to detect crashes on exit
    return code == 0 and "GUITEST finished: program exit code 0, failed tests 0" in text, "\n".join(report)


def main() -> int:
    program, atools, out = (Path(arg).resolve() for arg in sys.argv[1:4])
    scenarios = ("start", "olddatabase")
    with ThreadPoolExecutor() as pool:
        results = list(pool.map(lambda scenario: run(scenario, program, atools, out), scenarios))
    for _, report in results:
        print(report)
    failed = [scenario for scenario, (ok, _) in zip(scenarios, results) if not ok]
    print("FAILED scenarios: " + ", ".join(failed) if failed else "All scenarios succeeded")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
