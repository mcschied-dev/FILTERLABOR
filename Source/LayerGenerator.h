#pragma once
#include "DroneSources.h"
#include <algorithm>
#include <atomic>
#include <vector>

namespace drone
{
struct Stereo { float l = 0, r = 0; };

using Cycle = std::array<float, 2049>;
struct Material
{
    std::vector<Cycle> cycles;
    struct Partial { float hz = 0, level = 0; };
    using Spectrum = std::array<Partial, 16>;
    std::array<Spectrum, 64> spectra {};
    std::vector<Stereo> samples;
    std::array<std::vector<Stereo>, 8> octaves;
    const std::vector<Stereo>& audio (int octave) const noexcept
    {
        return octave == 0 ? samples : octaves[(size_t) octave - 1];
    }
    double rate = 48000, reference = 110;
    float gain = 1;
};

struct GeneratorParams
{
    float position = 0.42f, size = 0.55f, spread = 0.25f, density = 0.55f, tune = 0;
    std::array<float, 4> extra { .5f, 0, 0, .5f };
    bool local = false, paired = false;
    std::array<float, 8> stereo {};
    float pan = 0;
    int choice = 0;
    std::array<std::array<float, 5>, 4> operators { {
        {1, .1f, .22f, 1, .2f}, {1, .1f, .22f, 1, .2f},
        {1, .1f, .22f, 1, .2f}, {1, .1f, .22f, 1, .2f} } };
    const Material* imported = nullptr;
    const Material* spectrum = nullptr;
    const Material* clip = nullptr;  // borrowed for one process() call only
    uint64_t revision = 0, tableRevision = 0;
};

inline float pairRate (float x) { return .01f + 3.99f * x * x; }
inline float pairCutoff (float x) { return 60.f * std::exp2 (8 * x); }

inline float grainMs (float size) { return 12.0f * std::pow (40.0f, size); }
inline float grainsPerSecond (float density) { return 4.0f + 60.0f * density * density; }

// Single-cycle tables, built at compile time. No first-use initialisation on the audio thread.
namespace waves
{
    constexpr double tau = 6.283185307179586;
    constexpr int n = 2048;
    constexpr auto sine = []
    {
        std::array<float, n + 1> t {};
        double x = 0, y = 1;
        for (int i = 0; i < n; ++i)
        {
            t[i] = (float) x;
            const double a = x * 0.9999952938095762 + y * 0.003067956762965976;
            y = y * 0.9999952938095762 - x * 0.003067956762965976;
            x = a;
        }
        return t;
    }();
    inline constexpr auto tables = []
    {
        std::array<std::array<float, n + 1>, 4> bank {};
        for (int i = 0; i < n; ++i)
        {
            auto h = [i] (int k) { return sine[(k * i) % n]; };
            bank[0][i] = h (1);
            bank[1][i] = 0.78f * h (1) + 0.43f * h (2) + 0.18f * h (3);
            bank[2][i] = 0.68f * h (1) + 0.46f * h (3) - 0.23f * h (5) + 0.15f * h (7);
            bank[3][i] = 0.48f * h (1) + 0.39f * h (4) + 0.42f * h (6) + 0.24f * h (9);
        }
        return bank;
    }();
    inline double wrap (double x) noexcept { return x - std::floor (x); }
    inline float read (double phase, const std::array<float, n + 1>& table = sine) noexcept
    {
        const double x = n * wrap (phase);
        const int i = std::min (n - 1, (int) x);
        return table[i] + (float) (x - i) * (table[i + 1] - table[i]);
    }
    inline float scan (double phase, float shape) noexcept
    {
        const float x = 3 * std::clamp (shape, 0.0f, 1.0f);
        const int i = std::min (2, (int) x);
        const float a = read (phase, tables[i]);
        return a + (x - i) * (read (phase, tables[i + 1]) - a);
    }
}

namespace waves
{
    // Eight spectral families, each with eight variations. Interpolate between four
    // phase-aligned keyframes per table. Bank zero retains the original four cycles.
    using Bank = std::array<Cycle, 4>;
    inline std::array<Bank, 64> makeLibrary()
    {
        std::array<Bank, 64> result {};
        result[0] = tables;
        for (int id = 1; id < 64; ++id)
            for (int frame = 0; frame < 4; ++frame)
            {
                auto& dst = result[id][frame];
                const double colour = double (id % 8) / 7, t = frame / 3.0;
                for (int h = 1; h <= 20; ++h)
                {
                    const double centre = 2 + 9 * t + 5 * colour;
                    const double band = std::exp (-0.22 * (h - centre) * (h - centre));
                    double a = 1;
                    switch (id / 8)
                    {
                        case 0: a = 1.0 / std::pow (h, 2.2 - t - colour); break;
                        case 1: a = (h % 2 ? 1 : .15) * (1 + 6 * band) / h; break;
                        case 2: a = (h % 2 ? 1 : 0) * std::cos (0.32 * h * (t + colour)) / std::sqrt (h); break;
                        case 3: a = std::sin (h * h * (.12 + .23 * colour)) * (.12 + band); break;
                        case 4: a = (h == 1 || h == 2 || h == 4 || h == 8 || h == 16) ? std::pow (.26 + .7 * t, std::log2 (h)) * (1 + colour * h * .2) : 0; break;
                        case 5: a = (1 + std::cos (h * (.3 + colour))) * std::exp (-h * (.52 - .47 * t)); break;
                        case 6: a = (h % 3 == 1 ? 1.0 : .06) * (.05 + band); break;
                        default: a = (.15 + 3 * band + 1.8 * std::exp (-.65 * std::pow (h - 3 - colour * 3, 2))) / h;
                    }
                    const float amp = (float) (h == 1 ? .85 : a);
                    for (int j = 0; j < n; ++j) dst[j] += amp * sine[(j * h) % n];
                }
                float peak = 0;
                for (float v : dst) peak = std::max (peak, std::abs (v));
                for (float& v : dst) v /= peak;
            }
        return result;
    }
    inline const auto library = makeLibrary();

