# Filterlabor: Preset-Pack "Wandel"

Sechzehn eigene Drone-Presets für Filterlabor. Zusammen decken sie alle Parametergruppen eines Drone-Presets ab:
alle sechs Tongeneratoren und alle vier Wellen, Lage oben, Glätte, Luft, Glanz, Schwinden, Verstimmung, Entflechten,
Saturation bis hinunter auf linear, das Ensemble, Bach-Stücke in allen drei Spielweisen, eine binaurale Schwebung,
eigene Hall-Einstellungen (eine mit Shimmer) und Hall-Presets, eigene EQ-Kurven und EQ-Presets, die Fett-Stufe und
gekoppelte Fundklänge ("Mit Drone"). Die vier Presets mit Fundklängen speichern Kategorien und Mixer-Einstellungen,
aber keine festen Spurbelegungen. Vier Paare sind als Start und Ziel einer Reise auf der Seite "Wandel" gedacht.

Die Angaben hier beruhen auf Einstellungen und Messungen. Eine Hörprüfung steht aus.

## Installieren

1. Beende vor der Installation Filterlabor und alle Hosts, in denen das Plugin geöffnet ist. Starte den Installer nur
   einmal und ändere während der Installation keine Presetdateien.
2. Im Finder einen Doppelklick auf `Installieren.command`. Es öffnet sich ein Terminal-Fenster, das Skript kopiert
   die Presets nach `~/Library/Application Support/Filterlabor/Drone-Presets/` und sagt, was es getan hat.
3. Falls macOS das Öffnen blockiert, prüfe zuerst die Herkunft der Datei. Wenn du der Quelle vertraust, kannst du
   in den Systemeinstellungen unter "Datenschutz & Sicherheit" die Option "Dennoch öffnen" verwenden, sofern sie
   angeboten wird.
4. Ein Preset gleichen Namens, das schon da ist und anders aussieht, wird vorher in einen neuen Ordner
   `~/Library/Application Support/Filterlabor/Backups/<Zeitpunkt>-vor-preset-pack.<Kennung>/` verschoben, dann setzt
   das Skript das neue Preset ein. Ein gleiches bleibt unberührt. Zwischen beiden Schritten fehlt das Preset für einen
   Augenblick: bricht das Skript genau dort ab, liegt die alte Fassung im Sicherungsordner. Werkspresets und alles
   andere fasst das Skript nicht an, es löscht nichts und braucht weder Administratorrechte noch Netz.
5. Das Skript installiert genau die 16 Dateien dieses Packs. Jede muss ein lesbares XML-Dokument mit der Wurzel
   `DronePreset` und dem Namen der Datei sein, sonst bricht es vor der ersten Änderung ab, ebenso wenn eine fehlt.
   Andere Dateien neben dem Skript beachtet es nicht.
6. Das Skript lehnt symbolische Links und nicht reguläre Dateien als Quelle und Ziel ab. Es prüft außerdem die Ordner
   Filterlabor, Drone-Presets und Backups auf symbolische Links. Bei einem Fehler bleiben bereits installierte Presets
   erhalten. Sichere wichtige eigene Presets zusätzlich selbst.

Öffne Filterlabor nach der Installation wieder. Öffne im Tab Drone das Preset-Menü in der Kopfzeile. Es zeigt den
Namen des aktuellen Presets. Die installierten Presets stehen unter "Eigene Presets". Du findest sie auch in der
Zielauswahl auf der Seite "Wandel".

## Entfernen

Das gewünschte Preset auswählen, das Menü erneut öffnen und "Löschen (in den Papierkorb): [Name]" wählen. Die Datei
landet im Papierkorb.

## Die Presets

