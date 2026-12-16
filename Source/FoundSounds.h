#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

/** Fundklaenge: Aufnahmen aus einem lokalen Ordner (geladen von freesound.org oder selbst hineingelegt),
    die langsam ein- und ausgeblendet unter den Klang gemischt werden.

    Diese Datei ist reines C++ ohne JUCE: die Tabelle der Toepfe und der Mischer fuer den Audio-Thread.
    Laden, Dekodieren und das Netz liegen in FoundLibrary (mit JUCE). Uebergeben wird ohne Sperre:
    der Lader legt je Platz einen fertigen Klang ab, der Audio-Thread holt ihn ab und gibt ihn nach dem
    Spielen zurueck, geloescht wird nur im Lader. */
namespace found
{
struct Category
{
    const char* folder;         // Ordnername im Cache
    const char* query;          // Suchwoerter fuer die Suche
    const char* label;          // Name in der Oberflaeche (UTF-8)
    const char* character;      // Klangcharakter (UTF-8)
};

inline constexpr int numCategories = 12;

enum CategoryIndex { hydrophone, geophone, field, contact, factory, roomTone, shortwave,
                     metal, ice, thunder, bunker, underwater };

struct Soundscape
{
    unsigned mask = 0;
    float levelDb = 0, density = 0.6f, toneHz = 8000, reverb = 0.35f;
};

constexpr unsigned sources (CategoryIndex a, CategoryIndex b, CategoryIndex c)
{
    return (1u << a) | (1u << b) | (1u << c);
}

// Bei drei gewählten Quellen behält jede ihren Kanal, auch wenn ein Ordner leer ist.
constexpr unsigned channelMask (unsigned allowed, bool linked, int slot)
{
    const unsigned mask = allowed & ((1u << numCategories) - 1);
    if (! linked || std::popcount (mask) != 3) return mask;
    unsigned remaining = mask;
    while (slot-- > 0) remaining &= remaining - 1;
    return remaining & (0u - remaining);
}

// Wo der woertliche Suchbegriff mit freier Lizenz fast nichts findet (gemessen am 13.12.2026), sucht die Tabelle breiter.
inline constexpr Category categories[numCategories] = {
    { "hydrophone",            "hydrophone",            "Hydrophone",            "Mystische Unterwasserwelten" },
    { "geophone",              "geophone",              "Geophone",              "Tiefe organische Schwingungen" },
    { "electromagnetic-field", "electromagnetic field", "Electromagnetic field", "Futuristische Texturen" },
    { "contact-microphone",    "contact microphone",    "Contact microphone",    "Körperschall und Materialresonanzen" },
    { "abandoned-factory",     "abandoned factory",     "Abandoned factory",     "Düstere Industrieatmosphäre" },
    { "room-tone",             "room tone",             "Room tone",             "Subtile räumliche Tiefe" },
    { "shortwave-radio",       "shortwave radio",       "Shortwave radio",       "Analoge Kommunikation und Rauschen" },
    { "metal-resonance",       "metal resonance",       "Metal resonance",       "Metallische Drones" },
    { "ice-cracking",          "ice cracking",          "Ice cracking",          "Organische Mikroperkussion" },
    { "distant-thunder",       "distant thunder",       "Distant thunder",       "Tieffrequente Atmosphären" },
    { "bunker-ambience",       "bunker",                "Bunker ambience",       "Klaustrophobische Klangräume" },
    { "underwater-resonance",  "underwater ambience",   "Underwater resonance",  "Abstrakte organische Texturen" },
};

/** Ein fertig dekodierter Ausschnitt. Wird im Lader angelegt und geloescht, der Audio-Thread liest nur. */
struct Sample
{
    Sample()    { alive.fetch_add (1, std::memory_order_relaxed); }
    ~Sample()   { alive.fetch_sub (1, std::memory_order_relaxed); }
    Sample (const Sample&) = delete;
    Sample& operator= (const Sample&) = delete;

    std::vector<float> left, right;     // right leer = mono
    double sampleRate = 48000.0;
    int category = 0;
    bool curated = false;              // aus der CC0-Auswahl des jeweiligen Ordners
    int command = 0;
    int token = 0;                      // Kennung fuer die Anzeige (welcher Klang laeuft), groesser 0
    float gain = 1.0f;                  // Pegelausgleich aus dem Lader

