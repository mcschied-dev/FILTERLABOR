// Test with the real processor of the plugin, without host and without screen:
// Hanging notes, stolen voices, many MIDI events, protection at the exit, reverb, condition and presets, found sounds
// with their own reverb share, equalizer, own fugue from a MIDI file.
//   cmake --build build --target processor_test && ./build/processor_test_artefacts/Release/processor_test
#include "PluginProcessor.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <vector>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& text)
{
    std::printf ("%s  %s\n", ok ? "OK    " : "FEHLER", text.toRawUTF8());
    if (! ok)
        ++failures;
}

struct Rig
{
    explicit Rig (int block = 256, double rate = 48000.0) : blockSize (block), sampleRate (rate)
    {
        proc.setRateAndBufferSizeDetails (rate, block);
        proc.prepareToPlay (rate, block);
    }

    void set (const char* id, float v)
    {
        auto* p = proc.apvts.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    }

    float get (const char* id) const    { return proc.apvts.getRawParameterValue (id)->load(); }

    /**
        Renders the duration in seconds, the events come to the first block. Notice top, RMS and whether it
        was all finite.
    */
    void render (double seconds, const juce::MidiBuffer& first = {}, int blockOverride = 0)
    {
        const int size = blockOverride > 0 ? blockOverride : blockSize;
        juce::AudioBuffer<float> buffer (2, size);
        const int blocks = juce::jmax (1, (int) std::ceil (seconds * sampleRate / size));
        double sum = 0.0;
        peak = 0.0f;
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvents (first, 0, size, 0);
            buffer.clear();
            proc.processBlock (buffer, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < size; ++i)
                {
                    const float x = buffer.getSample (ch, i);
                    if (! std::isfinite (x))
                        finite = false;
                    peak = juce::jmax (peak, std::abs (x));
                    sum += (double) x * x;
                }
        }
        rms = (float) std::sqrt (sum / (2.0 * blocks * size));
    }

    /**
        Renders further and delivers how long after the first sample was still slightly above the threshold
        (seconds).
    */
    double soundingSeconds (double seconds, const juce::MidiBuffer& first, float threshold)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        const int blocks = (int) std::ceil (seconds * sampleRate / blockSize);
        int last = 0;
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvents (first, 0, blockSize, 0);
            buffer.clear();
            proc.processBlock (buffer, midi);
            for (int i = 0; i < blockSize; ++i)
                if (std::abs (buffer.getSample (0, i)) > threshold || std::abs (buffer.getSample (1, i)) > threshold)
                    last = b * blockSize + i;
        }
        return last / sampleRate;
    }

    /**
        Like render, but with short breaks in real time: the background threads (found sounds) need them for
        reloading.
    */
    void renderSlow (double seconds)
    {
        float worst = 0.0f;
        double sum = 0.0;
        int parts = 0;
        for (double done = 0.0; done < seconds; done += 0.25)
        {
            render (0.25);
            worst = juce::jmax (worst, peak);
            sum += (double) rms * rms;
            ++parts;
            juce::Thread::sleep (40);
        }
        peak = worst;
        rms = (float) std::sqrt (sum / juce::jmax (1, parts));
    }

    static juce::MidiBuffer on (std::initializer_list<int> notes)
    {
        juce::MidiBuffer m;
        for (int n : notes)
            m.addEvent (juce::MidiMessage::noteOn (1, n, 0.9f), 0);
        return m;
    }

    static juce::MidiBuffer off (std::initializer_list<int> notes)
    {
        juce::MidiBuffer m;
        for (int n : notes)
            m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        return m;
    }

    FilterlaborProcessor proc;
    int blockSize;
    double sampleRate;
    float peak = 0.0f, rms = 0.0f;
    bool finite = true;
};

juce::String db (float gain)    { return juce::String (juce::Decibels::gainToDecibels (gain, -200.0f), 1) + " dB"; }

