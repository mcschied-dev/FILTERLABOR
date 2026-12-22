#pragma once
#include "LadderFilter.h"
#include <cmath>
#include <complex>
#include <limits>

/**
    Shared vocabulary of the filter models (model, response, slope), the pole mixer and the linear four pole
    cascade. Independent of JUCE, tested in tests/filtermodels_test.cpp.

    The four pole models (Linear, Transistor Ladder, OTA Cascade) offer five taps: u (the input of the first stage
    after the feedback) and v1 to v4. With identical stages and p = s / wc every tap is a power of L = 1 / (1 + p):
    v_n = L^n u, u = x / (1 + k L^4). Every polynomial in L up to degree four is therefore a weighted sum of the
    taps (the pole mixer). The high pass part is H = p / (1 + p) = 1 - L. The mix sits outside the feedback loop,
    the feedback tap stays v4.
*/
namespace fmodel
{
// Parameter values of filterModel. Never reorder, later parts append.
enum Model { ladder = 0, linear = 1, otaCascade = 2, stateVariable = 3,
             diodeLadder = 4, lowPassGate = 5, allpass = 6, phaser = 7, numModels = 8 };
// Parameter values of filterType. Never reorder.
enum Type  { lowPass = 0, bandPass = 1, highPass = 2, notch = 3, poles = 4, numTypes = 5 };
// slope is the existing parameter, 0 to 3. Columns of the matrix:
//   lowPass  : 6, 12, 18, 24 dB per octave
//   bandPass : 12/6, 12, 6/12, 24   (first number: slope below the peak, second: above. 12 = 6/6, 24 = 12/12)
//   highPass : 6, 12, 18, 24 dB per octave
//   notch    : only slope 1 (two pole notch) and slope 3 (four pole notch)

struct Cell { int model = ladder, type = lowPass, slope = 3; };

/** Weights for the pole mixer: out = c[0] * u + c[1] * v1 + c[2] * v2 + c[3] * v3 + c[4] * v4. */
struct Mix { double c[5]; };

constexpr bool phaseRow (int model) noexcept { return model == allpass || model == phaser; }

/** Phase rows use the original four slope slots for stage counts. They have their own response ID.
    Diode Ladder exposes its two deepest taps, the gate exposes its two low pass outputs.
    linear:             lowPass, bandPass, highPass with every slope, notch with slope 1 and 3 (14 cells)
    ladder, otaCascade: lowPass, bandPass, highPass with every slope (12 cells each). No notch: its depth needs
                        exact cancellation between the taps, and the saturating stages leave only 15 dB of it at
                        input level 1 in the ladder (5.5 dB at resonance 0.7, tests/filtermodels_test.cpp, test 5)
                        and 20 to 24 dB in the OTA cascade (7 to 9 dB at resonance 0.7, tests/ota_test.cpp)
    stateVariable:      every type with slope 1 and 3 only (12 and 24 dB, 8 cells)                            */
inline bool has (int model, int type, int slope) noexcept
{
    if (type < 0 || type >= numTypes || slope < 0 || slope > 3)
        return false;
    if (phaseRow (model)) return type == poles;
    if (type == poles) return false;
    switch (model)
    {
        case ladder:
        case otaCascade:     return type != notch;
        case linear:         return type != notch || slope == 1 || slope == 3;
        case stateVariable:  return slope == 1 || slope == 3;
        case diodeLadder:    return type == lowPass && slope >= 2;
        case lowPassGate:    return type == lowPass && slope <= 1;
        default:             return false;
    }
}

/** The valid cell closest to a request: same model, same type if that type has any cell (else poles for phase rows or lowPass),
    nearest slope (ties go to the steeper one). An unknown model becomes ladder. Never returns an invalid cell. */
inline Cell nearest (int model, int type, int slope) noexcept
{
    Cell c;
    c.model = (model >= 0 && model < numModels) ? model : ladder;

    bool typeHasCell = false;
    for (int s = 0; s < 4 && ! typeHasCell; ++s)
        typeHasCell = has (c.model, type, s);
    c.type = typeHasCell ? type : phaseRow (c.model) ? poles : lowPass;

    // Scan from the steepest slope down: on a tie the steeper one is found first and kept.
    int best = -1, bestDistance = 0;
    for (int s = 3; s >= 0; --s)
    {
        if (! has (c.model, c.type, s))
            continue;
        const int d = slope > s ? slope - s : s - slope;
        if (best < 0 || d < bestDistance) { best = s; bestDistance = d; }
    }
    c.slope = best;   // every model has at least one low pass cell, so best >= 0
    return c;
}

/** Display name of a model. An unknown model is named like the model nearest() turns it into. */
inline const char* modelName (int model) noexcept
{
    switch (model)
    {
        case linear:         return "Linear";
        case otaCascade:     return "OTA Cascade";
        case stateVariable:  return "State Variable";
        case diodeLadder:    return "Diode Ladder";
        case lowPassGate:    return "Low Pass Gate";
        case allpass:        return "Allpass";
        case phaser:         return "Phaser";
        default:             return "Transistor Ladder";
    }
}

/** "LP 6", "BP 12/6", "HP 24", "Notch 12" ... An invalid combination is named like the nearest valid one of the
    four pole models (unknown type: low pass, notch slope 0: "Notch 12", notch slope 2: "Notch 24"). */
inline const char* responseName (int type, int slope) noexcept
{
    static const char* const names[numTypes][4] = {
        { "LP 6",     "LP 12",    "LP 18",    "LP 24" },
        { "BP 12/6",  "BP 12",    "BP 6/12",  "BP 24" },
        { "HP 6",     "HP 12",    "HP 18",    "HP 24" },
        { "Notch 12", "Notch 12", "Notch 24", "Notch 24" },
        { "4P", "6P", "8P", "12P" },
    };
    const int t = (type >= 0 && type < numTypes) ? type : lowPass;
    const int s = slope < 0 ? 0 : (slope > 3 ? 3 : slope);
    return names[t][s];
}

inline const char* displayResponse (const Cell& c) noexcept
{
    return responseName (c.type, c.slope);
}

/** Level factors of the band pass columns: unity gain at the cutoff with k = 0 (review, section 3.3).
    Raw magnitude at fc is |H|^a |L|^b = 2^(-(a + b) / 2), so the factor is 2^((a + b) / 2):
      BP 12/6 (H^2 L):    2 sqrt 2 = 2.82843   (true peak at wc sqrt 2 is then 2 sqrt 2 * 2 / (3 sqrt 3) = 1.0887, +0.74 dB)
      BP 12   (H L):      2                    (peak at fc, 1)
      BP 6/12 (H L^2):    2 sqrt 2 = 2.82843   (peak at wc / sqrt 2, 1.0887)
      BP 24   (H^2 L^2):  4                    (peak at fc, 1)                                                */
inline double bandPassLevel (int slope) noexcept
{
    static const double levels[4] = { 2.0 * 1.41421356237309504880, 2.0, 2.0 * 1.41421356237309504880, 4.0 };
    return levels[slope < 0 ? 0 : (slope > 3 ? 3 : slope)];
}

/** Pole mixer weights for a column. lowPass slope n is the tap after stage n + 1 (c[n + 1] = 1).
    Raw coefficients from the Codex review, section 3.2 (the two notches are {1,-2,2,0,0} and {1,-4,8,-8,4}),
    times a fixed level factor per band pass column (section 3.3) so that the columns are comparably loud.
    The polynomials in L (H = 1 - L):
      LP n: L^(n+1)          BP 12/6: H^2 L = L - 2L^2 + L^3      BP 6/12: H L^2 = L^2 - L^3
      HP n: H^(n+1)          BP 12:   H L   = L - L^2             BP 24:   H^2 L^2 = L^2 - 2L^3 + L^4
      Notch 12: L^2 + H^2 = 1 - 2L + 2L^2 (zero at p = j, that is at fc), Notch 24: its square.
    An invalid notch slope uses the nearest valid one (0 -> 1, 2 -> 3), an unknown type means low pass. */
inline Mix poleMix (int type, int slope) noexcept
{
    const Cell c = nearest (linear, type, slope);
    switch (c.type)
    {
        case bandPass:
        {
            static const double raw[4][5] = {
                { 0.0, 1.0, -2.0,  1.0, 0.0 },   // BP 12/6
                { 0.0, 1.0, -1.0,  0.0, 0.0 },   // BP 12
                { 0.0, 0.0,  1.0, -1.0, 0.0 },   // BP 6/12
                { 0.0, 0.0,  1.0, -2.0, 1.0 },   // BP 24
            };
            const double f = bandPassLevel (c.slope);
            const double* r = raw[c.slope];
            return { { f * r[0], f * r[1], f * r[2], f * r[3], f * r[4] } };
        }
        case highPass:
        {
            static const Mix hp[4] = {
                { { 1.0, -1.0,  0.0,  0.0, 0.0 } },
                { { 1.0, -2.0,  1.0,  0.0, 0.0 } },
                { { 1.0, -3.0,  3.0, -1.0, 0.0 } },
                { { 1.0, -4.0,  6.0, -4.0, 1.0 } },
            };
            return hp[c.slope];
        }
        case notch:
            return c.slope == 1 ? Mix { { 1.0, -2.0, 2.0, 0.0, 0.0 } } : Mix { { 1.0, -4.0, 8.0, -8.0, 4.0 } };
        default:
        {
            Mix m { { 0.0, 0.0, 0.0, 0.0, 0.0 } };
            m.c[c.slope + 1] = 1.0;
            return m;
        }
    }
}

/** Bass compensation belongs to the low pass cells of the four pole models only (review, section 3.4): the input
    gain is 1 + bass * k there and 1 for every other cell. */
inline bool usesBassCompensation (int model, int type) noexcept
{
    return type == lowPass && (model == ladder || model == linear || model == otaCascade || model == diodeLadder);
}

/** Only expose saturation on cores with a nonlinear signal path. */
inline bool usesSaturation (int model) noexcept
{
    return model == ladder || model == otaCascade || model == stateVariable || model == diodeLadder;
}

/** Four TPT one poles in series with global feedback, solved exactly (no iteration, no nonlinearity).
    Model (review, section 2.2): u = x - k v4, dv1/dt = wc (u - v1), dv2/dt = wc (v1 - v2) and so on.
    Each trapezoidal stage is v = G vprev + S with G = g / (1 + g) and S = z / (1 + g), so
    v4 = G^4 u + Stot and u = (x - k Stot) / (1 + k G^4). Stable for k < 4, so maxFeedback() is 3.8. */
class LinearCascade
{
public:
    void reset() noexcept
    {
        for (int i = 0; i < 4; ++i)
            z[i] = v[i] = 0.0;
        u = 0.0;
    }