    inline float lookup (int id, const Material* custom, double phase, float morph) noexcept
    {
        const bool imported = id == 64 && custom && ! custom->cycles.empty();
        const int count = imported ? (int) custom->cycles.size() : 4;
        const auto* data = imported ? custom->cycles.data() : library[id >= 0 && id < 64 ? id : 0].data();
        const float x = std::clamp (morph, 0.0f, 1.0f) * (count - 1);
        const int i = (int) x;
        const float a = read (phase, data[i]);
        return a + (x - i) * (read (phase, data[std::min (count - 1, i + 1)]) - a);
    }
    inline double warp (double phase, float bend, float symmetry) noexcept
    {
        const double split = 0.1 + 0.8 * symmetry;
        const double v = phase < split ? 0.5 * phase / split : 0.5 + 0.5 * (phase - split) / (1 - split);
        return v + 0.155 * bend * read (v);
    }
}

}
#include "GrainReels.h"
#include "GrainAtlas.h"

namespace drone
{
struct LayerMeter
{
    std::array<std::atomic<float>, 32> values {};
    std::atomic<int> active { 0 }, source { -1 };
};

class GrainCloud
{
    struct Grain
    {
        double cursor, step, phase, speed;
        float gain, pan, shape, contour, travel;
        int octave;
    };
    std::array<Grain, 32> pool {};
    int count = 0;
    double untilNext = 0, scan = 0;

public:
    void reset() noexcept { count = 0; untilNext = scan = 0; }

    void publish (LayerMeter& meter) const noexcept
    {
        for (int i = 0; i < count; ++i)
            meter.values[i].store (pool[i].shape + (float) pool[i].phase * pool[i].travel, std::memory_order_relaxed);
        meter.active.store (count, std::memory_order_relaxed);
    }

