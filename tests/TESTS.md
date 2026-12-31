# List of tests with explanations

524 tests in total: 354 for the program itself and 170 for the library atools. Many of them are repeated with different data, so the number in the report is higher.

This list was made on 2026-12-31 from the branch `gui-test` of the copy `victorm81/littlenavmap`.

**How to read it**

- The name on the left is the same as in the report on GitHub and in the code, so a test is easy to find.
- The explanation says what should be correct. If it is not, the test fails.
- The sign ⚠ means that at least one known bug is marked at this place in the original program code. The result on GitHub stays green anyway. There are 122 such tests.
- "Group" is the word used in the command to run only these tests.

## Contents

**The program Little Navmap**

1. Program start and main windows – 8
2. Menu commands – 1
3. Bugs found earlier – 34
4. Context menus and mouse on the map – 22
5. Dialogs and dock windows – 56
6. Options – 26
7. Flight plan formats – 5
8. Search, route, logbook, weather, map – 23
9. Departure, arrival and approach procedures – 20
10. Flight with simulated simulator data – 15
11. Flight along the route and procedures – 13
12. Loading the scenery library in the program – 22
13. Files with userpoints, logbook and airspaces – 24
14. Online networks, tracks and weather from the internet – 46
15. Web server – 39

**The library atools**

16. Calculations on the globe – 21
17. Coordinates, frequencies, runways, ILS – 9
18. Small helpers – 6
19. Work with the database – 6
20. Files and utilities – 15
21. Weather – 5
22. BGL scenery files – 22
23. Creating the scenery database for FSX, Prepar3D and MSFS – 40
24. Other scenery files – 19
25. Navigraph database – 17
26. Data from the simulator (without the simulator itself) – 10

# The program Little Navmap

## 1. Program start and main windows

Group: `start, olddatabase, language_…`. File: [tests/gui/guitest.cpp](gui/guitest.cpp)

| Test | What should be correct |
|---|---|
| `translation` | The translation was really loaded |
| `startupWithoutErrors` | The program starts without error messages |
| `oldDatabase` | If the database is older than 60 days, the program says so and shows the age in days |
| `menus` | All menus open and all menu items have names |
| `dockWindows` | All dock windows and tabs are shown one after another |
| `dialogs` | The main dialogs open and close |
| `flightPlan` | The flight plan is loaded at startup, the altitude can be changed and the file is saved correctly |
| `map` | The map is really drawn and not just filled with one color |

## 2. Menu commands

Group: `commands`. File: [tests/gui/commandtest.cpp](gui/commandtest.cpp)

| Test | What should be correct |
|---|---|
| `command` | Every command of the program is run one after another without a crash |

## 3. Bugs found earlier

Group: `bugs`. File: [tests/gui/bugtest.cpp](gui/bugtest.cpp)

| Test | What should be correct |
|---|---|
| `donationReminderComesBack` | The donation reminder appears again after enough time has passed |
| `databaseAge` | The age of the database is calculated and shown correctly |
| `navigraphWarningHasManualLink` | The warning about the Navigraph database has a link to the manual |
| `restartIsForgottenIfNotQuitting` | If the user decides not to quit, the program forgets the planned restart |
| `runwayLengthSliderMaximum` | The runway length sliders start at their outermost values |
| `trafficPatternAltitudeInMeter` | The traffic pattern altitude is correct if meters are selected |
| `trailBelowSeaLevel` | The aircraft trail is drawn correctly below sea level too |
| `editedWaypointChangesDistance` | The distance is recalculated after editing a waypoint |
| `directToAlternateKeepsIdent` | "Direct to" an alternate airport does not damage its ident |
| `altitudeFollowsEastWestRule` | The cruise altitude follows the east/west rule for VFR and IFR |
| `invalidPositionInPlanIsShown` | The program reports invalid coordinates in a flight plan file |
| `brokenSimBriefAnswer` | A broken SimBrief reply does not close the program |
| `routeStringDialog` | The flight plan matches the text in the route description window |
| `trackIsFoundByName` | An oceanic track is found by its name |
| `procedureSearchFindsLastFixOfTransition` | The procedure search finds the last fix of a transition |
| `printWithoutPreview` | Printing works without the preview |
| `exportFoldersAreIndependent` | The export folders of different formats do not affect each other |
| `fsxExportFolderIsNotMsfs` | No MSFS folder is suggested for FSX |
| `exportDialogUsesCurrentAircraft` | The export dialog uses the current aircraft |
| `brokenProSimFileIsNotOverwritten` | A broken ProSim file is not overwritten when exporting |
| `aircraftPerformanceReset` | Resetting the aircraft performance also resets the fuel units |
| `logbookCancelKeepsAttachments` | "Cancel" in a logbook entry keeps the attached files |
| `logbookCleanupShortFlights` | The logbook cleanup finds flights shorter than the given distance |
| `logbookDistanceFilterInKilometer` | The distance filter in the logbook works correctly in kilometers |
| `logbookStatisticsHeaders` | The table headers of the logbook statistics are correct |
| `logbookKeepsEmptyDate` | An empty date in the logbook stays empty |
| `logbookFuelAsVolume` | Fuel in the logbook is shown correctly in volume units |
| `metarNosigIsNotCavok` | NOSIG in a weather report is not taken for CAVOK ⚠ |
| `interpolatedWeather` | Weather between stations is calculated correctly |
| `interpolatedUnknownWind` | Unknown wind is not treated as calm |
| `weatherTimeLabel` | The source of the weather time is labeled correctly |
| `xplaneParkingTypes` | X-Plane parking types are detected correctly |
| `airspaceFileError` | The program reports an error in an airspace file |
| `onlineDataNearestPacket` | The position closest in time is used for an online aircraft |

