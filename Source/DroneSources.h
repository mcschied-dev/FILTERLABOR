#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include "Oscillator.h"

/**
    Tongeneratoren fuer die Schichten des Drones. Reines C++ ohne JUCE (siehe tests/drone_test.cpp).

    Klassisch    zwei leicht verstimmte Oszillatoren (sitzt in DroneEngine, wie bisher)
    Schwarm      sieben verstimmte Oszillatoren, im Panorama verteilt
    Obertoene    harmonische Teiltoene, jeder schwillt fuer sich an und ab
    Atem         dieselben Teiltoene als schmalbandiges Rauschen, wie angeblasen oder gestrichen
    Chor         harmonische Teiltoene unter einer Formant-Huellkurve, die zwischen Vokalen wandert
    Klangschale  unharmonische Moden, jede als schwebendes Linienpaar

    Hintergrund: Ein Saegezahn ist ein starres Paket. Alle Obertoene haengen in Phase und Pegel fest
    aneinander, und die Schwebung zweier Saegezaehne flattert mit der Ordnung des Obertons immer
    schneller. Die Teiltonbank loest das auf: jeder Teilton ist ein eigener Sinus mit eigener
    langsamer Bewegung, je Kanal getrennt, und die Geschwindigkeit dieser Bewegung haengt nicht an
    seiner Ordnung.
*/
namespace drone
{
    enum Source { classic = 0, swarm, overtones, breath, choir, bowl, numSources };

