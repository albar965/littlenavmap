#!/usr/bin/env python3
"""Builds and runs the tests for atools which do not need the Little Navmap windows.

run_atools_tests.py <atools sources> <folder of libatools.a> <output folder> [<base|scenery> [group or test class [Qt Test arguments]]]

qmake and make are searched in the environment variable BUILD_PATH if it is set and in PATH otherwise. Exit code is 0 if all succeeded.
"""

import os
import platform
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
WINDOWS = platform.system() == "Windows"
SCENERY_GROUPS = ("bgl", "database", "files", "dfd", "simconnect")


def find(names: tuple, env: dict) -> str:
    for name in names:
        program = shutil.which(name, path=env["PATH"])
        if program:
            return program
    sys.exit(f"{names[0]} not found")


def build(test: str, folder: Path, env: dict) -> Path:
    """Returns the finished test program or stops with the compiler errors"""
    folder.mkdir(parents=True, exist_ok=True)
    project = HERE / test / f"{test}test.pro"
    commands = [[find(("qmake", "qmake6"), env), str(project), "CONFIG+=release", *os.environ.get("QMAKE_OPTIONS", "").split()],
                [find(("mingw32-make", "make") if WINDOWS else ("make",), env), "-j", os.environ.get("JOBS", "3")]]
    for command in commands:
        result = subprocess.run(command, cwd=folder, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                encoding="utf-8", errors="replace")
        if result.returncode:
            lines = result.stdout.splitlines()
            errors = [line for line in lines if "error" in line or "undefined" in line or "***" in line]
            sys.exit("\n".join((errors or lines[-30:])[:40]))
    return next(path for path in folder.rglob(f"{test}test.exe" if WINDOWS else f"{test}test") if path.is_file())


def report(text: str) -> bool:
    """Prints everything except successful tests. Returns true if there are results and no error."""
    show, totals = False, 0
    for line in text.splitlines():
        if not line.startswith((" ", "..")) and ") : failure location" not in line:
            show = line.startswith(("FAIL", "XPASS", "XFAIL", "Totals", "QFATAL"))
        totals += line.startswith("Totals")
        if show:
            print(line)
    return totals > 0 and "\nFAIL" not in text and "\nXPASS" not in text and "\nQFATAL" not in text


def main() -> int:
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    atools, library, out = (Path(arg).resolve() for arg in sys.argv[1:4])
    env = dict(os.environ, ATOOLS_INC_PATH=str(atools / "src"), ATOOLS_LIB_PATH=str(library), QT_QPA_PLATFORM="offscreen")
    env["PATH"] = os.environ.get("BUILD_PATH", env["PATH"])

    failed = []
    for test in sys.argv[4:5] or ("base", "scenery"):
        program = build(test, out / f"build-{test}", env)
        # Magnetic model is part of the Little Navmap sources
        shutil.copytree(HERE.parent.parent / "wmm", program.parent / "wmm", dirs_exist_ok=True)
        results = out / test
        results.mkdir(parents=True, exist_ok=True)
        if test == "base":
            runs = [("base", [str(results), *sys.argv[5:]])]
        else:
            runs = [(group, [group, *sys.argv[6:]]) for group in sys.argv[5:6] or SCENERY_GROUPS]

        for name, arguments in runs:
            print(f"===== {test} {name}", flush=True)
            log = results / f"{name}.txt"
            log.unlink(missing_ok=True)
            try:
                with open(results / f"{name}-output.txt", "wb") as output:
                    code = subprocess.run([str(program), *arguments], cwd=results, env=env, timeout=300, stdout=output,
                                          stderr=subprocess.STDOUT).returncode
            except subprocess.TimeoutExpired:
                code = "timeout"
            # Base prints to the standard output and scenery writes one file for each group
            if not log.exists():
                log = results / f"{name}-output.txt"
            ok = report(log.read_text(encoding="utf-8", errors="replace"))
            if code != 0 or not ok:
                print(f"FAILED {name}, exit code {code}", flush=True)
                failed.append(name)
    print("FAILED: " + ", ".join(failed) if failed else "All atools tests succeeded")
    return len(failed)


if __name__ == "__main__":
    sys.exit(main())
