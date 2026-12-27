# Filterlabor manual

Filterlabor is a synthesizer and stereo effect built around a transistor ladder filter. You can play notes, generate a continuously changing drone from five layers, mix in recordings and turn a recording into a sustained sound surface. **Filterlabor** is the instrument, available as a VST3 and a standalone app. **Filterlabor FX** is the VST3 effect. It adds a stereo audio input and keeps the instrument's sound generators.

## 1. Quick start

Start with a new instance of the instrument. No MIDI keyboard, recordings or internet connection are required.

1. Click **Studio** to leave the opening view. Turn down **Gain** in the **Output** panel before starting playback.
2. Open the **Drone** tab. Leave **Root note** at D and choose **Minor 7** under **Tuning**.
3. In **Layers**, change the generator of **Mid** to **Harmonics** and the generator of **High** to **Choir**.
4. Click **▶ Drone** in the header. The drone fades in over four seconds.
5. Switch from **Basic** to **Ensemble**. Leave **Evolve** selected, set **Density** to 70% and **Transition** to 32 seconds.
6. On the **Motion** page, raise **Motion** to 70% and leave **Tempo** at 1x. Watch the changing levels in **Layers**.
7. Open **Reverb** and choose **Concert Hall** from the preset menu. The **Reverb mix** rises to 40% if it was off. Adjust it and **Gain** to taste.

Click **■ Drone** to stop. The drone fades out over four seconds and the reverb continues to decay.

### Live Studio

In Filterlabor 1.4.0 open **Ambient → Live Studio** in the standalone app. The VST3 builds use the tracks, effects and transport of your DAW. Before switching versions, back up your banks and profiles.

1. In **Instruments**, load a trusted stereo VST3 and set a low track level. **Test** holds a note, a second click releases it. **Panic** stops the sequencer and releases notes on all four tracks. Set each incoming MIDI channel independently. **FX** opens a chain of up to eight stereo effects before level, balance and reverb. The instrument room follows the synth's room settings. **Solo** affects the other instrument tracks, leaving the built-in drone audible.
2. In **Sequencer**, choose the track. Draw multiple notes in one column for a chord. Drag to move a note, drag the right edge to resize it, or right-click to remove it. Select a note to set its velocity and duration. All tracks share 30–180 BPM, 1–16 bars of 4/4 and the loop setting. Each accepts 96 notes on a sixteenth-note grid. **Leinen 60 s** fills an empty sequence. **Play** starts from the first bar. Save the pattern, instruments, mixer and inserts together with **Instruments → Save bank as**.
3. **Conductor** varies the drone. Set dwell to zero to stay with the current preset. For a journey, set a dwell time and a crossfade length. Save edits before switching sounds. The sequencer has its own transport.
4. **Studio → Output → Master** opens eight stereo insert slots for the full mix. **Save as** stores the chain, trim and global gain. An older rack profile without gain keeps the current value. **Resume session** reloads the previous rack on request. You need the matching VST3s installed to recall a chain.
5. Under **Broadcast**, choose a picture or **Particles**, then a resolution. **Syphon Out** publishes local video as **Filterlabor Live**. **Record MP4** saves in `~/Movies/Filterlabor/`. Use a recording to check levels before going live. For YouTube, enter the stream key only in the app and confirm the start. YouTube auto-start can publish immediately. **Stop YouTube** ends the stream. Closing the window or muting the speakers leaves active outputs running. The stream key stays out of saved profiles.
6. **Save live profile** stores the Conductor and video settings. The instrument bank, master profile and drone presets are separate. The optional **MCP** switch enables local control by clients running under your macOS account. It starts off. Turn it off again when you finish. The adapter and setup instructions are included under `mcp/` and `docs/` in the downloads.

The standalone app hosts third-party code in process. Start with low levels. MP4 and YouTube need a separate FFmpeg installation matching the helper. See [the download requirements](../README.md) and the [detailed German guide](live-studio.md).

## 2. The window

### Studio and Ambient

New instrument sessions open in **Ambient** with the drone stopped. Filterlabor FX opens in **Studio**. The project remembers the view.

**Studio** gives you access to all the sound controls. **Ambient** replaces them with a picture, a sound menu and a small set of playback and picture controls. The picture is a veil of glowing grains that follows the sound, or a landscape from the gallery.

![Ambient view with the particle veil and playback controls](bilder/dark/ambient-particles-en.png)

![Ambient view with a landscape from the gallery](bilder/dark/ambient.png)

### The header

The six Studio tabs, from left to right, are **Lab**, **Drone**, **Reverb**, **Sounds**, **EQ** and **Smooth**. Changing tabs leaves the sound running. The project remembers the selected tab.