    inline uint32_t xorshift (uint32_t& s) noexcept
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return s;
    }
    inline float uniform01 (uint32_t& s) noexcept   { return (float) (xorshift (s) >> 8) * (1.0f / 16777216.0f); }
    inline float bipolar (uint32_t& s) noexcept     { return uniform01 (s) * 2.0f - 1.0f; }

    /** Annaehernd normalverteilt, Varianz 1 (Summe aus vier Gleichverteilungen). */
    inline float gauss (uint32_t& s) noexcept
    {
        return (uniform01 (s) + uniform01 (s) + uniform01 (s) + uniform01 (s) - 2.0f) * 1.7320508f;
    }

    /** Weiche Zufallskurve zwischen -1 und 1. */
    struct Wanderer
    {
        void start (float periodSeconds, uint32_t& seed) noexcept
        {
            period = periodSeconds;
            from = next (seed);
            to = next (seed);
            phase = (double) (xorshift (seed) >> 8) * (1.0 / 16777216.0);
            length = 0.6f + 0.8f * (float) (xorshift (seed) >> 8) * (1.0f / 16777216.0f);
        }

        float advance (float seconds, uint32_t& seed) noexcept
        {
            // double: bei langsamem Tempo sind die Schritte kleiner als die Aufloesung von float
            phase += (double) seconds / (double) (period * length);
            while (phase >= 1.0)
            {
                phase -= 1.0;
                from = to;
                to = next (seed);
                length = 0.6f + 0.8f * (float) (xorshift (seed) >> 8) * (1.0f / 16777216.0f);
            }
            const float x = (float) phase;
            const float t = x * x * (3.0f - 2.0f * x);                 // weiche Uebergaenge
            return from + (to - from) * t;
        }

        static float next (uint32_t& seed) noexcept   { return (float) (xorshift (seed) >> 8) * (2.0f / 16777216.0f) - 1.0f; }

        float period = 60.0f, length = 1.0f, from = 0.0f, to = 0.0f;
        double phase = 0.0;
    };

    /** Wert der Parameter Schwinden und Glanz fuer "folgt" (Schwinden folgt der Schwebung, Glanz der Luft): das untere
        Ende ihres Bereichs. So bleiben alte Projekte, Presets und Automationen, die nur Schwebung und Luft kennen, wie sie waren. */
    constexpr float follows = -0.1f;

    /** Ein Wert unter null heisst "folgt". Die kleine Schwelle faengt Rundung beim Umrechnen des Parameters ab. */
    inline bool isFollowing (float v) noexcept { return v < -0.001f; }

    /** Ein Schritt einer Glaettung auf ein Ziel, der sicher ankommt: rastet ein, wenn der Rest klein ist oder der Schritt
        in einfacher Genauigkeit nichts mehr aendert (bei sehr hohen Abtastraten bliebe der Wert sonst kurz vor dem Ziel
        stehen, Befund von Codex am 14.12.2026). */
    inline float approach (float now, float goal, float coeff) noexcept
    {
        const float next = now + coeff * (goal - now);
        return (next == now || std::fabs (goal - next) < 1.0e-4f) ? goal : next;
    }

    /** Was eine Quelle im Steuertakt wissen muss. */
    struct SourceControl
    {
        double f0 = 110.0;              // Grundfrequenz der Schicht in Hz
        double sampleRate = 192000.0;
        float  realSeconds = 0.0003f;   // Dauer eines Steuertakts
        float  wanderSeconds = 0.0003f; // dieselbe Dauer, mit Bewegung und Tempo skaliert (fuer die Wanderer)
        float  depth = 0.5f;            // Tiefe der Bewegung 0..1
        float  beat = 1.0f;             // Regler Schwebung 0..3
        float  smooth = 0.0f;           // Glaette 0..1 (0 = aus)
        float  width = 0.7f;            // Stereobreite dieser Schicht 0..1
        float  pan = 0.0f;              // Lage der Schicht im Panorama, -1..1
        int    interval = 64;           // Samples je Steuertakt
        float  detune = 1.0f;           // Verstimmung 0..1: feste Verstimmung der Teiltoene, eigene Drift der Schwarmstimmen (1 = wie bisher)
        float  fading = -1.0f;          // Schwinden 0..3: Tempo der zufaelligen Huellkurven der Teiltonbank, negativ = folgt der Schwebung
        float  thinCoeff = 0.0f;        // Entflechten: Glaettung der Absenkung je Steuertakt (rund 300 ms)
    };

    /**
        Glaette: bis wohin eine Schicht mit der Grundfrequenz f0 ihre Teiltoene behaelt. Bei voller Glaette liegt die
        Ecke dort, wo benachbarte Harmonische noch einzeln zu hoeren sind (36 Hz: 100 Hz, 73 Hz: 285 Hz, 110 Hz: 520 Hz,
        220 Hz: 1,45 kHz, 440 Hz: 4 kHz), darueber fallen sie mit 12 dB je Oktave. Darueber wuerden sie mit der
        Grundfrequenz schweben, und genau das klingt bei tiefen Toenen rau. Mit kleinerer Glaette rueckt die Ecke nach
        oben (bei 50 % das 2,4-fache, bei 25 % das 7-fache), bei 0 gibt es sie nicht.
    */
    inline double smoothCutoff (double f0, float smooth) noexcept
    {
        const double f = f0 < 20.0 ? 20.0 : f0;
        const double rest = 1.0 - (double) smooth;
        return f * 2.8 * std::pow (f / 36.0, 0.47) * std::exp2 (5.0 * rest * rest);
    }

    //==============================================================================
    /**
        Bis zu 16 Teiltoene. Jeder ist ein Zeiger, der je Sample um seine Frequenz weitergedreht wird,
        mal einer komplexen Huellkurve je Kanal. Die Huellkurve besteht aus einem festen Anteil
        (ruhiger Ton), einem Anteil aus tiefpassgefiltertem komplexem Rauschen (der Teilton wird zu
        schmalbandigem Rauschen um seine Frequenz, Betrag und Phase wandern) und einer langsamen
        Schwellung. Zwischen zwei Steuertakten laeuft sie linear.
    */
    class PartialBank
    {
    public:
        static constexpr int maxPartials = 16;

        void prepare (uint32_t seed) noexcept
        {
            rng = seed ? seed : 1u;
            setSource (overtones);
        }

        /** Nur aufrufen, wenn die Schicht gerade still ist: die Huellkurven beginnen bei null. */
        void setSource (int newSource) noexcept
        {
            source = newSource;
            count = 0;
            vowel.start (23.0f, rng);

            auto add = [this] (float ratio, float amp, float offsetHz, float panOffset)
            {
                if (count >= maxPartials)
                    return;
                auto& p = partials[(size_t) count++];
                p = Partial();
                const float cents = 1.5f * bipolar (rng);                                               // kleine feste Verstimmung
                p.ratio = (double) ratio * std::pow (2.0, (double) cents / 1200.0);
                p.base = (double) ratio;
                p.cents = cents;
                p.amp = amp;
                p.offsetHz = offsetHz;
                p.panOffset = panOffset;
                p.phaseOffset = 0.75f * 3.14159265f * bipolar (rng);
                p.order = ratio;
                const double angle = 6.283185307179586 * (double) uniform01 (rng);
                p.re = std::cos (angle);
                p.im = std::sin (angle);
                p.swell.start (8.0f + 22.0f * uniform01 (rng), rng);
                for (auto& v : p.z)
                    v = 0.70710678f * gauss (rng);
            };

            switch (source)
            {
                case breath:
                    // ungerade Teiltoene staerker, wie eine angeblasene Roehre
                    for (int n = 1; n <= 12; ++n)
                        add ((float) n, std::pow ((float) n, -1.3f) * ((n & 1) ? 1.0f : 0.55f), 0.0f, 0.8f * bipolar (rng));
                    fading = 1.0f;  swellDepth = 0.55f;  bandwidth = 0.6f;  growth = 0.35f;
                    break;

                case choir:
                    for (int n = 1; n <= 16; ++n)
                        add ((float) n, 1.0f, 0.0f, 0.7f * bipolar (rng));
                    fading = 0.6f;  swellDepth = 0.4f;   bandwidth = 0.5f;  growth = 0.5f;
                    break;

                case bowl:
                {
                    // Moden einer Klangschale, jede doppelt: die beiden Linien liegen Bruchteile eines Hertz auseinander
                    const float ratios[5] = { 1.0f, 2.76f, 5.12f, 7.96f, 11.2f };
                    const float amps[5]   = { 1.0f, 0.55f, 0.32f, 0.18f, 0.10f };
                    const float split[5]  = { 0.35f, 0.6f, 0.9f, 1.3f, 1.7f };
                    for (int m = 0; m < 5; ++m)
                    {
                        add (ratios[m], amps[m], 0.0f, -0.7f);
                        add (ratios[m], 0.7f * amps[m], split[m], 0.7f);
                        partials[(size_t) count - 1].ratio = partials[(size_t) count - 2].ratio;    // das Paar teilt sich die Verstimmung der Mode
                        partials[(size_t) count - 1].cents = partials[(size_t) count - 2].cents;
                    }
                    fading = 0.12f; swellDepth = 0.7f;   bandwidth = 0.15f; growth = 0.0f;
                    break;
                }

                default:        // overtones
                {
                    // eine Auswahl der Reihe statt aller 16: weniger Linien, mehr Luft dazwischen
                    const int orders[10] = { 1, 2, 3, 4, 5, 6, 8, 10, 12, 16 };
                    for (int n : orders)
                        add ((float) n, std::pow ((float) n, -1.2f), 0.0f, 0.8f * bipolar (rng));
                    fading = 0.2f;  swellDepth = 0.95f;  bandwidth = 0.25f; growth = 0.0f;
                    break;
                }
            }
        }

        int currentSource() const noexcept      { return source; }

        // --- Entflechten: der Drone liest die Linien und stellt je Teilton eine Absenkung (DroneEngine.h, thinSearch) ---
        int lineCount() const noexcept                  { return count; }
        double lineHz (int i) const noexcept            { return partials[(size_t) i].freq; }
        float lineLevel (int i) const noexcept          { return partials[(size_t) i].level; }      // ruhender Pegel ohne Absenkung
        float lineOrder (int i) const noexcept          { return partials[(size_t) i].order; }
        float lineThin (int i) const noexcept           { return partials[(size_t) i].thin; }
        void setThin (int i, float gain) noexcept       { partials[(size_t) i].thinTarget = gain; }
        void releaseThin() noexcept                     { for (auto& p : partials) p.thinTarget = 1.0f; }
        void resetThin() noexcept                       { for (auto& p : partials) p.thin = p.thinTarget = 1.0f; }

        void control (const SourceControl& c) noexcept
        {
            const float vowelPos = 2.0f + 2.0f * vowel.advance (c.wanderSeconds, rng);          // 0..4
            const float depth = swellDepth * (0.25f + 0.75f * c.depth);
            const float alpha = 0.28f * 3.14159265f * c.width;                                  // wie verschieden die Kanaele schwinden
            const float ca = std::cos (alpha), sa = std::sin (alpha);
            const float steady = 1.0f - fading;
            const float mix = 1.0f / std::sqrt (steady * steady + fading * fading);
            const double limit = 0.085 * c.sampleRate;                                          // ca. 16 kHz bei 192 kHz
            const float perSample = 1.0f / (float) c.interval;

            // Glaette: Teiltoene oberhalb der Ecke fallen mit 12 dB je Oktave, dazu eine steilere Neigung der Reihe
            // und beim Chor weniger Sockel zwischen den Formanten
            const bool smoothing = c.smooth > 0.001f;
            const double corner = smoothing ? smoothCutoff (c.f0, c.smooth) : 0.0;
            const float floorLevel = 0.02f - 0.017f * c.smooth;

            // Lautstaerke unabhaengig davon, wie viele Teiltoene gerade klingen
            float sum = 0.0f, sumPlain = 0.0f;
            float amps[maxPartials];
            for (int i = 0; i < count; ++i)
            {
                auto& p = partials[(size_t) i];
                // Verstimmung: bei 100 % das gespeicherte Verhaeltnis (bitgenau wie bisher), darunter anteilig, bei 0 rein
                const double ratio = c.detune >= 1.0f ? p.ratio : p.base * std::exp2 ((double) (c.detune * p.cents) / 1200.0);
                const double f = c.f0 * ratio + (double) (p.offsetHz * c.beat);
                p.freq = f;
                float a = (f > 12.0 && f < limit) ? p.amp : 0.0f;
                if (source == choir)
                    a *= formant ((float) f, vowelPos, floorLevel);
                sumPlain += a * a;
                if (smoothing)
                {
                    const double q = f / corner;
                    a *= (float) (1.0 / std::sqrt (1.0 + q * q * q * q)) * std::pow (p.order, -0.5f * c.smooth);
                }
                amps[i] = a;
                sum += a * a;
            }
            // was die Glaette wegnimmt, wird hoechstens um 3 dB ausgeglichen: sonst traeten die verbliebenen Linien hervor
            const float energy = sum > 0.5f * sumPlain ? sum : 0.5f * sumPlain;
            const float scale = energy > 1.0e-12f ? 0.8f / std::sqrt (energy) : 0.0f;
            // Schwinden: eigener Regler oder wie bisher die Schwebung
            const float fadeRate = c.fading < 0.0f ? c.beat : c.fading;

            for (int i = 0; i < count; ++i)
            {
                auto& p = partials[(size_t) i];

                // Zeiger: Drehung je Sample, Betrag nachstellen
                const double w = 6.283185307179586 * p.freq / c.sampleRate;
                p.cw = std::cos (w);
                p.sw = std::sin (w);
                const double fix = 1.5 - 0.5 * (p.re * p.re + p.im * p.im);
                p.re *= fix;
                p.im *= fix;

                // komplexes Tiefpassrauschen, zwei Stufen, Varianz 1: Mitte und Seite
                // Breite der Linie in Hz, nach oben begrenzt: schneller wuerde aus dem Schwinden ein Flattern
                const float wanted = bandwidth * fadeRate * (growth > 0.0f ? std::pow (p.order, growth) : 1.0f);
                const float hz = wanted < 2.5f ? wanted : 2.5f;
                const float a = 1.0f - std::exp (-6.2831853f * 0.78f * hz * c.realSeconds);
                if (a > 1.0e-9f)
                {
                    const float b = 1.0f - a;
                    const float sigma = std::sqrt (0.5f * (2.0f - a) * (2.0f - a) * (2.0f - a) / (a * (1.0f + b * b)));
                    for (int k = 0; k < 4; ++k)
                    {
                        p.z[k] += a * (sigma * gauss (rng) - p.z[k]);
                        p.z[4 + k] += a * (p.z[k] - p.z[4 + k]);
                    }
                }
                const float mRe = p.z[4], mIm = p.z[5], sRe = p.z[6], sIm = p.z[7];

                float g = scale * amps[i] * mix * (1.0f - depth * (0.5f + 0.5f * p.swell.advance (c.wanderSeconds, rng)));

                // Entflechten: die Absenkung laeuft geglaettet auf ihr Ziel und sitzt hinter dem Ausgleich der Lautstaerke
                // (was abgesenkt wird, fehlt im Pegel). Ohne Absenkung bleibt g unberuehrt.
                p.level = scale * amps[i];
                if (p.thin != p.thinTarget)
                    p.thin = approach (p.thin, p.thinTarget, c.thinCoeff);
                if (p.thin != 1.0f)
                    g *= p.thin;

                float pan = c.pan + c.width * p.panOffset;
                pan = pan < -1.0f ? -1.0f : (pan > 1.0f ? 1.0f : pan);
                const float gl = g * std::sqrt (0.5f * (1.0f - pan)), gr = g * std::sqrt (0.5f * (1.0f + pan));

                // der ruhige Anteil liegt links und rechts in der Phase versetzt: breit, ohne im Panorama zu springen
                const float half = 0.5f * c.width * p.phaseOffset;
                const float sRe2 = steady * std::cos (half), sIm2 = steady * std::sin (half);

                const float target[4] = { gl * (sRe2 + fading * (ca * mRe + sa * sRe)), gl * ( sIm2 + fading * (ca * mIm + sa * sIm)),
                                          gr * (sRe2 + fading * (ca * mRe - sa * sRe)), gr * (-sIm2 + fading * (ca * mIm - sa * sIm)) };
                for (int k = 0; k < 4; ++k)
                    p.de[k] = (target[k] - p.e[k]) * perSample;
            }
        }

        /** Ein Sample, wird auf l und r addiert. */
        void render (float& l, float& r) noexcept
        {
            for (int i = 0; i < count; ++i)
            {
                auto& p = partials[(size_t) i];
                const double re = p.re * p.cw - p.im * p.sw;
                p.im = p.re * p.sw + p.im * p.cw;
                p.re = re;
                p.e[0] += p.de[0];  p.e[1] += p.de[1];  p.e[2] += p.de[2];  p.e[3] += p.de[3];
                const float x = (float) p.re, y = (float) p.im;
                l += p.e[0] * x - p.e[1] * y;
                r += p.e[2] * x - p.e[3] * y;
            }
        }

    private:
        struct Partial
        {
            double re = 1.0, im = 0.0, cw = 1.0, sw = 0.0, ratio = 1.0, freq = 0.0;
            float e[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, de[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // Huellkurve L re, L im, R re, R im und ihr Schritt
            float z[8] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };               // Rauschen: Stufe 1 und 2, je Mitte re, im, Seite re, im
            float amp = 0.0f, offsetHz = 0.0f, panOffset = 0.0f, phaseOffset = 0.0f, order = 1.0f;
            double base = 1.0;                              // Verhaeltnis ohne Verstimmung
            float cents = 0.0f;                             // feste Verstimmung in Cent bei Verstimmung 100 %
            float level = 0.0f;                             // ruhender Pegel aus dem letzten Steuertakt
            float thin = 1.0f, thinTarget = 1.0f;           // Entflechten: Absenkung als Faktor und ihr Ziel
            Wanderer swell;
        };

        /** Formant-Huellkurve: drei Resonanzen, die zwischen fuenf Vokalen (U, O, A, E, I) wandern. */
        static float formant (float hz, float position, float floorLevel) noexcept
        {
            static const float table[5][3] = { { 320.0f, 750.0f, 2300.0f }, { 450.0f, 800.0f, 2600.0f }, { 700.0f, 1150.0f, 2600.0f },
                                               { 450.0f, 1900.0f, 2550.0f }, { 290.0f, 2250.0f, 2950.0f } };
            const float pos = position < 0.0f ? 0.0f : (position > 3.999f ? 3.999f : position);
            const int v = (int) pos;
            const float t = pos - (float) v;
            const float gains[3] = { 1.0f, 0.35f, 0.12f }, widths[3] = { 90.0f, 110.0f, 160.0f };
            float sum = floorLevel + 0.5f / (1.0f + (hz / 250.0f) * (hz / 250.0f));      // der Grundton bleibt auch unter dem ersten Formanten da
            for (int k = 0; k < 3; ++k)
            {
                const float centre = table[v][k] + t * (table[v + 1][k] - table[v][k]);
                const float d = (hz - centre) / widths[k];
                sum += gains[k] / (1.0f + d * d);
            }
            return sum;
        }

        std::array<Partial, maxPartials> partials;
        Wanderer vowel;
        int source = overtones, count = 0;
        float fading = 0.2f, swellDepth = 0.9f, bandwidth = 0.25f, growth = 0.0f;
        uint32_t rng = 1u;
    };

    //==============================================================================
    /** Sieben verstimmte Oszillatoren mit eigener leichter Drift, im Panorama verteilt. */
    class Swarm
    {
    public:
        static constexpr int numVoices = 7;

        void prepare (uint32_t seed) noexcept
        {
            rng = seed ? seed : 1u;
            for (int v = 0; v < numVoices; ++v)
            {
                osc[v].setPhase ((double) uniform01 (rng));
                drift[v].start (13.0f + 4.0f * (float) v, rng);
                gl[v] = gr[v] = 0.0f;
            }
        }

        /** spreadCents: Abstand der aeussersten Stimme von der Mitte bei Schwebung 1. */
        void control (const SourceControl& c, float spreadCents) noexcept
        {
            static const float offset[numVoices] = { 0.0f, -0.21f, 0.24f, -0.55f, 0.5f, -1.0f, 0.93f };
            static const float place[numVoices]  = { 0.0f, -0.35f, 0.35f, 0.7f, -0.7f, -1.0f, 1.0f };
            static const float level[numVoices]  = { 1.0f, 0.8f, 0.8f, 0.7f, 0.7f, 0.6f, 0.6f };

            for (int v = 0; v < numVoices; ++v)
            {
                // Verstimmung skaliert die eigene Drift der Stimmen, die Spreizung bleibt bei der Schwebung
                const float cents = c.detune >= 1.0f ? spreadCents * c.beat * offset[v] + 3.0f * c.depth * drift[v].advance (c.wanderSeconds, rng)
                                                     : spreadCents * c.beat * offset[v] + c.detune * (3.0f * c.depth * drift[v].advance (c.wanderSeconds, rng));
                osc[v].setIncrement (c.f0 * std::pow (2.0, (double) cents / 1200.0) / c.sampleRate);

                float pan = c.pan + c.width * place[v];
                pan = pan < -1.0f ? -1.0f : (pan > 1.0f ? 1.0f : pan);
                const float g = 0.42f * level[v];                       // Summe der Quadrate ca. 0,7
                gl[v] += 0.05f * (g * std::sqrt (0.5f * (1.0f - pan)) - gl[v]);
                gr[v] += 0.05f * (g * std::sqrt (0.5f * (1.0f + pan)) - gr[v]);
            }
        }

        /** Pegel aller Stimmen zusammen (Wurzel aus der Summe der Quadrate), fuer das Entflechten. */
        static constexpr float sumLevel = 0.838f;

        void render (float& l, float& r, int wave) noexcept
        {
            for (int v = 0; v < numVoices; ++v)
            {
                const float s = osc[v].next (wave);
                l += gl[v] * s;
                r += gr[v] * s;
            }
        }

    private:
        Oscillator osc[numVoices];
        Wanderer drift[numVoices];
        float gl[numVoices] = {}, gr[numVoices] = {};
        uint32_t rng = 1u;
    };
}
