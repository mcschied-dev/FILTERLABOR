#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include "BachFugues.h"
#include "MidiFugue.h"
#include "FilterSlot.h"
#include "Oscillator.h"
#include "DroneSources.h"
#include "DroneEnsemble.h"
#include "LayerGenerator.h"

/** Parameters of the drone generator, set once per block. */
struct DroneParams
{
    bool  on = false;
    int   rootMidi = 38;                // Root note as MIDI note
    int   mood = 1;                     // Index in DroneEngine::moods
    int   wave = 0;                     // Oscillator::Wave
    float move = 0.5f;                  // Motion controls the rate and depth of all random walks.
    float tempo = 1.0f;                 // Random walk rate multiplier relative to Motion
    float driftCents = 8.0f;            // Tone drift
    float beat = 1.0f;                  // Beat: factor on the detuning of the two oscillators of a layer
    float filterMoveOct = 1.0f;         // How far the cutoff goes
    float width = 0.7f;                 // Stereo width, 0..1
    float noise = 0.15f;                // Noise layer
    float noiseColorHz = 800.0f;
    float levelGain = 0.35f;
    std::array<float, 5> layer { 0.8f, 0.7f, 0.5f, 0.35f, 0.2f };
    std::array<int, 5> source { 0, 0, 0, 0, 0 };    // Generator per layer (drone::Source)

    // The fugue supplies the melody and chords.
    int   fugue = 0;                    // 0 = off, bach::userChoice (8) = custom MIDI, else a built-in piece, see bach::fugue
    int   fugueMode = bach::both;       // bach::Mode: chords, melody or both
    float fugueCycle = 60.0f;           // Seconds for a run through the theme

    // Binaural beat: pure sine pair, left and right ear apart around binauralHz
    float binauralHz = 0.0f;            // Difference of the two ears in Hz, below 0.5 = off
    float binauralGain = 0.063f;        // Amplitude per ear (approximately -24 dB)

    // Taken over from filter A
    float cutoffHz = 1200.0f, resonance = 0.3f, driveGain = 1.0f, bassComp = 0.5f;
    int   slope = 3, iterations = 2, model = 0, type = 0;
    float saturation = 1.0f;            // Saturation of the ladder 0..1 (1=as before, 0=linear, see LadderFilter.h)

    // lighter and airier (all three at 0: as before)
    int   lift = 0;                     // Location: Middle, High and Air by as many octaves higher (0 to 2)
    float smooth = 0.0f;                // Smooth 0..1: deep layers lose their high partials (see drone::smoothCutoff)
    float air = 0.0f;                   // Air 0..1: Level of the air layer (AirLayer.h, it runs behind Fat stage and down-clocking)

    // generator decoupled (basic position: as before)
    float thin = 0.0f;                  // Unmask 0..1 attenuates partials that clash across layers.
    float detune = 1.0f;                // Detuning 0..1: fixed detuning of the partials and own drift of the swarm voices
    float fading = -1.0f;               // Fade 0..3 sets the partial envelope rate. Negative values follow Beating.
    float airLines = -1.0f;             // Sparkle 0..1: soft noise band, negative = follows the air

    // Effect: external audio runs through its own pair of ladders with the same migrating cutoff (see process)
    float inputGain = 0.0f;             // Level of the input as a factor, 0 = no input
    float inputLfoHz = 2.0f;            // LFO on the cutoff, only for the input
    float inputLfoOct = 0.0f;
    drone::EnsembleParams ensemble;

    // Response to the Found Sounds, 0..1 (control times found::Follower): lifts the upper layers by up to 5 dB and
    // opens the cutoff by up to 1.5 octaves. 0 = as before.
    float respond = 0.0f;

    // Sound surface: set by the caller while the pad sounds or is about to (see process). It opens the input path.
    bool padActive = false;
    std::array<drone::GeneratorParams, 5> generators {};
    int oversampling = 4;
};

/**
    Five sustained layers and noise feed the transistor ladder without a held key. DroneSources.h supplies
    oscillator pairs, seven-voice swarms and partial banks. Independent random walks with periods of half a
    minute to several minutes drive the modulation. A Bach fugue can replace the fixed tuning with a
    melody, chords or both.

    The optional binaural pair bypasses the filter. Send equal-level sine waves at carrier - d/2 to the
    left ear and carrier + d/2 to the right. Headphones keep the channels separate so the listener
    perceives a beat at d Hz. See tests/drone_test.cpp.
*/
class DroneEngine
{
public:
    static constexpr int numLayers = 5;
    static constexpr int numMoods = 12;

    /** intervals of the five layers in semitones above the root tone. */
    static const std::array<int, numLayers>& mood (int index) noexcept
    {
        static const std::array<std::array<int, numLayers>, numMoods> table {{
            {{ -12, 0, 0, 12, 24 }},     // fundamental
            {{ -12, 0, 7, 12, 19 }},     // Quints
            {{ -12, 0, 7, 15, 19 }},     // Minor
            {{ -12, 0, 7, 16, 19 }},     // Major
            {{ -12, 0, 7, 14, 19 }},     // Sus2
            {{ -12, 0, 7, 17, 24 }},     // Sus4
            {{ -12, 0, 1, 7, 13 }},      // Dark (small second as friction)
            {{ -12, 0, 7, 10, 15 }},     // Minor 7
            {{ -12, 0, 7, 11, 16 }},     // Major seventh
            {{ -12, 0, 7, 10, 16 }},     // Dominant 7
            {{ -12, 0, 6, 9, 15 }},      // Diminished
            {{ -12, 0, 7, 14, 16 }},     // Major add9
        }};
        return table[(size_t) (index < 0 ? 0 : (index >= numMoods ? numMoods - 1 : index))];
    }

    /**
        Carrier frequency of the binaural pair: the root tone, placed in the octave from 190 to 380 Hz. Under about
        1000 Hz you can hear the beat, most clearly at a few hundred Hertz.
    */
    static double binauralCarrierHz (int rootMidi) noexcept
    {
        double f = 440.0 * std::pow (2.0, (double) (rootMidi - 69) / 12.0);
        while (f < 190.0)   f *= 2.0;
        while (f >= 380.0)  f *= 0.5;
        return f;
    }

    /** Name of the band in which the difference lies (division as in the EEG). */
    static const char* binauralBand (float hz) noexcept
    {
        return hz < 0.5f ? "" : (hz < 4.0f ? "Delta" : (hz < 8.0f ? "Theta" : (hz < 13.0f ? "Alpha" : (hz < 30.0f ? "Beta" : "Gamma"))));
    }

