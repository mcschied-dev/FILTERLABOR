// Renders a drone preset (drone, Fat stage, air and the equalizer of the preset, 192 kHz, without reverb) as a WAV
// with 32-bit float, for surveying.
// Usage: render_drone <preset starting at 1> <seconds> <preroll seconds> <output.wav> [name=value ...]. Options
// include fett, farbe, welle (0 Saw to 3 Sine), quelle, drive, res, cutoff, abgriff (0..3), rauschen, schwebung,
// drift, breite, bewegung,
// l1..l5 (levels), s1..s5 (generators), oktave, stimmung, lage, glaette, luft, pegel (dB), eq (0 = off). Example:
// render_drone 3 20 10 aus.wav fett=0 welle=3
#include "DronePresets.h"
#include "Fattener.h"
#include "AirLayer.h"
#include <cstdint>
#include <cstdio>
#include <string>
#include <cstdlib>
#include <cstring>
#include <vector>

int main (int argc, char** argv)
{
    if (argc < 5) return 2;
    const int index = std::atoi (argv[1]) - 1;
    const double seconds = std::atof (argv[2]), lead = std::atof (argv[3]);
    if (index < 0 || index >= dronePresets::count) return 2;

    const double fs = 192000.0;
    auto p = dronePresets::all[index];
    for (int a = 5; a < argc; ++a)
    {
        const char* eq = std::strchr (argv[a], '=');
        if (eq == nullptr) return 2;
        const std::string key (argv[a], (size_t) (eq - argv[a]));
        const float v = (float) std::atof (eq + 1);
        if      (key == "fett")       p.fat = v;
        else if (key == "farbe")      p.fatColor = v;
        else if (key == "welle")      p.wave = (int) v;
        else if (key == "quelle")     { for (int i = 1; i < 5; ++i) p.src[i] = (int) v; }
        else if (key == "drive")      p.driveDb = v;
        else if (key == "res")        p.resonance = v;
        else if (key == "cutoff")     p.cutoff = v;
        else if (key == "abgriff")    p.slope = (int) v;
        else if (key == "rauschen")   p.noise = v;
        else if (key == "schwebung")  p.beat = v;
        else if (key == "drift")      p.drift = v;
        else if (key == "breite")     p.width = v;
        else if (key == "bewegung")   p.move = v;
        else if (key == "oktave")     p.octave = (int) v;
        else if (key == "stimmung")   p.mood = (int) v;
        else if (key == "lage")       p.lift = (int) v;
        else if (key == "glaette")    p.smooth = v;
        else if (key == "luft")       p.air = v;
        else if (key == "pegel")      p.levelDb = v;
        else if (key == "eq")         p.eq = (int) v;
        else if (key == "entflechten") p.thin = v;
        else if (key == "saettigung") p.saturation = v;
        else if (key == "verstimmung") p.detune = v;
        else if (key == "schwinden")  p.fade = v;             // negative: follows the beat
        else if (key == "glanz")      p.airLines = v;         // negative: follows the air
        else if (key == "fuge")       p.fugue = (int) v;
        else if (key == "grundton")   p.root = (int) v;
        else if (key == "hall")       p.reverb = (int) v;     // here without effect (no reverberation in the renderer), for completeness
        else if (key == "bass")       p.bassComp = v;
        else if (key.size() == 2 && key[0] == 'l' && key[1] >= '1' && key[1] <= '5') p.layer[key[1] - '1'] = v;
        else if (key.size() == 2 && key[0] == 's' && key[1] >= '1' && key[1] <= '5') p.src[key[1] - '1'] = (int) v;
        else { std::fprintf (stderr, "unbekannt: %s\n", argv[a]); return 2; }
    }
    DroneEngine drone; drone.prepare (fs);
    Fattener fattener; fattener.setParams (p.fat, p.fatColor); fattener.prepare (fs);
    AirLayer air; air.prepare (fs);
    Equalizer equalizer; equalizer.prepare (fs);
    const EqParams eqParams = p.eqParams();
    const DroneParams params = p.params();

    std::vector<float> out;
    std::vector<float> l (512), r (512);
    for (long pos = 0; pos < (long) ((seconds + lead) * fs); pos += 512)
    {
        std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
        drone.process (l.data(), r.data(), 512, params);
        fattener.process (l.data(), r.data(), 512);
        // Air runs after downsampling in the plugin and at the render rate here.
        AirParams airParams;
        airParams.amount = params.air; airParams.drive = drone.airDrive(); airParams.baseHz = drone.airBaseHz(); airParams.width = params.width;
        airParams.lines = params.airLines;
        air.process (l.data(), r.data(), 512, airParams);
        equalizer.process (l.data(), r.data(), 512, eqParams);      // The plugin places this after reverb. The renderer omits reverb.
        if (pos >= (long) (lead * fs))
            for (int s = 0; s < 512; ++s) { out.push_back (l[(size_t) s]); out.push_back (r[(size_t) s]); }
    }

    std::FILE* f = std::fopen (argv[4], "wb");
    if (f == nullptr) return 1;
    const uint32_t bytes = (uint32_t) (out.size() * 4), rate = (uint32_t) fs;
    auto u32 = [f] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [f] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (3); u16 (2); u32 (rate); u32 (rate * 8); u16 (8); u16 (32);
    std::fwrite ("data", 1, 4, f); u32 (bytes);
    std::fwrite (out.data(), 4, out.size(), f);
    std::fclose (f);
    std::printf ("%s: %.1f s\n", p.name, seconds);
    return 0;
}