## 4. Context menus and mouse on the map

Group: `menus, menusmap, menustables`. File: [tests/gui/menutest.cpp](gui/menutest.cpp)

| Test | What should be correct |
|---|---|
| `menuTexts` | The menu texts match the object under the mouse |
| `menuCommands` | Every enabled context menu item runs without a crash |
| `menuWords` | The menu texts have no repeated words or extra characters ⚠ |
| `menuChangesPlan` | The menu changes the flight plan, undo and redo work |
| `menuAddsMarkers` | Range rings, lines and other markers can be added from the menu |
| `menuDeletesMarkers` | Markers can be removed from the menu |
| `menuShowsObject` | The menu shows the object in the search, in the flight plan table and on the map |
| `menuFiltersSearch` | The menu filters the search by the selected cell |
| `mouseChangesPlan` | A flight plan waypoint can be dragged with the mouse |
| `dragToFreePosition` | A flight plan waypoint can be dragged to an empty place on the map |
| `dragMarkers` | Markers and lines can be dragged, lines at both ends |
| `cancelDrag` | Dragging can be canceled and everything stays in place |
| `dragUserpoint` | A userpoint can be dragged with the mouse |
| `measureDistance` | A measurement line starts and ends correctly, Esc cancels it |
| `clickWithModifier` | A click with Shift and other keys does its own action |
| `wheelAndDoubleClick` | Wheel and double-click change the zoom, the place under the mouse stays |
| `clickShowsInformation` | A click on an object shows information about it |
| `clickAfterEscape` | The next click after Esc works ⚠ |
| `information` | The information window is filled, the "Map" links show the right place |
| `msaUnits` | The MSA altitude has a unit ⚠ |
| `holdingTurnOnce` | The turn direction of a holding is given only once ⚠ |
| `logbookInformation` | Information about a logbook flight is shown completely |

## 5. Dialogs and dock windows

Group: `windows`. File: [tests/gui/windowtest.cpp](gui/windowtest.cpp)

| Test | What should be correct |
|---|---|
| `printOptions` | Each print checkbox adds only its own section |
| `printWeather` | The weather section is printed independently of the overview ⚠ |
| `printColumns` | Only the selected columns are printed |
| `printTableWithoutColumns` | Printing is available even if no columns are selected |
| `printTextSize` | The text size changes when printing ⚠ |
| `printFiles` | The flight plan and the map are printed to a file |
| `tableAsCsv` | The flight plan table is copied as CSV |
| `tableAsHtml` | The flight plan table is written as HTML |
| `insertFlightplan` | One flight plan is inserted into another at the right place ⚠ |
| `insertBrokenFlightplan` | Inserting a broken flight plan does not damage the current one |
| `labelLinks` | The links above the flight plan table show departure and destination on the map |
| `profileKeys` | Keys control the elevation profile |
| `profileWheel` | The mouse wheel changes the zoom of the profile |
| `profileMouse` | The profile can be moved with the mouse, a double-click shows the place on the map |
| `profileTooltip` | The tooltip on the profile is correct and stays inside the window |
| `profileButtons` | The profile buttons work |
| `touchAreas` | The touch areas at the map edges move the map and go through the history |
| `selectionMenu` | A selection menu appears if there are several objects under the mouse |
| `performanceFile` | The aircraft performance file is saved and loaded |
| `performanceBrokenFile` | A broken performance file does not disturb the program ⚠ |
| `performanceMerge` | Performance data of two files is merged |
| `performanceMergeKeepsChanged` | The mark for unsaved changes is not lost after merging ⚠ |
| `performanceMergeUnits` | Fuel units are handled correctly when merging ⚠ |
| `performanceCreate` | New performance data is created, "Cancel" changes nothing |
| `randomFlightSearch` | The random flight search follows the conditions ⚠ |
| `randomFlight` | A random flight becomes a flight plan |
| `randomFlightAgain` | "Search again" does not offer the same flight |
| `multiExport` | The flight plan is exported to several formats at once |
| `multiExportDialog` | The export options dialog saves and discards changes |
| `userpointAdd` | A userpoint is added |
| `userpointEditMultiple` | When editing several userpoints only the checked fields change ⚠ |
| `userpointDialogLabels` | The labels are correct, invalid coordinates cannot be saved ⚠ |
| `logbookEditMultiple` | Several logbook entries are edited at once |
| `logbookEditOne` | When editing one entry the other values do not change |
| `logbookResetUnits` | After a reset the numbers are shown in the selected units ⚠ |
| `logbookPlanFilename` | The right file name is suggested for an attached flight plan ⚠ |
| `logbookAirportStatus` | The airport in a logbook entry is found by its ident |
| `logbookStatisticsCopy` | The logbook statistics are copied to the clipboard |
| `gpxLoadAndSave` | A GPX file is saved and loaded ⚠ |
| `gpxTrail` | A trail is loaded from GPX, the program asks before replacing the old one |
| `markersFile` | Map markers are saved to a file and loaded without loss |
| `markersSettings` | Markers from old settings are loaded |
| `markersSelection` | Only the selected types of markers are loaded |
| `resetMessages` | Hidden messages can be turned on again ⚠ |
| `textDialog` | The dialog with a text and a "do not show again" checkbox works |
| `createFolders` | The program creates the folders for its files |
| `navigraphQuestion` | The question about the Navigraph database matches what the button does ⚠ |
| `airportTextIdent` | The airport name shows the right ident |
| `routeString` | The route description is built correctly |
| `routeStringWithoutAirports` | The route description is also built without airports |
| `symbols` | The symbols of airports and other objects are drawn correctly |
| `windBarbs` | The number of barbs on the wind symbol matches the speed |
| `windPointer` | The wind arrow shows where the wind comes from |
| `weatherIcons` | VFR, MVFR, IFR and LIFR conditions have different colors |
| `airportDiagram` | Each airport diagram option removes only its own object |
| `airportDiagramTexts` | The diagram has names for taxiways, parking and the tower |

