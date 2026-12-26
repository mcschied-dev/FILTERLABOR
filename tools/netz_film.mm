// Renders the veil of the particle picture for a piece of sound, picture by picture, outside the plugin and
// without a window: the film for looking at its long course, and the measurement of what the graphics card
// needs for it. What is heard is what the Ambient view would hear from the output (no events of recordings, no
// warmth of the filter, no pointer).
//   cmake --build build --target netz_film
//   ffmpeg -i klang.wav -f f32le -ac 2 -ar 48000 klang.raw
//   ./build/netz_film klang.raw 1024 576 30 90 1 | ffmpeg -f rawvideo -pix_fmt bgra -s 1024x576 -r 30 -i - -i klang.wav -shortest film.mp4
// Arguments: sound (48 kHz, stereo, 32 bit floating point), width, height, pictures per second, seconds
// (0 = all of the sound), seed. The pictures go to the standard output as raw BGRA, the report to the standard error.
// Before the call:
//   NETZ_LOG=<file>          writes the report there too: every larger change of the net with its time and cause
//   NETZ_EVENTS=1            adds what else happened to the report: the camera, lights along threads, the leading gesture
//   NETZ_CAPTURE=<seconds>   a live capture that succeeded at that time (the net stands still as a crystal once)
//   NETZ_PAD=<from>:<to>     a slow pull on the first pad of the filter between these two times, across the sheet
//   NETZ_FIGURE=<0 .. 5>     holds a figure (as FL_PARTICLE_FIGURE does in the tests)
//   NETZ_LIVE=1              no film: runs in real time as the view does (a picture is asked for on every tick and
//                            left out while the last one is on its way) and counts what was shown and left out
// With -DNETZ_OLD the same file builds against a state of the sources before the conductor of the veil
// existed, for the measurement of before and after.
#include "../Source/ParticleField.h"

#import <Foundation/Foundation.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

static double at (std::vector<double> values, double share)
{
    if (values.empty()) return 0.0;
    std::sort (values.begin(), values.end());
    return values[std::min (values.size() - 1, (size_t) (share * (double) (values.size() - 1) + 0.5))];
}

