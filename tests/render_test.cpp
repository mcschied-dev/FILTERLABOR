// Offline-Rendertest: gleiche Signalkette wie processBlock (Synth im 4x-Takt, dann heruntertakten)
#include <juce_dsp/juce_dsp.h>
#include "SynthVoice.h"
#include <cstdio>
int main()
{
    const double sr = 48000.0; const int block = 256, stages = 2, factor = 4;
    VoiceParams vp; juce::Synthesiser synth;
    synth.addSound (new LabSound());
    for (int i = 0; i < 8; ++i) synth.addVoice (new LabVoice (vp));
    juce::dsp::Oversampling<float> os (2, stages, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
    os.initProcessing (block);
    synth.setCurrentPlaybackSampleRate (sr * factor);
    std::printf ("Latenz %.2f Samples\n", os.getLatencyInSamples());

    struct Case { const char* name; float res, driveDb, cutoff; int notes[4]; int n; int slope; };
    const Case cases[] = {
        { "A2 Saw, Standard",            0.30f,  0.0f, 1200.0f, { 45, 0, 0, 0 }, 1, 3 },
        { "Akkord, hohe Resonanz",       0.90f,  0.0f,  800.0f, { 45, 52, 57, 60 }, 4, 3 },
        { "Akkord, Drive +24 dB",        0.50f, 24.0f, 2000.0f, { 45, 52, 57, 60 }, 4, 3 },
        { "Selbstoszillation, Res 1.0",  1.00f,  0.0f,  500.0f, { 60, 0, 0, 0 }, 1, 3 },
        { "6 dB Abgriff",                0.30f,  0.0f, 1200.0f, { 45, 0, 0, 0 }, 1, 0 },
    };
    int fails = 0;
    for (const auto& c : cases)
    {
        vp.resonance = c.res; vp.driveGain = juce::Decibels::decibelsToGain (c.driveDb); vp.cutoffHz = c.cutoff; vp.slope = c.slope;
        synth.allNotesOff (0, false);
        const int total = (int) (sr * 3.0); double peak = 0, sumsq = 0, tailPeak = 0, dc = 0; bool finite = true; int zc = 0; float prev = 0; int zcN = 0;
        juce::AudioBuffer<float> buf (2, block);
        for (int pos = 0; pos < total; pos += block)
        {
            juce::MidiBuffer midi;
            if (pos == 0) for (int i = 0; i < c.n; ++i) midi.addEvent (juce::MidiMessage::noteOn (1, c.notes[i], 0.8f), 0);
            if (pos <= (int) (sr * 1.5) && pos + block > (int) (sr * 1.5)) for (int i = 0; i < c.n; ++i) midi.addEvent (juce::MidiMessage::noteOff (1, c.notes[i]), 8 * factor);
            buf.clear();
            juce::dsp::AudioBlock<float> b (buf);
            auto o = os.processSamplesUp (b); o.clear();
            float* ch[2] = { o.getChannelPointer (0), o.getChannelPointer (1) };
            juce::AudioBuffer<float> ob (ch, 2, (int) o.getNumSamples());
            synth.renderNextBlock (ob, midi, 0, ob.getNumSamples());
            os.processSamplesDown (b);
            for (int i = 0; i < block; ++i)
            {
                const float y = buf.getSample (0, i); const int t = pos + i;
                if (! std::isfinite (y)) finite = false;
                if (t < (int) (sr * 1.5)) { peak = std::max (peak, (double) std::fabs (y)); sumsq += y * y; dc += y;
                    if (t > (int) (sr * 0.75)) { if (prev <= 0 && y > 0) ++zc; ++zcN; } }
                if (t > (int) (sr * 2.9)) tailPeak = std::max (tailPeak, (double) std::fabs (y));
                prev = y;
            }
        }
        const double rms = std::sqrt (sumsq / (sr * 1.5));
        std::printf ("%-30s Spitze %.3f  RMS %.3f  DC %+.4f  Nulldurchgaenge/s %.0f  Ausklang %.5f  %s\n", c.name, peak, rms, dc / (sr * 1.5), zc / (zcN / sr), tailPeak, finite ? "" : "NaN!");
        if (! finite || peak < 0.01 || peak > 4.0 || tailPeak > 1e-3) { ++fails; std::printf ("  -> AUFFAELLIG\n"); }
    }
    std::printf (fails ? "%d Fall/Faelle auffaellig\n" : "Rendertest unauffaellig\n", fails);
    return fails;
}