## 6. Options

Group: `options`. File: [tests/gui/optiontest.cpp](gui/optiontest.cpp)

| Test | What should be correct |
|---|---|
| `value` | Each option can be changed, is passed to the program and is shown again ⚠ |
| `labels` | The same for checkboxes in lists: the label matches the action |
| `noMapThemeKeys` | Reading an empty table of map keys does not crash the program ⚠ |
| `restart` | All options are kept after a restart |
| `closeWithoutChange` | Without changes the dialog closes without questions |
| `closeWithChange` | With changes the program asks what to do with them |
| `rejectAircraftClick` | Discarded changes do not come back ⚠ |
| `closeAfterApply` | After "Apply" there are no needless questions |
| `resetButton` | The reset button brings back the previous values |
| `defaultsButton` | The default values take effect only after confirmation |
| `units` | Numbers are converted when the units change |
| `unitsInWindows` | The new units are visible in all windows |
| `zoomDistance` | The map zoom is set in the selected units |
| `textSize` | The text size changes |
| `flightplanColor` | The selected flight plan color is visible on the map |
| `colorButtons` | The color buttons are enabled and disabled together with their options |
| `fonts` | The selected font is used |
| `pages` | Each line of the list opens its own options page |
| `search` | The search in the options finds the right pages |
| `sceneryFolders` | Scenery folders are added and removed |
| `pathMessages` | There is a clear message about a wrong folder or file |
| `selectFiles` | A file is selected, "Cancel" changes nothing |
| `flightplanNames` | The pattern for flight plan file names works ⚠ |
| `onlineUpdateRate` | Updates that are too frequent are not allowed for official networks |
| `enabledWidgets` | Fields are enabled only when they are needed |
| `mapboxStyle` | A Mapbox style is entered in a dialog with two fields |

## 7. Flight plan formats

Group: `formats`. File: [tests/gui/formattest.cpp](gui/formattest.cpp)

| Test | What should be correct |
|---|---|
| `exportAll` | The flight plan is exported to all formats, the waypoints in the file are correct |
| `saveAndLoad` | A saved flight plan is the same after loading |
| `blackBoxCoordinates` | Coordinates in the BlackBox format are written exactly |
| `truncatedFms3` | A truncated FMS 3 file does not crash the program |
| `damagedFile` | A file cut off at a hundred places does not crash the program |

## 8. Search, route, logbook, weather, map

Group: `results`. File: [tests/gui/resulttest.cpp](gui/resulttest.cpp)

| Test | What should be correct |
|---|---|
| `airportText` | The airport text search finds the right airports |
| `airportFilters` | The airport filters work correctly |
| `airportSorting` | The airport list is sorted correctly |
| `airportDistance` | The airport search by distance is correct ⚠ |
| `airportDistanceDirectionAndUnit` | Direction and distance unit are taken into account |
| `nearestAirports` | The nearest airports are found correctly ⚠ |
| `navaids` | The search for navaids and waypoints is correct |
| `calculateRoute` | A route along airways is calculated correctly ⚠ |
| `calculateRadioRoute` | A route along radio navaids is calculated correctly |
| `trackUsesAirway` | A track along an airway uses its altitudes and direction |
| `distanceAndCourse` | Distances and courses in the flight plan are correct |
| `alternateIsNotPartOfDistance` | The alternate airport is not part of the route distance |
| `profileWithoutWind` | Climb, descent, time and fuel without wind |
| `profileWithWind` | The same with wind |
| `windInterpolation` | Wind between altitudes is calculated correctly |
| `windTooStrong` | Legs that cannot be flown because of strong wind are marked |
| `logbook` | Recording, search and totals of the logbook are correct |
| `metar` | A weather report is read correctly |
| `metarStations` | The right station and the latest report are used |
| `bestRunway` | The runway for the wind is selected correctly |
| `mapPositions` | Points on the screen and coordinates match |
| `mapObjects` | Objects are drawn at their places |
| `mapShowsFlightPlan` | The whole flight plan fits on the map |

