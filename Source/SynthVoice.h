#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "LadderFilter.h"
#include "Oscillator.h"

/** Momentaufnahme aller Parameter, einmal pro Block vom Processor gefuellt. */
struct VoiceParams
{
    int   osc1Wave = 0, osc2Wave = 0;
    float osc2Semi = 0.0f, osc2Detune = 7.0f, oscMix = 0.5f, subLevel = 0.0f, noiseLevel = 0.0f;

    float cutoffHz = 1200.0f, resonance = 0.3f, driveGain = 1.0f, bassComp = 0.5f;
    float envAmountOct = 3.0f, keyTrack = 0.5f;
    int   slope = 3;              // 0..3 = Abgriff hinter Stufe 1..4 (6/12/18/24 dB)
    int   iterations = 2;
    float saturation = 1.0f;      // Saettigung des Ladders 0..1 (1 = wie bisher, 0 = linear)

    float lfoRateHz = 2.0f, lfoDepthOct = 0.0f;

    juce::ADSR::Parameters ampEnv  { 0.003f, 0.25f, 0.8f, 0.25f };
    juce::ADSR::Parameters filtEnv { 0.003f, 0.35f, 0.3f, 0.30f };
};

struct LabSound final : juce::SynthesiserSound
{
    bool appliesToNote (int) override      { return true; }
    bool appliesToChannel (int) override   { return true; }
};

