// Test of what the particle picture hears (Source/ParticleAudio.h), without JUCE and without a graphics card.
//   cmake --build build --target particle_audio_test && ./build/particle_audio_test
#include "../Source/ParticleAudio.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <limits>
#include <random>

namespace
{
int failures = 0;
void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

constexpr double pi2 = 6.283185307179586;
using Source = std::function<void (double t, float& l, float& r)>;

// Runs a source through a listener: blocks of the given size, one picture every 1 / fps seconds.
particle::Drive run (particle::Listener& listener, const Source& source, double seconds, double rate = 48000.0,
                     int block = 256, double fps = 60.0, double startAt = 0.0, float* peakFlux = nullptr)
{
    std::vector<float> l ((size_t) block), r ((size_t) block);
    const long long total = (long long) (seconds * rate);
    double sinceFrame = 0.0;
    particle::Drive last = listener.now();
    for (long long done = 0; done < total; done += block)
    {
        for (int i = 0; i < block; ++i)
            source (startAt + (double) (done + i) / rate, l[(size_t) i], r[(size_t) i]);
        listener.push (l.data(), r.data(), block);
        sinceFrame += (double) block / rate;
        while (sinceFrame >= 1.0 / fps)
        {
            sinceFrame -= 1.0 / fps;
            last = listener.analyse (1.0 / fps);
            if (peakFlux != nullptr) *peakFlux = std::max (*peakFlux, last.flux);
        }
    }
    return last;
}

Source sine (double hz, double amplitude)
{
    return [=] (double t, float& l, float& r) { l = r = (float) (amplitude * std::sin (pi2 * hz * t)); };
}

int loudestBand (const particle::Drive& d)
{
    return (int) (std::max_element (d.bands.begin(), d.bands.end()) - d.bands.begin());
}

int bandOf (float hz)
{
    for (int b = 0; b < particle::numBands; ++b)
        if (hz < particle::bandEdgeHz (b + 1)) return b;
    return particle::numBands - 1;
}
}