## 9. Departure, arrival and approach procedures

Group: `procedures`. File: [tests/gui/proceduretest.cpp](gui/proceduretest.cpp)

| Test | What should be correct |
|---|---|
| `legTypes` | Legs of all types are calculated correctly |
| `interceptLeg` | A leg intercepting another course is calculated correctly |
| `legsOfProcedures` | The legs of a procedure are in the right order ⚠ |
| `distances` | The distances in procedures are correct |
| `restrictions` | Altitude and speed restrictions are read correctly |
| `restrictionTexts` | The texts of all kinds of restrictions are correct |
| `procedureTexts` | Names, distances and remarks of procedures are correct |
| `drawing` | Procedures are drawn on the map |
| `addToPlan` | A procedure is added to the flight plan |
| `addToEmptyPlan` | A procedure sets the airport of an empty flight plan |
| `saveAndLoad` | A flight plan with procedures is saved and loaded |
| `runwaySelection` | If a procedure is for all runways, the program asks for a runway |
| `customApproach` | A custom approach is created correctly |
| `customDeparture` | A custom departure is created correctly |
| `missedVectors` | Radar vectors after a missed approach do not make the flight plan longer ⚠ |
| `departureInPlan` | The departure starts at the right runway end |
| `convertToWaypoints` | A procedure is converted to normal waypoints |
| `removeFromPlan` | Deleting one leg removes the whole procedure |
| `drawPlan` | The procedures of the flight plan are visible, the missed approach only if enabled |
| `information` | The information about a procedure and the courses are correct |

## 10. Flight with simulated simulator data

Group: `flight`. File: [tests/gui/flighttest.cpp](gui/flighttest.cpp)

| Test | What should be correct |
|---|---|
| `connectToServer` | The program connects to a fake simulator |
| `activeLeg` | The active leg changes at the right time |
| `crossTrackAndTooFar` | The cross track error is correct, the calculation stops far away from the route |
| `progressText` | Distance, time, fuel and altitude in the flight progress are correct |
| `nextWaypointRealTime` | The time to the next waypoint is correct, the time fields can be turned off one by one ⚠ |
| `descentPath` | The deviation from the descent path is correct |
| `endurance` | The endurance and range for the fuel on board are correct |
| `profile` | The aircraft and the trail are at their places in the elevation profile |
| `turnPath` | The turn path is drawn on the map while the aircraft is turning |
| `takeoffAndLanding` | Takeoff and landing give one logbook entry |
| `trail` | The aircraft trail is recorded correctly |
| `userAircraftOnMap` | The map follows the aircraft |
| `otherAircraft` | Other aircraft are drawn and described ⚠ |
| `weatherByNetwork` | The simulator weather is requested over the network |
| `disconnectFromServer` | With invalid data the connection is closed with a message |

## 11. Flight along the route and procedures

Group: `routeflight`. File: [tests/gui/routeflighttest.cpp](gui/routeflighttest.cpp)

| Test | What should be correct |
|---|---|
| `approachSequence` | The legs of approach, transition and missed approach follow in order |
| `hiddenMissed` | A hidden missed approach is not used |
| `hold` | The next leg is activated after the holding |
| `arc` | The distance on an arc is measured along the arc ⚠ |
| `alternate` | A flight to the alternate airport is handled correctly |
| `singleAirport` | A flight plan with only one airport works |
| `nearestLeg` | After leaving the route the nearest leg is found |
| `altitudes` | Climb and descent are calculated correctly |
| `altitudeAtWaypoint` | The altitude exactly above a waypoint is correct |
| `verticalPath` | The vertical path of the approach is taken into account |
| `restrictions` | The restrictions of arrival and approach are followed |
| `departureRestriction` | A departure restriction above the cruise altitude is handled |
| `planErrors` | There is a message if the profile cannot be flown |

## 12. Loading the scenery library in the program

Group: `scenery`. File: [tests/gui/scenerytest.cpp](gui/scenerytest.cpp)

| Test | What should be correct |
|---|---|
| `simulatorPaths` | The simulator folders are found |
| `infoOfEmptyDatabase` | Information about an empty database does not crash the program ⚠ |
| `loadXplane12` | The X-Plane 12 scenery is loaded |
| `contentXplane12` | Everything in the X-Plane 12 database is correct: airports, runways, parking, navaids ⚠ |
| `loadXplane11` | The X-Plane 11 scenery is loaded |
| `contentXplane11` | Everything in the X-Plane 11 database is correct ⚠ |
| `loadingReportXplane11` | The loading report for X-Plane 11 is correct |
| `loadInactive` | Disabled scenery is loaded only if the option is set |
| `includeAndExclude` | Included and excluded folders are taken into account |
| `customData` | Newer navdata in Custom Data is used before the default data |
| `discardAfterLoading` | Discarding the new database leaves the old one untouched |
| `cancelLoading` | Canceling the loading keeps the old database |
| `failedLoading` | The old database stays if loading fails |
| `invalidPaths` | There is a message about a wrong simulator folder |
| `databaseInfo` | The number of objects in the database information is correct |
| `switchSimulator` | Switching between simulators works |
| `simulatorFilePaths` | The file folders of each simulator are found correctly |
| `runwayIndexPointers` | The runway search does not return pointers to invalid memory ⚠ |
| `nearestRunways` | The nearest runways are found correctly |
| `bestRunway` | The runway for the aircraft is selected correctly |
| `startPositions` | The start positions are found correctly |
| `parkingNames` | Parking positions are found by name |