    void prepare (double sampleRate, uint32_t seed = 0x9E3779B9u) noexcept
    {
        (void) drone::grainReels();
        (void) drone::atlas::library(); // construct outside the audio callback
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        rng = seed ? seed : 1u;
        ensemble.prepare (rng ^ 0xB743D5E9u);
        textureSeed = rng ^ 0x6CB94E13u;
        if (textureSeed == 0) textureSeed = 1u;
        swell.start (5.7f, textureSeed);
        gust.start (1.3f, textureSeed);

        const float periods[numWanderers] = {
            37.0f, 41.0f, 47.0f, 59.0f, 67.0f,          // Level per layer
            53.0f, 61.0f, 71.0f, 79.0f, 97.0f,          // Pitch per layer
            73.0f, 83.0f, 101.0f, 107.0f, 127.0f,       // Panorama per layer
            89.0f, 113.0f, 43.0f, 131.0f                // Cutoff, resonance, noise color, noise level
        };
        for (int i = 0; i < numWanderers; ++i)
            wander[i].start (periods[i], rng);

        for (auto& l : layers)
        {
            l.a.setPhase (uniform());
            l.b.setPhase (uniform());
            l.gain = l.panL = l.panR = 0.0f;
            l.lpL = l.lpR = {};
            l.lpOn = false;
            l.thin = l.thinTarget = 1.0f;
            l.plainGain = 0.0f;
        }
        thinCoeff = (float) (1.0 - std::exp (-(double) controlInterval / (0.3 * sr)));
        thinEvery = (int) (0.010 * sr / (double) controlInterval + 0.5);
        if (thinEvery < 1) thinEvery = 1;
        thinCounter = 0;
        thinActive = thinDirty = false;
        thinDepthNow.store (0.0f, std::memory_order_relaxed);

        // Independent random generators preserve the original noise and modulation sequences.
        auto scramble = [] (uint32_t x) { x ^= x >> 16; x *= 0x85ebca6bu; x ^= x >> 13; x *= 0xc2b2ae35u; x ^= x >> 16; return x ? x : 1u; };
        uint32_t index = 0;
        for (auto& l : layers)
        {
            l.bank.prepare (scramble (rng + 0x9E3779B9u * ++index));
            l.swarm.prepare (scramble (rng + 0x9E3779B9u * ++index));
            l.index = (size_t) (&l - layers.data());
            l.source = -1;
            l.balance = l.balanceTarget = .5f;
            l.pulse = 0;
            l.pair.clear();
        }
        noiseGain = 0.0f;
        target = Targets();
        for (auto& f : filter) f.prepare (sr);
        for (auto& s : svf) s = {};
        dc[0] = dc[1] = 0.0;
        dcCoeff  = 1.0 - std::exp (-6.283185307179586 * 12.0 / sr);
        smooth   = (float) (1.0 - std::exp (-1.0 / (0.050 * sr)));
        glide    = 1.0 - std::exp (-(double) controlInterval / (1.5 * sr));      // fundamental change over approximately 1.5 seconds
        legato   = 1.0 - std::exp (-(double) controlInterval / (0.025 * sr));    // Glide between notes without clicks.
        fuguePos = 0.0;
        fugueChoice = 0;
        binPhase[0] = binPhase[1] = 0.0;
        binCarrier = -1.0;
        binDelta = 0.0;
        binGain = 0.0f;
        binGlide = 1.0 - std::exp (-(double) controlInterval / (0.2 * sr));
        fade = 0.0f;
        respondNow = 0.0f;
        root = -1.0;
        cutoffOct[0] = cutoffOct[1] = -1.0;
        kNow = inNow = outNow = inOutNow = -1.0;
        satNow = 1.0;
        for (auto& f : filterIn) f.prepare (sr);
        dcIn[0] = dcIn[1] = 0.0;
        inputNow = inputGate = 0.0f;
        fresh = true;
        inputSat.fill (0.0f);
        lfoPhase = 0.0;
        airSum = 0.0;
        airFollow = 0.0f;
        airUp   = (float) (1.0 - std::exp (-(double) controlInterval / (0.5 * sr)));
        airDown = (float) (1.0 - std::exp (-(double) controlInterval / (2.5 * sr)));
        airFast = (float) (1.0 - std::exp (-(double) controlInterval / (0.3 * sr)));
        counter = 0;
    }

    bool isSilent() const noexcept      { return fade <= 0.0f; }

    ~DroneEngine()
    {
        delete userCurrent;
        delete userIncoming.exchange (nullptr);
        delete userRetired.exchange (nullptr);
    }

    /**
        The fugue then belongs to the drone. An empty fugue removes the previous one. Handed over without
        lock: the audio thread picks up the new one and covers the old one, is deleted only here and in the
        destructor.
    */
    void offerUserFugue (bach::UserFugue* next) noexcept
    {
        delete userIncoming.exchange (next, std::memory_order_acq_rel);     // Replace any pending fugue.
        delete userRetired.exchange (nullptr, std::memory_order_acq_rel);
    }

