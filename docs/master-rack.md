# Master Rack · Standalone

Filterlabor 1.4.0 für Apple Silicon ergänzt die Standalone-App um acht serielle Stereo-Effekte. Die beiden VST3-Ausgaben von Filterlabor verwenden weiterhin die Effekt-Slots ihrer DAW.

## Die erste Kette

1. Wechsle von **Ambient** zu **Studio**. Öffne rechts unten unter **Ausgang** neben **Gain** das Fenster **Master**. Die Drone kann dabei weiterlaufen.
2. Wähle im leeren Rack **FabFilter + Youlean**. Das lädt Pro-Q 4, Pro-C 3, Pro-L 2 und Youlean Loudness Meter 2 in dieser Reihenfolge mit ihren jeweiligen Startwerten. Vor dem Abhören den Pegel prüfen. Diese Auswahl setzt weder eine Ziellautheit noch eine True-Peak-Grenze.
3. Über **+ VST3 hinzufügen** lässt sich auch eine eigene Kette aufbauen. Das Menü durchsucht die VST3-Ordner in der System- und Benutzer-Library. Es listet Paketnamen. Erst die Auswahl prüft die enthaltenen Plug-ins. Nur Stereo-Effekte mit abschaltbaren Zusatzbussen sind für den Master geeignet.
4. Öffne die Plug-in-Oberfläche mit **Öffnen** oder per Doppelklick auf den Effektnamen. Ziehe einen Namen an die gewünschte Position oder verwende die Pfeile. Das Schließen des Fensters lässt die Effekte weiterlaufen.
5. **Speichern als** sichert ein eigenes Profil mit der Endung `.flrack`. Es enthält den **globalen Gain**, den separaten Rack-Eingangspegel, die Reihenfolge, Plug-in-Zustände und Bypass-Schalter. **Profil laden** übernimmt die Kette und den gespeicherten Gain erst, wenn alle Instanzen bereit sind. Ältere Dateien ohne `globalGainDb` lassen den aktuellen Gain stehen. Installierte Plug-ins und Lizenzen bleiben Voraussetzung. Ein Drone-Presetwechsel lässt das Rack unverändert.

Der vorgeschlagene Speicherort ist `~/Library/Application Support/Filterlabor/Master-Profiles/`. Beim erneuten Start bietet die App das zuletzt mit dem Standalone-Zustand gespeicherte Rack über **Letzte Sitzung** im leeren Rack an. Das Laden ist bewusst manuell, damit ein problematisches Plug-in den nächsten Start nicht verhindert. Für dauerhafte Varianten eigene Profile speichern.

## Live-Steuerung

Über **MCP aus** aktivierst du die [lokale Steuerung über Codex](mcp.md). **Ton ausschalten** schaltet die Abhöre stumm. Effekte, Anzeigen und Messwerte laufen weiter. Mit **Ton einschalten** blendest du das Signal wieder ein. Diese beiden Schalter werden weder im Profil noch in der Sitzung gespeichert.

## Signal und Anzeige

Nach Filterlabors Hall, EQ und Resonanzkontrolle kommen die externen Instrumente mit ihren eigenen Spur-FX und ihrem Hallbus zur Summe hinzu. Die Spur-FX speicherst du in der Instrumentenbank oder als einzelne FX-Kette. Danach folgen globaler Gain, Rack-Eingangspegel, die Effekte von oben nach unten und der interne Ausgangsschutz. Die Stereoanzeigen zeigen Sample-Spitzen in dBFS hinter dem Schutz. Youlean am Ende der Kette misst vor dem Schutz. Leuchtet **Schutz** auf, den Pegel vor dieser Stufe prüfen. Die Anzeige ersetzt keine True-Peak- oder LUFS-Messung.

**An/Aus** überblendet einen Slot in 15 ms mit seiner zeitlich angeglichenen Eingangskopie. **Bypass** umgeht zusätzlich den Eingangspegel. Die Plug-ins rechnen dabei weiter. So laufen ihre Hüllkurven und Hallfahnen weiter und die Verzögerung bleibt erhalten. Die Anzeige nennt pro Slot die gemeldete Latenz in Samples und oben die Summe in Millisekunden. Der Vergleich gleicht die Lautheit nicht automatisch an.

## Grenzen dieser Fassung

- Die Effekte laufen im App-Prozess. Ungültige Samples und C++-Ausnahmen während der Verarbeitung schalten den betreffenden Slot auf **Fehler**. Entfernen und erneut laden, um ihn neu zu starten. Ein nativer Absturz oder Hänger des Plug-ins kann die ganze App betreffen.
- Der Latenzausgleich unterstützt bis zu zwei Sekunden pro Slot. Beim Einfügen, Entfernen oder Umsortieren, bei Latenzwechseln und beim Laden ganzer Profile können kurze Unterbrechungen auftreten. Ketten vor einem Auftritt einrichten.
- Das [Live Studio](live-studio.md) verwaltet die Instrumente und die Einstellungen für Conductor und Broadcast separat. **Ton ausschalten** lässt Aufnahme und Stream hörbar weiterlaufen.

## Tests

```sh
cmake --build build/master --parallel 4 --target Filterlabor_Standalone master_rack_test
ctest --test-dir build/master -R '^master_rack_test$' --output-on-failure
```

Der Standardtest verwendet lokale Testprozessoren. Der optionale Integrationstest benötigt die vier oben genannten VST3s. Er verarbeitet ein Testsignal ohne Wiedergabe. Mit `--preview` prüft er zusätzlich eine Drone durch das Rack und schreibt zwei Fensteransichten in den angegebenen vorhandenen Ordner.

```sh
build/master/master_rack_test --broadcast
build/master/master_rack_test --broadcast --editors
build/master/master_rack_test --broadcast --preview build/master
```
