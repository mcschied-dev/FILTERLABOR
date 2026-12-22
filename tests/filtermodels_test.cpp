// Test of the filter vocabulary, the pole mixer and the linear four pole cascade (Source/FilterModels.h).
//   cmake --build build/filter --target filtermodels_test && ./build/filter/filtermodels_test
//
// Measured at 192 kHz and 384 kHz (48 and 96 kHz times 4, the rates the filter really runs at). Every gain is
// the amplitude of a settled sine, demodulated at its own frequency with a Hann window, so the result is the
// fundamental only and does not depend on whole periods.
#include "../Source/FilterModels.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

static const double PI = 3.14159265358979323846;
static const double rates[2] = { 192000.0, 384000.0 };
static int fails = 0;

static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (! ok) ++fails;
}

static double dB (double x) { return 20.0 * std::log10 (x + 1e-300); }

/** Deterministic noise from -1 to 1 (xorshift), the same on every platform. */
struct Noise
{
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    double next() noexcept
    {
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        return (double) (state >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0;
    }
};

/** Amplitude of the fundamental at f behind step (x -> y) for an input sine of amplitude level, relative to level.
    settle seconds are discarded, then at least 20 periods (and at least 0.25 s) are demodulated with a Hann window.
    rmsRatio (optional) gets the RMS of the output over the RMS of the input in the measured part (all harmonics). */
template <class Step>
static double sineGain (Step&& step, double f, double fs, double level, double settle, double* rmsRatio = nullptr)
{
    const int skip = (int) (settle * fs);
    const int m = (int) (std::fmax (0.25, 20.0 / f) * fs);
    double re = 0.0, im = 0.0, wsum = 0.0, yy = 0.0;
    const double w = 2.0 * PI * f / fs;
    for (int i = 0; i < skip + m; ++i)
    {
        const double y = step (level * std::sin (w * i));
        if (i >= skip)
        {
            const int n = i - skip;
            const double win = 0.5 - 0.5 * std::cos (2.0 * PI * (n + 0.5) / m);
            re += win * y * std::cos (w * i);
            im += win * y * std::sin (w * i);
            wsum += win;
            yy += y * y;
        }
    }
    if (rmsRatio != nullptr)
        *rmsRatio = std::sqrt (yy / m) / (level / std::sqrt (2.0));
    return 2.0 * std::sqrt (re * re + im * im) / wsum / level;
}

/** Settling time for a filter at this cutoff and resonance: 12 times the predicted T60 plus 0.1 s. */
static double settleFor (double fc, double res, double fs)
{
    return 0.1 + 12.0 * fmodel::LinearCascade::ringSeconds (fc, res, fs);
}

/** Gain of the linear cascade for one cell. */
static double linearGain (int type, int slope, double f, double fc, double res, double fs)
{
    fmodel::LinearCascade lc;
    const fmodel::Mix m = fmodel::poleMix (type, slope);
    const double g = LadderFilter::coefficient (fc, fs);
    return sineGain ([&] (double x) { return lc.process (x, g, res, m); }, f, fs, 1.0, settleFor (fc, res, fs));
}

/** Copied verbatim from the throwaway program that recorded the checksum from the unchanged LadderFilter.h. */
static std::uint64_t ladderChecksum()
{
    std::uint64_t state = 0x9E3779B97F4A7C15ull, hash = 0xCBF29CE484222325ull;
    auto next = [&state]
    {
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        return (double) (state >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0;   // -1 to 1
    };
    const double sats[5] = { 1.0, 1.0, 1.0, 0.5, 0.0 };
    const int iters[5] = { 1, 2, 3, 2, 2 };
    for (int run = 0; run < 5; ++run)
    {
        LadderFilter lf; lf.setIterations (iters[run]); lf.setSaturation (sats[run]);
        for (int i = 0; i < 200000; ++i)
        {
            const double fc = 30.0 + 15000.0 * std::fabs (next()) * ((i / 3000) % 2 ? 1.0 : 0.05);
            const double g = LadderFilter::coefficient (fc, 192000.0);
            const double k = 4.3 * std::fabs (next()), x = 6.0 * next();
            lf.process (x, g, k);
            const double y = lf.stage (3);
            std::uint64_t bits; std::memcpy (&bits, &y, sizeof bits);
            for (int b = 0; b < 8; ++b) { hash ^= (bits >> (8 * b)) & 0xFF; hash *= 0x100000001B3ull; }
        }
    }
    return hash;
}

int main()
{
    using namespace fmodel;
    char line[256];

    // Every cell of the linear model (the four pole models share the same 14 cells in part 1)
    std::vector<Cell> cells;
    for (int t = 0; t < numTypes; ++t)
        for (int s = 0; s < 4; ++s)
            if (has (linear, t, s))
                cells.push_back ({ linear, t, s });

    // Eight frequencies from two octaves below to two octaves above the cutoff, 4/7 octave apart (fc itself is
    // left out: the notches have their zero there, test 5b measures it)
    double ratios[8];
    for (int i = 0; i < 8; ++i)
        ratios[i] = std::pow (2.0, -2.0 + 4.0 * i / 7.0);

    //==========================================================================================================
    // 1) has, nearest, names, the coefficients derived independently
    {
        int counts[numModels] = { 0, 0, 0, 0 };
        for (int m = 0; m < numModels; ++m)
            for (int t = 0; t < numTypes; ++t)
                for (int s = 0; s < 4; ++s)
                    counts[m] += has (m, t, s) ? 1 : 0;
        std::printf ("cells: ladder %d, linear %d, otaCascade %d, stateVariable %d\n", counts[0], counts[1], counts[2], counts[3]);
        check (counts[ladder] == 12 && counts[linear] == 14 && counts[otaCascade] == 12 && counts[stateVariable] == 8
               && counts[diodeLadder] == 2 && counts[lowPassGate] == 2 && counts[allpass] == 4 && counts[phaser] == 4,
               "1a. 58 cells including diode ladder, gate and both phase rows");

        bool allValid = true, unchanged = true, unknownLadder = true, sameType = true;
        for (int m = -3; m <= numModels + 1; ++m)
            for (int t = -2; t <= 6; ++t)
                for (int s = -2; s <= 6; ++s)
                {
                    const Cell c = nearest (m, t, s);
                    allValid = allValid && has (c.model, c.type, c.slope);
                    if (m >= 0 && m < numModels && has (m, t, s))
                        unchanged = unchanged && c.model == m && c.type == t && c.slope == s;
                    if (m < 0 || m >= numModels)
                        unknownLadder = unknownLadder && c.model == ladder;
                    if (m >= 0 && m < numModels && t >= 0 && t < numTypes)
                        sameType = sameType && c.type == (phaseRow (m) ? (int) poles
                            : (m >= diodeLadder || t == poles || ((m == ladder || m == otaCascade) && t == notch)) ? (int) lowPass : t);
                }
        for (int m = 0; m < 4; ++m)
            for (int t = 0; t < 4; ++t)
                for (int s = 0; s < 4; ++s)
                {
                    const auto c = nearest (m, t, s);
                    const bool onlyEven = m == stateVariable || (m == linear && t == notch);
                    const bool noNotch = m == ladder || m == otaCascade;
                    unchanged &= c.model == m && c.type == (noNotch && t == notch ? lowPass : t)
                                && c.slope == (onlyEven ? (s | 1) : s);
                }
        check (std::strcmp (responseName (poles, 0), "4P") == 0 && std::strcmp (responseName (poles, 3), "12P") == 0
               && nearest (allpass, highPass, 1).type == poles && nearest (lowPassGate, poles, 2).slope == 1
               && nearest (diodeLadder, lowPass, 1).slope == 2, "Stage names and restricted slopes");
        check (allValid, "1b. nearest returns a valid cell for every request (models -3..9, types -2..6, slopes -2..6)");
        check (unchanged, "1c. a valid request comes back unchanged");
        check (unknownLadder, "1d. an unknown model becomes the transistor ladder");
        check (sameType, "1e. a known type stays where supported, unsupported requests fall back to the row default");
        const Cell n0 = nearest (linear, notch, 0), n2 = nearest (linear, notch, 2), s0 = nearest (stateVariable, lowPass, 0),
                   s2 = nearest (stateVariable, bandPass, 2), t9 = nearest (linear, 9, 2);
        check (n0.slope == 1 && n2.slope == 3 && s0.slope == 1 && s2.slope == 3 && t9.type == lowPass && t9.slope == 2,
               "1f. notch 0 -> 1, notch 2 -> 3 (tie: steeper), SVF LP 6 -> 12, SVF BP 6/12 -> 24, unknown type -> LP");

        std::printf ("names: %s, %s, %s, %s, unknown %s\n", modelName (0), modelName (1), modelName (2), modelName (3), modelName (17));
        std::printf ("responses:");
        for (const Cell& c : cells) std::printf (" [%s]", responseName (c.type, c.slope));
        std::printf ("\n");
        check (std::strcmp (modelName (ladder), "Transistor Ladder") == 0 && std::strcmp (modelName (linear), "Linear") == 0
                   && std::strcmp (modelName (otaCascade), "OTA Cascade") == 0 && std::strcmp (modelName (stateVariable), "State Variable") == 0
                   && std::strcmp (responseName (bandPass, 0), "BP 12/6") == 0 && std::strcmp (responseName (highPass, 3), "HP 24") == 0
                   && std::strcmp (responseName (lowPass, 0), "LP 6") == 0,
               "1g. model and response names");

        // Independent derivation: expand H^a L^b with H = 1 - L as polynomials in L and compare with poleMix
        // divided by the band pass level factor.
        auto expand = [] (int a, int b, double* out)
        {
            double p[5] = { 1, 0, 0, 0, 0 };
            for (int i = 0; i < a; ++i)        // times (1 - L)
                for (int j = 4; j >= 0; --j) p[j] = p[j] - (j > 0 ? p[j - 1] : 0.0);
            for (int i = 0; i < b; ++i)        // times L
                for (int j = 4; j >= 0; --j) p[j] = j > 0 ? p[j - 1] : 0.0;
            for (int j = 0; j < 5; ++j) out[j] = p[j];
        };
        const int bpA[4] = { 2, 1, 1, 2 }, bpB[4] = { 1, 1, 2, 2 };
        double worst = 0.0;
        for (const Cell& c : cells)
        {
            double want[5];
            double scale = 1.0;
            if (c.type == lowPass)       expand (0, c.slope + 1, want);
            else if (c.type == highPass) expand (c.slope + 1, 0, want);
            else if (c.type == bandPass) { expand (bpA[c.slope], bpB[c.slope], want); scale = bandPassLevel (c.slope); }
            else
            {
                // L^2 + H^2, and its square for the four pole notch
                double h2[5], l2[5]; expand (2, 0, h2); expand (0, 2, l2);
                double n[5]; for (int j = 0; j < 5; ++j) n[j] = h2[j] + l2[j];
                if (c.slope == 1) for (int j = 0; j < 5; ++j) want[j] = n[j];
                else
                {
                    for (int j = 0; j < 5; ++j) { want[j] = 0.0; for (int i = 0; i <= j; ++i) want[j] += n[i] * n[j - i]; }
                }
            }
            const Mix m = poleMix (c.type, c.slope);
            for (int j = 0; j < 5; ++j)
                worst = std::fmax (worst, std::fabs (m.c[j] - scale * want[j]));
        }
        check (worst < 1e-15, "1h. pole mixer: every coefficient equals the expansion of L^b (1-L)^a (and of the notch polynomials) times its level factor");

        // Claims of the review checked against the formula
        const double atFc = LinearCascade::magnitude (lowPass, 3, 1000.0, 1000.0, 1.0, 192000.0);
        std::printf ("LP 24 at fc with k = 3.8: %.6f (review: 5)\n", atFc);
        bool common = true;
        for (const Cell& c : cells)
            if (c.type != notch)
            {
                const double r = LinearCascade::magnitude (c.type, c.slope, 1000.0, 1000.0, 1.0, 192000.0)
                               / LinearCascade::magnitude (c.type, c.slope, 1000.0, 1000.0, 0.0, 192000.0);
                common = common && std::fabs (r - 1.0 / (1.0 - 3.8 / 4.0)) < 1e-9;
            }
        check (std::fabs (atFc - 5.0) < 1e-9 && common, "1i. at fc: LP 24 has gain 5 at k = 3.8, every mix is raised by 1 / |1 - k/4| = 20");
        const double dc = LinearCascade::magnitude (lowPass, 3, 0.001, 1000.0, 1.0, 192000.0);
        std::printf ("LP at DC with k = 3.8: %.6f (1/(1+k) = %.6f), full bass compensation on HP would add %.2f dB\n", dc, 1.0 / 4.8, dB (4.8));
        check (std::fabs (dc - 1.0 / 4.8) < 1e-6, "1j. LP at DC is 1 / (1 + k)");

        // Band pass peaks at res 0 (formula, scanned in steps of 1/2000 octave)
        std::printf ("band pass peaks at res 0 (fc 1 kHz, 192 kHz):\n");
        bool peaksOk = true;
        const double wantPeak[4] = { 2.0 * std::sqrt (2.0) * 2.0 / (3.0 * std::sqrt (3.0)), 1.0, 2.0 * std::sqrt (2.0) * 2.0 / (3.0 * std::sqrt (3.0)), 1.0 };
        const double wantAt[4] = { std::sqrt (2.0), 1.0, 1.0 / std::sqrt (2.0), 1.0 };
        for (int s = 0; s < 4; ++s)
        {
            double peak = 0.0, peakHz = 0.0;
            for (int i = -4000; i <= 4000; ++i)
            {
                const double f = 1000.0 * std::pow (2.0, i / 2000.0);
                const double g = LinearCascade::magnitude (bandPass, s, f, 1000.0, 0.0, 192000.0);
                if (g > peak) { peak = g; peakHz = f; }
            }
            // where the peak lies in prewarped units
            const double w = std::tan (PI * peakHz / 192000.0) / std::tan (PI * 1000.0 / 192000.0);
            const double atCut = LinearCascade::magnitude (bandPass, s, 1000.0, 1000.0, 0.0, 192000.0);
            std::printf ("  %-8s gain at fc %.5f, peak %.5f (%+.2f dB) at %.1f Hz (w = %.4f)\n", responseName (bandPass, s), atCut, peak, dB (peak), peakHz, w);
            peaksOk = peaksOk && std::fabs (atCut - 1.0) < 1e-9 && std::fabs (peak - wantPeak[s]) < 1e-6 && std::fabs (w / wantAt[s] - 1.0) < 0.001;
        }
        check (peaksOk, "1k. band passes: gain 1 at fc, BP 12/6 and 6/12 peak at 1.0887 (w = sqrt 2 and 1/sqrt 2), BP 12 and 24 peak at fc");

        // The linear cascade LP 24 is the transistor ladder with saturation 0 (same equations, other order of operations)
        LinearCascade lc; LadderFilter lf; lf.setSaturation (0.0);
        Noise nz; double diff = 0.0, top = 0.0;
        const Mix lp24 = poleMix (lowPass, 3);
        for (int i = 0; i < 200000; ++i)
        {
            const double g = LadderFilter::coefficient (40.0 + 15000.0 * std::fabs (nz.next()), 192000.0), res = std::fabs (nz.next()), x = nz.next();
            const double a = lc.process (x, g, res, lp24), b = lf.process (x, g, LinearCascade::maxFeedback() * res);
            diff = std::fmax (diff, std::fabs (a - b)); top = std::fmax (top, std::fabs (b));
        }
        std::printf ("linear cascade against ladder at saturation 0: largest difference %.2e (signal up to %.2f)\n", diff, top);
        check (diff < 1e-12, "1l. linear cascade LP 24 equals the ladder at saturation 0 (difference below 1e-12)");
    }

    //==========================================================================================================
    // 2) Linear, every cell: measured gain against magnitude() within 0.01 dB
    for (double res : { 0.0, 0.7 })
        for (double fs : rates)
        {
            double worst = 0.0; const char* where = "";
            double whereHz = 0.0;
            for (const Cell& c : cells)
                for (double r : ratios)
                {
                    const double fc = 1000.0, f = fc * r;
                    const double got = linearGain (c.type, c.slope, f, fc, res, fs);
                    const double want = LinearCascade::magnitude (c.type, c.slope, f, fc, res, fs);
                    const double d = std::fabs (dB (got) - dB (want));
                    if (d > worst) { worst = d; where = responseName (c.type, c.slope); whereHz = f; }
                }
            std::snprintf (line, sizeof line, "2. linear, res %.1f, %.0f kHz: 14 cells x 8 frequencies on the formula, largest deviation %.1e dB (%s at %.0f Hz)",
                           res, fs / 1000.0, worst, where, whereHz);
            check (worst < 0.01, line);
        }

    //==========================================================================================================
    // 3) Slopes, three to four octaves from the corner at cutoff 200 Hz (asymptotes, warping negligible)
    {
        const double bpBelow[4] = { 12, 6, 6, 12 }, bpAbove[4] = { -6, -6, -12, -12 };
        for (double res : { 0.0, 0.7 })
            for (double fs : rates)
            {
                double worst = 0.0; const char* where = "";
                std::printf ("slopes res %.1f, %.0f kHz (dB per octave, below / above):", res, fs / 1000.0);
                for (const Cell& c : cells)
                {
                    if (c.type == notch) continue;
                    const double fc = 200.0;
                    double below = 0.0, above = 0.0, wantBelow = 0.0, wantAbove = 0.0;
                    const bool hasBelow = c.type != lowPass, hasAbove = c.type != highPass;
                    if (c.type == lowPass)  wantAbove = -6.0 * (c.slope + 1);
                    if (c.type == highPass) wantBelow = 6.0 * (c.slope + 1);
                    if (c.type == bandPass) { wantBelow = bpBelow[c.slope]; wantAbove = bpAbove[c.slope]; }
                    if (hasBelow) below = dB (linearGain (c.type, c.slope, fc / 8, fc, res, fs)) - dB (linearGain (c.type, c.slope, fc / 16, fc, res, fs));
                    if (hasAbove) above = dB (linearGain (c.type, c.slope, fc * 16, fc, res, fs)) - dB (linearGain (c.type, c.slope, fc * 8, fc, res, fs));
                    if (hasBelow) { std::printf (" [%s %+.2f", responseName (c.type, c.slope), below); if (std::fabs (below - wantBelow) > worst) { worst = std::fabs (below - wantBelow); where = responseName (c.type, c.slope); } }
                    else std::printf (" [%s .", responseName (c.type, c.slope));
                    if (hasAbove) { std::printf (" / %+.2f]", above); if (std::fabs (above - wantAbove) > worst) { worst = std::fabs (above - wantAbove); where = responseName (c.type, c.slope); } }
                    else std::printf (" / .]");
                }
                std::printf ("\n");
                std::snprintf (line, sizeof line, "3. slopes res %.1f, %.0f kHz: every column within 0.3 dB per octave, largest deviation %.3f (%s)", res, fs / 1000.0, worst, where);
                check (worst < 0.3, line);
            }
    }

    //==========================================================================================================
    // 4) Pass band level: unity at res 0, table at res 1
    {
        const double fs = 192000.0;
        double worst = 0.0;
        for (const Cell& c : cells)
        {
            if (c.type == lowPass || c.type == notch)   worst = std::fmax (worst, std::fabs (dB (linearGain (c.type, c.slope, 10.0, 1000.0, 0.0, fs))));
            if (c.type == highPass || c.type == notch)  worst = std::fmax (worst, std::fabs (dB (linearGain (c.type, c.slope, 10000.0, 100.0, 0.0, fs))));
        }
        std::snprintf (line, sizeof line, "4a. res 0: LP and notch have gain 1 at fc/100, HP and notch at 100 fc (largest deviation %.5f dB)", worst);
        check (worst < 0.01, line);

        std::printf ("pass band at res 1 (k = 3.8), measured at 192 kHz, fc 1 kHz (low = 10 Hz) or 100 Hz (high = 10 kHz):\n");
        std::printf ("  cell      low (raw)          low with bass comp 1   high               peak\n");
        bool sane = true;
        for (const Cell& c : cells)
        {
            const char* name = responseName (c.type, c.slope);
            double peak = 0.0, peakHz = 0.0;
            for (int i = -6000; i <= 6000; ++i)
            {
                const double f = 1000.0 * std::pow (2.0, i / 2000.0), g = LinearCascade::magnitude (c.type, c.slope, f, 1000.0, 1.0, fs);
                if (g > peak) { peak = g; peakHz = f; }
            }
            const double peakMeasured = linearGain (c.type, c.slope, peakHz, 1000.0, 1.0, fs);
            if (c.type == lowPass)
            {
                const double lo = linearGain (c.type, c.slope, 10.0, 1000.0, 1.0, fs);
                std::printf ("  %-8s  %.4f (%+.2f dB)  %.4f (%+.2f dB)    .                  %.3f (%+.2f dB) at %.0f Hz\n", name, lo, dB (lo), lo * 4.8, dB (lo * 4.8), peakMeasured, dB (peakMeasured), peakHz);
                sane = sane && std::fabs (lo * 4.8 - 1.0) < 0.002;
            }
            else if (c.type == highPass)
            {
                const double hi = linearGain (c.type, c.slope, 10000.0, 100.0, 1.0, fs);
                std::printf ("  %-8s  .                  .                      %.4f (%+.2f dB)  %.3f (%+.2f dB) at %.0f Hz\n", name, hi, dB (hi), peakMeasured, dB (peakMeasured), peakHz);
                sane = sane && std::fabs (hi - 1.0) < 0.002;
            }
            else if (c.type == bandPass)
                std::printf ("  %-8s  .                  .                      .                  %.3f (%+.2f dB) at %.0f Hz\n", name, peakMeasured, dB (peakMeasured), peakHz);
            else
            {
                // a notch has no resonant peak, the scan only finds the edge of its range
                const double lo = linearGain (c.type, c.slope, 10.0, 1000.0, 1.0, fs), hi = linearGain (c.type, c.slope, 10000.0, 100.0, 1.0, fs);
                std::printf ("  %-8s  %.4f (%+.2f dB)  .                      %.4f (%+.2f dB)  .\n", name, lo, dB (lo), hi, dB (hi));
                sane = sane && std::fabs (hi - 1.0) < 0.002;
            }
            sane = sane && std::fabs (dB (peakMeasured) - dB (peak)) < 0.01;
        }
        check (sane, "4b. res 1: LP with bass compensation and HP have gain 1 in the pass band, every peak as the formula (0.01 dB)");
    }

    //==========================================================================================================
    // 5) The pole mixer on the transistor ladder at small level against the linear formula with the same k
    {
        for (double res : { 0.0, 0.7 })
            for (double fs : rates)
            {
                double worst = 0.0; const char* where = ""; double whereHz = 0.0;
                int count = 0;
                for (int t = 0; t < numTypes; ++t)
                    for (int s = 0; s < 4; ++s)
                    {
                        if (! has (ladder, t, s)) continue;
                        ++count;
                        const Mix m = poleMix (t, s);
                        for (double r : ratios)
                        {
                            const double fc = 1000.0, f = fc * r, g = LadderFilter::coefficient (fc, fs), k = LinearCascade::maxFeedback() * res;
                            LadderFilter lf; lf.setIterations (2); lf.setSaturation (1.0);
                            const double got = sineGain ([&] (double x) { lf.process (x, g, k); return lf.mixed (m.c); }, f, fs, 1e-4, settleFor (fc, res, fs));
                            const double d = std::fabs (dB (got) - dB (LinearCascade::magnitude (t, s, f, fc, res, fs)));
                            if (d > worst) { worst = d; where = responseName (t, s); whereHz = f; }
                        }
                    }
                std::snprintf (line, sizeof line, "5a. ladder at level 1e-4, res %.1f (k = %.2f), %.0f kHz: %d cells on the linear formula, largest deviation %.1e dB (%s at %.0f Hz)",
                               res, LinearCascade::maxFeedback() * res, fs / 1000.0, count, worst, where, whereHz);
                check (worst < 0.05, line);
            }

        // Large signal (printed, not judged): fundamental and total RMS of a 55 Hz sine through HP 18 and HP 24 at
        // cutoff 2 kHz, and both notches at their centre, for input levels 1, 4 and 16, saturation 1, 2 iterations
        const double fs = 192000.0, fc = 2000.0, g = LadderFilter::coefficient (fc, fs);
        for (double res : { 0.0, 0.7 })
        {
            const double k = LinearCascade::maxFeedback() * res;
            std::printf ("ladder large signal, res %.1f (k = %.2f), fc 2 kHz, 192 kHz:\n", res, k);
            struct Probe { int type, slope; double hz; };
            const Probe probes[4] = { { highPass, 2, 55.0 }, { highPass, 3, 55.0 }, { notch, 1, fc }, { notch, 3, fc } };
            for (const Probe& p : probes)
            {
                const Mix m = poleMix (p.type, p.slope);
                std::printf ("  %-8s at %4.0f Hz: small signal %7.1f dB |", responseName (p.type, p.slope), p.hz,
                             dB (LinearCascade::magnitude (p.type, p.slope, p.hz, fc, res, fs)));
                for (double level : { 1.0, 4.0, 16.0 })
                {
                    LadderFilter lf; lf.setIterations (2); lf.setSaturation (1.0);
                    double rms = 0.0;
                    const double fund = sineGain ([&] (double x) { lf.process (x, g, k); return lf.mixed (m.c); }, p.hz, fs, level, 0.5, &rms);
                    std::printf (" level %2.0f: fundamental %6.1f dB, all %6.1f dB |", level, dB (fund), dB (rms));
                }
                std::printf ("\n");
            }
        }
    }

    //==========================================================================================================
    // 5b) Notch depth of the linear model at the cutoff
    {
        double worst = -1000.0;
        for (double res : { 0.0, 0.7 })
            for (double fs : rates)
                for (int s : { 1, 3 })
                {
                    const double depth = dB (linearGain (notch, s, 1000.0, 1000.0, res, fs));
                    const double below = dB (linearGain (notch, s, 500.0, 1000.0, res, fs)), above = dB (linearGain (notch, s, 2000.0, 1000.0, res, fs));
                    std::printf ("%-8s res %.1f, %.0f kHz: at fc %.1f dB, one octave below %.2f dB, above %.2f dB\n", responseName (notch, s), res, fs / 1000.0, depth, below, above);
                    worst = std::fmax (worst, depth);
                }
        std::snprintf (line, sizeof line, "5b. linear notches: depth at the cutoff below -60 dB (shallowest %.1f dB)", worst);
        check (worst < -60.0, line);
    }

    //==========================================================================================================
    // 6) LadderFilter::process is untouched
    {
        // Recorded on 2026-12-22 from the unchanged Source/LadderFilter.h (SHA-256 6f4c1f2b...56aa48) with a
        // throwaway program holding this same ladderChecksum(), compiled with /usr/bin/c++ -O3 -std=gnu++20
        // -arch arm64 (the flags of build/filter). -O0 and -O2 give the same value. With -ffp-contract=off the
        // value differs (0x80692981CF00AE77): the default contraction into fused multiply add is part of it.
        const std::uint64_t recorded = 0xE7CF657AE2BFC262ull, now = ladderChecksum();
        std::snprintf (line, sizeof line, "6. LadderFilter::process unchanged: checksum of stage (3) 0x%016llX (recorded 0x%016llX)",
                       (unsigned long long) now, (unsigned long long) recorded);
        check (now == recorded, line);
    }

    //==========================================================================================================
    // 7) Stability: noise at level 4, cutoff jumps every 64 samples, res 1, every cell
    {
        bool finite = true;
        double overall = 0.0;
        for (double fs : rates)
        {
            std::printf ("stress res 1, %.0f kHz, peaks:", fs / 1000.0);
            for (const Cell& c : cells)
            {
                LinearCascade lc; Noise nz; const Mix m = poleMix (c.type, c.slope);
                double peak = 0.0, g = 0.0;
                const int n = (int) (2.0 * fs);
                for (int i = 0; i < n; ++i)
                {
                    if (i % 64 == 0)
                    {
                        // first half: alternate between the two ends, second half: random, log uniform
                        const double fc = i < n / 2 ? ((i / 64) % 2 ? 20000.0 : 20.0) : 20.0 * std::pow (1000.0, 0.5 + 0.5 * nz.next());
                        g = LadderFilter::coefficient (fc, fs);
                    }
                    const double y = lc.process (4.0 * nz.next(), g, 1.0, m);
                    if (! std::isfinite (y)) { finite = false; break; }
                    peak = std::fmax (peak, std::fabs (y));
                }
                std::printf (" [%s %.1f]", responseName (c.type, c.slope), peak);
                overall = std::fmax (overall, peak);
            }
            std::printf ("\n");
        }
        std::snprintf (line, sizeof line, "7. stress test: every cell stays finite and bounded (largest peak %.1f, limit 100)", overall);
        check (finite && overall < 100.0, line);
    }

    //==========================================================================================================
    // 8) Silence after the input stops (res 0.9, cutoff 1 kHz). ringSeconds is the time for 60 dB. From the level at
    //    the stop down to 1e-12 the prediction is ringSeconds times (dB from that level to 1e-12) / 60, and the
    //    output must be below 1e-12 within twice that.
    {
        bool ok = true; double worstRatio = 0.0;
        for (double fs : rates)
        {
            const double ring = LinearCascade::ringSeconds (1000.0, 0.9, fs);
            std::printf ("silence res 0.9, %.0f kHz, ringSeconds %.2f ms, time to 1e-12 (and its prediction):", fs / 1000.0, 1000.0 * ring);
            for (const Cell& c : cells)
            {
                LinearCascade lc; Noise nz; const Mix m = poleMix (c.type, c.slope);
                const double g = LadderFilter::coefficient (1000.0, fs);
                const int on = (int) (0.25 * fs), total = on + (int) (1.0 * fs);
                double level = 0.0; int last = on;
                for (int i = 0; i < total; ++i)
                {
                    const double y = lc.process (i < on ? nz.next() : 0.0, g, 0.9, m);
                    if (i >= on - (int) (0.01 * fs) && i < on) level = std::fmax (level, std::fabs (y));
                    if (i >= on && std::fabs (y) >= 1e-12) last = i;
                }
                const double t = (last + 1 - on) / fs, predicted = ring * dB (level / 1e-12) / 60.0;
                std::printf (" [%s %.1f (%.1f) ms]", responseName (c.type, c.slope), 1000.0 * t, 1000.0 * predicted);
                ok = ok && t <= 2.0 * predicted;
                worstRatio = std::fmax (worstRatio, t / predicted);
            }
            std::printf ("\n");
        }
        std::snprintf (line, sizeof line, "8. every cell falls below 1e-12 within twice the predicted time (largest ratio %.2f)", worstRatio);
        check (ok, line);
    }

    //==========================================================================================================
    // 9) ringSeconds against the decay of an impulse response: a straight line fitted to the local maxima of |y|
    //    in dB between 10 and 70 dB below the largest one gives the decay rate, T60 = 60 dB over that rate.
    {
        double worst = 0.0;
        for (double res : { 0.5, 0.9 })
            for (double fs : rates)
                for (int type : { (int) lowPass, (int) bandPass })
                {
                    LinearCascade lc; const Mix m = poleMix (type, 3);
                    const double g = LadderFilter::coefficient (1000.0, fs);
                    const int n = (int) (0.5 * fs);
                    std::vector<double> y ((size_t) n);
                    for (int i = 0; i < n; ++i)
                        y[(size_t) i] = std::fabs (lc.process (i == 0 ? 1.0 : 0.0, g, res, m));
                    double top = 0.0; int topAt = 0;
                    for (int i = 0; i < n; ++i) if (y[(size_t) i] > top) { top = y[(size_t) i]; topAt = i; }
                    double sx = 0, sy = 0, sxx = 0, sxy = 0; int cnt = 0;
                    for (int i = topAt + 1; i < n - 1; ++i)
                    {
                        if (! (y[(size_t) i] >= y[(size_t) i - 1] && y[(size_t) i] > y[(size_t) i + 1])) continue;
                        const double level = dB (y[(size_t) i] / top);
                        if (level > -10.0 || level < -70.0) continue;
                        const double t = i / fs;
                        sx += t; sy += level; sxx += t * t; sxy += t * level; ++cnt;
                    }
                    const double slope = (cnt * sxy - sx * sy) / (cnt * sxx - sx * sx);
                    const double measured = -60.0 / slope, predicted = LinearCascade::ringSeconds (1000.0, res, fs);
                    const double dev = measured / predicted - 1.0;
                    std::printf ("ringing %s res %.1f, %.0f kHz: measured T60 %.3f ms, predicted %.3f ms (%+.2f %%, %d maxima)\n",
                                 responseName (type, 3), res, fs / 1000.0, 1000.0 * measured, 1000.0 * predicted, 100.0 * dev, cnt);
                    worst = std::fmax (worst, std::fabs (dev));
                }
        std::snprintf (line, sizeof line, "9. ringSeconds agrees with the measured decay within 15 %% (largest deviation %.2f %%)", 100.0 * worst);
        check (worst < 0.15, line);
    }

    //==========================================================================================================
    // 10) Speed
    {
        std::vector<double> input (65536);
        Noise nz;
        for (double& x : input) x = nz.next();
        for (int type : { (int) lowPass, (int) highPass })
        {
            LinearCascade lc; const Mix m = poleMix (type, 3);
            const double g = LadderFilter::coefficient (1500.0, 192000.0);
            const int n = 20000000;
            double acc = 0.0;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
                acc += lc.process (input[(size_t) (i & 65535)], g, 0.6, m);
            const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / n;
            std::printf ("speed %s: %.2f ns per sample (checksum %.3f)\n", responseName (type, 3), ns, acc);
        }
    }

    std::printf (fails ? "\n%d test(s) failed\n" : "\nAll tests passed\n", fails);
    return fails ? 1 : 0;
}
