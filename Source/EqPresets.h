#pragma once
#include "Equalizer.h"

/**
    Presets for the equalizer. Pure C++ without JUCE (see tests/eq_test.cpp and tests/preset_test.cpp). An EQ
    preset sets type, frequency, gain and Q of the four bands, not the switch "EQ". The curves are calculated
    and aligned with the measured spectra of the drone presets, not tuned by ear. They shift the sound
    balance. They do not help against roughness (measured: usually under 1 point change).
*/
struct EqPreset
{
    const char* name;                           // UTF-8
    EqBand bands[Equalizer::numBands];

    /** Calls fn (parameter ID, value) for each parameter that the preset sets. */
    template <typename Function>
    void forEach (Function&& fn) const
    {
        static constexpr const char* ids[Equalizer::numBands][4] = {
            { "eq1Type", "eq1Freq", "eq1Gain", "eq1Q" }, { "eq2Type", "eq2Freq", "eq2Gain", "eq2Q" },
            { "eq3Type", "eq3Freq", "eq3Gain", "eq3Q" }, { "eq4Type", "eq4Freq", "eq4Gain", "eq4Q" } };

        for (int b = 0; b < Equalizer::numBands; ++b)
        {
            fn (ids[b][0], (float) bands[b].type);      fn (ids[b][1], bands[b].freq);
            fn (ids[b][2], bands[b].gainDb);            fn (ids[b][3], bands[b].q);
        }
    }

    EqParams params (bool on) const noexcept
    {
        EqParams p;
        p.on = on;
        for (int b = 0; b < Equalizer::numBands; ++b)
            p.bands[(size_t) b] = bands[b];
        return p;
    }
};

namespace eqPresets
{
    enum { Aus = Equalizer::off, LowCut = Equalizer::lowCut, LowShelf = Equalizer::lowShelf, Bell = Equalizer::bell,
           Notch = Equalizer::notch, BandPass = Equalizer::bandPass, HighShelf = Equalizer::highShelf, HighCut = Equalizer::highCut };

    /** The default values of the controls (entry "basic setting"): four bands at 0 dB, i.e. without effect. */
    inline constexpr EqPreset standard { "Grundeinstellung",
        { { LowShelf, 120.0f, 0.0f, 0.71f }, { Bell, 500.0f, 0.0f, 1.0f }, { Bell, 3000.0f, 0.0f, 1.0f }, { HighShelf, 8000.0f, 0.0f, 0.71f } } };

    inline constexpr int count = 11;

    // Per band: type, frequency in Hz, gain in dB (only for Shelf and Bell), Q. New presets always attach at the
    // back.
    // Each curve does exactly one thing and remains gentle (at most 3 dB, except "Sub back" and the effect curve "Old
    // Radio"): this is what the cross-check of 14.12.2026 required (docs/codex-eq-2026-12-14.md).
    // Low Cut at 20 Hz: lower the control does not go, and already it takes a sub at 20.6 Hz 2.7 dB.
    inline constexpr EqPreset all[count] = {
        { "Tiefenschutz",    { { LowCut,    20.0f,  0.0f, 0.71f }, { Bell,  500.0f,  0.0f, 1.0f  }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighShelf, 8000.0f,  0.0f, 0.71f } } },
        { "Leichter Bass",   { { LowShelf, 130.0f, -2.0f, 0.71f }, { Bell,  500.0f,  0.0f, 1.0f  }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighShelf, 8000.0f,  0.0f, 0.71f } } },
        { "Freie Tiefmitten",{ { LowShelf, 120.0f,  0.0f, 0.71f }, { Bell,  230.0f, -1.5f, 1.1f  }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighShelf, 8000.0f,  0.0f, 0.71f } } },
        { "Samt",            { { LowShelf, 120.0f,  0.0f, 0.71f }, { Bell,  340.0f,  1.5f, 0.85f }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighShelf, 8000.0f,  0.0f, 0.71f } } },
        { "Luftsaum",        { { LowShelf, 120.0f,  0.0f, 0.71f }, { Bell,  500.0f,  0.0f, 1.0f  }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighShelf, 6500.0f,  2.0f, 0.71f } } },
        { "Vokalklarheit",   { { LowShelf, 120.0f,  0.0f, 0.71f }, { Bell,  500.0f,  0.0f, 1.0f  }, { Bell, 1200.0f,  1.5f, 0.85f }, { HighShelf, 8000.0f,  0.0f, 0.71f } } },
        { "Abendlicht",      { { LowShelf, 120.0f,  0.0f, 0.71f }, { Bell,  500.0f,  0.0f, 1.0f  }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighShelf, 3500.0f, -3.0f, 0.71f } } },
        { "Altes Radio",     { { LowCut,   300.0f,  0.0f, 0.71f }, { Bell, 1200.0f,  4.0f, 1.2f  }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighCut,   3500.0f,  0.0f, 0.71f } } },
        { "Sanfte Präsenz",  { { LowShelf, 120.0f,  0.0f, 0.71f }, { Bell,  500.0f,  0.0f, 1.0f  }, { Bell, 2100.0f, -2.5f, 1.15f }, { HighShelf, 8000.0f,  0.0f, 0.71f } } },
        { "Heller Bordun",   { { LowShelf, 120.0f,  0.0f, 0.71f }, { Bell,  500.0f,  0.0f, 1.0f  }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighShelf,  520.0f,  1.5f, 0.71f } } },
        { "Sub zurück",      { { LowShelf,  30.0f, -5.0f, 0.71f }, { Bell,  500.0f,  0.0f, 1.0f  }, { Bell, 3000.0f,  0.0f, 1.0f  }, { HighShelf, 8000.0f,  0.0f, 0.71f } } },
    };

    /** choice: 0 = default setting, 1..count = preset. */
    inline constexpr const EqPreset& get (int choice) noexcept
    {
        return choice >= 1 && choice <= count ? all[choice - 1] : standard;
    }
}