    /**
        Mix the drone into both channels. With inL, inR and positive p.inputGain, process the external
        signal through a second pair of ladders sharing cutoff, motion, width, resonance, drive, tap and
        bass compensation. Mix the signals after filtering. Filter motion continues even with the drone
        layers off. A small input sees unity gain at zero resonance, 0 dB drive and full cutoff. Input
        buffers must not alias left or right.

        padL, padR carry the sound surface at the engine's rate, already scaled by the caller. It is added to
        the effect input in front of the same ladder pair (x = in * inputLevel + pad), so one pair filters
        both; without an effect input the pad alone feeds it. p.padActive opens the gate of the input path
        like a positive input gain. Once neither is active, the gate fades and the path rests as before.
        Without pad buffers, or with padActive false and a closed gate, the result is bit-exact as without
        them. Pad buffers must not alias left or right.
    */
    void process (float* left, float* right, int numSamples, const DroneParams& p,
                  const float* inL = nullptr, const float* inR = nullptr,
                  const float* padL = nullptr, const float* padR = nullptr) noexcept
    {
        // Pick up a new fugue once there is room to retire the previous one.
        if (userRetired.load (std::memory_order_acquire) == nullptr)
            if (auto* next = userIncoming.exchange (nullptr, std::memory_order_acq_rel))
            {
                userRetired.store (userCurrent, std::memory_order_release);
                userCurrent = next;
                userView = next->view();
                if (fugueChoice == bach::userChoice)
                    fuguePos = 0.0;
            }

        const bool hasInput = inL != nullptr && inR != nullptr;
        const float inputTarget = hasInput ? clamp (p.inputGain, 0.0f, 16.0f) : 0.0f;
        const bool hasPad = padL != nullptr && padR != nullptr;
        const bool padOn = hasPad && p.padActive;
        const float gateTarget = inputTarget > 0.0f || padOn ? 1.0f : 0.0f;    // the input or the pad opens the gate
        if (fresh)
        {
            // first block after preparation: input without start-up, otherwise the first stop is missing
            inputNow = inputTarget;
            inputGate = gateTarget;
            fresh = false;
        }
        const bool inputRuns = (hasInput || hasPad) && (gateTarget > 0.0f || inputGate > 1.0e-5f);
        const bool padRuns = hasPad && inputRuns;
        if (! inputRuns && (inputNow != 0.0f || inputGate != 0.0f))
        {
            inputNow = inputGate = 0.0f;    // Reset the input path once it has faded out.
            inputSat.fill (0.0f);
            for (auto& f : filterIn) f.reset();
            dcIn[0] = dcIn[1] = 0.0;
        }

        if (! p.on && fade <= 0.0f && ! inputRuns)
        {
            for (auto& m : layerNow) m.store (0.0f, std::memory_order_relaxed);
            fugueNoteNow.store (0, std::memory_order_relaxed);
            cutoffNow.store (0.0f, std::memory_order_relaxed);
            for (auto& meter : layerMeters) meter.active.store (0, std::memory_order_relaxed);
            thinRest();                     // nothing sounds: no lowering remains for the next start
            fuguePos = 0.0;                 // Restart the subject on the next note.
            airFollow *= (float) std::exp (-(double) numSamples / (0.3 * sr));
            if (airFollow < 1.0e-7f) airFollow = 0.0f;
            airSum = 0.0;
            return;
        }

        const float fadeStep = (float) (1.0 / (4.0 * sr));          // 4 seconds in and out

        // Resonance, drive and level run smoothly to their target values (preset change without jump) the greatest
        // feedback depends on saturation: linear it remains far below self-oscillation
        const double satTarget = (double) clamp (p.saturation, 0.0f, 1.0f);
        const double kTarget = LadderFilter::maxFeedback (satTarget) * (double) clamp (p.resonance * (1.0f + 0.25f * p.move * target.res), 0.0f, 1.0f);
        const double resFraction = kTarget / LadderFilter::maxFeedback (satTarget);      // Resonance and movement, 0..1
        const double inTarget = 0.50 * (double) p.driveGain * (1.0 + (double) p.bassComp * kTarget);
        const double dryTarget = 0.5 * (double) p.driveGain;
        const double outTarget = 3.0 * (double) p.levelGain / std::sqrt ((double) (p.driveGain > 1.0f ? p.driveGain : 1.0f));
        const double inOutTarget = 2.0 / std::sqrt ((double) (p.driveGain > 1.0f ? p.driveGain : 1.0f));     // Input fades in over 0.5 s and out over 2 s.
        if (kNow < 0.0)
        {
            kNow = kTarget;  inNow = inTarget;  outNow = outTarget;  inOutNow = inOutTarget;
            satNow = satTarget;
            dryNow = dryTarget;
            satCoupled = false;
            bassNow = (double) p.bassComp;
            for (auto& f : filter)   f.ladderFilter().setSaturation (satNow);
            for (auto& f : filterIn) f.ladderFilter().setSaturation (satNow);
        }
        const auto cell = fmodel::nearest (p.model, p.type, p.slope);
        for (auto* pair : { &filter, &filterIn })
            for (auto& slot : *pair)
            {
                slot.setIterations (p.iterations);
                slot.select (cell.model, cell.type, cell.slope);
            }
        const bool legacy = cell.model == fmodel::ladder && cell.type == fmodel::lowPass;
        const bool needRaw = ! legacy || filter[0].fading() || filterIn[0].fading();

        // without running drone (only input) the layers are silent, the filter of the drone rests
        const bool voices = p.on || fade > 0.0f;
        sounding = voices;
        const double lfoDepth = (double) clamp (p.inputLfoOct, 0.0f, 6.0f);
        const double lfoInc = (double) clamp (p.inputLfoHz, 0.0f, 100.0f) / sr;

        for (int i = 0; i < numSamples; ++i)
        {
            if (counter <= 0)
            {
                // Level of layers behind the filter, for the air layer: increases in 0.5 s, precipitates in 2.5 s
                const float now = (float) std::sqrt (airSum / (2.0 * (double) controlInterval));
                airSum = 0.0;
                // If the drone is off (only the input is still running), it quickly fades: the air hangs alone on the
                // drone
                airFollow += (now > airFollow ? airUp : (voices ? airDown : airFast)) * (now - airFollow);
                if (! voices && airFollow < 1.0e-7f)
                    airFollow = 0.0f;

                control (p);
                counter = controlInterval;
            }
            --counter;

            fade = clamp (fade + (p.on ? fadeStep : -fadeStep), 0.0f, 1.0f);

            // Layers
            float l = 0.0f, r = 0.0f;
            if (voices)
            for (auto& layer : layers)
            {
                layer.gain += smooth * (layer.gainTarget - layer.gain);
                layer.panL += smooth * (layer.panLTarget - layer.panL);
                layer.panR += smooth * (layer.panRTarget - layer.panR);

                float voiceL = 0, voiceR = 0;
                auto& pair = layer.pair;
                if (layer.source == drone::classic)
                {
                    layer.balance += smooth * (layer.balanceTarget - layer.balance);
                    auto render = [&] (LayerVoice& voice, float& leftOut, float& rightOut)
                    {
                        const float a = voice.a.next (layer.wave) * layer.gain * (2 - 2 * layer.balance);
                        const float b = voice.b.next (layer.wave) * layer.gain * (2 * layer.balance);
                        leftOut = layer.panL * (a + layer.cross * b);
                        rightOut = layer.panR * (b + layer.cross * a);
                    };
                    render (layer, voiceL, voiceR);
                    if (pair.active)
                    {
                        float unused, other;
                        render (pair.right, unused, other);
                        pair.process (voiceL, voiceR, other, smooth);
                    }
                }
                else
                {
                    auto render = [&] (LayerVoice& voice, float& leftOut, float& rightOut)
                    {
                        if (layer.source == drone::swarm) voice.swarm.render (leftOut, rightOut, layer.wave);
                        else if (layer.source >= drone::granular) voice.generator.render (leftOut, rightOut, p.generators[layer.index]);
                        else voice.bank.render (leftOut, rightOut);
                    };
                    render (layer, voiceL, voiceR);
                    if (pair.active)
                    {
                        float unused = 0, other = 0;
                        render (pair.right, unused, other);
                        pair.process (voiceL, voiceR, other, smooth);
                    }
                }
                if (layer.lpOn)
                {
                    voiceL = layer.lpL.lowpass (voiceL, layer.lpG, 0.7071f);
                    voiceR = layer.lpR.lowpass (voiceR, layer.lpG, 0.7071f);
                }
                const float gain = layer.source == drone::classic ? 1 : layer.gain;
                l += gain * voiceL;
                r += gain * voiceR;
            }

            // Noise layer through a bandpass
            if (voices)
            {
                noiseGain += smooth * (target.noiseGain - noiseGain);
                l += noiseGain * svf[0].bandpass (white(), svfG, 0.7f);
                r += noiseGain * svf[1].bandpass (white(), svfG, 0.7f);
            }

            if (satNow != satTarget)
            {
                if (! satCoupled)
                {
                    // The saturation moves for the first time: from now on, the feedback depends on the current
                    // saturation and on a specially smoothed part of the resonance (see below).
                    satCoupled = true;
                    resNow = kNow / LadderFilter::maxFeedback (satNow);
                }
                // Saturation and feedback run together on their target (the same smoothing), at the end exactly to
                // the value latching only at the target. Near zero is the characteristic curve tanh(sqrt(s) v) /
                // sqrt(s) at a high level still crooked (at s = 1e-5 and level 400, the slope is at 0.64): a jump
                // from there to linear was a loud pulse, half a second after turning (finding P0 of Codex on
                // 14.12.2026).
                // It starts up from near zero flat (LadderFilter::saturationStep).
                satNow = LadderFilter::saturationStep (satNow, satTarget, (double) smooth);
                for (auto& f : filter)   f.ladderFilter().setSaturation (satNow);
                for (auto& f : filterIn) f.ladderFilter().setSaturation (satNow);
            }
            kNow   += (double) smooth * (kTarget - kNow);
            inNow  += (double) smooth * (inTarget - inNow);
            outNow += (double) smooth * (outTarget - outNow);
            inOutNow += (double) smooth * (inOutTarget - inOutNow);

            double k = kNow, inGain = inNow;
            dryNow += (double) smooth * (dryTarget - dryNow);
            if (! satCoupled) bassNow += (double) smooth * ((double) p.bassComp - bassNow);
            if (satCoupled)
            {
                // As soon as the saturation has been moved once, the following applies permanently: feedback=largest
                // feedback at the current saturation times smoothed portion of the resonance. Thus, the feedback
                // never precedes the saturation (the filter would otherwise be almost linear with k over 4 during
                // flat start-up), and neither a jump in the resonance nor a change in direction of the saturation
                // arrives as a jump at the filter.
                // (Codex findings on December 14, 2026: peaks up to 2.0 at steady-state 0.007.) The bass compensation
                // in the input level follows the same feedback. Whoever never touches the saturation, remains on the
                // old calculation path (bit-accurate as before the conversion).
                // The bass compensation also runs smoothly here: as long as live and kNow are apart, a jump of the
                // control would otherwise start as a jump of the input level (third check: peak up to 0.66).
                resNow += (double) smooth * (resFraction - resNow);
                bassNow += (double) smooth * ((double) p.bassComp - bassNow);
                const double live = LadderFilter::maxFeedback (satNow) * resNow;
                inGain *= (1.0 + bassNow * live) / (1.0 + bassNow * k);
                k = live;
            }
            const float outGain = (float) outNow;
            const double dryGain = dryNow;
            const double resonance = needRaw ? k / LadderFilter::maxFeedback (satNow) : 0.0;

            // Input: level smoothed (also switching on and off), plus the LFO on its cutoff
            double lfo = 0.0;
            if (inputRuns)
            {
                inputNow += smooth * (inputTarget - inputNow);
                // Output of the input filter: fades out when switched off (also a self-oscillation), then only
                // empties
                inputGate += smooth * (gateTarget - inputGate);
                if (lfoDepth > 0.0)
                {
                    lfo = lfoDepth * std::sin (6.283185307179586 * lfoPhase);
                    lfoPhase += lfoInc;
                    if (lfoPhase >= 1.0) lfoPhase -= 1.0;
                }
            }

            // Ladder, left and right with slightly offset cutoff
            float out[2] = { l, r };
            for (int c = 0; c < 2; ++c)
            {
                cutoffOct[c] = cutoffOct[c] < 0.0 ? target.cutoffOct[c]
                                                  : cutoffOct[c] + (double) smooth * (target.cutoffOct[c] - cutoffOct[c]);
                const double g = LadderFilter::coefficient (std::exp2 (cutoffOct[c]), sr);
                if (voices)
                {
                    const double raw = filter[c].process (inGain * (double) out[c], dryGain * (double) out[c],
                                                        g, k, resonance, satNow, bassNow);
                    dc[c] += dcCoeff * (raw - dc[c]);
                    out[c] = (float) (raw - dc[c]) * outGain * fade * fade;
                    airSum += (double) out[c] * (double) out[c];
                }

                if (inputRuns)
                {
                    float x = hasInput ? (c == 0 ? inL[i] : inR[i]) * inputNow : 0.0f;
                    if (padRuns)
                    {
                        // a broken pad sample counts as silence, otherwise it would poison the ladder for good
                        const float v = c == 0 ? padL[i] : padR[i];
                        x += std::isfinite (v) ? v : 0.0f;
                    }
                    const double gIn = lfoDepth > 0.0 ? LadderFilter::coefficient (std::exp2 (cutoffOct[c] + lfo), sr) : g;
                    const double raw = filterIn[c].process (inGain * (double) x, dryGain * (double) x,
                                                        gIn, k, resonance, satNow, bassNow);
                    dcIn[c] += dcCoeff * (raw - dcIn[c]);
                    out[c] += (float) ((raw - dcIn[c]) * inOutNow) * inputGate;

                    // Control of the steps for the display, in the control tick (as with the voices)
                    if (c == 0 && counter == controlInterval - 1)
                        for (size_t s = 0; s < 4; ++s)
                        {
                            const float now = (float) filterIn[0].stageSaturation ((int) s);
                            inputSat[s] = now > inputSat[s] * 0.968f ? now : inputSat[s] * 0.968f;
                        }
                }
            }

            // binaural sine pair: lower tone on the left, higher tone on the right, none of it in the other channel
            binGain += smooth * (target.binGain - binGain);
            if (voices && binGain > 1.0e-6f)
                for (int c = 0; c < 2; ++c)
                {
                    binPhase[c] += binInc[c];
                    if (binPhase[c] >= 1.0) binPhase[c] -= 1.0;
                    out[c] += binGain * fade * fade * (float) std::sin (6.283185307179586 * binPhase[c]);
                }

            left[i]  += out[0];
            right[i] += out[1];
        }

        for (size_t i = 0; i < layers.size(); ++i)
        {
            stereoPhase[i].store ((float) layers[i].pair.phase, std::memory_order_relaxed);
            auto& meter = layerMeters[i];
            const auto& layer = layers[i];
            if (voices && layer.source >= drone::granular) layer.generator.publish (meter);
            else if (voices && layer.source >= drone::overtones)
            {
                const int n = layer.bank.lineCount();
                for (int j = 0; j < n; ++j)
                    meter.values[j].store (layer.bank.lineLevel (j) * layer.bank.lineThin (j), std::memory_order_relaxed);
                meter.active.store (n, std::memory_order_relaxed);
            }
            else meter.active.store (0, std::memory_order_relaxed);
            meter.source.store (layer.source, std::memory_order_relaxed);
        }
        cutoffNow.store ((float) std::exp2 (0.5 * (cutoffOct[0] + cutoffOct[1])), std::memory_order_relaxed);
        if (! voices)
        {
            // only the input runs: no layer sounds, the theme starts from the front when switched on
            for (auto& m : layerNow) m.store (0.0f, std::memory_order_relaxed);
            fugueNoteNow.store (0, std::memory_order_relaxed);
            fuguePos = 0.0;
        }
    }