| Control | What it does |
|---|---|
| **▶ Drone** / **■ Drone** | Starts or stops the continuous drone. The initial setting is off. This button is separate from the Drone tab. |
| **♪ Note** | Plays a short note using the current Lab settings. The note lasts about 700 ms before release. |
| **Ambient** | Opens the Ambient view. Click **Studio** there to return. |
| Preset menu | Selects a Lab sound, Drone preset, reverb setting or EQ curve, depending on the tab. |
| **Fast**, **Fine**, **Precise** | Select the filter calculation on the Lab tab. See [Lab](#3-lab). |
| **Empty All Downloads**, **Show folder** | Manage the recording library on the Sounds tab. |
| **Reset focus**, **Soft**, **Hard** | Control the sensitivity curve and detection mode on the Smooth tab. |
| Sun or moon | Switches between the light and dark colour themes. Light is the initial setting. |
| **EN** / **DE** | Shows the current language. Click to switch between English and German. English is the initial setting. |

The language and colour theme are saved locally and shared by the standalone app and both plugins. They are independent of Drone presets and projects.

Factory sound names and built-in scene names follow the selected language. Your own preset names and imported images keep their names.

![Studio controls in the dark colour theme](bilder/dark/dark.png)

### Resizing

Drag the bottom right corner of the window, or use your host's resizing control if available.

The initial size is 1100 by 828 pixels. The minimum is 825 by 621 and the maximum is 2200 by 1656. The proportions stay fixed. The project remembers the window width.

### Operating the controls

| Action | Result |
|---|---|
| Drag a knob upwards or downwards | Increase or decrease its value. |
| Click a slider track | Set the value at that position. Clicking the label or number leaves the value unchanged. |
| Drag a slider horizontally | Change its value. |
| Hold **Shift** while dragging | Adjust a knob or slider at one tenth of the normal speed. You can press or release Shift during the drag. |
| Hold **Shift** before clicking a slider | Begin a fine adjustment from the current value without jumping to the pointer position. |
| Scroll over a knob or slider | Increase or decrease its value. Hold Shift for one tenth of the normal change. |
| Double-click a knob or slider | Restore its parameter default, even if a preset is selected. |
| Click a row of choices | Select the desired option. |
| Click a drop-down menu | Open its list of choices. The wheel also steps through parameter menus such as the layer generators. |
| Rest the pointer over a control | Show its help text where available. |

Some controls become dim when another setting makes them ineffective. For example, **Colour** is dim when **Fat** is at zero.

The ranges below use the units shown in Studio. A value expressed as a percentage runs from zero to the indicated maximum. Frequencies of 1000 Hz and above may appear in kHz. Times below one second may appear in milliseconds.

### Frequency response

The **Frequency response** display appears on **Lab**, **Drone** and **Reverb**. On **EQ**, it appears below the equalizer as **Filter A · Frequency response**.

The orange curve shows the calculated response of the transistor ladder at the current settings. It is a small-signal model. Strong drive, saturation, modulation and self-oscillation can produce a different spectrum.

The mint trace shows the live stereo output. On the EQ tab, this trace moves to the equalizer graph.

Drag the orange peak or another point inside the plot.

- Drag right to raise **Cutoff**, left to lower it.
- Drag up to increase **Resonance**, down to decrease it.
- Drag diagonally to change both.

The drag starts from the current settings. A click without movement leaves them unchanged.

When the drone or FX input is running, a moving dashed line shows the current centre cutoff of its filters. The line follows the slow filter movement. It does not include the additional cutoff LFO on the FX input.

### Circuit

The **Circuit** display on the Lab tab shows the signal path through **IN**, **Drive**, four filter stages and **OUT**.

Click a stage to select the output tap.

| Control | Filter slope |
|---|---|
| **Stage 1** | 6 dB per octave |
| **Stage 2** | 12 dB per octave |
| **Stage 3** | 18 dB per octave |
| **Stage 4** | 24 dB per octave, the default |

The selected tap has an orange outline. The feedback path always returns from the fourth stage. **Feedback** shows the Resonance setting.

The bars inside the stages indicate saturation in the played voices and the input filter. In Filterlabor FX, **IN** also shows the incoming peak level. The bars do not measure the drone's five layers directly.

### Output

The **Output** panel is visible on every Studio tab.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Fat** | Compresses the filtered signal, adds gain and drives a soft limiter. At zero, the entire stage is bypassed. | 0 to 100% | 0% |
| **Colour** | Boosts high frequencies before the saturation in Fat. It acts when Fat is raised. | 0 to 100% | 30% |
| **Reverb mix** | Sets the balance between direct and reverberated sound for played notes, the drone, the sound surface and the FX input. At 100%, only their reverb remains. Recordings in Samples have their own send. | 0 to 100%, 0 displays **Off** | 0% |
| **Gain** | Sets the final level of the combined signal after reverb, EQ and Smooth. | -36 to +12 dB | -6 dB in the instrument, 0 dB in FX |

**Peak** shows the output peak after protection. The label changes to **Guard** when output protection intervenes. Samples up to 0.8 of full scale pass unchanged. Higher peaks are limited gradually towards full scale.

**Limiter** shows activity inside the Fat stage. It is separate from the final output protection.

The main signal passes through the filter, Fat, reverb, EQ, Smooth, Gain and output protection. The drone's air layer joins after Fat. Recordings in Samples also join after Fat and have their own balance into the shared reverb.

## 3. Lab

![Lab with the filter response, circuit, oscillators and envelopes](bilder/dark/lab.png)

Lab is the playable synthesizer. It has eight voices, two main oscillators per voice, a sub oscillator, noise and a separate filter for each voice.

Play it with MIDI, click **♪ Note**, or use the computer keyboard while Lab has keyboard focus.

| Key | A | S | D | F | G | H | J | K |
|---|---|---|---|---|---|---|---|---|
| Note | A2 | B2 | C#3 | D3 | E3 | F#3 | G#3 | A3 |

The computer keyboard plays one preview note at a time. Release the key or press Escape to release the note. Changing tabs also ends the preview.

MIDI velocity affects the level. The pitch wheel has a range of approximately two semitones in either direction.

### Lab sounds

The header menu contains **Init**, **Warm bass**, **Glass wave** and **Pulse**. A setting that no longer matches one of these sounds appears as **Custom sound**.

Selecting a sound changes the oscillators, envelopes, filter settings, cutoff LFO, Fat, Colour and Reverb mix. **Gain** and the filter calculation remain unchanged.

**Reset Lab** at the bottom left restores the settings of **Init**. It also resets Fat, Colour and Reverb mix. These controls are shared with the drone and FX input.

### Transistor ladder and filter matrix

Click the model above the graph to choose a response. The table below describes the transistor ladder. See [Drone presets](#9-presets) for the other models and XY controls.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Cutoff** | Sets the base cutoff frequency. The envelopes, key tracking, LFO and drone movement can shift the working cutoff from this value. | 20 to 20000 Hz | 1200 Hz |
| **Resonance** | Increases feedback around the four stages. High settings can produce self-oscillation when Saturation is sufficiently high. | 0 to 100% | 30% |
| **Drive** | Changes the level going into the filter. Higher levels drive the nonlinear stages harder. | -12 to +30 dB | 0 dB |
| **Saturation** | Sets the strength of the nonlinear transistor characteristic. At zero, the filter operates linearly and its maximum feedback is reduced. | 0 to 100%, 0 displays **linear** | 100% |
| **Bass comp.** | Compensates for the loss of low frequencies caused by resonance. At zero there is no compensation. | 0 to 100% | 50% |
| **Keytracking** | Moves the filter cutoff with the pitch of played notes. At 100%, a rise of one octave raises the cutoff by one octave. The reference is middle C. | 0 to 100% | 50% |
| **Env Amount** | Sets how far the Filter envelope moves the cutoff. Negative values lower the cutoff as the envelope rises. | -6 to +6 octaves | +3 octaves |
| **Stage 1** to **Stage 4** | Select the output tap in Circuit and therefore the filter slope. | 6, 12, 18 or 24 dB per octave | 24 dB per octave |

Cutoff, Resonance, Drive, Saturation, Bass comp. and the selected tap also apply to the drone, the sound surface and the FX input.

Keytracking and Env Amount apply to played notes.

**Transistor Ladder.** If you still hear bass with a high-pass or band-pass setting, turn down **Drive**. The response graph predicts the filter shape at low input levels. As the stages saturate, more bass can pass through. In a test with a 55 Hz sine at an internal peak amplitude of 4, **HP 18** and **HP 24** attenuated the fundamental by only about 16 dB. The test used **Cutoff** at 2 kHz, **Resonance** at zero, **Saturation** at 100% and **Fine** mode.

**Diode Ladder.** The **Cutoff** knob marks the resonance frequency at the onset of self-oscillation. With **Resonance** at zero, the response drops by 3 dB at roughly 0.106 times the Cutoff setting. For example, with Cutoff at 1 kHz the drop occurs around 106 Hz. Try raising Cutoff if the sound gets too dark when you switch to this model.

### Filter calculation

The header offers three settings for calculating the nonlinear filter.

| Control | What it does |
|---|---|
| **Fast** | One calculation pass. |
| **Fine** | Two passes. This is the default. |
| **Precise** | Three passes. |

More passes increase calculation accuracy and processor use. At zero Saturation, the menu is replaced by **Linear · 1 pass**. The selected calculation setting becomes relevant again when Saturation is raised.

### Oscillators

| Control | What it does | Range | Default |
|---|---|---|---|
| **Osc 1** | Selects the waveform of the first oscillator. | Saw, Square, Tri, Sine | Saw |
| **Osc 2** | Selects the waveform of the second oscillator. | Saw, Square, Tri, Sine | Saw |
| **Osc 2 semitones** | Transposes the second oscillator relative to the first in whole semitones. | -24 to +24 st | 0 st |
| **Osc 2 Detune** | Fine-tunes the second oscillator. A small difference between the two pitches produces beating. | -50 to +50 ct | +7 ct |
| **Mix 1 / 2** | Blends the main oscillators. Zero gives Osc 1 alone, 100% gives Osc 2 alone. | 0 to 100% | 50% |
| **Sub** | Adds a square wave one octave below Osc 1. | 0 to 100% | 0% |
| **Noise** | Adds white noise before the filter. | 0 to 100% | 0% |

**Tri** is a triangle wave. The oscillator settings affect played notes. The Drone tab has its own waveform and generators.

### Filter envelope

The Filter envelope moves the cutoff by the amount set with **Env Amount**. At zero Env Amount, the envelope has no effect on the cutoff.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Attack** | Time from the start of a note to the envelope peak. | 0.001 to 8 s | 0.003 s |
| **Decay** | Time from the peak to the sustain level. | 0.001 to 8 s | 0.35 s |
| **Sustain** | Envelope level while the note remains held after decay. | 0 to 100% | 30% |
| **Release** | Time for the envelope to return towards zero after release. | 0.001 to 8 s | 0.3 s |

### Amp envelope

The Amp envelope controls the level of each played note.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Attack** | Time from the start of a note to its peak level. | 0.001 to 8 s | 0.003 s |
| **Decay** | Time from the peak to the sustain level. | 0.001 to 8 s | 0.25 s |
| **Sustain** | Level while the note remains held after decay. | 0 to 100% | 80% |
| **Release** | Time for the note to fade after release. | 0.001 to 8 s | 0.25 s |

Both envelope graphs are editable. Drag the Attack, Decay and Release points horizontally. Drag Sustain vertically. Double-click a point to restore its default.

The graphs use a compressed time scale and a fixed drawing length for Sustain. Envelope changes take effect on the next note.

### Cutoff LFO

| Control | What it does | Range | Default |
|---|---|---|---|
| **Rate** | Sets the frequency of the sine wave that moves the cutoff. | 0.05 to 40 Hz | 2 Hz |
| **Depth** | Sets the maximum cutoff movement above and below the base frequency. Zero stops the modulation. | 0 to 4 octaves | 0 octaves |

The LFO acts on played notes, the FX input and the sound surface. The five drone layers use **Filter motion** instead.

## 4. Drone

The Drone tab generates five sustained layers without requiring MIDI notes. The controls above the page selector and the **Layers** panel remain available on all four pages.

The four pages are **Motion**, **Sound**, **MIDI & FX** and **Evolve**.

### Drone generator

![Drone in Basic mode with the Motion page open](bilder/dark/drone-basis.png)

| Control | What it does | Range | Default |
|---|---|---|---|
| **Root note** | Sets the shared root of the drone. It also transposes a selected piece and sets the pitch reference for the sound surface. | C, C#, D, D#, E, F, F#, G, G#, A, A#, B | D |
| **Octave** | Sets the octave of the Root layer. | 1, 2, 3 | 2 |
| **Wave (Classic, Swarm)** | Selects the waveform for every Classic and Swarm layer. The other generators have their own spectra. | Saw, Square, Tri, Sine | Saw |
| **Tuning** | Selects the intervals between the layers. A piece can take over the chord progression. | 12 tunings, listed below | Fifth |
| **Level** | Sets the level of the filtered drone layers and drone noise before Fat. The binaural sine pair has its own level. | -36 to +6 dB | -9 dB |
| **Reset** | Restores the selected Drone preset without changing the drone's playback switch. | Action | |
| **Save** | Opens the name field for a user preset. | Action | |
| **Samples · off ›**, **Samples · free ›**, **Samples · with drone ›** | Shows the current sample playback setting. Click to open Sounds on the Mixer page. | Status and shortcut | Samples · off |

#### Tuning

These are the initial intervals in semitones relative to the selected root, before **Upper register**, pitch drift, Ensemble changes or a piece.

| Tuning | Sub | Root | Mid | High | Top |
|---|---:|---:|---:|---:|---:|
| **Root** | -12 | 0 | 0 | 12 | 24 |
| **Fifth** | -12 | 0 | 7 | 12 | 19 |
| **Minor** | -12 | 0 | 7 | 15 | 19 |
| **Major** | -12 | 0 | 7 | 16 | 19 |
| **Sus2** | -12 | 0 | 7 | 14 | 19 |
| **Sus4** | -12 | 0 | 7 | 17 | 24 |
| **Dark** | -12 | 0 | 1 | 7 | 13 |
| **Minor 7** | -12 | 0 | 7 | 10 | 15 |
| **Major 7** | -12 | 0 | 7 | 11 | 16 |
| **Dominant 7** | -12 | 0 | 7 | 10 | 16 |
| **Diminished** | -12 | 0 | 6 | 9 | 15 |
| **Major add9** | -12 | 0 | 7 | 14 | 16 |

### Layers

Each row has a level slider, a generator menu and a history of its changing level.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Sub** | Sets the lowest layer, normally an octave below the root. | 0 to 100% | 80% |
| **Root** | Sets the layer at the selected root note. | 0 to 100% | 70% |
| **Mid** | Sets the middle voice of the tuning or chord. | 0 to 100% | 50% |
| **High** | Sets the upper voice that carries the melody when a piece plays one. | 0 to 100% | 35% |
| **Top** | Sets the highest nominal layer. | 0 to 100% | 20% |

A layer at zero contributes no sound. The changing level shown in the history also depends on Motion, Ensemble and Drone follows.

Every generator menu offers the same six choices. All five initially use **Classic**.

| Generator | What it does |
|---|---|
| **Classic** | Uses two oscillators with a pitch difference set by Beating. |
| **Swarm** | Spreads seven oscillators across the stereo field. Beating sets their pitch spread and Detune controls their individual drift. |
| **Harmonics** | Builds the tone from individual sine partials whose levels change independently. |
| **Breath** | Spreads the partials into narrow bands of noise. |
| **Choir** | Shapes the partials with moving vowel formants. |
| **Singing bowl** | Uses inharmonic resonances with two closely spaced frequencies per resonance. |

### Basic and Ensemble

![Drone in Ensemble mode with changing voice levels](bilder/dark/drone-ensemble.png)

**Basic** keeps the selected arrangement of intervals unless a piece supplies new notes. The history shows the interval of each layer in semitones.

**Ensemble** lets the upper voices take turns above a shared foundation. Their levels overlap and their notes can change within the selected tuning. The display shows note names. Orange identifies the loudest of the three upper voices.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Basic** / **Ensemble** | Selects the way the five layers work together. | Basic, Ensemble | Basic |
| **Density** | Sets how much High and Top overlap. Lower values leave more time for the lower voices alone. | 0 to 100% | 62% |
| **Transition** | Sets the average duration of a voice change. Individual transitions vary in length. | 8 to 180 s | 32 s |
| **Evolve** / **Hold** | Evolve lets the voice changes continue. Hold pauses them and disables Transition. | Evolve, Hold | Evolve |

Density, Transition and Evolve / Hold appear in Ensemble mode.

Hold leaves beating, pitch drift, tone movement and a running piece active. When a piece supplies the notes, Ensemble continues to vary the levels but leaves the notes to the piece. It also preserves the upper notes when all three lower layers are turned down.

The **Evolve** switch in Layers controls Ensemble movement. The **Evolve** page in Drone generator contains the separate Evolution and Mutation functions.

### Motion

| Control | What it does | Range | Default |
|---|---|---|---|
| **Motion** | Sets the depth of the slow layer-level changes and increases the speed of the wandering pitch, panorama and filter movements. Some movement remains at zero. | 0 to 100% | 50% |
| **Tempo** | Multiplies the speed of the slow random movements. It leaves the duration of a selected piece and the Ensemble transition time independent. | 0.1 to 4x | 1x |
| **Beating** | Changes the pitch separation of Classic oscillators, the spread of Swarm voices and the separation of paired bowl resonances. It also controls Fade while Fade is linked. | 0 to 300% | 100% |
| **Drift** | Sets the amount of slow pitch movement of each layer in cents. | 0 to 30 ct | 8 ct |
| **Filter motion** | Sets the depth of the slow cutoff movement around the Cutoff setting. It also acts on the FX input and sound surface. | 0 to 3 octaves | 1 octave |
| **Width** | Spreads the upper layers across stereo and introduces a small difference between the left and right filter cutoffs. The Sub layer stays centred. | 0 to 100% | 70% |

The slow movements can take minutes to develop. To inspect them more quickly, increase Tempo, then return it to the desired value.

### Sound

| Control | What it does | Range | Default |
|---|---|---|---|
| **Upper register** | Raises Mid, High and Top by whole octaves. Sub and Root stay in place. | 0, +1, +2 octaves | 0 |
| **Smoothness** | Reduces upper partials, especially in the lower layers. It applies a low-pass filter to Classic and Swarm and changes the partial levels of the other generators. | 0 to 100% | 0% |
| **Air** | Adds a high band of stereo noise that follows the filtered drone level. It joins after Fat and before reverb. | 0 to 100% | 0% |
| **Sparkle** | Adds a separate stereo noise band shaped by the root and fifth. Fully left links its level to Air. | linked, then 0 to 100% | linked |
| **Unmask** | Reduces partials in different layers that are close enough in frequency to interfere. It can reduce individual partials or the level of a whole Classic or Swarm layer. | 0 to 100%, 0 displays **Off** | 0% |
| **Detune** | Scales the fixed pitch offsets of individual partials and the independent drift of Swarm voices. It leaves the Classic oscillator separation to Beating. | 0 to 100% | 100% |
| **Fade** | Sets how quickly the random variations within the partial generators change. Fully left links this rate to Beating. | linked, then 0 to 300% | linked |

**Linked and zero are different settings.** For Sparkle, linked means that Air supplies the value. For Fade, linked means that Beating supplies the value. Move a little to the right of the left stop to reach an independent zero. Use Shift for fine adjustment.

Unmask protects the fundamentals of the two lower layers and the principal melody. It cannot remove every close interval created by a tuning. In Basic mode, the text above Layers can show the largest current reduction when Unmask is active.

The **Smoothness** control here changes the generators themselves. The **Smooth** tab processes peaks in the combined output.

### MIDI & FX

![Drone MIDI and FX page with a running piece](bilder/dark/drone-midi-fx.png)

| Control | What it does | Range | Default |
|---|---|---|---|
| **Bach piece** | Selects a built-in piece or the current imported MIDI file. Off returns to the selected Tuning. | Off, 13 built-in entries, Custom MIDI file | Off |
| **MIDI ...** | Opens a file chooser for a MIDI file. | Action | No file loaded |
| **Chords** / **Melody** / **Both** | Determines which notes the selected piece supplies to the layers. | Chords, Melody, Both | Both |
| **Cycle** | Sets the duration of one complete pass through the selected piece. It repeats after this time. | 8 to 600 s | 60 s |
| **Noise** | Adds a moving band of noise to the drone before the ladder filter. | 0 to 100% | 15% |
| **Noise colour** | Sets the centre frequency around which the noise band moves. Raise Noise to use it. A low filter cutoff can remove much of the band. | 100 to 6000 Hz | 800 Hz |
| **Binaural** | Sets the frequency difference between a sine tone in the left channel and a sine tone in the right channel. Values below 0.5 Hz switch the pair off. | 0 to 40 Hz | 0 Hz, Off |
| **Binaural level** | Sets the level of each sine tone before the common output processing. It acts at differences of 0.5 Hz and above. | -48 to -6 dB | -24 dB |

The piece controls are dim when no piece is selected. Tuning is dim when a piece supplies the chords.

See [Pieces and MIDI files](#12-pieces-and-midi-files) for the available pieces and import behaviour.

#### Binaural frequencies

The centre frequency is the selected root transposed into the octave from 190 Hz up to, but excluding, 380 Hz. The left frequency is half the selected difference below the centre. The right frequency is half the difference above it.

For example, a centre of 220 Hz and a difference of 6 Hz give 217 Hz on the left and 223 Hz on the right.

The display above Layers shows both frequencies. The label beside the control changes with the selected difference.

| Label | Frequency difference |
|---|---|
| **Off** | Below 0.5 Hz |
| **Delta** | 0.5 Hz to below 4 Hz |
| **Theta** | 4 Hz to below 8 Hz |
| **Alpha** | 8 Hz to below 13 Hz |
| **Beta** | 13 Hz to below 30 Hz |
| **Gamma** | 30 to 40 Hz |

The pair starts and stops with the drone and bypasses its ladder filter. It passes through Fat, reverb, EQ, Smooth and Gain. Fat can change the level of both channels together. Reverb mixes information between the channels.

For the generated sine pair with the least additional processing, set Fat and Reverb mix to zero and turn EQ and Smooth off. Use stereo headphones to keep the two channels separate.

**Beating** on the Motion page controls the generators within each layer. It is independent of the Binaural frequency difference.

### Evolve

![Drone Evolve page with Evolution and Mutation controls](bilder/dark/drone-evolve.png)

#### Evolution

| Control | What it does | Range | Default |
|---|---|---|---|
| **Choose target** | Selects the destination of a journey without loading the sound immediately. The menu then displays the target name. | Factory or user Drone preset | No target |
| **Minutes** | Sets the duration used when starting a journey. | 5, 10, 20, 40, 60 minutes | 10 minutes |
| **Start** / **Stop** | Starts a journey or stops it at the current settings. Start requires a target. | Action | Stopped |

The progress bar and time remaining appear during a journey. **Target reached** indicates that a completed journey matches the selected target.

#### Mutation

| Control | What it does | Range | Default |
|---|---|---|---|
| **Gentle** / **Medium** / **Strong** | Sets the extent of the random variation. Stronger settings allow larger changes and a greater chance of changing individual choices. | Gentle, Medium, Strong | Medium |
| **Keep** | Protects selected groups from the random changes. The six switches can be combined. | Key, Layers, Motion, Filter, Room, Colour | Key only |
| **Mutate** | Creates a variation of the current sound and attempts to match its level to the preceding sound. | Action | |
| **Undo** | Restores an earlier setting from the mutation history. | Up to 16 mutations | Empty history |

The target, duration, mutation strength and Keep switches belong to the project. They are separate from the sound stored in a Drone preset.

See [Changing the sound over time](#10-changing-the-sound-over-time) for the behaviour of both functions.

## 5. Reverb

![Reverb controls and decay time by frequency](bilder/dark/hall.png)

The **Reverb** tab controls one shared stereo reverb. Played notes, the drone, the sound surface and the FX input use **Reverb mix** in Output. The three recording tracks use **Reverb send** in Samples and **Reverb** in the Mixer.

### Room and decay

| Control | What it does | Range | Default |
|---|---|---|---|
| **Room type** | Selects a set of delay lengths, diffusion, damping and modulation characteristics. | Room, Hall, Plate, Space | Hall |
| **Decay time** | Sets the nominal time for the reverberated signal to fall by 60 dB. Damping changes the decay at different frequencies. | 0.3 to 60 s | 6 s |
| **Size** | Scales the internal delay lengths. | 0.3 to 2.5x | 1x |
| **Pre-delay** | Sets the delay between the direct sound and the signal entering the reverb. | 0 to 250 ms | 20 ms |
| **Diffusion** | Spreads incoming sound over a denser sequence of reflections. | 0 to 100% | 80% |
| **High cut** | Shortens the decay of high frequencies. Higher settings retain more high-frequency energy. | 500 to 20000 Hz, **open** from 19000 Hz | 6000 Hz |
| **Low cut** | Shortens the decay of low frequencies. Raising it removes more low-frequency energy from the circulating signal. | 20 to 1000 Hz | 80 Hz |
| **Modulation** | Varies the internal delay lengths over time. | 0 to 100% | 30% |
| **Width** | Sets the stereo width of the reverb return. | 0 to 100% | 100% |

**Room** uses shorter delay lines. **Hall** uses the standard delay lengths. **Plate** uses shorter, more diffuse lines with less high-frequency damping. **Space** uses longer lines with additional diffusion in the feedback path.

The **Decay time by frequency** graph shows the calculated decay across the spectrum. The **Reverb level** bar underneath shows the current reverb signal.

The graph can be dim and display **Reverb mix off** while recordings are still feeding the reverb through their separate send.

### Hold and Shimmer

| Control | What it does | Range | Default |
|---|---|---|---|
| **Off** / **Hold** | Hold freezes the current reverb tail and blocks new input to the reverb. It suspends normal decay, damping, modulation and pitch-shifted feedback. | Off, Hold | Off |
| **Shimmer** | Returns part of the reverberated signal to the reverb at a shifted pitch. | 0 to 100% | 0% |
| **Shimmer interval per pass** | Sets the pitch change applied on each pass through the Shimmer feedback path. | +12 st, +7 st, +19 st, -12 st | +12 st |

The four intervals are an octave up, a fifth up, an octave plus a fifth up and an octave down.

To freeze a tail, first let some sound enter the reverb, then select **Hold**. Select **Off** to let it decay again. The Shimmer interval acts when Shimmer is raised and Hold is off.

## 6. Sounds

Sounds holds the recording library, a three-track player, the mixer and the sound surface.

The **Recordings** panel remains at the top of all four pages. **Samples** and **Output** remain on the right.

### Recordings

Each recording row shows its current file or state, playback progress and fade level. The menu on the right reads **Random**, **Pinned** or **Empty**.

| Menu item | What it does |
|---|---|
| **Pin** | Keeps the current recording on this track and repeats it. |
| **Unpin** | Returns the track to automatic selection. |
| **Replace from library …** | Opens the local Browser with this track marked for replacement. |
| **Import file …** | Copies a recording into the library and assigns it to the track. |
| **Next sound** | Leaves the present recording and requests another automatic selection. This also releases a pin. |
| **Enable random playback** | Makes an empty track available for automatic playback again. |
| **Remove from track** | Leaves the track empty. The recording remains in the library. |
| **Delete from library …** | Offers to move the recording file to the Trash. Other tracks and projects may use the same file. |

You can also drop up to three audio files directly onto the tracks. The first file goes to the target track. The remaining files go to the following tracks, wrapping around after Track 3.

### Samples

| Control | What it does | Range | Default |
|---|---|---|---|
| **Off** / **On** | Enables the three recording tracks. Switching playback on or off fades their combined signal over three seconds. | Off, On | Off |
| **Free** / **With drone** | Free allows independent playback from the checked folders. With drone requires the drone to run and restricts automatic selection to eligible CC0 recordings. | Free, With drone | Free |
| **Level** | Sets the combined level of the three recording tracks. | -36 to +12 dB | 0 dB |
| **Density** | Sets the spacing between automatic recordings on each track. Higher values shorten the pauses. | 0 to 100% | 60% |
| **Colour** | Sets the low-pass cutoff for the combined recordings. | 300 to 20000 Hz | 8000 Hz |
| **Reverb send** | Sets the share of the recordings sent to the shared reverb, in combination with the individual track sends. | 0 to 100%, 0 displays **dry** | 35% |
| **Drone follows** | Sets how strongly events in the recordings raise the upper drone layers and open the filter. The bar below shows the current response. | 0 to 100%, 0 displays **Off** | 0% |

At zero Density, automatic playback still occurs, with pauses of roughly a minute and a half on average. At 100%, the average pause is about one second. Pinned recordings loop independently of these pauses.

The combined recording signal has a fixed high-pass filter at 60 Hz. It bypasses the ladder and Fat, then passes through the shared reverb as requested, followed by EQ, Smooth, Gain and output protection.

Pinned recordings remain eligible regardless of their category or licence. With drone still requires the drone to be running before a pinned track plays.

### Sources

![Sounds Sources page with category counts and download settings](bilder/dark/sounds-sources.png)

The twelve checkboxes select the folders used for automatic playback and random downloads. All twelve are checked initially.

| Control | Recordings in this category |
|---|---|
| **Hydrophone** | Underwater recordings made with hydrophones. |
| **Geophone** | Vibrations picked up through the ground or other solid surfaces. |
| **Electromagnetic field** | Recordings of electromagnetic activity. |
| **Contact microphone** | Vibrations in objects and materials. |
| **Abandoned factory** | Industrial spaces and machinery. |
| **Room tone** | Background sound in enclosed spaces. |
| **Shortwave radio** | Radio signals, interference and static. |
| **Metal resonance** | Resonating metal objects. |
| **Ice cracking** | Ice movement and cracking. |
| **Distant thunder** | Thunder and related low-frequency recordings. |
| **Bunker ambience** | Enclosed underground spaces. |
| **Underwater resonance** | Underwater ambience and resonances. |

Each checkbox has an Off and On state. Its default is On.

In Free mode, the counts show the number of files per folder. In With drone mode, the two counts show the eligible CC0 selection and the total number of files.

With drone and exactly three checked categories, each category has its own track, in the order shown in Sources. A category without eligible recordings leaves its track without an automatic selection. With another number of categories, the tracks draw from the combined selection.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Licence for new Freesound recordings** | Restricts new online searches and downloads. It appears on Sources and Browser in Free mode. | CC0 only, CC0 and BY, All | CC0 only |
| **Download random sounds** | Requests up to three new recordings per checked folder and enables Samples. While a request is running, the button reads **Cancel**. | Action | |
| **Random selection per folder** | Sets the target number of files in each folder for random downloads. The menu displays **Up to** followed by the chosen number, or **Unlimited**. | 50, 100, 250, 500, Unlimited | 100 |
| **Show folder** | Opens the recording library on disk. | Action | |
| **Empty All Downloads** | Offers to move verified downloads from every category to the Trash. | Action | |

The target counts all audio files in each folder, including imports. Lowering it leaves existing files in place. Individual downloads and imports have no file-count limit.

See [Found Sounds](#11-found-sounds) for setup and licence information.

### Browser

![Local recording browser with preview and track menus](bilder/dark/sounds-browser.png)

The Browser works with one category at a time. It initially opens **Local** in the first checked category.

| Control | What it does |
|---|---|
| **Local** | Lists recordings already available in the selected folder. |
| **Freesound** | Searches the online recording service. |
| **Favourites** | Lists starred recordings in the selected local folder. |
| **Local folder** / **Download folder** | Selects one of the twelve categories. The online version also determines where new recordings are saved. |
| **Search by keyword or category** | Enter a search term of up to 120 characters. Leave it empty to use the selected category. |
| **Search** | Runs the search. Return also starts it. While a request is running, the button reads Cancel. |
| **Preview** / **Stop** | Plays or stops a preview of up to the first 15 seconds of a recording. |
| **Download** | Saves an online recording as a high-quality OGG preview in the selected folder. |
| **Track** | Opens the actions for a recording already on disk. |
| **Back** / **Next** | Moves between pages of results. Each page contains up to six recordings. |

A local search matches the recording name or creator. Online searches return up to 40 results. An online result that is already in the library offers **Track** instead of Download.

Preview works independently of the Samples switch. It joins the output after reverb and passes through EQ, Smooth, Gain and output protection. Leaving the Browser stops the preview.

The **Track** menu offers the following actions.

| Menu item | What it does |
|---|---|
| **Pin to track 1**, **Pin to track 2**, **Pin to track 3** | Assigns the recording to the chosen track and enables Samples. |
| **As surface** | Selects the recording as the source for the Surface page. |
| **Add to favourites** / **Remove from favourites** | Adds or removes the star beside the recording. |
| **Delete from library …** | Offers to move the file to the Trash. |

With drone gives priority to starred CC0 recordings within each folder. If a folder contains eligible starred recordings, its automatic selection uses those recordings. Otherwise, Filterlabor uses its built-in preferred selection where available, then the remaining eligible CC0 recordings.

### Mixer

![Three recording tracks with independent mixer settings](bilder/dark/sounds-mixer.png)

The Mixer has the same five controls for **Track 1**, **Track 2** and **Track 3**. The settings stay with the track when its recording changes.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Level** | Sets the level of this track before the shared Samples controls. | -60 to +6 dB, -60 displays **Off** | 0 dB |
| **Low Cut** | Reduces frequencies below the selected cutoff. | 0 to 1800 Hz, 0 displays **Off** | Off |
| **High Cut** | Reduces frequencies above the selected cutoff. | 200 to 20000 Hz, 20000 displays **Off** | Off |
| **Reverb** | Sets how much of this track is available to the global Reverb send. At zero the track stays dry. | 0 to 100% | 100% |
| **Random** | Varies the track level, high-frequency filtering and reverb send for each new excerpt. At zero the mixer settings remain fixed. | 0 to 100% | 0% |

Reverb and Reverb send work together. For example, a track Reverb of 50% and a global Reverb send of 40% give that track a 20% reverb share before random variation.

Setting High Cut to Off bypasses its filter when Random is zero. With Random raised, the variation can still introduce high-frequency filtering.

Automatic playback also varies the excerpt, panorama and playback gain independently of the Random control.

### Surface

![Sound surface with a selected recording and chord diagram](bilder/dark/sounds-surface.png)

The Surface page turns a recording into a repeating texture using its spectrum and the pitches of the drone.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Off** / **On** | Starts or stops the sound surface independently of the drone and Samples switches. | Off, On | Off |
| **Remove** | Clears the source assignment. The recording stays in the library. | Action | No recording chosen |
| **Level** | Sets the level of the surface before its filter. | -36 to +12 dB | -6 dB |
| **Tonal** | Blends the spectral shape of the stretched recording with frequency bands around the chord tones and their harmonics. | 0 to 100% | 70% |
| **Stretch** | Slows the movement taken from the recording. At 8x, the source movement runs eight times more slowly. | 1 to 64x | 8x |
| **Width** | Sets the width of the individual frequency bands around the chord tones and harmonics. | 3 to 100 ct | 25 ct |

**Tones of the surface** is a diagram of the pitches used to create the loop. Orange marks chord tones and turquoise marks their harmonics. It is a sketch of the synthesis settings.

The status shows **no recording chosen**, **rendering**, **ready** or **file not readable**.

For the complete procedure, see [Make a sound surface](#make-a-sound-surface).

## 7. EQ

![Equalizer with four bands, live spectrum and filter response](bilder/dark/eq.png)

The equalizer processes the combined stereo signal after reverb. It has four bands in series.

The orange **EQ curve** shows the combined response of the bands. The mint **Live output** trace shows the signal after Gain and output protection.

### EQ bands

| Control | What it does | Range | Default |
|---|---|---|---|
| **Off** / **On** | Bypasses or enables the four EQ bands together. | Off, On | Off |
| **Band 1** to **Band 4** | Selects the filter type for each band. | Eight types, listed below | See table below |
| **Frequency** | Sets the centre or cutoff frequency of the selected type. | 20 to 20000 Hz | Depends on band |
| **Gain** | Boosts or cuts the selected region. Available for Bell and the two shelf types. | -18 to +18 dB | 0 dB |
| **Q** | Sets the width or damping of the filter. Higher values narrow a bell, notch or passband and increase emphasis around a cutoff. | 0.2 to 10 | Depends on band |

The initial band settings are flat.

| Band | Type | Frequency | Gain | Q |
|---|---|---:|---:|---:|
| **Band 1** | Low Shelf | 120 Hz | 0 dB | 0.71 |
| **Band 2** | Bell | 500 Hz | 0 dB | 1 |
| **Band 3** | Bell | 3000 Hz | 0 dB | 1 |
| **Band 4** | High Shelf | 8000 Hz | 0 dB | 0.71 |

### Filter types

| Type | What it does |
|---|---|
| **Off** | Disables this band. |
| **Low Cut** | Reduces frequencies below the cutoff at 12 dB per octave. |
| **Low Shelf** | Raises or lowers the frequencies below the selected region. |
| **Bell** | Raises or lowers a region around Frequency. |
| **Notch** | Rejects a narrow region around Frequency. Q sets its width. |
| **Band Pass** | Passes a region around Frequency and reduces frequencies on either side. |
| **High Shelf** | Raises or lowers the frequencies above the selected region. |
| **High Cut** | Reduces frequencies above the cutoff at 12 dB per octave. |

### Editing the graph

- Drag a band point horizontally to change Frequency.
- Drag vertically to change Gain where the selected type supports it.
- Scroll over a point to adjust Q.
- Double-click a point to reset its Gain to 0 dB.

Disabled bands have no draggable point. Choose a filter type to make the band available again.

### Resonance control

Below the graph are four controls shared with the Smooth tab.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Resonance control** | Sets the amount of dynamic peak reduction. This is the same parameter as Soften. | 0 to 100% | 0% |
| **Off** / **On** | Enables the dynamic peak processor independently of EQ. | Off, On | On |
| **Threshold** | Sets the required prominence of a peak above the surrounding spectrum. | 6 to 36 dB | 16 dB |
| **Smoothness** | Sets how long the detector remembers peaks. | 0 to 100% | 65% |

For the remaining controls and the reduction display, open Smooth.

## 8. Smooth

![Smooth with the sensitivity curve and actual reduction graph](bilder/dark/smooth.png)

Smooth detects narrow peaks in the combined output and applies up to four stereo-linked cuts. It works independently of the EQ switch and processes the signal after EQ.

The detector examines frequencies from 180 Hz to about 9500 Hz. A strong low bass note or a broad region of energy may produce little reduction.

### Resonance control

| Control | What it does | Range | Default |
|---|---|---|---|
| **Off** / **On** | Enables or bypasses Smooth while retaining the other settings. | Off, On | On |
| **Soft** / **Hard** | Soft responds to peaks above nearby frequencies. Hard also considers the input level and uses a steeper reduction ratio. Quiet peaks can pass without reduction in Hard mode. | Soft, Hard | Soft |
| **Soften** | Sets the amount of reduction. Zero disables processing. Above 50%, sustained peaks can receive stronger cuts. | 0 to 100% | 0% |
| **Threshold** | Sets the contrast required between a peak and its surroundings. Lower values catch more peaks. | 6 to 36 dB | 16 dB |
| **Detail** | Sets the width of the dynamic cuts. Higher values make them narrower. | 0 to 100% | 50% |
| **Smoothness** | Sets the time over which the detector learns and remembers peaks. Higher settings retain their influence for longer. | 0 to 100% | 65% |
| **Attack** | Sets how quickly a detected cut takes effect. | 0.02 to 1.5 s | 0.255 s |
| **Release** | Sets how quickly a cut returns towards zero when the peak recedes. | 0.06 to 5 s | 0.86 s |
| **Max. Cut** | Limits the depth of each individual cut. It sets an upper limit, with no minimum reduction. | 1 to 12 dB | 12 dB |

Although the switch starts at On, processing begins only when Soften is above zero.

### Sensitivity

The upper graph combines the mint live output spectrum with an orange sensitivity curve.

Drag a point upwards to lower the detection threshold around its frequency. Drag it downwards to make the detector less sensitive in that region.

| Control | Range | Default |
|---|---|---|
| **230 Hz** | -12 to +12 dB | 0 dB |
| **550 Hz** | -12 to +12 dB | 0 dB |
| **1.30 kHz** | -12 to +12 dB | 0 dB |
| **3.20 kHz** | -12 to +12 dB | 0 dB |
| **8.00 kHz** | -12 to +12 dB | 0 dB |

The frequencies are fixed. The positions of the points change sensitivity between and around them.

Raising a point by 6 dB lowers the local detection threshold by up to 6 dB. The amount of actual reduction depends on the incoming signal and the other controls.

Double-click a point to reset it to zero. **Reset focus** restores all five points to zero.

### Reduction

The lower blue graph shows the combined response of the active cuts. A flat line at zero means no reduction. The readout shows the strongest individual cut and its frequency when a cut is active.

To try Smooth, select Soft and raise Soften to 40%. For a more sensitive comparison, try 100% Soften, 6 dB Threshold and 20% Smoothness. Let the detector run for several seconds, then compare On and Off.

For a fixed cut at a chosen frequency, use a Bell or Notch in EQ.

## 9. Presets

### Factory Drone presets

Open the sound menu in Ambient or the preset menu on the Drone tab.

Filterlabor offers 48 Atlas presets in six groups and 20 Nocturnes presets in four groups. Each uses five layers, at least one stereo pair, an evolving ensemble and a wide reverb with its own decay. The first press of **Start** in a fresh Ambient instrument plays **First Light in the Valley**.

Try **Distant Voices → Between Voices**. Open **Studio → Drone**, edit the Mid layer and try the first XY pad for grain position and length. **Stereo** controls the detuning, LFO phase and width of this layer. Sub keeps a single voice. The granular menu begins with Wave, Far Voices, Rain Glass, Felt Notes, Bowed Air and Bell Swells. The six submenus below them contain the 48 Atlas sources. Each Atlas preset puts its matching source on layer 2. Open that layer with **Edit** and try the first XY pad for position and duration, the second for spread and density. Files and Live Freeze override the built-in choice until you select **Built-in**. Live Freeze captures the most recent 1, 2, 5 or 10 seconds of stereo output. Let the mix play first. The standalone app has no microphone input.

Click the model above the frequency graph or next to **Master** in the layer editor. The eight rows offer 58 settings. The first six cover low pass, band pass, high pass and notch where available. Low Pass Gate links level to brightness. The 6 dB gate has no resonance. Allpass and Phaser use the four slope slots for 4, 6, 8 or 12 stages. In a DAW these slots retain the original slope names. Entering the phase chain or changing stage count takes 360 ms, including 300 ms of silent preparation. Switching just the mode at a fixed stage count takes 60 ms. A dot marks an unavailable combination. The first global XY pad controls cutoff and resonance. The second controls drive and saturation. Linear, Low Pass Gate, Allpass and Phaser have no saturation, so try assigning the Y axis to Width. Use the menus under each pad to change the targets. Double-click a pad to reset the two parameters to their defaults. **Back** or Escape closes the matrix.

| Group | Sounds | Try |
|---|---:|---|
| Half Light | 5 | Clouds over the Lake |
| Night Lines | 5 | Distant Windows |
| Distant Voices | 5 | Rain in the Stairwell |
| Deep Field | 5 | Under the Radio Tower |
| Wave Gardens | 8 | Iris Drift |
| Glass Choirs | 8 | Glass Hymn |
| Twin Horizons | 8 | Slow Twin |
| Velvet Circuits | 8 | Soft Relay |
| Low Orbits | 8 | Dark Current |
| Breath & Bow | 8 | Vowel Mist |

Use **↑ / ↓** in Ambient or on the Drone tab to step through the 68 factory sounds followed by your own presets in natural name order. The list wraps in both directions. The keyboard arrows work when the view has focus. Left and right in Ambient still change the picture. If the current sound has unsaved changes, cancel the switch to keep editing.

Open **☰** in Drone or **Manage presets** in the sound menu. Search by bank or name. Selecting a row leaves playback alone. Double-click or choose **Edit in Studio** to open the selection. Under **My presets**, edit the name and click **Rename** to change the saved name while retaining your current edits. **Save sound as …** always copies the current sound shown at the bottom of the panel.

Choosing a named factory or user Drone preset starts the drone immediately. **Default** below the factory groups restores the initial values and leaves the playback switch unchanged. Previous projects retain their original preset names and parameters.

### Saving your own Drone presets

1. Set up the drone, filter, reverb and EQ.
2. If you also want to save the recording mixer and track assignments, select **With drone** in Samples.
3. Open Drone and click **Save as …** for a factory sound.
4. Enter a name of up to 48 characters.
5. Press Return or click **OK**.

Press Escape or click **Cancel** to abandon the operation. A red border around the name field indicates that the name is empty or the file could not be saved.

After editing a user preset, the lit **Save** button updates that file directly. Ambient also shows **Save** while a sound is changed. To keep both versions, use **Save sound as …** in the manager and choose a new name. Duplicate names are rejected.

Your presets appear under **User presets**. Each is an XML file in:

`~/Library/Application Support/Filterlabor/Drone-Presets/`

A star after the selected preset name indicates that one or more compared parameter values differ from the stored sound. A missing user preset file also produces a star. Changes to individual track assignments alone may leave the name unmarked.

**Reset** reloads the selected preset. It leaves the drone's playback switch unchanged.

To remove a user preset, open the manager, select its row and choose **Delete**, then confirm with **Delete now**. Only the XML moves to the Trash. Factory presets are read-only.

### The Wandel preset pack

The repository contains a pack of 16 user Drone presets in the folder `presets/wandel-pack/`. Together they cover all parameter groups of a Drone preset. The four presets with linked recordings store category and mixer settings. They contain no track assignments. The presets were designed from their settings and levelled by measurement. A listening review is still pending.

Quit Filterlabor and any hosts running the plugin before installation. Run only one installer at a time and do not edit preset files during installation. To install the pack, double-click `Installieren.command` in that folder. A Terminal window opens and the script copies the presets to `~/Library/Application Support/Filterlabor/Drone-Presets/`. If macOS blocks the downloaded script, check its source first. If you trust the source, use **Open Anyway** in System Settings → Privacy & Security if available.

An existing preset with the same name and different contents is first moved to a new folder under `~/Library/Application Support/Filterlabor/Backups/`, then the new preset is put in its place. An identical file is left alone. The script deletes nothing and needs neither administrator rights nor a network connection. It installs exactly the 16 files of the pack and checks each one as an XML document with the root `DronePreset`. The script rejects symbolic links and non-regular files as sources and destinations. It also checks the Filterlabor, Drone-Presets and Backups folders for symbolic links. Presets installed before an error remain installed. Keep a separate backup of important user presets.

Reopen Filterlabor after installation. The presets appear under **User presets** in the preset menu of the Drone tab. The names are German.

| Presets | What they show |
|---|---|
| **Ebbe**, **Flut** | A journey pair on D. Goldberg bass as Chords against the Cello Suite as Melody, a stored reverb preset against a custom reverb and a custom EQ curve. |
| **Windstille**, **Sturmnacht** | A journey pair on A. Triangle wave and little motion against Swarm, Choir, Ensemble and drone noise. Sturmnacht links thunder recordings. |
| **Erster Frost**, **Tauwetter** | A journey pair on E. Singing bowls with a Shimmer reverb against Breath and Choir. They link ice recordings and underwater recordings. |
| **Morgenchor**, **Abendchor** | A journey pair on F and C. Air as Both against the Prelude in C major as Chords. Abendchor sets Saturation to zero. |
| **Ferne Sender** | Square wave, Swarm and Ensemble with linked shortwave and electromagnetic recordings. |
| **Schwebung 6 Hz (Kopfhörer)** | A binaural sine pair with a difference of 6 Hz. Fat and Reverb mix are zero and EQ is off. |
| **Leinwand**, **Grundierung** | Both set Mid and High to zero and keep Sub, Root and Top active. Upper register is +2. They are intended as starting points for a sound surface. |
| **Wurzelwerk**, **Keimblatt** | Each has three layer levels at or above 60%. Both are intended as starting points for **Mutate**. |
| **Rostige Saite**, **Kesselhaus** | Low saw and square waves with resonance and Fat. These two presets have the highest reported roughness values in the pack. |

To try a journey, select one preset of a pair, open **Drone → Evolve**, choose the other preset as the target and click **Start**.

Sturmnacht, Erster Frost, Tauwetter and Ferne Sender select **With drone** and their own recording categories. The pack contains no recordings. With drone uses eligible CC0 recordings from the selected categories for random playback. Without matching recordings, random tracks stay silent. Existing pinned recordings remain assigned and can still play. The drone itself runs independently of the recording library.

The surface is not part of a preset. To add one to Leinwand or Grundierung, follow [Make a sound surface](#make-a-sound-surface).

The pack's own description, with the measured level, peak and roughness of each preset, is `presets/wandel-pack/LIESMICH.md`. It is written in German with an English summary.

### What a Drone preset stores

| Stored settings | Details |
|---|---|
| Drone generator | Root note, Octave, Tuning, Wave, the five levels and generators, overall Level and all Motion and Sound settings. |
| Ensemble | Basic or Ensemble, Density, Transition and Evolve or Hold. |
| MIDI & FX | Piece selection, Chords / Melody / Both, Cycle, Noise, Noise colour and both binaural settings. |
| Filter | Cutoff, Resonance, Drive, Saturation, output tap and Bass comp. |
| Output | Fat, Colour and Reverb mix. |
| Reverb | Room type, decay, size, pre-delay, diffusion, damping, modulation, width, Shimmer and interval. |
| EQ | All four band settings and the EQ switch. |
| Sample playback mode | Free or With drone. |
| Additional sample settings when saved With drone | Samples switch, Level, Density, Colour, Reverb send, checked categories, all three Mixer strips and the track assignments. |

Pinned recordings on the Sounds tab are stored by category and file name. The preset leaves those audio files in the library.

**Before sharing a user preset or project**, check the layer sources. Live Freeze embeds captured audio from the stereo mix in the saved state. A file loaded into a layer is referenced by its absolute path and must travel separately. Even inactive generators can retain a capture or path. On each layer check Granular, Wavetable and Spectral Freeze. Choose **Built-in** for each source you want to clear, restore the original generator choices and save a separate copy.

### What a Drone preset leaves out

- The drone's start and stop state.
- Output Gain and the Fast / Fine / Precise setting.
- Played-note oscillators, Keytracking, Env Amount, both envelopes and the Lab cutoff LFO.
- FX Input switch and input level.
- Reverb Hold.
- All Smooth settings, including the shared Resonance control on EQ.
- Drone follows.
- Surface source file, playback switch and all four Surface controls.
- The contents of an imported MIDI file. The preset can select Custom MIDI file, but the project holds the imported music.
- Sample mixer settings and track assignments when saved in Free mode.
- Download licence, random download target, library files and favourites.
- Evolution and Mutation settings, progress and undo history.
- Ambient pictures, view settings, window size, language and theme.

A project stores more information than a Drone preset. Save the project when you want to restore the complete setup.

When preset recall changes With drone to Free, Filterlabor switches Samples off to prevent linked recordings from continuing independently.

### Reverb presets

The Reverb menu offers **Default** and 17 spaces.

| | | |
|---|---|---|
| Small Room | Wooden Room | Bright Plate |
| Dark Plate | Concert Hall | Large Hall |
| Cathedral | Space | Fog |
| Endless | Octave Shimmer | Fifth Shimmer |
| Ice Cave | Abyss | Light Hall |
| Quiet Vault | Fine Plate | |

Selecting a space sets the reverb controls except Reverb mix and Hold. If Reverb mix is zero, selecting a space raises it to 40%. An existing nonzero mix stays unchanged.

There is no separate stored reverb preset selection. Filterlabor compares the current controls with the available spaces and shows the matching name. If none matches, the menu reads **Custom space**.

### EQ presets

The EQ menu offers **Default** and 11 curves.

| | | |
|---|---|---|
| Bass Protection | Light Bass | Clear Low Mids |
| Velvet | Airy Edge | Vocal Clarity |
| Evening Light | Old Radio | Gentle Presence |
| Bright Drone | Less Sub | |

Selecting a named curve sets all four bands and switches EQ on. Default restores the initial flat bands and leaves the EQ switch unchanged.

The menu identifies the current curve by comparing the band settings with the available curves. It displays **Custom curve** when no preset matches.

Reverb and EQ presets have no state of their own. Their names are derived from the current controls. To keep a custom space or curve as part of a sound, save a Drone preset or the project.

## 10. Changing the sound over time

### Travel to another preset

1. Start the drone and choose a starting sound.
2. Open **Drone → Evolve**.
3. Under **Evolution**, click **Choose target** and select a factory or user Drone preset.
4. Choose a duration under **Minutes**.
5. Click **Start**.

Selecting the target leaves the current sound in place. Starting the journey leaves the drone's playback switch unchanged.

The settings move in overlapping groups. Each control has its own shorter movement period within its group's time window.

| Group | Part of the journey | Examples |
|---|---|---|
| Room | 0 to 55% | Reverb, Fat, EQ, Air, Sparkle, Smoothness, Unmask and included Samples settings. |
| Layers | 15 to 80% | Layer levels, generators, Wave, Upper register, Level and Ensemble settings. |
| Motion | 25 to 90% | Motion, Tempo, Beating, Drift, Filter motion, Width, noise, Detune and Fade. |
| Harmony | 35 to 65% | Root note, Octave, Tuning, piece selection, mode and Cycle. |
| Filter | 45 to 100% | Cutoff, Resonance, Drive, Saturation, tap and Bass comp. |

Continuous controls move gradually. Choices such as Root note, Tuning and the individual generators switch once if the destination differs.

When Filterlabor detects that you or your host have moved a control, the journey leaves that control alone for the remainder of the journey.

A journey can change the Samples playback mode, categories and mixer settings included in the target. It keeps existing track assignments. A change from With drone to Free switches Samples off.

Binaural, Binaural level, Drone follows and the Surface controls remain unchanged. The surface still follows changes to the shared harmony and filter.

Click **Stop** to finish early and keep the current settings. The drone continues playing. At the end of a completed journey the target becomes the selected preset. A star can remain if some settings differ from the target.

Loading, resetting or saving a Drone preset, loading a project or starting a mutation ends a journey. Selecting a reverb or EQ preset does not end it.

The journey advances with audio processing, including processing while bypassed. The project stores the current settings, target and duration. Reopening the project leaves the journey stopped.

### Create a mutation

1. Open **Drone → Evolve** and find **Mutation**.
2. Choose **Gentle**, **Medium** or **Strong**.
3. Under **Keep**, select the groups you want to protect.
4. Click **Mutate**. Wait while the button displays **working**.
5. Listen to the result. Click **Undo** to return to the preceding setting.

The six Keep switches protect these groups from random changes.

| Keep switch | Protected settings |
|---|---|
| **Key** | Root note, Octave, Tuning, piece, piece mode and Cycle. |
| **Layers** | Wave, layer generators, layer levels and Upper register. |
| **Motion** | Motion, Tempo, Beating, Drift, Filter motion, Width, Noise, Noise colour, Detune, Fade, Ensemble Density and Transition. |
| **Filter** | Cutoff, Resonance, Drive, Bass comp., Saturation and filter tap. |
| **Room** | Reverb preset and Reverb mix. |
| **Colour** | Drone Smoothness, Air, Sparkle, Unmask, Fat, Colour and EQ preset. |

Mutation starts from the current sound. It can use settings from other factory sounds when changing individual choices.

The Basic / Ensemble mode and its Evolve / Hold switch remain in place. Mutation also leaves the drone playback switch, binaural settings, Samples and Surface settings unchanged.

Custom reverb and EQ settings that cannot be represented by the available presets are preserved.

After generating a changed sound, Filterlabor usually spends a few seconds comparing levels before EQ. It adjusts the drone Level and can scale the five layer levels together when the Level control reaches its limit. This can change the layer values even when **Layers** is protected.

Controls that you move while the calculation is running retain their new values.

Undo stores up to 16 mutations. Loading or resetting a Drone preset, loading a project or starting a journey clears the history. Saving a user preset preserves it.

### Make a sound surface

1. Open **Sounds → Browser → Local**.
2. Find a recording and open its **Track** menu.
3. Choose **As surface**. The Surface page opens.
4. Select **On** in the Surface panel.
5. Wait for **ready**, then adjust Level, Tonal, Stretch and Width.

Filterlabor creates a seamless loop of about 40 seconds. It uses up to the first three minutes of the source recording.

At Tonal 0%, the synthesis retains the spectral shape of the stretched recording. It still creates a new signal from that spectrum. At 100%, the energy gathers around the chord tones and their harmonics.

The pitch reference follows Root note, Octave, Tuning and Upper register. The surface uses the Root and three upper layer pitches. When a piece supplies the chords, it uses the root, fifth and octave rather than rebuilding the loop for every chord in the piece.

After a change to the chord or synthesis settings, Filterlabor waits for at least 400 ms without another change before rendering again. The existing loop continues in its previous tuning while the new loop is calculated. The two loops then crossfade over three seconds.

The surface uses the same filter settings as the drone. It also responds to the Lab cutoff LFO. It continues playing when the drone stops.

The project stores the source file path. Keep the recording in its original location. Surface settings are independent of Drone presets, journeys and mutations.

### Let the drone follow recordings

1. Start the drone.
2. Open Sounds and enable Samples.
3. Start a recording or allow automatic playback.
4. Raise **Drone follows**.
5. Watch the small bar below the control and the changing layer levels.

Filterlabor compares the level of the recording mix with its recent history. A new recording fading in or an event such as a louder crack can trigger a response. A steady recording gradually becomes the reference level.

At full response, Mid, High and Top can rise by about 5 dB. Root rises by a smaller amount and Sub stays unchanged. The filter opens by up to 1.5 octaves. The response builds over a fraction of a second and recedes over several seconds.

The change also reaches the shared cutoff of the FX input and sound surface while the drone is sounding. With the drone stopped, new events do not drive those filters.

Fully left switches the response off. Drone presets leave this setting unchanged.

### Ambient pictures and weather

Click **Ambient** in the Studio header.

| Control | What it does | Initial setting |
|---|---|---|
| **Studio** | Returns to the sound controls. | |
| **Start** / **Stop** | Starts or stops the drone. | Stopped |
| Sound menu | Selects a Drone preset. Choosing a named sound starts playback. | Default |
| **Level** | Adjusts the same final Gain as Output, from -36 to +12 dB. Double-click restores its default. | -6 dB in the instrument, 0 dB in FX |
| **Motion** | Enables local animation and recording-driven weather in a built-in single-image scene. | On |
| **Hold image** | Keeps the selected picture when changing sounds. Switching it on stops the slideshow. | Off |
| **Slideshow** | Changes the picture once a minute with eight-second crossfades. Switching it on clears Hold image. | Off |
| **Particles** | Switches between the particle view, which follows the sound of the plugin, and the gallery picture. | On |
| **Dusk** / **Tube** / **Aurora** / **Silver** | Steps through the four colours of the particle view. Shown with the other controls in the single view while Particles is on, in place of Slideshow. | Dusk |
| **Gallery** / **Show scene** | Opens the picture grid or returns to the selected scene. | Single scene |
| **Import** | Adds JPEG or PNG images to the gallery. You can also drop them onto the view. | |
| **‹** / **›** | Moves between pages of six gallery pictures. | |
| **Full screen** / **Windowed** | Switches between the full display and the plugin window. | Windowed |

Double-click the picture to switch full-screen mode. In full screen, the controls begin a 0.6-second fade after the pointer has rested for five seconds, and the pointer disappears when they are hidden. Moving or dragging the pointer brings them back at once. A click, the mouse wheel and the arrow keys bring them back too. Visible controls stay on screen while a mouse button is held, a menu is open, the gallery grid is shown, or a JPEG or PNG file is dragged over the view. In the plugin window the controls always stay.

The left and right arrow keys change scenes or gallery pages. Escape first closes the gallery, then leaves full screen, then returns to Studio.

Each of the 68 factory presets has a matching built-in scene. When Hold image is off, selecting one of these sounds recalls its scene. Choosing a picture manually stops the slideshow.

The project remembers the selected image, Motion, Hold image, Particles and the colours of the particles. A project that holds no choice yet, including one saved with an earlier version, opens Ambient with the particle view. Leaving Ambient stops the slideshow. Imported images remain still.

#### Particles

Unless the project holds another choice, Ambient opens with the particle view. It shows a veil of 320,000 fine glowing grains that the graphics card simulates and draws. The view listens to the final output of the plugin, after Level, between about 30 Hz and 16 kHz. Two things come from elsewhere: events in the recordings and how hard the filter stages and the Fat stage are driven. While the plugin is bypassed the view hears nothing, in Filterlabor FX too, although the input passes through. Click **Particles** to see the gallery picture instead, and again to return. While the particle view shows in the single view and the controls are visible, one more key stands to the left of Particles: it steps through the colours.

The veil is a sheet of fine threads of grains. It can take five figures: a flat cloth, a twisted band, a ring, a shell that is open at both ends and a calyx with five lobes. It does not walk through them by itself. The sound decides when it takes another figure and which one.

While the sound stays what it is, the veil is meant to keep its figure, however long that is (two limits of what the view can take for a change are named below). In silence it settles in the figure it has: a change that had begun is finished, the flow slows down, and no new change begins. A new figure needs a change of the sound that lasts. Its colour (how the energy is spread over the spectrum), its stereo width or its energy has to move clearly away from where it stood when the figure was chosen, and stay there for about four seconds. A few notes of another colour, a beat or a swell do not count, and a sound that moves about a lot by itself has to change more. A sound that only drifts slowly is answered too, but later: the longer a figure has stood, the less the sound has to have moved. A sound that does not move at all never gets another figure.

After a change the veil rests. Right after it nothing moves it again for six seconds, then only a very large change does, and this bar comes down over roughly 15 to 25 seconds, longer after several changes in a short time. The veil also has a short memory of up to four colours: a colour it remembers from the last 24 seconds or so is nothing new, so a sound that swings between two colours is mostly answered once and not at every swing. A sound that comes back after more than about six seconds of silence can be answered once, a few seconds after it is there again (if something holds the veil back for more than about five seconds then, the answer is dropped). A short break counts too: when the sound has been very low for a quarter of a second in all before it is clearly there again, a change counts about 1.6 times as much for the next 15 seconds (fading over the last three), so a new sound after a gap needs to differ less than one that grows out of the old one.

The next figure follows the direction of the change. A wider stereo picture leads towards the cloth, a narrower one towards the band, more energy or a darker colour towards the shell, less energy or mids that come forward towards the ring, a brighter colour towards the calyx. If the veil already stands in that figure, it takes a related one. The veil takes one step at a time along the ways it can walk without folding through itself (the ring and the calyx do not turn into each other directly), and for two minutes it does not go straight back to the figure it has just left. An ordinary change that nothing interrupts takes 11 to 15 seconds.

Two limits of this hearing are known. After a loud moment, the view can take tens of seconds to return to its usual level. The veil corrects for that, but the correction only cancels out where the bands of the spectrum are neither missing nor at their limit. So a long loud passage that is followed by the old sound again can be read as a change of the energy and answered with another figure, most easily with a very narrow sound (a few partials). And a break is counted as the time below a very low level, added up until the sound is clearly there again: several very short dips with a low level between them can count as one break.

A slow flow carries the figure along and draws folds, lobes and tongues out of it. The louder and the lower the sound, the further it is carried, and a strong onset or an event in the recordings adds to that. The reach follows these with a delay: it grows over a second or two and settles over several. Round the closed figures the threads run slowly, a little faster with louder sound and more spectral movement. The spectrum lies across the sheet, and a band that sounds ripples the part where it sits.

Four gestures answer the sound. One of them leads at a time and the others step back to about a third. A gesture takes over once it has stood out clearly for about a second, and one that is only a little stronger than the leading one does not:

- A bass that lasts spans the sheet between few points, to a deep arc.
- Mids that move let folds wander through neighbouring threads.
- An open stereo picture gives the two sides of the sheet depth and lets them move a little apart in time. A mono sound keeps them together.
- A sound that dies away like the tail of a reverb lets the tension go: the sheet goes limp and grains drift out of its outline. This is an estimate from the output of the plugin. The view does not read the reverb for it. It looks for a level that has been falling steadily with the treble going first, and a level that merely drops counts for less. The estimate compares the range below about 160 Hz with the one above about 2 kHz, so it reads low for a sound whose energy sits right at one of these borders.

A single bright partial above about 1.2 kHz that stands out of its neighbours and has just risen can send a narrow light along a few connected threads, with a fine afterglow, at most once in five seconds, and not while the veil is a cloud or stands still after a capture.

The veil comes apart along its threads. Groups of neighbouring threads let go at weak places that wander slowly over the sheet, so a fold can open in its middle while threads on both sides still hold it. The grains that have let go drift off as dust on a slow wind, fade and return to their place. A strong onset that lasts or an event in the recordings lets more of them go within about a second, a lot of treble a little more, and so do a sound that dies away and the middle of a change of figure. They come back over several seconds.

On a very large change of the sound, about one and a half times the basic amount a new figure needs, nearly the whole veil lets go (the patience that lets a figure follow a smaller change after it has stood for long does not count here). It drifts as a loose cloud in which a few threads keep their glow, finds its new figure as a cloud and gathers again, 14 to 18 seconds in all. This is rare on purpose: not in the first 30 seconds, at most once in 100 to 180 seconds, and never for a sound that only returns from silence or for a figure that has merely stood for long.

The two dense figures, the shell and the calyx, open now and then. Two neighbouring folds move apart where the wall of the figure faces the camera, and for some seconds a dark wedge or a narrow gap shows between them: both rims give way, one stays in front and the other moves a little back into the depth. It opens over about five seconds, stays for a few and closes over six or seven. This is done with the threads alone: no grain is hidden and nothing is darkened, the rows beside the opening lie closer and are a little brighter for it. It happens only while there is sound and the figure rests (no change of figure under way, no cloud), at the earliest 38 seconds after the last opening was set off and mostly much later. It begins to close, as softly as it opened, when the veil takes another figure or lets go as a cloud, and after about a second and a half of silence. A capture holds it as it is.

Now and then one to three fine threads leave the outline on one side of the veil. Each stays rooted at both ends, forms a long flat arc over the dark beside the figure, glows a little brighter than the rest and returns after about twenty seconds. The other side stays as it is. The threads belong to the wide shot: they are sent out only while the camera is far and go home when it sets out. Where the tip of an arc would leave the picture the arc is shortened. This is measured on the arc itself with a margin and without the fine ripples: an aim, not a guarantee. Often they come shortly before a dense figure opens or after a cloud has gathered, and sometimes the dark beside the veil simply stays empty.

![The veil as a calyx: two folds have parted, and two threads span out to the lower left](bilder/dark/ambient-veil-en.png)

The picture is a preview render that holds one opening and two threads. In the running view both come and go by themselves.

The camera mostly holds a wide shot that sways very slowly on two motions that never line up to a circle. In the wide shot the figure is fitted to the picture: a figure that would not fit is made a little smaller along the axis where it is too large (each axis for itself, and most readily in depth, where it is missed least) instead of being pressed flat at the rim. The fit is measured on a coarse grid of places, so it is an aim and not a guarantee for every fine ripple. When the sound is calm and the veil has rested, the camera now and then approaches one fold over 13 seconds until single rows of grains show, stays for 8 to 12 seconds and glides back over 13. It does so for the first time after about 55 seconds at the earliest and after that with pauses of at least 90 to 160 seconds. While it approaches it looks for threads in its way on a grid of places and stops in front of those it finds. Silence or a capture sends it back at once, on a shortened way of about five seconds. A change of the sound does so too, with one difference: a close-up that has really arrived is not given up for a short swing of the sound. It then waits to see whether the change lasts: up to five seconds for a change that only just counts and two and a half for a very clear one (and during one visit at most eight seconds in all of unrest that has lasted longer than a second each time), while an approach that has only just begun is broken off after about a second as before. This lets the strongest close-ups stand a few seconds longer without the camera coming near more often. A new figure only begins when the camera is nearly back. Grains in front of the sharp distance are drawn a little larger and softer, grains behind it lose some of their light, and close to a fold both are stronger. In the wide shot the sharp distance wanders slowly through the depth of the figure.

A **Live Freeze** that succeeds can let the veil stand still once. A wave runs out from one place over two and a half seconds and stops the fabric where it passes, the threads stand clear for three and a half seconds, and then the veil lets go over five. Only a capture that has become a material counts: not the click, not a capture that found nothing to take, not a material that a project or a preset brings along, and not **Hold** in the reverb. While the veil stands, an onset, the pointer and a pull on the pad do not move it. A capture is mostly made in the Studio while the veil is not showing. A successful capture remains available to the particle view for 20 seconds after the material is ready. The view must accept it within that time; otherwise it is not shown. Once accepted, it is not replayed when you leave and return or close and open the window, even if the veil has not yet stood still. Several captures in a row give one standing still, not one after the other: a capture that comes while the veil stands or still lets go belongs to that standing still. While the veil is a cloud, the standing still waits until the cloud has gathered.

While the position of the first global XY pad of the filter moves clearly (it travels more than about one and a half per cent of the range a second, both directions taken together), by automation or by the pad, a fold follows the position of the pad through the veil. It fades when the parameters rest. This needs the particle view to be showing: what the pad did while you were in the Studio is not shown afterwards.

| Colours | What you see |
|---|---|
| **Dusk** | Blue and dusty pink. The colours the view starts with. |
| **Tube** | From dark red through orange and amber to warm white, like the glow of old valves. |
| **Aurora** | Blue, teal, green and amber. |
| **Silver** | From a pale, cool blue-white to a warm white. |

The colours tint the grains.

Two more forms of the particle view, a funnel of embers and a dark liquid, are part of the source code and its tests but are switched off in this version. A project that names one of them shows the veil and keeps its saved form value.

| In the sound | In the picture |
|---|---|
| Loudness | Brightness, speed of the flow, how far the flow carries the figure of the veil and how fast its threads run round |
| Below about 160 Hz | How far the flow carries the figure of the veil. When it lasts, the sheet spans to a deep arc |
| About 160 Hz to 2 kHz | Folds that wander through the veil, the swirl of the grains that have let go |
| Above about 2 kHz | Single grains that glint softly, fine ripples, a few more threads letting go |
| A single bright partial above about 1.2 kHz | A light that runs along a few threads |
| A strong new onset | A gentle push outward, more threads letting go and the figure carried further |
| Slow change of the spectrum | Speed of the flow and how fast the threads run round |
| Stereo width | Depth of the two sides of the sheet and how far apart in time they move |
| A lasting change of colour, stereo width or energy | Another figure, and when the change is very large the whole veil as a cloud |
| A sound that dies away with the treble first | The sheet going limp, grains drifting out of its outline |
| A sound that is there, a figure that rests | Now and then two folds of the shell or the calyx part for some seconds, or a few threads span out on one side |
| Events in the recordings | More threads letting go and the figure carried further |
| Hard-driven filter stages and Fat stage | A hotter glow |

The view compares the sound with its own recent loudness, so a quiet preset still moves the picture. It follows a louder sound within a few seconds and adapts to a quieter one gradually over tens of seconds. The adjustment is limited: it lowers a loud sound by at most 12 dB and lifts a quiet one by at most 24 dB. It is a visual adjustment, not a loudness measurement. Silence leaves a dim, slow picture.

On top of that, loudness, the three ranges and each band are read against their own last two to three seconds: each value is multiplied by a factor that is 1 for a sound that stands, grows by about a fifth for every dB of swell and shrinks by about a fifth for every dB of ebb, between 0.15 and 1.6. For the bands the swell is taken from their already limited values, so there the figure per dB is only approximate. For the loudness of a sound that stands at its usual level this means about two thirds of the range, the top after a swell of about 2.5 dB, and little after an ebb of 4 dB or more. The ranges and bands start from their own values, which can be much lower, and a value that is already at the top cannot rise further. While a sound is still rising, the loudness can stay near the top: with the three drone presets measured it did so for the first nine to ten seconds after the start. So the picture can breathe with the beating and the slow swells of a drone whose level hardly changes, and a note that is clearly louder than what came before makes it brighten.

The picture is meant to move calmly. Most of what is heard is eased before it moves the picture. The values that decide where the grains go and how fast the veil flows follow the sound with a delay: after a change in the sound such a value has covered half of the way in about three quarters of a second and nine tenths in about a second and three quarters. The grains then take their own time to follow, and the very first value after the picture starts is taken as it is. The values for the light are eased less. A grain shows half of a change in its glow after roughly half a second when it warms up, and it cools down more slowly.

A slow swell stays visible in the motion, a quick one is weakened: a beating at 0.2 Hz keeps about three quarters of its depth in the motion, one at 1.5 Hz about a twentieth, and a single burst of a tenth of a second moves the veil very little. A rich drone can show a small flutter in its onsets even while it stands. Weak onsets are therefore ignored, and a stronger one counts more the further it stands out.

The three ranges are sums of analysis bands, so their borders are approximate. The sound is analysed once per tick of the view, up to 30 times a second, from the latest stretch of sound, whether a picture is drawn in that tick or not. A very short click between two ticks can be missed, and how far a swell moves the values depends a little on where the ticks fall.

Move the pointer over the view to stir the grains. Dragging pulls harder.

Choosing a picture in the gallery returns to the picture, also when you choose the one that is already selected. Importing a picture does the same. Gallery, the Sound menu, Level, start and stop, and full screen keep working over the particles. Motion, Hold image and Slideshow are hidden, and switching Particles on stops a running slideshow.

The particle view needs a graphics card with Metal. If the picture cannot be drawn, the view returns to the gallery picture and says why. It draws up to 30 pictures per second. The view asks for the size of its area in pixels of the display, on a dense display up to twice its size in points, and draws at most 3.7 million pixels. Sides are rounded down to even numbers and are at least 64 pixels long. A request of 2200 by 1656 pixels, the plugin window at its initial size on a dense display, is drawn point for point. A larger request, such as the largest plugin window on a dense display or a 4K display in full screen, is drawn smaller and scaled, so fine grains look softer there. The graphics card draws only while the particle view is showing: not behind the gallery grid, not in a minimised window and not after leaving Ambient. A window that is completely covered by another one is not detected. The analysis of the sound continues while the gallery grid is open. Leaving Ambient starts giving the graphics card back at once and waits for work that is still running, switching Particles off does so when the picture has faded out. Switching on again before that keeps what is there, after it the view sets the graphics card up again, which takes a moment.

#### Weather from recordings

To see the weather response, enable Samples, play recordings, open a built-in Ambient scene and switch on Motion.

The weather follows the same recording events as Drone follows. It works even when Drone follows is at zero. The strength comes from the combined recording signal. The type comes from the playing track furthest through its fade-in, using the first track in a tie.

| Recording category | Weather |
|---|---|
| Distant thunder | Rain and flashes of light |
| Ice cracking | Frost and glints |
| Shortwave radio, Electromagnetic field | Flickering lights and a moving band |
| Hydrophone, Underwater resonance | Underwater light and particles |
| Geophone, Contact microphone, Metal resonance | Moving dust |
| Abandoned factory, Room tone, Bunker ambience | Changes in the glow around lights |

The visible result depends on the scene. When the recordings fall silent, the additional weather fades and the ordinary scene animation continues.

## 11. Found Sounds

### Where recordings come from

Filterlabor plays recordings from a local library. No field recordings are included with the installation.

You can import your own audio files or download the high-quality OGG previews offered by Freesound. Once stored locally, recordings can play without a network connection.

The online functions require a personal API key.

### Set up downloading

1. Obtain a key at [the Freesound API application page](https://freesound.org/apiv2/apply/).
2. Create a plain-text file named `freesound.key`.
3. Put the key alone in the file.
4. Save the file at `~/Library/Application Support/Filterlabor/freesound.key`.
5. Open **Sounds → Browser → Freesound**, choose a category and click **Search**.

Keep the key private. The key file belongs directly inside the Filterlabor folder, one level above the recording library.

### Choose a licence

The **Licence for new Freesound recordings** switch applies to new online requests.

| Choice | What it includes |
|---|---|
| **CC0 only** | Recordings marked CC0. This is the default. |
| **CC0 and BY** | CC0 recordings and recordings requiring attribution. |
| **All** | Searches without a licence restriction. Results can include recordings restricted to non-commercial use. |

With drone uses CC0 for online searches and random downloads. Switch to Free to choose another licence.

Changing the licence does not change the licence of an existing recording. Manually pinned recordings can play regardless of the automatic CC0 selection.

Check the licence attached to each recording and the service's API terms for your intended use. The library's `Quellen.txt` file records the creator, licence and source address of downloaded recordings.

### Download individual recordings

Choose **Browser → Freesound** and select a destination folder. Enter a keyword or leave the field empty to search by category.

The online search requests recordings between 20 and 120 seconds long. Click **Preview** to listen to up to 15 seconds. Click **Download** to save the OGG preview, then use **Track** to assign it.

Filterlabor recognises previously saved recording identifiers across categories and reuses the existing file.

### Download random recordings

Open **Sources**, check the desired categories and choose a target per folder. Click **Download random sounds**.

Each request adds up to three new recordings per selected folder, subject to availability and the chosen target. The target starts at 100 files per folder. **Unlimited** removes the target.

You can cancel a running request. Recordings already saved remain in the library.

### Use your own recordings

Supported file extensions are `.wav`, `.aif`, `.aiff`, `.flac`, `.ogg` and `.mp3`.

For track playback, use a readable recording at least one second long with a sample rate of at least 8000 Hz. Silent recordings can be rejected.

Drop files on the recording tracks or use **Import file …**. Filterlabor copies external files into a category folder, pins them to the destination tracks and enables Samples. Files already in the library can be assigned directly.

The destination category comes from the track's present recording, the selected Browser folder or an applicable checked source. If none is available, the fallback is Room tone.

You can also place files directly in the category folders. Use Free for automatic playback of personal imports without CC0 metadata. You can always pin them manually.

### Playback and excerpts

Automatic playback chooses a random excerpt of 20 to 45 seconds, or the whole file if it is shorter. The player normally fades each excerpt in and out over 5 to 12 seconds, with shorter fades for short files.

A pinned file loaded directly uses up to its first 120 seconds and loops. Pinning a currently playing random excerpt can keep that excerpt running.

The loader adjusts the playback level of each recording and converts it to the current audio sample rate when necessary.

### Library maintenance

**Show folder** opens:

`~/Library/Application Support/Filterlabor/Fundklaenge/`

**Remove from track** clears a track assignment while keeping the file. **Delete from library …** moves the selected library file to the Trash after confirmation.

**Empty All Downloads** affects verified Freesound downloads in every category, including favourites and pinned downloads. Personal imports remain in place.

Check the file count before confirming. Other projects may depend on the same recordings. Back up the library and credits before clearing it or moving a project to another computer.

## 12. Pieces and MIDI files

### Built-in pieces

Open **Drone → MIDI & FX → Bach piece**.

The menu contains 13 built-in themes and excerpts. Each supplies a melody and a chord sequence adapted for the five drone layers.

| Menu entry | Material |
|---|---|
| **The Art of Fugue, BWV 1080** | Fugue subject |
| **C major, BWV 846 (WTC I)** | Fugue subject |
| **C minor, BWV 847 (WTC I)** | Fugue subject |
| **G minor, BWV 578** | Opening fugue theme |
| **D minor, BWV 565** | Fugue theme |
| **A Musical Offering, BWV 1079** | Royal theme |
| **Passacaglia in C minor, BWV 582** | Bass theme |
| **Air, BWV 1068** | Opening section |
| **Prelude in C major, BWV 846** | Right-hand line from the opening bars |
| **Cello Suite No. 1, BWV 1007** | Opening of the prelude |
| **Bourrée in E minor, BWV 996** | First section |
| **Goldberg bass, BWV 988** | Eight bass notes |
| **C sharp minor, BWV 849 (WTC I)** | Fugue subject and continuation |

Choose how the piece guides the drone.

| Control | Behaviour |
|---|---|
| **Chords** | The piece supplies the harmony for the layers. |
| **Melody** | The lower three layers keep their selected tuning. High follows the melody and Top plays it an octave higher. |
| **Both** | The piece supplies the harmony and High carries its melody. |

**Root note** transposes the material. **Cycle** sets the full repeat period independently of the Motion page's Tempo control.

A running note counter appears beside Bach piece. Choose **Off** to return to the static Tuning or Ensemble movement.

### Import a MIDI file

1. Click **MIDI ...** and choose a `.mid` or `.midi` file. Alternatively, drop it onto the plugin window.
2. Check the temporary message beside Bach piece. It shows the estimated key and the number of melody notes and chords.
3. Choose Chords, Melody or Both.
4. Adjust Root note and Cycle.
5. Start the drone if it is stopped.

A successful import selects the custom entry and displays the file name. The initial Cycle is the duration of the file at its original tempo, limited to 8 to 600 seconds.

Filterlabor extracts a melody and harmony from the MIDI notes. It follows the highest sounding voice at note onsets, extends notes across short rests, estimates the key and selects a matching chord for each quarter note. It ignores channel 10.

The result follows the drone's generators and tuning system. The original MIDI instruments, track sounds and performance controllers are not reproduced.

Import limits are 16 MiB per file, 200000 source notes across all tracks, 20000 quarter notes of material and up to 4096 extracted melody entries and 4096 chord entries. Long material can be shortened. The import message identifies truncation of the extracted entries.

The project stores the extracted music. Loading another MIDI file replaces the current custom piece. A user Drone preset stores the custom selection without embedding the imported music.

## 13. Filterlabor FX

![Filterlabor FX with its stereo input controls and input meter](bilder/dark/fx.png)

Filterlabor FX is the stereo audio effect. Insert it on an audio track and open Lab. The **FX** mark appears beside the title, and the first row of **Filter A · Transistor ladder** contains the input controls.

| Control | What it does | Range | Default |
|---|---|---|---|
| **Input**, **Off** / **On** | Enables the external stereo input. Off removes the incoming audio while leaving the internal generators available. | Off, On | On |
| **Input** level slider | Adjusts the input level before the ladder filter. | -24 to +24 dB | 0 dB |
| **Gain** | Adjusts the final combined output. | -36 to +12 dB | 0 dB |

The input switch is separate from host bypass. Turning Input off does not pass the dry input through.

### Which controls affect the input?

| Controls | Effect on incoming audio |
|---|---|
| Cutoff, Resonance, Drive, Saturation, Bass comp., filter tap and calculation setting | Control the input's stereo ladder filters. |
| Lab Rate and Depth | Apply sine modulation to the input cutoff. |
| Drone Motion, Tempo, Filter motion and Width | Move the filter settings even when the five drone layers are stopped. |
| Drone follows | Can open the shared cutoff in response to recordings while the drone is sounding. |
| Fat and Colour | Process the signal after the filter. |
| Reverb and Reverb mix | Set the shared space and the input's direct-to-reverb balance. |
| EQ, Smooth and Gain | Process the combined output. |
| Oscillators, Keytracking, Env Amount and both envelopes | Affect played notes only. |
| Drone layer levels, generators, tuning and piece settings | Control the generated drone. They do not transpose the incoming audio. |
| Samples controls | Control the separate recording tracks. |

The external input and drone have separate filter states. They share filter settings. The sound surface joins the external input before the input's stereo filter pair.

To use FX as a stationary filter, stop the drone, turn Samples and Surface off, set Filter motion and Width to zero, set Motion to zero and leave the Lab LFO Depth at zero.

You can mix in the drone, recordings, surface and played notes. The effect accepts MIDI when the host routes it to the effect.

### Latency and bypass

Filterlabor FX reports four samples of latency. The instrument reports two samples.

Host bypass normally crossfades over 10 ms. During bypass, FX passes the input delayed by its reported latency. The instrument falls silent.

The effect requires a stereo input and stereo output. There is no mono input and no overall dry/wet control for mixing unfiltered input with the processed signal. Reverb mix controls only the reverb balance.

The instrument has no external audio input. Its internal Input parameters have no effect and are hidden.

## 14. Files and folders

Filterlabor stores its user data under `~/Library/Application Support/Filterlabor/`.

The paths in the following table are relative to that folder.

| File or folder | Contents |
|---|---|
| `ui-language.txt` | Shared language preference. |
| `ui-theme.txt` | Shared light or dark theme preference. |
| `Drone-Presets/` | User Drone presets, one XML file per preset. |
| `freesound.key` | Your personal API key for online searches and downloads. |
| `Fundklaenge/` | Local recording library. |
| `Fundklaenge/Quellen.txt` | Credits, licences and source addresses for downloaded recordings. |
| `Fundklaenge/<category>/fs<ID>.ogg` | Downloaded OGG previews. |
| `Fundklaenge/<category>/quellen.json` | Recording metadata for the category. |
| `Fundklaenge/<category>/.favoriten.json` | The category's list of starred recordings. This file is hidden. |
| `Fundklaenge/<category>/` | Imported audio files as well as downloaded recordings. |
| `Bilder/` | Personal JPEG and PNG images copied into the Ambient gallery. |

### Recording categories on disk

| Sources label | Folder inside `Fundklaenge/` |
|---|---|
| Hydrophone | `hydrophone/` |
| Geophone | `geophone/` |
| Electromagnetic field | `electromagnetic-field/` |
| Contact microphone | `contact-microphone/` |
| Abandoned factory | `abandoned-factory/` |
| Room tone | `room-tone/` |
| Shortwave radio | `shortwave-radio/` |
| Metal resonance | `metal-resonance/` |
| Ice cracking | `ice-cracking/` |
| Distant thunder | `distant-thunder/` |
| Bunker ambience | `bunker-ambience/` |
| Underwater resonance | `underwater-resonance/` |

The project holds the current parameter settings, selected presets, track assignments, imported MIDI data, surface source path and view settings.

Recordings and personal images remain separate files. When moving a project, copy the required library folders and user presets as well. A surface uses an absolute file path and may need to be assigned again on another computer.

## 15. Limits and known issues

Since version 1.1.2 the original granular material indices 0 to 5 are retained in projects and XML. The material parameter now has 54 positions. Check any host automation recorded for **Granular Material** in 1.1.0, as normalized lane values may resolve to a different position.

### Filter and generators

- At high resonance, self-oscillation can fall slightly below the displayed cutoff. The size of the difference depends on feedback.
- Strong Drive can leave substantial low-frequency energy in the output. Watch Peak and Guard when adjusting it.
- The triangle oscillator can produce aliasing at high pitches and under strong nonlinear processing.
- Played notes smooth Resonance and Bass comp. over a few milliseconds. Rapid Drive changes can still produce abrupt level changes.
- The response graph and Unmask limit feedback to 3.9 for the transistor ladder and OTA cascade, each using its own feedback range. The audio path can still self-oscillate. With Input enabled, Filterlabor FX reports an infinite tail if resonance, including Motion, can reach the OTA oscillation threshold.
- Compare levels when changing models. At high resonance a Diode Ladder with little bass compensation can be quieter than the transistor ladder. A Low Pass Gate gets quieter as you lower Cutoff. The two notch models can also differ in level.
- Motion at zero still leaves a small amount of variation. Use Hold to pause Ensemble changes.
- The independent zero positions of Fade and Sparkle are very close to linked. Automation moving out of linked can jump from the linked value to almost zero.
- There are no separate Solo and Mute buttons for the drone layers. Use their level sliders.

### Presets and automation

- A preset changes a number of controls in succession. A change during playback can briefly combine old and new settings.
- Evolution sends parameter changes to the host. Its interaction with existing automation and automation recording depends on the host. Check the result before recording an important pass.
- A journey only advances while the host processes audio. Its control updates also depend on the interface processing being available.
- Mutation level matching is approximate. An imported custom MIDI piece is omitted from the background level measurement.
- A project reload during a running journey can interfere with changes already in progress. Stop the journey before replacing a project state when exact recall matters.

### Recordings and export

- Automatic selection is random. The recording loader works in real time, so a fast offline export can start an excerpt late. For a repeatable recording arrangement, pin the required files and check the exported result.
- Multiple instances share the recording library and its metadata. Avoid simultaneous downloads or library cleanup from different instances.
- Missing or moved recordings can leave pinned tracks or a surface silent.
- Closing an instance during a library operation can take several seconds.
- Very large MIDI imports can temporarily block the interface. An estimated key or chord can be ambiguous, especially with sparse music.

### Surface and pictures

- The surface keeps decoded audio in memory while it is active. At high sample rates, long recordings can use substantial memory. Rendering a replacement loop temporarily uses additional memory.
- A surface source must be a readable regular audio file of at most 2 GiB, with one to eight channels and a sample rate from 8000 to 384000 Hz. Only the first two channels are used. A mono file supplies both channels.
- The surface uses up to three minutes of source audio. Its loop length is approximately 40 seconds and varies slightly with sample rate.
- After switching Surface off, the decoded source is released after a delay. The finished loop can remain in memory for the next start.
- Ambient image import accepts JPEG and PNG files up to 64 MiB each. Imported pictures have no animation or recording-driven weather.
- Some weather effects are more visible in some built-in scenes than in others.

### Host behaviour

- Bypass ends held notes and clears the reverb. A key held through bypass needs another note-on to sound again.
- In FX, filter settings changed during bypass can take a short time to reach the new values after bypass is released.
- With a running drone, independent Samples playback, an active surface, frozen reverb or a self-oscillating input filter, the plugin can report an unlimited tail. Stop these sources when you need a finite export.
- Host support for resizing, keyboard focus, MIDI routing to the effect and plugin automation can vary.
- After updating from a version with fewer parameters, rescan the plugins in your host if the new controls are missing.
