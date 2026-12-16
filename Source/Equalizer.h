#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

/**
    Klassischer Equalizer mit vier Baendern auf der Summe. Reines C++ ohne JUCE.

    Jedes Band ist ein Filter zweiter Ordnung mit waehlbarer Art: Low Cut und High Cut (12 dB je Oktave),
    Low Shelf und High Shelf, Bell, Notch und Band Pass. Gerechnet wird als State Variable Filter mit
    Trapezregel (nach Zavalishin und Simper): die drei Ausgaenge Tiefpass, Bandpass und Eingang werden je nach
    Art gemischt. Diese Form vertraegt bewegte Regler ohne Knacken und bleibt bis an die halbe Abtastrate stabil.

    Frequenz, Gain und Q laufen geglaettet auf ihre Zielwerte, ein Wechsel der Art oder das Ausschalten blendet
    das Band ueber 30 ms aus und wieder ein. Ist kein Band aktiv, wird bitgenau durchgereicht.
*/
struct EqBand
{
    int   type = 0;             // Equalizer::Type
    float freq = 1000.0f;       // Hz
    float gainDb = 0.0f;        // nur Shelf und Bell
    float q = 0.71f;
};

struct EqParams
{
    bool on = false;
    std::array<EqBand, 4> bands;
};

class Equalizer
{
public:
    static constexpr int numBands = 4;
    enum Type { off = 0, lowCut, lowShelf, bell, notch, bandPass, highShelf, highCut, numTypes };

    /** Hat die Art einen Gain? (Bei den anderen wirkt der Regler nicht.) */
    static bool hasGain (int type) noexcept     { return type == lowShelf || type == bell || type == highShelf; }

    void prepare (double newRate)
    {
        sr = newRate > 1000.0 ? newRate : 48000.0;
        blendStep = (float) (1.0 / (0.030 * sr));
        smooth = 1.0 - std::exp (-(double) updateInterval / (0.020 * sr));
        reset();
    }

    void reset() noexcept
    {
        for (auto& b : bands)
        {
            b.s1[0] = b.s1[1] = b.s2[0] = b.s2[1] = 0.0;
            b.blend = 0.0f;
            b.type = off;
            b.started = false;
        }
        counter = 0;
        fresh = true;
    }

    void process (float* left, float* right, int numSamples, const EqParams& p) noexcept
    {
        const bool first = fresh;           // erster Block nach prepare oder reset: Baender ohne Einblenden uebernehmen
        fresh = false;
        bool anything = false;
        for (int i = 0; i < numBands; ++i)
        {
            const int wanted = p.on ? std::clamp (p.bands[(size_t) i].type, 0, (int) numTypes - 1) : (int) off;
            anything = anything || wanted != off || bands[(size_t) i].blend > 0.0f;
        }
        if (! anything)
            return;                         // nichts aktiv: bitgenau durchreichen

        for (int n = 0; n < numSamples; ++n)
        {
            if (counter <= 0)
            {
                counter = updateInterval;
                for (int i = 0; i < numBands; ++i)
                    update (bands[(size_t) i], p.bands[(size_t) i], p.on, first && n == 0);
            }
            --counter;

            double l = left[n], r = right[n];
            for (auto& b : bands)
            {
                if (b.type == off && b.blend <= 0.0f)
                    continue;

                b.blend += b.blend < b.blendTarget ? std::min (blendStep, b.blendTarget - b.blend)
                                                   : -std::min (blendStep, b.blend - b.blendTarget);
                const double mix = (double) (b.blend * b.blend * (3.0f - 2.0f * b.blend));
                const double fl = tick (b, 0, l), fr = tick (b, 1, r);
                l += mix * (fl - l);
                r += mix * (fr - r);
            }
            left[n] = (float) l;
            right[n] = (float) r;
        }
    }

    /** Verstaerkung der ganzen Kette bei einer Frequenz in dB, aus den Reglern gerechnet (fuer Anzeige und Test). */
    static double magnitudeDb (const EqParams& p, double hz, double sampleRate) noexcept
    {
        if (! p.on)
            return 0.0;

        double db = 0.0;
        for (const auto& band : p.bands)
        {
            const int type = std::clamp (band.type, 0, (int) numTypes - 1);
            if (type == off)
                continue;

            const auto c = coefficients (type, limitFreq (band.freq, sampleRate), band.gainDb, limitQ (band.q), sampleRate);
            // Dasselbe Filter als analoge Uebertragungsfunktion, die Trapezregel verzerrt nur die Frequenzachse
            const std::complex<double> s (0.0, std::tan (pi * std::min (hz, 0.499 * sampleRate) / sampleRate) / c.g);
            const auto h = c.m0 + (c.m1 * s + c.m2) / (s * s + c.k * s + 1.0);
            db += 20.0 * std::log10 (std::max (1.0e-9, std::abs (h)));
        }
        return db;
    }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr int updateInterval = 16;

