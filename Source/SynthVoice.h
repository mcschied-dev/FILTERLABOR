#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "FilterSlot.h"
#include "Oscillator.h"

/** Snapshot of all parameters, filled once per block by the processor. */
struct VoiceParams
{
    int   osc1Wave = 0, osc2Wave = 0;
    float osc2Semi = 0.0f, osc2Detune = 7.0f, oscMix = 0.5f, subLevel = 0.0f, noiseLevel = 0.0f;

    float cutoffHz = 1200.0f, resonance = 0.3f, driveGain = 1.0f, bassComp = 0.5f;
    float envAmountOct = 3.0f, keyTrack = 0.5f;
    int   model = 0, type = 0;
    int   slope = 3;              // 0..3 = tapping after stage 1..4 (6/12/18/24 dB)
    int   iterations = 2;
    float saturation = 1.0f;      // Saturation of the ladder 0..1 (1=as before, 0=linear)

    float lfoRateHz = 2.0f, lfoDepthOct = 0.0f;

    juce::ADSR::Parameters ampEnv  { 0.003f, 0.25f, 0.8f, 0.25f };
    juce::ADSR::Parameters filtEnv { 0.003f, 0.35f, 0.3f, 0.30f };
};

struct LabSound final : juce::SynthesiserSound
{
    bool appliesToNote (int) override      { return true; }
    bool appliesToChannel (int) override   { return true; }
};

/**
    Synthesiser that does not request memory when stealing a voice (JUCE's version emptyes an array for it).
*/
class LabSynth final : public juce::Synthesiser
{
public:
    using juce::Synthesiser::handleMidiEvent;       // The processor passes MIDI event by event.

protected:
    juce::SynthesiserVoice* findVoiceToSteal (juce::SynthesiserSound* sound, int, int) const override
    {
        // first the oldest voice, whose key has already been released, otherwise the oldest of all
        juce::SynthesiserVoice* oldest = nullptr;
        juce::SynthesiserVoice* oldestReleased = nullptr;
        for (auto* v : voices)
            if (v->canPlaySound (sound))
            {
                if (oldest == nullptr || v->wasStartedBefore (*oldest))
                    oldest = v;
                if (! v->isKeyDown() && (oldestReleased == nullptr || v->wasStartedBefore (*oldestReleased)))
                    oldestReleased = v;
            }
        return oldestReleased != nullptr ? oldestReleased : oldest;
    }
};

class LabVoice final : public juce::SynthesiserVoice
{
public:
    explicit LabVoice (const VoiceParams& p) : params (p) {}

    bool canPlaySound (juce::SynthesiserSound* s) override   { return dynamic_cast<LabSound*> (s) != nullptr; }

    void setCurrentPlaybackSampleRate (double newRate) override
    {
        juce::SynthesiserVoice::setCurrentPlaybackSampleRate (newRate);
        if (newRate > 0.0)
        {
            filter.prepare (newRate);
            tailSamples = 0;
            ampEnv.setSampleRate (newRate);
            filtEnv.setSampleRate (newRate);
            smoothCoeff = 1.0 - std::exp (-1.0 / (0.004 * newRate));   // 4 ms Smoothing of the cutoff
            satCoeff    = 1.0 - std::exp (-1.0 / (0.050 * newRate));   // 50 ms for saturation, as in the drone
            dcCoeff     = 1.0 - std::exp (-6.283185307179586 * 12.0 / newRate);   // High pass 12 Hz
        }
    }