    Stereo next (const GeneratorParams& p, const Material* clip, double hz, double rate, uint32_t& seed,
                 const atlas::Tape* tape = nullptr) noexcept
    {
        const double seconds = tape ? tape->seconds : clip ? clip->samples.size() / clip->rate : 4;
        scan = waves::wrap (scan + (p.extra[0] - 0.5) * 4 / (seconds * rate));
        if (--untilNext <= 0)
        {
            const double density = grainsPerSecond (p.density);
            untilNext += rate / density * (1.0 + 0.18 * p.spread * bipolar (seed));
            if (count < (int) pool.size())
            {
                auto& g = pool[count++];
                const double duration = grainMs (p.size) * 0.001;
                const double base = scan == 0 ? p.position : waves::wrap (p.position + scan);
                const double pos = std::clamp (base + p.spread * 0.5 * bipolar (seed), 0.0, 1.0);
                const double pitch = hz * std::exp2 ((0.023 * p.spread + p.extra[1]) * bipolar (seed));
                const bool reverse = p.extra[2] > 0 && uniform01 (seed) < p.extra[2];
                g.contour = p.extra[3];
                g.travel = 0;
                g.phase = 0;
                g.speed = 1.0 / (duration * rate);
                g.pan = bipolar (seed);
                g.shape = (float) pos;
                g.gain = (float) (0.92 / std::sqrt (std::max (1.0, duration * density)));
                if (tape)
                {
                    g.gain *= 2.f; // Compensate for the long swells in the Atlas materials.
                    g.step = std::min ({ 8., pitch / 220., rate * .45 / 1760. }) / rate;
                    g.cursor = pos * std::max (0., seconds - g.step / g.speed);
                    if (reverse) { g.cursor += g.step / g.speed; g.step = -g.step; }
                    g.shape = (float) (g.cursor / seconds);
                    g.travel = (float) (g.step / (g.speed * seconds));
                }
                else if (clip)
                {
                    g.step = std::min (8.0, pitch / clip->reference) * clip->rate / rate;
                    g.octave = 0;
                    while (g.step > 1.08 && g.octave < (int) clip->octaves.size() && ! clip->octaves[g.octave].empty())
                    {
                        ++g.octave;
                        g.step *= 0.5;
                    }
                    const double last = (double) clip->audio (g.octave).size() - 2;
                    // Fit even the last grain into the recording, never wrap at an arbitrary splice.
                    g.speed = std::max (g.speed, g.step / last);
                    g.cursor = pos * std::max (0.0, last - g.step / g.speed);
                    if (reverse) { g.cursor += g.step / g.speed; g.step = -g.step; }
                    g.shape = (float) (g.cursor / last);
                    g.travel = (float) (g.step / (g.speed * last));
                    g.gain *= clip->gain;
                }
                else
                {
                    g.cursor = pos * 173.0 + 0.2 * bipolar (seed);
                    g.step = (reverse ? -pitch : pitch) / rate;
                }
            }
        }
        Stereo out;
        for (int i = 0; i < count;)
        {
            auto& g = pool[i];
            Stereo x;
            if (tape) x = tape->read (g.cursor);
            else if (clip)
            {
                const auto& audio = clip->audio (g.octave);
                const size_t j = std::min ((size_t) std::max (0.0, g.cursor), audio.size() - 2);
                const auto a = audio[j], b = audio[j + 1];
                const float t = (float) (g.cursor - (double) j);
                x = { a.l + t * (b.l - a.l), a.r + t * (b.r - a.r) };
            }
            else
            {
                const float v = waves::scan (g.cursor, g.shape);
                x = { v, v };
            }
            const double peak = 0.06 + 0.88 * g.contour;
            const double shape = g.phase < peak ? g.phase / peak : (1 - g.phase) / (1 - peak);
            const float w = g.gain * (0.5f - 0.5f * waves::read (0.25 + 0.5 * shape));
            out.l += w * x.l * (1.0f - g.pan);
            out.r += w * x.r * (1.0f + g.pan);
            g.cursor += g.step;
            g.phase += g.speed;
            if (g.phase >= 1.0) g = pool[--count];
            else ++i;
        }
        return out;
    }
};

// The oscillator and resonator paths run at the filter rate. Grains and frozen partials run at
// host rate and interpolate into the oversampled mixer. Each layer owns its phases and random stream.
class LayerGenerator
{
    struct Mode
    {
        double phase = 0, inc = 0, z1 = 0, z2 = 0, a = 0, b = 0;
        float level = 0, target = 0;
    };
    std::array<Mode, 16> modes {};
    GrainCloud cloud;
    GeneratorParams p;
    uint32_t seed = 1;
    double phase[2] {}, mod[2][4] {}, unison[2][3] {}, drift = 0, rate = 48000, hz = 110, envelopeTime = 0;
    float feedback[2] {}, level[4] {}, pulseGain[2] { 1, 1 }, heldNoise[2] {};
    float cycle = 0, strike = 0, lastTable[2] {}, oldTable[2] {}, transition = 1;
    int previousTable = -1, previousReel = 0;
    uint64_t tableRevision = 0;
    int type = granular, factor = 1, tick = 0;
    float width = 0, pan = 0, slew = 0;
    Stereo previous, next, tail;
    float tailDecay = 0;
    uint64_t revision = 0;
    bool fresh = true;

public:
    void publish (LayerMeter& meter) const noexcept
    {
        if (type == granular) { cloud.publish (meter); return; }
        const int n = type == resonator ? 6 : type == spectralFreeze ? 16 : 0;
        for (int i = 0; i < n; ++i)
        {
            const auto& m = modes[i];
            meter.values[i].store (type == resonator ? (float) std::sqrt (m.z1 * m.z1 + m.z2 * m.z2) : m.level,
                                   std::memory_order_relaxed);
        }
        meter.active.store (n, std::memory_order_relaxed);
    }

