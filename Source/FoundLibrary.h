#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include "FoundSounds.h"
#include "SamplePreview.h"

/** Die Bibliothek der Fundklaenge: ein Ordner je Topf, daraus wird im Hintergrund dekodiert und dem Mischer zugereicht.
    Auf Knopfdruck holt sie neue Klaenge von freesound.org (Suche mit API-Schluessel, geladen wird die Vorhoerfassung als OGG).
    Gespielt wird immer aus dem Ordner: das Plugin laeuft ohne Netz, und eigene Dateien im Ordner spielen genauso mit.

    Der Audio-Thread beruehrt diese Klasse nie, er spricht nur mit found::Mixer. */
class FoundLibrary
{
public:
    explicit FoundLibrary (found::Mixer&);
    ~FoundLibrary();

    /** Startet den Hintergrund-Thread, der Ordner liest und Klaenge vorbereitet. Mehrfach aufrufen schadet nicht. */
    void start();

    // --- Orte ---
    static juce::File folder();                         // ~/Library/Application Support/Filterlabor/Fundklaenge
    static void setFolder (const juce::File&);          // nur fuer Tests
    static juce::File categoryFolder (int category);
    static juce::File keyFile();                        // Arbeitskopie des API-Schluessels (Original in Bitwarden)
    static void setKeyFile (const juce::File&);         // nur fuer Tests
    static juce::File creditsFile();                    // Quellen.txt: wer welchen Klang gemacht hat, mit Lizenz

    // --- Auswahl ---
    void setAllowed (unsigned mask, bool linked = false) noexcept
    {
        allowed.store (mask | (linked ? linkedFlag : 0u), std::memory_order_relaxed);
    }
    int count (int category, bool linked = false) const noexcept
    {
        return (linked ? curatedCounts : counts)[(size_t) category].load (std::memory_order_relaxed);
    }
    int totalCount() const noexcept;

    // --- Laden von freesound.org (vom Message-Thread aufrufen) ---
    enum License { onlyCc0 = 0, cc0AndAttribution, anyLicense };
    static constexpr int defaultTarget = 100;
    static int batchSize (int have, int requested, int target)
    {
        return target <= 0 ? requested : juce::jlimit (0, requested, target - have);
    }

    /** Holt je angehaktem Topf bis zu perCategory neue Klaenge. Liefert false, wenn schon ein Lauf unterwegs ist. */
    bool fetch (unsigned mask, int license, int perCategory = 3, int target = defaultTarget);
    void cancelFetch();
    bool busy() const noexcept                          { return fetching.load (std::memory_order_relaxed); }
    juce::String status() const;

    // --- Anzeige: welcher Klang laeuft (Kennung aus found::Mixer::tokenNow) ---
    struct Info
    {
        juce::String name, author, license;
        int category = -1;
        juce::File file;

    };
    Info info (int token) const;
    struct Selection { Info fixed; bool empty = false; };
    Selection selection (int slot) const;
    void assign (int slot, Info, int token = 0);
    void automatic (int slot, bool empty = false);
    void importFile (int slot, const juce::File&, int category);
    bool trash (const juce::File&);
    void saveSlots (juce::XmlElement&) const;
    void restoreSlots (const juce::XmlElement*);
    std::atomic<int> localRevision {};
    std::atomic<bool> importReady { false };


    struct Hit
    {
        Info info;
        juce::File file;
        juce::var meta;
        bool local = false, favourite = false;
    };
    bool browse (int category, const juce::String& query, int license, bool online, bool favouritesOnly = false);
    bool setFavourite (const juce::File&, bool);
    bool selectHit (int index, bool save, int license);
    std::vector<Hit> results() const;
    int revision() const { return resultVersion.load(); }
    found::Preview preview;

    static juce::String licenseName (const juce::String& licenseUrl);      // "CC0", "CC BY 4.0", "CC BY-NC 3.0"

private:
    class Feeder;
    class Fetcher;
    friend class Feeder;
    friend class Fetcher;

    void setStatus (const juce::String&);
    void requestScan() noexcept                         { scanWanted.store (true, std::memory_order_relaxed); }

    found::Mixer& mixer;
    static constexpr unsigned linkedFlag = 1u << found::numCategories;
    std::atomic<unsigned> allowed { 0xfffu };
    std::array<std::atomic<int>, found::numCategories> counts {};
    std::array<std::atomic<int>, found::numCategories> curatedCounts {};
    std::atomic<bool> fetching { false }, scanWanted { true };

    juce::CriticalSection textLock;                     // schuetzt statusText und playing (nie vom Audio-Thread benutzt)
    juce::String statusText;
    std::array<Selection, 3> choices;
    struct Import { juce::File file; int category = 0; int serial = 0; };
    std::array<Import, 3> imports;
    std::atomic<int> nextToken { 0 };
    std::map<int, Info> playing;
    std::vector<Hit> hits;
    std::atomic<int> resultVersion { 0 };

    std::unique_ptr<Feeder> feeder;
    std::unique_ptr<Fetcher> fetcher;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FoundLibrary)
};
