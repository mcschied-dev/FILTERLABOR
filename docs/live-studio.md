# Filterlabor Live Studio

Öffne in der Standalone-App **Ambient → Live Studio** oder **Studio → Ausgang → Master → Live Studio**. Ein gemeinsames Fenster steuert den Conductor, die Instrumente, den MIDI-Sequenzer und den Broadcast. Beim Schließen des Fensters laufen die aktiven Funktionen weiter.

## Ein erster Durchgang

1. Wähle dein Drone-Preset. Lade unter **Studio → Ausgang → Master → Profil laden** die gewünschte Effektkette. Das Profil stellt auch den gespeicherten globalen Gain wieder her. Prüfe vor dem Start die Lautstärke.
2. Starte die Drone. Wähle im Live Studio unter **Conductor → Startwerte wählen** den Modus **Dezent** und klicke **Start**. Das aktuelle Preset bleibt erhalten.
3. Wähle unter **Broadcast** die **Partikel** oder ein Motiv mit **Animation** oder **Standbild**. Starte **MP4 aufnehmen** ohne Stream-Key. Lass die Aufnahme etwas laufen, drücke **Stop MP4** und warte auf die Bestätigung. Sie liegt unter `~/Movies/Filterlabor/`.
4. Höre die Datei ab. Prüfe am besten auch einen Presetwechsel und beobachte die CPU-Last. Sichere die Einstellungen unter einem neuen Namen mit **Live-Profil sichern**.

**Ton ausschalten** im Master Rack schaltet nur die lokale Abhöre stumm. Die Aufnahme und der Stream erhalten weiterhin das Stereosignal hinter dem Ausgangsschutz. Zum Beenden der Sendung dient **Stop YouTube**.

## Conductor

| Startwerte | Intensität | Mittlerer Abstand | Verweildauer | Überblendung |
|---|---:|---:|---:|---:|
| Dezent | 14 % | 65 s | kein Wechsel | 60 s beim Einzelwechsel |
| Reise | 34 % | 50 s | 10 min | 90 s |
| Tiefe Nacht | 12 % | 120 s | 30 min | 180 s |

Der Conductor bewegt einzelne Regler langsam um ihre Ausgangswerte. Er variiert Cutoff, Stereobreite, Drift, Filterbewegung und bei aktivem Hall auch dessen Breite, Dämpfung und Anteil. Die Abstände schwanken um bis zu 20 Prozent. Wenn du einen Regler übernimmst, lässt er ihn bis zum nächsten Start oder Presetwechsel in Ruhe. Bei hohen Spitzen pausiert die Variation. Master-Effekte, Gain, Instrumentenregler und Spur-FX bleiben unverändert. Änderungen am Raum wirken auch auf den Instrumentenhall. Unterschiedliche Presets können trotzdem unterschiedlich laut wirken.

**Verweildauer 0 s** hält den aktuellen Klang. Bei einer Reise wählt der Conductor aus 68 Werkspresets und vermeidet direkte Wiederholungen. **Jetzt überblenden** startet einen gezielten Wechsel über 10 bis 240 Sekunden. Beide Klangquellen laufen dazu zeitweise parallel. Das braucht zusätzliche Rechenleistung. Die Verweildauer beginnt nach jedem Übergang neu.

Eigene Sounds vor dem Wechsel sichern. Ein Wechsel ersetzt ungesicherte Einstellungen. **Stop** beendet die Automatik und blendet bei einem laufenden Wechsel zur Hauptinstanz zurück. Je nach Fortschritt kann dort bereits der neue Klang aktiv sein. Die Bedienung von Evolution, Mutation oder ein direkter Presetwechsel beendet die Automatik. Mit **Übernehmen** werden geänderte Startwerte für den laufenden Conductor aktiv.

Die Automatik läuft lokal. Ein externer KI-Regisseur kann über die [MCP-Steuerung](mcp.md) Messwerte lesen, Regler fahren, Übergänge starten und die Instrumente spielen. Für den lokalen Betrieb ist keine KI-Verbindung erforderlich.

## Instrumente