int main()
{
    std::printf ("1. Silence\n");
    {
        particle::Listener listener;
        listener.prepare (48000.0);
        const auto d = run (listener, [] (double, float& l, float& r) { l = r = 0.0f; }, 3.0);
        float sum = d.level + d.bass + d.mid + d.high + d.flux + d.motion + d.width;
        for (float b : d.bands) sum += b;
        std::printf ("     sum of all values %.6f\n", sum);
        check (sum == 0.0f, "silence gives exactly zero everywhere");
    }

    std::printf ("2. Where a tone lands\n");
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        particle::Listener listener;
        listener.prepare (rate);
        const auto low = run (listener, sine (60.0, 0.1), 3.0, rate);
        std::printf ("     %.0f Hz rate, window %d: 60 Hz in band %d (expected %d), bass %.2f mid %.2f high %.2f level %.2f\n",
                     rate, listener.windowSize(), loudestBand (low), bandOf (60.0f), low.bass, low.mid, low.high, low.level);
        check (std::abs (loudestBand (low) - bandOf (60.0f)) <= 1, "60 Hz lights its own band");
        check (low.bass > 0.5f && low.mid < 0.25f * low.bass && low.high < 0.05f, "60 Hz is bass only");
        listener.reset();
        const auto top = run (listener, sine (5000.0, 0.1), 3.0, rate);
        check (loudestBand (top) == bandOf (5000.0f), "5 kHz lights its own band");
        check (top.high > 0.5f && top.bass < 0.05f && top.mid < 0.25f * top.high, "5 kHz is high only");
        check (top.centroid > low.centroid + 0.4f, "brightness rises with the pitch");
    }

    std::printf ("3. The same sound 14 dB quieter\n");
    {
        particle::Listener loud, quiet;
        loud.prepare (48000.0);
        quiet.prepare (48000.0);
        const auto chord = [] (double a) {
            return [=] (double t, float& l, float& r) {
                l = r = (float) (a * (std::sin (pi2 * 73.4 * t) + 0.6 * std::sin (pi2 * 220.0 * t) + 0.3 * std::sin (pi2 * 1760.0 * t)));
            };
        };
        const auto a = run (loud, chord (0.1), 60.0), b = run (quiet, chord (0.02), 60.0);
        float worst = std::abs (a.level - b.level);
        for (int i = 0; i < particle::numBands; ++i) worst = std::max (worst, std::abs (a.bands[(size_t) i] - b.bands[(size_t) i]));
        std::printf ("     level %.3f and %.3f, largest difference %.4f\n", a.level, b.level, worst);
        check (worst < 0.02f, "after a minute the picture is the same");
        check (a.level > 0.6f && a.level < 0.9f, "a steady sound sits in the upper middle of the range");
    }

    std::printf ("4. Block size and picture rate\n");
    {
        Source source = [] (double t, float& l, float& r) {
            l = r = (float) (0.08 * std::sin (pi2 * 110.0 * t) * (0.6 + 0.4 * std::sin (pi2 * 0.7 * t)) + 0.03 * std::sin (pi2 * 3000.0 * t));
        };
        particle::Listener a, b, c;
        a.prepare (48000.0);
        b.prepare (48000.0);
        c.prepare (48000.0);
        const auto small = run (a, source, 6.0, 48000.0, 32, 60.0);
        const auto large = run (b, source, 6.0, 48000.0, 32 * 25, 60.0);         // one picture per block
        const auto slowFrames = run (c, source, 6.0, 48000.0, 32, 30.0);
        float blocks = 0.0f, frames = 0.0f;
        for (int i = 0; i < particle::numBands; ++i)
        {
            blocks = std::max (blocks, std::abs (small.bands[(size_t) i] - large.bands[(size_t) i]));
            frames = std::max (frames, std::abs (small.bands[(size_t) i] - slowFrames.bands[(size_t) i]));
        }
        std::printf ("     blocks of 32 and 800 samples differ by %.4f, 60 and 30 pictures per second by %.4f\n", blocks, frames);
        check (blocks < 0.03f, "the block size of the host does not matter");
        check (frames < 0.08f, "the picture rate changes a moving sound by less than a tenth of the range");
    }

    std::printf ("5. Onsets\n");
    {
        particle::Listener listener;
        listener.prepare (48000.0);
        float peak = 0.0f;
        const auto steady = run (listener, sine (220.0, 0.05), 8.0, 48000.0, 256, 60.0, 0.0, &peak);
        std::printf ("     steady tone after 8 s: flux %.4f\n", steady.flux);
        check (steady.flux < 0.02f, "a steady tone has no onsets");
        // a second tone enters
        Source both = [] (double t, float& l, float& r) { l = r = (float) (0.05 * std::sin (pi2 * 220.0 * t) + 0.2 * std::sin (pi2 * 1300.0 * t)); };
        peak = 0.0f;
        run (listener, both, 0.15, 48000.0, 256, 60.0, 8.0, &peak);
        std::printf ("     a new tone enters: flux up to %.3f within 0.15 s\n", peak);
        check (peak > 0.2f, "a new tone is an onset");
        const auto later = run (listener, both, 1.5, 48000.0, 256, 60.0, 8.15);
        std::printf ("     1.5 s later: flux %.4f\n", later.flux);
        check (later.flux < 0.02f, "the onset is gone after a second and a half");
        // a strike of noise
        std::mt19937 rng (7);
        std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
        peak = 0.0f;
        run (listener, [&] (double, float& l, float& r) { l = r = 0.3f * noise (rng); }, 0.1, 48000.0, 256, 60.0, 0.0, &peak);
        std::printf ("     a strike of noise: flux up to %.3f\n", peak);
        check (peak > 0.6f, "a strike across the spectrum drives the onset far");
    }

    std::printf ("6. A standing drone still moves\n");
    {
        particle::Listener still, beating;
        still.prepare (48000.0);
        beating.prepare (48000.0);
        const auto a = run (still, sine (146.8, 0.08), 20.0);
        const auto b = run (beating, [] (double t, float& l, float& r) {
            // partials that swell and fade over seconds, like the partial bank of the drone
            double s = 0.0;
            for (int k = 1; k <= 8; ++k)
                s += std::sin (pi2 * 73.4 * k * t) * (0.5 + 0.5 * std::sin (pi2 * (0.05 + 0.031 * k) * t + k)) / k;
            l = r = (float) (0.08 * s);
        }, 20.0);
        std::printf ("     motion of a pure tone %.4f, of slowly swelling partials %.3f\n", a.motion, b.motion);
        check (a.motion < 0.02f, "a pure standing tone reports no motion");
        check (b.motion > 0.08f, "slowly swelling partials report motion");
    }

    std::printf ("7. Stereo\n");
    {
        particle::Listener mono, side, opposite;
        mono.prepare (48000.0);
        side.prepare (48000.0);
        opposite.prepare (48000.0);
        const auto a = run (mono, sine (300.0, 0.1), 3.0);
        const auto b = run (side, [] (double t, float& l, float& r) { l = 0.0f; r = (float) (0.1 * std::sin (pi2 * 300.0 * t)); }, 3.0);
        const auto c = run (opposite, [] (double t, float& l, float& r) { l = (float) (0.1 * std::sin (pi2 * 300.0 * t)); r = -l; }, 3.0);
        std::printf ("     width mono %.3f, right only %.3f, out of phase %.3f, level %.3f %.3f %.3f\n", a.width, b.width, c.width, a.level, b.level, c.level);
        check (a.width < 0.01f && std::abs (b.width - 0.5f) < 0.02f && c.width > 0.98f, "width goes from mono to out of phase");
        check (b.level > 0.3f && c.level > 0.3f, "a sound on one side or out of phase is still heard");
    }

    std::printf ("8. A host that stops, and values that are not numbers\n");
    {
        particle::Listener listener;
        listener.prepare (48000.0);
        run (listener, sine (220.0, 0.1), 3.0);
        particle::Drive d;
        for (int i = 0; i < 180; ++i) d = listener.analyse (1.0 / 60.0);          // three seconds without samples
        std::printf ("     three seconds without blocks: level %.5f\n", d.level);
        check (d.level == 0.0f && d.bass == 0.0f, "without new blocks the picture goes dark");

        // A quiet sound raises the lift to its limit. Silence after it must still be nothing in every band:
        // once the tilt of the upper bands and the lift together turned empty bands into a faint glow.
        for (int stops = 0; stops < 2; ++stops)
        {
            particle::Listener quiet;
            quiet.prepare (48000.0);
            run (quiet, sine (220.0, 0.0005), 60.0);
            const float lifted = quiet.now().level;
            particle::Drive after;
            if (stops == 0) after = run (quiet, [] (double, float& l, float& r) { l = r = 0.0f; }, 6.0);    // the host delivers zeros
            else for (int i = 0; i < 360; ++i) after = quiet.analyse (1.0 / 60.0);                           // the host delivers nothing
            float most = 0.0f;
            for (float v : after.bands) most = std::max (most, v);
            std::printf ("     quiet tone (level %.2f), then %s: largest band %.5f, level %.5f, high %.5f\n", lifted,
                         stops == 0 ? "six seconds of zeros" : "six seconds without blocks", most, after.level, after.high);
            check (lifted > 0.25f, "a tone at -66 dB is lifted into the picture (more than a quarter of the range)");
            check (most == 0.0f && after.level == 0.0f && after.bass == 0.0f && after.mid == 0.0f && after.high == 0.0f,
                   "silence after a quiet sound is exactly zero in all bands");
        }

        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        bool finite = true;
        std::vector<float> junk (512);
        for (int round = 0; round < 200; ++round)
        {
            for (size_t i = 0; i < junk.size(); ++i) junk[i] = (i + (size_t) round) % 7 == 0 ? nan : (i % 11 == 0 ? inf : 1.0e30f);
            listener.push (junk.data(), junk.data(), (int) junk.size());
            const auto& x = listener.analyse (round % 3 == 0 ? 0.0 : 1.0 / 60.0);
            for (float v : { x.level, x.bass, x.mid, x.high, x.flux, x.motion, x.centroid, x.width })
                finite = finite && std::isfinite (v) && v >= 0.0f && v <= 1.0f;
            for (float v : x.bands) finite = finite && std::isfinite (v) && v >= 0.0f && v <= 1.0f;
        }
        check (finite, "values that are not numbers and absurd levels stay inside 0 .. 1");

        // A time step that is no number must not stay in the memory of the listener.
        {
            particle::Listener odd;
            odd.prepare (48000.0);
            run (odd, sine (220.0, 0.1), 3.0);
            odd.analyse ((double) nan);
            odd.analyse ((double) inf);
            odd.analyse (-(double) inf);
            const auto after = run (odd, sine (220.0, 0.1), 3.0, 48000.0, 256, 60.0, 3.0);
            bool sound = after.level > 0.5f && after.level <= 1.0f;
            for (float v : { after.level, after.bass, after.mid, after.high, after.flux, after.motion, after.centroid, after.width })
                sound = sound && std::isfinite (v) && v >= 0.0f && v <= 1.0f;
            for (float v : after.bands) sound = sound && std::isfinite (v) && v >= 0.0f && v <= 1.0f;
            std::printf ("     after time steps of NaN and infinity: level %.3f\n", after.level);
            check (sound, "a time step that is no number leaves the listener working");
        }
        // The largest finite samples out of phase: the difference of the channels must not overflow.
        {
            particle::Listener wide;
            wide.prepare (48000.0);
            const float huge = std::numeric_limits<float>::max();
            std::vector<float> l (512, huge), r (512, -huge);
            bool sound = true;
            float width = 0.0f;
            for (int round = 0; round < 60; ++round)
            {
                for (size_t i = 0; i < l.size(); ++i) { l[i] = (i + (size_t) round) % 2 == 0 ? huge : -huge; r[i] = -l[i]; }
                wide.push (l.data(), r.data(), (int) l.size());
                const auto& x = wide.analyse (1.0 / 60.0);
                for (float v : { x.level, x.bass, x.mid, x.high, x.flux, x.motion, x.centroid, x.width })
                    sound = sound && std::isfinite (v) && v >= 0.0f && v <= 1.0f;
                width = x.width;
            }
            std::printf ("     largest finite samples out of phase: width %.3f\n", width);
            check (sound && width > 0.9f, "the largest finite samples out of phase give a valid, wide picture");
        }
    }

    std::printf ("9. A sound that swells and beats\n");
    {
        // Lowest and highest level while a source plays.
        auto track = [] (particle::Listener& listener, const Source& source, double seconds, double startAt, float& lowest, float& highest) {
            std::vector<float> l (256), r (256);
            double sinceFrame = 0.0;
            lowest = 1.0f;
            highest = 0.0f;
            for (long long done = 0; done < (long long) (seconds * 48000.0); done += 256)
            {
                for (int i = 0; i < 256; ++i) source (startAt + (double) (done + i) / 48000.0, l[(size_t) i], r[(size_t) i]);
                listener.push (l.data(), r.data(), 256);
                sinceFrame += 256.0 / 48000.0;
                while (sinceFrame >= 1.0 / 30.0)
                {
                    sinceFrame -= 1.0 / 30.0;
                    const float level = listener.analyse (1.0 / 30.0).level;
                    lowest = std::min (lowest, level);
                    highest = std::max (highest, level);
                }
            }
        };
        particle::Listener listener;
        listener.prepare (48000.0);
        const auto standing = run (listener, sine (220.0, 0.05), 40.0, 48000.0, 256, 30.0);
        float low = 0.0f, high = 0.0f;
        track (listener, sine (220.0, 0.05), 4.0, 40.0, low, high);
        std::printf ("     a standing tone: level %.3f, over four more seconds %.3f .. %.3f\n", standing.level, low, high);
        check (std::abs (standing.level - 0.667f) < 0.02f && high - low < 0.02f, "a standing tone sits at two thirds of the range and stays there");

        float swellLow = 0.0f, swellHigh = 0.0f, ebbLow = 0.0f, ebbHigh = 0.0f;
        track (listener, sine (220.0, 0.05 * 1.585), 0.6, 44.0, swellLow, swellHigh);         // 4 dB more
        track (listener, sine (220.0, 0.05), 12.0, 44.6, low, high);                          // settle again
        track (listener, sine (220.0, 0.05 * 0.5), 1.0, 56.6, ebbLow, ebbHigh);               // 6 dB less
        std::printf ("     4 dB more: level up to %.3f, 6 dB less: level down to %.3f\n", swellHigh, ebbLow);
        check (swellHigh > 0.93f, "a swell of 4 dB drives the level close to the top");
        check (ebbLow < 0.30f, "an ebb of 6 dB leaves less than a third");

        // Two tones 1.5 Hz apart beat: the level of the pair hardly changes over seconds, the picture breathes.
        particle::Listener pair;
        pair.prepare (48000.0);
        const Source beating = [] (double t, float& l, float& r) { l = r = (float) (0.04 * std::sin (pi2 * 220.0 * t) + 0.04 * std::sin (pi2 * 221.5 * t)); };
        run (pair, beating, 30.0, 48000.0, 256, 30.0);
        track (pair, beating, 4.0, 30.0, low, high);
        std::printf ("     two tones beating at 1.5 Hz: level %.3f .. %.3f\n", low, high);
        check (high - low > 0.4f, "a beating pair of tones moves the level over more than four tenths of the range");
    }

    std::printf ("10. The tail of a reverb (an estimate from the output, nothing is read from the reverb itself)\n");
    {
        // a low and a high tone (80 Hz and 5 kHz, well inside the lows and the highs) stand for eight seconds,
        // then both die away at their own speed (dB a second)
        auto dying = [] (double lowFall, double topFall) {
            return Source ([=] (double t, float& l, float& r) {
                const double after = std::max (0.0, t - 8.0);
                const double low = 0.05 * std::pow (10.0, -lowFall * after / 20.0), top = 0.03 * std::pow (10.0, -topFall * after / 20.0);
                l = r = (float) (low * std::sin (pi2 * 80.0 * t) + top * std::sin (pi2 * 5000.0 * t));
            });
        };
        auto follow = [] (particle::Listener& listener, const Source& source, double from, double seconds, float& peak) {
            std::vector<float> l (256), r (256);
            double since = 0.0;
            particle::Drive last = listener.now();
            for (long long done = 0; done < (long long) (seconds * 48000.0); done += 256)
            {
                for (int i = 0; i < 256; ++i) source (from + (double) (done + i) / 48000.0, l[(size_t) i], r[(size_t) i]);
                listener.push (l.data(), r.data(), 256);
                since += 256.0 / 48000.0;
                while (since >= 1.0 / 30.0) { since -= 1.0 / 30.0; last = listener.analyse (1.0 / 30.0); peak = std::max (peak, last.tail); }
            }
            return last;
        };
        auto tailOf = [&] (double lowFall, double topFall, float& standing, float& afterwards) {
            particle::Listener listener;
            listener.prepare (48000.0);
            const Source source = dying (lowFall, topFall);
            standing = 0.0f;
            follow (listener, source, 0.0, 8.0, standing);
            float peak = 0.0f, ignored = 0.0f;
            follow (listener, source, 8.0, 2.5, peak);
            afterwards = follow (listener, [] (double, float& l, float& r) { l = r = 0.0f; }, 10.5, 6.0, ignored).tail;
            return peak;
        };
        float standing = 0.0f, afterReverb = 0.0f, standingToo = 0.0f, afterFader = 0.0f, none = 0.0f, afterNone = 0.0f;
        const float reverb = tailOf (8.0, 20.0, standing, afterReverb);      // the highs go first, as in a room
        const float fader = tailOf (8.0, 8.0, standingToo, afterFader);      // everything falls alike, as with a fader
        const float held = tailOf (0.0, 0.0, none, afterNone);               // nothing falls
        std::printf ("     standing sound %.3f, dying like a room %.3f, pulled down evenly %.3f, held %.3f, six seconds of silence later %.3f\n",
                     standing, reverb, fader, held, afterReverb);
        check (standing < 0.05f && held < 0.05f, "a sound that stands has no tail");
        check (reverb > 0.4f, "a sound whose highs die first counts as a tail");
        check (fader < 0.5f * reverb, "a level that only drops gives less than half of that");
        check (afterReverb == 0.0f && afterFader == 0.0f, "in the silence after it the value is exactly zero again");
    }

    std::printf ("11. Cost\n");
    {
        particle::Listener listener;
        listener.prepare (48000.0);
        run (listener, sine (220.0, 0.1), 1.0);
        const auto start = std::chrono::steady_clock::now();
        float sink = 0.0f;
        for (int i = 0; i < 2000; ++i) sink += listener.analyse (1.0 / 60.0).level;
        const double micro = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / 2000.0;
        std::printf ("     one picture costs %.1f microseconds (%.3f)\n", micro, sink);
        check (micro < 2000.0, "one analysis stays far below a picture's time");
    }

    std::printf (failures == 0 ? "\nAll tests passed.\n" : "\n%d TESTS FAILED.\n", failures);
    return failures == 0 ? 0 : 1;
}