    inline static std::atomic<int> alive { 0 };     // Zaehler fuer Tests: am Ende muss alles wieder geloescht sein
};

struct Strip
{
    float gain = 1.0f, highPass = 0.0f, lowPass = 20000.0f, send = 1.0f, variation = 0.0f;
};

struct MixParams
{
    bool  on = false;
    float level = 0.5f;                 // linear
    float density = 0.6f;               // 0 = selten, lange Pausen. 1 = fast immer drei Klaenge gleichzeitig
    float toneHz = 8000.0f;             // Tiefpass auf der Summe der Fundklaenge
    unsigned allowed = 0xfffu;          // Bit je Topf: darf gespielt werden
    bool linked = false;               // an Drone gekoppelt, nur kuratierte CC0-Aufnahmen
    std::array<Strip, 3> strip {};
};

class Mixer
{
public:
    static constexpr int numSlots = 3;

    // 0 = Automatik, -1 = leer, darunter neue Zufallsauswahl, positiv = feste Aufnahme.
    std::array<std::atomic<int>, numSlots> commands {};
    Mixer() = default;
    ~Mixer()    { releaseAll(); }

    void prepare (double newRate)
    {
        sr = newRate > 1000.0 ? newRate : 48000.0;
        gateStep = (float) (1.0 / (3.0 * sr));          // Ein- und Ausschalten blendet ueber 3 s
        highpass = (float) (1.0 - std::exp (-6.283185307179586 * 60.0 / sr));
        lowState = highState = {};
        slew = (float) (1.0 - std::exp (-1.0 / (0.03 * sr)));
        for (int i = 0; i < numSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            s.high = s.low = {};
            s.init = true;
            s.pause = (long) (sr * (0.2 + 2.5 * i));                     // gestaffelt einsetzen
            if (s.current != nullptr)
                s.step = s.current->sampleRate / sr;                     // laufender Klang: Tonhoehe bleibt bei neuer Abtastrate
        }
    }

    /** Nur aufrufen, wenn weder Audio-Thread noch Lader laufen (Ende der Lebenszeit). */
    void releaseAll()
    {
        for (auto& s : slots)
        {
            delete s.current;
            s.current = nullptr;
            delete s.incoming.exchange (nullptr);
            delete s.retired.exchange (nullptr);
        }
    }

    // --- Seite des Laders (ein Thread) ---

    /** Der Platz ist frei und braucht in den naechsten Sekunden einen neuen Klang (nicht frueher, das spart Speicher). */
    bool wants (int slot) const noexcept
    {
        const auto& s = slots[(size_t) slot];
        return s.idle.load (std::memory_order_acquire) && s.soon.load (std::memory_order_relaxed)
            && s.incoming.load (std::memory_order_acquire) == nullptr;
    }

    /** Legt einen Klang ab. Liefert false, wenn der Platz noch belegt ist (dann bleibt der Klang beim Aufrufer). */
    bool offer (int slot, Sample* sample) noexcept
    {
        Sample* expected = nullptr;
        return slots[(size_t) slot].incoming.compare_exchange_strong (expected, sample, std::memory_order_acq_rel);
    }

    /** Holt einen ausgespielten Klang zum Loeschen ab, oder nullptr. */
    Sample* collect (int slot) noexcept       { return slots[(size_t) slot].retired.exchange (nullptr, std::memory_order_acq_rel); }

    /** Laeuft der Mischer gerade (an oder noch am Ausblenden)? Nur dann lohnt es sich, Klaenge vorzubereiten. */
    bool active() const noexcept              { return running.load (std::memory_order_relaxed); }

    // --- Audio-Thread ---