## 13. Files with userpoints, logbook and airspaces

Group: `datafiles`. File: [tests/gui/datafiletest.cpp](gui/datafiletest.cpp)

| Test | What should be correct |
|---|---|
| `userpointCsvImport` | Userpoints are loaded from CSV |
| `userpointCsvUndo` | Loading userpoints can be undone |
| `userpointCsvInvalid` | An invalid userpoint CSV gives a clear error |
| `userpointCsvRoundTrip` | Userpoints do not change after saving and loading |
| `userpointCsvAppend` | Userpoints are added to the end of a CSV file |
| `userpointXplaneImport` | Userpoints are loaded from an X-Plane file |
| `userpointXplaneInvalid` | An invalid X-Plane userpoint file is handled |
| `userpointXplaneExport` | Userpoints are saved for X-Plane |
| `userpointGarmin` | Garmin userpoints are read and written by Garmin's rules |
| `userpointBglXml` | Userpoints are saved as XML for building a BGL |
| `logbookCsvImport` | The logbook is loaded from CSV |
| `logbookCsvInvalid` | An invalid logbook CSV gives a clear error |
| `logbookCsvRoundTrip` | The logbook does not change after saving and loading |
| `logbookXplaneImport` | The X-Plane logbook is loaded ⚠ |
| `airspaceOpenAir` | OpenAir airspaces are loaded |
| `airspaceOpenAirGeometry` | Circles and arcs of airspaces are built correctly |
| `airspaceOpenAirComments` | Comments in an OpenAir file do no harm ⚠ |
| `airspaceOpenAirEmptyLine` | Empty lines in an OpenAir file do no harm ⚠ |
| `airspaceOpenAirErrors` | There is a message about errors in an OpenAir file ⚠ |
| `airspaceIvao` | IVAO airspaces are loaded |
| `airspaceVatsim` | VATSIM airspaces are loaded |
| `pluginCopy` | The X-Plane plugin is copied, the user's settings stay |
| `pluginInstaller` | Little Xpconnect is installed in X-Plane, the old version is removed |
| `pluginInstallerInvalid` | A wrong X-Plane folder gives a message when installing the plugin |

## 14. Online networks, tracks and weather from the internet

Group: `online`. File: [tests/gui/onlinetest.cpp](gui/onlinetest.cpp)

| Test | What should be correct |
|---|---|
| `textStatus` | The network status file is read correctly |
| `textVatsim` | The VATSIM text format is read |
| `textFacilityTypes` | The types of ATC facilities are detected correctly |
| `textIvao` | The IVAO text format is read |
| `textOldFileIsIgnored` | A network file that is not newer than the last one is skipped |
| `textArrivalAfterMidnight` | An arrival after midnight is calculated correctly ⚠ |
| `textPrefileKeepsOnlineAircraft` | A prefiled flight plan does not remove an aircraft in flight ⚠ |
| `textAirportsAreNoServers` | Airports do not get into the list of servers ⚠ |
| `idsAreKept` | An aircraft keeps its number after an update |
| `jsonVatsim` | The new VATSIM format (JSON) is read |
| `jsonLastControllerLeaves` | The last controller disappears from the map after going offline ⚠ |
| `jsonIvao` | The new IVAO format (JSON) is read ⚠ |
| `jsonIvaoWithoutDeparture` | IVAO data without a departure airport does no harm ⚠ |
| `jsonBroken` | Broken JSON does not disturb the program |
| `downloadVatsim` | Downloading VATSIM data works |
| `downloadIvao` | Downloading IVAO data works |
| `downloadCustomStatus` | A custom network with a status file works |
| `downloadCustom` | A custom network with a direct link works |
| `downloadMissingFile` | A message appears if the file does not exist |
| `networkDisabled` | Nothing is downloaded if the network is turned off |
| `mapIsUpdatedAfterServerDownload` | The map is updated after a download |
| `search` | The search for online aircraft and controllers is correct |
| `aircraftInformation` | The information about a VATSIM aircraft is correct |
| `centerInformation` | The information about a controller is correct |
| `aircraftInformationIvao` | The information about an IVAO aircraft is correct ⚠ |
| `shadowAircraft` | The own aircraft is not shown a second time from the network ⚠ |
| `shadowDisabled` | If this is turned off, no duplicates are searched |
| `tracksNat` | North Atlantic tracks are read |
| `tracksNatNewYear` | Tracks around New Year get the right dates ⚠ |
| `tracksInvalid` | Tracks without date and altitudes do not disturb the program |
| `tracksPacots` | Pacific tracks are read |
| `trackDownload` | Tracks are downloaded and put together from parts |
| `trackDownloadOnlyValid` | Only valid tracks are shown if this is selected |
| `trackDownloadErrors` | A track download error is reported once |
| `weatherDownloads` | Weather is downloaded from all sources |
| `weatherActiveSky` | Active Sky weather is read, the latest one is used |
| `weatherXplane` | X-Plane 11 and 12 weather is read from the right file |
| `windManual` | Manually set wind is calculated correctly |
| `windLevels` | The wind levels by altitude are selected correctly |
| `windStateIsRestored` | The wind settings are kept after a restart |
| `windStack` | The wind at the flight plan waypoints is shown correctly |
| `windInformation` | The information about wind is correct |
| `windBarbsFollowSettings` | The wind barbs on the map follow the settings |
| `windFile` | The wind file is read: latitude, longitude, levels, errors |
| `updateCheck` | The check for a new program version works |
| `updateIgnore` | A skipped version is not offered again |