    /** g = tan(pi fc / fs), res 0 to 1. Returns the mixed output. Unity gain in the pass band at res 0. */
    double process (double in, double g, double res, const Mix& mix) noexcept
    {
        const double k  = maxFeedback() * (res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res));
        const double d  = 1.0 / (1.0 + g);
        const double G  = g * d;
        const double S0 = z[0] * d, S1 = z[1] * d, S2 = z[2] * d, S3 = z[3] * d;
        const double G2 = G * G;
        const double Stot = ((S0 * G + S1) * G + S2) * G + S3;

        u    = (in - k * Stot) / (1.0 + k * G2 * G2);
        v[0] = G * u    + S0;
        v[1] = G * v[0] + S1;
        v[2] = G * v[1] + S2;
        v[3] = G * v[2] + S3;

        for (int i = 0; i < 4; ++i)
            z[i] = 2.0 * v[i] - z[i];

        return mix.c[0] * u + mix.c[1] * v[0] + mix.c[2] * v[1] + mix.c[3] * v[2] + mix.c[4] * v[3];
    }

    /** Feedback at res 1. The characteristic equation (1 + p)^4 + k = 0 has its first pole pair on the imaginary
        axis at k = 4, so 3.8 keeps a margin (LP 24 has gain 5 at fc there, review section 2.2). */
    static double maxFeedback() noexcept             { return 3.8; }