    /**
        Empty the filter of the effect input (external audio, also a self-oscillation) and take over the level
        at the next block without start-up, only in the audio thread.
    */
    void flushInput() noexcept
    {
        for (auto& f : filterIn) f.reset();
        dcIn[0] = dcIn[1] = 0.0;
        inputSat.fill (0.0f);
        fresh = true;
    }

    // --- for the air layer (only read in the audio thread) ---
    float airDrive() const noexcept     { return airFollow; }                                                   // Layer level (RMS, smoothed)
    double airBaseHz() const noexcept   { return root < 0.0 ? 0.0 : 440.0 * std::pow (2.0, (root - 69.0) / 12.0); }  // Base note (layer base)

    // --- Display ---
    std::array<drone::LayerMeter, numLayers> layerMeters {};
    std::array<std::atomic<float>, numLayers> stereoPhase {};
    std::array<std::atomic<float>, numLayers> layerNow {};     // current level per layer, 0..1
    std::atomic<float> cutoffNow { 0.0f };                     // current cutoff in Hz (0 = drone off)
    std::array<std::atomic<int>, numLayers> intervalNow {};    // current tone per layer in semitones above the fundamental
    std::atomic<int> fugueNoteNow { 0 };                       // running tone of the fugue theme from 1 (0 = no fugue)
    std::array<float, 4> inputSat { 0.0f, 0.0f, 0.0f, 0.0f };  // Effect: control of the levels in the filter of the input (audio thread only)
    /** For tests: lowering of the entire layer by Unmask as a factor (1 = none). */
    float layerThin (int i) const noexcept      { return layers[(size_t) i].thin; }
    std::atomic<float> thinDepthNow { 0.0f };                  // Unmask: largest reduction in dB (0 = none) that is currently being sought

private:
    static constexpr int numWanderers = 19;
    static constexpr int controlInterval = 64;
    static constexpr float respondLift = 0.8f;          // upper layers at full response: factor 1.8, about 5 dB
    static constexpr float respondOctaves = 1.5f;       // cutoff at full response

    static float clamp (float v, float lo, float hi) noexcept   { return v < lo ? lo : (v > hi ? hi : v); }

    static uint32_t step (uint32_t& s) noexcept     { return drone::xorshift (s); }
    float uniform() noexcept     { return (float) (step (rng) >> 8) * (1.0f / 16777216.0f); }
    float white() noexcept       { return uniform() * 2.0f - 1.0f; }

    using Wanderer = drone::Wanderer;

    /** Simple state-variable filter (TPT), used here only as a bandpass. */
    struct Svf
    {
        float bandpass (float x, float g, float damping) noexcept
        {
            const float hp = (x - (2.0f * damping + g) * s1 - s2) / (1.0f + 2.0f * damping * g + g * g);
            const float bp = g * hp + s1;
            s1 = g * hp + bp;
            const float lp = g * bp + s2;
            s2 = g * bp + lp;
            return bp;
        }
        float lowpass (float x, float g, float damping) noexcept
        {
            const float hp = (x - (2.0f * damping + g) * s1 - s2) / (1.0f + 2.0f * damping * g + g * g);
            const float bp = g * hp + s1;
            s1 = g * hp + bp;
            const float lp = g * bp + s2;
            s2 = g * bp + lp;
            return lp;
        }
        float s1 = 0.0f, s2 = 0.0f;
    };

    struct LayerVoice
    {
        Oscillator a, b;
        drone::Swarm swarm;
        drone::PartialBank bank;
        drone::LayerGenerator generator;
    };