## 15. Web server

Group: `web`. File: [tests/gui/webtest.cpp](gui/webtest.cpp)

| Test | What should be correct |
|---|---|
| `statusInMenu` | The server is turned on and off from the menu |
| `addressIfHostIsSet` | The address is correct if the server is limited to one interface ⚠ |
| `addressText` | The server address is shown correctly |
| `portAlreadyUsed` | There is a message if the port is already used ⚠ |
| `protocolErrors` | The server answers invalid requests with an error |
| `largeHeaderIsRejected` | A request that is too large is rejected ⚠ |
| `connectionIsKept` | The connection is used again |
| `severalRequestsAtOnce` | Several requests in a row are handled |
| `severalClients` | Several visitors work at the same time |
| `staticFiles` | Normal files of the website are delivered correctly |
| `staticFilesMaximumAge` | The time the browser keeps files is correct ⚠ |
| `missingAndForbidden` | Missing files and files outside the website are not accessible |
| `allPagesWithoutPlaceholders` | No unfilled placeholders are left on the pages |
| `plugins` | The list of website plugins is correct |
| `ownPages` | Pages with own templates work |
| `refreshIsKeptInSession` | The refresh rate is remembered for each visitor |
| `airportPage` | The airport page is correct |
| `airportPageShowsTextOnly` | Text from the address does not get into the page code (protection) ⚠ |
| `aircraftAndFlightplanPage` | The aircraft and flight plan pages are correct |
| `ownPagesDone` | Helper step: brings back the normal website pages |
| `mapImage` | The map image is created |
| `mapImageAirportLowerCase` | The airport ident can be written in lower case ⚠ |
| `mapImageUnknownFormat` | An unknown image format is handled ⚠ |
| `mapImageAircraft` | The map in the image is centered on the aircraft ⚠ |
| `mapImageErrors` | Wrong image parameters give an error |
| `mapImageAirportErrorText` | The error text for an unknown airport is correct ⚠ |
| `mapImageSession` | Map movement and zoom are remembered for each visitor |
| `apiPaths` | The addresses for other programs (API) answer correctly |
| `apiAirport` | The API returns correct airport data |
| `apiAirportWeather` | The API returns the airport weather ⚠ |
| `apiSimulator` | The API returns the aircraft data |
| `apiUserInterface` | The API returns the map position |
| `apiMapImage` | The API returns the map image ⚠ |
| `apiMapFeatures` | The API returns the objects in a given area ⚠ |
| `apiMapFeature` | The API returns one selected object ⚠ |
| `templates` | The page templates are filled correctly |
| `qrCode` | The QR code with the address is created correctly |
| `qrCodeDialog` | The dialog with the QR code works |
| `encryptedPage` | The website works over an encrypted connection |

# The library atools

## 16. Calculations on the globe

Group: `base`. File: [tests/atools/base/geotest.cpp](atools/base/geotest.cpp)

| Test | What should be correct |
|---|---|
| `distanceAndCourse` | Distance and course between points |
| `endpoint` | Point at a given distance and course |
| `spatialIndex` | The fast search for nearest points gives the same answer as checking all points ⚠ |
| `poles` | Calculations near the poles ⚠ |
| `interpolate` | Points and altitudes in between on a line |
| `rhumb` | Line of constant course |
| `crossTrack` | Distance to the side of a line |
| `radials` | Crossing of navaid radials |
| `degMinSec` | Degrees, minutes and seconds |
| `stream` | Coordinates are written and read without loss |
| `antiMeridian` | Date line |
| `rectBasic` | Rectangles on the map |
| `rectWhole` | Rectangle for the whole world ⚠ |
| `rectInflateMeter` | A rectangle is enlarged by a given distance ⚠ |
| `circleLineString` | Circles, arcs and polylines ⚠ |
| `angles` | Angles and course differences ⚠ |
| `wind` | Wind correction and ground speed |
| `units` | Conversion of units |
| `speeds` | Indicated airspeed, true airspeed and Mach number ⚠ |
| `sun` | Sunrise and sunset |
| `misc2d` | Distances and lines on a plane |

## 17. Coordinates, frequencies, runways, ILS

