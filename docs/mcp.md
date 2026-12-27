# Filterlabor live mit Codex steuern

Die Standalone-App auf dem Mac stellt den Synthesizer, das [Master Rack](master-rack.md) und das [Live Studio](live-studio.md) über 35 Werkzeuge bereit. In einer DAW bleiben die Filterlabor-Plug-ins unter der Kontrolle des Hosts. Für die Verbindung genügen Python 3.9 oder neuer und ein MCP-Client mit Standard-Ein- und -Ausgabe (stdio).

## In einer Sitzung

1. Öffne die Standalone-App und wähle **Studio → Ausgang → Master**. In der englischen Oberfläche heißt der Bereich **Output**.
2. Klicke **MCP aus**. **MCP an** zeigt die aktive Verbindungsmöglichkeit an. Unten rechts erscheint der letzte erfolgreiche Aufruf. Das Schließen des Rack-Fensters lässt die Verbindung bestehen.
3. Über **Letzte Sitzung** kannst du das vorherige Rack zurückholen. Alternativ lade ein eigenes Profil. Nur geladene Effekte sind steuerbar.
4. Zum Beenden klicke **MCP an**. Das beendet die Verbindung und hält laufende Fernsteuerungsrampen an. Eine bereits gestartete Evolution, der Conductor und die Videoausgabe laufen unabhängig weiter. Gehaltene Instrumentennoten bei Bedarf zuvor mit **Panic** lösen.

**Ton ausschalten** schaltet die lokale Abhöre stumm. Die Pegelanzeigen und die Verarbeitung laufen weiter. **Ton einschalten** blendet die Abhöre über 350 ms ein. Bei einem normalen Neustart ist die Abhöre wieder aktiv und MCP aus. Die Schalter gehören zu keinem Klang- oder Rack-Profil.

### Beispiele für den Chat

- „Welche Effekte sind gerade aktiv und wo steht das Ceiling von Pro-L 2? Bitte nur auslesen.“
- „Fahre den Cutoff in 20 Sekunden auf 810 Hz. Lass den Master unverändert.“
- „Senke den Threshold von Pro-C 3 in fünf Sekunden um ein halbes dB. Prüfe danach, wo er steht.“
- „Speichere das aktuelle Rack als Ambient Abend 02.“
- „Lass den Conductor dezent auf dem aktuellen Sound arbeiten. 14 Prozent Intensität, ungefähr alle 65 Sekunden, keine Presetwechsel.“
- „Blende in 90 Sekunden zu Night Kite über. Prüfe danach den Gain und ob der Ausgangsschutz eingegriffen hat.“

## Einmalig mit Codex verbinden

Prüfe zuerst mit `codex mcp get filterlabor`, ob der Server schon registriert ist. Die folgenden Befehle aus dem Projektordner oder dem entpackten Release-Ordner mit dem Unterordner `mcp/` richten eine lokale Kopie ein. Weitere Python-Pakete sind nicht nötig.

```sh
dir="$HOME/Library/Application Support/Filterlabor/MCP"
mkdir -p -m 700 "$dir"
install -m 600 mcp/filterlabor.py "$dir/filterlabor.py"
codex mcp add filterlabor -- /usr/bin/python3 -I -S "$dir/filterlabor.py"
```

Wenn die Werkzeuge in einem offenen Chat fehlen, starte eine neue Codex-Sitzung, bei Bedarf Codex neu. Nach einer Änderung des Python-Servers aktualisiert der Befehl `install` die Kopie. Mit `codex mcp remove filterlabor` entfernst du den Eintrag aus Codex.

Die folgenden optionalen Startargumente aktivieren MCP und öffnen das Rack bei stummgeschalteter Abhöre. Beende die App vorher regulär. Passe bei einer anderen Build-Struktur den Pfad an.

```sh
open "$HOME/Applications/Filterlabor.app" --args --filterlabor-mcp --mute-monitor
```

### Verbindung prüfen

Der Diagnosemodus des Servers verwendet dieselbe lokale Verbindung wie die MCP-Werkzeuge.

