#pragma once
#include "Equalizer.h"
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <memory>
#include <vector>

// Stereo-linked, feed-forward dynamic EQ. The FFT drives only the controls,
// so the signal path has no frame delay and needs no overlap-add buffers.
class ResonanceControl
{
public:
    static constexpr std::array<float, 5> anchors { 230, 550, 1300, 3200, 8000 };
    struct Settings
    {
        float detail = 0.5f, attack = 0.255f, release = 0.86f, maxCut = 12.0f;
        bool hard = false;
        std::array<float, 5> focus {};
        float sensitivityDb (float hz) const noexcept
        {
            if (hz <= anchors.front()) return focus.front();
            for (size_t i = 1; i < anchors.size(); ++i)
                if (hz < anchors[i])
                {
                    float t = std::log (hz / anchors[i-1]) / std::log (anchors[i] / anchors[i-1]);
                    t = t * t * (3 - 2*t);
                    return focus[i-1] + t * (focus[i] - focus[i-1]);
                }
            return focus.back();
        }
    };
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        int order = 11;
        while (order < 14 && rate / (1 << order) > 13.0) ++order;
        size = 1 << order;
        binHz = (float) (rate / size);
        fft = std::make_unique<juce::dsp::FFT> (order);
        ring.resize (size);
        input.resize (size);
        output.resize (size);
        window.resize (size);
        power.resize (size / 2);
        history.resize (size / 2);
        prefix.resize (size / 2 + 1);
        bias.resize (size / 2);
        for (int i = 0; i < size / 2; ++i)
        {
            const float octaves = std::log2 (std::max (1.0f, i * binHz) / 3200.0f);
            bias[i] = 3.0f * std::exp (-octaves * octaves);
        }
        juce::dsp::WindowingFunction<float>::fillWindowingTables (
            window.data(), size, juce::dsp::WindowingFunction<float>::hann, false);
        eq.prepare (rate);
        reset();
    }

    void reset() noexcept
    {
        std::fill (history.begin(), history.end(), 0.0f);
        write = 0;
        remaining = size;
        asleep = true;
        bands = {};
        eq.reset();
        publish();
    }

    EqParams display() const noexcept
    {
        EqParams result;
        for (size_t i = 0; i < cuts.size(); ++i)
        {
            const float db = cuts[i].load (std::memory_order_relaxed);
            if (db < -0.01f)
            {
                result.on = true;
                result.bands[i] = { Equalizer::bell, centres[i].load (std::memory_order_relaxed), db, displayQ.load (std::memory_order_relaxed) };
            }
        }
        return result;
    }

    void process (float* l, float* r, int n, float amount, float threshold, float smoothness, const Settings& settings) noexcept
    {
        if (! fft || n <= 0) return;
        if (amount <= 0.0f)
        {
            if (asleep) return;
            eq.process (l, r, n, EqParams {});
            bypassSamples += n;
            if (bypassSamples >= 0.04 * rate) reset();
            return;
        }
        asleep = false;
        bypassSamples = 0;
        while (n > 0)
        {
            const int count = std::min (n, remaining);
            for (int i = 0; i < count; ++i)
            {
                ring[write] = { l[i], r[i] };
                write = (write + 1) & (size - 1);
            }
            eq.process (l, r, count, bands);
            l += count;
            r += count;
            n -= count;
            remaining -= count;
            if (remaining == 0)
            {
                analyse (amount, threshold, smoothness, settings);
                remaining = size / 2;
            }
        }
    }

