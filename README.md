# Filterlabor 1.4.0 · Live Studio

A five-layer drone synthesizer, a playable instrument and a stereo effect for Apple Silicon Macs. Pick a sound and let it evolve, or capture a few seconds of the mix and play them back as a cloud of grains. The standalone app adds Live Studio and a VST3 Master Rack to the shared synth controls. English is the default. Click **EN** or **DE** to switch languages.

**[Download the installer](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.4.0/Filterlabor-v1.4.0-macOS-arm64.dmg)** · [Manual install ZIP](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.4.0/Filterlabor-v1.4.0-macOS-arm64.zip) · [Release notes and checksums](https://github.com/mcschied-dev/FILTERLABOR/releases/tag/v1.4.0) · [Manual](docs/manual.md)

## New in 1.4.0 · Live Studio

In the **standalone app**, open **Ambient → Live Studio**. Load a trusted stereo VST3 in **Instruments** and select its track in **Sequencer**. On an empty sequence, **Leinen 60 s** loads a one-minute phrase for the **Light Through Linen** preset. Turn down the track level before pressing **Play**.

![Live Studio piano roll showing the first bar of a four-note test arrangement](docs/bilder/live-studio/sequencer.png)

- **Instruments and sequencer.** Mix four instrument tracks with independent MIDI routing, level, pan, reverb, mute, solo and up to eight insert effects each. Draw notes or chords across 1–16 bars, adjust velocity, and play once or loop. Save notes and plug-in states together as an instrument bank.
- **Conductor.** Try a subtle drift on a single drone or let the app crossfade between presets. Your manual changes take priority.
- **Master Rack.** Open **Studio → Output → Master** to add up to eight stereo VST3 effects. Profiles restore their settings, bypass and global gain. Plug-ins run in the app process. Only load software you trust.
- **Broadcast.** Send the veil, a still or an animated image to another app on the Mac through **Syphon Out**. Choose **Filterlabor Live** in the receiving app. Syphon carries video only. Record an MP4 or stream the picture and master audio to YouTube at up to 2160p30. Muting the local monitor leaves the recording and stream audible.
- **MCP.** An optional local adapter exposes 35 tools for instruments, sequencer, plug-in parameters, presets and metering. Enable it explicitly in the Master Rack. Only the app can start a YouTube broadcast.

**Video dependency.** MP4 and YouTube require compatible Apple Silicon Homebrew FFmpeg 9 shared libraries under `/opt/homebrew/opt/ffmpeg` (tested with 9.1 on macOS 27.3). The download includes the encoder helper. Install FFmpeg separately. Audio and Syphon work without it. Third-party plug-ins are optional and sold or distributed separately.

[Quick start in English](docs/manual.md#live-studio) · Detailed guides in German for [Live Studio](docs/live-studio.md), [Master Rack](docs/master-rack.md) and [MCP](docs/mcp.md).

## Listen first

**[Play six excerpts (1:36)](https://raw.githubusercontent.com/mcschied-dev/FILTERLABOR/v1.4.0/docs/audio/atlas-1.1.2.mp3)** · [Download the offline player](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.4.0/Atlas.html) · [All 68 presets as one MP3 (18:08)](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.4.0/Filterlabor-Atlas-68.mp3) · [Track list](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.4.0/Filterlabor-Atlas-68.txt)

The short preview moves from **Vowel Mist** through **Glass Hymn**, **Slow Twin**, **Soft Relay** and **Dark Current** to **Between Voices**. Each excerpt starts 11 seconds into a preset render. All use the same gain and short fades. The complete player opens locally in a browser. Search by name, bank or filter model. You can also find it in `Atlas/Atlas.html` on the disk image and in the ZIP.

![Vowel Mist with the Root layer open, two XY pads and the grain position over the waveform](docs/bilder/dark/atlas-en.png)

[Explore the studio gallery](docs/gallery/) · 41 screenshots of the generators, stereo controls, filters and preset manager.

## A picture that listens

![Ambient with the veil as a calyx: two folds have parted and two threads span out over the dark](docs/bilder/dark/ambient-veil-en.png)

**Ambient** opens with a veil of 320,000 glowing grains in place of the landscape. The graphics card simulates and draws them, and they follow the output of the plugin. The picture above is a preview render that holds one figure with an opening and two threads.

New in 1.3.0: the sound decides what the veil does. Its five figures, a flat cloth, a twisted band, a ring, an open shell and a calyx, no longer follow each other on a clock. In silence the veil settles in the figure it has. An unchanged sound is meant to keep the same figure, subject to two limits of the hearing that the manual describes. When the colour of the sound, its stereo width or its energy changes clearly and the change lasts for a few seconds, the veil takes one step to a related figure and then rests. A very large change can let nearly the whole veil go as a loose cloud that gathers again, and this is rare on purpose.

The flow, the folds and the loose grains keep moving all the while, and smaller things happen in between. A lasting bass, moving mids, an open stereo picture or a sound that dies away each give the sheet a gesture of its own. A single bright partial can send a light along a few threads. Now and then two folds of the shell or the calyx part and show the dark behind them, or one to three fine threads extend from one side of the figure and then return. The camera mostly holds a wide shot and sometimes comes close to one fold. A **Live Freeze** that succeeds can let the veil stand still once. While the particle view is showing, movement of the parameters assigned to the first global filter XY pad, for example through automation, leads a fold through the veil. Pad movements made in Studio are not replayed afterwards.

Click the colour key beside **Particles** for **Dusk**, **Tube**, **Aurora** or **Silver**. Click **Particles** to see the gallery picture again. In **Full screen** the controls fade out once the pointer has rested for five seconds, and the pointer disappears with them. Moving it brings them back. The [manual](docs/manual.md#particles) describes what the picture listens to and names two known limits of this hearing.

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
- **68 offline presets.** Each of the 48 Atlas presets uses its own synthesized stereo source on layer two. The 20 Nocturnes include **Half Light → Clouds over the Lake** and **Deep Field → Deep Current**. The [48 source WAVs](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.4.0/Atlas-48-WAV.zip) and [68 XML files](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.4.0/Filterlabor-68-Presets.zip) are optional exports. Importing the XML files as user presets creates extra entries.
- **Longer sessions.** Blend three recordings in Sounds, shape the tail in Reverb or let Evolution move between presets over several minutes. Evolution sends parameter changes to the host. Check automation write mode before starting it.

![Preset manager showing Vowel Mist and the Breath and Bow bank](docs/bilder/dark/atlas-manager-en.png)

Use **↑ / ↓** beside the sound name to step through presets. Open **☰** on the Drone tab to search, edit, rename or move a personal preset to the Trash. **Save** lights up when you change a user sound. **Save as** makes a personal copy of a factory sound. See the [preset guide](docs/manual.md#9-presets).

## Updating from 1.3.0

Back up projects, personal presets and plug-ins before updating. Both VST3 IDs are unchanged. The new host, sequencer and outputs are standalone features. Save the instrument bank, master profile and live profile separately. Loading a bank or a live profile does not start playback or publish a stream. Keep older banks if you need to open them in earlier development builds.

## Updating from 1.2.0

Version 1.3.0 changes the Ambient particle view. Compared with 1.2.0, the sound engine, the 931 parameters, the 68 presets, the project format and both VST3 IDs are unchanged, and no new project data is stored. Back up existing plug-ins before installing and rescan VST3s afterwards.

The veil no longer cycles through its five figures by itself. With an unchanged drone it is meant to keep the same figure, while its flow, folds and loose grains continue to move. The camera, openings and outward threads add occasional changes. The manual describes two limits that can still cause an unexpected change of figure.

## Updating from 1.1.2

When updating from 1.1.2, the main visible change is the Ambient particle view. Back up existing plug-ins before installing and rescan VST3s afterwards.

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

- [Wandel pack](https://github.com/mcschied-dev/FILTERLABOR/releases/download/v1.4.0/Filterlabor-Wandel-Pack.zip) · 16 optional user presets from 1.0 for exploring Evolution. See the [installation notes](presets/wandel-pack/LIESMICH.md).
- [Video walkthrough of version 1.0](https://www.youtube.com/watch?v=bqVBORJ8fvk) · [Report an issue](https://github.com/mcschied-dev/FILTERLABOR/issues)

## Build from source

Use Git, CMake 3.22 or newer, Ninja and a C++20 toolchain with the macOS SDK. The first configure downloads JUCE 9.0.7 and the pinned [Syphon framework](https://github.com/Syphon/Syphon-Framework). Set `-DFILTERLABOR_SYPHON=OFF` to omit Syphon. Install pkg-config and FFmpeg with libx264, AAC and RTMPS before configuring to build the optional encoder. Run these commands from the repository root to build without installing into your plug-in folder.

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