```sh
server="$HOME/Library/Application Support/Filterlabor/MCP/filterlabor.py"
/usr/bin/python3 -I -S "$server" --call get_status
/usr/bin/python3 -I -S "$server" --call get_master_rack
/usr/bin/python3 -I -S "$server" --call list_parameters '{"target":"synth","query":"cutoff"}'
```

Bei einer fehlenden Verbindung prüfe den Schalter in der laufenden Standalone-App. Nur eine Instanz kann die lokale Verbindung gleichzeitig anbieten. Bei einem Zeitablauf den Zustand vor einem erneuten Schreibversuch abfragen.

## Werkzeuge

| Aufgabe | Werkzeuge |
| --- | --- |
| Sitzung und Messwerte lesen | `get_status`, `get_audio_analysis` |
| Abhöre stummschalten oder einblenden | `set_monitor_mute` |
| Rack lesen oder letzte Sitzung ins leere Rack laden | `get_master_rack`, `resume_master_rack` |
| Regler suchen, prüfen, ändern, Bewegungen stoppen | `list_parameters`, `get_parameter`, `set_parameter`, `stop_ramps` |
| Rack-Pegel vor den Effekten und Bypass | `set_master_trim`, `set_bypass` |
| Drone und 68 Werkspresets | `set_drone`, `list_presets`, `select_preset` |
| Übergang zum Zielpreset über 1 bis 60 Minuten | `start_evolution`, `stop_evolution` |
| Master-Profile anzeigen, laden und neu speichern | `list_master_profiles`, `load_master_profile`, `save_master_profile` |
| Eigene Drone-Presets | `list_user_presets`, `load_user_preset`, `save_user_preset` |
| Regie, Encoder-Status und Live-Profile | `get_live_studio`, `load_live_profile`, `save_live_profile` |
| Automatik und einzelne Überblendung zu einem Werkspreset | `start_conductor`, `stop_conductor`, `crossfade_preset` |
| Instrumente, MIDI-Kanal, Pegel, Balance, Hall, Solo, Mute, Spur-FX und gehaltene Note | `get_instruments`, `set_instrument`, `panic_instruments` |
| Pianorolle, Tempo, Taktzahl, Loop und Transport | `get_sequence`, `set_sequence`, `start_sequence`, `stop_sequence` |

Mit `set_instrument` setzt du `pan` zwischen −1 und +1 sowie `hall` zwischen 0 und 1. `solo` gilt für den Instrumentenmixer. `fx_bypass` umgeht die ganze Kette einer Spur. In `get_instruments` stehen die einzelnen Inserts unter `effects`. Ihr jeweiliges `target` funktioniert mit `list_parameters`, `get_parameter`, `set_parameter` und `set_bypass`. Ein Beispiel für eine leicht links platzierte Spur mit 20 % Hall ist `{"target":"…","pan":-0.15,"hall":0.2}`.

`get_sequence` liefert Tempo, Länge, Loop, Position und die Noten jeder Spur. Mit `set_sequence` änderst du `bpm` (30–180), `bars` (1–16) oder `loop` für alle Spuren. Um die Noten **einer** Spur zu ersetzen, übergib ihr aktuelles Instrumenten-`target` zusammen mit `notes`. Eine leere Liste leert diese Spur. Zum Ergänzen zuerst die vorhandenen Noten lesen und mit übergeben. Die anderen Spuren bleiben erhalten.

Das Raster zählt ab Schritt 1 mit 16 Sechzehnteln pro Takt. Pro Spur sind 96 Noten erlaubt. `pitch` ist die MIDI-Nummer (0–127), `length` die Anzahl der Sechzehntel und `velocity` die Anschlagstärke (1–127). Gleiche Startpositionen ergeben Akkorde. Gleich hohe Noten derselben Spur dürfen sich nicht überlappen. Ungültige Änderungen lassen die bisherige Sequenz erhalten.

`start_sequence` spielt ab Schritt 1 oder startet von vorn. `stop_sequence` löst die Sequenznoten. Bei gestopptem Transport liefert `get_sequence` Schritt 0. Die App berechnet das Timing im Audioprozess. Sie spielt auch nach einem Verbindungsabbruch weiter. `panic_instruments` beendet auch den Sequenzer. Für eine Einzelwiedergabe `loop` vor dem Start auf `false` setzen.

