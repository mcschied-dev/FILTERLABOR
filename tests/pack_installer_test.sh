#!/bin/bash
# Tests presets/wandel-pack/Installieren.command in throw-away home folders. It never touches the real one:
# every run gets its own HOME below a temporary folder with spaces in its path, which is removed at the end.
# Usage: pack_installer_test.sh [pack folder]
set -u
pack="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../presets/wandel-pack" && pwd)}"
root="$(mktemp -d "${TMPDIR:-/tmp}/filterlabor installer test XXXXXX")"
fails=0
n=0

check()   # description, condition result (0 = ok)
{
    n=$((n + 1))
    if [ "$2" -eq 0 ]; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi
}
newhome() { h="$root/home $1"; mkdir -p "$h"; echo "$h"; }
run()     # home, script -> sets rc and out
{
    out="$(HOME="$1" /bin/bash "$2" 2>&1)"; rc=$?
}
presets() { echo "$1/Library/Application Support/Filterlabor/Drone-Presets"; }
count()   { ls "$1" 2>/dev/null | grep -c '\.xml$'; }
leftovers() { ls -A "$1" 2>/dev/null | grep -c '^\.wandel-pack'; }

# 1 fresh
h="$(newhome a)"; run "$h" "$pack/Installieren.command"; t="$(presets "$h")"
[ "$rc" -eq 0 ] && [ "$(count "$t")" -eq 16 ] && echo "$out" | grep -q "Neu installiert: 16, ersetzt: 0, unverändert: 0"; check "frisch: 16 installiert" $?
ok=0; for f in "$pack"/*.xml; do cmp -s "$f" "$t/${f##*/}" || ok=1; done; check "frisch: alle 16 bytegleich" $ok
[ "$(stat -f '%Lp' "$t/Ebbe.xml")" = "644" ]; check "frisch: Rechte 644" $?
[ "$(stat -f '%l' "$t/Ebbe.xml")" = "1" ]; check "frisch: ein Verzeichniseintrag je Datei" $?
[ "$(leftovers "$t")" -eq 0 ]; check "frisch: keine Zwischendatei" $?
[ ! -e "$h/Library/Application Support/Filterlabor/Backups" ]; check "frisch: kein Sicherungsordner" $?

# 2 repeat
run "$h" "$pack/Installieren.command"
[ "$rc" -eq 0 ] && echo "$out" | grep -q "Neu installiert: 0, ersetzt: 0, unverändert: 16"; check "wiederholt: 16 unverändert" $?

# 3 two changed, one foreign
printf 'eigene Fassung Ebbe\n' > "$t/Ebbe.xml"; printf 'eigene Fassung Flut\n' > "$t/Flut.xml"; printf 'fremd\n' > "$t/Mein Preset.xml"
run "$h" "$pack/Installieren.command"; b="$h/Library/Application Support/Filterlabor/Backups"
[ "$rc" -eq 0 ] && echo "$out" | grep -q "Neu installiert: 0, ersetzt: 2, unverändert: 14"; check "geändert: 2 ersetzt" $?
d="$(ls -d "$b"/*-vor-preset-pack.* 2>/dev/null | head -1)"
[ "$(ls "$b" | wc -l | tr -d ' ')" -eq 1 ] && [ "$(cat "$d/Ebbe.xml")" = "eigene Fassung Ebbe" ] && [ "$(cat "$d/Flut.xml")" = "eigene Fassung Flut" ] && [ "$(ls "$d" | wc -l | tr -d ' ')" -eq 2 ]; check "geändert: Sicherung hält genau die beiden alten Fassungen" $?
cmp -s "$pack/Ebbe.xml" "$t/Ebbe.xml" && [ "$(cat "$t/Mein Preset.xml")" = "fremd" ]; check "geändert: neu eingesetzt, fremdes Preset unberührt" $?
[ "$(leftovers "$t")" -eq 0 ]; check "geändert: keine Zwischendatei" $?

# 4 second run with change in the same second: second backup folder
printf 'noch eine\n' > "$t/Ebbe.xml"; run "$h" "$pack/Installieren.command"
[ "$rc" -eq 0 ] && [ "$(ls "$b" | wc -l | tr -d ' ')" -eq 2 ]; check "zweiter Lauf: eigener Sicherungsordner" $?
echo "$out" | grep -q "Sicherungsordner: $b/"; check "zweiter Lauf: der Sicherungsordner wird sofort genannt" $?

# 5 target is a symlink
h="$(newhome b)"; t="$(presets "$h")"; mkdir -p "$t"; printf 'wichtig\n' > "$h/wichtig.txt"; ln -s "$h/wichtig.txt" "$t/Ebbe.xml"
run "$h" "$pack/Installieren.command"
[ "$rc" -eq 1 ] && [ "$(cat "$h/wichtig.txt")" = "wichtig" ] && [ -L "$t/Ebbe.xml" ]; check "Ziel als symbolischer Link: Abbruch, verlinkte Datei unberührt" $?
[ "$(leftovers "$t")" -eq 0 ]; check "Ziel als symbolischer Link: keine Zwischendatei" $?

# 6 broken symlink
h="$(newhome c)"; t="$(presets "$h")"; mkdir -p "$t"; ln -s "$h/gibt es nicht" "$t/Abendchor.xml"
run "$h" "$pack/Installieren.command"
[ "$rc" -eq 1 ] && [ "$(count "$t")" -eq 1 ] && [ ! -e "$h/gibt es nicht" ]; check "Ziel als kaputter Link: Abbruch, nichts angelegt" $?