    void startNote (int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override
    {
        note  = midiNote;
        level = 0.35f + 0.65f * velocity;
        bend  = wheelToSemis (pitchWheel);

        // A stolen note must not inherit the previous filter or start a model fade.
        // Bridge the last output sample to the new attack over two milliseconds.
        bridgeLength = ampEnv.isActive() ? std::max (1, (int) std::lround (0.002 * getSampleRate())) : 0;
        bridgeLeft = bridgeLength;
        bridgeFrom = lastOutput;
        hardStop = false;
        tailSamples = 0;
        filter.reset();
        filter.select (params.model, params.type, params.slope);
        ampEnv.reset();
        filtEnv.reset();
        osc1.setPhase (rng.nextDouble());
        osc2.setPhase (rng.nextDouble());
        sub.setPhase (rng.nextDouble());
        cutoffOct = -1.0;
        lfoPhase = 0.0;
        dcState = 0.0;
        satNow = (double) juce::jlimit (0.0f, 1.0f, params.saturation);
        resNow = params.resonance;
        bassNow = params.bassComp;
        filter.ladderFilter().setSaturation (satNow);

        ampEnv.setParameters (params.ampEnv);
        filtEnv.setParameters (params.filtEnv);
        ampEnv.noteOn();
        filtEnv.noteOn();
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff)
        {
            ampEnv.noteOff();
            filtEnv.noteOff();
        }
        else
        {
            tailSamples = 0;
            hardStop = true;            // the envelopes are emptied in the next block if no new tone follows
            clearCurrentNote();
        }
    }

    void pitchWheelMoved (int v) override         { bend = wheelToSemis (v); }
    void controllerMoved (int, int) override      {}

    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
    {
        if (hardStop)
        {
            ampEnv.reset();
            filtEnv.reset();
            hardStop = false;
        }

        if (! ampEnv.isActive())
        {
            satMeter.fill (0.0f);
            if (tailSamples > 0) drain (num);
            return;
        }

        const double sr = getSampleRate();
        const auto&  p  = params;

        // The envelopes get their times only in startNote(): juce::ADSR, the release rate from the sustain is
        // recalculated for setParameters() and would overwrite the rate determined in noteOff() (short notes ruptured
        // or sounded out much too long).
        filter.setIterations (p.iterations);
        filter.select (p.model, p.type, p.slope);

        const double f1 = 440.0 * std::pow (2.0, (note - 69 + bend) / 12.0);
        const double f2 = f1 * std::pow (2.0, (p.osc2Semi + p.osc2Detune * 0.01) / 12.0);
        osc1.setIncrement (f1 / sr);
        osc2.setIncrement (f2 / sr);
        sub.setIncrement (0.5 * f1 / sr);

        const double baseOct  = std::log2 ((double) p.cutoffHz) + p.keyTrack * (note - 60 + bend) / 12.0;
        // The greatest feedback depends on saturation (it remains linear under self-oscillation).
        // If the saturation is just being adjusted, k and the input level run with each sample.
        const double satTarget = (double) juce::jlimit (0.0f, 1.0f, p.saturation);
        double k        = LadderFilter::maxFeedback (satNow) * resNow;
        double inGain   = 0.5 * p.driveGain * (1.0 + bassNow * k);
        const double lfoInc   = p.lfoRateHz / sr;
        // Drive makes louder: above 0 dB to half compensate again
        const float  outGain  = 0.6f * level / std::sqrt (juce::jmax (1.0f, p.driveGain));
        const float  mix2     = p.oscMix, mix1 = 1.0f - p.oscMix;
        const int    channels = out.getNumChannels();

        for (int i = 0; i < num; ++i)
        {
            // Sources
            float x = mix1 * osc1.next (p.osc1Wave) + mix2 * osc2.next (p.osc2Wave);
            x += p.subLevel * sub.next (Oscillator::square);
            x += p.noiseLevel * (rng.nextFloat() * 2.0f - 1.0f);

            // Cutoff in octaves: control + key tracking + envelope + LFO, then smoothed
            const double lfo = std::sin (6.283185307179586 * lfoPhase);
            lfoPhase += lfoInc;
            if (lfoPhase >= 1.0)
                lfoPhase -= 1.0;

            const double target = baseOct + p.envAmountOct * filtEnv.getNextSample() + p.lfoDepthOct * lfo;
            cutoffOct = cutoffOct < 0.0 ? target : cutoffOct + smoothCoeff * (target - cutoffOct);

            const double g = LadderFilter::coefficient (std::exp2 (cutoffOct), sr);

            if (satNow != satTarget || resNow != p.resonance || bassNow != p.bassComp)
            {
                if (satNow != satTarget)
                {
                    satNow = LadderFilter::saturationStep (satNow, satTarget, satCoeff);
                    filter.ladderFilter().setSaturation (satNow);
                }
                const auto approach = [this] (double now, double goal) noexcept
                {
                    return std::abs (goal - now) < 1.e-9 ? goal : now + smoothCoeff * (goal - now);
                };
                resNow = approach (resNow, p.resonance);
                bassNow = approach (bassNow, p.bassComp);
                k      = LadderFilter::maxFeedback (satNow) * resNow;
                inGain = 0.5 * p.driveGain * (1.0 + bassNow * k);
            }

            // AC coupling as at the output of the hardware: removes the DC component that arises in the case of
            // severe overdrive
            const double raw = filter.process (inGain * x, .5 * p.driveGain * x, g, k, resNow, satNow, bassNow);
            dcState += dcCoeff * (raw - dcState);
            float y = (float) (raw - dcState) * ampEnv.getNextSample() * outGain;
            if (bridgeLeft > 0)
            {
                const double t = 1.0 - (double) bridgeLeft-- / bridgeLength;
                y = bridgeFrom + (float) fmodel::Slot::blendWeight (t) * (y - bridgeFrom);
            }
            lastOutput = y;

            for (int ch = 0; ch < channels; ++ch)
                out.addSample (ch, start + i, y);

            for (size_t s = 0; s < 4; ++s)
                satMeter[s] = juce::jmax (satMeter[s] * 0.9995f, (float) filter.stageSaturation ((int) s));
        }

        if (! ampEnv.isActive())
        {
            // The amp is downstream of the filter. Keep its exact release contour, but let
            // an in-flight transition finish and drain the phase or optical state on silence.
            const auto cell = filter.cell();
            const bool gate = cell.model == fmodel::lowPassGate;
            if (gate || fmodel::phaseRow (cell.model) || filter.fading())
            {
                const double fc = std::fmin (std::fmax (std::exp2 (cutoffOct), 5.0), .45 * sr);
                tailG = LadderFilter::coefficient (gate ? fmodel::LowPassGate::closedHz : fc, sr);
                tailRes = resNow;
                const bool phase = fmodel::phaseRow (cell.model);
                const double transition = phase && filter.fading() ? fmodel::Slot::phaseTransitionSeconds : 0.;
                const double seconds = gate || phase
                    ? transition + fmodel::ringSeconds (cell, fc, tailRes, satNow, sr) : 0.;
                tailSamples = std::max<int64_t> (1, (int64_t) std::ceil (seconds * sr));
            }
            else clearCurrentNote();
        }
    }