    // Optional dual voice before the shared filter. Start from the same phasors and
    // filter history, then let pitch, low-pass cutoff and gain evolve independently.
    struct StereoPair
    {
        LayerVoice right;
        Svf lp[2];
        std::array<float, 8> values {};
        float wet = 0, target = 0, coeff[2] {}, amp[2] {}, ratio[2] { 1, 1 };
        double phase = 0;
        bool active = false;

        void clear() noexcept { active = false; wet = target = 0; phase = 0; }

        void control (const LayerVoice& left, const drone::GeneratorParams& p, const drone::SourceControl& sc)
        {
            target = p.paired ? 1.f : 0.f;
            if (! p.paired && wet < .0001f) { clear(); return; }
            if (! active)
            {
                right = left;
                lp[0] = lp[1] = {};
                values = p.stereo;
                active = true;
            }
            const float slew = 1 - std::exp (-sc.realSeconds / .025f);
            for (size_t j = 0; j < values.size(); ++j) values[j] += slew * (p.stereo[j] - values[j]);
            phase = drone::waves::wrap (phase + sc.realSeconds * drone::pairRate (values[3]));
            for (int ch = 0; ch < 2; ++ch)
            {
                const float wave = drone::waves::read (phase + .5 * ch * values[1]);
                const float cents = (ch ? 12 : -12) * values[0] + 6 * values[6] * wave;
                ratio[ch] = std::exp2 (cents * wet / 1200.f);
                const double hz = drone::pairCutoff (values[4]) * std::exp2 (3.f * values[2] * wave);
                coeff[ch] = (float) std::tan (3.141592653589793 * std::min (hz / sc.sampleRate, .43));
                amp[ch] = 1 - values[5] * .5f * (1 - wave);
            }
        }

        void process (float& l, float& r, float other, float smooth) noexcept
        {
            wet += smooth * (target - wet);
            const float a = amp[0] * lp[0].lowpass (l, coeff[0], .7071f);
            const float b = amp[1] * lp[1].lowpass (other, coeff[1], .7071f);
            const float mid = .5f * (a + b), side = .5f * values[7] * (a - b);
            l += wet * (mid + side - l);
            r += wet * (mid - side - r);
        }
    };

    struct Layer : LayerVoice
    {
        StereoPair pair;
        double pulse = 0;
        float balance = .5f, balanceTarget = .5f;
        size_t index = 0;
        int source = -1;                        // drone::Source, -1 = not set yet
        int wave = 0;                           // Wave for Classic and Swarm
        float gain = 0.0f, gainTarget = 0.0f, cross = 0.3f;
        float panL = 0.0f, panR = 0.0f, panLTarget = 0.7f, panRTarget = 0.7f;
        Svf lpL, lpR;                           // Smoothness ties the low-pass cutoff to layer pitch for Classic and Swarm.
        float lpG = 1.0f;
        bool lpOn = false;
        // Unmask: level without lowering, center frequency, corner of the smoothness, lowering of the entire layer
        // (classical, swarm)
        float plainGain = 0.0f, hz = 0.0f, lpHz = 0.0f, thin = 1.0f, thinTarget = 1.0f;
    };

    /** A line for the pair search of Unmask. */
    struct ThinLine
    {
        float hz = 0.0f, amp = 0.0f;    // level behind the filter (small signal), in the case of a pair of shells, the common
        float maxDb = 0.0f;             // Maximum reduction in Unmask 100 %, 0 = protected or only obstacle
        float order = 1.0f;             // Order of the partial in its layer
        int layer = -1, partial = -1;   // partial -1: harmonic of classical or swarm, layer -1: binaural pair
        bool counts = true;             // Counts as an obstacle (not the second line of a pair of bowls again)
        bool first = false;             // Root note of its layer
    };
    static constexpr int maxThinLines = numLayers * 16 + 2;

    /** Largest lowering of the root of an upper layer (center, high, peak) in dB. Codex advised 4 dB. */
   #ifndef FILTERLABOR_THIN_FUNDAMENTAL_DB
    #define FILTERLABOR_THIN_FUNDAMENTAL_DB 4.0f
   #endif
    static constexpr float thinFundamentalDb = FILTERLABOR_THIN_FUNDAMENTAL_DB;

    /** small signal amplification of the ladder at the tap pole (0..3) at the frequency hz. */
    static float ladderGain (double hz, double cutoffHz, double k, int pole) noexcept
    {
        // close to self-oscillation (k = 4 at hz = cutoffHz), the denominator would go to zero: a single line would
        // then press all others below the level threshold of the search, the same limit as in the frequency response
        // display.
        if (k > 3.9) k = 3.9;
        const double x = hz / cutoffHz, x2 = x * x;
        const double re = 1.0 - 6.0 * x2 + x2 * x2 + k, im = 4.0 * x - 4.0 * x * x2;
        const double den = std::sqrt (re * re + im * im);
        return (float) (std::pow (1.0 + x2, 0.5 * (double) (3 - pole)) / (den > 1.0e-3 ? den : 1.0e-3));
    }

