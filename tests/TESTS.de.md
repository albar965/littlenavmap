# Liste der Tests mit Erklärungen

Insgesamt 524 Tests: 354 für das Programm selbst und 170 für die Bibliothek atools. Viele davon werden mit verschiedenen Daten wiederholt, deshalb ist die Zahl im Bericht größer.

Die Liste wurde am 31.12.2026 anhand des Zweigs `gui-test` der Kopie `victorm81/littlenavmap` erstellt.

**So liest man die Liste**

- Der Name links ist derselbe wie im Bericht auf GitHub und im Code. So lässt sich ein Test leicht finden.
- Die Erklärung sagt, was richtig sein soll. Ist es das nicht, schlägt der Test fehl.
- Das Zeichen ⚠ bedeutet: Im ursprünglichen Programmcode ist an dieser Stelle mindestens ein bekannter Fehler vermerkt. Das Ergebnis auf GitHub bleibt trotzdem grün. Es gibt 122 solche Tests.
- „Gruppe“ ist das Wort, das man im Befehl angibt, um nur diese Tests zu starten.

## Inhalt

**Das Programm Little Navmap**

1. Programmstart und Hauptfenster – 8
2. Menübefehle – 1
3. Früher gefundene Fehler – 34
4. Kontextmenüs und Maus auf der Karte – 22
5. Dialoge und Andockfenster – 56
6. Einstellungen – 26
7. Flugplanformate – 5
8. Suche, Route, Logbuch, Wetter, Karte – 23
9. Abflug-, Ankunfts- und Anflugprozeduren – 20
10. Flug mit nachgebildeten Simulatordaten – 15
11. Flug entlang der Route und der Prozeduren – 13
12. Laden der Szeneriebibliothek im Programm – 22
13. Dateien mit Nutzerpunkten, Logbuch und Lufträumen – 24
14. Online-Netzwerke, Tracks und Wetter aus dem Internet – 46
15. Webserver – 39

**Die Bibliothek atools**

16. Berechnungen auf der Erdkugel – 21
17. Koordinaten, Frequenzen, Bahnen, ILS – 9
18. Kleine Hilfsfunktionen – 6
19. Arbeit mit der Datenbank – 6
20. Dateien und Hilfsmittel – 15
21. Wetter – 5
22. BGL-Szeneriedateien – 22
23. Erstellen der Szeneriedatenbank für FSX, Prepar3D und MSFS – 40
24. Andere Szeneriedateien – 19
25. Navigraph-Datenbank – 17
26. Daten vom Simulator (ohne den Simulator selbst) – 10

# Das Programm Little Navmap

## 1. Programmstart und Hauptfenster

