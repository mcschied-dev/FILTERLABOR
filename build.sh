#!/bin/bash
# Baut Filterlabor (VST3 und Standalone) und kopiert das VST3 nach ~/Library/Audio/Plug-Ins/VST3
set -euo pipefail
cd "$(dirname "$0")"

if ! xcode-select -p >/dev/null 2>&1; then
    echo "Die Xcode Command Line Tools fehlen. Bitte zuerst ausfuehren:  xcode-select --install"
    exit 1
fi
if ! command -v cmake >/dev/null 2>&1; then
    echo "CMake fehlt. Bitte zuerst ausfuehren:  brew install cmake"
    exit 1
fi

if command -v ninja >/dev/null 2>&1; then
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
else
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
fi

cmake --build build --config Release --parallel

echo
echo "Fertig."
echo "VST3:       ~/Library/Audio/Plug-Ins/VST3/Filterlabor.vst3"
echo "Effekt:     ~/Library/Audio/Plug-Ins/VST3/Filterlabor FX.vst3"
echo "Standalone: build/Filterlabor_artefacts/Release/Standalone/Filterlabor.app"
echo "In Ableton: Einstellungen, Plug-Ins, VST3 aktivieren und neu scannen."