    /**
        Unmask compares post-filter partials from different layers about every 10 ms. Use the current
        small-signal response and ignore lines more than 45 dB below the strongest. The partial bank
        supports individual attenuation. Classic and Swarm contribute 16 harmonics each but can only lower
        the whole layer via its fundamental. The binaural pair only masks other lines.

        For each pair multiply a distance weight g (peak at 70 Hz, width 0.9 octaves, zero outside 20–300
        Hz), an auditory weight h (full through 0.75 ERB, zero at 2 ERB) and a priority weight q. At equal
        levels attenuate the higher-order partial, breaking ties by frequency. Shift priority to the other
        line over 16 dB as the first grows louder. Equal attenuation preserved beating and raised measured
        roughness from 26% to 28% for E and F sharp despite losing 2 dB. A protected masking line counts
        fully at equal level and stops contributing below 40% of the other line.

        Sum g*h*q and cap at one. Multiply by Unmask and the attenuation limit in dB. Protect the Sub, Root
        and fugue melody fundamentals. Allow 4 dB for upper fundamentals, 6 dB for melody overtones and 12
        dB for other partials. See docs/codex-umbauten-2026-12-14.md.
    */
    void thinSearch (float amount, int themeLayer) noexcept
    {
        std::array<ThinLine, maxThinLines> lines;
        int n = 0;

        // Cutoff and feedback as they run right now (both smoothed), not their goals
        const double fc = cutoffOct[0] < 0.0 ? std::exp2 (0.5 * (target.cutoffOct[0] + target.cutoffOct[1]))
                                             : std::exp2 (0.5 * (cutoffOct[0] + cutoffOct[1]));
        // (after a movement of saturation the values that the filter really gets, see process)
        const double kSmooth = kNow > 0.0 ? kNow : 0.0;
        const double k = satCoupled ? LadderFilter::maxFeedback (satNow) * resNow : kSmooth;
        const auto cell = filter[0].cell();
        const bool legacy = cell.model == fmodel::ladder && cell.type == fmodel::lowPass;
        const double res = fmodel::curveResonance (cell, k / LadderFilter::maxFeedback (satNow), satNow);
        const double compensation = legacy ? 1.0 + bassNow * std::min (3.9, k) : fmodel::inputGain (cell, res, satNow, bassNow);
        const float chain = legacy ? (float) (inNow * outNow * compensation / (1.0 + bassNow * kSmooth))
                                   : (float) (dryNow * outNow * compensation);
        auto gainAt = [&] (double hz)
        {
            return legacy ? ladderGain (hz, fc, k, cell.slope)
                          : (float) fmodel::magnitude (cell, hz, fc, res, satNow, sr);
        };

        for (int i = 0; i < numLayers; ++i)
        {
            auto& layer = layers[(size_t) i];
            layer.thinTarget = 1.0f;
            if (layer.source >= drone::granular)
                continue; // Arbitrary recordings have no harmonic series for the unmask search.
            if (layer.source >= drone::overtones)
                layer.bank.releaseThin();
            if (layer.source < 0 || layer.plainGain < 1.0e-5f)
                continue;

            const bool low = i < 2, theme = i == themeLayer;
            if (layer.source >= drone::overtones)
            {
                const int count = layer.bank.lineCount();
                int pairFirst = -1;
                for (int j = 0; j < count && n < maxThinLines; ++j)
                {
                    const double hz = layer.bank.lineHz (j);
                    const float level = layer.bank.lineLevel (j) * layer.plainGain;
                    const bool second = layer.source == drone::bowl && (j & 1);
                    if (! second)
                        pairFirst = -1;
                    if (level <= 0.0f || hz < 20.0)
                        continue;

                    auto& t = lines[(size_t) n];
                    t = ThinLine();
                    t.hz = (float) hz;
                    t.amp = level * chain * gainAt (hz);
                    t.layer = i;
                    t.partial = j;
                    t.order = layer.bank.lineOrder (j);
                    t.first = t.order == 1.0f;
                    t.maxDb = t.first ? ((low || theme) ? 0.0f : thinFundamentalDb) : (theme ? 6.0f : 12.0f);
                    if (second && pairFirst >= 0)
                    {
                        // Count both lines of one mode as a single masking source.
                        auto& partner = lines[(size_t) pairFirst];
                        const float both = std::sqrt (partner.amp * partner.amp + t.amp * t.amp);
                        partner.amp = t.amp = both;
                        t.counts = false;
                    }
                    else if (! second)
                    {
                        pairFirst = n;
                    }
                    ++n;
                }
            }
            else
            {
                // Classical: two oscillators, cross-mixed. Swarm: seven voices. One line for each harmonic.
                const float voices = layer.source == drone::swarm ? drone::Swarm::sumLevel : std::sqrt (1.0f + layer.cross * layer.cross);
                for (int h = 1; h <= 16 && n < maxThinLines; ++h)
                {
                    float wave = 0.0f;
                    switch (layer.wave)
                    {
                        case Oscillator::saw:       wave = 0.63662f / (float) h; break;
                        case Oscillator::square:    wave = (h & 1) ? 1.27324f / (float) h : 0.0f; break;
                        case Oscillator::triangle:  wave = (h & 1) ? 0.810569f / (float) (h * h) : 0.0f; break;
                        default:                    wave = h == 1 ? 1.0f : 0.0f; break;
                    }
                    const double hz = (double) layer.hz * (double) h;
                    if (hz > 16000.0)
                        break;
                    if (wave <= 0.0f || hz < 20.0)
                        continue;
                    float level = wave * voices * layer.plainGain;
                    if (layer.lpOn && layer.lpHz > 0.0f)
                    {
                        const float q = (float) hz / layer.lpHz;
                        level /= std::sqrt (1.0f + q * q * q * q);
                    }

                    auto& t = lines[(size_t) n++];
                    t = ThinLine();
                    t.hz = (float) hz;
                    t.amp = level * chain * gainAt (hz);
                    t.layer = i;
                    t.order = (float) h;
                    t.first = h == 1;
                    t.maxDb = (h == 1 && ! low && ! theme) ? thinFundamentalDb : 0.0f;
                }
            }
        }

        // binaural pair: passes the filter, one line per ear. The lines of the layers are summed up across both
        // channels, hence the factor root 2.
        if (target.binGain > 1.0e-6f)
            for (int c = 0; c < 2 && n < maxThinLines; ++c)
            {
                auto& t = lines[(size_t) n++];
                t = ThinLine();
                t.hz = (float) (binInc[c] * sr);
                t.amp = 1.41421356f * target.binGain;
            }

        float strongest = 0.0f;
        bool any = false;
        for (int a = 0; a < n; ++a)
        {
            strongest = lines[(size_t) a].amp > strongest ? lines[(size_t) a].amp : strongest;
            any = any || lines[(size_t) a].maxDb > 0.0f;
        }
        float deepest = 0.0f;
        if (any && strongest > 0.0f)
        {
            const float floorLevel = 0.00562f * strongest;         // 45 dB below the strongest line
            for (int a = 0; a < n; ++a)
            {
                const auto& la = lines[(size_t) a];
                if (la.maxDb <= 0.0f || la.amp < floorLevel)
                    continue;

                float conflict = 0.0f;
                for (int b = 0; b < n && conflict < 1.0f; ++b)
                {
                    const auto& lb = lines[(size_t) b];
                    if (lb.layer == la.layer || ! lb.counts || lb.amp < floorLevel)
                        continue;
                    const float d = std::fabs (la.hz - lb.hz);
                    if (d < 20.0f || d > 300.0f)
                        continue;
                    const float erb = 24.7f * (0.00437f * 0.5f * (la.hz + lb.hz) + 1.0f);
                    const float e = d / erb;
                    if (e >= 2.0f)
                        continue;
                    const float s = (2.0f - e) * 0.8f;
                    const float h = e <= 0.75f ? 1.0f : s * s * (3.0f - 2.0f * s);
                    const float oct = std::log2 (d * (1.0f / 70.0f)) * (1.0f / 0.9f);
                    const float g = std::exp (-0.5f * oct * oct);

                    float q;
                    if (lb.maxDb > 0.0f)
                    {
                        // one of the two gives way, not both half: the higher partial, with the same order the higher
                        // voice
                        const bool yields = la.order != lb.order ? la.order > lb.order : la.hz > lb.hz;
                        q = clamp ((yields ? 1.0f : 0.0f) + 1.25f * std::log10 (lb.amp / la.amp), 0.0f, 1.0f);      // 20 log10 / 16
                    }
                    else
                    {
                        const float ratio = lb.amp / la.amp;
                        q = ratio >= 1.0f ? 1.0f : (ratio <= 0.4f ? 0.0f : (ratio - 0.4f) * (1.0f / 0.6f));
                    }
                    // the binaural pair: each ear hears only one of the two lines, so each counts halfway
                    conflict += lb.layer < 0 ? 0.5f * g * h * q : g * h * q;
                }
                if (conflict <= 0.0f)
                    continue;

                const float db = amount * la.maxDb * (conflict < 1.0f ? conflict : 1.0f);
                const float gain = std::pow (10.0f, -0.05f * db);
                deepest = db > deepest ? db : deepest;
                if (la.partial >= 0)
                    layers[(size_t) la.layer].bank.setThin (la.partial, gain);
                else
                    layers[(size_t) la.layer].thinTarget = gain;
            }
        }
        thinDepthNow.store (deepest, std::memory_order_relaxed);
    }

