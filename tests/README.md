# Automatic tests

Tests for Little Navmap and atools based on [Qt Test](https://doc.qt.io/qt-6/qttest-index.html).

| Folder   | Content |
|----------|---------|
| `gui`    | Starts the whole program and tests menus, windows, options, search, flight plans, procedures, scenery loading, web server, online networks and flights with simulated data. |
| `atools` | Console tests for the library atools: geometry, SQL, weather, scenery files and databases. |

All tests are listed with a short explanation in [English](TESTS.md) and [German](TESTS.de.md).

The program itself is not changed. The lines in `littlenavmap.pro` are only used with `CONFIG+=guitest`.
An installed Little Navmap is not touched since the tests use their own settings, database, log and cache folders.

## On GitHub

`.github/workflows/gui-test.yml` builds everything and runs all tests on Linux and Windows for each push and pull request.
This takes around 12 minutes. Nothing has to be installed or configured.

If a run is red:

1. Open the run in the tab "Actions" and click the failed job.
2. Look for lines starting with `FAIL!` or `XPASS` in the failed step. The last line lists the failed scenarios.
3. Screenshots and log files are attached to the run as `gui-test-linux` and `gui-test-windows`.

macOS can be selected when starting the workflow manually, but the tests have never run there yet.

## On your computer

Python 3 is needed in addition to the normal build tools. The examples expect the folders `atools`, `littlenavmap`, `Marble-release`,
`build-atools-release` and `build-littlenavmap-release` next to each other. Run all commands in the folder containing them.

### Build

Build atools and Little Navmap as usual, on Linux and macOS including `make copydata`. Then run qmake again in the same build folder with one more option.
Only the tests are compiled, all other object files are used again:

```
cd build-littlenavmap-release
qmake ../littlenavmap/littlenavmap.pro CONFIG+=release CONFIG+=guitest
make
cd ..
```

Use the same qmake options and environment variables as for the normal program and `mingw32-make` on Windows. The result is the program `littlenavmap_guitest`.
Run qmake without `CONFIG+=guitest` to go back to the normal program.

On Windows, copy `littlenavmap_guitest.exe` into a complete program folder, next to `littlenavmap.exe`. `Qt6Test.dll` is needed there too.

### Run the GUI tests

Use `python` instead of `python3` on Windows.

```
python3 littlenavmap/tests/gui/run_guitest.py build-littlenavmap-release/littlenavmap_guitest atools guitest-result
```

Arguments are the test program, the atools sources and a folder for the results.
Add names of scenarios to run only these, for example only the web server and the options:

```
python3 littlenavmap/tests/gui/run_guitest.py build-littlenavmap-release/littlenavmap_guitest atools guitest-result web options
```

| Scenario | Source file | Content |
|----------|-------------|---------|
| `start`, `olddatabase`, `language_de`, ... | `guitest.cpp` | First start, old database and start in each language |
| `bugs` | `bugtest.cpp` | Bugs found earlier |
| `commands` | `commandtest.cpp` | All commands in the menus |
| `menus`, `menusmap`, `menustables` | `menutest.cpp` | Context menus |
| `windows` | `windowtest.cpp` | Dialogs and dock windows |
| `options` | `optiontest.cpp` | Options dialog |
| `formats` | `formattest.cpp` | Flight plan formats |
| `results` | `resulttest.cpp` | Results of search, route, logbook, weather and map |
| `procedures` | `proceduretest.cpp` | SID, STAR and approaches |
| `flight`, `routeflight` | `flighttest.cpp`, `routeflighttest.cpp` | Flights with simulated aircraft data |
| `scenery`, `datafiles` | `scenerytest.cpp`, `datafiletest.cpp` | Loading of scenery libraries and other files |
| `web`, `online` | `webtest.cpp`, `onlinetest.cpp` | Web server and online networks |

Each scenario has its own folder with `console.txt`, `log` and `screenshots` below the result folder.
Windows open and close while the tests are running. Do not use mouse and keyboard in them.
Put `xvfb-run -a` before the command on a Linux computer without a screen. A window manager like openbox is needed there too.

### Run the atools tests

This builds the tests and runs them. `qmake` and `make` have to be in the `PATH`:

```
python3 littlenavmap/tests/atools/run_atools_tests.py atools build-atools-release atools-result
```

Add `base` or `scenery` to run only one part. A group can be added for `scenery`: `bgl`, `database`, `files`, `dfd` or `simconnect`.

### Check the translations

Looks for missing or wrong placeholders like `%1` in the translation files:

```
python3 littlenavmap/tests/gui/check_translations.py littlenavmap/translations atools/translations
```

## Known bugs

Bugs which are not fixed yet are marked in the tests with `KNOWN_BUG("...")` or `KNOWN("...")`. The text describes the bug.
They are shown as `XFAIL` and do not make the run red.

Once a bug is fixed, the test shows `XPASS` and the run turns red. Remove the line with the mark to correct this.
The test then makes sure that the bug does not come back.

A few bugs crash the program. These checks do not run unless the environment variable `GUITEST_CRASHING` is set to `1`.

## Add a test

* Add a new function below `private slots:` in one of the test classes. Qt Test calls it automatically.
* `testhelp.h` contains helpers to compare numbers and positions and to access map and route.
* Dialogs are closed automatically. Set `dialogAnswer` to click or change something in a dialog first.
* A new GUI test class also has to be added to `littlenavmap.pro`, `bugtest.h`, `guitest.cpp` and `TEST_SCENARIOS` in `run_guitest.py`.
