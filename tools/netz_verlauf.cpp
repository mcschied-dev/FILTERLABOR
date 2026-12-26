// The long course of the veil for a piece of sound, without a picture and without a graphics card: what the
// picture would hear, and what the conductor of the veil (Source/VeilConductor.h) decides from it. For tuning
// its thresholds and for the record of when and why the net changes.
//   cmake --build build --target netz_verlauf
//   ffmpeg -i klang.wav -f f32le -ac 2 -ar 48000 klang.raw
//   ./build/netz_verlauf klang.raw [seconds, 0 = all] [pictures per second, 30] [seed, 1] [step of the table in seconds, 1]
// The sound is read as 48 kHz, stereo, 32 bit floating point. One line of the table per step, then the list of
// the larger changes with their cause. NETZ_CAPTURE=<seconds> marks a live capture that succeeded at that time.
#include "../Source/VeilConductor.h"

#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: %s sound.raw [seconds] [pictures per second] [seed] [step]\n", argv[0]);
        return 2;
    }
    std::FILE* in = std::fopen (argv[1], "rb");
    if (in == nullptr) { std::fprintf (stderr, "cannot read %s\n", argv[1]); return 1; }
    const double wanted = argc > 2 ? std::atof (argv[2]) : 0.0;
    const int fps = argc > 3 ? std::max (1, std::atoi (argv[3])) : 30;
    const auto seed = (uint32_t) (argc > 4 ? std::atoi (argv[4]) : 1);
    const double step = argc > 5 ? std::max (0.1, std::atof (argv[5])) : 1.0;
    const char* captureAt = std::getenv ("NETZ_CAPTURE");
    const double capture = captureAt != nullptr ? std::atof (captureAt) : -1.0;

    const int rate = 48000, perPicture = rate / fps;
    particle::Listener listener;
    listener.prepare (rate);
    veil::Ear ear;
    veil::Conductor conductor;
    conductor.reset (seed);

    std::vector<float> block ((size_t) perPicture * 2), left ((size_t) perPicture), right ((size_t) perPicture);
    static const char* const lead[4] { "arc", "folds", "spread", "tail" };
    std::printf ("   time level  bass   mid  high width  tail | stir  raw restl | figure        way apart swarm | lead   tens  slack spread | near  fit reach | open  out\n");
    double nextLine = 0.0;
    bool captured = false;
    unsigned openings = 0, strands = 0;
    float widest = 0.0f, furthest = 0.0f;
    std::vector<std::pair<double, std::string>> asides;
    for (long picture = 0;; ++picture)
    {
        const double seconds = (double) (picture + 1) / fps;
        if (wanted > 0.0 && seconds > wanted) break;
        if (std::fread (block.data(), sizeof (float) * 2, (size_t) perPicture, in) != (size_t) perPicture) break;
        for (int i = 0; i < perPicture; ++i) { left[(size_t) i] = block[(size_t) i * 2]; right[(size_t) i] = block[(size_t) i * 2 + 1]; }
        listener.push (left.data(), right.data(), perPicture);
        const float dt = 1.0f / (float) fps;
        const particle::Drive d = listener.analyse (dt);
        ear.hear (d, dt);

        veil::Input heard;
        heard.dt = dt;
        heard.seconds = seconds;
        heard.raw = d;
        heard.eased = ear.moving;
        heard.onset = ear.onset;
        heard.happening = ear.happening;
        if (capture >= 0.0 && ! captured && seconds >= capture) { heard.captured = true; captured = true; }
        const veil::Score& s = conductor.advance (heard);
        if (conductor.openingsEver() != openings)
        {
            openings = conductor.openingsEver();
            if (asides.size() < 64) asides.push_back ({ seconds, std::string ("two folds of the ") + veil::figureName (s.from) + " begin to part" });
        }
        if (conductor.strandsEver() != strands)
        {
            strands = conductor.strandsEver();
            if (asides.size() < 64) asides.push_back ({ seconds, std::string ("threads of the ") + veil::figureName (s.from) + (conductor.strandSide() < 0.0f ? " span out on the left" : " span out on the right") });
        }
        widest = std::max (widest, std::max (s.openings[0].open, s.openings[1].open));
        for (const auto& t : s.strands) furthest = std::max (furthest, t.out * std::sqrt (t.reach.x * t.reach.x + t.reach.y * t.reach.y + t.reach.z * t.reach.z));

        if (seconds >= nextLine)
        {
            nextLine += step;
            char figure[32];
            if (s.from != s.to) std::snprintf (figure, sizeof (figure), "%s>%s", veil::figureName (s.from), veil::figureName (s.to));
            else std::snprintf (figure, sizeof (figure), "%s", veil::figureName (s.from));
            std::printf ("%7.1f %5.2f %5.2f %5.2f %5.2f %5.2f %5.2f | %4.2f %4.2f  %4.2f | %-12s %4.2f %5.2f %5.2f | %-6s %4.2f  %4.2f  %4.2f  | %4.2f %4.2f %5.2f | %4.2f %4.2f%s\n",
                         seconds, d.level, d.bass, d.mid, d.high, d.width, d.tail, conductor.stir(), conductor.rawStir(), conductor.restlessness(),
                         figure, s.mix, s.apart, s.swarm, lead[conductor.leading()], s.tension, s.slack, s.spread, s.nearness, std::min ({ s.fit.x, s.fit.y, s.fit.z }), s.reach,
                         std::max (s.openings[0].open, s.openings[1].open), std::max ({ s.strands[0].out, s.strands[1].out, s.strands[2].out }),
                         s.crystalAge >= 0.0f ? "  crystal" : "");
        }
    }
    std::fclose (in);

    std::printf ("\nlarger changes: %u, close-ups: %u, lights along threads: %u, crystals: %u\n",
                 conductor.changesEver(), conductor.closeUpsEver(), conductor.pulsesEver(), conductor.crystalsEver());
    for (int i = 0; i < conductor.changeCount(); ++i)
    {
        const veil::Change& c = conductor.change (i);
        std::printf ("  %7.1f s  %-6s to %-6s  %-18s size %4.2f (plain %4.2f)%s\n", c.at, veil::figureName (c.from), veil::figureName (c.to),
                     veil::name (c.cause), c.size, c.plain, c.swarm ? "  (the whole net lets go)" : "");
    }
    std::printf ("openings between folds: %u (widest %.2f), times threads spanned out: %u (furthest %.2f)\n", conductor.openingsEver(), widest, conductor.strandsEver(), furthest);
    for (const auto& a : asides) std::printf ("  %7.1f s  %s\n", a.first, a.second.c_str());
    for (int i = 0; i < conductor.closeUpCount(); ++i)
    {
        const veil::CloseUp& v = conductor.closeUp (i);
        std::printf ("  %7.1f s  the camera came near to %4.2f, was at least half way there for %4.1f s, went back because: %s\n",
                     v.began, v.nearest, v.nearFor, v.ended > 0.0 || v.why != veil::Back::none ? veil::name (v.why) : "still there");
    }
    return 0;
}