/** Synthesiser, der beim Stehlen einer Stimme keinen Speicher anfordert (die Fassung von JUCE leert dafuer ein Array). */
class LabSynth final : public juce::Synthesiser
{
public:
    using juce::Synthesiser::handleMidiEvent;       // der Processor reicht MIDI Ereignis fuer Ereignis durch

protected:
    juce::SynthesiserVoice* findVoiceToSteal (juce::SynthesiserSound* sound, int, int) const override
    {
        // zuerst die aelteste Stimme, deren Taste schon losgelassen ist, sonst die aelteste ueberhaupt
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
            ampEnv.setSampleRate (newRate);
            filtEnv.setSampleRate (newRate);
            smoothCoeff = 1.0 - std::exp (-1.0 / (0.004 * newRate));   // 4 ms Glaettung des Cutoffs
            satCoeff    = 1.0 - std::exp (-1.0 / (0.050 * newRate));   // 50 ms fuer die Saettigung, wie im Drone
            dcCoeff     = 1.0 - std::exp (-6.283185307179586 * 12.0 / newRate);   // Hochpass 12 Hz
        }
    }

    void startNote (int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override
    {
        note  = midiNote;
        level = 0.35f + 0.65f * velocity;
        bend  = wheelToSemis (pitchWheel);

        // Gestohlene Stimme: JUCE ruft stopNote (ohne Ausklang) und gleich danach startNote. Dann laeuft sie
        // mit ihrem Pegel und Filterzustand weiter in den neuen Ton, statt auf null zu springen (kein Knacken).
        hardStop = false;

        if (! ampEnv.isActive())
        {
            // frische Stimme: Filter leeren, Oszillatoren frei laufend starten. Die Filter-Huellkurve kann laenger
            // ausklingen als die Amp-Huellkurve und bliebe sonst auf ihrem Restpegel stehen.
            filter.reset();
            filtEnv.reset();
            osc1.setPhase (rng.nextDouble());
            osc2.setPhase (rng.nextDouble());
            sub.setPhase (rng.nextDouble());
            cutoffOct = -1.0;
            lfoPhase = 0.0;
            dcState = 0.0;
            satNow = (double) juce::jlimit (0.0f, 1.0f, params.saturation);
            filter.setSaturation (satNow);
        }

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
            hardStop = true;            // die Huellkurven werden im naechsten Block geleert, falls kein neuer Ton folgt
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
            return;
        }

        const double sr = getSampleRate();
        const auto&  p  = params;

        // Die Huellkurven bekommen ihre Zeiten nur in startNote(): juce::ADSR rechnet bei setParameters()
        // die Release-Rate aus dem Sustain neu und wuerde die in noteOff() bestimmte Rate ueberschreiben
        // (kurze Noten rissen ab oder klangen viel zu lange aus). Aenderungen wirken ab der naechsten Note.
        filter.setIterations (p.iterations);

        const double f1 = 440.0 * std::pow (2.0, (note - 69 + bend) / 12.0);
        const double f2 = f1 * std::pow (2.0, (p.osc2Semi + p.osc2Detune * 0.01) / 12.0);
        osc1.setIncrement (f1 / sr);
        osc2.setIncrement (f2 / sr);
        sub.setIncrement (0.5 * f1 / sr);

        const double baseOct  = std::log2 ((double) p.cutoffHz) + p.keyTrack * (note - 60 + bend) / 12.0;
        // Die groesste Rueckkopplung haengt an der Saettigung (linear bleibt sie unter der Selbstoszillation).
        // Wird die Saettigung gerade verstellt, laufen k und der Eingangspegel je Sample mit.
        const double satTarget = (double) juce::jlimit (0.0f, 1.0f, p.saturation);
        double k        = LadderFilter::maxFeedback (satNow) * p.resonance;
        double inGain   = 0.5 * p.driveGain * (1.0 + p.bassComp * k);
        const double lfoInc   = p.lfoRateHz / sr;
        // Drive macht lauter: oberhalb von 0 dB zur Haelfte wieder ausgleichen
        const float  outGain  = 0.6f * level / std::sqrt (juce::jmax (1.0f, p.driveGain));
        const float  mix2     = p.oscMix, mix1 = 1.0f - p.oscMix;
        const int    channels = out.getNumChannels();

        for (int i = 0; i < num; ++i)
        {
            // Quellen
            float x = mix1 * osc1.next (p.osc1Wave) + mix2 * osc2.next (p.osc2Wave);
            x += p.subLevel * sub.next (Oscillator::square);
            x += p.noiseLevel * (rng.nextFloat() * 2.0f - 1.0f);

            // Cutoff in Oktaven: Regler + Keytracking + Huellkurve + LFO, dann geglaettet
            const double lfo = std::sin (6.283185307179586 * lfoPhase);
            lfoPhase += lfoInc;
            if (lfoPhase >= 1.0)
                lfoPhase -= 1.0;

            const double target = baseOct + p.envAmountOct * filtEnv.getNextSample() + p.lfoDepthOct * lfo;
            cutoffOct = cutoffOct < 0.0 ? target : cutoffOct + smoothCoeff * (target - cutoffOct);

            const double g = LadderFilter::coefficient (std::exp2 (cutoffOct), sr);

            if (satNow != satTarget)
            {
                satNow = LadderFilter::saturationStep (satNow, satTarget, satCoeff);
                filter.setSaturation (satNow);
                k      = LadderFilter::maxFeedback (satNow) * p.resonance;
                inGain = 0.5 * p.driveGain * (1.0 + p.bassComp * k);
            }

            filter.process (inGain * x, g, k);

            // Wechselstromkopplung wie am Ausgang der Hardware: entfernt den Gleichanteil,
            // der bei starker Uebersteuerung entsteht
            const double raw = filter.stage (p.slope);
            dcState += dcCoeff * (raw - dcState);
            const float y = (float) (raw - dcState) * ampEnv.getNextSample() * outGain;

            for (int ch = 0; ch < channels; ++ch)
                out.addSample (ch, start + i, y);

            for (size_t s = 0; s < 4; ++s)
                satMeter[s] = juce::jmax (satMeter[s] * 0.9995f, (float) filter.saturation ((int) s));
        }

        if (! ampEnv.isActive())
            clearCurrentNote();
    }

    /** Aussteuerung der vier Stufen (0..1), fuer die Anzeige. Wird nur im Audio-Thread geschrieben. */
    std::array<float, 4> satMeter { 0.0f, 0.0f, 0.0f, 0.0f };

private:
    static double wheelToSemis (int v) noexcept   { return 2.0 * (v - 8192) / 8192.0; }

    const VoiceParams& params;
    LadderFilter filter;
    Oscillator osc1, osc2, sub;
    juce::ADSR ampEnv, filtEnv;
    juce::Random rng;

    int    note = 60;
    bool   hardStop = false;
    float  level = 1.0f;
    double bend = 0.0, cutoffOct = -1.0, lfoPhase = 0.0, smoothCoeff = 0.01, satCoeff = 0.001;
    double dcState = 0.0, dcCoeff = 0.0;
    double satNow = 1.0;          // geglaettete Saettigung des Ladders
};