    /** Mischt die Fundklaenge zu left und right dazu. */
    void process (float* left, float* right, int numSamples, const MixParams& p,
                  float* sendL = nullptr, float* sendR = nullptr) noexcept
    {
        const float gateTarget = p.on ? 1.0f : 0.0f;
        if (gateTarget <= 0.0f && gate <= 0.0f)
        {
            running.store (false, std::memory_order_relaxed);
            for (int i = 0; i < numSlots; ++i)
                publish (i);
            return;
        }
        running.store (true, std::memory_order_relaxed);

        const float lowpass = (float) (1.0 - std::exp (-6.283185307179586 * std::min (0.45 * sr, std::max (100.0, (double) p.toneHz)) / sr));
        const float levelTarget = std::max (0.0f, p.level);

        if (p.linked && (p.allowed != lastMask || ! wasLinked))
            for (int i = 0; i < numSlots; ++i)
                if (! slots[i].current) slots[i].pause = std::min (slots[i].pause, (long) ((0.2 + 2.5 * i) * sr));
        lastMask = p.allowed;
        wasLinked = p.linked;

        for (int i = 0; i < numSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            startAndStop (s, p, channelMask (p.allowed, p.linked, i), commands[i].load());
            const auto& channel = p.strip[(size_t) i];
            const auto coeff = [this] (double hz) { return (float) (1.0 - std::exp (-6.283185307179586 * std::min (0.45 * sr, hz) / sr)); };
            const float amount = channel.variation;
            s.target.gain = channel.gain * (1.0f + 0.5f * amount * s.randomGain);
            s.target.highPass = coeff (channel.highPass);
            s.target.lowPass = channel.lowPass >= 20000 && amount == 0 ? 1.0f
                            : coeff (channel.lowPass * std::exp2 (amount * s.randomTone));
            s.target.send = std::clamp (channel.send * (1.0f + 0.55f * amount * s.randomSpace), 0.0f, 1.0f);
            if (s.init) { s.now = s.target; s.init = false; }
        }

        for (int n = 0; n < numSamples; ++n)
        {
            gate += gate < gateTarget ? std::min (gateStep, gateTarget - gate) : -std::min (gateStep, gate - gateTarget);
            levelNow += 0.001f * (levelTarget - levelNow);

            float mix[4] {};
            for (auto& s : slots)
                if (s.current != nullptr && ! s.finished)
                {
                    float pair[2] {};
                    render (s, pair[0], pair[1]);
                    auto move = [this] (float& x, float goal) { x += slew * (goal - x); };
                    move (s.now.highPass, s.target.highPass);
                    move (s.now.lowPass, s.target.lowPass);
                    move (s.now.gain, s.target.gain);
                    move (s.now.send, s.target.send);
                    for (int c = 0; c < 2; ++c)
                    {
                        s.high[c] += s.now.highPass * (pair[c] - s.high[c]);
                        if (s.now.highPass < 1.0e-6f) s.high[c] *= 1.0f - slew;
                        const float x = pair[c] - s.high[c];
                        s.low[c] = s.now.lowPass == 1.0f ? x : s.low[c] + s.now.lowPass * (x - s.low[c]);
                        const float v = s.low[c] * s.now.gain;
                        mix[c] += v;
                        mix[c + 2] += v * s.now.send;
                    }
                }

            // Hochpass bei 60 Hz (der Bass gehoert dem Drone), danach die Farbe
            for (int c = 0; c < 4; ++c)
            {
                highState[c] += highpass * (mix[c] - highState[c]);
                lowState[c] += lowpass * ((mix[c] - highState[c]) - lowState[c]);
            }

            const float g = levelNow * gate * gate * (3.0f - 2.0f * gate);
            left[n]  += g * lowState[0];
            right[n] += g * lowState[1];
            if (sendL && sendR) { sendL[n] += g * lowState[2]; sendR[n] += g * lowState[3]; }
        }

        for (auto& s : slots)
        {
            if (s.current == nullptr && s.pause > 0)
                s.pause -= numSamples;
            s.soon.store (s.current == nullptr && s.pause <= (long) (5.0 * sr), std::memory_order_relaxed);
        }

        for (int i = 0; i < numSlots; ++i)
            publish (i);
    }