    struct Coefficients { double g = 0.1, k = 1.4, a1 = 0.0, a2 = 0.0, a3 = 0.0, m0 = 1.0, m1 = 0.0, m2 = 0.0; };

    struct Band
    {
        Coefficients c;
        double s1[2] = { 0.0, 0.0 }, s2[2] = { 0.0, 0.0 };
        double logFreq = 0.0, gainDb = 0.0, q = 0.71;
        float blend = 0.0f, blendTarget = 0.0f;
        int type = off;
        bool started = false;
    };

    static double limitFreq (double hz, double sampleRate) noexcept    { return std::clamp (hz, 10.0, 0.45 * sampleRate); }
    static double limitQ (double q) noexcept                           { return std::clamp (q, 0.1, 30.0); }

    static Coefficients coefficients (int type, double hz, double gainDb, double q, double sampleRate) noexcept
    {
        Coefficients c;
        const double a = std::pow (10.0, std::clamp (gainDb, -36.0, 36.0) / 40.0);
        double g = std::tan (pi * hz / sampleRate);
        double k = 1.0 / q;

        switch (type)
        {
            case lowCut:     c.m0 = 1.0;    c.m1 = -k;                  c.m2 = -1.0;            break;
            case highCut:    c.m0 = 0.0;    c.m1 = 0.0;                 c.m2 = 1.0;             break;
            case bandPass:   c.m0 = 0.0;    c.m1 = k;                   c.m2 = 0.0;             break;
            case notch:      c.m0 = 1.0;    c.m1 = -k;                  c.m2 = 0.0;             break;
            case bell:       k = 1.0 / (q * a);
                             c.m0 = 1.0;    c.m1 = k * (a * a - 1.0);   c.m2 = 0.0;             break;
            case lowShelf:   g /= std::sqrt (a);
                             c.m0 = 1.0;    c.m1 = k * (a - 1.0);       c.m2 = a * a - 1.0;     break;
            case highShelf:  g *= std::sqrt (a);
                             c.m0 = a * a;  c.m1 = k * (1.0 - a) * a;   c.m2 = 1.0 - a * a;     break;
            default:         break;
        }

        c.g = g;
        c.k = k;
        c.a1 = 1.0 / (1.0 + g * (g + k));
        c.a2 = g * c.a1;
        c.a3 = g * c.a2;
        return c;
    }

    void update (Band& b, const EqBand& wanted, bool on, bool first = false) noexcept
    {
        const int type = on ? std::clamp (wanted.type, 0, (int) numTypes - 1) : (int) off;
        if (first)
        {
            b.type = type;                  // aus dem geladenen Zustand: gleich voll da, der erste Anschlag wird schon gefiltert
            b.blend = b.blendTarget = type == off ? 0.0f : 1.0f;
            b.started = false;
        }
        const double logTarget = std::log (limitFreq (wanted.freq, sr)), gainTarget = wanted.gainDb, qTarget = limitQ (wanted.q);

        if (type != b.type)
        {
            // Wechsel der Art: erst ausblenden, bei Stille umschalten und den Speicher leeren
            b.blendTarget = 0.0f;
            if (b.blend <= 0.0f)
            {
                b.type = type;
                b.s1[0] = b.s1[1] = b.s2[0] = b.s2[1] = 0.0;
                b.started = false;
            }
        }
        else
        {
            b.blendTarget = b.type == off ? 0.0f : 1.0f;
        }

        if (! b.started)
        {
            b.logFreq = logTarget;      // frisch eingeschaltet: ohne Anlauf auf die Regler
            b.gainDb = gainTarget;
            b.q = qTarget;
            b.started = true;
        }
        else
        {
            b.logFreq += smooth * (logTarget - b.logFreq);
            b.gainDb  += smooth * (gainTarget - b.gainDb);
            b.q       += smooth * (qTarget - b.q);
        }

        if (b.type != off)
            b.c = coefficients (b.type, std::exp (b.logFreq), b.gainDb, b.q, sr);
    }

    static double tick (Band& b, int channel, double in) noexcept
    {
        const auto& c = b.c;
        const double v3 = in - b.s2[channel];
        const double v1 = c.a1 * b.s1[channel] + c.a2 * v3;
        const double v2 = b.s2[channel] + c.a2 * b.s1[channel] + c.a3 * v3;
        b.s1[channel] = 2.0 * v1 - b.s1[channel];
        b.s2[channel] = 2.0 * v2 - b.s2[channel];
        return c.m0 * in + c.m1 * v1 + c.m2 * v2;
    }

    std::array<Band, numBands> bands;
    double sr = 48000.0, smooth = 0.1;
    float blendStep = 1.0e-3f;
    bool fresh = true;
    int counter = 0;
};