    /** Small signal gain (linear, not dB) with the frequency warping of the trapezoidal rule, from the input of
        process() to its output (bass compensation is applied by the caller before process()). */
    static double magnitude (int type, int slope, double hz, double cutoffHz, double res, double sampleRate) noexcept
    {
        const double k   = maxFeedback() * (res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res));
        const double fny = 0.4999999 * sampleRate;
        const double f   = hz < 0.0 ? 0.0 : (hz > fny ? fny : hz);
        const double w   = std::tan (3.14159265358979323846 * f / sampleRate) / LadderFilter::coefficient (cutoffHz, sampleRate);
        const Mix m      = poleMix (type, slope);

        const std::complex<double> L = 1.0 / std::complex<double> (1.0, w);
        const std::complex<double> L2 = L * L;
        std::complex<double> num = m.c[4];
        for (int i = 3; i >= 0; --i)
            num = num * L + m.c[i];
        return std::abs (num / (1.0 + k * L2 * L2));
    }

    /** Seconds until the resonant peak has decayed by 60 dB: the slowest analog pole p = -1 + k^(1/4) e^(j pi / 4)
        mapped to z = (1 + g p) / (1 - g p) (review, section 4.5), T60 = -ln(1000) / (fs ln |z|). */
    static double ringSeconds (double cutoffHz, double res, double sampleRate) noexcept
    {
        const double k = maxFeedback() * (res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res));
        const double g = LadderFilter::coefficient (cutoffHz, sampleRate);
        const double a = std::sqrt (std::sqrt (k)) * 0.70710678118654752440;
        const std::complex<double> p (-1.0 + a, a);
        const double r = std::abs ((1.0 + g * p) / (1.0 - g * p));
        if (! (r < 1.0))
            return std::numeric_limits<double>::infinity();
        return -std::log (1000.0) / (sampleRate * std::log (r));
    }

private:
    double z[4] {};   // integrator states
    double v[4] {};   // stage outputs
    double u = 0.0;   // input of the first stage after the feedback
};
}