    // --- Anzeige (von der Oberflaeche gelesen) ---
    std::array<std::atomic<int>, numSlots>   tokenNow {};       // welcher Klang laeuft je Platz, 0 = keiner
    std::array<std::atomic<float>, numSlots> progressNow {};    // 0..1
    std::array<std::atomic<float>, numSlots> envelopeNow {};    // Huellkurve 0..1

private:
    struct Slot
    {
        Sample* current = nullptr;                  // gehoert solange dem Audio-Thread
        std::atomic<Sample*> incoming { nullptr };  // vom Lader abgelegt
        std::atomic<Sample*> retired { nullptr };   // ausgespielt, wartet auf den Lader
        std::atomic<bool> idle { true };
        std::atomic<bool> soon { true };            // die Pause ist fast vorbei

        double pos = 0.0, step = 1.0, end = 0.0, fade = 1.0;
        float gainL = 0.0f, gainR = 0.0f, envelope = 0.0f;
        long pause = 0;
        int command = 0;
        bool looping = false, looped = false, retiring = false;
        float release = 1;
        bool finished = false, stereo = false, skipped = false;
        Strip now, target;
        std::array<float, 2> high {}, low {};
        float randomGain = 0, randomTone = 0, randomSpace = 0;
        bool init = true;
    };

    float random01() noexcept
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return (float) (seed >> 8) * (1.0f / 16777216.0f);
    }

    void publish (int i) noexcept
    {
        const auto& s = slots[(size_t) i];
        const bool sounding = s.current != nullptr && ! s.finished && gate > 0.0f;
        tokenNow[(size_t) i].store (sounding ? s.current->token : 0, std::memory_order_relaxed);
        progressNow[(size_t) i].store (sounding && s.end > 0.0 ? (float) (s.pos / s.end) : 0.0f, std::memory_order_relaxed);
        envelopeNow[(size_t) i].store (sounding ? s.envelope : 0.0f, std::memory_order_relaxed);
    }

    /** Einmal je Block: fertige Klaenge zurueckgeben, neue abholen, nicht mehr erlaubte frueh ausblenden. */
    void startAndStop (Slot& s, const MixParams& p, unsigned mask, int command) noexcept
    {
        const bool fixed = command > 0;
        auto matches = [command] (const Sample* sample) {
            return command != -1 && (sample->command == command || sample->token == command);
        };
        if (s.command != command)
        {
            s.command = command;
            s.pause = 0;
            if (s.current && ! matches (s.current))
            {
                s.retiring = s.skipped = true;
                if (gate <= 0) s.finished = true;
            }
        }
        const auto permitted = [&] (const Sample* sample) {
            if (fixed) return true;
            return (mask & (1u << sample->category)) != 0 && (! p.linked || sample->curated);
        };
        if (s.current && ! s.finished && fixed && matches (s.current) && s.pos < s.end - s.fade)
            s.looping = true;
        if (s.current && ! s.finished && ! s.retiring && ! permitted (s.current))
        {
            if (gate <= 0.0f) s.finished = true;
            else s.end = std::min (s.end, s.pos + s.fade);
            if (p.linked) s.skipped = true;
        }
        if (s.current != nullptr && s.finished)
        {
            Sample* expected = nullptr;
            if (s.retired.compare_exchange_strong (expected, s.current, std::memory_order_acq_rel))
            {
                s.current = nullptr;
                s.finished = false;
                // Pause bis zum naechsten Klang: bei Dichte 1 rund 1 s, bei Dichte 0 rund anderthalb Minuten
                const float d = std::min (1.0f, std::max (0.0f, p.density));
                const double base = 1.0 + 90.0 * (double) ((1.0f - d) * (1.0f - d));
                s.pause = s.skipped || fixed ? 0 : (long) (sr * base * (0.5 + (double) random01()));
                s.skipped = false;
                s.idle.store (true, std::memory_order_release);
            }
        }

        if (s.current == nullptr && s.pause <= 0 && p.on)
        {
            Sample* next = s.incoming.exchange (nullptr, std::memory_order_acq_rel);
            if (next == nullptr)
                return;

            s.idle.store (false, std::memory_order_release);
            s.current = next;
            const double length = (double) next->left.size();
            if (length < 64.0 || ! matches (next) || ! permitted (next))
            {
                s.finished = true;                          // zu kurz oder inzwischen abgewaehlt: gleich zurueckgeben,
                s.skipped = true;                           // und ohne Pause den naechsten nehmen
                return;
            }

            s.finished = false;
            s.looping = fixed;
            s.looped = false;
            s.retiring = false;
            s.release = 1;
            s.stereo = next->right.size() == next->left.size();
            s.high = s.low = {};
            s.init = true;
            auto bipolar = [this] {
                variationSeed ^= variationSeed << 13;
                variationSeed ^= variationSeed >> 17;
                variationSeed ^= variationSeed << 5;
                return (float) (variationSeed >> 8) * (2.0f / 16777216.0f) - 1.0f;
            };
            s.randomGain = bipolar(); s.randomTone = bipolar(); s.randomSpace = bipolar();
            s.pos = 0.0;
            s.step = next->sampleRate / sr;
            s.end = length - 1.0;
            const double seconds = length / next->sampleRate;
            s.fade = next->sampleRate * std::min (0.45 * seconds, 5.0 + 7.0 * (double) random01());
            if (fixed) s.fade = next->sampleRate * std::min (0.15, seconds * 0.25);
            const float pan = 1.4f * random01() - 0.7f;
            const float g = next->gain * (0.63f + 0.37f * random01());      // bis 4 dB leiser, zufaellig
            const float angle = 0.7853981634f * (1.0f + pan);
            // Stereo-Aufnahmen behalten ihr Bild und werden nur leicht zur Seite gewichtet
            s.gainL = s.stereo ? g * (1.0f - 0.3f * std::max (0.0f, pan))  : g * std::cos (angle);
            s.gainR = s.stereo ? g * (1.0f - 0.3f * std::max (0.0f, -pan)) : g * std::sin (angle);
            s.envelope = 0.0f;
        }
    }