/** Writes a WAV file (16 bit, mono) with a low tone and some noise. */
void writeWav (const juce::File& file, double seconds, double hz, float amplitude, int rate = 44100)
{
    const int n = (int) (seconds * rate);
    juce::MemoryOutputStream out;
    out.write ("RIFF", 4);  out.writeInt (36 + 2 * n);  out.write ("WAVEfmt ", 8);
    out.writeInt (16);      out.writeShort (1);         out.writeShort (1);
    out.writeInt (rate);    out.writeInt (2 * rate);    out.writeShort (2);     out.writeShort (16);
    out.write ("data", 4);  out.writeInt (2 * n);
    juce::Random random (11);
    for (int i = 0; i < n; ++i)
    {
        const double x = amplitude * (0.8 * std::sin (6.283185307179586 * hz * i / rate) + 0.2 * (2.0 * random.nextDouble() - 1.0));
        out.writeShort ((short) juce::roundToInt (32767.0 * x));
    }
    file.getParentDirectory().createDirectory();
    file.replaceWithData (out.getData(), out.getDataSize());
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        ResonanceControl control;
        control.prepare (rate);
        ResonanceControl::Settings shape;
        auto tone = [&] (float hz, float amount, float threshold, double seconds, int block, float smoothness = 0.5f, float amplitude = 0.12f)
        {
            std::vector<float> l ((size_t) block), r ((size_t) block);
            double in = 0, out = 0;
            bool linked = true;
            for (int pos = 0; pos < seconds * rate; pos += block)
            {
                for (int i = 0; i < block; ++i)
                {
                    l[i] = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (pos+i) / rate);
                    r[i] = -l[i];
                    if (pos > seconds * rate * 0.8) in += l[i] * l[i];
                }
                control.process (l.data(), r.data(), block, amount, threshold, smoothness, shape);
                for (int i = 0; i < block; ++i)
                {
                    linked &= l[i] == -r[i];
                    if (pos > seconds * rate * 0.8) out += l[i] * l[i];
                }
            }
            return linked ? 10.0 * std::log10 (out / in) : 999.0;
        };
        check (tone (3100, 0, 12, 1, 257) == 0, "Resonance control defaults to transparent bypass");
        check (tone (110, 1, 12, 2, 128) == 0, "Bass fundamentals do not trigger attenuation");
        control.reset();
        const double lowMid = tone (234, 1, 6, 8, 257, 1);
        control.reset();
        const double gentle = tone (234, 0.4f, 6, 8, 257, 1);
        std::printf ("%.0f Hz rate: 234 Hz at threshold 6 dB / smoothness 100%%: full %.2f dB, gentle %.2f dB\n", rate, lowMid, gentle);
        control.reset();
        check (lowMid < -8.0 && lowMid >= -12.1 && gentle > -0.9 && gentle < -0.55,
               "234 Hz: strong suppression with gentle range preserved");
        check (tone (165, 1, 6, 3, 257, 1) == 0, "Maximum depth still protects bass");
        control.reset();
        const double brief = tone (3100, 1, 12, 0.3, 137);
        control.reset();
        const double held = tone (3100, 1, 12, 6, 257);
        check (held < -10.0 && held > -12.1 && brief > -1.5 && control.display().on,
               "Stereo resonance at " + juce::String (rate) + " Hz, brief " + juce::String (brief, 2)
               + " dB, held " + juce::String (held, 2) + " dB");
        check (tone (3100, 0, 12, 1, 67) == 0 && ! control.display().on, "Bypass releases cuts");
        const double strict = tone (3100, 1, 36, 6, 512);
        check (strict > held + 3, "Raising threshold reduces attenuation");
        control.reset();
        const double mid = tone (900, 1, 29, 6, 223);
        control.reset();
        const double presence = tone (3100, 1, 29, 6, 223);
        check (presence < mid - 0.8, "Stronger weighting near 3 kHz at equal contrast");
        control.reset();
        shape.maxCut = 3;
        const double limited = tone (3100, 1, 6, 6, 257);
        check (limited > -3.1 && limited < -2.7, "Maximum cut bounds held peaks");
        control.reset();
        shape = {};
        shape.focus[3] = -12;
        const auto protectedBand = tone (3200, 1, 30, 5, 257);
        control.reset();
        shape.focus[3] = 12;
        shape.detail = 1;
        const auto boostedBand = tone (3200, 1, 30, 5, 257);
        check (protectedBand > -0.1 && boostedBand < -9 && control.display().bands[0].q == 20,
               "Frequency focus and Detail drive the live filter");
        control.reset();
        shape = {};
        shape.attack = 0.02f;
        const double fast = tone (3100, 1, 6, 1, 128);
        control.reset();
        shape.attack = 1.5f;
        const double slow = tone (3100, 1, 6, 1, 128);
        check (fast < slow - 1, "Attack controls onset");
        shape = {};
        shape.hard = true;
        control.reset();
        const auto quiet = tone (3100, 0.7f, 12, 5, 128, 0.5f, 0.003f);
        control.reset();
        check (tone (3100, 0.7f, 12, 5, 128) < quiet - 3, "Hard mode responds to absolute level");
        auto tail = [&] (float release)
        {
            control.reset();
            shape.release = release;
            tone (3100, 1, 6, 4, 128);
            std::vector<float> l ((size_t) (rate / 2)), r (l.size());
            control.process (l.data(), r.data(), (int) l.size(), 1, 6, 0.5f, shape);
            return control.display().bands[0].gainDb;
        };
        const auto shortTail = tail (0.06f);
        check (tail (5) < shortTail - 3, "Release controls recovery");
        shape = {};
        control.reset();
        std::vector<float> noise (251);
        juce::Random random (77);
        double energy = 0, after = 0;
        for (int n = 0; n < rate * 6; n += (int) noise.size())
        {
            for (auto& v : noise) { v = 0.2f * random.nextFloat() - 0.1f; energy += v*v; }
            auto right = noise;
            control.process (noise.data(), right.data(), (int) noise.size(), 1, 16, 0.5f, shape);
            for (float v : noise) after += v*v;
        }
        check (std::abs (10 * std::log10 (after / energy)) < 0.05, "Broadband noise stays neutral");
    }
    if (std::getenv ("FL_RESONANCE_TEST")) return failures ? 1 : 0;

    // --- 1. note-off in each phase of the envelope: the sound must fade out and then be still ---
    {
        struct Case { const char* name; float attack, decay; double holdSeconds; };
        for (const auto& c : { Case { "im Anstieg", 0.4f, 0.3f, 0.1 }, Case { "im Abfall", 0.003f, 0.8f, 0.2 }, Case { "im Halten", 0.003f, 0.05f, 0.5 } })
            for (int block : { 32, 256, 1024 })
            {
                Rig rig (block);
                rig.set ("aAttack", c.attack);
                rig.set ("aDecay", c.decay);
                rig.set ("aRelease", 0.2f);
                rig.render (c.holdSeconds, Rig::on ({ 48, 55 }));
                const float playing = rig.rms;
                rig.render (1.5, Rig::off ({ 48, 55 }));       // End 0.2 s, then rest must be
                rig.render (0.5);
                check (playing > 1.0e-3f && rig.peak < 1.0e-5f && rig.finite,
                       juce::String ("Note-Off ") + c.name + ", Block " + juce::String (block) + ": klingt (" + db (playing) + "), danach still (Spitze " + db (rig.peak) + ")");
            }
    }

    // Duration of ending after early note-off: independent of the sustain (case from the review, previously 5 ms to
    // 2.5 s) ---
    {
        double shortest = 1.0e9, longest = 0.0;
        juce::String list;
        for (float sustain : { 0.0f, 0.1f, 0.8f })
        {
            Rig rig (256);
            rig.set ("aAttack", 0.003f);
            rig.set ("aDecay", 1.0f);
            rig.set ("aSustain", sustain);
            rig.set ("aRelease", 0.25f);
            rig.set ("envAmount", 0.0f);                       // Keep the filter open, the amp envelope curve is measured
            rig.set ("cutoff", 8000.0f);
            rig.render (2.0 * 256.0 / 48000.0, Rig::on ({ 57 }));          // 10.7 ms, i.e. still in waste
            const double t = rig.soundingSeconds (4.0, Rig::off ({ 57 }), 1.0e-4f);
            shortest = juce::jmin (shortest, t);
            longest = juce::jmax (longest, t);
            list << (list.isEmpty() ? "" : ", ") << juce::String (juce::roundToInt (100.0f * sustain)) << " %: " << juce::String (juce::roundToInt (1000.0 * t)) << " ms";
        }
        check (shortest > 0.2 && longest < 0.3 && longest - shortest < 0.01,
               "Ausklang nach Note-Off bei 10,7 ms, Release 250 ms, je Sustain (" + list + ")");
    }

    // --- 2. more tones than voices, fast repetitions: no drops in the numbers, at the end still ---
    {
        Rig rig (128);
        rig.set ("aRelease", 0.3f);
        juce::Random random (7);
        float worst = 0.0f;
        for (int step = 0; step < 400; ++step)
        {
            juce::MidiBuffer m;
            const int note = 36 + random.nextInt (40);
            m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            if (step % 3 == 0)
                m.addEvent (juce::MidiMessage::noteOff (1, 36 + random.nextInt (40)), 0);
            rig.render (0.02, m);
            worst = juce::jmax (worst, rig.peak);
        }
        juce::MidiBuffer allOff;
        allOff.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        for (int n = 36; n < 76; ++n)
            allOff.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        rig.render (2.0, allOff);
        rig.render (0.5);
        check (rig.finite && worst <= 1.0f && rig.peak < 1.0e-5f,
               "400 Toene auf 8 Stimmen mit Stimmenklau: endlich, Spitze " + db (worst) + ", danach still (" + db (rig.peak) + ")");
    }

    // Very many MIDI events in a block and a block that is larger than has occurred ---
    {
        Rig rig (256);
        juce::MidiBuffer flood;
        for (int i = 0; i < 3000; ++i)
        {
            flood.addEvent (juce::MidiMessage::noteOn (1, 40 + i % 30, 0.7f), i % 256);
            flood.addEvent (juce::MidiMessage::noteOff (1, 40 + i % 30), (i + 100) % 256);
        }
        rig.render (0.2, flood);
        const bool floodOk = rig.finite && rig.peak <= 1.0f;
        rig.render (0.5, Rig::on ({ 50 }), 4096);
        check (floodOk && rig.finite && rig.rms > 1.0e-3f, "6000 MIDI-Ereignisse in einem Block und Bloecke mit 4096 statt 256 Samples laufen durch");
    }

    // --- 4. protection at the exit: everything on stop remains finite and does not go above 1.0 ---
    {
        Rig rig (256);
        rig.set ("gain", 12.0f);
        rig.set ("drive", 30.0f);
        rig.set ("resonance", 1.0f);
        rig.set ("fat", 1.0f);
        rig.set ("subLevel", 1.0f);
        rig.set ("droneOn", 1.0f);
        rig.set ("revMix", 1.0f);
        rig.set ("revDecay", 60.0f);
        rig.set ("revShimmer", 1.0f);
        rig.render (6.0, Rig::on ({ 30, 37, 42, 49, 54, 61, 66, 73 }));
        check (rig.finite && rig.peak <= 1.0f, "alles auf Anschlag: endlich, Spitze " + juce::String (rig.peak, 3) + " (Grenze 1,0), Schutz meldet " + juce::String ((int) rig.proc.outGuard.load()));

        Rig quiet (256);
        quiet.render (1.0, Rig::on ({ 48 }));
        check (quiet.proc.outGuard.load() < 0.5f && quiet.peak < 0.8f, "ein einzelner Ton in Grundeinstellung: der Schutz greift nicht ein (Spitze " + juce::String (quiet.peak, 3) + ")");
    }

    // --- 5th reverb: with Mix 0 without effect, with Mix over 0 it sounds and then becomes still ---
    {
        Rig dry (256), wet (256);
        wet.set ("revMix", 0.5f);
        wet.set ("revDecay", 2.0f);
        for (auto* rig : { &dry, &wet })
        {
            rig->set ("aRelease", 0.05f);
            rig->render (0.5, Rig::on ({ 57 }));
            rig->render (0.6, Rig::off ({ 57 }));
        }
        dry.render (0.3);
        wet.render (0.3);
        const float dryTail = dry.rms, wetTail = wet.rms;
        wet.render (12.0);
        wet.render (0.5);
        check (dryTail < 1.0e-6f && wetTail > 1.0e-4f && wet.peak < 1.0e-5f,
               "Hall: ohne Mix nach dem Ton still (" + db (dryTail) + "), mit Mix Nachhall (" + db (wetTail) + "), der ausklingt (" + db (wet.peak) + ")");
        check (std::isinf (wet.proc.getTailLengthSeconds()) == false && wet.proc.getTailLengthSeconds() > dry.proc.getTailLengthSeconds(),
               "der gemeldete Ausklang ist mit Hall laenger (" + juce::String (dry.proc.getTailLengthSeconds(), 1) + " s ohne, " + juce::String (wet.proc.getTailLengthSeconds(), 1) + " s mit)");
        dry.set ("droneOn", 1.0f);
        check (std::isinf (dry.proc.getTailLengthSeconds()), "mit laufendem Drone meldet das Plugin einen Ausklang ohne Ende");
    }

    // --- 5b. How loud is the reverberation really? A tone of 1 s, then the level in sections of 0.5 s ---
    {
        for (float mix : { 0.0f, 0.35f, 1.0f })
        {
            Rig rig (256);
            rig.proc.applyReverbPreset (7);                    // Cathedral, 9 s
            rig.set ("revMix", mix);
            rig.set ("aRelease", 0.05f);
            rig.render (1.0, Rig::on ({ 57 }));
            const float tone = rig.rms;
            juce::String list;
            float atOne = 0.0f;
            for (int part = 0; part < 8; ++part)
            {
                rig.render (0.5, part == 0 ? Rig::off ({ 57 }) : juce::MidiBuffer());
                if (part == 2) atOne = rig.rms;
                if (part == 0 || part == 2 || part == 4 || part == 7)
                    list << (list.isEmpty() ? "" : ", ") << juce::String (0.5 * part, 1) << " s: " << db (rig.rms);
            }
            const bool ok = mix <= 0.0f ? atOne < 1.0e-6f : atOne > tone * 0.02f;
            check (ok, "Hall-Mix " + juce::String (juce::roundToInt (100.0f * mix)) + " %, Preset Kathedrale: Ton " + db (tone) + ", nach dem Loslassen ab " + list);
        }
    }

    // --- 6 latency and spectrum buffer ---
    {
        Rig rig (256);
        check (rig.proc.getLatencySamples() == 2, "gemeldete Latenz: " + juce::String (rig.proc.getLatencySamples()) + " Samples");
        rig.render (1.0, Rig::on ({ 48 }));
        std::vector<float> scope (40000);
        const int got = rig.proc.readScope (scope.data(), (int) scope.size());
        const int again = rig.proc.readScope (scope.data(), (int) scope.size());
        check (got > 0 && got < FilterlaborProcessor::scopeSize && again == 0,
               "Spektrumspuffer: " + juce::String (got) + " Samples abgeholt (voll waere " + juce::String (FilterlaborProcessor::scopeSize) + "), danach leer");
    }

    // --- 7th state: secure, load in a new instance, all parameters equal ---
    {
        Rig a (256);
        a.proc.applyDronePreset (22, true);                    // one of the new presets at the end of the table
        a.set ("cutoff", 2345.0f);
        a.set ("revDecay", 12.5f);
        a.set ("droneSrc3", 4.0f);
        a.set ("revFreeze", 1.0f);
        a.set ("eqOn", 1.0f);
        a.set ("resSoften", 0.62f);
        a.set ("resThreshold", 13.0f);
        a.set ("resSmooth", 0.4f); a.set ("resFocus3", 7.0f); a.set ("resRelease", 2.1f);
        a.set ("eq2Gain", 7.5f);
        a.set ("eq4Type", 7.0f);
        a.set ("foundReverb", 0.8f);
        juce::MemoryBlock state;
        a.proc.getStateInformation (state);

        Rig b (256);
        b.proc.setStateInformation (state.getData(), (int) state.getSize());
        int different = 0;
        for (auto* p : a.proc.getParameters())
            if (auto* with = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                if (std::abs (a.proc.apvts.getParameter (with->paramID)->getValue() - b.proc.apvts.getParameter (with->paramID)->getValue()) > 1.0e-6f)
                    ++different;
        check (different == 0 && a.proc.getParameters().size() == 148 && std::abs (b.get ("eq2Gain") - 7.5f) < 0.01f && (int) b.get ("eq4Type") == 7 && std::abs (b.get ("foundReverb") - 0.8f) < 0.001f,
               juce::String (a.proc.getParameters().size()) + " Parameter nach dem Laden des Zustands gleich (" + juce::String (different) + " Abweichungen)");
        check (b.proc.dronePresetChoice() == 22 && b.proc.dronePresetName().startsWith (a.proc.dronePresetName().upToFirstOccurrenceOf (" *", false, false)) && b.proc.dronePresetChanged(),
               "Preset-Auswahl ueberlebt das Laden: \"" + b.proc.dronePresetName() + "\", als geaendert erkannt");

        // The name goes before the number: a state with an outdated number finds its preset anyway
        const auto names = FilterlaborProcessor::dronePresetNames();
        a.proc.applyDronePreset (16, false);
        const auto wanted = names[16];
        a.proc.apvts.state.setProperty ("dronePreset", 3, nullptr);
        check (a.proc.dronePresetChoice() == 16, "Preset wird ueber den Namen gefunden, auch wenn die gespeicherte Nummer nicht mehr passt (\"" + wanted + "\")");
        a.proc.apvts.state.setProperty ("dronePresetName", "gibt es nicht", nullptr);
        check (a.proc.dronePresetChoice() == 3, "unbekannter Name: es gilt die gespeicherte Nummer");
    }

    // Each factory preset loads and sounds, the reverb presets are recognized ---
    {
        const auto names = FilterlaborProcessor::dronePresetNames();
        int silent = 0, broken = 0, guarded = 0;
        for (int choice = 1; choice < names.size(); ++choice)
        {
            Rig rig (512);
            rig.proc.applyDronePreset (choice, true);
            rig.render (8.0);
            rig.render (2.0);
            if (rig.rms < 1.0e-3f) ++silent;
            if (! rig.finite || rig.peak > 1.0f) ++broken;
            if (rig.proc.dronePresetChanged()) ++broken;
            if (rig.proc.outGuard.load() > 0.5f) ++guarded;
        }
        check (silent == 0 && broken == 0, juce::String (names.size() - 1) + " Drone-Presets im Plugin: alle klingen, endlich, unveraendert erkannt (still " + juce::String (silent)
                                               + ", fehlerhaft " + juce::String (broken) + ", Schutz aktiv bei " + juce::String (guarded) + ")");

        const auto halls = FilterlaborProcessor::reverbPresetNames();
        int wrong = 0;
        Rig rig (256);
        for (int choice = 0; choice < halls.size(); ++choice)
        {
            rig.proc.applyReverbPreset (choice);
            if (rig.proc.matchingReverbPreset() != choice)
                ++wrong;
        }
        rig.set ("revSize", 0.77f);                          // A value that no preset has
        check (wrong == 0 && rig.proc.matchingReverbPreset() == -1, juce::String (halls.size()) + " Hall-Presets werden nach dem Laden wiedererkannt, nach dem Verstellen keines");

        // EQ presets: recognized as in the reverb, the switch "EQ on" is not one of them
        const auto eqs = FilterlaborProcessor::eqPresetNames();
        int eqWrong = 0;
        rig.set ("eqOn", 1.0f);
        for (int choice = 0; choice < eqs.size(); ++choice)
        {
            rig.proc.applyEqPreset (choice);
            if (rig.proc.matchingEqPreset() != choice || rig.get ("eqOn") < 0.5f)
                ++eqWrong;
        }
        rig.set ("eq2Freq", 777.0f);                         // A value that no preset has
        check (eqWrong == 0 && eqs.size() == eqPresets::count + 1 && rig.proc.matchingEqPreset() == -1,
               juce::String (eqs.size()) + " EQ-Presets werden nach dem Laden wiedererkannt, nach dem Verstellen keines");

        // Each factory preset brings its EQ with it: with curve attached, without curve off and the bands in basic
        // setting
        int eqMismatch = 0, withEq = 0;
        for (int choice = 1; choice <= dronePresets::count; ++choice)
        {
            rig.set ("eqOn", choice % 2 ? 1.0f : 0.0f);
            rig.set ("eq3Gain", 9.0f);
            rig.proc.applyDronePreset (choice, false);
            const int want = dronePresets::all[choice - 1].eq;
            if (want > 0) ++withEq;
            if ((rig.get ("eqOn") > 0.5f) != (want > 0) || rig.proc.matchingEqPreset() != want || rig.proc.dronePresetChanged())
                ++eqMismatch;
        }
        check (eqMismatch == 0, "jedes Werkspreset stellt seinen EQ (" + juce::String (withEq) + " von " + juce::String ((int) dronePresets::count)
                                    + " mit Kurve, die uebrigen schalten ihn aus, Abweichungen " + juce::String (eqMismatch) + ")");
        rig.proc.applyDronePreset (0, false);
        check (rig.get ("eqOn") < 0.5f && rig.proc.matchingEqPreset() == 0, "die Grundeinstellung des Drones stellt auch den EQ zurueck");

        // own presets save the EQ, an older file without EQ loads with EQ
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_test_eqpresets");
        folder.deleteRecursively();
        FilterlaborProcessor::setUserDronePresetFolder (folder);
        {
            Rig u (256);
            u.proc.applyDronePreset (3, false);
            u.proc.applyEqPreset (5);
            u.set ("eqOn", 1.0f);
            u.set ("eq2Gain", -6.5f);
            u.set ("eq4Type", 7.0f);
            u.set ("eq4Freq", 6200.0f);
            const bool saved = u.proc.saveUserDronePreset ("EQ-Probe");
            const bool cleanAfterSave = ! u.proc.dronePresetChanged();
            u.set ("eq2Gain", 3.0f);
            const bool starAfterEq = u.proc.dronePresetChanged();

            Rig v (256);
            const bool loaded = v.proc.applyUserDronePreset ("EQ-Probe", false);
            check (saved && cleanAfterSave && starAfterEq && loaded && v.get ("eqOn") > 0.5f && std::abs (v.get ("eq2Gain") + 6.5f) < 0.01f
                       && (int) v.get ("eq4Type") == 7 && std::abs (v.get ("eq4Freq") / 6200.0f - 1.0f) < 0.002f && ! v.proc.dronePresetChanged(),
                   "eigenes Preset: der EQ wird mitgesichert und in einer zweiten Instanz geladen, ein verstellter EQ setzt den Stern (Gain "
                       + juce::String (v.get ("eq2Gain"), 2) + " dB, High Cut " + juce::String (v.get ("eq4Freq"), 0) + " Hz)");

            // same file without the lines of the EQ: this is how presets from before
            auto xml = juce::parseXML (folder.getChildFile ("EQ-Probe.xml"));
            int removed = 0;
            if (xml != nullptr)
            {
                for (auto* child = xml->getFirstChildElement(); child != nullptr;)
                {
                    auto* next = child->getNextElement();
                    if (child->getStringAttribute ("id").startsWith ("eq")) { xml->removeChildElement (child, true); ++removed; }
                    child = next;
                }
                xml->setAttribute ("name", "Alt");
                xml->writeTo (folder.getChildFile ("Alt.xml"));
            }
            v.proc.applyEqPreset (2);
            v.set ("eqOn", 1.0f);
            const bool oldLoaded = v.proc.applyUserDronePreset ("Alt", false);
            check (removed == 17 && oldLoaded && v.get ("eqOn") < 0.5f && v.proc.matchingEqPreset() == 0 && ! v.proc.dronePresetChanged(),
                   "eigenes Preset aus der Zeit vor dem EQ (" + juce::String (removed) + " Zeilen fehlen): laedt mit EQ aus und Baendern in Grundeinstellung");
        }
        {
            Rig u (256);
            u.proc.applyDronePreset (190, false);
            u.set ("sample2HP", 310);
            u.set ("sample1Gain", -13);
            u.set ("sample3Random", 0.18f);
            const auto mask = u.proc.foundCategoryMask();
            const bool saved = u.proc.saveUserDronePreset ("Mit-Aufnahmen");
            u.proc.applyDronePreset (2, false);
            check (u.get ("foundLink") == 0 && u.get ("foundOn") == 0, "Rückkehr zur Basis beendet gekoppelte Aufnahmen");
            u.set ("foundOn", 1);
            u.proc.applyDronePreset (1, false);
            check (u.get ("foundOn") == 1, "Freie Wiedergabe bleibt beim Wechsel zwischen Basispresets erhalten");
            u.set ("sample2HP", 0);
            u.set ("sample1Gain", 0);
            u.set ("sample3Random", 0);
            check (saved && u.proc.applyUserDronePreset ("Mit-Aufnahmen", false) && ! u.proc.dronePresetChanged()
                   && u.get ("foundLink") == 1 && u.get ("foundOn") == 1 && u.proc.foundCategoryMask() == mask
                   && std::abs (u.get ("sample2HP") - 310) < 0.01f && std::abs (u.get ("sample1Gain") + 13) < 0.01f
                   && std::abs (u.get ("sample3Random") - 0.18f) < 0.001f, "Eigenes Preset lädt Kopplung, Quellen und Mischpult");
        }
        folder.deleteRecursively();
        FilterlaborProcessor::setUserDronePresetFolder ({});
    }

    // Found sounds from a disposable folder (without net): play, delete, turn off, clean up ---
    {
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_found_test");
        temp.deleteRecursively();
        FoundLibrary::setFolder (temp);
        const int aliveBefore = found::Sample::alive.load();
        {
            Rig empty (256);
            empty.set ("foundOn", 1.0f);
            empty.renderSlow (3.0);
            check (empty.finite && empty.peak == 0.0f && empty.proc.foundLibrary.totalCount() == 0, "Fundklaenge an, Ordner leer: still, kein Absturz");

            // very quiet recordings (amplitude 0.004): the level balance must raise them
            for (int i = 0; i < 3; ++i)
                writeWav (FoundLibrary::categoryFolder (0).getChildFile ("wasser" + juce::String (i) + ".wav"), 26.0, 300.0 + 40.0 * i, 0.004f);
            for (int i = 0; i < 2; ++i)
                writeWav (FoundLibrary::categoryFolder (5).getChildFile ("raum" + juce::String (i) + ".wav"), 26.0, 700.0 + 60.0 * i, 0.004f);
            FoundLibrary::categoryFolder (5).getChildFile ("kaputt.ogg").replaceWithText ("keine Audiodatei");
            FoundLibrary::categoryFolder (5).getChildFile ("notiz.txt").replaceWithText ("zaehlt nicht");

            Rig rig (256);
            rig.set ("foundOn", 1.0f);
            rig.set ("foundDensity", 1.0f);
            rig.set ("foundReverb", 0.0f);                      // only without a reverb component: then, after fading out, there is exactly silence
            rig.renderSlow (22.0);
            const float playing = rig.rms;
            int token = 0;
            for (auto& t : rig.proc.foundMixer.tokenNow)
                token = juce::jmax (token, t.load());
            const auto info = rig.proc.foundLibrary.info (token);
            check (rig.proc.foundLibrary.count (0) == 3 && rig.proc.foundLibrary.count (5) == 3 && rig.proc.foundLibrary.totalCount() == 6,
                   "Ordner gelesen: " + juce::String (rig.proc.foundLibrary.count (0)) + " und " + juce::String (rig.proc.foundLibrary.count (5)) + " Audiodateien (eine davon unlesbar), die Textdatei zaehlt nicht");
            check (rig.finite && playing > 0.003f && rig.peak < 0.9f,
                   "Fundklaenge ohne Drone und ohne Noten: klingen mit " + db (playing) + " (die Dateien selbst haben -51 dB), Spitze " + db (rig.peak));
            check (token > 0 && (info.category == 0 || info.category == 5) && (info.name.startsWith ("wasser") || info.name.startsWith ("raum")) && info.author == "eigene Datei",
                   "Anzeige: es laeuft \"" + info.name + "\" (" + info.author + ") aus Topf " + juce::String (info.category + 1));
            check (std::isinf (rig.proc.getTailLengthSeconds()), "mit Fundklaengen meldet das Plugin einen Ausklang ohne Ende");

            rig.set ("foundCat1", 0.0f);
            rig.set ("foundCat6", 0.0f);
            rig.renderSlow (14.0);
            rig.renderSlow (3.0);
            const float deselected = rig.peak;
            rig.set ("foundCat6", 1.0f);
            rig.renderSlow (16.0);
            int category = -1;
            for (auto& t : rig.proc.foundMixer.tokenNow)
                if (t.load() > 0)
                    category = rig.proc.foundLibrary.info (t.load()).category;
            check (deselected < 1.0e-4f && rig.rms > 0.002f && category == 5,
                   "beide Toepfe abgewaehlt: still (" + db (deselected) + "). Einer wieder an: es klingt (" + db (rig.rms) + "), nur aus diesem Topf");

            rig.set ("foundOn", 0.0f);
            rig.renderSlow (3.5);
            rig.renderSlow (1.0);
            check (rig.peak == 0.0f, "Fundklaenge aus: nach dem Ausblenden exakt still");

            // reverb share of the Found Sounds: the reverb mix of the sound is on off, yet they sound like
            rig.set ("foundReverb", 0.6f);
            rig.set ("revDecay", 2.0f);
            rig.set ("foundOn", 1.0f);
            rig.renderSlow (16.0);
            const float withHall = rig.rms, hallLevel = rig.proc.reverbLevel.load();
            rig.set ("foundOn", 0.0f);
            rig.renderSlow (3.25);                              // Hide takes 3 seconds
            rig.render (0.5);
            const float hallTail = rig.rms;
            rig.render (25.0);
            rig.render (0.5);
            check (rig.get ("revMix") == 0.0f && withHall > 0.002f && hallLevel > 1.0e-4f && hallTail > 1.0e-6f && rig.peak == 0.0f && rig.finite,
                   "Hall-Anteil 60 % bei Hall-Mix Aus: die Fundklaenge klingen (" + db (withHall) + "), der Hall arbeitet (Pegel " + db (hallLevel)
                       + "), nach dem Ausblenden bleibt Nachhall (" + db (hallTail) + "), danach exakt still");
        }
        {
            Rig rig (256);
            auto& lib = rig.proc.foundLibrary;
            rig.set ("foundOn", 1);
            rig.set ("foundReverb", 0);
            lib.automatic (1, true);
            lib.automatic (2, true);
            rig.renderSlow (5);
            const int token = rig.proc.foundMixer.tokenNow[0].load();
            const auto sound = lib.info (token);
            lib.assign (0, sound, token);
            rig.render (26);
            check (token > 0 && sound.file.existsAsFile() && rig.proc.foundMixer.tokenNow[0].load() == token
                   && rig.rms > 0.0001 && rig.finite, "Fixierung spielt dieselbe Aufnahme ohne Wechsel weiter");
            lib.automatic (0, true);
            rig.render (0.25);
            rig.render (0.25);
            check (rig.proc.foundMixer.tokenNow[0].load() == 0 && rig.peak < 1e-5 && sound.file.existsAsFile(),
                   "Entfernen blendet aus und erhaelt die Bibliotheksdatei");
            lib.automatic (0);
            rig.renderSlow (3);
            check (rig.proc.foundMixer.tokenNow[0].load() > 0 && rig.proc.foundMixer.tokenNow[0].load() != token,
                   "Zurueck zu Zufall laedt eine neue Aufnahme");
        }
        check (found::Sample::alive.load() == aliveBefore, "nach dem Abbau ist kein Klang mehr im Speicher (" + juce::String (found::Sample::alive.load() - aliveBefore) + " uebrig)");
        temp.deleteRecursively();
        FoundLibrary::setFolder ({});
    }

    {
        check (FoundLibrary::batchSize (40, 3, FoundLibrary::defaultTarget) == 3
               && FoundLibrary::batchSize (99, 3, 100) == 1
               && FoundLibrary::batchSize (101, 3, 100) == 0
               && FoundLibrary::batchSize (500, 3, 0) == 3, "Zufallsziel und unbegrenzte Sammlung");
        juce::TemporaryFile root;
        FoundLibrary::setFolder (root.getFile().getNonexistentSibling());
        const auto dir = FoundLibrary::categoryFolder (found::ice);
        dir.createDirectory();
        for (int i = 0; i < 105; ++i)
            dir.getChildFile ("test" + juce::String (i) + ".ogg").replaceWithText ("test");
        const auto star = dir.getChildFile ("test104.ogg");
        {
            Rig rig (256);
            auto& lib = rig.proc.foundLibrary;
            auto list = [&] (bool only) {
                lib.browse (found::ice, {}, 0, false, only);
                for (int i = 0; i < 500 && lib.busy(); ++i) juce::Thread::sleep (5);
                return lib.results();
            };
            check (list (false).size() == 105 && lib.setFavourite (star, true), "105 Dateien und Favorit markieren");
            const auto fav = list (true);
            check (fav.size() == 1 && fav.front().file == star && fav.front().favourite, "Favorit erneut vom Datentraeger gelesen");
            check (lib.setFavourite (star, false) && list (true).empty() && list (false).size() == 105,
                   "Favorit entfernen behaelt alle Dateien");
        }
        const auto downloaded = dir.getChildFile ("fs123.ogg");
        downloaded.replaceWithText ("test");
        dir.getChildFile ("fs456.ogg").replaceWithText ("personal import");
        dir.getChildFile ("quellen.json").replaceWithText (
            R"([{"id":"123","file":"fs123.ogg"},{"id":"456","file":"test104.ogg"},{"id":"../7","file":"fs../7.ogg"}])");
        check (FoundLibrary::downloads() == std::set<juce::File> { downloaded },
               "Only verified Freesound files qualify for Empty All Downloads");
        FoundLibrary::folder().deleteRecursively();
        FoundLibrary::setFolder ({});
    }

    // --- Only on request (FL_FREESOUND=1), needs network and the lock: real search and download in a disposable
    // folder ---
    if (std::getenv ("FL_FREESOUND") != nullptr)
    {
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_freesound_test");
        temp.deleteRecursively();
        FoundLibrary::setFolder (temp);
        {
            Rig rig (256);
            auto& lib = rig.proc.foundLibrary;
            auto waitDone = [&]
            {
                juce::String last;
                for (int i = 0; i < 3000 && lib.busy(); ++i)
                {
                    if (lib.status() != last)
                        std::printf ("        %s\n", (last = lib.status()).toRawUTF8());
                    juce::Thread::sleep (100);
                }
            };

            const bool started = lib.fetch ((1u << 0) | (1u << 9) | (1u << 11), FoundLibrary::onlyCc0, 2);
            const bool second = lib.fetch (1u, FoundLibrary::onlyCc0, 1);
            waitDone();
            std::printf ("        %s\n", lib.status().toRawUTF8());
            juce::Thread::sleep (400);
            int oggs = 0;
            juce::int64 bytes = 0;
            for (const auto& f : temp.findChildFiles (juce::File::findFiles, true, "*.ogg"))
            {
                ++oggs;
                bytes += f.getSize();
            }
            const auto credits = FoundLibrary::creditsFile().loadFileAsString();
            check (started && ! second && ! lib.busy() && oggs == 6 && lib.status().startsWith ("Done."),
                   "Freesound: 3 Toepfe, je 2 Klaenge mit CC0 geladen (" + juce::String (oggs) + " Dateien, " + juce::String (bytes / 1024) + " kB), ein zweiter Lauf waehrenddessen wird abgelehnt");
            check (credits.contains ("freesound.org/people/") && credits.contains ("Lizenz CC0") && ! credits.contains ("Lizenz CC BY"),
                   "Quellen.txt nennt Urheber, Lizenz und Adresse (" + juce::String (juce::StringArray::fromLines (credits).size()) + " Zeilen)");

            rig.set ("foundOn", 1.0f);
            rig.set ("foundDensity", 1.0f);
            rig.renderSlow (20.0);
            juce::String names;
            bool attributed = false;
            for (auto& t : rig.proc.foundMixer.tokenNow)
                if (t.load() > 0)
                {
                    const auto info = lib.info (t.load());
                    names << (names.isEmpty() ? "" : ", ") << "\"" << info.name << "\" von " << info.author << " (" << info.license << ")";
                    attributed = attributed || (info.license == "CC0" && info.author != "eigene Datei");
                }
            check (rig.finite && rig.rms > 0.002f && rig.peak < 0.9f && attributed, "die geladenen Klaenge spielen (" + db (rig.rms) + "): " + names);

            // false lock: clear message, nothing is loaded
            const auto badKey = temp.getChildFile ("falsch.key");
            badKey.replaceWithText ("0000000000000000000000000000000000000000");
            FoundLibrary::setKeyFile (badKey);
            lib.fetch (1u << 5, FoundLibrary::onlyCc0, 1);
            waitDone();
            check (lib.status().contains ("rejected the API key") && lib.count (5) == 0, "falscher Schluessel: \"" + lib.status() + "\"");
            FoundLibrary::setKeyFile (temp.getChildFile ("gibt-es-nicht.key"));
            lib.fetch (1u << 5, FoundLibrary::onlyCc0, 1);
            waitDone();
            check (lib.status().startsWith ("Missing API key"), "fehlender Schluessel: \"" + lib.status() + "\"");
            FoundLibrary::setKeyFile ({});
        }
        temp.deleteRecursively();
        FoundLibrary::setFolder ({});
    }

    // --- 11.Equalizer: off means off, an forms the sound, every kind remains finite ---
    {
        Rig plain (256), again (256), unused (256), cut (256), boost (256);
        for (auto* rig : { &unused, &cut })
        {
            rig->set ("eq1Type", 7.0f);         // High Cut
            rig->set ("eq1Freq", 150.0f);
        }
        cut.set ("eqOn", 1.0f);
        boost.set ("eq2Type", 3.0f);            // Bell on the root of A3
        boost.set ("eq2Freq", 220.0f);
        boost.set ("eq2Gain", 12.0f);
        boost.set ("eqOn", 1.0f);
        for (auto* rig : { &plain, &again, &unused, &cut, &boost })
        {
            // An oscillator prevents random beats between the comparison runs.
            rig->set ("oscMix", 0.0f);
            rig->set ("gain", -12.0f);          // Distance from exit protection
            rig->render (1.0, Rig::on ({ 57 }));
        }
        // two runs differ (the oscillators start with the same phase): compared to this scatter
        const auto deltaDb = [] (float a, float b) { return std::abs (juce::Decibels::gainToDecibels (a) - juce::Decibels::gainToDecibels (b)); };
        check (deltaDb (unused.rms, plain.rms) < 0.5f,
               "EQ aus: verstellte Baender aendern nichts (" + db (unused.rms) + " gegen " + db (plain.rms) + ", zwei gleiche Laeufe liegen "
                   + juce::String (deltaDb (again.rms, plain.rms), 2) + " dB auseinander, bitgenau geprueft in eq_test)");
        check (cut.rms < 0.8f * plain.rms && cut.finite, "EQ an, High Cut bei 150 Hz: der Ton wird leiser (" + db (plain.rms) + " auf " + db (cut.rms) + ")");
        check (boost.rms > 1.3f * plain.rms && boost.finite, "EQ an, Bell +12 dB auf dem Grundton: der Ton wird lauter (" + db (plain.rms) + " auf " + db (boost.rms) + ")");

        // All kinds in all bands in the running sound through, plus the controls to stop
        float worst = 0.0f;
        for (int type = 0; type < 8; ++type)
            for (int band = 1; band <= 4; ++band)
            {
                const juce::String n (band);
                boost.set (("eq" + n + "Type").toRawUTF8(), (float) type);
                boost.set (("eq" + n + "Freq").toRawUTF8(), type % 2 == 0 ? 20.0f : 20000.0f);
                boost.set (("eq" + n + "Gain").toRawUTF8(), type % 3 == 0 ? 18.0f : -18.0f);
                boost.set (("eq" + n + "Q").toRawUTF8(), type % 2 == 0 ? 10.0f : 0.2f);
                boost.render (0.05);
                worst = juce::jmax (worst, boost.peak);
            }
        boost.set ("eqOn", 0.0f);
        boost.render (0.3, Rig::off ({ 57 }));
        boost.render (6.0);
        boost.render (0.5);
        check (boost.finite && worst <= 1.0f && boost.peak == 0.0f,
               "32 Wechsel von Art und Reglern im laufenden Ton: endlich, Spitze " + db (worst) + ", nach dem Ton exakt still");
    }

    // Own fugue from a MIDI file: read, play, keep in condition, report errors ---
    {
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_midi_test");
        temp.deleteRecursively();
        temp.createDirectory();
        const int aliveBefore = bach::UserFugue::alive.load();
        {
            // D minor at Tempo 90: melody in quarters, including a bass in whole notes
            const auto file = temp.getChildFile ("Mein Thema.mid");
            {
                juce::MidiMessageSequence track;
                track.addEvent (juce::MidiMessage::tempoMetaEvent (666667), 0.0);
                const int melody[] = { 62, 65, 69, 74, 72, 70, 69, 67, 65, 64, 62, 61, 62, 64, 65, 62 };
                const int bass[] = { 38, 43, 45, 38 };
                for (int i = 0; i < 16; ++i)
                {
                    track.addEvent (juce::MidiMessage::noteOn (1, melody[i], 0.8f), 480.0 * i);
                    track.addEvent (juce::MidiMessage::noteOff (1, melody[i]), 480.0 * (i + 1) - 10.0);
                }
                for (int i = 0; i < 4; ++i)
                {
                    track.addEvent (juce::MidiMessage::noteOn (2, bass[i], 0.8f), 1920.0 * i);
                    track.addEvent (juce::MidiMessage::noteOff (2, bass[i]), 1920.0 * (i + 1) - 10.0);
                }
                track.addEvent (juce::MidiMessage::noteOn (10, 36, 0.8f), 0.0);         // Drums do not count
                track.addEvent (juce::MidiMessage::noteOff (10, 36), 100.0);
                track.updateMatchedPairs();
                juce::MidiFile midi;
                midi.setTicksPerQuarterNote (480);
                midi.addTrack (track);
                juce::FileOutputStream out (file);
                midi.writeTo (out);
            }

            Rig a (256);
            juce::String message;
            const bool ok = a.proc.loadMidiFugue (file, message);
            const auto info = a.proc.midiFugueInfo();
            check (ok && info.loaded() && info.name == "Mein Thema" && info.key == "D-Moll" && info.notes == 16 && info.sourceNotes == 20 && ! info.truncated,
                   "MIDI-Datei gelesen: \"" + info.name + "\", " + message + " (aus " + juce::String (info.sourceNotes) + " Noten, " + juce::String (info.seconds, 2) + " s)");
            check ((int) a.get ("droneFugue") == bach::userChoice && std::abs (a.get ("droneFugueCycle") - 10.67f) < 0.05f,
                   "die eigene Fuge ist gewaehlt, der Durchlauf steht auf der Dauer der Datei (" + juce::String (a.get ("droneFugueCycle"), 2) + " s)");

            a.set ("droneOn", 1.0f);
            a.set ("droneFugueMode", 1.0f);
            a.render (5.0);
            const int noteA = a.proc.drone.fugueNoteNow.load();
            check (a.finite && a.rms > 0.001f && noteA >= 5 && noteA <= 9,
                   "der Drone spielt sie: nach 5 s von 10,67 s laeuft Ton " + juce::String (noteA) + " von 16 (" + db (a.rms) + ")");

            // in the state, the notes themselves are: the file may then be missing
            juce::MemoryBlock state;
            a.proc.getStateInformation (state);
            file.deleteFile();
            Rig b (256);
            b.proc.setStateInformation (state.getData(), (int) state.getSize());
            const auto restored = b.proc.midiFugueInfo();
            b.render (5.0);
            const int noteB = b.proc.drone.fugueNoteNow.load();
            check (restored.loaded() && restored.name == info.name && restored.key == info.key && restored.notes == info.notes
                       && (int) b.get ("droneFugue") == bach::userChoice && noteB == noteA && b.rms > 0.001f,
                   "zweite Instanz aus dem Zustand, Datei geloescht: \"" + restored.name + "\" in " + restored.key + " spielt weiter (Ton " + juce::String (noteB) + ")");

            // Error: the previous fugue remains, the message gives the reason
            const auto broken = temp.getChildFile ("kaputt.mid");
            broken.replaceWithText ("das ist keine MIDI-Datei");
            juce::String why;
            const bool brokenOk = a.proc.loadMidiFugue (broken, why);
            juce::String whyMissing;
            const bool missingOk = a.proc.loadMidiFugue (temp.getChildFile ("gibt-es-nicht.mid"), whyMissing);
            const auto silent = temp.getChildFile ("leer.mid");
            {
                juce::MidiMessageSequence track;
                track.addEvent (juce::MidiMessage::tempoMetaEvent (500000), 0.0);
                juce::MidiFile midi;
                midi.setTicksPerQuarterNote (480);
                midi.addTrack (track);
                juce::FileOutputStream out (silent);
                midi.writeTo (out);
            }
            juce::String whyEmpty;
            const bool emptyOk = a.proc.loadMidiFugue (silent, whyEmpty);
            check (! brokenOk && ! missingOk && ! emptyOk && why.isNotEmpty() && whyMissing.isNotEmpty() && whyEmpty.startsWith ("No notes in")
                       && a.proc.midiFugueInfo().notes == 16,
                   "unlesbare, fehlende und leere Datei werden abgelehnt (\"" + why + "\", \"" + whyEmpty + "\"), die bisherige Fuge bleibt");

            // chosen, but nothing loaded: the drone keeps the mood
            Rig c (256);
            c.set ("droneFugue", (float) bach::userChoice);
            c.set ("droneOn", 1.0f);
            c.render (5.0);
            check (c.finite && c.rms > 0.001f && c.proc.drone.fugueNoteNow.load() == 0 && ! c.proc.midiFugueInfo().loaded(),
                   "Eintrag gewaehlt, aber keine Datei geladen: der Drone klingt mit der Stimmung (" + db (c.rms) + ")");
        }
        check (bach::UserFugue::alive.load() == aliveBefore, "nach dem Abbau ist keine Fuge mehr im Speicher (" + juce::String (bach::UserFugue::alive.load() - aliveBefore) + " uebrig)");
        temp.deleteRecursively();
    }

    // --- 13th effect version: external audio runs through filter, Fat stage, reverb and EQ ---
    {
        std::printf ("\nEffekt-Fassung\n");
        const double rate = 48000.0;
        struct Fx
        {
            explicit Fx (bool effect, int block = 256) : proc (effect), size (block)
            {
                proc.setRateAndBufferSizeDetails (48000.0, block);
                proc.prepareToPlay (48000.0, block);
            }
            void set (const char* id, float v) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); }
            /** Send input (sample, channel) and collect the left and right outputs. */
            void run (double seconds, const std::function<float (long, int)>& input, int blockOverride = 0)
            {
                const int n = blockOverride > 0 ? blockOverride : size;
                juce::AudioBuffer<float> buffer (2, n);
                for (long done = 0; done < (long) (seconds * 48000.0); done += n)
                {
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < n; ++i)
                            buffer.setSample (ch, i, input (pos + i, ch));
                    juce::MidiBuffer midi;
                    proc.processBlock (buffer, midi);
                    for (int i = 0; i < n; ++i) { left.push_back (buffer.getSample (0, i)); right.push_back (buffer.getSample (1, i)); }
                    pos += n;
                }
            }
            double rms (double from, double to) const
            {
                double s = 0; long n = 0;
                for (size_t i = (size_t) (from * 48000.0); i < (size_t) (to * 48000.0) && i < left.size(); ++i) { s += (double) left[i] * left[i]; ++n; }
                return n ? std::sqrt (s / n) : 0.0;
            }
            FilterlaborProcessor proc;
            int size;
            long pos = 0;
            std::vector<float> left, right;
        };
        auto sine = [rate] (double hz, double amp) { return [=] (long n, int) { return (float) (amp * std::sin (juce::MathConstants<double>::twoPi * hz * (double) n / rate)); }; };
        auto dbOf = [] (double v) { return juce::Decibels::gainToDecibels (v, -200.0); };
        auto neutral = [] (Fx& f) { f.set ("cutoff", 18000.0f); f.set ("resonance", 0.0f); f.set ("drive", 0.0f); f.set ("droneFilterMove", 0.0f); f.set ("droneMove", 0.0f); f.set ("droneWidth", 0.0f); };

        {
            Fx fx (true), inst (false);
            check (fx.proc.isEffect() && fx.proc.getTotalNumInputChannels() == 2 && fx.proc.getTotalNumOutputChannels() == 2 && fx.proc.getName() == "Filterlabor FX"
                   && inst.proc.getTotalNumInputChannels() == 0 && inst.proc.getName() == "Filterlabor",
                   "Effekt-Fassung hat einen Stereo-Eingang, das Instrument keinen");
            check (fx.proc.getLatencySamples() == 4 && inst.proc.getLatencySamples() == 2,
                   "gemeldete Latenz: Effekt " + juce::String (fx.proc.getLatencySamples()) + " Samples (hin und zurueck), Instrument " + juce::String (inst.proc.getLatencySamples()));
            check (fx.proc.apvts.getRawParameterValue ("gain")->load() == 0.0f && inst.proc.apvts.getRawParameterValue ("gain")->load() == -6.0f
                   && fx.proc.apvts.getRawParameterValue ("inputOn")->load() > 0.5f, "Grundeinstellung des Effekts: Eingang an, Gain 0 dB");

            // the instrument does not pay attention to what is in the buffer
            inst.run (0.5, sine (220.0, 0.5));
            check (inst.rms (0.0, 0.5) == 0.0, "Instrument: ein Signal im Puffer wird nicht durchgereicht");
        }
        {
            Fx fx (true);
            neutral (fx);
            fx.run (2.0, sine (220.0, 0.25));
            const double gain = dbOf (fx.rms (1.0, 2.0) / (0.25 / std::sqrt (2.0)));
            check (std::abs (gain) < 0.3, "Sinus 220 Hz mit 0,25, Filter offen: Verstaerkung " + juce::String (gain, 2) + " dB");
            check (std::abs (fx.proc.inPeak.load() - 0.25f) < 0.01f, "Anzeige der Spitze am Eingang: " + juce::String (fx.proc.inPeak.load(), 3));

            fx.set ("cutoff", 200.0f);
            fx.run (1.0, sine (220.0, 0.25));       // Letting cutoff set in
            const size_t from = fx.left.size();
            fx.run (1.0, sine (2000.0, 0.25));
            double s = 0; for (size_t i = from + 24000; i < fx.left.size(); ++i) s += (double) fx.left[i] * fx.left[i];
            const double cut = dbOf (std::sqrt (s / 24000.0) / (0.25 / std::sqrt (2.0)));
            check (cut < -50.0, "Cutoff 200 Hz: ein Ton von 2 kHz kommt mit " + juce::String (cut, 1) + " dB heraus");
        }
        {
            // Duration: a crack in, where does it come out?
            Fx fx (true);
            neutral (fx);
            fx.run (0.2, [] (long n, int) { return n == 4800 ? 0.5f : 0.0f; });
            size_t at = 0; float best = 0.0f;
            for (size_t i = 0; i < fx.left.size(); ++i) if (std::abs (fx.left[i]) > best) { best = std::abs (fx.left[i]); at = i; }
            check (at >= 4802 && at <= 4810, "Knack bei Sample 4800 kommt bei Sample " + juce::String ((int) at) + " heraus (gemeldet sind 4, das offene Filter braucht selbst etwas)");
        }
        {
            Fx fx (true);
            neutral (fx);
            fx.set ("inputOn", 0.0f);
            fx.run (1.0, sine (220.0, 0.5));
            check (fx.rms (0.0, 1.0) == 0.0, "Eingang aus, Drone aus: exakte Stille trotz Signal am Eingang");
            fx.set ("inputOn", 1.0f);
            fx.run (1.0, sine (220.0, 0.5));
            check (fx.rms (1.5, 2.0) > 0.2, "Eingang wieder an: das Signal kommt (" + juce::String (dbOf (fx.rms (1.5, 2.0)), 1) + " dB)");
        }
        {
            // reverb on the input: after the end of the sound it sounds like
            Fx fx (true);
            neutral (fx);
            fx.set ("revMix", 0.4f); fx.set ("revDecay", 4.0f);
            fx.run (1.0, sine (330.0, 0.25));
            fx.run (1.0, [] (long, int) { return 0.0f; });
            check (fx.rms (1.5, 2.0) > 1.0e-4, "Hall-Mix 40 %: eine halbe Sekunde nach dem Ton klingt der Hall mit " + juce::String (dbOf (fx.rms (1.5, 2.0)), 1) + " dB");
        }
        {
            // Drive and loud input: the stages of the circuit show saturation, everything remains finite and below
            // 1.0
            Fx fx (true);
            neutral (fx);
            fx.set ("drive", 24.0f); fx.set ("resonance", 0.9f); fx.set ("cutoff", 800.0f); fx.set ("inputLevel", 24.0f); fx.set ("lfoDepth", 4.0f); fx.set ("lfoRate", 9.0f);
            fx.set ("droneOn", 1.0f); fx.set ("fat", 1.0f); fx.set ("revMix", 0.5f); fx.set ("eqOn", 1.0f); fx.set ("eq2Gain", 18.0f);
            juce::Random random (7);
            fx.run (4.0, [&random] (long n, int) { return n % 5000 == 77 ? std::numeric_limits<float>::quiet_NaN() : random.nextFloat() * 2.0f - 1.0f; }, 1024);
            float peak = 0.0f; bool finite = true;
            for (float v : fx.left) { if (! std::isfinite (v)) finite = false; peak = juce::jmax (peak, std::abs (v)); }
            check (finite && peak <= 1.0f && fx.proc.stageSat[0].load() > 0.05f,
                   "alles auf Anschlag, Bloecke von 1024 statt 256, dazu ungueltige Werte am Eingang: endlich, Spitze " + juce::String (peak, 3) + ", Saettigung Stufe 1 " + juce::String (fx.proc.stageSat[0].load(), 2));
        }
        {
            // Condition Between Instrument and Effect Interchangeable
            Fx inst (false), fx (true);
            inst.set ("cutoff", 432.0f); inst.set ("inputLevel", -7.0f); inst.set ("droneMove", 0.33f);
            juce::MemoryBlock state; inst.proc.getStateInformation (state);
            fx.proc.setStateInformation (state.getData(), (int) state.getSize());
            check (std::abs (fx.proc.apvts.getRawParameterValue ("cutoff")->load() - 432.0f) < 0.5f && std::abs (fx.proc.apvts.getRawParameterValue ("inputLevel")->load() + 7.0f) < 0.01f
                   && fx.proc.getParameters().size() == inst.proc.getParameters().size(), "Zustand des Instruments laesst sich im Effekt laden (gleiche Parameter)");
        }
    }

    // --- 14 findings from the review of 14.12.2026: bypass, reset, block without samples, first block, filter
    // envelope curve ---
    {
        std::printf ("\nBypass, Reset und erster Block (Review vom 14.12.2026)\n");
        const double rate = 48000.0;
        auto dbOf = [] (double v) { return juce::Decibels::gainToDecibels (v, -200.0); };

        // Renders blocks and collects the left channel, optionally via processBlockBypassed
        auto run = [] (FilterlaborProcessor& proc, int block, int blocks, bool bypassed, const juce::MidiBuffer& first,
                       std::vector<float>& left, const std::function<float (long, int)>& input = {}, long* position = nullptr)
        {
            juce::AudioBuffer<float> buffer (2, block);
            long local = 0;
            long& pos = position != nullptr ? *position : local;
            for (int b = 0; b < blocks; ++b)
            {
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                        buffer.setSample (ch, i, input ? input (pos + i, ch) : 0.0f);
                juce::MidiBuffer midi;
                if (b == 0)
                    midi.addEvents (first, 0, block, 0);
                if (bypassed) proc.processBlockBypassed (buffer, midi);
                else          proc.processBlock (buffer, midi);
                for (int i = 0; i < block; ++i)
                    left.push_back (buffer.getSample (0, i));
                pos += block;
            }
        };
        auto peakOf = [] (const std::vector<float>& v, size_t from, size_t to)
        {
            float p = 0.0f;
            for (size_t i = from; i < to && i < v.size(); ++i) p = std::max (p, std::abs (v[i]));
            return p;
        };
        auto stepOf = [] (const std::vector<float>& v, size_t from, size_t to)
        {
            float p = 0.0f;
            for (size_t i = std::max<size_t> (from, 1); i < to && i < v.size(); ++i) p = std::max (p, std::abs (v[i] - v[i - 1]));
            return p;
        };

        // Note-off during the bypass: after that, nothing must hang
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            Rig rig (256, sr);
            rig.set ("aRelease", 0.25f);
            std::vector<float> tone, bypass, after;
            run (rig.proc, 256, (int) (0.4 * sr / 256), false, Rig::on ({ 57 }), tone);
            run (rig.proc, 256, (int) (0.5 * sr / 256), true, Rig::off ({ 57 }), bypass);
            run (rig.proc, 256, (int) (2.0 * sr / 256), false, {}, after);
            const float toneStep = stepOf (tone, tone.size() / 2, tone.size());
            std::vector<float> joined (tone.end() - 256, tone.end());
            joined.insert (joined.end(), bypass.begin(), bypass.end());
            check (peakOf (tone, tone.size() / 2, tone.size()) > 0.01f && peakOf (bypass, (size_t) (0.02 * sr), bypass.size()) == 0.0f
                   && peakOf (after, 0, after.size()) == 0.0f && stepOf (joined, 1, joined.size()) < 1.5f * toneStep,
                   juce::String ((int) sr) + " Hz: Taste im Bypass losgelassen, danach haengt nichts (im Bypass nach 20 ms Spitze "
                   + juce::String (peakOf (bypass, (size_t) (0.02 * sr), bypass.size()), 6) + ", danach " + juce::String (peakOf (after, 0, after.size()), 6)
                   + ", groesster Schritt beim Umschalten " + juce::String (stepOf (joined, 1, joined.size()), 4) + " gegen " + juce::String (toneStep, 4) + " im Ton)");
        }

        // reset() stopped tones, a note-off in a block without samples arrives
        {
            Rig rig;
            std::vector<float> tone, after;
            run (rig.proc, 256, 60, false, Rig::on ({ 57, 64 }), tone);
            rig.proc.reset();
            run (rig.proc, 256, 200, false, {}, after);
            check (peakOf (tone, 4000, tone.size()) > 0.01f && peakOf (after, 4800, after.size()) == 0.0f,
                   "reset() beendet gehaltene Toene (0,1 s danach Spitze " + juce::String (peakOf (after, 4800, after.size()), 6) + ")");

            Rig zero;
            zero.set ("aRelease", 0.25f);
            zero.render (0.4, Rig::on ({ 57 }));
            juce::AudioBuffer<float> empty (2, 0);
            juce::MidiBuffer offNow = Rig::off ({ 57 });
            zero.proc.processBlock (empty, offNow);
            const double tail = zero.soundingSeconds (2.0, {}, 1.0e-4f);
            check (tail > 0.15 && tail < 0.35, "Note-off in einem Block ohne Samples: der Ton klingt in " + juce::String (tail * 1000.0, 0) + " ms aus (Release 250 ms)");

            Rig late;
            late.set ("aRelease", 0.25f);
            late.render (0.4, Rig::on ({ 57 }));
            juce::AudioBuffer<float> buffer (2, 256);
            juce::MidiBuffer beyond;
            beyond.addEvent (juce::MidiMessage::noteOff (1, 57), 300);          // behind the end of the block
            buffer.clear();
            late.proc.processBlock (buffer, beyond);
            const double lateTail = late.soundingSeconds (2.0, {}, 1.0e-4f);
            check (lateTail > 0.15 && lateTail < 0.35, "Note-off hinter dem Blockende geht nicht verloren (Ausklang " + juce::String (lateTail * 1000.0, 0) + " ms)");
        }

        // Duration of the first block with 6000 MIDI events (previously 16 to 17 ms, available at 256 samples are
        // 5.33 ms)
        {
            Rig rig;
            juce::MidiBuffer flood;
            for (int i = 0; i < 3000; ++i)
            {
                flood.addEvent (juce::MidiMessage::noteOn (1, 36 + i % 48, 0.8f), i % 256);
                flood.addEvent (juce::MidiMessage::noteOff (1, 36 + (i + 7) % 48), i % 256);
            }
            juce::AudioBuffer<float> buffer (2, 256);
            buffer.clear();
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            rig.proc.processBlock (buffer, flood);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            check (ms < 5.0, "6000 MIDI-Ereignisse in einem Block von 256 Samples: " + juce::String (ms, 2) + " ms (verfuegbar 5,33 ms)");
        }

        // Effect: the first stop of a recording is as loud as the same after one second of advance
        for (int block : { 32, 256, 1024 })
        {
            auto impulseAt = [] (long at) { return [at] (long n, int ch) { return n == at && ch == 0 ? 0.25f : 0.0f; }; };
            auto make = [block] (FilterlaborProcessor& proc)
            {
                proc.setRateAndBufferSizeDetails (48000.0, block);
                proc.prepareToPlay (48000.0, block);
            };
            FilterlaborProcessor cold (true), warm (true);
            make (cold); make (warm);
            std::vector<float> a, b;
            run (cold, block, 4096 / block, false, {}, a, impulseAt (0));
            run (warm, block, (48000 + 4096) / block, false, {}, b, impulseAt (48000 / block * block));
            const float first = peakOf (a, 0, 512), later = peakOf (b, (size_t) (48000 / block * block), (size_t) (48000 / block * block) + 512);
            check (first > 0.01f && std::abs (dbOf (first) - dbOf (later)) < 0.2,
                   "Effekt, Block " + juce::String (block) + ": Impuls im ersten Block " + juce::String (dbOf (first) - dbOf (later), 2) + " dB gegen denselben nach 1 s Vorlauf");
        }

        // Effect with reverb 100% and 250 ms pre-delaying: before the pre-delaying nothing dry comes through
        {
            FilterlaborProcessor fx (true);
            fx.setRateAndBufferSizeDetails (rate, 256);
            fx.prepareToPlay (rate, 256);
            auto set = [&fx] (const char* id, float v) { auto* p = fx.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            set ("revMix", 1.0f); set ("revPreDelay", 250.0f);
            std::vector<float> out;
            run (fx, 256, 150, false, {}, out, [] (long n, int) { return n < 2400 ? 0.4f * (float) std::sin (0.05 * (double) n) : 0.0f; });
            check (peakOf (out, 0, 9600) < 1.0e-5f && peakOf (out, 12000, out.size()) > 1.0e-3f,
                   "Hall 100 %, Vorverzoegerung 250 ms: in den ersten 200 ms Spitze " + juce::String (peakOf (out, 0, 9600), 6) + ", danach der Hall mit " + juce::String (peakOf (out, 12000, out.size()), 3));
        }

        // Effect in the bypass: the input comes out delayed by the reported latency, the switch fades
        {
            FilterlaborProcessor fx (true);
            fx.setRateAndBufferSizeDetails (rate, 256);
            fx.prepareToPlay (rate, 256);
            const int latency = fx.getLatencySamples();
            auto input = [] (long n, int) { return 0.3f * (float) std::sin (0.031 * (double) n) + 0.1f * (float) std::sin (0.4 * (double) n + 1.0); };
            std::vector<float> wet, bypass, back;
            long pos = 0;
            run (fx, 256, 80, false, {}, wet, input, &pos);
            const long bypassStart = pos;
            run (fx, 256, 80, true, {}, bypass, input, &pos);
            run (fx, 256, 80, false, {}, back, input, &pos);
            float worst = 0.0f;
            for (size_t i = 2048; i < bypass.size(); ++i)
                worst = std::max (worst, std::abs (bypass[i] - input (bypassStart + (long) i - latency, 0)));
            std::vector<float> all (wet);
            all.insert (all.end(), bypass.begin(), bypass.end());
            all.insert (all.end(), back.begin(), back.end());
            const float inside = std::max (stepOf (wet, 4096, wet.size()), stepOf (bypass, 2048, bypass.size()));      // the input itself has the larger steps
            const float atSwitch = std::max (stepOf (all, wet.size() - 16, wet.size() + 1024), stepOf (all, wet.size() + bypass.size() - 16, wet.size() + bypass.size() + 1024));
            double diffBack = 0.0;
            for (size_t i = back.size() / 2; i < back.size(); ++i)
                diffBack = std::max (diffBack, (double) std::abs (back[i]));
            check (worst == 0.0f && atSwitch < 1.5f * inside && diffBack > 0.05,
                   "Effekt im Bypass: Ausgang gleich Eingang, um " + juce::String (latency) + " Samples verzoegert (Abweichung " + juce::String (worst, 8)
                   + "), groesster Schritt beim Umschalten " + juce::String (atSwitch, 4) + " gegen " + juce::String (inside, 4) + " im Signal");
        }

        // Filter envelope: two equal notes with pause start equally dark (the envelope was previously still open)
        {
            Rig rig;
            rig.set ("cutoff", 500.0f); rig.set ("resonance", 0.0f); rig.set ("envAmount", 3.0f); rig.set ("keyTrack", 0.0f);
            rig.set ("fAttack", 0.2f); rig.set ("fSustain", 1.0f); rig.set ("fRelease", 3.0f); rig.set ("aRelease", 0.01f);
            rig.set ("osc1Wave", 0.0f); rig.set ("oscMix", 0.0f); rig.set ("subLevel", 0.0f); rig.set ("noiseLevel", 0.0f);
            auto brightness = [&] (const std::vector<float>& v)
            {
                double diff = 0.0, sum = 0.0;                      // Percentage of heights in the first 20 ms
                for (size_t i = 9; i < 969 && i < v.size(); ++i) { diff += (double) (v[i] - v[i - 1]) * (v[i] - v[i - 1]); sum += (double) v[i] * v[i]; }
                return std::sqrt (diff / (sum + 1.0e-20));
            };
            double worst = 1.0, first = 0.0, second = 0.0;
            for (int round = 0; round < 6; ++round)
            {
                std::vector<float> one, gap, two;
                run (rig.proc, 256, 190, false, Rig::on ({ 69 }), one);
                run (rig.proc, 256, 790, false, Rig::off ({ 69 }), gap);          // 4.2 seconds pause
                run (rig.proc, 256, 190, false, Rig::on ({ 69 }), two);
                run (rig.proc, 256, 790, false, Rig::off ({ 69 }), gap);
                const double a = brightness (one), b = brightness (two);
                if (round == 0) { first = a; second = b; }
                worst = std::max (worst, std::max (a / b, b / a));
            }
            check (worst < 1.25, "Filter-Huellkurve beginnt bei jedem Ton von vorn: Helligkeit der ersten 20 ms " + juce::String (first, 3) + " und " + juce::String (second, 3)
                                + " (groesstes Verhaeltnis in sechs Runden " + juce::String (worst, 2) + ")");
        }

        // reported ending: as an effect with high resonance without end, otherwise finally
        {
            FilterlaborProcessor fx (true), inst (false);
            auto set = [] (FilterlaborProcessor& p, const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
            set (fx, "resonance", 0.3f); set (fx, "cutoff", 1200.0f);
            const double normal = fx.getTailLengthSeconds();
            set (fx, "resonance", 0.9f); set (fx, "cutoff", 20.0f); set (fx, "droneMove", 0.0f); set (fx, "droneFilterMove", 0.0f);
            const double ringing = fx.getTailLengthSeconds();
            set (fx, "resonance", 1.0f);
            set (inst, "resonance", 1.0f);
            check (std::isfinite (normal) && normal >= 4.0 && ringing > normal && std::isinf (fx.getTailLengthSeconds()) && std::isfinite (inst.getTailLengthSeconds()),
                   "Ausklang: Effekt normal " + juce::String (normal, 1) + " s, Resonance 90 % bei 20 Hz " + juce::String (ringing, 1) + " s, Resonance 100 % ohne Ende, Instrument " + juce::String (inst.getTailLengthSeconds(), 1) + " s");
        }
    }

    // 15) Renovations of 14.12.2026: Saturation, disentanglement, upsetting, Fade, Sparkle
    {
        // a state from the time before does not know the five parameters: they are then in the basic position, even
        // if they were previously adjusted (dwindling and Sparkle then follow again beat and air)
        Rig a (256);
        a.proc.applyDronePreset (2, true);
        juce::MemoryBlock state;
        a.proc.getStateInformation (state);
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        int removed = 0;
        if (xml != nullptr)
            for (const char* id : { "saturation", "droneThin", "droneDetune", "droneFade", "droneAirLines",
                                    "droneEnsemble", "droneDensity", "droneChange", "droneHold" })
                if (auto* child = xml->getChildByAttribute ("id", id))
                {
                    xml->removeChildElement (child, true);
                    ++removed;
                }
        juce::MemoryBlock old;
        if (xml != nullptr)
            juce::AudioProcessor::copyXmlToBinary (*xml, old);

        Rig b (256);
        b.set ("saturation", 0.2f); b.set ("droneThin", 0.9f); b.set ("droneDetune", 0.1f); b.set ("droneFade", 2.0f); b.set ("droneAirLines", 0.7f);
        b.set ("droneEnsemble", 1); b.set ("droneDensity", 0.3f); b.set ("droneChange", 12); b.set ("droneHold", 1);
        b.proc.setStateInformation (old.getData(), (int) old.getSize());
        check (removed == 9 && b.get ("droneEnsemble") == 0 && b.get ("droneHold") == 0
               && std::abs (b.get ("droneChange") - 32) < 0.001f && std::abs (b.get ("droneDensity") - 0.62f) < 0.0001f,
               "Alte Projekte laden in der Basis mit den Standardwerten des Ensembles");
        check (b.get ("saturation") == 1.0f && b.get ("droneThin") == 0.0f && b.get ("droneDetune") == 1.0f
                   && b.get ("droneFade") == drone::follows && b.get ("droneAirLines") == drone::follows,
               "Zustand ohne die fuenf neuen Parameter: sie stehen in der Grundstellung (Saturation " + juce::String (b.get ("saturation"), 2)
                   + ", Entflechten " + juce::String (b.get ("droneThin"), 2) + ", Verstimmung " + juce::String (b.get ("droneDetune"), 2)
                   + ", Schwinden " + juce::String (b.get ("droneFade"), 2) + ", Glanz " + juce::String (b.get ("droneAirLines"), 2) + ")");

        // same sound: the old state and the new one make the same audio
        auto take = [] (Rig& rig) {
            std::vector<float> out;
            juce::AudioBuffer<float> buffer (2, 256);
            for (int i = 0; i < 1200; ++i)
            {
                juce::MidiBuffer midi;
                buffer.clear();
                rig.proc.processBlock (buffer, midi);
                out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 256);
            }
            return out;
        };
        Rig c (256), d (256);
        c.proc.setStateInformation (state.getData(), (int) state.getSize());
        d.proc.setStateInformation (old.getData(), (int) old.getSize());
        const auto withNew = take (c), withOld = take (d);
        double level = 0;
        for (float v : withNew) level += (double) v * v;
        check (withNew == withOld && level > 0.0, "Zustand mit und ohne die neuen Parameter klingt bitgenau gleich (6,4 s Drone-Preset 2)");

        {
            Rig source, dest;
            source.proc.applyDronePreset (190, true);
            source.set ("droneHold", 1);
            source.set ("droneChange", 17);
            source.set ("droneDensity", 0.34f);
            juce::MemoryBlock saved;
            source.proc.getStateInformation (saved);
            dest.proc.setStateInformation (saved.getData(), (int) saved.getSize());
            check (dest.get ("droneEnsemble") == 1 && dest.get ("droneHold") == 1 && dest.proc.dronePresetChanged()
                   && std::abs (dest.get ("droneChange") - 17) < 0.001f && std::abs (dest.get ("droneDensity") - 0.34f) < 0.001f,
                   "Ensemble, Dichte, Wechsel und Halten werden im Projekt gespeichert");
            dest.proc.reapplyDronePreset();
            check (! dest.proc.dronePresetChanged() && dest.get ("droneHold") == 0 && dest.get ("droneEnsemble") == 1,
                   "Ensemble-Preset stellt den Wandel wieder her");
            dest.set ("droneChange", 8);
            dest.render (9);
            check (dest.proc.drone.intervalNow[3].load() != 17 && dest.proc.drone.intervalNow[1].load() == 0
                   && dest.rms > 0.001f && dest.finite, "Polarnacht im Processor wechselt die obere Stimme bei festem Grundton");
            dest.proc.applyDronePreset (2, false);
            check (dest.get ("droneEnsemble") == 0, "Altes Werkspreset schaltet zurück auf Basis");
        }

        // a factory preset sets the five back, and they count to the star behind the name
        Rig e (256);
        e.proc.applyDronePreset (2, true);
        const bool cleanBefore = ! e.proc.dronePresetChanged();
        e.set ("droneThin", 0.5f);
        const bool starred = e.proc.dronePresetChanged();
        e.set ("saturation", 0.0f); e.set ("droneFade", 1.0f); e.set ("droneAirLines", 0.3f); e.set ("droneDetune", 0.0f);
        e.proc.reapplyDronePreset();
        check (cleanBefore && starred && ! e.proc.dronePresetChanged() && e.get ("droneThin") == 0.0f && e.get ("saturation") == 1.0f
                   && e.get ("droneFade") == drone::follows && e.get ("droneAirLines") == drone::follows && e.get ("droneDetune") == 1.0f,
               "Preset: die neuen Regler zaehlen zum Stern, Reset stellt sie zurueck");

        // everything new at the stop, running drone with played notes: finally, top at 1
        Rig f (256);
        f.proc.applyDronePreset (24, true);
        f.set ("saturation", 0.0f); f.set ("resonance", 1.0f); f.set ("drive", 30.0f); f.set ("droneThin", 1.0f); f.set ("droneDetune", 0.0f);
        f.set ("droneFade", 3.0f); f.set ("droneAirLines", 1.0f); f.set ("droneAir", 1.0f); f.set ("gain", 12.0f);
        f.render (6.0, Rig::on ({ 36, 48, 60, 67 }));
        const float hotPeak = f.peak;
        f.set ("saturation", 0.5f);
        f.render (2.0);
        check (f.finite && hotPeak <= 1.0f && f.peak <= 1.0f, "Saturation 0 mit Resonance 100 %, Drive 30 dB und allen neuen Reglern am Anschlag: endlich, Spitze "
                                                             + juce::String (hotPeak, 3) + " und " + juce::String (f.peak, 3));

        // Reported ending of the effect version: below about 78% saturation, the filter never oscillates itself
        FilterlaborProcessor fx (true);
        auto setFx = [&fx] (const char* id, float v) { auto* q = fx.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        setFx ("resonance", 1.0f);
        const bool endless = std::isinf (fx.getTailLengthSeconds());
        setFx ("saturation", 0.5f);
        const double bounded = fx.getTailLengthSeconds();
        check (endless && std::isfinite (bounded), "Ausklang als Effekt bei Resonance 100 %: mit Saturation 100 % ohne Ende, mit 50 % " + juce::String (bounded, 1) + " s");

        // Findings from the viewing of Codex (docs/codex-converted-review-2026-12-14.md) End: the cutoff of the input
        // reaches down to 5 Hz (filter movement, LFO), was calculated with 20 Hz
        setFx ("saturation", 0.75f); setFx ("cutoff", 20.0f); setFx ("droneFilterMove", 2.0f);
        const double deep = fx.getTailLengthSeconds();
        setFx ("cutoff", 80.0f); setFx ("droneFilterMove", 0.0f); setFx ("droneWidth", 0.0f); setFx ("lfoDepth", 4.0f);
        const double swept = fx.getTailLengthSeconds();
        setFx ("lfoDepth", 0.0f);
        const double still = fx.getTailLengthSeconds();
        check (std::isfinite (deep) && deep > 20.0 && swept > 20.0 && still < 0.25 * swept,
               "Ausklang bei tiefem Cutoff (Saturation 75 %, Resonance 100 %): 20 Hz mit 2 Oktaven Filterbewegung " + juce::String (deep, 1)
                   + " s, 80 Hz mit LFO 4 Oktaven " + juce::String (swept, 1) + " s, 80 Hz ohne Bewegung " + juce::String (still, 1) + " s");

        // Star: at Fade and Sparkle, the state counts first. Two values below zero are both "follow", the step from
        // "follow" to 0% is always a change (for Fade only 3 % of the control path).
        Rig g (256);
        g.proc.applyDronePreset (2, true);
        g.set ("droneFade", -0.05f); g.set ("droneAirLines", -0.02f);
        const bool stillFollows = ! g.proc.dronePresetChanged();
        g.set ("droneFade", 0.0f);
        const bool fadeStar = g.proc.dronePresetChanged();
        g.set ("droneFade", drone::follows); g.set ("droneAirLines", 0.0f);
        const bool linesStar = g.proc.dronePresetChanged();
        check (stillFollows && fadeStar && linesStar, "Stern: \"folgt\" bleibt \"folgt\" (kein Stern), der Wechsel auf 0 % setzt ihn bei Schwinden und bei Glanz");

        // the host reads "follows..." instead of a negative number
        auto* fadeParam = g.proc.apvts.getParameter ("droneFade");
        auto* linesParam = g.proc.apvts.getParameter ("droneAirLines");
        const auto textFollow = fadeParam->getText (0.0f, 32), textValue = fadeParam->getText (fadeParam->convertTo0to1 (1.5f), 32);
        const auto textLines = linesParam->getText (0.0f, 32);
        const float back = fadeParam->convertFrom0to1 (fadeParam->getValueForText ("follows Beating"));
        check (textFollow == "follows Beating" && textValue == "150 %" && textLines == "follows Air" && back == drone::follows,
               "Text fuer den Host: Schwinden \"" + textFollow + "\" und \"" + textValue + "\", Glanz \"" + textLines + "\"");
    }

    std::printf (failures == 0 ? "\nAlle Tests bestanden\n" : "\n%d Tests fehlgeschlagen\n", failures);
    return failures == 0 ? 0 : 1;
}
