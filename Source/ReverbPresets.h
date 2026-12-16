#pragma once
#include "Reverb.h"

/**
    Presets fuer den Hall. Reines C++ ohne JUCE (siehe tests/reverb_test.cpp und tests/preset_test.cpp).
    Ein Hall-Preset stellt alles ausser Mix und Halten. Die Werte sind gerechnet und gemessen, nicht nach Gehoer abgestimmt.
*/
struct ReverbPreset
{
    const char* name;                           // UTF-8
    int   mode;                                 // Reverb::Mode
    float decay, size, preDelayMs, diffusion, dampHz, lowCutHz, mod, width, shimmer;
    int   pitch;                                // Reverb::Pitch

    /** Ruft fn (Parameter-ID, Wert) fuer jeden Parameter auf, den das Preset stellt. */
    template <typename Function>
    void forEach (Function&& fn) const
    {
        fn ("revMode", (float) mode);       fn ("revDecay", decay);         fn ("revSize", size);
        fn ("revPreDelay", preDelayMs);     fn ("revDiffusion", diffusion); fn ("revDamp", dampHz);
        fn ("revLowCut", lowCutHz);         fn ("revMod", mod);             fn ("revWidth", width);
        fn ("revShimmer", shimmer);         fn ("revPitch", (float) pitch);
    }

    ReverbParams params (float mix) const noexcept
    {
        ReverbParams p;
        p.mix = mix;            p.mode = mode;          p.decay = decay;        p.size = size;
        p.preDelayMs = preDelayMs;  p.diffusion = diffusion;    p.dampHz = dampHz;  p.lowCutHz = lowCutHz;
        p.mod = mod;            p.width = width;        p.shimmer = shimmer;    p.pitch = pitch;
        return p;
    }
};

namespace reverbPresets
{
    enum { Raum = Reverb::room, Halle = Reverb::hall, Platte = Reverb::plate, Weite = Reverb::wide };
    enum { Okt = Reverb::octaveUp, Quint = Reverb::fifthUp, Duodez = Reverb::twelfthUp, Tief = Reverb::octaveDown };

    /** Die Standardwerte der Regler (Eintrag "Grundeinstellung"). */
    inline constexpr ReverbPreset standard { "Grundeinstellung", Halle, 6.0f, 1.0f, 20.0f, 0.8f, 6000.0f, 80.0f, 0.3f, 1.0f, 0.0f, Okt };

    inline constexpr int count = 17;

    //   Name                 Art     Zeit   Groesse Vorverz. Diff.  Hoehen    Tiefen  Mod.   Breite Shimmer Intervall
    inline constexpr ReverbPreset all[count] = {
        { "Kleiner Raum",     Raum,    0.8f, 0.8f,    5.0f,  0.7f,   9000.0f, 120.0f, 0.2f,  0.9f,  0.0f,  Okt },
        { "Holzraum",         Raum,    1.6f, 1.2f,   12.0f,  0.8f,   5000.0f, 100.0f, 0.25f, 1.0f,  0.0f,  Okt },
        { "Helle Platte",     Platte,  2.2f, 1.0f,    0.0f,  1.0f,  12000.0f, 150.0f, 0.3f,  1.0f,  0.0f,  Okt },
        { "Dunkle Platte",    Platte,  3.5f, 1.3f,   10.0f,  1.0f,   3500.0f, 120.0f, 0.35f, 1.0f,  0.0f,  Okt },
        { "Konzerthalle",     Halle,   2.8f, 1.0f,   25.0f,  0.8f,   7000.0f,  90.0f, 0.3f,  1.0f,  0.0f,  Okt },
        { "Große Halle",      Halle,   5.5f, 1.6f,   35.0f,  0.85f,  5500.0f,  80.0f, 0.4f,  1.0f,  0.0f,  Okt },
        { "Kathedrale",       Weite,   9.0f, 1.3f,   45.0f,  0.9f,   4500.0f,  70.0f, 0.4f,  1.0f,  0.0f,  Okt },
        { "Weite",            Weite,  16.0f, 1.8f,   60.0f,  0.95f,  3500.0f,  90.0f, 0.5f,  1.0f,  0.0f,  Okt },
        { "Nebel",            Weite,  28.0f, 2.2f,   80.0f,  1.0f,   2200.0f, 110.0f, 0.6f,  1.0f,  0.0f,  Okt },
        { "Endlos",           Weite,  60.0f, 2.5f,  100.0f,  1.0f,   3000.0f, 120.0f, 0.5f,  1.0f,  0.0f,  Okt },
        { "Shimmer Oktave",   Halle,  10.0f, 1.6f,   40.0f,  0.9f,   6000.0f, 150.0f, 0.5f,  1.0f,  0.5f,  Okt },
        { "Shimmer Quinte",   Halle,  12.0f, 1.6f,   40.0f,  0.9f,   5500.0f, 150.0f, 0.5f,  1.0f,  0.45f, Quint },
        { "Eishöhle",         Weite,  18.0f, 2.0f,   60.0f,  1.0f,   9000.0f, 250.0f, 0.6f,  1.0f,  0.7f,  Okt },
        { "Abgrund",          Weite,  20.0f, 2.2f,   70.0f,  1.0f,   2500.0f,  40.0f, 0.5f,  1.0f,  0.5f,  Tief },
        // hell und diffus, wenig Tiefen: fuer die leichten Drone-Presets (neue Presets immer hinten anhaengen)
        { "Lichte Halle",     Halle,   7.0f, 1.5f,   25.0f,  0.9f,   9000.0f, 150.0f, 0.25f, 1.0f,  0.0f,  Okt },
        // fuer sanfte Presets (Entwurf von Codex, 14.12.2026): fast ohne Modulation fuer stehende Sinuslinien, und eine kurze dichte Platte
        { "Stilles Gewölbe",  Halle,   8.5f, 1.7f,   32.0f,  0.90f,  5400.0f, 175.0f, 0.07f, 1.0f,  0.0f,  Okt },
        { "Feine Platte",     Platte,  2.6f, 1.45f,   8.0f,  0.72f,  3200.0f, 160.0f, 0.12f, 0.9f,  0.0f,  Okt },
    };

    /** choice: 0 = Grundeinstellung, 1..count = Preset. */
    inline constexpr const ReverbPreset& get (int choice) noexcept
    {
        return choice >= 1 && choice <= count ? all[choice - 1] : standard;
    }
}