int main (int argc, char** argv)
{
    @autoreleasepool
    {
        if (argc < 2)
        {
            std::fprintf (stderr, "usage: %s sound.raw [width height pictures-per-second seconds seed] > pictures.bgra\n", argv[0]);
            return 2;
        }
        const auto number = [&] (int i, double fallback) { return argc > i ? std::atof (argv[i]) : fallback; };
        const int width = (int) number (2, 1024), height = (int) number (3, 576), fps = std::max (1, (int) number (4, 30));
        const double wanted = number (5, 0.0);
        const auto seed = (uint32_t) number (6, 1);
        const bool live = std::getenv ("NETZ_LIVE") != nullptr;
        std::FILE* in = std::fopen (argv[1], "rb");
        if (in == nullptr) { std::fprintf (stderr, "cannot read %s\n", argv[1]); return 1; }

        const int rate = 48000, perPicture = rate / fps;
        particle::Listener listener;
        listener.prepare (rate);
        particle::Field field (320000, seed, true);
        if (field.unavailable()) { std::fprintf (stderr, "no graphics card that speaks Metal\n"); return 77; }
        if (! field.ready()) { std::fprintf (stderr, "no picture: %s\n", field.failure().c_str()); return 1; }

        particle::Frame f;
        f.form = particle::Form::stream;
        f.width = width;
        f.height = height;
        f.dt = 1.0f / (float) fps;
        if (const char* v = std::getenv ("NETZ_FIGURE")) f.figure = (float) std::atof (v);
#ifndef NETZ_OLD
        const double capture = std::getenv ("NETZ_CAPTURE") != nullptr ? std::atof (std::getenv ("NETZ_CAPTURE")) : -1.0;
        double padFrom = -1.0, padTo = -1.0;
        if (const char* v = std::getenv ("NETZ_PAD")) std::sscanf (v, "%lf:%lf", &padFrom, &padTo);
        bool captured = false;
        // what happens besides the larger changes, with its time: the camera comes near and goes back, a light
        // runs along threads, the net stands still as a crystal, another gesture leads
        std::string events;
        bool near = false;
        unsigned lights = 0, crystals = 0, openings = 0, strands = 0;
        int leading = -1;
        float nearest = 0.0f;
        const auto note = [&events] (double at, const char* what) {
            char text[160];
            std::snprintf (text, sizeof (text), "  %7.1f s  %s\n", at, what);
            events += text;
        };
#endif

        std::vector<float> block ((size_t) perPicture * 2), left ((size_t) perPicture), right ((size_t) perPicture);
        std::vector<uint8_t> pixels;
        std::vector<double> gpu, whole;
        long pictures = 0, leftOut = 0, shown = 0;
        double lastTaken = 0.0;
        const auto start = std::chrono::steady_clock::now();
        for (long i = 0;; ++i)
        {
            const double seconds = (double) (i + 1) / fps;
            if (wanted > 0.0 && seconds > wanted) break;
            if (std::fread (block.data(), sizeof (float) * 2, (size_t) perPicture, in) != (size_t) perPicture) break;
            for (int k = 0; k < perPicture; ++k) { left[(size_t) k] = block[(size_t) k * 2]; right[(size_t) k] = block[(size_t) k * 2 + 1]; }
            listener.push (left.data(), right.data(), perPicture);
            f.drive = listener.analyse ((double) (1.0f / (float) fps));       // one block of sound a turn, whatever became of the pictures
            f.seconds = seconds;
#ifndef NETZ_OLD
            // as the view does it: the capture is told until the conductor has answered it
            f.captured = capture >= 0.0 && ! captured && seconds >= capture;
            const unsigned heardBefore = field.conductor().capturesHeard();
            f.elapsed = 1.0f / (float) fps;              // (offline every picture is taken)
            f.padKnown = padFrom >= 0.0;
            if (f.padKnown)
            {
                const float way = (float) std::clamp ((seconds - padFrom) / std::max (0.1, padTo - padFrom), 0.0, 1.0);
                f.padX = 0.15f + 0.70f * way;
                f.padY = 0.30f + 0.40f * way;
            }
#endif
            int w = 0, h = 0;
            if (live)
            {
                // as the view does it: ask for a picture on every tick, take what is finished
                std::this_thread::sleep_until (start + std::chrono::duration<double> (seconds));
                if (field.take (pixels, w, h)) { ++shown; gpu.push_back (field.lastGpuMs()); }
                // the time since the last picture that was really taken, as in the view
                f.dt = (float) std::min (0.1, seconds - lastTaken);
#ifndef NETZ_OLD
                f.elapsed = (float) std::min (1.0, seconds - lastTaken);
#endif
                if (field.submit (f)) lastTaken = seconds; else ++leftOut;
                if (field.failed()) { std::fprintf (stderr, "rendering failed: %s\n", field.failure().c_str()); return 1; }
            }
            else
            {
                const auto before = std::chrono::steady_clock::now();
                if (! field.renderNow (f, 0) || ! field.take (pixels, w, h)) { std::fprintf (stderr, "rendering failed: %s\n", field.failure().c_str()); return 1; }
                whole.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - before).count());
                gpu.push_back (field.lastGpuMs());
                if (std::fwrite (pixels.data(), 1, pixels.size(), stdout) != pixels.size()) { std::fprintf (stderr, "cannot write the pictures\n"); return 1; }
            }
            ++pictures;
#ifndef NETZ_OLD
            if (f.captured && field.conductor().capturesHeard() != heardBefore) captured = true;
            {
                const auto& c = field.conductor();
                const float nearness = c.now().nearness;
                if (! near && nearness > 0.03f) { near = true; nearest = 0.0f; note (seconds, "the camera begins to come near"); }
                nearest = std::max (nearest, nearness);
                if (near && nearness < 0.01f)
                {
                    near = false;
                    char text[96];
                    std::snprintf (text, sizeof (text), "the camera is back in the wide shot (it came as near as %.2f)", nearest);
                    note (seconds, text);
                }
                if (c.openingsEver() != openings) { openings = c.openingsEver(); note (seconds, "two folds begin to part"); }
                if (c.strandsEver() != strands)
                {
                    strands = c.strandsEver();
                    note (seconds, c.strandSide() < 0.0f ? "threads span out on the left" : "threads span out on the right");
                }
                if (c.pulsesEver() != lights) { lights = c.pulsesEver(); note (seconds, "a light runs along a few threads"); }
                if (c.crystalsEver() != crystals) { crystals = c.crystalsEver(); note (seconds, "the net stands still as a crystal"); }
                if (c.leading() != leading && seconds > 12.0)
                {
                    static const char* const names[] { "a lasting bass leads: the sheet hangs in one arc", "the mids lead: folds wander",
                                                       "the stereo width leads: the sides gain depth", "the sound dies away: the net goes slack" };
                    if (leading >= 0) note (seconds, names[std::clamp (c.leading(), 0, 3)]);
                }
                leading = c.leading();
            }
#endif
        }
        std::fclose (in);
        const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();

        std::string report;
        char line[512];
        std::snprintf (line, sizeof (line), "%ld pictures of %d x %d at %d a second, seed %u, 320000 grains\n", pictures, width, height, fps, seed);
        report += line;
        std::snprintf (line, sizeof (line), "graphics card per picture: median %.2f ms, 95th percentile %.2f ms, longest %.2f ms\n", at (gpu, 0.5), at (gpu, 0.95), at (gpu, 1.0));
        report += line;
        if (live)
            std::snprintf (line, sizeof (line), "in real time: %ld ticks in %.1f s, %ld pictures shown (%.2f a second), %ld ticks left out because the last picture was on its way\n",
                           pictures, took, shown, (double) shown / std::max (took, 1.0e-3), leftOut);
        else
            std::snprintf (line, sizeof (line), "one picture with waiting and reading back: median %.2f ms, 95th percentile %.2f ms (%.0f a second would be possible)\n",
                           at (whole, 0.5), at (whole, 0.95), 1000.0 / std::max (at (whole, 0.5), 1.0e-3));
        report += line;
