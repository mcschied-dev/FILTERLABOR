// Test des Mischers fuer Fundklaenge, ohne JUCE und ohne Dateien: ein Lader im Test legt kuenstliche Klaenge ab.
//   cmake --build build --target found_test && ./build/found_test
#include "../Source/FoundSounds.h"
#include <cstdio>
#include <functional>
#include <string>

namespace
{
int failures = 0;
const double pi = 3.14159265358979323846;

void check (bool ok, const std::string& text)
{
    std::printf ("%s  %s\n", ok ? "OK    " : "FEHLER", text.c_str());
    if (! ok)
        ++failures;
}

std::string num (double v, int digits = 2)
{
    char text[64];
    std::snprintf (text, sizeof (text), "%.*f", digits, v);
    return text;
}

double db (double gain)    { return 20.0 * std::log10 (std::max (gain, 1.0e-10)); }

/** Ein Sinus als Fundklang: Laenge in Sekunden, Frequenz, Abtastrate, Topf. */
found::Sample* makeTone (double seconds, double hz, double rate, int category, bool stereo, int token)
{
    auto* s = new found::Sample();
    s->sampleRate = rate;
    s->category = category;
    s->token = token;
    s->gain = 1.0f;
    s->left.resize ((size_t) (seconds * rate));
    for (size_t i = 0; i < s->left.size(); ++i)
        s->left[i] = 0.5f * (float) std::sin (2.0 * pi * hz * (double) i / rate);
    if (stereo)
        s->right = s->left;
    return s;
}

struct Rig
{
    explicit Rig (double rate = 48000.0) : sampleRate (rate)    { mixer.prepare (rate); }

    ~Rig()
    {
        for (int i = 0; i < found::Mixer::numSlots; ++i)
            delete mixer.collect (i);
    }

    /** Was der Lader tut: Ausgespieltes loeschen, freie Plaetze fuellen. */
    void serve()
    {
        for (int i = 0; i < found::Mixer::numSlots; ++i)
        {
            delete mixer.collect (i);
            if (make && mixer.active() && mixer.wants (i))
            {
                auto* s = make (++made);
                if (! mixer.offer (i, s))
                    delete s;
            }
        }
    }

    /** Rendert und ruft fn (links, rechts, Zeit in Samples) je Sample auf. */
    void render (double seconds, const std::function<void (float, float, long)>& fn = {})
    {
        const int block = 256;
        std::array<float, 256> l, r;
        const long total = (long) (seconds * sampleRate);
        for (long done = 0; done < total; done += block)
        {
            serve();
            l.fill (0.0f);
            r.fill (0.0f);
            mixer.process (l.data(), r.data(), block, params);
            for (int i = 0; i < block; ++i)
            {
                const float a = l[(size_t) i], b = r[(size_t) i];
                if (! std::isfinite (a) || ! std::isfinite (b))
                    finite = false;
                peak = std::max (peak, std::max (std::abs (a), std::abs (b)));
                jump = std::max (jump, std::abs (a - lastL));
                lastL = a;
                if (fn)
                    fn (a, b, clock);
                ++clock;
            }
        }
    }

    found::Mixer mixer;
    found::MixParams params;
    std::function<found::Sample* (int)> make;
    double sampleRate;
    int made = 0;
    long clock = 0;
    float peak = 0.0f, jump = 0.0f, lastL = 0.0f;
    bool finite = true;
};
}