Gruppe: `start, olddatabase, language_…`. Datei: [tests/gui/guitest.cpp](gui/guitest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `translation` | Die Übersetzung wurde wirklich geladen |
| `startupWithoutErrors` | Das Programm startet ohne Fehlermeldungen |
| `oldDatabase` | Ist die Datenbank älter als 60 Tage, meldet das Programm dies und nennt das Alter in Tagen |
| `menus` | Alle Menüs öffnen sich und alle Einträge haben Namen |
| `dockWindows` | Alle Andockfenster und Tabs werden nacheinander angezeigt |
| `dialogs` | Die wichtigsten Dialoge öffnen und schließen sich |
| `flightPlan` | Der Flugplan wird beim Start geladen, die Höhe lässt sich ändern und die Datei wird richtig gespeichert |
| `map` | Die Karte wird wirklich gezeichnet und ist nicht nur einfarbig |

## 2. Menübefehle

Gruppe: `commands`. Datei: [tests/gui/commandtest.cpp](gui/commandtest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `command` | Jeder Befehl des Programms wird nacheinander ausgeführt, ohne dass das Programm abstürzt |

## 3. Früher gefundene Fehler

Gruppe: `bugs`. Datei: [tests/gui/bugtest.cpp](gui/bugtest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `donationReminderComesBack` | Die Spendenerinnerung erscheint wieder, wenn genug Zeit vergangen ist |
| `databaseAge` | Das Alter der Datenbank wird richtig berechnet und angezeigt |
| `navigraphWarningHasManualLink` | Die Warnung zur Navigraph-Datenbank enthält einen Link zum Handbuch |
| `restartIsForgottenIfNotQuitting` | Wird das Beenden abgelehnt, vergisst das Programm den geplanten Neustart |
| `runwayLengthSliderMaximum` | Die Schieberegler für die Bahnlänge stehen anfangs auf den äußersten Werten |
| `trafficPatternAltitudeInMeter` | Die Höhe der Platzrunde stimmt, wenn Meter ausgewählt sind |
| `trailBelowSeaLevel` | Die Flugspur wird auch unter dem Meeresspiegel richtig gezeichnet |
| `editedWaypointChangesDistance` | Nach dem Bearbeiten eines Wegpunkts wird die Entfernung neu berechnet |
| `directToAlternateKeepsIdent` | „Direkt zu“ einem Ausweichflugplatz beschädigt dessen Kennung nicht |
| `altitudeFollowsEastWestRule` | Die Reiseflughöhe folgt der Ost-West-Regel für VFR und IFR |
| `invalidPositionInPlanIsShown` | Das Programm meldet ungültige Koordinaten in einer Flugplandatei |
| `brokenSimBriefAnswer` | Eine fehlerhafte Antwort von SimBrief beendet das Programm nicht |
| `routeStringDialog` | Der Flugplan entspricht dem Text im Fenster der Routenbeschreibung |
| `trackIsFoundByName` | Ein Ozean-Track wird über seinen Namen gefunden |
| `procedureSearchFindsLastFixOfTransition` | Die Prozedursuche findet den letzten Fixpunkt einer Transition |
| `printWithoutPreview` | Drucken funktioniert ohne Vorschau |
| `exportFoldersAreIndependent` | Die Exportordner verschiedener Formate beeinflussen sich nicht |
| `fsxExportFolderIsNotMsfs` | Für FSX wird kein Ordner von MSFS vorgeschlagen |
| `exportDialogUsesCurrentAircraft` | Der Exportdialog verwendet das aktuelle Flugzeug |
| `brokenProSimFileIsNotOverwritten` | Eine beschädigte ProSim-Datei wird beim Export nicht überschrieben |
| `aircraftPerformanceReset` | Beim Zurücksetzen der Flugzeugleistung werden auch die Treibstoffeinheiten zurückgesetzt |
| `logbookCancelKeepsAttachments` | „Abbrechen“ in einem Logbucheintrag behält die angehängten Dateien |
| `logbookCleanupShortFlights` | Die Logbuchbereinigung findet Flüge, die kürzer als die angegebene Entfernung sind |
| `logbookDistanceFilterInKilometer` | Der Entfernungsfilter im Logbuch arbeitet in Kilometern richtig |
| `logbookStatisticsHeaders` | Die Tabellenüberschriften der Logbuchstatistik stimmen |
| `logbookKeepsEmptyDate` | Ein leeres Datum im Logbuch bleibt leer |
| `logbookFuelAsVolume` | Treibstoff im Logbuch wird in Volumeneinheiten richtig angezeigt |
| `metarNosigIsNotCavok` | NOSIG in einer Wettermeldung wird nicht für CAVOK gehalten ⚠ |
| `interpolatedWeather` | Das Wetter zwischen Stationen wird richtig berechnet |
| `interpolatedUnknownWind` | Unbekannter Wind gilt nicht als Windstille |
| `weatherTimeLabel` | Die Quelle der Wetterzeit ist richtig beschriftet |
| `xplaneParkingTypes` | Die Parkplatztypen von X-Plane werden richtig erkannt |
| `airspaceFileError` | Das Programm meldet einen Fehler in einer Luftraumdatei |
| `onlineDataNearestPacket` | Für ein Online-Flugzeug wird die zeitlich nächste Position verwendet |

## 4. Kontextmenüs und Maus auf der Karte

Gruppe: `menus, menusmap, menustables`. Datei: [tests/gui/menutest.cpp](gui/menutest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `menuTexts` | Die Menütexte passen zum Objekt unter der Maus |
| `menuCommands` | Jeder verfügbare Eintrag im Kontextmenü läuft ohne Absturz |
| `menuWords` | Die Menütexte enthalten keine doppelten Wörter oder überflüssigen Zeichen ⚠ |
| `menuChangesPlan` | Das Menü ändert den Flugplan, Rückgängig und Wiederholen funktionieren |
| `menuAddsMarkers` | Über das Menü lassen sich Entfernungsringe, Linien und andere Markierungen hinzufügen |
| `menuDeletesMarkers` | Über das Menü lassen sich Markierungen entfernen |
| `menuShowsObject` | Das Menü zeigt das Objekt in der Suche, in der Flugplantabelle und auf der Karte |
| `menuFiltersSearch` | Das Menü filtert die Suche nach der ausgewählten Zelle |
| `mouseChangesPlan` | Ein Wegpunkt im Flugplan lässt sich mit der Maus verschieben |
| `dragToFreePosition` | Ein Wegpunkt lässt sich an eine freie Stelle der Karte ziehen |
| `dragMarkers` | Markierungen und Linien lassen sich verschieben, Linien an beiden Enden |
| `cancelDrag` | Das Verschieben lässt sich abbrechen und alles bleibt an seinem Platz |
| `dragUserpoint` | Ein Nutzerpunkt lässt sich mit der Maus verschieben |
| `measureDistance` | Eine Messlinie beginnt und endet richtig, Esc bricht sie ab |
| `clickWithModifier` | Ein Klick mit Umschalt und anderen Tasten löst die jeweilige Aktion aus |
| `wheelAndDoubleClick` | Mausrad und Doppelklick ändern den Zoom, die Stelle unter der Maus bleibt |
| `clickShowsInformation` | Ein Klick auf ein Objekt zeigt Informationen dazu |
| `clickAfterEscape` | Der nächste Klick nach Esc funktioniert ⚠ |
| `information` | Das Informationsfenster ist gefüllt, die Links „Karte“ zeigen die richtige Stelle |
| `msaUnits` | Die MSA-Höhe hat eine Einheit ⚠ |
| `holdingTurnOnce` | Die Kurvenrichtung einer Warteschleife wird nur einmal genannt ⚠ |
| `logbookInformation` | Die Informationen zu einem Flug aus dem Logbuch werden vollständig angezeigt |

## 5. Dialoge und Andockfenster

Gruppe: `windows`. Datei: [tests/gui/windowtest.cpp](gui/windowtest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `printOptions` | Jedes Kontrollkästchen beim Drucken fügt nur seinen eigenen Abschnitt hinzu |
| `printWeather` | Der Wetterabschnitt wird unabhängig von der Übersicht gedruckt ⚠ |
| `printColumns` | Nur die ausgewählten Spalten werden gedruckt |
| `printTableWithoutColumns` | Drucken ist auch möglich, wenn keine Spalten ausgewählt sind |
| `printTextSize` | Die Textgröße ändert sich beim Drucken ⚠ |
| `printFiles` | Flugplan und Karte werden in eine Datei gedruckt |
| `tableAsCsv` | Die Flugplantabelle wird als CSV kopiert |
| `tableAsHtml` | Die Flugplantabelle wird als HTML ausgegeben |
| `insertFlightplan` | Ein Flugplan wird an der richtigen Stelle in einen anderen eingefügt ⚠ |
| `insertBrokenFlightplan` | Das Einfügen eines beschädigten Flugplans beschädigt den aktuellen nicht |
| `labelLinks` | Die Links über der Flugplantabelle zeigen Start und Ziel auf der Karte |
| `profileKeys` | Tasten steuern das Höhenprofil |
| `profileWheel` | Das Mausrad ändert den Zoom des Profils |
| `profileMouse` | Das Profil lässt sich mit der Maus bewegen, ein Doppelklick zeigt die Stelle auf der Karte |
| `profileTooltip` | Der Tooltip im Profil stimmt und bleibt im Fenster |
| `profileButtons` | Die Schaltflächen des Profils funktionieren |
| `touchAreas` | Die Berührungsbereiche am Kartenrand bewegen die Karte und blättern im Verlauf |
| `selectionMenu` | Liegen mehrere Objekte unter der Maus, erscheint ein Auswahlmenü |
| `performanceFile` | Die Datei der Flugzeugleistung wird gespeichert und geladen |
| `performanceBrokenFile` | Eine beschädigte Leistungsdatei stört das Programm nicht ⚠ |
| `performanceMerge` | Leistungsdaten aus zwei Dateien werden zusammengeführt |
| `performanceMergeKeepsChanged` | Nach dem Zusammenführen geht die Markierung für ungespeicherte Änderungen nicht verloren ⚠ |
| `performanceMergeUnits` | Beim Zusammenführen werden die Treibstoffeinheiten richtig berücksichtigt ⚠ |
| `performanceCreate` | Neue Leistungsdaten werden angelegt, „Abbrechen“ ändert nichts |
| `randomFlightSearch` | Die Suche nach einem Zufallsflug beachtet die Bedingungen ⚠ |
| `randomFlight` | Aus einem Zufallsflug wird ein Flugplan |
| `randomFlightAgain` | „Erneut suchen“ schlägt nicht denselben Flug vor |
| `multiExport` | Der Flugplan wird in mehrere Formate gleichzeitig exportiert |
| `multiExportDialog` | Der Dialog der Exportoptionen speichert und verwirft Änderungen |
| `userpointAdd` | Ein Nutzerpunkt wird hinzugefügt |
| `userpointEditMultiple` | Beim Bearbeiten mehrerer Nutzerpunkte ändern sich nur die markierten Felder ⚠ |
| `userpointDialogLabels` | Die Beschriftungen stimmen, ungültige Koordinaten lassen sich nicht speichern ⚠ |
| `logbookEditMultiple` | Mehrere Logbucheinträge werden gleichzeitig bearbeitet |
| `logbookEditOne` | Beim Bearbeiten eines Eintrags ändern sich die anderen Werte nicht |
| `logbookResetUnits` | Nach dem Zurücksetzen erscheinen die Zahlen in den gewählten Einheiten ⚠ |
| `logbookPlanFilename` | Für einen angehängten Flugplan wird der richtige Dateiname vorgeschlagen ⚠ |
| `logbookAirportStatus` | Der Flugplatz in einem Logbucheintrag wird über seine Kennung erkannt |
| `logbookStatisticsCopy` | Die Logbuchstatistik wird in die Zwischenablage kopiert |
| `gpxLoadAndSave` | Eine GPX-Datei wird gespeichert und geladen ⚠ |
| `gpxTrail` | Eine Flugspur wird aus GPX geladen, vor dem Ersetzen der alten fragt das Programm nach |
| `markersFile` | Kartenmarkierungen werden in eine Datei gespeichert und verlustfrei geladen |
| `markersSettings` | Markierungen aus alten Einstellungen werden geladen |
| `markersSelection` | Nur die ausgewählten Arten von Markierungen werden geladen |
| `resetMessages` | Ausgeblendete Meldungen lassen sich wieder einschalten ⚠ |
| `textDialog` | Der Dialog mit Text und dem Kästchen „nicht mehr anzeigen“ funktioniert |
| `createFolders` | Das Programm legt die Ordner für seine Dateien an |
| `navigraphQuestion` | Die Frage zur Navigraph-Datenbank passt zur Wirkung der Schaltfläche ⚠ |
| `airportTextIdent` | Im Namen des Flugplatzes steht die richtige Kennung |
| `routeString` | Die Routenbeschreibung wird richtig erstellt |
| `routeStringWithoutAirports` | Die Routenbeschreibung wird auch ohne Flugplätze erstellt |
| `symbols` | Die Symbole von Flugplätzen und anderen Objekten werden richtig gezeichnet |
| `windBarbs` | Die Zahl der Striche am Windsymbol entspricht der Geschwindigkeit |
| `windPointer` | Der Windpfeil zeigt, woher der Wind weht |
| `weatherIcons` | VFR-, MVFR-, IFR- und LIFR-Bedingungen haben verschiedene Farben |
| `airportDiagram` | Jede Option des Flugplatzdiagramms blendet nur ihr eigenes Objekt aus |
| `airportDiagramTexts` | Im Diagramm stehen die Namen von Rollwegen, Parkplätzen und Tower |

## 6. Einstellungen

Gruppe: `options`. Datei: [tests/gui/optiontest.cpp](gui/optiontest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `value` | Jede Einstellung lässt sich ändern, wird an das Programm übergeben und wieder angezeigt ⚠ |
| `labels` | Dasselbe für Kästchen in Listen: Die Beschriftung passt zur Wirkung |
| `noMapThemeKeys` | Das Lesen einer leeren Tabelle mit Kartenschlüsseln bringt das Programm nicht zum Absturz ⚠ |
| `restart` | Alle Einstellungen bleiben nach einem Neustart erhalten |
| `closeWithoutChange` | Ohne Änderungen schließt sich der Dialog ohne Rückfragen |
| `closeWithChange` | Bei Änderungen fragt das Programm, was damit geschehen soll |
| `rejectAircraftClick` | Verworfene Änderungen tauchen nicht wieder auf ⚠ |
| `closeAfterApply` | Nach „Anwenden“ gibt es keine unnötigen Rückfragen |
| `resetButton` | Die Schaltfläche zum Zurücksetzen stellt die vorherigen Werte wieder her |
| `defaultsButton` | Die Standardwerte gelten erst nach der Bestätigung |
| `units` | Zahlen werden beim Wechsel der Einheiten umgerechnet |
| `unitsInWindows` | Die neuen Einheiten sind in allen Fenstern sichtbar |
| `zoomDistance` | Der Kartenzoom wird in den gewählten Einheiten angegeben |
| `textSize` | Die Textgröße ändert sich |
| `flightplanColor` | Die gewählte Farbe des Flugplans ist auf der Karte sichtbar |
| `colorButtons` | Die Farbschaltflächen werden zusammen mit ihren Einstellungen aktiviert und deaktiviert |
| `fonts` | Die gewählte Schrift wird verwendet |
| `pages` | Jede Zeile der Liste öffnet ihre eigene Seite |
| `search` | Die Suche in den Einstellungen findet die richtigen Seiten |
| `sceneryFolders` | Szenerieordner werden hinzugefügt und entfernt |
| `pathMessages` | Zu einem falschen Ordner oder einer falschen Datei gibt es eine verständliche Meldung |
| `selectFiles` | Eine Datei wird ausgewählt, „Abbrechen“ ändert nichts |
| `flightplanNames` | Das Muster für Flugplan-Dateinamen funktioniert ⚠ |
| `onlineUpdateRate` | Für offizielle Netzwerke ist keine zu häufige Aktualisierung möglich |
| `enabledWidgets` | Felder sind nur verfügbar, wenn sie gebraucht werden |
| `mapboxStyle` | Ein Mapbox-Stil wird in einem Dialog mit zwei Feldern eingegeben |

## 7. Flugplanformate

Gruppe: `formats`. Datei: [tests/gui/formattest.cpp](gui/formattest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `exportAll` | Der Flugplan wird in alle Formate exportiert, die Wegpunkte in der Datei stimmen |
| `saveAndLoad` | Ein gespeicherter Flugplan ist nach dem Laden unverändert |
| `blackBoxCoordinates` | Koordinaten im BlackBox-Format werden genau geschrieben |
| `truncatedFms3` | Eine abgeschnittene FMS-3-Datei bringt das Programm nicht zum Absturz |
| `damagedFile` | Eine an hundert Stellen abgeschnittene Datei bringt das Programm nicht zum Absturz |

## 8. Suche, Route, Logbuch, Wetter, Karte

Gruppe: `results`. Datei: [tests/gui/resulttest.cpp](gui/resulttest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `airportText` | Die Textsuche nach Flugplätzen findet das Richtige |
| `airportFilters` | Die Flugplatzfilter arbeiten richtig |
| `airportSorting` | Die Flugplatzliste wird richtig sortiert |
| `airportDistance` | Die Flugplatzsuche nach Entfernung stimmt ⚠ |
| `airportDistanceDirectionAndUnit` | Himmelsrichtung und Entfernungseinheit werden berücksichtigt |
| `nearestAirports` | Die nächsten Flugplätze werden richtig ermittelt ⚠ |
| `navaids` | Die Suche nach Navigationshilfen und Wegpunkten stimmt |
| `calculateRoute` | Eine Route über Luftstraßen wird richtig berechnet ⚠ |
| `calculateRadioRoute` | Eine Route über Funkfeuer wird richtig berechnet |
| `trackUsesAirway` | Ein Track entlang einer Luftstraße übernimmt deren Höhen und Richtung |
| `distanceAndCourse` | Entfernungen und Kurse im Flugplan stimmen |
| `alternateIsNotPartOfDistance` | Der Ausweichflugplatz zählt nicht zur Routenlänge |
| `profileWithoutWind` | Steigflug, Sinkflug, Zeit und Treibstoff ohne Wind |
| `profileWithWind` | Dasselbe mit Wind |
| `windInterpolation` | Der Wind zwischen den Höhen wird richtig berechnet |
| `windTooStrong` | Abschnitte, die wegen starken Winds nicht fliegbar sind, werden gekennzeichnet |
| `logbook` | Aufzeichnung, Suche und Summen des Logbuchs stimmen |
| `metar` | Eine Wettermeldung wird richtig ausgewertet |
| `metarStations` | Die richtige Station und die neueste Meldung werden verwendet |
| `bestRunway` | Die Bahn passend zum Wind wird richtig gewählt |
| `mapPositions` | Bildschirmpunkte und Koordinaten passen zusammen |
| `mapObjects` | Objekte werden an ihren Plätzen gezeichnet |
| `mapShowsFlightPlan` | Der ganze Flugplan passt auf die Karte |

## 9. Abflug-, Ankunfts- und Anflugprozeduren

Gruppe: `procedures`. Datei: [tests/gui/proceduretest.cpp](gui/proceduretest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `legTypes` | Abschnitte aller Typen werden richtig berechnet |
| `interceptLeg` | Ein Abschnitt, der einen anderen Kurs anschneidet, wird richtig berechnet |
| `legsOfProcedures` | Die Abschnitte einer Prozedur sind in der richtigen Reihenfolge ⚠ |
| `distances` | Die Entfernungen in Prozeduren stimmen |
| `restrictions` | Höhen- und Geschwindigkeitsbeschränkungen werden richtig gelesen |
| `restrictionTexts` | Die Texte aller Arten von Beschränkungen stimmen |
| `procedureTexts` | Namen, Entfernungen und Bemerkungen der Prozeduren stimmen |
| `drawing` | Prozeduren werden auf der Karte gezeichnet |
| `addToPlan` | Eine Prozedur wird dem Flugplan hinzugefügt |
| `addToEmptyPlan` | Eine Prozedur legt in einem leeren Flugplan den Flugplatz fest |
| `saveAndLoad` | Ein Flugplan mit Prozeduren wird gespeichert und geladen |
| `runwaySelection` | Gilt eine Prozedur für alle Bahnen, fragt das Programm nach der Bahn |
| `customApproach` | Ein eigener Anflug wird richtig erstellt |
| `customDeparture` | Ein eigener Abflug wird richtig erstellt |
| `missedVectors` | Radarvektoren nach einem Fehlanflug verlängern den Flugplan nicht ⚠ |
| `departureInPlan` | Der Abflug beginnt am richtigen Bahnende |
| `convertToWaypoints` | Eine Prozedur wird in normale Wegpunkte umgewandelt |
| `removeFromPlan` | Das Löschen eines Abschnitts entfernt die ganze Prozedur |
| `drawPlan` | Die Prozeduren des Flugplans sind sichtbar, der Fehlanflug nur, wenn er eingeschaltet ist |
| `information` | Die Informationen zu einer Prozedur und die Kurse stimmen |

## 10. Flug mit nachgebildeten Simulatordaten

Gruppe: `flight`. Datei: [tests/gui/flighttest.cpp](gui/flighttest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `connectToServer` | Das Programm verbindet sich mit einem nachgebildeten Simulator |
| `activeLeg` | Der aktive Abschnitt wechselt rechtzeitig |
| `crossTrackAndTooFar` | Die seitliche Abweichung stimmt, weit abseits der Route endet die Berechnung |
| `progressText` | Entfernung, Zeit, Treibstoff und Höhe im Flugfortschritt stimmen |
| `nextWaypointRealTime` | Die Zeit bis zum nächsten Wegpunkt stimmt, die Zeitangaben lassen sich einzeln abschalten ⚠ |
| `descentPath` | Die Abweichung vom Sinkflugpfad stimmt |
| `endurance` | Flugdauer und Reichweite mit dem vorhandenen Treibstoff stimmen |
| `profile` | Flugzeug und Flugspur sind im Höhenprofil an der richtigen Stelle |
| `turnPath` | Der Kurvenpfad wird beim Kurvenflug auf der Karte gezeichnet |
| `takeoffAndLanding` | Start und Landung ergeben einen Logbucheintrag |
| `trail` | Die Flugspur wird richtig aufgezeichnet |
| `userAircraftOnMap` | Die Karte folgt dem Flugzeug |
| `otherAircraft` | Andere Flugzeuge werden gezeichnet und beschrieben ⚠ |
| `weatherByNetwork` | Das Wetter des Simulators wird über das Netzwerk abgefragt |
| `disconnectFromServer` | Bei ungültigen Daten wird die Verbindung mit einer Meldung getrennt |

## 11. Flug entlang der Route und der Prozeduren

Gruppe: `routeflight`. Datei: [tests/gui/routeflighttest.cpp](gui/routeflighttest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `approachSequence` | Die Abschnitte von Anflug, Transition und Fehlanflug folgen der Reihe nach |
| `hiddenMissed` | Ein ausgeblendeter Fehlanflug wird nicht verwendet |
| `hold` | Nach der Warteschleife wird der nächste Abschnitt aktiv |
| `arc` | Die Entfernung auf einem Bogen wird entlang des Bogens gemessen ⚠ |
| `alternate` | Ein Flug zum Ausweichflugplatz wird richtig berücksichtigt |
| `singleAirport` | Ein Flugplan mit nur einem Flugplatz funktioniert |
| `nearestLeg` | Nach dem Verlassen der Route wird der nächste Abschnitt gefunden |
| `altitudes` | Steig- und Sinkflug werden richtig berechnet |
| `altitudeAtWaypoint` | Die Höhe genau über einem Wegpunkt stimmt |
| `verticalPath` | Der Gleitpfad des Anflugs wird berücksichtigt |
| `restrictions` | Die Beschränkungen von Ankunft und Anflug werden eingehalten |
| `departureRestriction` | Eine Abflugbeschränkung oberhalb der Reiseflughöhe wird behandelt |
| `planErrors` | Zu einem nicht fliegbaren Profil gibt es eine Meldung |

## 12. Laden der Szeneriebibliothek im Programm

Gruppe: `scenery`. Datei: [tests/gui/scenerytest.cpp](gui/scenerytest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `simulatorPaths` | Die Ordner der Simulatoren werden gefunden |
| `infoOfEmptyDatabase` | Informationen zu einer leeren Datenbank bringen das Programm nicht zum Absturz ⚠ |
| `loadXplane12` | Die Szenerie von X-Plane 12 wird geladen |
| `contentXplane12` | In der Datenbank von X-Plane 12 stimmt alles: Flugplätze, Bahnen, Parkplätze, Navigationshilfen ⚠ |
| `loadXplane11` | Die Szenerie von X-Plane 11 wird geladen |
| `contentXplane11` | In der Datenbank von X-Plane 11 stimmt alles ⚠ |
| `loadingReportXplane11` | Der Ladebericht für X-Plane 11 stimmt |
| `loadInactive` | Deaktivierte Szenerie wird nur mit der entsprechenden Einstellung geladen |
| `includeAndExclude` | Hinzugefügte und ausgeschlossene Ordner werden berücksichtigt |
| `customData` | Neuere Navigationsdaten in Custom Data haben Vorrang vor den Standarddaten |
| `discardAfterLoading` | Wird die neue Datenbank verworfen, bleibt die alte unberührt |
| `cancelLoading` | Beim Abbrechen des Ladens bleibt die alte Datenbank erhalten |
| `failedLoading` | Schlägt das Laden fehl, bleibt die alte Datenbank erhalten |
| `invalidPaths` | Zu einem falschen Simulatorordner gibt es eine Meldung |
| `databaseInfo` | Die Zahl der Objekte in den Datenbankinformationen stimmt |
| `switchSimulator` | Der Wechsel zwischen Simulatoren funktioniert |
| `simulatorFilePaths` | Die Dateiordner jedes Simulators werden richtig ermittelt |
| `runwayIndexPointers` | Die Bahnsuche liefert keine Zeiger auf ungültigen Speicher ⚠ |
| `nearestRunways` | Die nächsten Bahnen werden richtig gefunden |
| `bestRunway` | Die Bahn für das Flugzeug wird richtig gewählt |
| `startPositions` | Die Startpositionen werden richtig gefunden |
| `parkingNames` | Parkplätze werden über ihren Namen gefunden |

## 13. Dateien mit Nutzerpunkten, Logbuch und Lufträumen

Gruppe: `datafiles`. Datei: [tests/gui/datafiletest.cpp](gui/datafiletest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `userpointCsvImport` | Nutzerpunkte werden aus CSV geladen |
| `userpointCsvUndo` | Das Laden von Nutzerpunkten lässt sich rückgängig machen |
| `userpointCsvInvalid` | Eine ungültige CSV-Datei mit Nutzerpunkten ergibt einen verständlichen Fehler |
| `userpointCsvRoundTrip` | Nutzerpunkte ändern sich durch Speichern und Laden nicht |
| `userpointCsvAppend` | Nutzerpunkte werden an das Ende einer CSV-Datei angehängt |
| `userpointXplaneImport` | Nutzerpunkte werden aus einer X-Plane-Datei geladen |
| `userpointXplaneInvalid` | Eine ungültige X-Plane-Datei mit Nutzerpunkten wird behandelt |
| `userpointXplaneExport` | Nutzerpunkte werden für X-Plane gespeichert |
| `userpointGarmin` | Garmin-Nutzerpunkte werden nach den Regeln von Garmin gelesen und geschrieben |
| `userpointBglXml` | Nutzerpunkte werden als XML zum Erstellen einer BGL-Datei gespeichert |
| `logbookCsvImport` | Das Logbuch wird aus CSV geladen |
| `logbookCsvInvalid` | Eine ungültige CSV-Datei mit Logbuch ergibt einen verständlichen Fehler |
| `logbookCsvRoundTrip` | Das Logbuch ändert sich durch Speichern und Laden nicht |
| `logbookXplaneImport` | Das Logbuch von X-Plane wird geladen ⚠ |
| `airspaceOpenAir` | OpenAir-Lufträume werden geladen |
| `airspaceOpenAirGeometry` | Kreise und Bögen von Lufträumen werden richtig erstellt |
| `airspaceOpenAirComments` | Kommentare in einer OpenAir-Datei stören nicht ⚠ |
| `airspaceOpenAirEmptyLine` | Leere Zeilen in einer OpenAir-Datei stören nicht ⚠ |
| `airspaceOpenAirErrors` | Zu Fehlern in einer OpenAir-Datei gibt es eine Meldung ⚠ |
| `airspaceIvao` | IVAO-Lufträume werden geladen |
| `airspaceVatsim` | VATSIM-Lufträume werden geladen |
| `pluginCopy` | Das X-Plane-Plugin wird kopiert, die Einstellungen des Nutzers bleiben |
| `pluginInstaller` | Little Xpconnect wird in X-Plane installiert, die alte Version wird entfernt |
| `pluginInstallerInvalid` | Ein falscher X-Plane-Ordner ergibt beim Installieren des Plugins eine Meldung |

## 14. Online-Netzwerke, Tracks und Wetter aus dem Internet

Gruppe: `online`. Datei: [tests/gui/onlinetest.cpp](gui/onlinetest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `textStatus` | Die Statusdatei des Netzwerks wird richtig gelesen |
| `textVatsim` | Das Textformat von VATSIM wird gelesen |
| `textFacilityTypes` | Die Arten der Flugverkehrskontrollstellen werden richtig erkannt |
| `textIvao` | Das Textformat von IVAO wird gelesen |
| `textOldFileIsIgnored` | Eine Netzwerkdatei, die nicht neuer als die vorige ist, wird übersprungen |
| `textArrivalAfterMidnight` | Eine Ankunft nach Mitternacht wird richtig berechnet ⚠ |
| `textPrefileKeepsOnlineAircraft` | Ein vorab aufgegebener Flugplan entfernt kein fliegendes Flugzeug ⚠ |
| `textAirportsAreNoServers` | Flugplätze geraten nicht in die Serverliste ⚠ |
| `idsAreKept` | Ein Flugzeug behält beim Aktualisieren seine Nummer |
| `jsonVatsim` | Das neue Format von VATSIM (JSON) wird gelesen |
| `jsonLastControllerLeaves` | Der letzte Lotse verschwindet von der Karte, wenn er das Netzwerk verlässt ⚠ |
| `jsonIvao` | Das neue Format von IVAO (JSON) wird gelesen ⚠ |
| `jsonIvaoWithoutDeparture` | IVAO-Daten ohne Startflugplatz stören nicht ⚠ |
| `jsonBroken` | Beschädigtes JSON stört das Programm nicht |
| `downloadVatsim` | Das Herunterladen der VATSIM-Daten funktioniert |
| `downloadIvao` | Das Herunterladen der IVAO-Daten funktioniert |
| `downloadCustomStatus` | Ein eigenes Netzwerk mit Statusdatei funktioniert |
| `downloadCustom` | Ein eigenes Netzwerk mit direktem Link funktioniert |
| `downloadMissingFile` | Fehlt die Datei, erscheint eine Meldung |
| `networkDisabled` | Bei ausgeschaltetem Netzwerk wird nichts heruntergeladen |
| `mapIsUpdatedAfterServerDownload` | Die Karte wird nach dem Herunterladen aktualisiert |
| `search` | Die Suche nach Online-Flugzeugen und Lotsen stimmt |
| `aircraftInformation` | Die Informationen zu einem VATSIM-Flugzeug stimmen |
| `centerInformation` | Die Informationen zu einem Lotsen stimmen |
| `aircraftInformationIvao` | Die Informationen zu einem IVAO-Flugzeug stimmen ⚠ |
| `shadowAircraft` | Das eigene Flugzeug wird nicht ein zweites Mal aus dem Netzwerk angezeigt ⚠ |
| `shadowDisabled` | Ist dies ausgeschaltet, wird nicht nach Doppelgängern gesucht |
| `tracksNat` | Nordatlantik-Tracks werden gelesen |
| `tracksNatNewYear` | Tracks um den Jahreswechsel erhalten die richtigen Daten ⚠ |
| `tracksInvalid` | Tracks ohne Datum und Höhen stören das Programm nicht |
| `tracksPacots` | Pazifik-Tracks werden gelesen |
| `trackDownload` | Tracks werden heruntergeladen und aus Teilen zusammengesetzt |
| `trackDownloadOnlyValid` | Nur gültige Tracks werden angezeigt, wenn dies gewählt ist |
| `trackDownloadErrors` | Ein Fehler beim Herunterladen der Tracks wird einmal gemeldet |
| `weatherDownloads` | Das Wetter wird aus allen Quellen heruntergeladen |
| `weatherActiveSky` | Das Wetter von Active Sky wird gelesen, das neueste wird verwendet |
| `weatherXplane` | Das Wetter von X-Plane 11 und 12 wird aus der richtigen Datei gelesen |
| `windManual` | Manuell eingestellter Wind wird richtig berechnet |
| `windLevels` | Die Windschichten nach Höhe werden richtig gewählt |
| `windStateIsRestored` | Die Windeinstellungen bleiben nach einem Neustart erhalten |
| `windStack` | Der Wind an den Wegpunkten wird richtig angezeigt |
| `windInformation` | Die Informationen zum Wind stimmen |
| `windBarbsFollowSettings` | Die Windsymbole auf der Karte folgen den Einstellungen |
| `windFile` | Die Winddatei wird gelesen: Breite, Länge, Schichten, Fehler |
| `updateCheck` | Die Suche nach einer neuen Programmversion funktioniert |
| `updateIgnore` | Eine übersprungene Version wird nicht mehr angeboten |

## 15. Webserver

Gruppe: `web`. Datei: [tests/gui/webtest.cpp](gui/webtest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `statusInMenu` | Der Server wird über das Menü ein- und ausgeschaltet |
| `addressIfHostIsSet` | Die Adresse stimmt, wenn der Server auf eine Schnittstelle beschränkt ist ⚠ |
| `addressText` | Die Adresse des Servers wird richtig angezeigt |
| `portAlreadyUsed` | Ist der Port belegt, gibt es eine Meldung ⚠ |
| `protocolErrors` | Auf ungültige Anfragen antwortet der Server mit einem Fehler |
| `largeHeaderIsRejected` | Eine zu große Anfrage wird abgelehnt ⚠ |
| `connectionIsKept` | Die Verbindung wird wiederverwendet |
| `severalRequestsAtOnce` | Mehrere Anfragen hintereinander werden verarbeitet |
| `severalClients` | Mehrere Besucher arbeiten gleichzeitig |
| `staticFiles` | Normale Dateien der Website werden richtig ausgeliefert |
| `staticFilesMaximumAge` | Die Aufbewahrungszeit der Dateien im Browser stimmt ⚠ |
| `missingAndForbidden` | Fehlende und fremde Dateien sind nicht zugänglich |
| `allPagesWithoutPlaceholders` | Auf den Seiten bleiben keine unausgefüllten Platzhalter |
| `plugins` | Die Liste der Website-Plugins stimmt |
| `ownPages` | Seiten mit eigenen Vorlagen funktionieren |
| `refreshIsKeptInSession` | Die Aktualisierungsrate wird für jeden Besucher gemerkt |
| `airportPage` | Die Flugplatzseite stimmt |
| `airportPageShowsTextOnly` | Text aus der Adresse gelangt nicht in den Code der Seite (Schutz) ⚠ |
| `aircraftAndFlightplanPage` | Die Seiten für Flugzeug und Flugplan stimmen |
| `ownPagesDone` | Hilfsschritt: stellt die normalen Seiten der Website wieder her |
| `mapImage` | Das Kartenbild wird erstellt |
| `mapImageAirportLowerCase` | Die Flugplatzkennung darf in Kleinbuchstaben geschrieben werden ⚠ |
| `mapImageUnknownFormat` | Ein unbekanntes Bildformat wird behandelt ⚠ |
| `mapImageAircraft` | Die Karte im Bild ist auf das Flugzeug zentriert ⚠ |
| `mapImageErrors` | Falsche Bildparameter ergeben einen Fehler |
| `mapImageAirportErrorText` | Der Fehlertext für einen unbekannten Flugplatz stimmt ⚠ |
| `mapImageSession` | Bewegung und Zoom der Karte werden für jeden Besucher gemerkt |
| `apiPaths` | Die Adressen für andere Programme (API) antworten richtig |
| `apiAirport` | Die API liefert richtige Flugplatzdaten |
| `apiAirportWeather` | Die API liefert das Wetter am Flugplatz ⚠ |
| `apiSimulator` | Die API liefert die Flugzeugdaten |
| `apiUserInterface` | Die API liefert die Kartenposition |
| `apiMapImage` | Die API liefert das Kartenbild ⚠ |
| `apiMapFeatures` | Die API liefert die Objekte in einem angegebenen Bereich ⚠ |
| `apiMapFeature` | Die API liefert ein ausgewähltes Objekt ⚠ |
| `templates` | Die Seitenvorlagen werden richtig ausgefüllt |
| `qrCode` | Der QR-Code mit der Adresse wird richtig erstellt |
| `qrCodeDialog` | Der Dialog mit dem QR-Code funktioniert |
| `encryptedPage` | Die Website funktioniert über eine verschlüsselte Verbindung |

# Die Bibliothek atools

## 16. Berechnungen auf der Erdkugel

Gruppe: `base`. Datei: [tests/atools/base/geotest.cpp](atools/base/geotest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `distanceAndCourse` | Entfernung und Kurs zwischen Punkten |
| `endpoint` | Punkt in gegebener Entfernung und Richtung |
| `spatialIndex` | Die schnelle Suche nach den nächsten Punkten liefert dasselbe wie das Prüfen aller Punkte ⚠ |
| `poles` | Berechnungen in der Nähe der Pole ⚠ |
| `interpolate` | Zwischenpunkte und Höhen auf einer Linie |
| `rhumb` | Linie mit konstantem Kurs |
| `crossTrack` | Seitlicher Abstand von einer Linie |
| `radials` | Schnittpunkt der Radiale von Funkfeuern |
| `degMinSec` | Grad, Minuten und Sekunden |
| `stream` | Koordinaten werden verlustfrei geschrieben und gelesen |
| `antiMeridian` | Datumsgrenze |
| `rectBasic` | Rechtecke auf der Karte |
| `rectWhole` | Rechteck für die ganze Welt ⚠ |
| `rectInflateMeter` | Ein Rechteck wird um eine gegebene Entfernung vergrößert ⚠ |
| `circleLineString` | Kreise, Bögen und Linienzüge ⚠ |
| `angles` | Winkel und Kursunterschiede ⚠ |
| `wind` | Windkorrektur und Geschwindigkeit über Grund |
| `units` | Umrechnung von Einheiten |
| `speeds` | Angezeigte und wahre Fluggeschwindigkeit sowie Machzahl ⚠ |
| `sun` | Sonnenaufgang und Sonnenuntergang |
| `misc2d` | Entfernungen und Linien in der Ebene |

## 17. Koordinaten, Frequenzen, Bahnen, ILS

Gruppe: `base`. Datei: [tests/atools/base/fsutiltest.cpp](atools/base/fsutiltest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `parseFormats` | Koordinaten werden aus bekannten Formaten gelesen ⚠ |
| `anyFormat` | Koordinaten werden in jeder üblichen Schreibweise verstanden |
| `writeFormats` | Koordinaten werden richtig geschrieben und lassen sich wieder lesen ⚠ |
| `runways` | Bahnnamen und ihre Varianten ⚠ |
| `speedAltitude` | Geschwindigkeit und Höhe in der Routenbeschreibung ⚠ |
| `names` | Flugplatznamen, Erkennung von Militärflugplätzen ⚠ |
| `codes` | Transpondercodes, Frequenzen und Kennzeichen von Wegpunkten |
| `ils` | Die ILS-Leitstrahlen werden richtig erstellt |
| `morse` | Kennung im Morsecode |

## 18. Kleine Hilfsfunktionen

Gruppe: `base`. Datei: [tests/atools/base/helpertest.cpp](atools/base/helpertest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `rounding` | Rundung und Skalenschritte |
| `lists` | Arbeit mit Listen ⚠ |
| `strings` | Arbeit mit Text |
| `files` | Namen von Dateien und Ordnern ⚠ |
| `dates` | Datum und Zeit der Simulatoren ⚠ |
| `font` | Kürzen und Umbrechen von Text |

## 19. Arbeit mit der Datenbank

Gruppe: `base`. Datei: [tests/atools/base/sqltest.cpp](atools/base/sqltest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `scripts` | SQL-Skripte werden ausgeführt ⚠ |
| `util` | Hilfsfunktionen für Tabellen und Abfragen |
| `transaction` | Änderungen werden vollständig gespeichert oder verworfen |
| `record` | Datensätze der Datenbank |
| `exporting` | Export nach CSV ⚠ |
| `undo` | Rückgängigmachen und Wiederholen von Änderungen ⚠ |

## 20. Dateien und Hilfsmittel

Gruppe: `base`. Datei: [tests/atools/base/utiltest.cpp](atools/base/utiltest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `props` | Ein Satz von Eigenschaften wird gespeichert und geladen ⚠ |
| `crypt` | Verschlüsselung von Text ⚠ |
| `version` | Vergleich von Versionsnummern |
| `caches` | Zwischenspeicher und gleitender Durchschnitt ⚠ |
| `csv` | Lesen von CSV |
| `html` | Erstellen von HTML ⚠ |
| `polygon` | Vielecke ⚠ |
| `xml` | Lesen von XML, eine beschädigte Datei lässt das Programm nicht hängen ⚠ |
| `files` | Kopieren und Löschen von Ordnern |
| `watcher` | Überwachen einer Datei auf Änderungen |
| `binary` | Lesen von Binärdateien |
| `ini` | Lesen von INI-Dateien ⚠ |
| `zip` | Entpacken komprimierter Daten ⚠ |
| `gpx` | GPX-Dateien ⚠ |
| `settings` | Einstellungen werden genau gespeichert |

## 21. Wetter

Gruppe: `base`. Datei: [tests/atools/base/weathertest.cpp](atools/base/weathertest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `parser` | Auswerten einer METAR-Meldung ⚠ |
| `fsx` | Wetter von FSX und Prepar3D ⚠ |
| `index` | Suche der nächsten Station und Berechnung zwischen Stationen ⚠ |
| `clearSky` | Klarer Himmel wird richtig erkannt |
| `xplane` | Wetterdateien von X-Plane |

## 22. BGL-Szeneriedateien

Gruppe: `scenery bgl`. Datei: [tests/atools/scenery/bgltest.cpp](atools/scenery/bgltest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `converterNumbers` | Zahlen und Koordinaten aus der Datei werden richtig umgerechnet |
| `header` | Dateikopf |
| `damagedFiles` | Beschädigte Dateien bringen das Programm nicht zum Absturz |
| `duplicateIdents` | Viele gleiche Flugplätze in einer Datei gelten als Fehler |
| `airportFsx` | FSX-Flugplatz |
| `airportHeaderVariants` | Arten von Flugplatzeinträgen in verschiedenen Simulatoren |
| `runwayRecord` | Bahn: Maße, Befeuerung, Markierung |
| `runwayP3dv4AndMsfs` | Bahnen von Prepar3D 4 und MSFS |
| `parkingVariants` | Parkplätze aller Arten |
| `taxiVariants` | Rollwege aller Arten |
| `approachRecord` | Anflug |
| `dmeTransition` | Transition über einen DME-Bogen |
| `navaids2024` | Navigationshilfen von MSFS 2024 |
| `airwayWaypointAirportIdent` | Flugplatzkennung eines Wegpunkts an einer Luftstraße ⚠ |
| `tacanP3d` | TACAN in Prepar3D |
| `vorMsfsFlags` | Arten von VOR in MSFS |
| `deleteRecord` | Eintrag zum Löschen alter Flugplatzdaten |
| `namelist` | Länder, Städte und Regionen |
| `boundaryRecord` | Luftraum |
| `boundarySmallFile` | Kleine Datei mit Lufträumen ⚠ |
| `boundaryText` | Namen von Lufträumen ⚠ |
| `marker` | Einflugzeichen (Marker) |

## 23. Erstellen der Szeneriedatenbank für FSX, Prepar3D und MSFS

Gruppe: `scenery database`. Datei: [tests/atools/scenery/databasetest.cpp](atools/scenery/databasetest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `files` | Liste der Dateien und Szenerien |
| `airportRow` | Flugplatzdaten ⚠ |
| `runways` | Bahnen |
| `facilities` | Frequenzen, Parkplätze, Rollwege, Hubschrauberlandeplätze |
| `aprons` | Vorfelder ⚠ |
| `approaches` | Anflüge |
| `legDistance` | Länge der Anflugabschnitte ⚠ |
| `ils` | ILS-Leitstrahlen |
| `navaids` | Navigationshilfen |
| `waypointsAndAirways` | Wegpunkte und Luftstraßen |
| `navSearch` | Alle Navigationshilfen und Wegpunkte gelangen in die Suche |
| `noOrphans` | Die Datenbank enthält keine Einträge ohne zugehörigen Haupteintrag |
| `magneticVariation` | Magnetische Deklination |
| `variationFile` | Deklinationsdatei des Simulators, bei einem Fehler das Weltmodell |
| `namelist` | Land, Region und Stadt eines Flugplatzes |
| `addonReplacesRunways` | Ein Add-on ersetzt die Bahnen ⚠ |
| `addonKeepsRunways` | Ein Add-on ohne Bahnen behält die alten ⚠ |
| `addonComCount` | Die Zahl der Frequenzen stimmt nach einem Add-on ⚠ |
| `addonReplacesApproaches` | Ein Add-on ersetzt die Anflüge |
| `addonAddsApproach` | Ein Add-on fügt einen Anflug hinzu ⚠ |
| `addonAllFlags` | Ein Add-on ersetzt alles auf einmal |
| `addonFlag` | Ein Flugplatz aus einem Standardordner gilt nicht als Add-on |
| `addonExcludedInOptions` | Ein ausgeschlossenes Add-on wird nicht hervorgehoben ⚠ |
| `excludedByOptions` | In den Einstellungen ausgeschlossene Objekte werden nicht geladen |
| `readInactive` | Deaktivierte Szenerie wird gelesen, wenn dies gewählt ist |
| `ilsWithoutLocalizer` | ILS ohne Landekurssender ⚠ |
| `ilsIncomplete` | Unvollständige ILS ⚠ |
| `helipadStartId` | Ein Hubschrauberlandeplatz ist mit seiner Startposition verknüpft |
| `thresholdLength` | Versetzte Bahnschwelle ⚠ |
| `comNameWithBlank` | Name einer Frequenz mit Leerzeichen ⚠ |
| `comAtEndOfFile` | Name einer Frequenz ganz am Ende der Datei ⚠ |
| `damagedFileIsReported` | Zu einer beschädigten Datei gibt es eine Meldung |
| `missingArea` | Zu einem fehlenden Szenerieordner gibt es eine Meldung, der Rest wird geladen |
| `abortEverywhere` | Das Laden lässt sich bei jedem Schritt abbrechen |
| `progressGrows` | Der Fortschrittsbalken wächst nur ⚠ |
| `validationAndIndexes` | Prüfen und Verkleinern der fertigen Datenbank |
| `schemaOnly` | Eine leere Datenbank wird erstellt |
| `checkPaths` | Prüfen des Simulatorordners und der Einstellungsdatei |
| `duplicateNavaids` | Doppelte Navigationshilfen werden entfernt |
| `tacanMerge` | VOR und TACAN am selben Ort werden zusammengeführt ⚠ |

## 24. Andere Szeneriedateien

Gruppe: `scenery files`. Datei: [tests/atools/scenery/scenefilestest.cpp](atools/scenery/scenefilestest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `sceneryCfg` | Die Datei scenery.cfg wird gelesen ⚠ |
| `sceneryCfgErrors` | Fehler in scenery.cfg werden behandelt |
| `addonCfg` | Add-on-Datei add-ons.cfg ⚠ |
| `addonXml` | Add-on-Datei add-on.xml |
| `contentXml` | Reihenfolge und Deaktivierung von MSFS-Paketen |
| `layoutAndManifest` | Dateien layout.json und manifest.json ⚠ |
| `languageFile` | Sprachdatei von MSFS |
| `materialLibrary` | Bahnoberflächen von MSFS |
| `fileResolver` | Suche von Szeneriedateien in Ordnern |
| `optionsFromSettings` | Ladeeinstellungen aus einer Datei ⚠ |
| `optionsGui` | Vom Nutzer ausgeschlossene Dateien und Ordner |
| `msfsBase` | Grundszenerie von MSFS ⚠ |
| `msfsCommunity` | Add-ons im Community-Ordner |
| `msfsNavigraph` | Navigraph-Daten in MSFS werden erkannt |
| `msfsSid` | SID: Der gemeinsame Wegpunkt wird nicht wiederholt ⚠ |
| `msfsSidNotConnected` | SID mit nicht verbundenen Teilen ⚠ |
| `msfsStar` | STAR-Ankunft |
| `msfsStarNotConnected` | STAR mit nicht verbundenen Teilen ⚠ |
| `msfsIlsHeadingAndName` | Kurs und Name eines ILS in MSFS |

## 25. Navigraph-Datenbank

Gruppe: `scenery dfd`. Datei: [tests/atools/scenery/dfdtest.cpp](atools/scenery/dfdtest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `metadata` | Nummer und Gültigkeit des Zyklus |
| `mora` | Sichere Höhen nach Kartenquadraten |
| `airports` | Flugplätze ⚠ |
| `runways` | Bahnen |
| `parkingAndCom` | Parkplätze und Frequenzen |
| `vor` | VOR |
| `ndbAndWaypoint` | NDB und Wegpunkte |
| `ils` | ILS-Leitstrahlen |
| `airways` | Luftstraßen |
| `holdings` | Warteschleifen |
| `msa` | Sichere Mindesthöhen ⚠ |
| `airspaces` | Lufträume |
| `airspaceGeometry` | Form der Lufträume |
| `flightInformationRegions` | Fluginformationsgebiete |
| `approaches` | Anflüge |
| `transitions` | Transitionen |
| `sidAndStar` | SID-Abflüge und STAR-Ankünfte |

## 26. Daten vom Simulator (ohne den Simulator selbst)

Gruppe: `scenery simconnect`. Datei: [tests/atools/scenery/simconnecttest.cpp](atools/scenery/simconnecttest.cpp)

| Test | Was richtig sein soll |
|---|---|
| `dataPacket` | Flugzeugdaten werden verlustfrei übertragen |
| `weatherInDataPacket` | Das Wetter wird zusammen mit den Daten übertragen ⚠ |
| `withoutUserAircraft` | Daten ohne eigenes Flugzeug |
| `partialPacket` | Daten, die in Teilen ankommen |
| `wrongPacket` | Ungültige Daten werden abgelehnt |
| `longTexts` | Lange Texte ⚠ |
| `reply` | Antwort mit einer Wetteranfrage ⚠ |
| `names` | Flugzeugnamen ohne technische Zusätze |
| `sizes` | Größe des Flugzeugs auf der Karte |
| `fuelFlow` | Treibstoffverbrauch |

## Außerdem: Übersetzungsdateien

Das Skript `check_translations.py` sieht alle Übersetzungen durch und prüft, ob Platzhalter wie `%1` verloren gegangen sind. Ohne sie würden im Programm Zahlen und Namen fehlen.