#ifndef NETZ_OLD
        const auto& conductor = field.conductor();
        std::snprintf (line, sizeof (line), "larger changes: %u, close-ups: %u, lights along threads: %u, crystals: %u, openings: %u, threads spanning out: %u times\n",
                       conductor.changesEver(), conductor.closeUpsEver(), conductor.pulsesEver(), conductor.crystalsEver(), conductor.openingsEver(), conductor.strandsEver());
        report += line;
        for (int i = 0; i < conductor.changeCount(); ++i)
        {
            const veil::Change& c = conductor.change (i);
            std::snprintf (line, sizeof (line), "  %7.1f s  %-6s to %-6s  %-18s size %4.2f%s\n", c.at, veil::figureName (c.from), veil::figureName (c.to),
                           veil::name (c.cause), c.size, c.swarm ? "  (the whole net lets go)" : "");
            report += line;
        }
        for (int i = 0; i < conductor.closeUpCount(); ++i)
        {
            const veil::CloseUp& v = conductor.closeUp (i);
            std::snprintf (line, sizeof (line), "  %7.1f s  the camera came near to %4.2f, was at least half way there for %4.1f s, went back because: %s\n",
                           v.began, v.nearest, v.nearFor, v.ended > 0.0 || v.why != veil::Back::none ? veil::name (v.why) : "still there");
            report += line;
        }
        if (std::getenv ("NETZ_EVENTS") != nullptr) report += "what else happened:\n" + events;
#endif
        std::fputs (report.c_str(), stderr);
        if (const char* path = std::getenv ("NETZ_LOG"))
            if (std::FILE* log = std::fopen (path, "w")) { std::fputs (report.c_str(), log); std::fclose (log); }
        return 0;
    }
}