# 7 directory as target
h="$(newhome d)"; t="$(presets "$h")"; mkdir -p "$t/Flut.xml"
run "$h" "$pack/Installieren.command"
[ "$rc" -eq 1 ] && [ -d "$t/Flut.xml" ] && [ "$(ls -A "$t/Flut.xml" | wc -l | tr -d ' ')" -eq 0 ]; check "Ziel als Ordner: Abbruch, Ordner leer" $?

# 8 target folder is a symlink
h="$(newhome e)"; mkdir -p "$h/Library/Application Support/Filterlabor" "$h/woanders"; ln -s "$h/woanders" "$h/Library/Application Support/Filterlabor/Drone-Presets"
run "$h" "$pack/Installieren.command"
[ "$rc" -eq 1 ] && [ "$(ls -A "$h/woanders" | wc -l | tr -d ' ')" -eq 0 ]; check "Zielordner als Link: Abbruch, nichts geschrieben" $?

# tampered sources: copies of the pack in a folder with spaces and umlauts
copy() { c="$root/Pack Kopie $1 (ä)"; mkdir -p "$c"; cp -p "$pack"/*.xml "$pack/Installieren.command" "$c/"; echo "$c"; }

# 9 missing file
c="$(copy fehlt)"; rm "$c/Tauwetter.xml"; h="$(newhome f)"; run "$h" "$c/Installieren.command"
[ "$rc" -eq 1 ] && [ ! -e "$h/Library" ]; check "Quelle fehlt: Abbruch vor jeder Änderung" $?

# 10 truncated xml
c="$(copy halb)"; printf '<DronePreset name="Ebbe" version="1">\n' > "$c/Ebbe.xml"; h="$(newhome g)"; run "$h" "$c/Installieren.command"
[ "$rc" -eq 1 ] && [ ! -e "$h/Library" ]; check "Quelle unvollständig: Abbruch vor jeder Änderung" $?

# 11 comment trick
c="$(copy trick)"; printf '<!-- <DronePreset name="Ebbe"> -->\n<AndereDatei/>\n' > "$c/Ebbe.xml"; h="$(newhome h)"; run "$h" "$c/Installieren.command"
[ "$rc" -eq 1 ] && [ ! -e "$h/Library" ]; check "Quelle mit falscher Wurzel: Abbruch vor jeder Änderung" $?

# 12 name mismatch
c="$(copy name)"; cp "$c/Flut.xml" "$c/Ebbe.xml"; h="$(newhome i)"; run "$h" "$c/Installieren.command"
[ "$rc" -eq 1 ] && [ ! -e "$h/Library" ]; check "Presetname passt nicht zum Dateinamen: Abbruch" $?

# 12b a line break at the end of the preset name
c="$(copy umbruch)"; printf '<DronePreset name="Ebbe&#10;" version="1"/>\n' > "$c/Ebbe.xml"; h="$(newhome i2)"; run "$h" "$c/Installieren.command"
[ "$rc" -eq 1 ] && [ ! -e "$h/Library" ]; check "Presetname mit Zeilenumbruch am Ende: Abbruch" $?

# 13 source is a symlink
c="$(copy link)"; mv "$c/Ebbe.xml" "$c/echt"; ln -s "$c/echt" "$c/Ebbe.xml"; h="$(newhome j)"; run "$h" "$c/Installieren.command"
[ "$rc" -eq 1 ] && [ ! -e "$h/Library" ]; check "Quelle als symbolischer Link: Abbruch" $?

# 14 extra foreign xml next to the script is ignored
c="$(copy extra)"; printf '<DronePreset name="Fremd" version="1"></DronePreset>\n' > "$c/Fremd.xml"; h="$(newhome k)"; run "$h" "$c/Installieren.command"; t="$(presets "$h")"
[ "$rc" -eq 0 ] && [ "$(count "$t")" -eq 16 ] && [ ! -e "$t/Fremd.xml" ]; check "fremde XML neben dem Skript: nicht installiert" $?

# 15 relative call with CDPATH set
h="$(newhome l)"; out="$(cd "$c" && CDPATH="/usr:/tmp" HOME="$h" /bin/bash Installieren.command 2>&1)"; rc=$?
[ "$rc" -eq 0 ] && [ "$(count "$(presets "$h")")" -eq 16 ]; check "relativer Aufruf mit CDPATH: 16 installiert" $?
h="$(newhome m)"; out="$(cd "$c" && HOME="$h" ./Installieren.command 2>&1)"; rc=$?
[ "$rc" -eq 0 ] && [ "$(count "$(presets "$h")")" -eq 16 ]; check "Aufruf als ./Installieren.command: 16 installiert" $?

# 16 link() never overwrites
printf 'a\n' > "$root/a"; printf 'b\n' > "$root/b"
/usr/bin/perl -e 'link($ARGV[0], $ARGV[1]) or die "$!\n";' "$root/a" "$root/b" 2>/dev/null; r=$?
[ "$r" -ne 0 ] && [ "$(cat "$root/b")" = "b" ]; check "link() überschreibt eine vorhandene Datei nicht" $?

# 17 read-only target folder: nothing can be moved or linked, the old version stays in place
h="$(newhome n)"; run "$h" "$pack/Installieren.command"; t="$(presets "$h")"; printf 'eigen\n' > "$t/Ebbe.xml"; chmod 555 "$t"
run "$h" "$pack/Installieren.command"; chmod 755 "$t"
[ "$rc" -eq 1 ] && [ "$(cat "$t/Ebbe.xml")" = "eigen" ]; check "Zielordner nur lesbar: Abbruch, alte Fassung an ihrem Platz" $?

echo
echo "$n Prüfungen, $fails Fehler"
rm -rf "$root"
exit "$fails"
