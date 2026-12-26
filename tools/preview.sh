#!/bin/bash
# Render PNGs and simulate mouse input without a display.
#
#   tools/preview.sh renders all offline tabs and runs mouse tests. Use lab, drone [n], ambient [n] or ensemble [n] for
#   a specific view. Default drone preset is 21. Ambient presets start at 190.
#   hall [n] selects a reverb preset (default 7). eq [n] loads the EQ for drone preset n. midi [file] uses a MIDI file
#   or a C major example. fx supplies a 110 Hz sawtooth input.
#   tools/preview.sh klaenge downloads sounds from freesound.org.
#   Requires network access and an API key. Uses a temporary folder.
#   tools/preview.sh tab <n> displays tab 0 through 4 without interaction.
#   Tab 3 reads the local sample folder without network access.
#   tools/preview.sh maus runs the instrument and FX mouse tests.
#   tools/preview.sh wandel shows the Drone page Wandel with a running journey, flaeche the Sounds page Flaeche with a
#   surface made from 20 s of noise.
#
# The images are then in build/preview (other location: environment variable FL_OUT).
# Run bash build.sh once to fetch JUCE and configure build/. Example size override:
# FL_SIZE=825 tools/preview.sh drone
# FL_DARK=1 in front renders the dark theme, FL_GERMAN=1 the German texts.
set -euo pipefail
cd "$(dirname "$0")/.."

if [ ! -f build/CMakeCache.txt ]; then
    echo "build/ fehlt. Bitte zuerst ausfuehren:  bash build.sh"
    exit 1
fi

OUT="${FL_OUT:-$PWD/build/preview}"
mkdir -p "$OUT"

# Reconfigure if the target is still missing in an older build/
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
    FL_UNCHANGED=1 FL_AMBIENT=scene FL_WEATHER=storm:1 "$P" "$OUT/ambient-sturm.png" 700 1 0 199 || status=1
    FL_UNCHANGED=1 FL_AMBIENT=scene FL_WEATHER=frost:0.8 "$P" "$OUT/ambient-frost.png" 700 1 0 199 || status=1
    # the particle picture in its three forms for a fixed sound (form:loudness), needs a graphics card with Metal
    FL_UNCHANGED=1 FL_AMBIENT=scene FL_PARTICLES=ember:0.7 "$P" "$OUT/ambient-glut.png" 700 1 0 199 || status=1
    FL_UNCHANGED=1 FL_AMBIENT=scene FL_PARTICLES=veil:0.6 "$P" "$OUT/ambient-schleier.png" 700 1 0 199 || status=1
    FL_UNCHANGED=1 FL_AMBIENT=scene FL_PARTICLES=veil:0.6:aurora "$P" "$OUT/ambient-schleier-polarlicht.png" 700 1 0 199 || status=1
    FL_UNCHANGED=1 FL_AMBIENT=scene FL_PARTICLES=ember:0.7:silver "$P" "$OUT/ambient-glut-silber.png" 700 1 0 199 || status=1
    FL_UNCHANGED=1 FL_AMBIENT=scene FL_PARTICLES=ferro:0.7 "$P" "$OUT/ambient-ferro.png" 700 1 0 199 || status=1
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
run_wandel()  { FL_UNCHANGED=1 FL_DRONE_PAGE=3 FL_EVOLVE=1 "$P" "$OUT/wandel.png" 700 1 0 21; }
run_flaeche() { FL_UNCHANGED=1 FL_SURFACE=1 "$P" "$OUT/flaeche.png" 700 1 0 21; }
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
    wandel)   run_wandel ;;
    flaeche)  run_flaeche ;;
    maus)     run_both ;;
    alle)     run_lab; run_drone; run_hall; run_eq; run_midi; run_fx; run_both ;;
    *)        sed -n 2,20p "$0"; exit 2 ;;
esac

echo
echo "Bilder in $OUT:"
ls -1 "$OUT"/*.png 2>/dev/null || true
exit $status