Unter **Instrumente → + VST3-Instrument** wählst du ein installiertes Instrument. Vier Spuren stehen zur Verfügung. Verwende vertrauenswürdige Plug-ins mit Stereo-Ausgang. Die Plug-ins laufen im Prozess der App.

- Aktiviere dein MIDI-Gerät in den Audio- und MIDI-Einstellungen der Standalone-App. Wähle pro Spur einen Eingangskanal von 1 bis 16. Mehrere Spuren auf demselben Kanal spielen gemeinsam. Die zugewiesenen Noten gehen an die Instrumente, intern jeweils auf Kanal 1.
- **Test** hält C3. Erneut klicken löst die Note. **Panic** beendet hängende Noten auf allen vier Spuren. **M** schaltet eine Spur stumm. **Editor** öffnet die Oberfläche des Plug-ins.
- **Pegel** beginnt bei −18 dB. **Panorama** regelt die Stereobalance von links (−100 %) über die Mitte (0 %) bis rechts (+100 %). **S** schaltet die Spur innerhalb der vier Instrumente solo. Mehrere Solos sind möglich. Die interne Klangfläche bleibt dabei hörbar.
- **Hall** bestimmt den Anteil der Spur im Raum. Bei 0 % hörst du das Signal direkt, bei 100 % nur den Hall. Für einen sanften Einstieg probiere 15–25 %. Der gemeinsame Instrumentenbus übernimmt die aktuellen Raumparameter einschließlich Größe, Nachhallzeit, Shimmer und Freeze. Der Hallanteil bleibt unabhängig vom Mix-Regler der Klangfläche. Ein vorhandener Nachhall klingt nach dem Stummschalten weiter. Bei Freeze nimmt der Raum kein neues Signal auf.
- **FX** öffnet die eigene Kette der Spur. Über **+ VST3 hinzufügen** lassen sich bis zu acht Stereo-Effekte einsetzen. Ein Doppelklick auf den Namen öffnet den Editor. Ziehen oder die Pfeile ändern die Reihenfolge. **Bypass** umgeht die ganze Kette, **An/Aus** nur einen Effekt. **Speichern als** sichert die Kette mit Eingangspegel und Bypass als `.flfx`. Über **Profil laden** kannst du sie auf anderen Spuren einsetzen. Der globale Gain bleibt dabei erhalten.
- Für getrennte MIDI-Kanäle stellst du je Spur einen anderen Kanal ein. Zwei Spuren auf demselben Kanal spielen als Layer mit eigenen Effekten. Beim Wechsel des MIDI-Kanals bleiben die Effekte an der Spur.

Der Signalweg führt vom Instrument durch die Spur-FX, dann über Pegel und Balance zum Hallanteil. Die Summe kommt nach den internen Synth-Effekten und der Conductor-Überblendung hinzu. So bleiben gehaltene Noten beim Presetwechsel erhalten. Globaler Gain, [Master Rack](master-rack.md) und Ausgangsschutz wirken auf den Gesamtmix. Die Latenz von Instrument und Inserts wird bis zu insgesamt zwei Sekunden pro Spur ausgeglichen.

**Bank sichern** speichert Instrumente und Effektketten mit Plug-in-Zuständen, Kanal, Pegel, Panorama, Hallanteil, Solo und Mute. **Bank laden** ersetzt die Spuren erst, wenn alle benötigten Plug-ins geladen sind. Gehaltene Testnoten werden nicht zurückgerufen. Alte Bänke öffnen mit mittiger Balance, trocken und ohne Spur-FX. Das Master-Profil und die Einstellungen des Raums sicherst du separat im Master Rack und im Klangpreset.

## MIDI-Sequenzer

Öffne **Live Studio → Sequenzer**. Wähle im ersten Menü ein unter **Instrumente** geladenes VST3. Alle vier Spuren laufen mit einem gemeinsamen Tempo von 30 bis 180 BPM und einer gemeinsamen Länge von 1 bis 16 Takten im 4/4-Takt. Jede Spur hat ihre eigene Pianorolle mit bis zu 96 Noten. Auch bei gleichem MIDI-Eingangskanal bleiben ihre Sequenzen getrennt.