private:
    struct Peak { float hz = 0, depth = 0; };
    std::atomic<float> displayQ { 12.0f };
    using Complex = std::complex<float>;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<Complex> ring, input, output;
    std::vector<float> window, power, history, bias;
    std::vector<double> prefix;
    double rate = 48000;
    float binHz = 0;
    int size = 0, remaining = 0, write = 0, bypassSamples = 0;
    bool asleep = true;
    Equalizer eq;
    EqParams bands;
    std::array<std::atomic<float>, 4> centres {}, cuts {};

    void publish() noexcept
    {
        for (size_t i = 0; i < cuts.size(); ++i)
        {
            centres[i].store (bands.bands[i].freq, std::memory_order_relaxed);
            cuts[i].store (bands.bands[i].gainDb, std::memory_order_relaxed);
        }
    }

    void analyse (float amount, float threshold, float smoothness, const Settings& settings) noexcept
    {
        for (int i = 0; i < size; ++i)
            input[i] = ring[(write + i) & (size - 1)] * window[i];
        fft->perform (input.data(), output.data(), false);

        // Packing L+iR and adding the mirrored powers cancels cross terms,
        // including for opposite-polarity stereo content.
        const float scale = 4.0f / (float) (size * size);
        float strongest = 0;
        for (int i = 1; i < size / 2; ++i)
        {
            power[i] = scale * (std::norm (output[i]) + std::norm (output[size - i]));
            prefix[i+1] = prefix[i] + power[i];
            strongest = std::max (strongest, power[i]);
        }

        std::array<Peak, 4> peaks {};
        const float floor = std::max (1.0e-7f, strongest * 0.001f);
        const float dt = (float) (0.5 * size / rate);
        // Learn relative spectral prominence locally. A short attack confirms
        // repeated peaks, a slower decay remembers them across brief gaps.
        const float q = 4 + 16 * settings.detail;
        displayQ.store (q, std::memory_order_relaxed);
        const float learn = 1 - std::exp (-dt / (0.25f + 2.5f * smoothness));
        const float forget = 1 - std::exp (-dt / (1.0f + 8.0f * smoothness));
        // Preserve the gentle half of the dial. Above halfway, sustained
        // peaks can use a steeper ratio and a shorter low-mid transition.
        const float extra = std::max (0.0f, 2.0f * amount - 1.0f);
        const int stop = std::min (size / 2 - 2, (int) (9500 / binHz));
        for (int i = (int) std::ceil (180 / binHz); i <= stop; ++i)
        {
            const float p = power[i];
            const float hz = i * binHz;
            // Approximately two auditory filter widths on either side.
            const float erb = 24.7f * (1.0f + 0.00437f * hz);
            const int radius = std::min ({ std::max (6, (int) (2 * erb / binHz)), i - 1, size / 2 - i - 1 });
            if (radius < 4) continue;
            const double neighbours = (prefix[i-2] - prefix[i-radius]) + (prefix[i+radius+1] - prefix[i+3]);
            const float background = std::max (floor, (float) (neighbours / (2 * (radius - 2))));
            const float ratio = p / background;
            const float evidence = p > floor ? std::clamp ((ratio - 5) / 60, 0.0f, 1.0f) : 0.0f;
            history[i] += (evidence - history[i]) * (evidence > history[i] ? learn : forget);
            if (p <= floor || p < power[i-1] || p <= power[i+1]) continue;
            const float persistence = std::max ({ history[i-1], history[i], history[i+1] });
            const float contrast = 10.0f * std::log10 (ratio) + bias[i] + 4.0f * persistence;
            const float offset = 0.5f * (power[i+1] - power[i-1]) / (2*p - power[i-1] - power[i+1]);
            const float centre = (i + offset) * binHz;
            if (centre < 180.0f) continue;
            const float strength = settings.hard ? std::max (extra * persistence, amount) : extra * persistence;
            const float gentle = std::clamp ((hz - 180) / 180, 0.0f, 1.0f);
            const float focused = std::clamp ((centre - 180) / 65, 0.0f, 1.0f);
            const float weight = gentle + strength * (focused - gentle);
            const float localThreshold = std::max (2.0f, threshold - settings.sensitivityDb (centre));
            // Hard adds an absolute-level gate and a steeper ratio. Depth
            // lowers the gate while retaining the local prominence test.
            const float over = contrast - localThreshold;
            const float excess = settings.hard
                ? std::min (over * 1.4f, 10.0f * std::log10 (p) + 18.0f + 36.0f * amount)
                : over;
            const float reduction = std::clamp (excess * (settings.hard ? 1.1f : 0.45f + 0.4f * strength),
                                                0.0f, 5.7f + 6.3f * strength);
            const float depth = amount * weight * (0.2f + 0.8f * persistence) * reduction
                              * std::min (1.0f, p / (floor * 12));
            if (depth <= 0.01f) continue;
            Peak candidate { centre, std::min (settings.maxCut, depth) };
            // Keep at most one cut per neighbourhood.
            for (auto& peak : peaks)
                if (std::abs (peak.hz - candidate.hz) < 0.22f * candidate.hz)
                {
                    if (candidate.depth > peak.depth) peak = candidate;
                    candidate = {};
                    break;
                }
            auto weakest = std::min_element (peaks.begin(), peaks.end(),
                [] (Peak a, Peak b) { return a.depth < b.depth; });
            if (candidate.depth > weakest->depth) *weakest = candidate;
        }

        const float attack = 1 - std::exp (-dt / settings.attack);
        const float release = 1 - std::exp (-dt / settings.release);
        bands.on = true;
        // Match before assigning free bands so that old cuts fade in place
        // instead of sweeping audibly across unrelated notes.
        for (auto& band : bands.bands)
        {
            if (band.type == Equalizer::off) continue;
            band.q = q;
            float target = 0;
            for (auto& peak : peaks)
                if (std::abs (peak.hz - band.freq) < 0.08f * band.freq)
                {
                    band.freq += 0.4f * (peak.hz - band.freq);
                    target = -peak.depth;
                    peak = {};
                    break;
                }
            band.gainDb += (target < band.gainDb ? attack : release) * (target - band.gainDb);
            band.gainDb = std::max (-settings.maxCut, band.gainDb);
            if (target == 0 && band.gainDb > -0.06f) band = {};
        }
        for (auto peak : peaks)
        {
            if (peak.depth <= 0) continue;
            // Do not stack a fresh cut on the tail of a nearby moving peak.
            if (std::any_of (bands.bands.begin(), bands.bands.end(), [peak] (const EqBand& b)
                { return b.type != Equalizer::off && std::abs (b.freq - peak.hz) < 0.18f * peak.hz; }))
                continue;
            for (auto& band : bands.bands)
                if (band.type == Equalizer::off)
                {
                    band = { Equalizer::bell, peak.hz, -attack * peak.depth, q };
                    break;
                }
        }
        publish();
    }
};