    static float hermite (const std::vector<float>& data, long i, float t) noexcept
    {
        const long last = (long) data.size() - 1;
        const float a = data[(size_t) std::max (0L, i - 1)];
        const float b = data[(size_t) std::min (last, i)];
        const float c = data[(size_t) std::min (last, i + 1)];
        const float d = data[(size_t) std::min (last, i + 2)];
        const float c1 = 0.5f * (c - a);
        const float c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
        const float c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }

    void render (Slot& s, float& l, float& r) noexcept
    {
        const double overlap = s.looping ? std::min (s.current->sampleRate * 0.1, s.end * 0.2) : 0;
        if (s.looping && s.pos >= s.end) { s.pos += overlap - s.end; s.looped = true; }
        if (s.retiring) s.release = std::max (0.0f, s.release - (float) (1.0 / (0.065 * sr)));
        if (s.pos >= s.end || s.release <= 0)
        {
            s.finished = true;
            s.envelope = 0.0f;
            return;
        }

        const double in = s.looped ? 1.0 : s.pos / s.fade, out = s.looping ? 1.0 : (s.end - s.pos) / s.fade;
        const float x = (float) std::min (1.0, std::min (in, out));
        s.envelope = x * x * (3.0f - 2.0f * x) * s.release;

        auto read = [&] (const std::vector<float>& data) {
            auto at = [&] (double pos) { return hermite (data, (long) pos, (float) (pos - (long) pos)); };
            const float v = at (s.pos);
            const double start = s.pos - (s.end - overlap);
            if (start <= 0) return v;
            const float t = (float) (start / overlap);
            return v + (at (start) - v) * (t * t * (3 - 2 * t));
        };
        const float a = read (s.current->left);
        const float b = s.stereo ? read (s.current->right) : a;
        l += s.envelope * s.gainL * a;
        r += s.envelope * s.gainR * b;
        s.pos += s.step;
    }

    std::array<Slot, numSlots> slots;
    std::array<float, 4> lowState {}, highState {};
    float slew = 0.001f;
    uint32_t variationSeed = 0x7d34bacfu;
    std::atomic<bool> running { false };
    double sr = 48000.0;
    float gate = 0.0f, gateStep = 1.0e-5f, highpass = 0.01f, levelNow = 0.0f;
    uint32_t seed = 0x51f15e5du;
    bool wasLinked = false;
    unsigned lastMask = 0;
};
}