    // Control rate: Wanderer continues to turn and calculate target values
    void control (const DroneParams& p) noexcept
    {
        const float m = clamp (p.move, 0.0f, 1.0f);
        const float seconds = (float) ((double) controlInterval / sr) * (0.15f + 2.6f * m * m) * clamp (p.tempo, 0.05f, 8.0f);
        float w[numWanderers];
        for (int i = 0; i < numWanderers; ++i)
            w[i] = wander[i].advance (seconds, rng);

        // Glides the base tone when changing
        const double rootTarget = (double) p.rootMidi;
        const bool first = root < 0.0;
        root = first ? rootTarget : root + glide * (rootTarget - root);

        // Tones of the layers: from the mood or from the chosen fugue
        auto intervals = mood (p.mood);
        int fugueNote = 0;
        if (p.fugue != fugueChoice)
        {
            fugueChoice = p.fugue;
            fuguePos = 0.0;
        }
        const bach::Fugue* f = bach::fugue (p.fugue);
        if (p.fugue == bach::userChoice && userCurrent != nullptr && ! userCurrent->empty())
            f = &userView;
        if (f != nullptr)
        {
            intervals = bach::voicing (*f, fuguePos, p.fugueMode, intervals);
            fugueNote = 1 + bach::noteAt (*f, fuguePos);

            // Real time: the subject does not depend on movement and pace of the walkers
            fuguePos += (double) controlInterval / sr * (double) f->total / (double) clamp (p.fugueCycle, 2.0f, 3600.0f);
            while (fuguePos >= (double) f->total)
                fuguePos -= (double) f->total;
        }
        fugueNoteNow.store (fugueNote, std::memory_order_relaxed);

        const float depth = 0.15f + 0.75f * m;
        // more movement lowers the layers on average more strongly: compensate so that the control does not make
        // quieter by the way (measured without compensation: 4 dB less from 0 to 100 %).
        const float levelComp = (1.0f - 0.5f * 0.525f) / (1.0f - 0.5f * depth);
        const float beat = clamp (p.beat, 0.0f, 4.0f);
        const float detune[numLayers] = { 3.0f, 5.0f, 6.0f, 7.0f, 9.0f };       // Cent between the two oscillators at beat 1
        // the bass remains the same in the middle and in both channels, the width applies to the upper layers
        const float widthShare[numLayers] = { 0.0f, 0.3f, 0.85f, 1.0f, 1.0f };

        drone::SourceControl sc;
        sc.sampleRate = sr;
        sc.realSeconds = (float) ((double) controlInterval / sr);
        const bool noBed = p.layer[0] + p.layer[1] + p.layer[2] < 0.001f;
        ensemble.advance (p.ensemble, sounding ? (double) controlInterval / sr : 0.0,
                          p.mood, f != nullptr || noBed, intervals);
        sc.wanderSeconds = seconds;
        sc.depth = m;
        sc.beat = beat;
        sc.interval = controlInterval;
        sc.smooth = clamp (p.smooth, 0.0f, 1.0f);
        sc.detune = clamp (p.detune, 0.0f, 1.0f);
        sc.fading = p.fading < 0.0f ? -1.0f : clamp (p.fading, 0.0f, 3.0f);
        sc.thinCoeff = thinCoeff;
        // only as long as the drone sounds (including fade-out): if the effect input alone runs, the layers are silent
        const float thinAmount = sounding ? clamp (p.thin, 0.0f, 1.0f) : 0.0f;
        const int lift = p.lift < 0 ? 0 : (p.lift > 2 ? 2 : p.lift);

        // Response to the Found Sounds: rises within a good half second and recedes over three. The bass stays
        // where it is, the root gives way a little, the three upper layers take the full lift.
        const float respondGoal = sounding ? clamp (p.respond, 0.0f, 1.0f) : 0.0f;
        if (respondNow != respondGoal)
            respondNow = drone::approach (respondNow, respondGoal,
                                          1.0f - std::exp (-(float) controlInterval / ((respondGoal > respondNow ? 0.6f : 3.0f) * (float) sr)));
        const float respondShare[numLayers] = { 0.0f, 0.3f, 1.0f, 1.0f, 1.0f };

        const auto global = sc;
        for (int i = 0; i < numLayers; ++i)
        {
            auto& layer = layers[(size_t) i];
            const auto& model = p.generators[(size_t) i];
            const bool local = model.local && p.source[(size_t) i] < drone::granular;
            sc = global;
            if (local)
            {
                if (p.source[(size_t) i] <= drone::swarm) sc.beat *= 2 * model.position;
                else sc.tilt = model.position;
                sc.smooth += (1 - sc.smooth) * model.size;
                sc.colour = sc.voices = model.extra[0];
                layer.pulse = drone::waves::wrap (layer.pulse + sc.realSeconds * (.04 + 5 * model.extra[3] * model.extra[3]));
            }
            layer.balanceTarget = local ? model.extra[0] : .5f;

            float level = clamp (p.layer[(size_t) i], 0.0f, 1.0f) * (1.0f - depth * (0.5f + 0.5f * w[i]))
                        * ensemble.level[(size_t) i];
            if (respondNow > 0.0f)
                level *= 1.0f + respondLift * respondNow * respondShare[i];
            if (local && model.extra[2] > 0) level *= 1 - model.extra[2] * (.5f + .5f * drone::waves::read (layer.pulse));
            layer.gainTarget = level * 0.5f * levelComp;
            layerNow[(size_t) i].store (level, std::memory_order_relaxed);

            // Unmask: Classical and swarm give way as a whole layer (maximum 4 dB), smoothed
            layer.plainGain = layer.gainTarget;
            if (layer.thin != layer.thinTarget)
                layer.thin = drone::approach (layer.thin, layer.thinTarget, thinCoeff);
            if (layer.thin != 1.0f)
                layer.gainTarget *= layer.thin;

            // Fade out the layer before changing generators to avoid clicks.
            const int wanted = p.source[(size_t) i] < 0 ? 0 : (p.source[(size_t) i] >= drone::numSources ? drone::numSources - 1 : p.source[(size_t) i]);
            const int wave = local && model.choice > 0 ? model.choice - 1 : p.wave;
            const bool waveChanged = wave != layer.wave && wanted <= drone::swarm;
            if (wanted != layer.source || waveChanged)
            {
                layer.gainTarget = 0.0f;
                if (layer.source < 0 || layer.gain < 1.0e-3f)
                {
                    if (wanted >= drone::granular)
                        layer.generator.start (wanted, 0x71a439bu * (uint32_t) (i + 1));
                    else if (wanted != layer.source && wanted >= drone::overtones)
                        layer.bank.setSource (wanted);
                    layer.source = wanted;
                    layer.wave = wave;
                    layer.pair.clear();
                    // the lowering was aimed at the old sound: the new one begins without it (the layer has just been
                    // hidden), and the search runs anew (finding by Codex on 14.12.2026)
                    layer.thin = layer.thinTarget = 1.0f;
                    layer.bank.resetThin();
                    thinCounter = 0;
                }
            }

            // Location: the top three layers move up around whole octaves, sub and ground remain
            const int lifted = intervals[(size_t) i] + (i >= 2 ? 12 * lift : 0);
            const double interval = (double) lifted;
            pitch[i] = first ? interval : pitch[i] + legato * (interval - pitch[i]);
            intervalNow[(size_t) i].store (lifted, std::memory_order_relaxed);

            const double cents = (double) (p.driftCents * w[5 + i]) * (local ? 2 * model.spread : 1);
            const double half = 0.5 * (double) (detune[i] * sc.beat);
            const double note = root + pitch[i] + (local ? model.tune : 0);
            const double fa = 440.0 * std::pow (2.0, (note - 69.0 + (cents - half) / 100.0) / 12.0);
            const double fb = 440.0 * std::pow (2.0, (note - 69.0 + (cents + half) / 100.0) / 12.0);
            auto& pair = layer.pair;
            pair.control (layer, model, sc);
            layer.a.setIncrement (fa / sr * (pair.active ? pair.ratio[0] : 1));
            layer.b.setIncrement (fb / sr * (pair.active ? pair.ratio[0] : 1));
            if (pair.active)
            {
                pair.right.a.setIncrement (fa / sr * pair.ratio[1]);
                pair.right.b.setIncrement (fb / sr * pair.ratio[1]);
            }

            // Smooth for classic and swarm: low-pass second order, the partial bank weights its partials itself
            layer.lpOn = sc.smooth > 0.001f && (layer.source <= drone::swarm || layer.source >= drone::granular);
            if (layer.lpOn)
            {
                const double centre = 440.0 * std::pow (2.0, (note - 69.0 + cents / 100.0) / 12.0);
                const double fc = std::fmin (drone::smoothCutoff (centre, sc.smooth), 0.45 * sr);
                layer.lpG = (float) std::tan (3.14159265358979323846 * fc / sr);
                layer.lpHz = (float) fc;
            }
            else
            {
                layer.lpL = layer.lpR = {};
            }

            const float width = clamp (p.width, 0.0f, 1.0f) * widthShare[i] * (i >= 2 ? ensemble.width : 1.0f)
                              * (local ? model.density : 1);
            const float pan = clamp (0.6f * width * w[10 + i] * (local ? 2 * model.extra[1] : 1) + model.pan, -1.0f, 1.0f);
            layer.cross = 1.0f - width;
            layer.panLTarget = std::sqrt (0.5f * (1.0f - pan));
            layer.panRTarget = std::sqrt (0.5f * (1.0f + pan));

            if (thinAmount > 0.0f)
                layer.hz = (float) (440.0 * std::pow (2.0, (note - 69.0 + cents / 100.0) / 12.0));

            if (layer.source > drone::classic)
            {
                sc.f0 = 440.0 * std::pow (2.0, (note - 69.0 + cents / 100.0) / 12.0);
                sc.width = width;
                sc.pan = pan;
                const double centre = sc.f0;
                auto update = [&] (LayerVoice& voice, float ratio)
                {
                    sc.f0 = centre * ratio;
                    if (layer.source == drone::swarm) voice.swarm.control (sc, 2.5f * detune[i]);
                    else if (layer.source >= drone::granular) voice.generator.control (sc, model, p.oversampling);
                    else voice.bank.control (sc);
                };
                update (layer, pair.active ? pair.ratio[0] : 1);
                if (pair.active) update (pair.right, pair.ratio[1]);
            }
        }

        // binaural pair: the carrier slides with the root note, the difference remains fixed in Hz
        const double carrierTarget = binauralCarrierHz (p.rootMidi);
        binCarrier = binCarrier <= 0.0 ? carrierTarget : binCarrier * std::pow (carrierTarget / binCarrier, glide);
        const bool binaural = p.binauralHz >= 0.5f;
        if (binaural)
            binDelta = binDelta <= 0.0 ? (double) p.binauralHz : binDelta + binGlide * ((double) p.binauralHz - binDelta);
        binInc[0] = (binCarrier - 0.5 * binDelta) / sr;
        binInc[1] = (binCarrier + 0.5 * binDelta) / sr;
        target.binGain = binaural ? clamp (p.binauralGain, 0.0f, 1.0f) : 0.0f;

        target.res = w[16];
        const double base = std::log2 ((double) p.cutoffHz) + (double) (p.filterMoveOct * w[15])
                          + (double) (respondOctaves * respondNow);
        const double spread = 0.06 * (double) p.width * (double) w[18];
        target.cutoffOct[0] = base + spread;
        target.cutoffOct[1] = base - spread;

        // The faster one opens the noise band only slightly, the slow wave carries the level.
        float noiseOctaves = 0.9f * w[17];
        float noiseMotion = 1.0f;
        if (p.ensemble.enabled && sounding)
        {
            const float broad = swell.advance (seconds, textureSeed);
            const float fine = gust.advance (seconds, textureSeed);
            noiseOctaves += m * (0.44f * broad + 0.23f * fine);
            noiseMotion = 1.0f + m * (0.74f * broad + 0.22f * fine);
        }
        const float noiseHz = clamp (p.noiseColorHz * std::exp2 (noiseOctaves), 40.0f, 12000.0f);
        svfG = (float) std::tan (3.14159265358979323846 * (double) noiseHz / sr);
        // Noise level: regardless of colour (the power behind the bandpass is otherwise steeper with the centre
        // frequency), and steeper upwards: at 15% as before, at 100% about 13 dB more, as loud as the layers.
        // Previously, the noise was even 100% 13 dB under the layers and could hardly be heard on the control.
        const float n = clamp (p.noise, 0.0f, 1.0f);
        const float colourComp = std::sqrt (800.0f / noiseHz);
        const float noiseComp = (1.0f - 0.3f * 0.525f) / (1.0f - 0.3f * depth);
        target.noiseGain = n * (1.0f + 3.5f * n * n) * 0.9f * colourComp * noiseComp * (1.0f - 0.6f * depth * (0.5f + 0.5f * w[18]));
        target.noiseGain *= noiseMotion;

        // Unmask: pair searches about every 10 ms. At 0, it costs nothing, and the lowerings go back to 1.
        if (thinAmount > 0.0f)
        {
            thinActive = thinDirty = true;
            if (--thinCounter <= 0)
            {
                // Protection of the theme only if the melody really runs (it lies in the layer High)
                thinSearch (thinAmount, (f != nullptr && p.fugueMode != bach::chordsOnly) ? 3 : -1);
                thinCounter = thinEvery;
            }
        }
        else if (thinActive)
        {
            for (auto& layer : layers)
            {
                layer.thinTarget = 1.0f;
                layer.bank.releaseThin();
            }
            thinActive = false;
            thinCounter = 0;
            thinDepthNow.store (0.0f, std::memory_order_relaxed);
        }
    }