    /** Control of the four levels (0..1), for display; written only in the audio thread. */
    std::array<float, 4> satMeter { 0.0f, 0.0f, 0.0f, 0.0f };

private:
    void drain (int num) noexcept
    {
        // Freeze the release parameters. New automation cannot restart an already released voice.
        const double k = LadderFilter::maxFeedback (satNow) * tailRes;
        for (int i = 0; i < num; ++i)
        {
            filter.process (0., 0., tailG, k, tailRes, satNow, 0.);
            if (--tailSamples == 0)
            {
                if (! filter.fading()) { clearCurrentNote(); return; }
                tailSamples = 1;
            }
        }
    }

    int64_t tailSamples = 0;
    double tailG = 0., tailRes = 0.;
    double resNow = 0., bassNow = 0.;
    int bridgeLeft = 0, bridgeLength = 0;
    float bridgeFrom = 0.f, lastOutput = 0.f;
    static double wheelToSemis (int v) noexcept   { return 2.0 * (v - 8192) / 8192.0; }

    const VoiceParams& params;
    fmodel::Slot filter;
    Oscillator osc1, osc2, sub;
    juce::ADSR ampEnv, filtEnv;
    juce::Random rng;

    int    note = 60;
    bool   hardStop = false;
    float  level = 1.0f;
    double bend = 0.0, cutoffOct = -1.0, lfoPhase = 0.0, smoothCoeff = 0.01, satCoeff = 0.001;
    double dcState = 0.0, dcCoeff = 0.0;
    double satNow = 1.0;          // smoothed saturation of the ladder
};
