#!/bin/bash
# Installs the 16 drone presets of this pack into the own presets of Filterlabor.
# Double click in Finder opens Terminal and runs it. No sudo, no network, nothing is deleted:
# a file of the same name that differs is moved into a new backup folder first, an identical one is left alone.
# Symbolic links and non-regular files are refused as sources and targets.
# Quit Filterlabor and its hosts first and run only one installer at a time.
set -euo pipefail

script="${BASH_SOURCE[0]}"
case "$script" in
    /*) ;;
    *) script="$PWD/$script" ;;
esac
here="${script%/*}"
if [ -z "$here" ]; then
    here="/"
fi

support="$HOME/Library/Application Support/Filterlabor"
target="$support/Drone-Presets"
backups="$support/Backups"
backup=""          # made on demand, one new folder per run
tmp=""
probe=""

# The pack is exactly these files. Anything else next to the script is ignored, a missing one stops the run.
# tools/pack_bauen.py checks that this list matches the presets it writes.
names=(
    "Abendchor"
    "Ebbe"
    "Erster Frost"
    "Ferne Sender"
    "Flut"
    "Grundierung"
    "Keimblatt"
    "Kesselhaus"
    "Leinwand"
    "Morgenchor"
    "Rostige Saite"
    "Schwebung 6 Hz (Kopfhörer)"
    "Sturmnacht"
    "Tauwetter"
    "Windstille"
    "Wurzelwerk"
)
readonly names

finish()
{
    if [ -n "$tmp" ] && [ -f "$tmp" ]; then rm -f "$tmp"; fi
    if [ -n "$probe" ]; then rm -f "$probe"; fi
}
trap finish EXIT

stop()
{
    echo
    echo "Abbruch: $1"
    echo "Bis hierher installierte Presets bleiben installiert."
    echo
    echo "Fenster kann geschlossen werden."
    exit 1
}

# Stops unless the file is a readable XML document with the root DronePreset that carries the expected name.
check_preset()
{
    local file="$1" expected="$2" root xmlname
    if ! root="$(/usr/bin/xmllint --nonet --xpath 'name(/*)' "$file" 2>/dev/null)"; then
        stop "kein lesbares XML-Dokument: $expected.xml"
    fi
    if [ "$root" != "DronePreset" ]; then
        stop "kein Drone-Preset (falsche Wurzel): $expected.xml"
    fi
    # The mark at the end keeps a line break at the end of the name from being swallowed by the substitution.
    if ! xmlname="$(/usr/bin/xmllint --nonet --xpath 'concat(string(/DronePreset/@name), "#")' "$file" 2>/dev/null)"; then
        stop "der Presetname ist nicht lesbar: $expected.xml"
    fi
    if [ "$xmlname" != "${expected}#" ]; then
        stop "Presetname und Dateiname stimmen nicht überein: $expected.xml"
    fi
}

echo "Filterlabor: Preset-Pack installieren"
echo "Quelle: $here"
echo "Ziel:   $target"
echo

# Check everything before the first change: tools, sources, folders.
for tool in /usr/bin/xmllint /usr/bin/perl; do
    if [ ! -x "$tool" ]; then
        stop "das Systemprogramm fehlt: $tool"
    fi
done
for preset in "${names[@]}"; do
    file="$here/$preset.xml"
    if [ -L "$file" ] || [ ! -f "$file" ] || [ ! -r "$file" ]; then
        stop "die Quelle fehlt oder ist keine lesbare gewöhnliche Datei: $preset.xml"
    fi
    check_preset "$file" "$preset"
done
for dir in "$support" "$target" "$backups"; do
    if [ -L "$dir" ]; then
        stop "der Ordner ist ein symbolischer Link, das Skript schreibt dort nicht hinein: $dir"
    fi
    if [ -e "$dir" ] && [ ! -d "$dir" ]; then
        stop "hier liegt eine Datei statt eines Ordners: $dir"
    fi
done
mkdir -p "$target"

# A new preset is put in place with link(), which never overwrites. Make sure the folder can do that.
# The second name is removed only after link() has made it, so a file that already has that name is never touched.
probe="$(mktemp "$target/.wandel-pack.XXXXXXXX")"
if ! /usr/bin/perl -e '
    link($ARGV[0], $ARGV[1]) or die "$!\n";
    unlink($ARGV[1]) or die "$!\n";
' "$probe" "$probe.link"; then
    stop "die Probe mit einer festen Verknüpfung ist fehlgeschlagen, das Skript kann hier nicht sicher installieren: $target"
fi
rm -f "$probe"
probe=""

installed=0
replaced=0
unchanged=0
for preset in "${names[@]}"; do
    name="$preset.xml"
    file="$here/$name"
    dest="$target/$name"
    exists=0
    saved=""
    if [ -L "$dest" ]; then
        stop "das Ziel ist ein symbolischer Link und wird nicht ersetzt: $dest"
    fi
    if [ -e "$dest" ]; then
        if [ ! -f "$dest" ]; then
            stop "das Ziel ist keine gewöhnliche Datei: $dest"
        fi
        exists=1
        same=0
        cmp -s "$file" "$dest" || same=$?
        if [ "$same" -eq 0 ]; then
            echo "  unverändert:                      $preset"
            unchanged=$((unchanged + 1))
            continue
        fi
        if [ "$same" -ne 1 ]; then
            stop "der Vergleich ist fehlgeschlagen: $dest"
        fi
    fi

    # Copy next to the target first and check the copy, so that a failed copy never leaves half a preset behind.
    tmp="$(mktemp "$target/.wandel-pack.XXXXXXXX")"
    cp "$file" "$tmp"
    chmod 644 "$tmp"
    if ! cmp -s "$file" "$tmp"; then
        stop "die Kopie stimmt nicht mit der Quelle überein: $name"
    fi
    check_preset "$tmp" "$preset"

    if [ "$exists" -eq 1 ]; then
        if [ -z "$backup" ]; then
            mkdir -p "$backups"
            backup="$(mktemp -d "$backups/$(date -u +%Y-%m-%dT%H-%M-%SZ)-vor-preset-pack.XXXXXXXX")"
            echo "  Sicherungsordner: $backup"
        fi
        saved="$backup/$name"
        if [ -e "$saved" ] || [ -L "$saved" ]; then
            stop "der Sicherungsname ist bereits belegt: $saved"
        fi
        if [ -L "$dest" ] || [ ! -f "$dest" ]; then
            stop "das Ziel hat sich inzwischen geändert: $dest"
        fi
        # Move the file that is really there into the backup folder: what is displaced is what is kept.
        if ! /usr/bin/perl -e 'rename($ARGV[0], $ARGV[1]) or die "$!\n";' "$dest" "$saved"; then
            stop "die alte Fassung konnte nicht gesichert werden. Prüfe: $dest und $saved"
        fi
        if [ -L "$saved" ] || [ ! -f "$saved" ]; then
            stop "unerwarteter Dateityp, gesichert unter: $saved"
        fi
    fi

    # link() fails if the name is taken, so a file that appeared in the meantime is never overwritten.
    if ! /usr/bin/perl -e 'link($ARGV[0], $ARGV[1]) or die "$!\n";' "$tmp" "$dest"; then
        if [ "$exists" -eq 1 ]; then
            if /usr/bin/perl -e 'link($ARGV[0], $ARGV[1]) or die "$!\n";' "$saved" "$dest" 2>/dev/null; then
                stop "das Preset konnte nicht eingesetzt werden, die alte Fassung liegt wieder an ihrem Platz: $dest"
            fi
            stop "das Preset konnte nicht eingesetzt werden, die alte Fassung liegt unter: $saved"
        fi
        stop "das neue Preset konnte nicht angelegt werden: $dest"
    fi
    rm -f "$tmp"
    tmp=""

    if [ "$exists" -eq 1 ]; then
        echo "  ersetzt (alte Fassung gesichert): $preset"
        replaced=$((replaced + 1))
    else
        echo "  installiert:                      $preset"
        installed=$((installed + 1))
    fi
done

echo
echo "Neu installiert: $installed, ersetzt: $replaced, unverändert: $unchanged (zusammen ${#names[@]})."
if [ "$replaced" -gt 0 ]; then
    echo "Die alten Fassungen der ersetzten Dateien liegen in:"
    echo "  $backup"
fi
echo
echo "Öffne Filterlabor nach der Installation wieder."
echo "Öffne im Tab Drone das Preset-Menü in der Kopfzeile (es zeigt den Namen des aktuellen Presets)."
echo "Die installierten Presets stehen unter \"Eigene Presets\"."
echo "Du findest sie auch in der Zielauswahl auf der Seite \"Wandel\"."
echo
echo "Fenster kann geschlossen werden."