    struct Targets
    {
        double cutoffOct[2] = { 10.0, 10.0 };
        float res = 0.0f, noiseGain = 0.0f, binGain = 0.0f;
    };

    double sr = 192000.0, root = -1.0, dcCoeff = 0.0, glide = 0.01, legato = 0.1, fuguePos = 0.0;
    double pitch[numLayers] = { 0.0, 0.0, 0.0, 0.0, 0.0 };
    double binPhase[2] = { 0.0, 0.0 }, binInc[2] = { 0.0, 0.0 }, binCarrier = -1.0, binDelta = 0.0, binGlide = 0.01;
    float binGain = 0.0f;
    double kNow = -1.0, inNow = 0.0, outNow = 0.0;      // Smoothed feedback, input and output boosts
    double satNow = 1.0;                                // smoothed saturation of the ladder
    bool satCoupled = false;                            // the saturation was moved: feedback from satNow and resNow
    double dryNow = 0.0;
    double resNow = 0.0, bassNow = 0.5;                 // smoothed portion of resonance (0..1) and smoothed bass compensation
    double cutoffOct[2] = { -1.0, -1.0 }, dc[2] = { 0.0, 0.0 };
    double dcIn[2] = { 0.0, 0.0 }, inOutNow = -1.0, lfoPhase = 0.0;    // Effect input
    float inputNow = 0.0f, inputGate = 0.0f;
    bool fresh = true;                                         // first block after preparation or flushInput
    double airSum = 0.0;                                       // Air: sum of squares since last control tick
    float airFollow = 0.0f, airUp = 0.01f, airDown = 0.001f, airFast = 0.01f;
    float respondNow = 0.0f;                                        // smoothed response to the Found Sounds, 0..1
    float smooth = 0.001f, fade = 0.0f, noiseGain = 0.0f, svfG = 0.01f;
    int counter = 0, fugueChoice = 0;
    float thinCoeff = 0.0f;                                    // Unmask: smoothing per control tick, spacing of pair search in control clocks
    int thinEvery = 30, thinCounter = 0;
    bool thinActive = false, thinDirty = false, sounding = false;

    /** Unmask to sleep: no lowering, no reading, only when nothing sounds (jumps without smoothing). */
    void thinRest() noexcept
    {
        thinDepthNow.store (0.0f, std::memory_order_relaxed);
        if (! thinDirty)
            return;
        for (auto& layer : layers)
        {
            layer.thin = layer.thinTarget = 1.0f;
            layer.bank.resetThin();
        }
        thinActive = thinDirty = false;
        thinCounter = 0;
    }

    bach::UserFugue* userCurrent = nullptr;                     // It belongs to the audio thread
    std::atomic<bach::UserFugue*> userIncoming { nullptr };     // Deposited from the loader
    std::atomic<bach::UserFugue*> userRetired { nullptr };      // Retired object awaiting collection by the loader.
    bach::Fugue userView {};
    uint32_t rng = 1u;

    std::array<Wanderer, numWanderers> wander;
    std::array<Layer, numLayers> layers;
    std::array<fmodel::Slot, 2> filter;
    std::array<fmodel::Slot, 2> filterIn;                      // own pair for the effect input
    std::array<Svf, 2> svf;
    Targets target;
    drone::Ensemble ensemble;
    uint32_t textureSeed = 1u;
    Wanderer swell, gust;
};