int main()
{
    // Einzeln beschickter Kanal. Die anderen beiden Regler dürfen ihn nicht verändern.
    {
        const auto mask = found::sources (found::hydrophone, found::ice, found::thunder);
        auto measure = [mask] (found::Strip strip, bool curated = true, int category = found::ice)
        {
            found::Mixer m;
            m.prepare (16000);
            found::MixParams p;
            p.on = p.linked = true;
            p.allowed = mask;
            p.strip[0].gain = p.strip[2].gain = 0;
            p.strip[1] = strip;
            auto* s = makeTone (20, 440, 16000, category, true, 1);
            s->curated = curated;
            if (! m.offer (1, s)) { delete s; ++failures; }
            std::array<double, 2> energy {};
            for (int i = 0; i < 800; ++i)
            {
                float l[256] {}, r[256] {}, wetL[256] {}, wetR[256] {};
                m.process (l, r, 256, p, wetL, wetR);
                if (i > 700)
                    for (int n = 0; n < 256; ++n)
                    {
                        energy[0] += l[n] * l[n] + r[n] * r[n];
                        energy[1] += wetL[n] * wetL[n] + wetR[n] * wetR[n];
                    }
            }
            return energy;
        };
        const auto full = measure ({});
        const auto dry = measure ({ 1, 0, 20000, 0 });
        const auto half = measure ({ 0.5f, 0, 20000, 0.5f });
        check (full[0] > 0 && full[0] == full[1] && dry[0] == full[0] && dry[1] == 0,
               "Hallanteil je Kanal von ganz trocken bis voller Send");
        check (std::abs (half[0] / full[0] - 0.25) < 0.001 && std::abs (half[1] / full[1] - 0.0625) < 0.001,
               "Pegel und Send wirken unabhängig auf die mittlere Spur");
        check (measure ({ 1, 3000, 20000 })[0] < full[0] * 0.1 && measure ({ 1, 0, 100 })[0] < full[0] * 0.1,
               "Hoch- und Tiefpass dämpfen den Testton separat");
        check (measure ({ 0 })[0] == 0 && measure ({}, false)[0] == 0 && measure ({}, true, found::thunder)[0] == 0,
               "Stumm, unkuratierte und vertauschte Quellen bleiben stumm");
    }

    // --- 1. Aus: nichts wird angefasst, nichts wird geladen ---
    {
        Rig rig;
        rig.make = [] (int token) { return makeTone (30.0, 440.0, 48000.0, 0, false, token); };
        rig.params.on = false;
        bool touched = false;
        rig.render (5.0, [&] (float l, float r, long) { if (l != 0.0f || r != 0.0f) touched = true; });
        check (! touched && rig.made == 0, "aus: der Ausgang bleibt unberuehrt, kein Klang wird vorbereitet");
    }

    // --- 2. An: Klaenge blenden weich ein, kein Sprung, alles endlich, alles wird wieder geloescht ---
    {
        const int before = found::Sample::alive.load();
        {
            Rig rig;
            rig.make = [] (int token) { return makeTone (24.0, 200.0 + 50.0 * (token % 5), 48000.0, token % 12, token % 2 == 0, token); };
            rig.params.on = true;
            rig.params.level = 1.0f;
            rig.params.density = 1.0f;
            rig.params.toneHz = 20000.0f;

            double early = 0.0, later = 0.0;
            long nEarly = 0, nLater = 0;
            rig.render (120.0, [&] (float l, float, long t)
            {
                if (t < 24000)                  { early += (double) l * l; ++nEarly; }      // erste halbe Sekunde
                else if (t > 480000)            { later += (double) l * l; ++nLater; }      // ab 10 s
            });
            early = std::sqrt (early / (double) nEarly);
            later = std::sqrt (later / (double) nLater);
            // groesster Sprung eines Sinus von 400 Hz mit Amplitude 0,5 je Sample: 0,026. Drei Klaenge zusammen: unter 0,1
            check (rig.finite && rig.jump < 0.1f && rig.peak < 1.6f,
                   "an, Dichte 1: endlich, groesster Sprung von Sample zu Sample " + num (rig.jump, 4) + ", Spitze " + num (rig.peak));
            check (early < 0.02 && later > 0.1, "weiches Einsetzen: erste halbe Sekunde " + num (db (early), 1) + " dB, spaeter " + num (db (later), 1) + " dB");
            check (rig.made >= 6, std::to_string (rig.made) + " Klaenge in 2 Minuten angefordert (jeder 24 s lang, drei Plaetze)");
        }
        check (found::Sample::alive.load() == before, "alle Klaenge wieder geloescht (" + std::to_string (found::Sample::alive.load() - before) + " uebrig)");
    }

    // --- 3. Ausschalten blendet aus, danach exakt still. Wieder an: es geht weiter ---
    {
        Rig rig;
        rig.make = [] (int token) { return makeTone (60.0, 300.0, 48000.0, 1, false, token); };
        rig.params.on = true;
        rig.params.density = 1.0f;
        rig.render (20.0);
        rig.params.on = false;
        rig.jump = 0.0f;
        rig.render (3.5);
        const float fadeJump = rig.jump;
        float after = 0.0f;
        rig.render (2.0, [&] (float l, float r, long) { after = std::max (after, std::max (std::abs (l), std::abs (r))); });
        rig.params.on = true;
        float again = 0.0f;
        rig.render (8.0, [&] (float l, float, long) { again = std::max (again, std::abs (l)); });
        check (after == 0.0f && fadeJump < 0.05f && again > 0.05f,
               "ausschalten: Sprung beim Ausblenden " + num (fadeJump, 4) + ", danach Spitze " + num (after, 6) + ", nach dem Einschalten wieder " + num (again));
    }

    // --- 4. Topf abwaehlen: laufende Klaenge aus dem Topf blenden aus, neue aus dem Topf kommen nicht ---
    {
        Rig rig;
        rig.make = [] (int token) { return makeTone (60.0, 300.0, 48000.0, 3, false, token); };
        rig.params.on = true;
        rig.params.density = 1.0f;
        rig.render (20.0);
        const int tokenBefore = rig.mixer.tokenNow[0].load() + rig.mixer.tokenNow[1].load() + rig.mixer.tokenNow[2].load();
        rig.params.allowed = 0xfffu & ~(1u << 3);
        rig.jump = 0.0f;
        rig.render (13.0);                              // laengste Blende 12 s
        float after = 0.0f;
        rig.render (5.0, [&] (float l, float r, long) { after = std::max (after, std::max (std::abs (l), std::abs (r))); });
        check (tokenBefore > 0 && after < 1.0e-4f && rig.jump < 0.05f,
               "Topf abgewaehlt: nach hoechstens 13 s still (Spitze " + num (after, 6) + "), ohne Sprung (" + num (rig.jump, 4) + ")");
    }

    // --- 5. Dichte: bei 1 klingt fast immer etwas, bei 0 gibt es lange Pausen ---
    {
        auto sounding = [] (float density)
        {
            Rig rig;
            rig.make = [] (int token) { return makeTone (20.0, 300.0, 48000.0, 0, false, token); };
            rig.params.on = true;
            rig.params.density = density;
            long active = 0, total = 0;
            float window = 0.0f;
            rig.render (600.0, [&] (float l, float, long t)
            {
                window = std::max (window, std::abs (l));
                if (t % 4800 == 4799)
                {
                    if (window > 0.01f) ++active;
                    ++total;
                    window = 0.0f;
                }
            });
            return (double) active / (double) total;
        };
        const double dense = sounding (1.0f), sparse = sounding (0.0f);
        check (dense > 0.9 && sparse < 0.75 && sparse > 0.1,
               "Dichte: bei 1 klingt in " + num (100.0 * dense, 0) + " % der Zeit etwas, bei 0 in " + num (100.0 * sparse, 0) + " %");
    }

    // --- 6. Tonhoehe bleibt bei anderer Abtastrate erhalten, Pegel folgt dem Regler ---
    {
        auto measure = [] (double sourceRate, double engineRate, float level, double& hz)
        {
            Rig rig (engineRate);
            // nur der erste Klang toent, alle weiteren sind leer und werden uebersprungen: so ueberlagert sich nichts
            rig.make = [sourceRate] (int token) { return makeTone (token == 1 ? 40.0 : 0.0, 1000.0, sourceRate, 0, true, token); };
            rig.params.on = true;
            rig.params.level = level;
            rig.params.density = 1.0f;
            rig.params.toneHz = 20000.0f;
            rig.render (14.0);                          // ein Klang ist voll eingeblendet, der zweite setzt erst spaeter ein
            double sum = 0.0;
            long crossings = 0, n = 0;
            float last = 0.0f;
            rig.render (2.0, [&] (float l, float, long)
            {
                if (last <= 0.0f && l > 0.0f) ++crossings;
                last = l;
                sum += (double) l * l;
                ++n;
            });
            hz = (double) crossings * engineRate / (double) n;
            return std::sqrt (sum / (double) n);
        };
        double hzA = 0.0, hzB = 0.0, hzC = 0.0;
        const double full = measure (44100.0, 48000.0, 1.0f, hzA);
        const double half = measure (44100.0, 48000.0, 0.5f, hzB);
        measure (48000.0, 96000.0, 1.0f, hzC);
        check (std::abs (hzA - 1000.0) < 1.0 && std::abs (hzC - 1000.0) < 1.0,
               "Tonhoehe: 1000 Hz aus 44,1 kHz bei 48 kHz ergibt " + num (hzA, 1) + " Hz, aus 48 kHz bei 96 kHz " + num (hzC, 1) + " Hz");
        check (std::abs (db (half / full) + 6.02) < 0.1 && std::abs (hzB - hzA) < 1.0, "Pegel halbiert: " + num (db (half / full)) + " dB");
    }

    // --- 7. Farbe: der Tiefpass daempft hohe Toene, tiefe Toene unter 60 Hz nimmt der Hochpass weg ---
    {
        auto level = [] (double hz, float tone)
        {
            Rig rig;
            rig.make = [hz] (int token) { return makeTone (token == 1 ? 60.0 : 0.0, hz, 48000.0, 0, false, token); };
            rig.params.on = true;
            rig.params.density = 1.0f;
            rig.params.toneHz = tone;
            rig.render (14.0);
            double sum = 0.0;
            long n = 0;
            rig.render (2.0, [&] (float l, float r, long) { sum += (double) l * l + (double) r * r; ++n; });
            return std::sqrt (sum / (double) n);
        };
        const double open = level (4000.0, 20000.0f), dark = level (4000.0, 500.0f);
        const double mid = level (600.0, 20000.0f), low = level (15.0, 20000.0f);
        // erwartet aus den Filtern erster Ordnung: 4 kHz bei Eckfrequenz 500 Hz rund -18 dB, 15 Hz am Hochpass bei 60 Hz -12,3 dB
        check (std::abs (db (dark / open) + 18.0) < 1.5 && std::abs (db (low / mid) + 12.3) < 1.0,
               "Farbe 500 Hz daempft 4 kHz um " + num (-db (dark / open), 1) + " dB, der Hochpass daempft 15 Hz um " + num (-db (low / mid), 1) + " dB");
    }

    // --- 8. Leere und sehr kurze Klaenge schaden nicht ---
    {
        const int before = found::Sample::alive.load();
        {
            Rig rig;
            rig.make = [] (int token) { return makeTone (token % 2 == 0 ? 0.0 : 0.0005, 300.0, 48000.0, 0, false, token); };
            rig.params.on = true;
            rig.params.density = 1.0f;
            rig.render (5.0);
            check (rig.finite && rig.peak == 0.0f && rig.made > 3, "leere und winzige Klaenge: uebersprungen, Ausgang still (" + std::to_string (rig.made) + " angeboten)");
        }
        check (found::Sample::alive.load() == before, "auch davon ist nichts uebrig");
    }

    // --- Review vom 14.12.2026: ein laufender Klang behaelt seine Tonhoehe, wenn die Abtastrate wechselt ---
    {
        Rig rig (48000.0);
        rig.make = [] (int token) { return makeTone (110.0, 440.0, 48000.0, 0, false, token); };
        rig.params.on = true;
        rig.params.level = 1.0f;
        rig.params.density = 1.0f;
        rig.params.toneHz = 20000.0f;
        auto pitch = [&] (double seconds)
        {
            long crossings = 0, n = 0;
            float last = 0.0f;
            rig.render (seconds, [&] (float l, float, long) { if (last <= 0.0f && l > 0.0f) ++crossings; last = l; ++n; });
            return (double) crossings * rig.sampleRate / (double) n;
        };
        rig.render (14.0);                      // alle Plaetze sind eingeblendet
        const double before = pitch (2.0);
        rig.mixer.prepare (96000.0);            // der Host wechselt die Abtastrate
        rig.sampleRate = 96000.0;
        const double after = pitch (2.0);
        check (std::abs (before - 440.0) < 1.0 && std::abs (after - 440.0) < 1.0,
               "Wechsel von 48 auf 96 kHz im laufenden Klang: " + num (before, 1) + " Hz davor, " + num (after, 1) + " Hz danach (vorher 880 Hz)");
    }

    std::printf (failures == 0 ? "\nAlle Tests bestanden\n" : "\n%d Tests fehlgeschlagen\n", failures);
    return failures == 0 ? 0 : 1;
}
