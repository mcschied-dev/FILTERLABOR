#pragma once
#include <set>
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include "FoundSounds.h"
#include "SamplePreview.h"

/**
    Each sample category has a local folder. A background worker decodes excerpts and supplies the mixer.
    Optional Freesound searches use an API key to download OGG previews. Playback always uses local files,
    including user recordings, and works offline. The audio thread accesses only found::Mixer.
*/
class FoundLibrary
{
public:
    explicit FoundLibrary (found::Mixer&);
    ~FoundLibrary();

    /** Starts the background thread, which reads folders and prepares sounds. */
    void start();

    /** The host rate the loader converts every clip to before handing it to the mixer (prepareToPlay sets it).
        0 = not known yet: clips keep the rate of their file. */
    void setHostRate (double rate) noexcept             { hostRate.store (rate, std::memory_order_relaxed); }

    // --- Places ---
    static juce::File folder();                         // ~/Library/Application Support/Filterlabor/Fundklaenge
    static void setFolder (const juce::File&);          // Only for tests
    static juce::File categoryFolder (int category);
    static juce::File keyFile();                        // Local API key file
    static void setKeyFile (const juce::File&);         // Only for tests
    static juce::File creditsFile();                    // Quellen.txt records authors and licences.

    // --- Selection ---
    void setAllowed (unsigned mask, bool linked = false) noexcept
    {
        allowed.store (mask | (linked ? linkedFlag : 0u), std::memory_order_relaxed);
    }
    int count (int category, bool linked = false) const noexcept
    {
        return (linked ? curatedCounts : counts)[(size_t) category].load (std::memory_order_relaxed);
    }
    int totalCount() const noexcept;

    // --- Loading from freesound.org (access message thread) ---
    enum License { onlyCc0 = 0, cc0AndAttribution, anyLicense };
    static constexpr int defaultTarget = 100;
    static int batchSize (int have, int requested, int target)
    {
        return target <= 0 ? requested : juce::jlimit (0, requested, target - have);
    }

    /** Download up to perCategory new sounds per selected category. Return false if already busy. */
    bool fetch (unsigned mask, int license, int perCategory = 3, int target = defaultTarget);
    void cancelFetch();
    bool busy() const noexcept                          { return fetching.load (std::memory_order_relaxed); }
    juce::String status() const;

    // --- Display: which sound is running (identification from found::Mixer::tokenNow) ---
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
    static std::set<juce::File> downloads();
    bool emptyDownloads (std::set<juce::File> confirmed);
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
    void forgetFiles (const std::set<juce::File>&);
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
    std::atomic<double> hostRate { 0.0 };

    juce::CriticalSection textLock;                     // Protects statusText and playing (never used by the audio thread)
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
