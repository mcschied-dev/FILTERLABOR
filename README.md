# Filterlabor 1.2.0 · Particles

A five-layer drone synthesizer, a playable instrument and a stereo effect for Apple Silicon Macs. Pick a sound and let it evolve, or capture a few seconds of the mix and play them back as a cloud of grains. The standalone app and both VST3s share the same controls. English is the default. Click **EN** or **DE** to switch languages.

**[Download the installer](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.2.0/Filterlabor-v1.2.0-macOS-arm64.dmg)** · [Manual install ZIP](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.2.0/Filterlabor-v1.2.0-macOS-arm64.zip) · [Release notes and checksums](https://github.com/mcschied-dev/FILTERLABOR/releases/tag/v1.2.0) · [Manual](docs/manual.md)

## Listen first

**[Play six excerpts (1:36)](https://raw.githubusercontent.com/mcschied-dev/FILTERLABOR/v1.2.0/docs/audio/atlas-1.1.2.mp3)** · [Download the offline player](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.2.0/Atlas.html) · [All 68 presets as one MP3 (18:08)](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.2.0/Filterlabor-Atlas-68.mp3) · [Track list](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.2.0/Filterlabor-Atlas-68.txt)

The short preview moves from **Vowel Mist** through **Glass Hymn**, **Slow Twin**, **Soft Relay** and **Dark Current** to **Between Voices**. Each excerpt starts 11 seconds into a preset render. All use the same gain and short fades. The complete player opens locally in a browser. Search by name, bank or filter model. You can also find it in `Atlas/Atlas.html` on the disk image and in the ZIP.

![Vowel Mist with the Root layer open, two XY pads and the grain position over the waveform](docs/bilder/dark/atlas-en.png)

[Explore the studio gallery](docs/gallery/) · 41 screenshots of the generators, stereo controls, filters and preset manager.

## A picture that listens

![Ambient with the particle veil in the dusk colours](docs/bilder/dark/ambient-particles-en.png)

New in 1.2.0: **Ambient** opens with a veil of 320,000 glowing grains in place of the landscape. The graphics card simulates and draws them, and they follow the output of the plugin. Loud and low sound carries the veil further, the mid range swells its smaller folds, and a strong onset or a lot of treble lets part of it drift off as dust. The veil passes through five figures, a flat cloth, a twisted band, a ring, an open shell and a calyx, in about one to two minutes.

Click the colour key beside **Particles** for **Dusk**, **Tube**, **Aurora** or **Silver**. Click **Particles** to see the gallery picture again. In **Full screen** the controls fade out once the pointer has rested for five seconds, and the pointer disappears with them. Moving it brings them back. The [manual](docs/manual.md#particles) describes what the picture listens to.

## Turn a drone into new material

1. Start with the output low. Choose **Breath & Bow → Vowel Mist** in Ambient. A named preset starts playing when you select it.
2. Open **Studio → Drone** and click **Edit** beside **Root**, the second layer. Move the first XY pad horizontally to find a vowel and vertically to change grain size. Use the second pad to scatter the grains and change their density.
3. Let the sound run for ten seconds. Choose **10 s** and click **Live Freeze**. The granular layer now plays from the recent stereo output. Try **Reverse** and a slow **Scan**. Click **Built-in** to return to the original material.

Live Freeze can capture 1, 2, 5 or 10 seconds. Filterlabor FX can include the processed stereo input. The standalone instrument uses its own mix and has no microphone input. Before sharing a user preset or project, remember that Live Freeze embeds the captured audio. Files loaded into a layer are referenced by absolute path.

## Stereo before reverb

The UDO Super 6 inspired the way Filterlabor pairs voices. Open **Stereo** in a layer. If the button reads **Pair off**, click it to enable the second voice. Give the left and right voices slightly different tuning and modulation. Each side can drift before it reaches the shared drone filter. The [24-second stereo study](docs/audio/stereo-paar.mp3) starts in the centre, opens into pairs at 0:06 and uses Live Freeze at 0:15. Reverb stays off throughout.

## Inside the instrument

- **Five layers, twelve generators.** Switch a layer from Granular to Wavetable, FM, Resonator, Pulsar or Spectral Freeze to see its own controls. Classic, Swarm, Harmonics, Breath, Choir and Singing Bowl round out the set. Try different amounts of detuning and stereo motion against a steady Sub.
- **Eight filter models, 58 choices.** Open the matrix above the response graph. Try a Low Pass Gate on a soft attack or move between 4 and 12 stages of Phaser. When entering the phase chain or changing the stage count, the new chain runs silently for 300 ms before the 60 ms crossfade. Switching between Allpass and Phaser at the same stage count takes 60 ms.
- **68 offline presets.** Each of the 48 Atlas presets uses its own synthesized stereo source on layer two. The 20 Nocturnes include **Half Light → Clouds over the Lake** and **Deep Field → Deep Current**. The [48 source WAVs](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.2.0/Atlas-48-WAV.zip) and [68 XML files](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.2.0/Filterlabor-68-Presets.zip) are optional exports. Importing the XML files as user presets creates extra entries.
- **Longer sessions.** Blend three recordings in Sounds, shape the tail in Reverb or let Evolution move between presets over several minutes. Evolution sends parameter changes to the host. Check automation write mode before starting it.

![Preset manager showing Vowel Mist and the Breath and Bow bank](docs/bilder/dark/atlas-manager-en.png)

Use **↑ / ↓** beside the sound name to step through presets. Open **☰** on the Drone tab to search, edit, rename or move a personal preset to the Trash. **Save** lights up when you change a user sound. **Save as** makes a personal copy of a factory sound. See the [preset guide](docs/manual.md#9-presets).

## Updating from 1.1.2

Version 1.2.0 changes the Ambient view only. The sound engine, the 931 parameters, the 68 presets and the two VST3 IDs are the same as in 1.1.2. Back up existing plug-ins before installing and rescan VST3s afterwards.

A project that holds no choice yet, including every project saved with 1.1.2, opens Ambient with the particle view. Click **Particles** once to see the gallery picture. The project remembers the choice from then on. The particle view needs a graphics card with Metal. If the picture cannot be drawn, the view returns to the gallery picture and says why.

## Updating from 1.0.0

Back up projects, personal presets, recordings and existing plug-ins. The two VST3 IDs are unchanged. The processor now has 931 parameters, up from 154 (+777). Rescan VST3s after installing and check old projects before overwriting them.

The sound menu now offers Atlas and Nocturnes. Older projects can still recall the previous bank. Check automated choices, especially the slope slots, which select stage counts on Allpass and Phaser. Filter transitions and note tails may sound different. If you used the 1.1.0 development build, check **Granular Material** automation too. Its range grew from 6 to 54 choices.

## Install on macOS

These builds target macOS 11 or later on Apple Silicon. Use a native arm64 host. Automated checks cover the processor and plug-in interfaces. No listening test or DAW compatibility test was performed.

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

## More

- [Wandel pack](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.2.0/Filterlabor-Wandel-Pack.zip) · 16 optional user presets from 1.0 for exploring Evolution. See the [installation notes](presets/wandel-pack/LIESMICH.md).
- [Video walkthrough of version 1.0](https://www.youtube.com/watch?v=bqVBORJ8fvk) · [Report an issue](https://github.com/mcschied-dev/FILTERLABOR/issues)

## Build from source

Use Git, CMake 3.22 or newer, Ninja and a C++20 toolchain with the macOS SDK. The first configure downloads JUCE 9.0.7. Run these commands from the repository root to build without installing into your plug-in folder.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DFILTERLABOR_COPY_PLUGIN=OFF
cmake --build build --parallel 4 --target Filterlabor_Standalone Filterlabor_VST3 FilterlaborFX_VST3
cmake --build build --parallel 4 --target tests
ctest --test-dir build --output-on-failure
```

The app and instrument appear in `build/Filterlabor_artefacts/Release/`. The effect appears in `build/FilterlaborFX_artefacts/Release/`. The tests cover DSP, presets, MIDI, sample handling, processor behavior and the particle view. The particle checks render pictures with Metal and are skipped on a machine without it. The tests do not replace listening tests or host validation.

## Licenses and credits

The repository includes the [Apache License 2.0](LICENSE) for Filterlabor's own code. [JUCE](https://github.com/juce-framework/JUCE/blob/9.0.7/LICENSE.md) and its [dependencies](https://github.com/juce-framework/JUCE/blob/9.0.7/JUCE.spdx.json) have separate terms. The release includes third-party notices. The [reference models](tests/reference/README.md) are used only for tests. The built-in fugue themes are adapted from works by Johann Sebastian Bach.