`get_live_studio` meldet mit `syphon`, `syphon_clients`, `syphon_frames` und `syphon_error`, ob der Ausgang aktiv ist, ob ein Empfänger verbunden ist, wie viele Frames veröffentlicht wurden und ob ein Fehler auftrat. Die Bildfreigabe startest und stoppst du im Broadcast-Tab.

Für Filterlabor ist `target` gleich `synth`. Für Effekte liefert `get_master_rack` und für Instrumente `get_instruments` pro Instanz ein eigenes `target`. Es bleibt beim Verschieben erhalten und verfällt beim Austausch. Nach einem Profil- oder Bankwechsel erneut abfragen. `list_parameters` sucht nach Namen und IDs. Über `offset` und `limit` lassen sich weitere Treffer abrufen.

`get_parameter` liefert die Stellung `normalized` von 0 bis 1 und den angezeigten Wert. Mit `preview` lässt sich vorher abfragen, wie das Plug-in eine andere Stellung anzeigt. Eine Zielangabe in dB oder Hz zuerst mit dieser Vorschau prüfen. Bei `set_parameter` für VST3 immer `normalized` verwenden. Beim Synth geht auch `value` in den angegebenen Einheiten. Mit `expected` wird eine veraltete Ausgangsstellung abgewiesen.

Stufenlose Regler fahren standardmäßig in 300 ms ans Ziel. `ramp_ms` akzeptiert 0 bis 120000. Die Antwort bestätigt den Auftrag und enthält den aktuellen Wert beim Start. Nach Ablauf erneut auslesen. Wenn sich der Wert während der Fahrt durch Handbedienung ändert, endet die Fahrt für diesen Regler. Schalter wechseln sofort. Evolution und manuelle Reglerfahrten sollten verschiedene Parameter verwenden.

Die Messung erfasst rund 400 ms hinter dem Ausgangsschutz und vor der Abhöre. Sie liefert Sample-Spitzen, RMS in dBFS, Stereokorrelation sowie den Status des Schutzes. Für LUFS und True Peak nutze ein geeignetes Messgerät im Rack. MCP erhält über diese Werkzeuge keine Audiodaten. Die VST3-Steuerung umfasst die vom jeweiligen Effekt angebotenen automatisierbaren Parameter.

## Zugriffsbereich

Filterlabor verwendet einen lokalen Unix-Socket unter `~/Library/Application Support/Filterlabor/MCP/live.sock` und öffnet keinen Netzwerkport. Solange MCP aktiv ist, können auch andere Prozesse deines macOS-Kontos diese Steuerung nutzen. Schalte MCP für die benötigte Sitzung ein. Die Daten, die dein MCP-Client ausliest, können in seinen Chat-Kontext gelangen.

Profilbefehle verwenden Namen in den Verzeichnissen `Master-Profiles`, `Drone-Presets` und `Live-Profiles` unter `~/Library/Application Support/Filterlabor/`. Speichern verlangt einen neuen Namen. Laden kann ungesicherte Einstellungen ersetzen und lokal installierte Plug-ins im App-Prozess starten. Master-Profile enthalten auch den globalen Gain. Verwende vertrauenswürdige Profile. Bypass und Pegeländerungen können die Lautstärke deutlich verändern.

Der Conductor läuft lokal weiter, wenn der Chat endet. `stop_conductor` beendet ihn, `stop_ramps` beendet nur die angeforderten Reglerfahrten. Instrumente und Bänke werden in der App geöffnet. MCP kann den Stream-Status lesen. Der Schlüssel und der Sendestart bleiben in der App. Änderungen an Klang, Master und Instrumenten sind auch während einer laufenden Sendung hörbar.

## Integrationstest

Der Test verwendet eine eigene Instanz ohne Lautsprecherausgabe und ein temporäres Verzeichnis. Die zweite Variante lädt zusätzlich Pro-Q 4, Pro-C 3, Pro-L 2 und Youlean Loudness Meter 2.

```sh
cmake --build build/master --target master_rack_test
/usr/bin/python3 -I -S tests/live_control_test.py build/master/master_rack_test
/usr/bin/python3 -I -S tests/live_control_test.py build/master/master_rack_test --broadcast
```
