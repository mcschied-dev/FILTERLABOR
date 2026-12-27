FILTERLABOR   /   Version 1.4.0   /   macOS Apple Silicon

EN
New in 1.4.0
In the standalone app open Ambient > Live Studio or Studio > Output > Master.
Add trusted stereo VST3s, draw chords in the sequencer, automate presets
with Conductor, or send the picture to another local app with Syphon Out.
Save the instrument bank, master profile and live profile separately.
Keep copies of earlier banks. New banks include sequencer data.
Third-party VST3s are optional and must be installed separately.

Video recording and YouTube require compatible Apple Silicon Homebrew
FFmpeg 9 libraries under /opt/homebrew/opt/ffmpeg. They are not bundled.
The helper was tested with FFmpeg 9.1 on macOS 27.3.
Audio and Syphon work independently of FFmpeg. Syphon carries video only.
Monitor mute leaves the stream and recordings audible.
The optional MCP adapter is in mcp/. It is off by default. See docs/.

All 68 presets and the 48 stereo sources are built in.
Open Atlas/Atlas.html in a browser to audition all 68 sounds.
The optional XML files require version 1.1.2 or later. Back up your projects
and user presets first. Rescan after updating.
Coming from 1.0: the processor has 931 parameters, up from 154. Check
automation and note tails. Slope selects the stage count for Allpass and Phaser.
No DAW compatibility test or listening test was performed.
Quit Filterlabor and your DAW. Double-click Filterlabor Installer.
Select your components and click Install. Eject the disk image and rescan VST3s.

The installer and the builds are ad hoc signed and not notarized by Apple.
If macOS blocks launch, check the source and checksum first. Only if you trust
the source, use Open Anyway in System Settings > Privacy & Security if available.
The optional quarantine removal applies only to newly installed copies.
The installer does not change system-wide Gatekeeper settings.

DE
Neu in 1.4.0
Öffne in der Standalone-App Ambient > Live Studio oder Studio > Ausgang >
Master. Lade vertraute Stereo-VST3s, zeichne Akkorde im Sequenzer ein,
lass den Conductor Presets überblenden oder gib das Bild mit Syphon Out
an eine lokale App weiter. Sichere Instrumentenbank, Master-Profil und
Live-Profil getrennt. Behalte ältere Bänke. Neue enthalten auch die
Sequenz. Externe VST3s sind optional und separat zu installieren.

MP4 und YouTube benötigen kompatible Homebrew-Bibliotheken für FFmpeg 9
unter /opt/homebrew/opt/ffmpeg auf Apple Silicon. Sie liegen nicht bei.
Der Videoprozess wurde mit FFmpeg 9.1 unter macOS 27.3 geprüft.
Audio und Syphon funktionieren unabhängig von FFmpeg. Syphon liefert nur
das Bild. Auch bei stummer Abhöre bleiben Stream und Aufnahme hörbar.
MCP ist optional und anfangs aus. Adapter unter mcp/, Anleitungen unter docs/.

Alle 68 Presets und die 48 Stereoquellen sind eingebaut.
Öffne Atlas/Atlas.html im Browser, um alle 68 Klänge vorzuhören.
Die optionalen XML-Dateien brauchen Version 1.1.2 oder neuer. Sichere Projekte
und eigene Presets vorab. Starte die VST3-Suche nach dem Update.
Wer von 1.0 kommt: es gibt 931 Parameter statt 154. Prüfe Automation
und Ausklang. Bei Allpass und Phaser wählt Slope die Stufenzahl.
DAW-Kompatibilität und Klang wurden nicht praktisch getestet.
Beende Filterlabor und deine DAW.
Öffne „Filterlabor Installer“ per Doppelklick.
Wähle die gewünschten Komponenten und klicke auf „Installieren“.
Wirf das Disk-Image anschließend aus und starte die VST3-Suche deiner DAW.

Der Installer und die Programme sind ad hoc signiert und nicht
von Apple notarisiert.
Wenn macOS das Öffnen blockiert, prüfe zuerst Herkunft und Prüfsumme.
Nur wenn du der Quelle vertraust, verwende in den Systemeinstellungen
unter „Datenschutz & Sicherheit“ die Option „Dennoch öffnen“,
falls sie angeboten wird.
Die optionale Quarantänefreigabe gilt nur für die gewählten neuen Kopien.
Die Systemeinstellungen von Gatekeeper bleiben unverändert.

Standalone     ~/Applications/Filterlabor.app
VST3           ~/Library/Audio/Plug-Ins/VST3/
Backups        ~/Library/Application Support/Filterlabor/Backups/

https://github.com/mcschied-dev/FILTERLABOR/releases
https://support.apple.com/102445