Alle 16 Presets stehen auf Oktave 2. Bei Grundton D entspricht das D2 mit rund 73 Hz und einer Sub-Schicht eine
Oktave darunter. Ein Stück mit Akkordbegleitung kann die Tonhöhen der Schichten verändern. Die Wellen heißen in der
Oberfläche Saw (Sägezahn), Square (Rechteck), Tri (Dreieck) und Sine (Sinus), die Kategorien der Fundklänge und die
Arten der EQ-Bänder tragen dort ebenfalls englische Namen.

| Preset | Einstellungen in Worten | Zeigt |
|---|---|---|
| Ebbe | D, Quinte, Welle Sine. Sub, Grund mit Obertönen, Atem, Obertöne in Hoch, Spitze stumm. Wenig Bewegung, Cutoff 1300 Hz, 18 dB. Goldberg-Bass als Akkorde, Durchlauf 8 Minuten. | Reise mit Flut, Bach (Goldberg-Bass, Akkorde), Lage oben +1, Glätte 60 %, Luft, Verstimmung 30 %, Saturation 60 %, Hall-Preset Stilles Gewölbe |
| Flut | D, Welle Sine. Klassisch in Sub und Grund, Atem, Klangschale, Atem. Mehr Bewegung, breiter, Cutoff 2600 Hz, 12 dB. Cello-Suite als Melodie, Durchlauf 5 Minuten. | Reise mit Ebbe, Bach (Cello-Suite, Melodie), eigener Hall (Weite, 12 s), eigene EQ-Kurve (Bell 260 Hz, -1,5 dB), Entflechten 80 %, Schwinden 40 %, Glätte 80 % |
| Windstille | A, Sus2, Welle Tri. Klassisch und Obertöne im Wechsel, sehr wenig Bewegung, Cutoff 1900 Hz, 12 dB. | Reise mit Sturmnacht, Welle Tri, Lage oben +1, Glätte 70 %, Luft 30 %, Glanz 10 %, Verstimmung 0 %, Hall-Preset Lichte Halle |
| Sturmnacht | A, Moll, Welle Saw (wirkt hier nur im Schwarm). Obertöne, Atem, Schwarm, Chor, Atem. Viel Bewegung, Rauschen 20 %, Cutoff 850 Hz mit 1,2 Oktaven Filterbewegung, 24 dB. Ensemble. Fundklänge: nur Distant thunder. | Reise mit Windstille, Welle Saw, Schwarm, Chor, Ensemble (Dichte 60 %, Wechsel 40 s), Fundklänge Distant thunder (Wetter: Sturm), Hall-Preset Große Halle |
| Erster Frost | E, Sus4, Welle Sine. Zwei Klangschalen in Mitte und Hoch, Cutoff 3400 Hz, 12 dB. Fundklänge: nur Ice cracking. | Reise mit Tauwetter, Klangschale, Lage oben +1, Luft 45 %, Glanz 20 %, eigener Hall mit Shimmer (+12, 25 %), Fundklänge Ice cracking (Wetter: Frost) |
| Tauwetter | E, Quinte, Welle Tri. Klassisch in Sub und Grund, Atem, Chor, Atem, Lage oben +2. Cutoff 1700 Hz, 18 dB. Fundklänge: Hydrophone und Underwater resonance. | Reise mit Erster Frost, Welle Tri, Atem, Schwinden 30 %, eigene EQ-Kurve (High Shelf 5 kHz, -2 dB), Fundklänge Hydrophone und Underwater resonance (Wetter: Wasser), Hall-Preset Konzerthalle |
| Morgenchor | F, Dur, Welle Sine. Sub Klassisch, Grund Obertöne, Mitte Chor, Hoch und Spitze Atem, Lage oben +2. Air als Beides, Durchlauf 7 Minuten, Cutoff 2400 Hz. | Reise mit Abendchor, Bach (Air, Beides), Entflechten 60 %, Schwinden 35 %, EQ-Preset Vokalklarheit, Hall-Preset Stilles Gewölbe |
| Abendchor | C, Quinte, Welle Sine. Sub Klassisch, Grund Obertöne, Mitte Chor, Hoch Atem, Spitze Klangschale, Lage oben +2. Präludium C-Dur als Akkorde, Durchlauf 10 Minuten. Cutoff 1500 Hz, Saturation linear. | Reise mit Morgenchor, Bach (Präludium, Akkorde), Saturation 0 % (linear), eigener Hall (Platte, 3,2 s), Entflechten 60 %, Verstimmung 50 % |
| Ferne Sender | G, Quinte, Welle Square in Klassisch und Schwarm. Rauschen 8 % bei 2,5 kHz, Cutoff 2000 Hz, 18 dB. Ensemble mit langem Wechsel. Fundklänge: Shortwave radio und Electromagnetic field. | Welle Square, Schwarm, Ensemble (Dichte 45 %, Wechsel 75 s), eigene EQ-Kurve (Bell 1,6 kHz, -2 dB), Fundklänge Shortwave radio und Electromagnetic field (Wetter: Funk), Hall-Preset Feine Platte |
| Schwebung 6 Hz (Kopfhörer) | C, Quinte, nur Welle Sine in Klassisch, Spitze stumm. Binaurales Paar 6 Hz um 261,6 Hz, die Begleitstimmen liegen bei höchstens 131 Hz. Fett 0 %, Hall-Mix 0 %, EQ aus. | binaurale Schwebung (nur über Kopfhörer) |
| Leinwand | D, Quinte. Mitte und Hoch stehen auf 0 %, Sub, Grund (Obertöne) und Spitze (Atem) bleiben aktiv. Lage oben +2, Cutoff 5500 Hz, 12 dB. | Ausgangspunkt für die Klangfläche, Lage oben +2, Luft 35 %, Glanz 15 %, Verstimmung 20 %, Hall-Preset Lichte Halle |
| Grundierung | G, Quinte. Mitte und Hoch stehen auf 0 %, Sub, Grund (Obertöne) und Spitze (Klangschale) bleiben aktiv. Lage oben +2, Cutoff 4500 Hz, 12 dB. | Ausgangspunkt für die Klangfläche, Klangschale, Lage oben +2, Hall-Preset Holzraum |
| Wurzelwerk | C, Moll, Welle Sine. Drei Schichten mit mindestens 60 % Pegel (Obertöne 80 %, Atem 70 %, Chor 70 %). Ensemble mit Halten. | Ausgangspunkt für "Mutieren", Ensemble mit Halten, Entflechten 60 %, Saturation 75 %, Glätte 85 %, Hall-Preset Kathedrale |
| Keimblatt | F, Sus2, Welle Sine. Drei Schichten mit mindestens 60 % Pegel (Klangschale 70 %, Obertöne 75 %, Atem 60 %), Lage oben +1. | Ausgangspunkt für "Mutieren", Klangschale, EQ-Preset Sanfte Präsenz, Hall-Preset Weite |
| Rostige Saite | E, Quinte, Welle Saw in Klassisch und Schwarm, Grund auf 82 Hz als Sägezahn. Resonance 25 %, Drive +2 dB, 24 dB. Fett 14 %. | Fett-Stufe und erhöhte Resonance, Welle Saw, Hall-Preset Dunkle Platte |
| Kesselhaus | D, Dunkel (kleine Sekunde), Welle Square. Cutoff 700 Hz, Resonance 20 %, 24 dB. Fett 10 %. | Fett-Stufe und erhöhte Resonance, Welle Square, eigene EQ-Kurve (Low Shelf 150 Hz, -2,5 dB), Hall-Preset Kleiner Raum |

