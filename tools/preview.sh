#!/bin/bash
# Rendert die Oberflaeche ohne Bildschirm in PNG-Dateien und stellt die Maus nach.
#
#   tools/preview.sh               alle Tabs ohne Netz (lab, drone, hall, eq, midi, fx) und die nachgestellte Maus
#   tools/preview.sh lab           nur der Lab-Tab
#   tools/preview.sh drone [n]     Drone-Tab mit Preset n (Standard 21, "Klangschalen")
#   tools/preview.sh ambient [n]   Szene und Galerie mit Preset 190 bis 195, inklusive Offline-Test
#   tools/preview.sh ensemble [n]  Ensemble und drei Ansichten der Klaenge mit der lokalen Bibliothek (Standard 190)
#   tools/preview.sh hall [n]      Hall-Tab mit Hall-Preset n (Standard 7, "Kathedrale")
#   tools/preview.sh eq [n]        EQ-Tab mit vier gestellten Baendern, mit n: der EQ, den das Drone-Preset n mitbringt
#   tools/preview.sh midi [datei]  Drone-Tab mit einer MIDI-Datei als eigener Fuge (ohne Datei: eine kleine Probe in C-Dur)
#   tools/preview.sh fx            Lab-Tab der Effekt-Fassung "Filterlabor FX" (ein Saegezahn von 110 Hz als Eingang)
#   tools/preview.sh klaenge       Tab Klaenge: drueckt "Laden" und holt wirklich Klaenge von freesound.org
#                                  (braucht Netz und den Schluessel, dauert rund eine Minute, Wegwerf-Ordner)
#   tools/preview.sh tab <n>       nur den Tab n zeigen (0 Lab bis 4 EQ), ohne etwas zu bedienen, zum Beispiel 3 fuer
#                                  den Tab Klaenge ohne Netz (liest dann den echten Ordner der Fundklaenge)
#   tools/preview.sh maus          Mausereignisse fuer Instrument und FX, Ergebnis als OK oder FEHLER
#
# Die Bilder liegen danach in build/preview (anderer Ort: Umgebungsvariable FL_OUT).
# Andere Fenstergroesse: FL_SIZE=<Breite in Pixeln> davor, zum Beispiel  FL_SIZE=825 tools/preview.sh drone
# Voraussetzung: bash build.sh ist einmal gelaufen (laedt JUCE und legt build/ an).
set -euo pipefail
cd "$(dirname "$0")/.."

if [ ! -f build/CMakeCache.txt ]; then
    echo "build/ fehlt. Bitte zuerst ausfuehren:  bash build.sh"
    exit 1
fi

OUT="${FL_OUT:-$PWD/build/preview}"
mkdir -p "$OUT"

# neu konfigurieren, falls das Ziel in einem aelteren build/ noch fehlt
if ! cmake --build build --target ui_preview > "$OUT/build.log" 2>&1; then
    cmake -S . -B build >> "$OUT/build.log" 2>&1
    if ! cmake --build build --target ui_preview >> "$OUT/build.log" 2>&1; then
        grep -n "error" -A6 "$OUT/build.log" | cut -c1-260 | head -40
        echo "Die Vorschau baut nicht, siehe $OUT/build.log"
        exit 1
    fi
fi
P="$PWD/build/ui_preview_artefacts/Release/ui_preview"

what="${1:-alle}"
status=0

run_lab()     { "$P" "$OUT/lab.png" 1240; }
run_drone()   { "$P" "$OUT/drone.png" 700 1 0 "${1:-21}"; }
run_ambient()
{
    local preset="${1:-191}"
    FL_UNCHANGED=1 FL_AMBIENT=scene "$P" "$OUT/ambient.png" 700 1 0 "$preset" || status=1
    FL_UNCHANGED=1 FL_AMBIENT=gallery "$P" "$OUT/ambient-galerie.png" 700 1 0 "$preset" || status=1
    FL_UNCHANGED=1 FL_AMBIENT=test FL_AMBIENT_TEST="$PWD/Assets/Ambient/eisstation.png" "$P" "$OUT/ambient-test.png" 700 1 0 190 || status=1
}
run_ensemble()
{
    local preset="${1:-190}" page
    FL_UNCHANGED=1 "$P" "$OUT/ensemble.png" 700 1 0 "$preset"
    for page in 0 1 2; do
        FL_UNCHANGED=1 FL_SOUNDS="$page" "$P" "$OUT/klaenge-$page.png" 700 1 0 "$preset"
    done
}
run_hall()    { FL_HALL="${1:-7}" "$P" "$OUT/hall.png" 700 1 0 21; }
run_eq()      { if [ -n "${1:-}" ]; then FL_TAB=4 "$P" "$OUT/eq_preset$1.png" 700 1 0 "$1"; else FL_EQ=1 "$P" "$OUT/eq.png" 1240; fi; }
run_midi()    { FL_MIDI="${1:-$OUT/probe.mid}" "$P" "$OUT/midi.png" 700 1; }
run_klaenge() { mkdir -p "$OUT/fundklaenge"; FL_FOUND="$OUT/fundklaenge" "$P" "$OUT/klaenge.png" 700 1 0 21; }
run_tab()     { FL_TAB="${1:-0}" "$P" "$OUT/tab${1:-0}.png" 1240; }
run_fx()      { FL_FX=1 "$P" "$OUT/fx.png" 1240; }
run_maus()
{
    local name="$1"
    if ! FL_MOUSE=1 "$P" "$OUT/$name.png" 1240 | tee "$OUT/$name.log" || ! grep -q "Maus nachgestellt: 0 Fehler" "$OUT/$name.log"; then
        status=1
    fi
}

run_both()
{
    (unset FL_FX; run_maus maus; exit "$status") || status=1
    FL_FX=1 run_maus fx-maus
}

case "$what" in
    lab)      run_lab ;;
    drone)    run_drone "${2:-}" ;;
    ambient)  run_ambient "${2:-}" ;;
    ensemble) run_ensemble "${2:-}" ;;
    hall)     run_hall "${2:-}" ;;
    eq)       run_eq "${2:-}" ;;
    midi)     run_midi "${2:-}" ;;
    klaenge)  run_klaenge ;;
    tab)      run_tab "${2:-0}" ;;
    fx)       run_fx ;;
    maus)     run_both ;;
    alle)     run_lab; run_drone; run_hall; run_eq; run_midi; run_fx; run_both ;;
    *)        sed -n 2,18p "$0"; exit 2 ;;
esac

echo
echo "Bilder in $OUT:"
ls -1 "$OUT"/*.png 2>/dev/null || true
exit $status
