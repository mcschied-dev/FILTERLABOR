#pragma once

#include <cmath>
#include <atomic>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace spectral
{
namespace sinc_detail
{
/** Zero crossings of the sinc on each side of the centre. */
constexpr int crossings = 64;

/** Design stop band attenuation in dB. The brief asks for at least 110 dB, 120 dB leaves room for the
    approximations in the Kaiser formulas and for the table. */
constexpr double stopBandDb = 120.0;

/** Table points per zero crossing. Linear interpolation between table points has an error of at most
    h^2 / 8 times the second derivative of the kernel, which is below pi^2 for a sinc in crossing units.
    With h = 1 / 4096 that is 7.4e-8 relative per tap (-143 dB), and the error behaves like a tiny change of
    the passband gain that the per sample normalisation mostly removes. Well below the -110 dB required. */
constexpr int pointsPerCrossing = 4096;

inline double besselI0 (double x)
{
    const double q = 0.25 * x * x;
    double term = 1.0, sum = 1.0;
    for (int k = 1; k < 500; ++k)
    {
        term *= q / ((double) k * (double) k);
        sum += term;
        if (term < sum * 1.0e-17)
            break;
    }
    return sum;
}

/** Kaiser beta for a given stop band attenuation (Kaiser's formula for A above 50 dB). */
inline double kaiserBeta (double attenuationDb) { return 0.1102 * (attenuationDb - 8.7); }

/** Width of the transition band relative to the cutoff, for a kernel that spans 2 * crossings zero crossings.
    From Kaiser's length formula: length = (A - 7.95) / (2.285 * delta omega). */
inline double transitionRelative() { return (stopBandDb - 7.95) / (2.285 * 6.283185307179586476925286766559 * crossings); }

/** Windowed sinc over |x| in units of zero crossings, 0 to crossings, sampled pointsPerCrossing times per crossing. */
inline const std::vector<double>& kernelTable()
{
    static const std::vector<double> table = []
    {
        const double pi = 3.141592653589793238462643383280;
        const double beta = kaiserBeta (stopBandDb);
        const double norm = 1.0 / besselI0 (beta);
        const int n = crossings * pointsPerCrossing;
        std::vector<double> t ((size_t) n + 2, 0.0); // the last two points stay zero (window end and guard)
        t[0] = 1.0;
        for (int i = 1; i < n; ++i)
        {
            const double x = (double) i / pointsPerCrossing;
            const double r = x / crossings;
            const double window = besselI0 (beta * std::sqrt (1.0 - r * r)) * norm;
            t[(size_t) i] = std::sin (pi * x) / (pi * x) * window;
        }
        return t;
    }();
    return table;
}
} // namespace sinc_detail

/** Converts a mono signal from inRate to outRate with a Kaiser windowed sinc. Offline, allocates.

    The cutoff sits below the Nyquist frequency of the lower rate so that the stop band begins exactly there
    (nothing folds back). Converting down stretches the kernel by inRate / outRate. Output sample n belongs to
    input time n * inRate / outRate, the kernel is centred (no delay), samples outside the input count as zero.
    Each output sample is divided by the sum of its taps (including those that fall outside the input), so the
    gain at 0 Hz is exactly 1 for every phase.

    cancel (optional) is polled every 4096 output samples: once it is set the conversion stops and returns an
    empty vector, so a thread that has to stop does not wait for a long conversion.
*/
inline std::vector<float> resample (const std::vector<float>& in, double inRate, double outRate,
                                    const std::atomic<bool>* cancel = nullptr)
{
    if (! (inRate > 0.0) || ! (outRate > 0.0))
        throw std::invalid_argument ("spectral::resample: rates must be positive");

    if (inRate == outRate)
        return in;

    using namespace sinc_detail;
    const auto& table = kernelTable();

    const size_t outLength = (size_t) std::llround ((double) in.size() * outRate / inRate);
    std::vector<float> out (outLength, 0.0f);

    const double lowerRate = inRate < outRate ? inRate : outRate;
    const double cutoff = 0.5 * lowerRate / (1.0 + 0.5 * transitionRelative());
    const double crossingsPerInput = 2.0 * cutoff / inRate;       // kernel argument step per input sample
    const double halfWidth = crossings / crossingsPerInput;        // kernel half length in input samples
    const double tableScale = crossingsPerInput * pointsPerCrossing;
    const long long inLength = (long long) in.size();
    const size_t tableEnd = (size_t) crossings * pointsPerCrossing;

    for (size_t n = 0; n < outLength; ++n)
    {
        if ((n & 4095u) == 0 && cancel != nullptr && cancel->load (std::memory_order_relaxed))
            return {};
        const double t = (double) n * inRate / outRate;
        const long long first = (long long) std::ceil (t - halfWidth);
        const long long last = (long long) std::floor (t + halfWidth);

        double acc = 0.0, weightSum = 0.0;
        for (long long i = first; i <= last; ++i)
        {
            const double u = std::abs ((double) i - t) * tableScale;
            const size_t index = (size_t) u;
            if (index >= tableEnd)
                continue;
            const double frac = u - (double) index;
            const double w = table[index] + frac * (table[index + 1] - table[index]);
            weightSum += w;
            if (i >= 0 && i < inLength)
                acc += w * (double) in[(size_t) i];
        }
        out[n] = (float) (weightSum != 0.0 ? acc / weightSum : 0.0);
    }
    return out;
}
} // namespace spectral