### Reisen

Jedes Paar teilt den Grundton oder einen Grundton im Quintabstand. Das eine Preset laden, auf der Seite "Wandel" das
andere als Ziel wählen und starten. Was sich dabei bewegt:

- **Ebbe und Flut** (beide D): Raum (Stilles Gewölbe gegen eigene Weite, EQ, Entflechten, Luft), Schichten
  (Tongeneratoren und Pegel), Harmonie (Goldberg-Bass als Akkorde gegen Cello-Suite als Melodie), Bewegung (Bewegung
  30 gegen 60 %, Tempo, Schwinden, Verstimmung), Filter (1300 gegen 2600 Hz, 18 gegen 12 dB, Saturation).
- **Windstille und Sturmnacht** (beide A): Raum (Lichte Halle gegen Große Halle, die Fundklänge kommen dazu oder
  gehen), Schichten (Tri gegen Saw, andere Tongeneratoren, Lage oben, Ensemble), Harmonie (Sus2 gegen Moll),
  Bewegung (15 gegen 75 %, Rauschen, Filterbewegung 0,1 gegen 1,2 Oktaven), Filter (1900 gegen 850 Hz, 12 gegen
  24 dB).
- **Erster Frost und Tauwetter** (beide E): Raum (eigener Shimmer-Hall gegen Konzerthalle, EQ, Fundklänge Ice
  cracking gegen Hydrophone und Underwater resonance), Schichten (Klangschalen gegen Atem und Chor, Sine gegen Tri,
  Lage oben +1 gegen +2), Harmonie (Sus4 gegen Quinte), Bewegung, Filter (3400 gegen 1700 Hz).
