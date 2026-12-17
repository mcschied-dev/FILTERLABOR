# Filterlabor

Filterlabor is a synthesizer, a stereo effect and a playground for slowly changing ambient music. Play a note and listen to a nonlinear ladder filter, or let five voices drift around a shared harmony for an hour. Three tracks of field recordings can bring in rain, radio static or the sound of a room.

**Drones support optional binaural beats.** On stereo headphones, open **Drone → MIDI & FX**. Set **Binaural** to the frequency difference between the left and right sine tones (0.5–40 Hz). Use **Binaural level** (Binaural-Pegel) to blend them into the drone. Values below 0.5 Hz switch the pair off.

**[Download Alpha 4 for Apple Silicon (DMG)](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v0.1.0-alpha.4/Filterlabor-v0.1.0-alpha.4-macOS-arm64.dmg) · [All downloads](https://github.com/mcschied-dev/FILTERLABOR/releases/tag/v0.1.0-alpha.4)** · [Report an issue](https://github.com/mcschied-dev/FILTERLABOR/issues)

**[Listen to Ambient Out Vol. 2 (MP3, 4:03)](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v0.1.0-alpha.4/Filterlabor-Ambient-Out-Vol-2.mp3)** — All 20 new presets in order, from Regenposten to Morgennebel am See. The DMG and ZIP include the preview and track list. The presets are built in.

![Five voices and their changing levels in the Ensemble view](docs/bilder/ensemble-en.png)

**English / Deutsch** — The standalone instrument and both VST3s share a language switch. In Alpha 4, preset and scene names keep their original spelling.

## On main · Ambient Drones and Smooth

These changes are available when you [build from source](#build-from-source). The **Alpha 4** installer, ZIP and audio preview above still use the earlier sounds and interface.

**[Listen to all 26 Ambient Drones (MP3, 5:12)](https://raw.githubusercontent.com/mcschied-dev/FILTERLABOR/main/docs/audio/ambient-drones.mp3)** · [Track list with timestamps](docs/audio/ambient-drones.txt)

Each preset plays for 12 seconds. The clips use the instrument and its preset effects, with field recordings and Smooth off. They have short fades and matched RMS levels. **Blue Hour** starts at 3:36.

![Blue Hour in Ambient mode](docs/bilder/blue-hour-en.png)

New instrument and standalone sessions open in Ambient mode with playback stopped. Open the sound menu and choose **Ambient Drones → Blue Hour**, then press **Start**. The 26 scene presets are first in the menu. **Sound Generators** contains the other 189 factory sounds in their original groups. **Studio** returns to the controls. FX opens in Studio. The project remembers your view.

English is the default. Factory sounds and built-in scenes now follow the interface language. For example, **Blaue Stunde** appears as **Blue Hour**. Saved preset identifiers, personal names and imported images stay unchanged.

The 26 Ambient Drones have gentler filter settings. **Sparkle** now adds a soft band of filtered noise and starts at zero in these presets. If an older session still rings, save your edits first, then reload the factory preset to hear the revised settings.

### Smooth

![Smooth in Filterlabor FX](docs/bilder/smooth-en.png)

Open **Studio → Smooth** and raise **Soften** from 0% to enable processing. Start in **Soft** at 40% for gentle control. Smooth works even when EQ is off.

**Reading the two graphs**

- The mint trace shows the live output. The orange line sets **sensitivity**. Drag one of the five points up to lower the detection threshold around that frequency, or down to protect the region. Double-click to reset a point. Moving it up by 6 dB does not apply a 6 dB cut.
- The blue graph shows **actual reduction**. A flat line means no cut. **Max. Cut** caps each of up to four stereo-linked cuts. It sets no minimum.

**If the reduction looks small**, try 100% Soften, 6 dB Threshold and 20% Smoothness. Listen for several seconds, then compare On and Off. **Soft** looks for a peak above nearby frequencies. **Hard** also checks input level and may leave quiet peaks alone. **Detail** narrows the filters. **Smoothness** sets how long the detector remembers peaks. **Attack** and **Release** control how quickly the cuts engage and recover.

Smooth looks for peaks between 180 Hz and about 9.5 kHz. A strong bass note or a broad chord may trigger very little. In one 12-second **Blue Hour** render with field recordings disabled, the flat curve produced no cut at full Soften and 6 dB Threshold. In Hard mode, raising the 230 Hz point by 6 dB gave a maximum cut of about 0.36 dB near 278 Hz. For a constant cut, use a bell in **EQ**.

### Empty All Downloads

In **Studio → Sounds**, choose **Empty All Downloads** next to **Show folder**. Check the count before confirming. This moves verified Freesound downloads from **all** categories to the macOS Trash, including favourites and pinned downloads. Personal imports stay in place. Other projects may depend on the files. Back up any recordings and credits you need first.

## Your first soundscape in Alpha 4

1. Open **Filterlabor.app** and start with the output low. Alpha 4 starts in English by default. Click **EN** at the top right to switch to German, or **DE** to switch back. The choice is saved locally, independently of presets and DAW sessions.
2. In **Drone → Preset → Ambient Out**, select **Treibende Küste**. Press **▶ Drone** to start. No MIDI keyboard or account is required.
3. Listen as the upper voices change over a steady foundation. In **Ensemble**, raise **Density** (Dichte) for more overlap or increase **Transition** (Wechsel) for slower changes. **Hold** (Halten) holds the harmony while pitch and tone keep moving.
4. Open **Ambient** for the matching landscape. Double-click the picture for full screen, press **Esc** to leave full screen and choose **Studio** to return to the controls.

![Treibende Küste in Ambient mode](docs/bilder/ambient-en.png)

## Ambient gallery

**Ambient Out Vol. 2** — The bank now contains 215 factory presets. All 26 Ambient Out presets recall their own gallery scene when Hold image is off. Try the muted pulse of **Nachtzug**, the beating tones of **Signalraum** or the slow choir of **Morgennebel am See**. All 20 additions work without samples.

Alpha 4 includes **26 offline scenes**. Open **Ambient → Gallery** (Ambient → Galerie) and go to page two for the first of 20 new landscapes and interiors. Selecting an image leaves the music playing.

![The second gallery page with Regenposten, Salzmeer, Nachtzug, Basalt, Algenlabor and Sternwarte](docs/bilder/ambient-galerie-en.png)

- **Motion** (Bewegung) toggles motion in the single-image view. Look for rain on the windows in *Regenposten*, flickering monitors in *Signalraum* and slowly pulsing beacons in *Antennenfeld*. The camera stays still and the project remembers the switch.
- **Hold image** (Bild halten) keeps the same scene when changing presets.
- **Slideshow** (Diashow) changes scenes every minute with eight-second crossfades.
- Drop a JPEG or PNG onto the view to add a personal image. Imported pictures stay still.

The built-in scenes use original AI-generated stills. Filterlabor draws lighting and weather effects locally while you listen. No image service or account is required.

## Install on macOS

**[Download the Alpha 4 installer for Apple Silicon](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v0.1.0-alpha.4/Filterlabor-v0.1.0-alpha.4-macOS-arm64.dmg)** · [SHA-256](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v0.1.0-alpha.4/Filterlabor-v0.1.0-alpha.4-macOS-arm64.dmg.sha256) · [Manual ZIP](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v0.1.0-alpha.4/Filterlabor-v0.1.0-alpha.4-macOS-arm64.zip)

The DMG and ZIP contain the same Alpha 4 builds. If you already installed Alpha 4 from the ZIP, you can skip this installer.

1. Quit Filterlabor and your DAW. Open the DMG and double-click **Filterlabor Installer**.
2. Select the standalone app, the VST3 instrument, the VST3 effect or any combination. Leave the optional quarantine checkbox unchecked for normal macOS checks.
3. Click **Install**. The installer saves previous copies from the target folders in `~/Library/Application Support/Filterlabor/Backups/`.
4. Quit the installer and eject the disk image. Launch the standalone app from `~/Applications/` or reopen your DAW and rescan VST3 plug-ins.

The installer runs offline in your user account. Its interface is available in English and German. The installer and the included builds are ad hoc signed and have not been notarized by Apple. If macOS blocks launch, check the source and checksum before following [Apple’s guidance](https://support.apple.com/en-us/102445). The optional checkbox removes download quarantine only from the selected new copies, skipping the usual first-open quarantine check for those copies.

### Installation folders

For manual installation, extract the ZIP and copy the bundles to the same locations.

| Bundle | Where it goes | What it does |
| --- | --- | --- |
| Filterlabor.app | ~/Applications/ | Standalone instrument |
| Filterlabor.vst3 | ~/Library/Audio/Plug-Ins/VST3/ | Instrument on a MIDI track |
| Filterlabor FX.vst3 | ~/Library/Audio/Plug-Ins/VST3/ | Stereo effect on an audio track |

Use **Go → Go to Folder** in Finder to open the plug-in directory. Create it if needed, then rescan VST3 plug-ins in your host.

This alpha targets macOS 11 or later on Apple Silicon (arm64). Use a native Apple Silicon host. Compatibility across DAWs and older macOS versions has not been verified. Back up important sessions before testing.

## Explore the instrument

- **Lab** — Play the oscillators through a four-times oversampled voice with a nonlinear transistor ladder. Try changing the filter slope from 6 to 24 dB/octave, then listen to how drive and saturation interact with resonance.
- **Drone** — Start with one of 215 factory presets across 16 groups. Choose a generator for each layer, from a swarm to a choir or singing bowl. Try a built-in fugue theme or import a MIDI file to guide the voices.
- **Sounds** (Klänge) — Blend three recordings with the synth. Each track has level, low cut, high cut, reverb send and random variation.
- **Reverb** (Hall) — Shape the space with reverb, shimmer and freeze.
- **EQ** — Watch the live spectrum as you adjust four bands.

![Lab filter controls](docs/bilder/lab-studio-en.png)

## Add field recordings

Drag up to three audio files from Finder onto the tracks in **Sounds** (Klänge). The first file goes to the target track. Use the track menu to pin, replace or clear a recording. Clearing a track leaves the library copy available. Back up your library when moving a session to another machine.

![Field recording mixer](docs/bilder/klang-mixer-en.png)

The download contains no field recordings. To use the optional online browser, put your own [Freesound API key](https://freesound.org/apiv2/apply/) in the following plain-text file and keep it private.

```text
~/Library/Application Support/Filterlabor/freesound.key
```

In **Sounds → Browser** (Klänge → Browser), choose a category, search with **Search** (Suchen), preview with **Preview** (Vorhören) and save with **Download** (Laden). The browser saves high-quality OGG previews. The default search uses CC0. Check the recording license and Freesound API terms for your use.

Recordings live in `~/Library/Application Support/Filterlabor/Fundklaenge/` by default. Download credits are recorded in `Quellen.txt`. The library includes the following controls.

- **Manual downloads and imports** have no file-count limit. A Freesound search returns up to 40 matches at a time. Filterlabor recognizes saved Freesound IDs across folders and reuses the existing recording.
- **Sources → Download random sounds** adds up to three new recordings per selected folder per click. The menu next to it sets a per-project target of 50, 100 (default), 250, 500 or **Unlimited**. The target counts all audio files in each folder. Lowering it leaves existing recordings intact.
- **Browser → Local → Track → Add to favourites** adds a star. Choose **Favourites** to see starred recordings in the current folder. With **With drone** enabled, starred CC0 recordings take priority for random playback in that folder. The two counts show eligible recordings and total files.

![Library targets and per-folder counts](docs/bilder/quellen-en.png)

![Sample browser with local, Freesound and favorites tabs](docs/bilder/klang-browser-en.png)

## Build from source

Use Git, CMake 3.22 or newer, Ninja and a C++20 toolchain with the macOS SDK. The first configure downloads JUCE 9.0.7. Run these commands from the repository root to build without installing into your plug-in folder.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DFILTERLABOR_COPY_PLUGIN=OFF
cmake --build build --parallel 4 --target Filterlabor_Standalone Filterlabor_VST3 FilterlaborFX_VST3
cmake --build build --parallel 4 --target tests
ctest --test-dir build --output-on-failure
```

The app and instrument appear in `build/Filterlabor_artefacts/Release/`. The effect appears in `build/FilterlaborFX_artefacts/Release/`. The tests cover DSP, presets, MIDI, sample handling and processor behavior. They do not replace listening tests or host validation.

## Licenses and credits

The repository includes the [Apache License 2.0](LICENSE) for Filterlabor's own code. [JUCE](https://github.com/juce-framework/JUCE/blob/9.0.7/LICENSE.md) and its [dependencies](https://github.com/juce-framework/JUCE/blob/9.0.7/JUCE.spdx.json) have separate terms. The release includes third-party notices. The [reference models](tests/reference/README.md) are used only for tests. The built-in fugue themes are adapted from works by Johann Sebastian Bach.
