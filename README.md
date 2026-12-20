# Filterlabor

Filterlabor is a synthesizer, a stereo effect and a playground for slowly changing ambient music. Play a note and listen to a nonlinear ladder filter, or let five voices drift around a shared harmony for an hour. Three tracks of field recordings can bring in rain, radio static or the sound of a room.

**Drones support optional binaural beats.** On stereo headphones, open **Drone → MIDI & FX**. Set **Binaural** to the frequency difference between the left and right sine tones (0.5–40 Hz). Use **Binaural level** (Binaural-Pegel) to blend them into the drone. Values below 0.5 Hz switch the pair off.

**[Download Filterlabor 1.0 for Apple Silicon (DMG)](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.0.0/Filterlabor-v1.0.0-macOS-arm64.dmg) · [All downloads](https://github.com/mcschied-dev/FILTERLABOR/releases/tag/v1.0.0)** · [Report an issue](https://github.com/mcschied-dev/FILTERLABOR/issues)

**[▶ Watch the Filterlabor 1.0 demo on YouTube](https://www.youtube.com/watch?v=bqVBORJ8fvk)**

[![Filterlabor 1.0 demo on YouTube](https://i.ytimg.com/vi/bqVBORJ8fvk/maxresdefault.jpg)](https://www.youtube.com/watch?v=bqVBORJ8fvk)

**English / Deutsch** — The standalone instrument and both VST3s share a language switch. Factory preset and scene names follow the selected language.

**Light / Dark**: the button with the sun or the moon next to the language switch changes the colour theme. The choice is stored locally and applies to the standalone instrument and to both VST3s.

## Ambient Drones and Smooth

**[Listen to all 26 Ambient Drones (MP3, 5:12)](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.0.0/Filterlabor-Ambient-Drones.mp3)** · [Track list with timestamps](docs/audio/ambient-drones.txt) · [26 individual clips (ZIP)](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.0.0/Filterlabor-Ambient-Drones-26-clips.zip)

These previews were made for Beta 1 and are unchanged in this release. Each preset plays for 12 seconds with its preset effects enabled. Field recordings and Smooth are off. The clips have short fades and matched RMS levels. **Blue Hour** starts at 3:36.

![Blue Hour in Ambient mode](docs/bilder/blue-hour-en.png)

New instrument and standalone sessions open in Ambient mode with playback stopped. Open the sound menu and choose **Ambient Drones → Blue Hour**. Choosing a named Drone preset starts playback. **Start** and **Stop** toggle playback. The 26 scene presets are first in the menu. **Sound Generators** contains the other 189 factory sounds in their original groups. **Studio** returns to the controls. FX opens in Studio. The project remembers your view.

English is the default. Factory sounds and built-in scenes now follow the interface language. For example, **Blaue Stunde** appears as **Blue Hour**. Saved preset identifiers, personal names and imported images stay unchanged.

The 26 Ambient Drones have gentler filter settings. **Sparkle** now adds a soft band of filtered noise and starts at zero in these presets. If an older session still rings, save your edits first, then reload the factory preset to hear the revised settings.

### Smooth

![Smooth controls and reduction graph](docs/bilder/manual/smooth.png)

Open **Studio → Smooth** and raise **Soften** from 0% to enable processing. Start in **Soft** at 40% for gentle control. Smooth works even when EQ is off.

**Reading the two graphs**

- The mint trace shows the live output. The orange line sets **sensitivity**. Drag one of the five points up to lower the detection threshold around that frequency, or down to protect the region. Double-click to reset a point. Moving it up by 6 dB does not apply a 6 dB cut.
- The blue graph shows **actual reduction**. A flat line means no cut. **Max. Cut** caps each of up to four stereo-linked cuts. It sets no minimum.

**If the reduction looks small**, try 100% Soften, 6 dB Threshold and 20% Smoothness. Listen for several seconds, then compare On and Off. **Soft** looks for a peak above nearby frequencies. **Hard** also checks input level and may leave quiet peaks alone. **Detail** narrows the filters. **Smoothness** sets how long the detector remembers peaks. **Attack** and **Release** control how quickly the cuts engage and recover.

Smooth looks for peaks between 180 Hz and about 9.5 kHz. A strong bass note or a broad chord may trigger very little. In one 12-second **Blue Hour** render with field recordings disabled, the flat curve produced no cut at full Soften and 6 dB Threshold. In Hard mode, raising the 230 Hz point by 6 dB gave a maximum cut of about 0.36 dB near 278 Hz. For a constant cut, use a bell in **EQ**.

### Empty All Downloads

In **Studio → Sounds**, choose **Empty All Downloads** next to **Show folder**. Check the count before confirming. This moves verified Freesound downloads from **all** categories to the macOS Trash, including favourites and pinned downloads. Personal imports stay in place. Other projects may depend on the files. Back up any recordings and credits you need first.

## Your first soundscape

1. Open **Filterlabor.app** and start with the output low. Choose **Ambient Drones → Drifting Coast** from the sound menu. Playback starts with the preset. No MIDI keyboard or account is required.
2. Double-click the landscape for full screen. Press **Esc** to leave full screen and choose **Studio** to return to the controls. Click **EN** to switch to German or **DE** to switch back.
3. In **Drone → Ensemble**, raise **Density** for more overlap or increase **Transition** for slower changes. **Hold** keeps the harmony steady while pitch and tone keep moving.

![Drifting Coast in Ambient mode](docs/bilder/ambient-en.png)

## Ambient gallery

Each of the 26 Ambient Drones recalls a matching offline scene when **Hold image** is off. Try the muted pulse of **Night Train**, the beating tones of **Signal Room** or the slow choir of **Morning Mist on the Lake**. All work without samples. Open **Ambient → Gallery** to change the scene while the music plays.

![The second gallery page with Rain Outpost, Salt Sea, Night Train, Basalt, Algae Lab and Observatory](docs/bilder/ambient-galerie-en.png)

- **Motion** (Bewegung) toggles motion in the single-image view. Look for rain on the windows in *Rain Outpost*, flickering monitors in *Signal Room* and slowly pulsing beacons in *Antenna Array*. The camera stays still and the project remembers the switch.
- **Hold image** (Bild halten) keeps the same scene when changing presets.
- **Slideshow** (Diashow) changes scenes every minute with eight-second crossfades.
- Drop a JPEG or PNG onto the view to add a personal image. Imported pictures stay still.

The built-in scenes use original AI-generated stills. Filterlabor draws lighting and weather effects locally while you listen. No image service or account is required.

## Install on macOS

**[Download the 1.0 installer for Apple Silicon](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.0.0/Filterlabor-v1.0.0-macOS-arm64.dmg)** · [SHA-256](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.0.0/Filterlabor-v1.0.0-macOS-arm64.dmg.sha256) · [Manual installation (ZIP)](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.0.0/Filterlabor-v1.0.0-macOS-arm64.zip) · [SHA-256](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.0.0/Filterlabor-v1.0.0-macOS-arm64.zip.sha256)

The DMG and ZIP contain the same 1.0 builds, MP3 preview and track list. Choose either installation method.

1. Quit Filterlabor and your DAW. Open the DMG and double-click **Filterlabor Installer**.
2. Select the standalone app, the VST3 instrument, the VST3 effect or any combination. Leave the optional quarantine checkbox unchecked for normal macOS checks.
3. Click **Install**. The installer saves previous copies from the target folders in `~/Library/Application Support/Filterlabor/Backups/`.
4. Quit the installer and eject the disk image. Launch the standalone app from `~/Applications/` or reopen your DAW and rescan VST3 plug-ins.

The installer runs offline in your user account. Its interface is available in English and German. The installer and the included builds are ad hoc signed and have not been notarized by Apple. If macOS blocks launch, check the source and checksum before following [Apple’s guidance](https://support.apple.com/en-us/102445). The optional checkbox removes download quarantine only from the selected new copies, skipping the usual first-open quarantine check for those copies.

### Installation folders

For manual installation, quit Filterlabor and your DAW, extract the ZIP and back up any existing bundles before replacing them. Copy the components you want to the locations below. The manual installation does not create automatic backups.

| Bundle | Where it goes | What it does |
| --- | --- | --- |
| Filterlabor.app | ~/Applications/ | Standalone instrument |
| Filterlabor.vst3 | ~/Library/Audio/Plug-Ins/VST3/ | Instrument on a MIDI track |
| Filterlabor FX.vst3 | ~/Library/Audio/Plug-Ins/VST3/ | Stereo effect on an audio track |

Use **Go → Go to Folder** in Finder to open the plug-in directory. Create it if needed, then rescan VST3 plug-ins in your host.

This release targets macOS 11 or later on Apple Silicon (arm64). Use a native Apple Silicon host. Compatibility across DAWs and older macOS versions has not been verified. Back up important sessions before testing.

### Upgrading from Beta 1

- Back up important projects before updating. Filterlabor 1.0 retains the existing VST3 plug-in IDs and is designed to load Beta 1 settings. Project recall has not been verified across DAWs.
- The graphical installer moves previous copies of the selected components from their installation folders to `~/Library/Application Support/Filterlabor/Backups/`. For manual installation, back up existing copies yourself. Keep separate backups of your projects, user presets and recording library.
- Rescan VST3 plug-ins after installation. Version 1.0 adds six parameters at the end of the parameter list. Drone follows and Surface default to Off when loading older settings.
- The Bach piece selector now has 15 choices instead of 9. Saved Filterlabor settings retain the previous selections, including Custom MIDI file. Existing host automation for this selector may select different pieces because the normalised range has changed. Check and, if necessary, edit the automation before saving an updated project.
- Recordings with a sample rate different from the host's may sound slightly different, particularly in the highs.
- Evolution sends parameter changes to the host. Check your DAW's automation write mode before starting a journey. Reopening a saved project restores the current settings with the journey stopped.
- Surface plays independently of the drone and Samples. The project stores the source file path. Keep the recording in its original location.

## Explore the instrument

![Five voices in Ensemble mode](docs/bilder/manual/drone-ensemble.png)

- **Lab** — Play the oscillators through a four-times oversampled voice with a nonlinear transistor ladder. Try changing the filter slope from 6 to 24 dB/octave, then listen to how drive and saturation interact with resonance.
- **Drone** — Start with one of 215 factory presets across 16 groups. Choose a generator for each layer, from a swarm to a choir or singing bowl. Try one of 13 built-in Bach themes and pieces, or import a MIDI file to guide the voices.
- **Sounds** (Klänge) — Blend three recordings with the synth. Each track has level, low cut, high cut, reverb send and random variation.
- **Reverb** (Hall) — Shape the space with reverb, shimmer and freeze.
- **EQ** — Watch the live spectrum as you adjust four bands.
- **Smooth** — Reduce narrow peaks dynamically and watch the actual cuts in the blue graph.

![Lab filter controls](docs/bilder/manual/lab.png)

## Add field recordings

Drag up to three audio files from Finder onto the tracks in **Sounds** (Klänge). The first file goes to the target track. Use the track menu to pin, replace or clear a recording. Clearing a track leaves the library copy available. Back up your library when moving a session to another machine.

![Field recording mixer](docs/bilder/manual/sounds-mixer.png)

The download contains no field recordings. To use the optional online browser, put your own [Freesound API key](https://freesound.org/apiv2/apply/) in the following plain-text file and keep it private.

```text
~/Library/Application Support/Filterlabor/freesound.key
```

In **Sounds → Browser** (Klänge → Browser), choose a category, search with **Search** (Suchen), preview with **Preview** (Vorhören) and save with **Download** (Laden). The browser saves high-quality OGG previews. The default search uses CC0. Check the recording license and Freesound API terms for your use.

Recordings live in `~/Library/Application Support/Filterlabor/Fundklaenge/` by default. Download credits are recorded in `Quellen.txt`. The library includes the following controls.

- **Manual downloads and imports** have no file-count limit. A Freesound search returns up to 40 matches at a time. Filterlabor recognizes saved Freesound IDs across folders and reuses the existing recording.
- **Sources → Download random sounds** adds up to three new recordings per selected folder per click. The menu next to it sets a per-project target of 50, 100 (default), 250, 500 or **Unlimited**. The target counts all audio files in each folder. Lowering it leaves existing recordings intact.
- **Browser → Local → Track → Add to favourites** adds a star. Choose **Favourites** to see starred recordings in the current folder. With **With drone** enabled, starred CC0 recordings take priority for random playback in that folder. The two counts show eligible recordings and total files.
- **Samples → Drone follows** lets the drone answer the recordings: when something happens in them (a thunderclap, a crack louder than the rest, a recording setting in), the upper drone layers rise by about 5 dB at full response and the filter opens by up to 1.5 octaves, then both recede over a few seconds. Fully left is **Off** and leaves the drone untouched. The drone has to be running.

![Recording sources and library targets](docs/bilder/manual/sounds-sources.png)

![Local recording browser](docs/bilder/manual/sounds-browser.png)

## Let the sound change

Let a sound travel to another preset, create a variation of it, turn a recording into a surface of sound, or watch the landscape answer the recordings.

- **Drone → Evolve → Evolution.** With the drone running, choose a target preset and a duration of 5, 10, 20, 40 or 60 minutes, then press **Start**. The groups have overlapping time windows, which open in this order: room, layers, motion, harmony and filter. Where the target differs, **Root note**, **Tuning** and the generator of each layer switch once during the journey. Once the journey detects that you have adjusted a control, it leaves that control alone. **Stop** ends the journey and the drone plays on with the current settings. A journey advances while the host processes audio, including during bypass. Evolution sends parameter changes to the host. Check automation playback and write mode before an important pass. If the target preset includes them, a journey can also change the **Samples** mixer settings and the selected categories. Pinned recordings stay assigned. Switching from **With drone** to **Free** turns sample playback off. The surface keeps its own settings and follows the drone's tuning and filter settings. The project saves the current settings, the target and the duration. Reopening it leaves the journey stopped.
- **Drone → Evolve → Mutation.** Choose **Gentle**, **Medium** or **Strong**. Under **Keep**, select the groups you want to protect from random changes: **Key**, **Layers**, **Motion**, **Filter**, **Room** and **Colour**. Then press **Mutate** to create a variation of the current sound. For a changed sound, Filterlabor usually spends a few seconds in the background trying to match the drone levels before the EQ. This can move the layer levels together even when **Layers** is kept. **Undo** takes back up to 16 mutations. Loading or resetting a drone preset, loading a project or starting a journey clears that history.
- **Sounds → Surface.** Turns a recording into a seamless loop of about 40 seconds using its spectrum and the drone's tuning. In **Sounds → Browser → Local**, open **Track** beside a recording and choose **As surface**. Then select **On** on the **Surface** page to hear it. At 0 %, **Tonal** keeps the spectral shape of the stretched recording. At 100 %, the sound gathers around the chord tones and their harmonics. **Stretch** slows the movement of the recording, and **Width** sets the width of those frequency bands. The surface shares the drone's filter settings. Its chord follows **Root note**, **Octave**, **Tuning** and **Upper register**. When a piece supplies the chords, the surface uses root, fifth and octave. After a chord change the old loop keeps playing while the new one renders, then the two crossfade over three seconds. The surface uses at most the first three minutes of the recording and keeps the decoded audio in memory while it is on. The project stores the path of the file, so keep the recording where it is.
- **Ambient view → weather.** With **Motion** enabled, the built-in Ambient scenes react to the same events in the recordings as **Drone follows**, even when that control is off. The track furthest through its fade-in determines the weather. Thunder brings a storm, ice brings frost, and other categories add flickering lights, underwater light, drifting dust or a brighter glow. When the recordings fall silent, the extra weather fades and the usual animation continues.

![The Evolve page with Evolution and Mutation](docs/bilder/manual/drone-evolve.png)

![The Surface page](docs/bilder/manual/sounds-surface.png)

When Filterlabor loads a recording for playback in **Samples**, it now converts the excerpt to the host's sample rate once, using a windowed sinc resampler if the rates differ. Before, it was interpolated during playback. In older projects such recordings may sound slightly different, particularly in the highs.

## Manual, preset pack and video

- **[Manual](docs/manual.md).** A guide to the Studio tabs and Ambient view, with parameter ranges and defaults, presets, evolving sounds, the recording library, Filterlabor FX, files on disk and known limitations.
- **Preset pack.** The folder `presets/wandel-pack/` holds 16 user Drone presets, also available as [Filterlabor-Wandel-Pack.zip](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.0.0/Filterlabor-Wandel-Pack.zip). Together they cover all parameter groups of a Drone preset, and four pairs are meant as start and target of a journey. The four presets with linked recordings store category and mixer settings. They contain no track assignments and no recordings. Quit Filterlabor and any hosts running the plugin, then double-click `Installieren.command` to copy them to your user presets. Run only one installer at a time and do not edit preset files during installation. A different preset file of the same name is moved to a new backup folder first, and nothing is deleted. Keep a separate backup of important user presets. The presets were built from their settings and levelled by measurement. A listening review is still pending. See [LIESMICH.md](presets/wandel-pack/LIESMICH.md) (German, with an English summary) and the [manual](docs/manual.md#the-wandel-preset-pack).
- **Demo video.** The [demo video on YouTube](https://www.youtube.com/watch?v=bqVBORJ8fvk) shows Filterlabor 1.0 in use.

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