Group: `base`. File: [tests/atools/base/fsutiltest.cpp](atools/base/fsutiltest.cpp)

| Test | What should be correct |
|---|---|
| `parseFormats` | Coordinates are read from known formats ⚠ |
| `anyFormat` | Coordinates are understood in any usual notation |
| `writeFormats` | Coordinates are written correctly and can be read back ⚠ |
| `runways` | Runway names and their variants ⚠ |
| `speedAltitude` | Speed and altitude in the route description ⚠ |
| `names` | Airport names, detection of military airports ⚠ |
| `codes` | Transponder codes, frequencies and waypoint flags |
| `ils` | The ILS feathers are built correctly |
| `morse` | Navaid ident in Morse code |

## 18. Small helpers

Group: `base`. File: [tests/atools/base/helpertest.cpp](atools/base/helpertest.cpp)

| Test | What should be correct |
|---|---|
| `rounding` | Rounding and scale steps |
| `lists` | Work with lists ⚠ |
| `strings` | Work with text |
| `files` | Names of files and folders ⚠ |
| `dates` | Dates and simulator time ⚠ |
| `font` | Cutting and wrapping text |

## 19. Work with the database

Group: `base`. File: [tests/atools/base/sqltest.cpp](atools/base/sqltest.cpp)

| Test | What should be correct |
|---|---|
| `scripts` | SQL scripts are run ⚠ |
| `util` | Helpers for tables and queries |
| `transaction` | Changes are saved or undone as a whole |
| `record` | Database records |
| `exporting` | Export to CSV ⚠ |
| `undo` | Undo and redo of changes ⚠ |

## 20. Files and utilities

Group: `base`. File: [tests/atools/base/utiltest.cpp](atools/base/utiltest.cpp)

| Test | What should be correct |
|---|---|
| `props` | A set of properties is saved and loaded ⚠ |
| `crypt` | Text encryption ⚠ |
| `version` | Comparing version numbers |
| `caches` | Temporary storage and moving average ⚠ |
| `csv` | Reading CSV |
| `html` | Creating HTML ⚠ |
| `polygon` | Polygons ⚠ |
| `xml` | Reading XML, a broken file does not hang the program ⚠ |
| `files` | Copying and deleting folders |
| `watcher` | Watching a file for changes |
| `binary` | Reading binary files |
| `ini` | Reading INI files ⚠ |
| `zip` | Unpacking compressed data ⚠ |
| `gpx` | GPX files ⚠ |
| `settings` | Settings are saved exactly |

## 21. Weather

Group: `base`. File: [tests/atools/base/weathertest.cpp](atools/base/weathertest.cpp)

| Test | What should be correct |
|---|---|
| `parser` | Reading a METAR ⚠ |
| `fsx` | FSX and Prepar3D weather ⚠ |
| `index` | Finding the nearest station and calculating between stations ⚠ |
| `clearSky` | A clear sky is detected correctly |
| `xplane` | X-Plane weather files |

## 22. BGL scenery files

Group: `scenery bgl`. File: [tests/atools/scenery/bgltest.cpp](atools/scenery/bgltest.cpp)

| Test | What should be correct |
|---|---|
| `converterNumbers` | Numbers and coordinates of the file are converted correctly |
| `header` | File header |
| `damagedFiles` | Damaged files do not crash the program |
| `duplicateIdents` | Many equal airports in one file are treated as an error |
| `airportFsx` | FSX airport |
| `airportHeaderVariants` | Kinds of airport records in different simulators |
| `runwayRecord` | Runway: size, lights, markings |
| `runwayP3dv4AndMsfs` | Prepar3D 4 and MSFS runways |
| `parkingVariants` | All kinds of parking |
| `taxiVariants` | All kinds of taxiways |
| `approachRecord` | Approach |
| `dmeTransition` | Transition along a DME arc |
| `navaids2024` | MSFS 2024 navaids |
| `airwayWaypointAirportIdent` | Airport ident of an airway waypoint ⚠ |
| `tacanP3d` | TACAN in Prepar3D |
| `vorMsfsFlags` | Kinds of VOR in MSFS |
| `deleteRecord` | Record that deletes old airport data |
| `namelist` | Countries, cities and regions |
| `boundaryRecord` | Airspace |
| `boundarySmallFile` | Small file with airspaces ⚠ |
| `boundaryText` | Airspace names ⚠ |
| `marker` | Marker beacon |

## 23. Creating the scenery database for FSX, Prepar3D and MSFS

Group: `scenery database`. File: [tests/atools/scenery/databasetest.cpp](atools/scenery/databasetest.cpp)

