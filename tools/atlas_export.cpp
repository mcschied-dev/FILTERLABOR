// c++ -std=c++20 -O3 tools/atlas_export.cpp -o build/atlas-export
// build/atlas-export build/Atlas-WAV
#include "../Source/LayerGenerator.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>

int main (int argc, char** argv)
{
    namespace fs = std::filesystem;
    if (argc != 2 || ! fs::create_directories (argv[1])) return 1;
    constexpr int rate = 48000;
    for (int i = 0; i < drone::atlas::count; ++i)
    {
        const auto& tape = drone::atlas::library()[(size_t) i];
        char filename[100];
        std::snprintf (filename, sizeof filename, "%02d %s.wav", i + 1, drone::atlas::sounds[i].name);
        std::ofstream out (fs::path (argv[1]) / filename, std::ios::binary);
        const int frames = tape.seconds * rate;
        std::vector<char> pcm;
        pcm.reserve (44 + 6 * frames);
        auto word = [&] (unsigned value, int bytes = 4)
        {
            for (int j = 0; j < bytes; ++j) pcm.push_back ((char) ((value >> (8 * j)) & 255));
        };
        auto tag = [&] (const char* s) { pcm.insert (pcm.end(), s, s + 4); };
        tag ("RIFF"); word (36 + 6 * frames); tag ("WAVE");
        tag ("fmt "); word (16); word (1, 2); word (2, 2); word (rate); word (6 * rate); word (6, 2); word (24, 2);
        tag ("data"); word (frames * 6);
        double energy = 0, side = 0;
        float peak = 0;
        for (int j = 0; j < frames; ++j)
        {
            const auto v = tape.read ((double) j / rate);
            for (float channel : { v.l, v.r })
            {
                if (! std::isfinite (channel) || std::abs (channel) >= 1) return 2;
                word ((unsigned) std::lround (channel * 8388607), 3);
                energy += channel * channel;
                peak = std::max (peak, std::abs (channel));
            }
            side += (v.l - v.r) * (v.l - v.r);
        }
        if (energy < .001 * frames || side < .001 * energy) return 3;
        out.write (pcm.data(), (std::streamsize) pcm.size());
        out.close();
        if (! out) return 4;
        std::cout << filename << "  " << tape.seconds << "s  peak " << peak << "  side " << side / energy << "\n";
    }
}