### Die Melodie zu Licht durch Leinen ausprobieren

1. Lade das Klangpreset **Licht durch Leinen** und ein VST3-Instrument, zum Beispiel **The Legend HZ**. Beginne mit niedrigem Spurpegel. Für mehrstimmiges Spiel braucht das Instrument einen polyphonen Klang.
2. Wähle im Sequenzer die Spur aus und klicke **Leinen 60 s**. Die Vorlage ist nur verfügbar, solange alle Spuren leer sind. Sie setzt 14 Noten in Cmaj7 auf das Sechzehntelraster, stellt 60 BPM und 15 Takte ein und schaltet den Loop aus. Die Klang- und Mixer-Einstellungen bleiben erhalten.
3. **Play** startet alle Spuren gemeinsam ab dem ersten Takt. Der letzte Ton klingt vor dem Ende der Minute aus. **Loop** wiederholt die Sequenz. **Stop** löst die vom Sequenzer gehaltenen Noten. Hall und Release können nachklingen. **Instrumente → Panic** stoppt zusätzlich die Testnoten und sendet All Notes Off und All Sound Off.
4. Über **Instrumente → Bank sichern** speicherst du Noten, Tempo, Taktzahl und Loop zusammen mit den Instrumenten und Spur-FX. Das Laden einer Bank und ein Wechsel des Audiogeräts stoppen den Sequenzer. Ältere Bänke haben leere Sequenzen. Für bisherige App-Versionen die alte Bank behalten und die neue unter einem neuen Namen sichern.

### Noten bearbeiten

- Die Taktleiste über der Pianorolle zeigt das ganze Stück. Klicke auf einen Takt, um ihn zu bearbeiten. **Folgen** wechselt beim Spielen zur aktuellen Seite. Mit **− / +** verschiebst du die sichtbaren Oktaven.
- Klicke ins Raster, um eine Note zu setzen. Für Akkorde setze mehrere Tonhöhen in dieselbe Spalte. Ziehe eine Note zum Verschieben. Ziehe beim Setzen oder am rechten Rand einer vorhandenen Note, um die Länge zu ändern. Eine ausgewählte Note erscheint orange. **Länge** zählt Sechzehntel, auch über Taktgrenzen hinweg. **Anschlag** regelt die MIDI-Velocity von 1 bis 127.
- Rechtsklick oder **Löschen** entfernt eine Note. **Spur leeren** löscht die Noten der gewählten Spur. **Rückgängig** nimmt die letzte lokale Bearbeitung zurück. Das Entfernen eines Instruments entfernt auch seine Noten.
- Noten gleicher Tonhöhe dürfen sich innerhalb einer Spur nicht überschneiden. Verkürze die Sequenz erst, wenn alle Noten in die neue Länge passen. Die Taktzahl gilt für alle Spuren.
- Änderungen wirken während des Spiels. Das Timing läuft in der App auch bei geschlossenem Live Studio oder getrennter MCP-Verbindung weiter. Ein Start oder Stopp des Conductors steuert den Sequenzer nicht mit.

## Bild, Ton und YouTube

### Syphon Out auf dem Mac

1. Wähle unter **Live Studio → Broadcast** Partikel, ein bewegtes Motiv oder ein Standbild und stelle die Auflösung ein. Möglich sind 720p, 1080p, 1440p und 2160p mit einer Zielrate von 30 Bildern pro Sekunde.
2. Drücke **Syphon Out**. Öffne auf demselben Mac in einer App mit Syphon-Eingang die Quelle **Filterlabor Live**. Der Status wechselt beim Verbinden von **Warte auf Empfänger** zu **Verbunden**. Andere lokale Syphon-Clients können die Bilder ebenfalls empfangen.
3. **Stop Syphon** beendet die Bildfreigabe. Die Ausgabe läuft auch bei geschlossenem Live-Studio-Fenster weiter. Ein Live-Profil speichert die Bildauswahl und Auflösung. Der Ausgang wird jedes Mal von Hand gestartet.