    void start (int source, uint32_t random) noexcept
    {
        *this = LayerGenerator();
        type = source;
        seed = random ? random : 1;
        phase[1] = 0.19;
    }

    void control (const SourceControl& sc, const GeneratorParams& target, int oversampling) noexcept
    {
        const float c = fresh ? 1.0f : 1.0f - std::exp (-sc.realSeconds / 0.018f);
        auto follow = [c] (float& x, float y) { x += c * (y - x); };
        auto unit = [] (float x) { return std::isfinite (x) ? std::clamp (x, 0.0f, 1.0f) : 0.0f; };
        follow (p.position, unit (target.position)); follow (p.size, unit (target.size));
        follow (p.spread, unit (target.spread)); follow (p.density, unit (target.density));
        follow (p.tune, std::isfinite (target.tune) ? std::clamp (target.tune, -24.0f, 24.0f) : 0.0f);
        for (size_t j = 0; j < 4; ++j) follow (p.extra[j], unit (target.extra[j]));
        p.choice = target.choice;
        follow (width, sc.width); follow (pan, sc.pan);
        fresh = false;
        factor = (type == granular || type == spectralFreeze) ? std::max (1, oversampling) : 1;
        rate = sc.sampleRate / factor;
        hz = std::min (sc.f0 * std::exp2 (p.tune / 12.0), rate * 0.18);
        slew = (float) (1.0 - std::exp (-1.0 / (0.018 * rate)));
        tailDecay = (float) std::exp (-1.0 / (0.003 * rate));
        drift = waves::wrap (drift + sc.wanderSeconds * 0.085);
        if (type == fm)
        {
            // Loop a separate ADSR per operator so sustained drones can articulate without MIDI.
            envelopeTime = waves::wrap (envelopeTime + sc.realSeconds / (0.25 + 15.75 * p.extra[3] * p.extra[3]));
            for (int i = 0; i < 4; ++i)
            {
                const auto& op = target.operators[(size_t) i];
                const float t = (float) envelopeTime;
                const float a = 0.001f + .29f * op[1], d = .001f + .29f * op[2], r = .001f + .36f * op[4];
                const float envelope = t < a ? t / a : t < a + d ? 1 + (op[3] - 1) * (t - a) / d :
                                       op[3] * std::min (1.0f, (1 - t) / r);
                follow (level[i], op[0] * envelope);
            }
        }
        if (type == spectralFreeze)
        {
            const auto* clip = target.spectrum;
            const size_t frame = (size_t) std::lround (63 * p.position);
            const auto* spectrum = clip ? &clip->spectra[frame] : nullptr;
            for (int i = 0; i < (int) modes.size(); ++i)
            {
                auto& m = modes[i];
                double ratio = spectrum ? (*spectrum)[i].hz / clip->reference : i + 1;
                ratio += p.extra[1] * (std::max (1.0, std::round (ratio)) - ratio);
                const double f = hz * ratio * (1.0 + p.spread * 0.006 * ((i & 1) ? 1 : -1)
                                      + .018 * p.extra[2] * waves::read (drift * (1 + i * .13) + i * .39));
                m.inc += c * (f / rate - m.inc);
                float amplitude = spectrum ? (*spectrum)[i].level : (float) ((0.8 + 0.2 * waves::read (p.position * (i + 1))) / (i + 1));
                const float neighbour = spectrum ? 0.5f * (clip->spectra[frame > 2 ? frame - 3 : 0][i].level
                                      + clip->spectra[std::min ((size_t) 63, frame + 3)][i].level) : 0.25f;
                amplitude += p.extra[0] * (neighbour - amplitude);
                amplitude *= std::exp2 ((p.extra[3] - .5f) * std::clamp ((float) ratio - 2, -2.0f, 3.0f));
                m.target = f < rate * 0.44 ? amplitude * std::clamp (1 + 15 * p.density - i, 0.0f, 1.0f)
                              * std::exp (-0.7f * i * (1 - p.size)) : 0;
            }
        }
        if (type == resonator)
        {
            cycle += sc.realSeconds * (0.35f + 3 * p.density);
            if (cycle >= 1) { cycle -= 1; strike = 1; }
            strike *= std::exp (-sc.realSeconds * 35);
            const double body = hz * std::exp2 (1.0 - 2.0 * p.extra[0]);
            for (int i = 0; i < 6; ++i)
            {
                auto& m = modes[i];
                const double decay = std::exp (-(1 + .6 * p.extra[1] * i * i) / (rate * (0.03 + 1.8 * p.size * p.size)));
                const double f = body * (1 + i + p.position * i * i * 0.23) * (1 + (i % 2) * 0.012 * p.spread);
                const double angle = waves::tau * std::min (0.44, f / rate);
                m.a = decay * std::cos (angle);
                m.b = decay * std::sin (angle);
                m.target = f < rate * 0.44 ? std::clamp (1 + 5 * p.extra[2] - i, 0.0f, 1.0f)
                              * (float) (std::sqrt (1 - decay * decay) / (1 + 0.55 * i)) : 0;
            }
        }
    }

