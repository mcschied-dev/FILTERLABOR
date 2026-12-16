#pragma once
#include <cmath>

/** Einfacher bandbegrenzter Oszillator (polyBLEP). Laeuft im ueberabgetasteten Takt. */
class Oscillator
{
public:
    enum Wave { saw = 0, square, triangle, sine };

    void setPhase (double p) noexcept        { phase = p - std::floor (p); }
    void setIncrement (double i) noexcept    { inc = i; }

    float next (int wave) noexcept
    {
        const double t = phase;
        double y = 0.0;

        switch (wave)
        {
            case saw:      y = 2.0 * t - 1.0 - blep (t); break;
            case square:   y = (t < 0.5 ? 1.0 : -1.0) + blep (t) - blep (wrap (t + 0.5)); break;
            case triangle: y = 1.0 - 4.0 * std::fabs (t - 0.5); break;
            default:       y = std::sin (6.283185307179586 * t); break;
        }

        phase += inc;
        if (phase >= 1.0)
            phase -= 1.0;

        return (float) y;
    }

private:
    static double wrap (double t) noexcept   { return t >= 1.0 ? t - 1.0 : t; }

    // Glaettet den Sprung der Wellenform ueber zwei Samples
    double blep (double t) const noexcept
    {
        if (inc <= 0.0)
            return 0.0;
        if (t < inc)
        {
            const double x = t / inc;
            return x + x - x * x - 1.0;
        }
        if (t > 1.0 - inc)
        {
            const double x = (t - 1.0) / inc;
            return x * x + x + x + 1.0;
        }
        return 0.0;
    }

    double phase = 0.0, inc = 0.0;
};