Syphon liefert lokal das Bild ohne Bedienoberfläche und ohne Ton. Das Master-Signal steuert die Bewegungen auch bei stummer Abhöre. Für die Ausgabe brauchst du weder Stream-Key noch FFmpeg. Die Bitrate gilt nur für MP4 und YouTube. Beide können jeweils parallel zu Syphon laufen. Die Ausgänge berechnen ihre Animation getrennt und sind nicht bildsynchron. Das erhöht insbesondere bei 4K die Grafiklast. Vor einem Quellen- oder Auflösungswechsel alle aktiven Videoausgänge stoppen.

### Den Partikelschleier senden

1. Öffne **Live Studio → Broadcast** und aktiviere unter der Vorschau **Partikel**. Der Schleier füllt das gesamte Video. Du brauchst keine Bilddatei.
2. **Farbe aus Ambient** übernimmt die Palette aus der Ambient-Ansicht und folgt dortigen Farbwechseln. Alternativ stellst du **Röhre**, **Dämmerung**, **Polarlicht** oder **Silber** für die Ausgabe fest ein. Bewegst du die Partikel in der Ambient-Ansicht mit der Maus, reagieren sie auch im Video.
3. Wähle Auflösung und Bitrate. **Live-Profil sichern** merkt sich die Partikelquelle und die Farbauswahl. **MP4 aufnehmen** und **YouTube** verwenden dieselbe Quelle. Zum Wechsel zurück zum Motiv drücke nach dem Stoppen erneut **Partikel**.

Der Encoder berechnet den Schleier mit demselben Metal-Renderer wie die Ambient-Ansicht. Er reagiert auf das Stereosignal des Masters. Das Video läuft mit 30 Bildern pro Sekunde weiter, auch wenn du die Ansicht wechselst oder das Live Studio schließt. Die kleine Vorschau und die Ausgabe haben jeweils eine eigene Simulation. Einzelne Partikel können sich daher in ihrer Position unterscheiden. Für die Partikel ist Metal erforderlich. Bei hoher Grafiklast zuerst 720p ausprobieren.

### Motive und Ausgabe

Filterlabor nutzt ein Galeriemotiv oder eine eigene PNG- oder JPEG-Datei bis 48 MiB. Das Bild füllt die 16∶9-Fläche und kann am Rand beschnitten werden. **Animation** ergänzt eine auf das Stereosignal reagierende Bewegung. Fenster, Mauszeiger und Plug-in-Editoren bleiben außerhalb des Videos.

### Auflösung und Bitrate

Wähle unter **Live Studio → Broadcast → YouTube / RTMPS** im Auflösungsmenü die gewünschte Qualität. Die Auswahl setzt die empfohlene Videobitrate. Über den Regler kannst du sie anpassen. **Live-Profil sichern** speichert beide Werte. Dieselbe Auswahl gilt für MP4 und YouTube.

| Profil | Bildgröße | H.264 bei 30 fps | Einstellbarer Bereich |
|---|---:|---:|---:|
| 4K UHD | 3840 × 2160 | 42 Mbit/s | 11–50 Mbit/s |
| 2K QHD | 2560 × 1440 | 21 Mbit/s | 7–30 Mbit/s |
| Full HD | 1920 × 1080 | 14 Mbit/s | 5–18 Mbit/s |
| HD | 1280 × 720 | 8 Mbit/s | 3–18 Mbit/s |