| Test | What should be correct |
|---|---|
| `files` | List of files and scenery areas |
| `airportRow` | Airport data ⚠ |
| `runways` | Runways |
| `facilities` | Frequencies, parking, taxiways, helipads |
| `aprons` | Aprons ⚠ |
| `approaches` | Approaches |
| `legDistance` | Length of approach legs ⚠ |
| `ils` | ILS feathers |
| `navaids` | Navaids |
| `waypointsAndAirways` | Waypoints and airways |
| `navSearch` | All navaids and waypoints get into the search |
| `noOrphans` | The database has no records without an owner |
| `magneticVariation` | Magnetic declination |
| `variationFile` | The simulator's declination file, or the world model if it fails |
| `namelist` | Country, region and city of an airport |
| `addonReplacesRunways` | An add-on replaces the runways ⚠ |
| `addonKeepsRunways` | An add-on without runways keeps the old ones ⚠ |
| `addonComCount` | The number of frequencies is correct after an add-on ⚠ |
| `addonReplacesApproaches` | An add-on replaces the approaches |
| `addonAddsApproach` | An add-on adds an approach ⚠ |
| `addonAllFlags` | An add-on replaces everything at once |
| `addonFlag` | An airport in a default folder is not treated as an add-on |
| `addonExcludedInOptions` | An excluded add-on is not highlighted ⚠ |
| `excludedByOptions` | Objects excluded in the options are not loaded |
| `readInactive` | Disabled scenery is read if this is selected |
| `ilsWithoutLocalizer` | ILS without a localizer ⚠ |
| `ilsIncomplete` | Incomplete ILS ⚠ |
| `helipadStartId` | A helipad is linked to its start position |
| `thresholdLength` | Displaced runway threshold ⚠ |
| `comNameWithBlank` | Frequency name with a space ⚠ |
| `comAtEndOfFile` | Frequency name at the very end of the file ⚠ |
| `damagedFileIsReported` | There is a message about a damaged file |
| `missingArea` | There is a message about a missing scenery folder, the rest is loaded |
| `abortEverywhere` | Loading can be canceled at every step |
| `progressGrows` | The progress bar only grows ⚠ |
| `validationAndIndexes` | Checking and compacting the finished database |
| `schemaOnly` | An empty database is created |
| `checkPaths` | Checking the simulator folder and settings file |
| `duplicateNavaids` | Duplicate navaids are removed |
| `tacanMerge` | VOR and TACAN at the same place are merged ⚠ |

## 24. Other scenery files

Group: `scenery files`. File: [tests/atools/scenery/scenefilestest.cpp](atools/scenery/scenefilestest.cpp)

| Test | What should be correct |
|---|---|
| `sceneryCfg` | The file scenery.cfg is read ⚠ |
| `sceneryCfgErrors` | Errors in scenery.cfg are handled |
| `addonCfg` | Add-on file add-ons.cfg ⚠ |
| `addonXml` | Add-on file add-on.xml |
| `contentXml` | Order and disabling of MSFS packages |
| `layoutAndManifest` | Files layout.json and manifest.json ⚠ |
| `languageFile` | MSFS language file |
| `materialLibrary` | MSFS runway surfaces |
| `fileResolver` | Finding scenery files in folders |
| `optionsFromSettings` | Loading options from a file ⚠ |
| `optionsGui` | Files and folders excluded by the user |
| `msfsBase` | MSFS base scenery ⚠ |
| `msfsCommunity` | Add-ons in the Community folder |
| `msfsNavigraph` | Navigraph data in MSFS is detected |
| `msfsSid` | SID: the common waypoint is not repeated ⚠ |
| `msfsSidNotConnected` | SID with parts that are not connected ⚠ |
| `msfsStar` | STAR arrival |
| `msfsStarNotConnected` | STAR with parts that are not connected ⚠ |
| `msfsIlsHeadingAndName` | Heading and name of an ILS in MSFS |

## 25. Navigraph database

Group: `scenery dfd`. File: [tests/atools/scenery/dfdtest.cpp](atools/scenery/dfdtest.cpp)

| Test | What should be correct |
|---|---|
| `metadata` | Cycle number and validity |
| `mora` | Safe altitudes by map grid |
| `airports` | Airports ⚠ |
| `runways` | Runways |
| `parkingAndCom` | Parking and frequencies |
| `vor` | VOR |
| `ndbAndWaypoint` | NDB and waypoints |
| `ils` | ILS feathers |
| `airways` | Airways |
| `holdings` | Holdings |
| `msa` | Minimum safe altitudes ⚠ |
| `airspaces` | Airspaces |
| `airspaceGeometry` | Shape of airspaces |
| `flightInformationRegions` | Flight information regions |
| `approaches` | Approaches |
| `transitions` | Transitions |
| `sidAndStar` | SID departures and STAR arrivals |

## 26. Data from the simulator (without the simulator itself)

Group: `scenery simconnect`. File: [tests/atools/scenery/simconnecttest.cpp](atools/scenery/simconnecttest.cpp)

| Test | What should be correct |
|---|---|
| `dataPacket` | Aircraft data is transferred without loss |
| `weatherInDataPacket` | Weather is transferred together with the data ⚠ |
| `withoutUserAircraft` | Data without the user aircraft |
| `partialPacket` | Data arriving in parts |
| `wrongPacket` | Invalid data is rejected |
| `longTexts` | Long texts ⚠ |
| `reply` | Reply with a weather request ⚠ |
| `names` | Aircraft names without technical words |
| `sizes` | Aircraft size on the map |
| `fuelFlow` | Fuel flow |

## Separately: translation files

The script `check_translations.py` looks at all translations and checks that placeholders like `%1` were not lost. Without them numbers and names would be missing in the program.