- **Morgenchor und Abendchor** (F und C): Raum (Stilles Gewölbe mit EQ gegen eigene Platte ohne EQ), Schichten,
  Harmonie (F-Dur mit Air als Beides gegen C mit Präludium als Akkorde), Bewegung, Filter (2400 gegen 1500 Hz,
  Saturation 100 % gegen linear).

Die vier Paare unterscheiden sich in allen fünf Parametergruppen. `pack_test` prüft im vollständigen Lauf beide
Richtungen mit jeweils einer Minute Testdauer. Er zählt die bewegten Gruppen und prüft, ob die Reise das Ziel
erreicht. Zum Bestehen müssen sich mindestens vier Gruppen bewegen, im Lauf vom 20.12.2026 waren es in allen acht
Richtungen fünf. Die Oberfläche bietet Reisen ab fünf Minuten an. Eine Reise übernimmt keine gespeicherten
Spurbelegungen. Bereits fixierte Aufnahmen bleiben ihren Spuren zugeordnet. Die Zufallsauswahl kann auf die geänderten
Kategorien reagieren und andere lokale Aufnahmen laden.

### Fundklänge

Sturmnacht, Erster Frost, Tauwetter und Ferne Sender schalten die Fundklänge ein und koppeln sie an den Drone ("Mit
Drone"). Das Pack enthält keine Aufnahmen. Die Zufallsauswahl verwendet nur Aufnahmen mit CC0-Angabe in den lokalen
Metadaten der ausgewählten Kategorien. Ohne passende Aufnahmen bleiben die zufällig belegten Spuren still, der Drone
selbst spielt weiter. Bereits fixierte Aufnahmen bleiben zugeordnet und können unabhängig von der Auswahl spielen.
Eigene Dateien kannst du auf einer Spur fixieren. Für die automatische Auswahl eigener Dateien ohne CC0-Angabe wähle
"Frei". Unter Klänge, Seite Quellen, lädt "Zufallsauswahl laden" Aufnahmen von freesound.org. Dafür brauchst du einen
eingerichteten Freesound-Schlüssel.

Die ausgewählten Kategorien eines Presets gehören jeweils zur selben Wetterart der Ambient-Ansicht. Distant thunder
steht für Sturm, Ice cracking für Frost, Hydrophone und Underwater resonance für Wasser, Shortwave radio und
Electromagnetic field für Funk. Welche Wetterart erscheint, richtet sich nach der gerade stärksten spielenden Spur mit
bekannter Kategorie. Eine fixierte Aufnahme kann daher ein anderes Wetter auslösen. Ohne spielende Spur bleibt die
letzte Wetterart erhalten. Gezeichnet wird das Wetter in den eingebauten Szenen bei eingeschalteter Bewegung. Ein
eigenes Preset wählt keine Szene, die gewählte bleibt.

### Klangfläche

Bei Leinwand und Grundierung stehen die Schichtpegel von Mitte und Hoch auf 0 %. Sub, Grund und Spitze bleiben aktiv.
"Lage oben" steht auf +2. Der Cutoff liegt bei Leinwand bei 5500 Hz und bei Grundierung bei 4500 Hz. Beide sind als
Ausgangspunkte für eine Klangfläche gedacht. Die Klangfläche selbst gehört nicht zu einem Preset und wird nicht
mitgespeichert. So kommt sie dazu: Tab Klänge, im Browser bei einer lokalen Aufnahme das Zeilenmenü "Spur" öffnen,
"Als Klangfläche" wählen, dann auf der Seite "Fläche" den Schalter auf An stellen.

### Mutieren

Wurzelwerk und Keimblatt haben jeweils drei Schichten mit mindestens 60 % Pegel. Der Drone-Pegel steht bei +1,93 dB
beziehungsweise -0,75 dB (der Regler reicht von -36 bis +6 dB). Beide Presets sind als Ausgangspunkte für "Mutieren"
auf der Seite "Wandel" gedacht.

## Messwerte

Gemessen mit dem echten Plugin ohne Host (`pack_test`): 48 kHz, Blöcke zu 512 Samples, Drone an, keine Noten, ganzer
Ausgang mit Hall, EQ und Gain in der Grundstellung (-6 dB), 30 s nach 20 s Vorlauf, ein Fenster. Die Fundklänge
schweigen dabei (leere Sammlung). Ziel ist der Median von sechs Werkspresets auf demselben Weg (Nummern 3, 32, 60,
100, 150 und 180): -24,57 dB. Die Rauheit stammt aus `tools/rauheit.py` an denselben 30 s. Sie ist ein Näherungsmaß,
und ein einzelnes Fenster von 30 s streut bei langsam wandernden Klängen.

| Preset | Pegel (RMS) | Spitze | Rauheit |
|---|---|---|---|
| Ebbe | -24,6 dB | 0,198 | 6,0 % |
| Flut | -24,6 dB | 0,234 | 9,4 % |
| Windstille | -24,6 dB | 0,229 | 5,8 % |
| Sturmnacht | -24,6 dB | 0,274 | 13,2 % |
| Erster Frost | -24,6 dB | 0,254 | 8,6 % |
| Tauwetter | -24,6 dB | 0,244 | 3,3 % |
| Morgenchor | -24,6 dB | 0,268 | 6,9 % |
| Abendchor | -24,6 dB | 0,253 | 3,5 % |
| Ferne Sender | -24,6 dB | 0,202 | 10,1 % |
| Schwebung 6 Hz (Kopfhörer) | -24,6 dB | 0,199 | 0,0 % |
| Leinwand | -24,6 dB | 0,216 | 1,9 % |
| Grundierung | -24,6 dB | 0,198 | 2,9 % |
| Wurzelwerk | -24,6 dB | 0,247 | 5,8 % |
| Keimblatt | -24,6 dB | 0,258 | 9,1 % |
| Rostige Saite | -24,6 dB | 0,269 | 34,3 % |
| Kesselhaus | -24,6 dB | 0,215 | 24,3 % |

Alle liegen innerhalb von 0,01 dB am Ziel, keine Spitze erreicht 0,3. Rostige Saite und Kesselhaus sind die beiden
Presets mit eingeschalteter Fett-Stufe. Sie verwenden tiefe Sägezahn- beziehungsweise Rechteckschwingungen, Resonance
und bei Kesselhaus zusätzlich die kleine Sekunde der Stimmung "Dunkel". Ihre Rauheitswerte liegen über denen der
übrigen Presets. Sturmnacht hat 20 % Rauschen, und das Maß überschätzt Rauschen (weißes Rauschen allein kommt auf
28 %). Ferne Sender liegt mit 8 % Rauschen knapp über 10 %. Die übrigen zwölf liegen unter 10 %. Bei der
Kopfhörer-Fassung misst das Maß jeden Kanal für sich, die Schwebung zwischen den Ohren sieht es nicht.

---

# README (English)

Sixteen user Drone presets for Filterlabor. Together they cover all parameter groups of a Drone preset: all six
generators and all four waves, Upper register, Smoothness, Air, Sparkle, Fade, Detune, Unmask, Saturation down to
linear, Ensemble, Bach pieces in all three modes, one binaural pair, custom reverb settings (one with Shimmer) and
reverb presets, custom EQ curves and EQ presets, Fat and recordings linked to the drone ("With drone"). The four
presets with linked recordings store category and mixer settings. They contain no track assignments. Four pairs are
meant as start and target of a journey on the page "Evolve". The descriptions are based on settings and
measurements. A listening review is still pending.

**Install:** quit Filterlabor and any hosts running the plugin first. Run only one installer at a time and do not edit
preset files during installation. Then double-click `Installieren.command` in Finder. It copies the presets to
`~/Library/Application Support/Filterlabor/Drone-Presets/`. If macOS blocks the downloaded script, check its source
first. If you trust the source, use Open Anyway in System Settings, Privacy & Security, if available. A different
file of the same name is first moved to a new folder
`~/Library/Application Support/Filterlabor/Backups/<time>-vor-preset-pack.<id>/`, an identical one is left alone.
Nothing is deleted, no administrator rights and no network are needed. The script installs exactly the 16 files of
this pack and checks each one as an XML document with the root `DronePreset`. It rejects symbolic links and
non-regular files as sources and destinations. It also checks the Filterlabor, Drone-Presets and Backups folders for
symbolic links. Presets installed before an error remain installed. Keep a separate backup of important user presets.
Reopen Filterlabor after installation and open the preset menu in the header of the Drone tab. It displays the
current preset name. The installed presets appear under "User presets".

**Remove:** select the preset, reopen the menu and choose "Move to trash: [name]".

**Journey pairs:** Ebbe and Flut, Windstille and Sturmnacht, Erster Frost and Tauwetter, Morgenchor and Abendchor.
The presets in each pair differ in all five parameter groups. The full pack test checks both directions, counts the
groups that move and checks arrival at the target. It requires at least four groups to move.

**Recordings:** Sturmnacht (Distant thunder), Erster Frost (Ice cracking), Tauwetter (Hydrophone, Underwater
resonance), Ferne Sender (Shortwave radio, Electromagnetic field). The pack contains no recordings. With drone uses
eligible CC0 recordings from the selected categories for random playback. Without matching recordings, random tracks
stay silent. Existing pinned recordings remain assigned and can still play. The drone itself runs independently of
the recording library.

**Sound surface:** Leinwand and Grundierung set Mid and High to zero and keep Sub, Root and Top active. Upper
register is set to +2. They are intended as starting points for a sound surface. The surface itself is not part of a
preset: Sounds tab, Browser, Local, row menu "Track", "As surface", then switch it on on the page "Surface".

**Mutate:** Wurzelwerk and Keimblatt each have three layer levels at or above 60 %. Both are intended as starting
points for Mutate.

**Headphones:** "Schwebung 6 Hz (Kopfhörer)" is a binaural sine pair with a difference of 6 Hz. It is a signal, with
no promise of any effect.

**Measured** (real plugin, 48 kHz, whole output, 30 s after 20 s): every preset at -24.6 dB RMS, the median of six
factory presets on the same path, peaks below 0.3. Roughness (`tools/rauheit.py`, an approximate measure) is below
10 % except for Ferne Sender (10.1 %), Sturmnacht (13.2 %, drone noise) and the two presets with Fat, low saw and
square waves and resonance: Rostige Saite (34.3 %) and Kesselhaus (24.3 %). See the German table above.