    void render (float& left, float& right, const GeneratorParams& input) noexcept
    {
        const int reel = type == granular && ! input.clip ? std::clamp (input.choice, 0, atlas::first + atlas::count - 1) : 0;
        if (input.revision != revision || reel != previousReel)
        {
            previousReel = reel;
            // Keep the last value continuous when an immutable recording is retired mid-grain.
            if (type == granular) tail = next;
            cloud.reset();
            revision = input.revision;
            tick = 0;
        }
        if (tick == 0)
        {
            previous = next;
            if (type == wavetable && (previousTable != p.choice || tableRevision != input.tableRevision))
            {
                transition = 0;
                for (int ch = 0; ch < 2; ++ch) oldTable[ch] = lastTable[ch];
                previousTable = p.choice;
                tableRevision = input.tableRevision;
            }
            const auto* tape = reel >= atlas::first ? &atlas::library()[(size_t) (reel - atlas::first)] : nullptr;
            const auto* clip = reel && reel <= reelCount ? &grainReels()[(size_t) reel - 1].data : input.clip;
            next = sample (type == wavetable ? input.imported : clip, tape);
        }
        const float t = (float) (++tick) / factor;
        if (tick >= factor) tick = 0;
        const float l = previous.l + t * (next.l - previous.l), r = previous.r + t * (next.r - previous.r);
        const float mid = 0.5f * (l + r), side = 0.5f * width * (l - r);
        left = (mid + side) * (1 - pan);
        right = (mid - side) * (1 + pan);
    }

private:
    Stereo sample (const Material* clip, const atlas::Tape* tape) noexcept
    {
        if (type == granular)
        {
            const auto v = cloud.next (p, clip, hz, rate, seed, tape);
            tail.l *= tailDecay;
            tail.r *= tailDecay;
            return { v.l + tail.l, v.r + tail.r };
        }
        Stereo y;
        if (type == spectralFreeze || type == resonator)
        {
            const bool freeze = type == spectralFreeze;
            const float exciter = freeze ? 0 : bipolar (seed) * (0.3f + p.density) * (1 + p.extra[3] * (4 * strike - .85f));
            for (int i = 0; i < (freeze ? 16 : 6); ++i)
            {
                auto& m = modes[i];
                float v;
                if (freeze)
                {
                    m.phase = waves::wrap (m.phase + m.inc);
                    m.level += slew * (m.target - m.level);
                    const double offset = (i & 1) ? 0.1 : -0.1;
                    y.l += 0.65f * m.level * waves::read (m.phase + offset);
                    y.r += 0.65f * m.level * waves::read (m.phase - offset);
                    continue;
                }
                else
                {
                    // Complex one-pole resonator. Rotation and decay remain stable under tuning changes.
                    const double x = m.a * m.z1 - m.b * m.z2 + m.target * exciter;
                    m.z2 = m.b * m.z1 + m.a * m.z2;
                    m.z1 = x;
                    v = (float) (0.65 * x);
                }
                const float side = (i & 1) ? 0.78f : -0.78f;
                y.l += v * (1 + side);
                y.r += v * (1 - side);
            }
            return y;
        }
        const float motion = p.density * waves::read (drift);
        if (transition < 1) transition = std::min (1.0f, transition + (float) (90.0 / rate));
        for (int ch = 0; ch < 2; ++ch)
        {
            const double inc = hz / rate * (1.0 + (ch ? 1 : -1) * width * p.spread * 0.012);
            auto& ph = phase[ch];
            ph = waves::wrap (ph + inc);
            float v;
            if (type == wavetable)
            {
                const float body = waves::read (ph);
                const auto read = [&] (double pos) { return waves::lookup (p.choice, clip, waves::warp (pos, p.extra[0], p.extra[1]),
                                                                              p.position + 0.28f * motion); };
                float colour = read (ph);
                float norm = 1;
                for (int k = 0; k < 3; ++k)
                {
                    auto& u = unison[ch][k];
                    u = waves::wrap (u + inc * (1 + (k == 1 ? -1 : 1) * (k + 1) * .007 * p.spread));
                    const float mix = std::clamp (p.extra[2] * 3 - k, 0.0f, 1.0f);
                    if (mix > 0) { colour += mix * read (u); norm += mix * mix; }
                }
                v = body + p.size * (colour / std::sqrt (norm) - body);
                v = lastTable[ch] = oldTable[ch] + transition * (v - oldTable[ch]);
            }
            else if (type == fm)
            {
                auto& op = mod[ch];
                op[1] = waves::wrap (op[1] + inc * (0.5 + 4.5 * p.position));
                op[2] = waves::wrap (op[2] + inc * (0.5 + 4.5 * p.extra[1]));
                op[3] = waves::wrap (op[3] + inc * (0.5 + 4.5 * p.extra[2]));
                const double depth = p.size * (0.58 + 0.28 * motion);
                const float d = level[3] * waves::read (op[3]);
                const float c = level[2] * waves::read (op[2] + (p.choice == 1 || p.choice == 2 ? depth * d : 0));
                const float b = level[1] * waves::read (op[1] + (p.choice == 1 ? depth * c : 0) + .17 * p.extra[0] * feedback[ch]);
                feedback[ch] = b;
                v = level[0] * waves::read (ph + depth * (p.choice == 3 ? (b + c + d) * .58 : b));
                if (p.choice == 2) v = .7f * (v + c);
            }
            else
            {
                if (ph < inc)
                {
                    pulseGain[ch] = uniform01 (seed) < .94f * p.extra[1] ? 0 : 1;
                    heldNoise[ch] = bipolar (seed);
                }
                const double a = ph / (0.15 + 0.85 * p.size);
                const double carrier = a * (1 + 5 * p.position + 0.4 * motion + p.extra[2] * heldNoise[ch]);
                const float s = waves::read (carrier + p.extra[3] * .35 * waves::read (2 * carrier));
                v = a >= 1 ? 0 : 1.6f * pulseGain[ch] * (s + p.extra[0] * (s * s * s - s)) * waves::read (0.5 * a);
            }
            (ch ? y.r : y.l) = 0.65f * v;
        }
        if (type == wavetable)
        {
            const float sum = .5f * (y.l + y.r);
            y.l = sum + p.extra[3] * (y.l - sum);
            y.r = sum + p.extra[3] * (y.r - sum);
        }
        return y;
    }
};
}
