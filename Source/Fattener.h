#pragma once
#include <cmath>

/**
    "Fett": Saettigungsstufe hinter dem Filter, zwei Regler.

    Fett   0..1: erst sanfte Kompression, dann zunehmend Verzerrung, dabei wird es lauter.
                 Kette: Kompressor (Schwelle sinkt, Ratio steigt) -> Verstaerkung -> weicher Begrenzer.
    Farbe  0..1: hebt vor der Saettigung die Hoehen an, dadurch entstehen dort mehr Obertoene.

    Bei Fett = 0 laeuft das Signal unveraendert durch (dann auch unbegrenzt). Ab Fett 5 % bleibt der
    Ausgang dieser Stufe unter ceiling. Das Heruntertakten und der Regler Gain koennen danach wieder
    darueber gehen, den Schutz am Ausgang uebernimmt der Processor.
    Reines C++ ohne JUCE, laeuft im ueberabgetasteten Takt (siehe tests/fattener_test.cpp).
*/
class Fattener
{
public:
    static constexpr float ceiling = 0.89f;        // ca. -1 dB

    void prepare (double sampleRate) noexcept
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        attack     = (float) (1.0 - std::exp (-1.0 / (0.001 * sr)));
        release    = (float) (1.0 - std::exp (-1.0 / (0.090 * sr)));
        splitCoeff = (float) (1.0 - std::exp (-6.283185307179586 * 1400.0 / sr));
        smoothing  = (float) (1.0 - std::exp (-1.0 / (0.020 * sr)));
        meterDecay = (float) std::exp (-1.0 / (0.150 * sr));
        reset();
    }

    void reset() noexcept
    {
        env = 0.0f; low[0] = low[1] = 0.0f; fat = fatTarget; color = colorTarget; meter = 0.0f;
    }

    void setParams (float fatness, float colour) noexcept
    {
        fatTarget   = fatness < 0.0f ? 0.0f : (fatness > 1.0f ? 1.0f : fatness);
        colorTarget = colour  < 0.0f ? 0.0f : (colour  > 1.0f ? 1.0f : colour);
    }

    void process (float* left, float* right, int numSamples) noexcept
    {
        if (fatTarget <= 0.0f && fat < 1.0e-4f)
        {
            fat = 0.0f;
            meter = 0.0f;
            return;                                 // aus: bitgenau durchreichen
        }

        float* ch[2] = { left, right };

        for (int i = 0; i < numSamples; ++i)
        {
            fat   += smoothing * (fatTarget - fat);
            color += smoothing * (colorTarget - color);

            const float wet      = fat < 0.05f ? fat * 20.0f : 1.0f;      // weiches Einblenden
            const float thrDb    = -6.0f - 18.0f * fat;
            const float slope    = 1.0f - 1.0f / (1.0f + 5.0f * fat);     // Anteil, der weggeregelt wird
            const float driveDb  = 24.0f * fat;
            const float emphasis = 2.5f * color * wet;

            // Hoehen betonen (Farbe), gemeinsamer Pegeldetektor fuer beide Kanaele
            float x[2];
            float peak = 0.0f;
            for (int c = 0; c < 2; ++c)
            {
                const float in = ch[c][i];
                low[c] += splitCoeff * (in - low[c]);
                x[c] = in + emphasis * (in - low[c]);
                peak = std::fmax (peak, std::fabs (x[c]));
            }

            env += (peak > env ? attack : release) * (peak - env);

            const float envDb  = 20.0f * std::log10 (env + 1.0e-9f);
            const float over   = envDb - thrDb;
            const float gainDb = driveDb - (over > 0.0f ? over * slope : 0.0f);
            const float gain   = std::pow (10.0f, gainDb * 0.05f);

            float worst = 0.0f;
            for (int c = 0; c < 2; ++c)
            {
                const float driven = x[c] * gain;
                const float a = std::fabs (driven);
                // weicher Begrenzer: y = x / (1 + |x|^p)^(1/p), p = 2.5
                const float shaped = driven / std::pow (1.0f + std::pow (a, 2.5f), 0.4f);
                if (a > 1.0e-6f)
                    worst = std::fmax (worst, 1.0f - std::fabs (shaped) / a);
                ch[c][i] += wet * (ceiling * shaped - ch[c][i]);
            }

            meter = std::fmax (worst * wet, meter * meterDecay);
        }
    }

    /** Wie stark der Begrenzer gerade zupackt, 0..1. Fuer die Anzeige. */
    float activity() const noexcept     { return meter; }

private:
    float attack = 0.02f, release = 0.0002f, splitCoeff = 0.05f, smoothing = 0.001f, meterDecay = 0.999f;
    float env = 0.0f, low[2] = { 0.0f, 0.0f };
    float fat = 0.0f, color = 0.3f, fatTarget = 0.0f, colorTarget = 0.3f;
    float meter = 0.0f;
};