Die Empfehlungen folgen den [YouTube-Encodereinstellungen](https://support.google.com/youtube/answer/2853702?hl=de). Für 4K verwendet YouTube normale Latenz. Plane beim Upload Reserve für Ton, Protokolldaten und Schwankungen ein. Für knappe Bandbreite gibt es zusätzlich 720p30 mit 4 Mbit/s.

Meldet YouTube eine [abweichende Videoauflösung](https://support.google.com/youtube/answer/3006768?hl=de), richte dich nach der für die Sendung erwarteten Bildgröße. Bei **2560 × 1440** wähle zuerst **2K 1440p30** und stelle anschließend die konkret vorgeschlagene Bitrate ein, etwa **13 500 kbit/s**. Die Auswahl der Auflösung setzt die Bitrate wieder auf den allgemeinen Richtwert. Sichere die Kombination als eigenes Live-Profil. Der Wechsel wird beim nächsten Encoderstart wirksam. Für eine 4K-Sendung prüfe vor dem Start in YouTube Studio die normale Latenz und die automatische Auflösungserkennung oder wähle einen für 2160p konfigurierten Streamschlüssel.

Für 2K und 4K verwendet der Encoder nach Möglichkeit die Hardwarebeschleunigung von Apple VideoToolbox. Kann sie beim Start keine konstante Bitrate bereitstellen, versucht er es mit libx264. Die Partikel werden in der gewählten Auflösung berechnet. Für scharfe Standbilder möglichst ein Motiv mit mindestens der gewählten Bildgröße verwenden.

Der Encoder erzeugt H.264 mit konstanter Zielbitrate, Rec. 709 und einem Keyframe alle zwei Sekunden. Für den Ton rechnet er die Geräterate in AAC-Stereo mit 44,1 kHz und 128 kbit/s um.

### Auf YouTube senden

1. Bereite die Sendung in YouTube Studio vor. Prüfe Sichtbarkeit, Autostart und verfügbaren Upload. Bei aktiviertem Autostart kann YouTube sofort veröffentlichen. Verwende für die erste Probe eine private Sendung.
2. Beende eine eventuell laufende MP4-Aufnahme. Gib nur den Stream-Key in der App ein. Das Ziel ist der direkte [RTMPS-Eingang von YouTube](https://developers.google.com/youtube/data/live/guides/rtmps-ingestion).
3. Klicke **YouTube** und bestätige innerhalb von zehn Sekunden mit **Jetzt live senden**. Prüfe Empfang und Veröffentlichungsstatus in YouTube Studio. Die Anzeige in Filterlabor beschreibt den lokalen Encoder.
4. Zum Beenden **Stop YouTube** wählen und den Status in YouTube Studio prüfen. Bei Verbindungsfehlern, überlastetem Encoder oder einem Audio-Gerätewechsel die Ursache beheben und manuell neu starten.

Der Key wird zur Laufzeit über einen lokalen Kanal an den Encoder übergeben. Er gehört zu keinem Profil und erscheint weder im MCP-Status noch in der Befehlszeile. Eine Sendung lässt sich nur in der App starten. Klangänderungen über MCP werden im laufenden Stream hörbar.

## Was wird gespeichert?

Unter `~/Library/Application Support/Filterlabor/` liegen getrennte Dateien.

| Ordner | Inhalt |
|---|---|
| `Drone-Presets/*.xml` | Persönlicher Synth-Klang |
| `Master-Profiles/*.flrack` | Globaler Gain, Rack-Eingangspegel, Effekte, Reihenfolge und Bypass. Bei älteren Dateien ohne Gain bleibt der aktuelle Wert erhalten. |
| `Instrument-Banks/*.fltracks` | Instrumente, Spurmischer, Spur-FX und Sequenzen |
| `Instrument-FX/*.flfx` | Wiederverwendbare VST3-Kette für eine Instrumentenspur |
| `Live-Profiles/*.fllive` | Conductor, Motiv, Animation, Partikel, Farbwahl, Auflösung und Bitrate. Eigene Bilddateien bleiben am ursprünglichen Speicherort. |

Ein Live-Profil lädt Einstellungen für den nächsten Start. Es startet keine Wiedergabe, Aufnahme oder Sendung. Ein gespeicherter generativer Klang stellt seine Regler wieder her. Die Bewegung kann bei jedem Durchlauf anders ausfallen.

## Voraussetzungen für den Download

Die Pakete von 1.4.0 enthalten den Hilfsprozess für MP4 und YouTube. Die passenden dynamischen FFmpeg-Bibliotheken werden separat benötigt. Geprüft wurde Homebrew FFmpeg 9.1 unter macOS 27.3 auf Apple Silicon. Der Hilfsprozess sucht unter `/opt/homebrew/opt/ffmpeg/lib/` nach libavformat 63, libavcodec 63, libavutil 61, libswscale 10 und libswresample 7. Prüfe bei einer anderen Installation die Versionsnummern. Bei abweichenden Hauptversionen kannst du aus den Quellen gegen deine lokale Installation bauen. Für Audio und Syphon brauchst du diese Bibliotheken nicht. Die DMG und das ZIP enthalten unter `mcp/` den optionalen Python-Adapter und unter `docs/` die Anleitungen. Kopiere beide Ordner bei Bedarf vor dem Auswerfen auf deinen Mac.

## Bauen und lokal prüfen

CMake lädt für Syphon eine festgelegte Version des [Syphon-Frameworks](https://github.com/Syphon/Syphon-Framework) und bindet es in die Standalone-App ein. Die VST3-Version lädt keinen Syphon-Server. Mit `-DFILTERLABOR_SYPHON=OFF` lässt sich diese Abhängigkeit abschalten. Der Test `syphon_client_test` setzt Syphon und einen Metal-fähigen Mac voraus.

Für MP4 und YouTube werden neben den üblichen Projektabhängigkeiten `pkg-config` und FFmpeg mit libx264, AAC und RTMPS benötigt. CMake sucht nach libavformat und libavcodec ab Version 60 sowie libavutil, libswscale und libswresample. Bei fehlenden Entwicklungsbibliotheken bleibt der Audiobetrieb verfügbar. Der Hilfsprozess in `Contents/Helpers` verwendet die lokal installierten FFmpeg-Bibliotheken. Der lokale Build ist für diesen Mac eingerichtet.

```sh
cmake -S . -B build/master -DCMAKE_BUILD_TYPE=Release -DFILTERLABOR_COPY_PLUGIN=OFF
cmake --build build/master --parallel 4 --target Filterlabor_Standalone master_rack_test encoder_loopback_test syphon_client_test
app=build/master/Filterlabor_artefacts/Release/Standalone/Filterlabor.app
codesign --force --sign - "$app/Contents/Helpers/FilterlaborEncoder"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"
ctest --test-dir build/master -R '^master_rack_test$' --output-on-failure
build/master/master_rack_test --studio "$(mktemp -d)"
/usr/bin/python3 -I -S tests/syphon_test.py build/master
/usr/bin/python3 -I -S tests/live_control_test.py build/master/master_rack_test
/usr/bin/python3 -I -S tests/encoder_loopback_test.py build/master/encoder_loopback_test
/usr/bin/python3 -I -S tests/encoder_loopback_test.py build/master/encoder_loopback_test --particles
/usr/bin/python3 -I -S tests/encoder_loopback_test.py build/master/encoder_loopback_test --particles --height 1440
/usr/bin/python3 -I -S tests/encoder_loopback_test.py build/master/encoder_loopback_test --particles --height 2160
```

Für den zusätzlichen MIDI-, Mixer- und Banktest mit installiertem FabFilter Twin 3, Pro-Q 4 und Pro-L 2 beim Aufruf von `--studio` hinter dem Zielordner `--instrument` ergänzen. Der Loopback-Test benötigt `ffmpeg` und `ffprobe` im Suchpfad. Sein gesonderter Encoder sendet ausschließlich an einen Testempfänger auf 127.0.0.1. Diese Tests veröffentlichen nichts auf YouTube.

Mit einem eigenen Drone-Preset und einem Master-Profil samt Gain lässt sich die komplette Kette 30 Sekunden lang ohne Audioausgabe prüfen. Der Conductor läuft dezent und lässt die letzten sechs Sekunden ausklingen. Die Zieldatei muss neu sein. Die drei Pfade im folgenden Aufruf durch die eigenen Dateien ersetzen.

```sh
build/master/master_rack_test --rehearsal "Klang.xml" "Master.flrack" "Probe.mp4"
build/master/master_rack_test --rehearsal "Klang.xml" "Master.flrack" "Schleier.mp4" --particles
build/master/master_rack_test --rehearsal "Klang.xml" "Master.flrack" "Schleier-4K.mp4" --particles 2160
```
