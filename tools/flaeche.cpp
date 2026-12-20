// Renders the sound surface ("Klangflaeche") of a real recording as a WAV file, without the plugin: the loop that
// pad::render (Source/SpectralPad.h) builds, played twice in a row so the seam can be heard. Reads raw audio from
// standard input (float 32 bit, stereo, 48 kHz), for example from ffmpeg:
//
//   cmake --build build --target flaeche
//   ffmpeg -v error -i aufnahme.ogg -f f32le -ac 2 -ar 48000 - | ./build/flaeche aus.wav 0.7 8 25 38 45 50 54 57
//
// Arguments: output file, tonal (0 .. 1), stretch (1 .. 64), width in cents, then the chord tones as MIDI notes
// (38 45 50 54 57 is D2 A2 D3 F#3 A3). The source is high passed at 60 Hz as in the plugin.
#include "../Source/SpectralPad.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

int main (int argc, char** argv)
{
    if (argc < 6)
    {
        std::fprintf (stderr, "usage: flaeche out.wav tonal stretch cents note [note ...]\n");
        return 2;
    }
    const double rate = 48000.0;
    pad::Settings settings;
    settings.sampleRate = rate;
    settings.seconds = 40.0;
    settings.tonal = (float) std::atof (argv[2]);
    settings.stretch = std::atof (argv[3]);
    settings.widthCents = (float) std::atof (argv[4]);
    for (int i = 5; i < argc; ++i)
        settings.noteHz.push_back (440.0 * std::pow (2.0, (std::atof (argv[i]) - 69.0) / 12.0));

    std::vector<float> left, right, raw (8192);
    for (size_t got; (got = std::fread (raw.data(), sizeof (float), raw.size(), stdin)) > 1;)
        for (size_t i = 0; i + 1 < got; i += 2)
        {
            left.push_back (raw[i]);
            right.push_back (raw[i + 1]);
        }

    // High pass at 60 Hz, two second order sections in a row (Butterworth of order 4)
    for (auto* channel : { &left, &right })
        for (const double q : { 0.54119610, 1.30656296 })
        {
            const double w = 2.0 * 3.141592653589793 * 60.0 / rate, alpha = std::sin (w) / (2.0 * q), c = std::cos (w);
            const double a0 = 1.0 + alpha, b0 = (1.0 + c) / 2.0 / a0, b1 = -(1.0 + c) / a0, b2 = b0;
            const double a1 = -2.0 * c / a0, a2 = (1.0 - alpha) / a0;
            double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
            for (auto& s : *channel)
            {
                const double x = s, y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
                x2 = x1; x1 = x; y2 = y1; y1 = y;
                s = (float) y;
            }
        }

    const auto loop = pad::render (left, right, rate, settings);
    if (loop == nullptr)
    {
        std::fprintf (stderr, "no loop (empty or silent source)\n");
        return 1;
    }

    std::vector<float> out;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < loop->length(); ++i)
        {
            out.push_back (loop->left[(size_t) i]);
            out.push_back (loop->right[(size_t) i]);
        }

    std::FILE* f = std::fopen (argv[1], "wb");
    if (f == nullptr) return 1;
    const uint32_t bytes = (uint32_t) (out.size() * 4), fs = (uint32_t) rate;
    auto u32 = [f] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [f] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (3); u16 (2); u32 (fs); u32 (fs * 8); u16 (8); u16 (32);
    std::fwrite ("data", 1, 4, f); u32 (bytes);
    std::fwrite (out.data(), 4, out.size(), f);
    std::fclose (f);
    std::printf ("%s: source %.1f s, loop %.1f s, written twice\n", argv[1], (double) left.size() / rate,
                 (double) loop->length() / rate);
    return 0;
}
