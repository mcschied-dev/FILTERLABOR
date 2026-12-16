#include "FoundLibrary.h"
#include <set>

namespace
{
juce::File& folderOverride()    { static juce::File f; return f; }
juce::File& keyOverride()       { static juce::File f; return f; }

juce::File dataFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Filterlabor");
}

juce::String U (const char* utf8)   { return juce::String::fromUTF8 (utf8); }

const char* const metaName = "quellen.json";

bool isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("ogg;wav;aif;aiff;flac;mp3") && ! f.isHidden();
}

/** Die Angaben zu den geladenen Klaengen eines Topfs: Liste von Objekten mit file, id, name, username, license, url. */
juce::Array<juce::var> readMeta (const juce::File& categoryFolder)
{
    const auto parsed = juce::JSON::parse (categoryFolder.getChildFile (metaName));
    if (const auto* list = parsed.getArray())
        return *list;
    return {};
}

std::map<juce::String, juce::var> metadataByFile (const juce::File& dir)
{
    std::map<juce::String, juce::var> result;
    for (const auto& m : readMeta (dir)) result[m["file"].toString()] = m;
    return result;
}

using LibraryIndex = std::map<juce::String, std::pair<juce::File, int>>;
LibraryIndex savedSounds()
{
    LibraryIndex index;
    for (int c = 0; c < found::numCategories; ++c)
    {
        const auto dir = FoundLibrary::categoryFolder (c);
        for (const auto& m : readMeta (dir))
        {
            const auto id = m["id"].toString();
            if (id.isEmpty() || ! id.containsOnly ("0123456789")) continue;
            const auto file = dir.getChildFile ("fs" + id + ".ogg");
            if (file.getFileName() == m["file"].toString() && file.existsAsFile())
                index.emplace (id, std::make_pair (file, c));
        }
    }
    return index;
}

juce::File favouriteList (const juce::File& dir) { return dir.getChildFile (".favoriten.json"); }

std::set<juce::String> favourites (const juce::File& dir)
{
    std::set<juce::String> names;
    const auto json = juce::JSON::parse (favouriteList (dir));
    if (auto* items = json.getArray())
        for (const auto& item : *items) names.insert (item.toString());
    return names;
}

}

//==============================================================================
juce::File FoundLibrary::folder()
{
    return folderOverride() != juce::File() ? folderOverride() : dataFolder().getChildFile ("Fundklaenge");
}

void FoundLibrary::setFolder (const juce::File& f)      { folderOverride() = f; }

juce::File FoundLibrary::categoryFolder (int category)
{
    return folder().getChildFile (found::categories[(size_t) juce::jlimit (0, found::numCategories - 1, category)].folder);
}

juce::File FoundLibrary::keyFile()
{
    return keyOverride() != juce::File() ? keyOverride() : dataFolder().getChildFile ("freesound.key");
}

void FoundLibrary::setKeyFile (const juce::File& f)     { keyOverride() = f; }

juce::File FoundLibrary::creditsFile()                  { return folder().getChildFile ("Quellen.txt"); }

juce::String FoundLibrary::licenseName (const juce::String& url)
{
    auto version = [&url] (const char* marker)
    {
        const auto rest = url.fromFirstOccurrenceOf (marker, false, true).upToFirstOccurrenceOf ("/", false, false);
        return rest.containsOnly ("0123456789.") && rest.isNotEmpty() ? " " + rest : juce::String();
    };

    if (url.containsIgnoreCase ("publicdomain/zero") || url == "Creative Commons 0")
        return "CC0";
    if (url.containsIgnoreCase ("/by-nc/"))
        return "CC BY-NC" + version ("/by-nc/");
    if (url.containsIgnoreCase ("/by/"))
        return "CC BY" + version ("/by/");
    return url.isEmpty() ? juce::String ("unbekannt") : url;
}

//==============================================================================
/** Liest die Ordner, dekodiert Ausschnitte und reicht sie dem Mischer. */
class FoundLibrary::Feeder final : public juce::Thread
{
public:
    explicit Feeder (FoundLibrary& o) : juce::Thread ("Filterlabor Fundklaenge"), owner (o)
    {
        formats.registerBasicFormats();
    }

    ~Feeder() override      { stopThread (4000); }

    void run() override
    {
        juce::uint32 lastScan = 0;
        while (! threadShouldExit())
        {
            const auto now = juce::Time::getMillisecondCounter();
            if (owner.scanWanted.exchange (false) || now - lastScan > 4000)
            {
                scan();
                lastScan = now;
            }

            for (int i = 0; i < 3; ++i) handleImport (i);
            owner.preview.collect();
            for (int slot = 0; slot < found::Mixer::numSlots; ++slot)
            {
                if (auto* done = owner.mixer.collect (slot))
                {
                    if (assignedToken[slot] == done->token) assignedFile[slot] = juce::File();
                    {
                        const juce::ScopedLock lock (owner.textLock);
                        owner.playing.erase (done->token);
                    }
                    delete done;
                }

                if (owner.mixer.active() && owner.mixer.wants (slot) && ! threadShouldExit())
                    feed (slot);
            }

            wait (150);
        }
    }

private:
    struct Entry
    {
        juce::File file;
        juce::String name, author, license;
        bool favourite = false;
    };

    // Lange, ruhige Feldaufnahmen statt zufälliger Sprache, Schritte und
    // Impulse. IDs sind nur eine Präferenz innerhalb eines CC0-Ordners.
    static bool preferred (int id)
    {
        static constexpr int ids[] = {
            607093, 734536, 818504, 671057, 164742, 164743, 561161, 396568,
            565534, 453523, 453514, 453526, 637794, 453543,
            869178, 752471, 571623, 575218, 189450,
            841320, 564351, 463386, 452257, 750262, 169897,
            501243, 478073, 641055, 850516, 486557, 237541, 402546, 243757,
            152985, 452783, 411524, 839819
        };
        return std::find (std::begin (ids), std::end (ids), id) != std::end (ids);
    }

    void scan()
    {
        for (int c = 0; c < found::numCategories; ++c)
        {
            const auto dir = FoundLibrary::categoryFolder (c);
            auto& list = entries[(size_t) c];
            list.clear();
            auto& pool = curated[(size_t) c];
            pool.clear();
            if (! dir.isDirectory())
            {
                owner.counts[(size_t) c].store (0, std::memory_order_relaxed);
                owner.curatedCounts[(size_t) c].store (0, std::memory_order_relaxed);
                continue;
            }

            const auto meta = metadataByFile (dir);
            const auto stars = favourites (dir);
            for (const auto& f : dir.findChildFiles (juce::File::findFiles, false))
            {
                if (! isAudioFile (f))
                    continue;

                Entry e;
                e.file = f;
                e.name = f.getFileNameWithoutExtension();
                e.author = "eigene Datei";
                if (auto it = meta.find (f.getFileName()); it != meta.end())
                {
                    const auto& m = it->second;
                    e.name = m["name"].toString();
                    e.author = m["username"].toString();
                    e.license = FoundLibrary::licenseName (m["license"].toString());
                    e.favourite = preferred (m["id"].toString().getIntValue()) || (bool) m["selected"];
                }
                if (e.license == "CC0") pool.push_back (e);
                list.push_back (std::move (e));
            }
            // Auf einem anderen Rechner ohne die Favoriten funktioniert dieselbe Auswahl
            // mit anderen CC0-Aufnahmen der Kategorie.
            const auto starred = [&] (const Entry& e) { return stars.contains (e.file.getFileName()); };
            if (std::any_of (pool.begin(), pool.end(), starred))
                std::erase_if (pool, [&] (const Entry& e) { return ! starred (e); });
            else if (std::any_of (pool.begin(), pool.end(), [] (const Entry& e) { return e.favourite; }))
                std::erase_if (pool, [] (const Entry& e) { return ! e.favourite; });
            owner.curatedCounts[(size_t) c].store ((int) pool.size(), std::memory_order_relaxed);
            owner.counts[(size_t) c].store ((int) list.size(), std::memory_order_relaxed);
        }
    }

    void handleImport (int slot)
    {
        Import job;
        {
            const juce::ScopedLock lock (owner.textLock);
            job = owner.imports[slot];
            owner.imports[slot].file = juce::File();
        }
        if (job.file == juce::File()) return;
        // Dateien aus der Bibliothek direkt zuweisen. So bleiben die Quellen erhalten.
        for (int c = 0; c < found::numCategories; ++c)
            if (job.file.getParentDirectory() == categoryFolder (c)) job.category = c;
        const auto dir = categoryFolder (job.category);
        if (! dir.createDirectory().wasOk()) { owner.setStatus ("Importordner fehlt."); return; }
        std::unique_ptr<found::Sample> test (decode ({ job.file, {}, {}, {} }, job.category, true));
        if (! test)
        {
            owner.setStatus (U ("Import fehlgeschlagen. Prüfe Format und Länge (mindestens 1 s)."));
            return;
        }
        test.reset();
        auto file = job.file;
        const bool copy = file.getParentDirectory() != dir;
        if (copy)
        {
            file = dir.getNonexistentChildFile (file.getFileNameWithoutExtension(), file.getFileExtension());
            juce::TemporaryFile temp (file);
            if (! job.file.copyFileTo (temp.getFile()) || ! temp.overwriteTargetFileWithTemporary())
            { owner.setStatus ("Kopieren fehlgeschlagen."); return; }
        }
        Info info { file.getFileNameWithoutExtension(), "Eigene Datei", {}, job.category, file };
        if (! copy)
            for (const auto& m : readMeta (dir))
                if (m["file"].toString() == file.getFileName())
                    info = { m["name"].toString(), m["username"].toString(), licenseName (m["license"].toString()), job.category, file };
        const juce::ScopedLock lock (owner.textLock);
        owner.requestScan();
        ++owner.localRevision;
        if (owner.imports[slot].serial == job.serial)
        {
            owner.assign (slot, info);
            owner.importReady.store (true);
            owner.setStatus ("Importiert in " + juce::String (found::categories[job.category].label));
        }
    }

    void submit (int slot, found::Sample* sample, Info info, int command)
    {
        sample->command = command;
        const int token = sample->token;
        const juce::ScopedLock lock (owner.textLock);
        if (command == owner.mixer.commands[slot].load() && owner.mixer.offer (slot, sample))
        {
            lastFile[slot] = assignedFile[slot] = info.file;
            assignedToken[slot] = token;
            owner.playing[token] = std::move (info);
        }
        else delete sample;
    }

    void feed (int slot)
    {
        const int command = owner.mixer.commands[slot].load();
        if (command == -1) return;
        if (command > 0)
        {
            const auto info = owner.selection (slot).fixed;
            if (info.file == juce::File() || failed[slot] == command) return;
            if (auto* sample = decode ({ info.file, info.name, info.author, info.license }, info.category, true))
                submit (slot, sample, info, command);
            else
            {
                failed[slot] = command;
                owner.setStatus (U ("Datei fehlt oder ist unlesbar: ") + info.file.getFileName());
            }
            return;
        }
        // Toepfe, die angehakt sind und etwas enthalten
        const unsigned selection = owner.allowed.load (std::memory_order_relaxed);
        const bool linked = (selection & linkedFlag) != 0;
        const auto mask = found::channelMask (selection, linked, slot);
        const auto& library = linked ? curated : entries;
        std::vector<int> candidates;
        for (int c = 0; c < found::numCategories; ++c)
            if (((mask >> c) & 1u) != 0u && ! library[(size_t) c].empty())
                candidates.push_back (c);
        if (candidates.empty())
            return;

        // ein paar Versuche: zuletzt gespielte und unlesbare Dateien ueberspringen
        for (int attempt = 0; attempt < 6; ++attempt)
        {
            const int c = candidates[(size_t) random.nextInt ((int) candidates.size())];
            const auto& list = library[(size_t) c];
            auto index = (size_t) random.nextInt ((int) list.size());
            if (list[index].file == lastFile[slot] && list.size() > 1)
                index = (index + 1) % list.size();
            const auto& entry = list[index];
            if (entry.file == lastFile[slot] && candidates.size() > 1 && attempt < 5) continue;
            if (linked && std::find (assignedFile.begin(), assignedFile.end(), entry.file) != assignedFile.end())
                continue;
            const bool recent = std::find (recentFiles.begin(), recentFiles.end(), entry.file) != recentFiles.end();
            if (recent && attempt < 4 && (! linked || list.size() > 1))
                continue;

            if (auto* sample = decode (entry, c))
            {
                sample->curated = linked;
                recentFiles.push_back (entry.file);
                if (recentFiles.size() > 8)
                    recentFiles.erase (recentFiles.begin());

                submit (slot, sample, { entry.name, entry.author, entry.license, c, entry.file }, command);
                return;
            }
        }
    }

    /** Dekodiert einen zufaelligen Ausschnitt von 20 bis 45 s und gleicht den Pegel an. */
    found::Sample* decode (const Entry& entry, int category, bool fixed = false)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (entry.file));
        if (reader == nullptr || reader->sampleRate < 8000.0 || reader->lengthInSamples < (juce::int64) reader->sampleRate)
            return nullptr;                                         // unlesbar oder kuerzer als 1 s

        const double seconds = (double) reader->lengthInSamples / reader->sampleRate;
        const double window = juce::jmin (seconds, fixed ? 120.0 : 20.0 + 25.0 * random.nextDouble());
        const auto length = (int) (window * reader->sampleRate);
        const auto start = fixed ? 0 : (juce::int64) ((seconds - window) * random.nextDouble() * reader->sampleRate);
        const int channels = reader->numChannels >= 2 ? 2 : 1;

        juce::AudioBuffer<float> buffer (channels, length);
        if (! reader->read (&buffer, 0, length, start, true, channels == 2))
            return nullptr;

        double sum = 0.0;
        float peak = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* data = buffer.getReadPointer (ch);
            for (int i = 0; i < length; ++i)
            {
                if (! std::isfinite (data[i]))
                    return nullptr;
                sum += (double) data[i] * data[i];
                peak = juce::jmax (peak, std::abs (data[i]));
            }
        }
        const double rms = std::sqrt (sum / ((double) channels * length));
        if (rms < 1.0e-5 || peak <= 0.0f)
            return nullptr;                                         // Stille

        auto* sample = new found::Sample();
        sample->sampleRate = reader->sampleRate;
        sample->category = category;
        sample->token = ++owner.nextToken;
        // Ziel: RMS 0,05 (-26 dB). Leise Aufnahmen hoechstens 30 dB anheben, die Spitze bleibt unter 0,9.
        sample->gain = (float) juce::jmin (0.05 / rms, 31.6, 0.9 / (double) peak);
        sample->left.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + length);
        if (channels == 2)
            sample->right.assign (buffer.getReadPointer (1), buffer.getReadPointer (1) + length);
        return sample;
    }

    FoundLibrary& owner;
    juce::AudioFormatManager formats;
    std::array<std::vector<Entry>, found::numCategories> entries;
    std::array<std::vector<Entry>, found::numCategories> curated;
    std::array<juce::File, found::Mixer::numSlots> assignedFile, lastFile;
    std::array<int, found::Mixer::numSlots> assignedToken {};
    std::vector<juce::File> recentFiles;
    juce::Random random;
    std::array<int, 3> failed {};
};

//==============================================================================
/** Ein Lauf: je Topf suchen, ein paar neue Klaenge laden, Quellen fortschreiben. */
class FoundLibrary::Fetcher final : public juce::Thread
{
public:
    Fetcher (FoundLibrary& o, unsigned m, int lic, int n)
        : juce::Thread ("Filterlabor Freesound"), owner (o), mask (m), license (lic), perCategory (n) {}

    ~Fetcher() override     { stopThread (12000); }

    enum Task { batch, searchOnline, searchLocal, listen, saveHit };
    Task task = batch;
    Hit selected;
    juce::String query;
    int category = 0, ticket = 0, batchTarget = defaultTarget;
    bool favouritesOnly = false;

    void run() override
    {
        const auto summary = task == batch ? work() : browserWork();
        owner.setStatus (summary);
        if (task == batch || task == saveHit) owner.requestScan();
        if (task == batch) ++owner.localRevision;
        owner.fetching.store (false, std::memory_order_relaxed);
    }

private:
    juce::String browserWork();

    struct Job
    {
        int category = 0;
        juce::var hit;
        juce::File target;
    };

    juce::String work()
    {
        const auto key = FoundLibrary::keyFile().loadFileAsString().trim();
        if (key.isEmpty())
            return U ("Kein Schlüssel: die Datei ") + FoundLibrary::keyFile().getFileName() + " fehlt im Ordner Filterlabor.";

        // --- 1. je Topf suchen und auswaehlen, was geladen werden soll ---
        std::vector<Job> jobs;
        auto known = savedSounds();
        juce::StringArray notes;
        for (int c = 0; c < found::numCategories && ! threadShouldExit(); ++c)
        {
            if (((mask >> c) & 1u) == 0u)
                continue;

            const auto& cat = found::categories[(size_t) c];
            const auto dir = FoundLibrary::categoryFolder (c);
            if (! dir.createDirectory().wasOk())
                return "Der Ordner " + dir.getFullPathName() + U (" lässt sich nicht anlegen.");

            int have = 0;
            for (const auto& f : dir.findChildFiles (juce::File::findFiles, false))
                if (isAudioFile (f))
                    ++have;
            const int wanted = batchSize (have, perCategory, batchTarget);
            if (wanted == 0)
            {
                notes.add (juce::String (cat.label) + ": Zufallsziel erreicht (" + juce::String (have) + ")");
                continue;
            }

            owner.setStatus (juce::String ("Suche: ") + cat.label);
            int status = 0;
            auto result = search (key, cat.query, 1, status);
            if (const auto problem = problemText (status, result); problem.isNotEmpty())
                return problem;

            // Mit der Sammlung wächst auch der Suchbereich.
            const int count = (int) result["count"];
            const int pages = juce::jlimit (1, 3 + have / pageSize, (count + pageSize - 1) / pageSize);
            if (const int page = 1 + random.nextInt (pages); page > 1)
            {
                result = search (key, cat.query, page, status);
                if (const auto problem = problemText (status, result); problem.isNotEmpty())
                    return problem;
            }

            juce::Array<juce::var> hits;
            if (const auto* list = result["results"].getArray())
                hits = *list;
            if (hits.isEmpty())
            {
                notes.add (juce::String (cat.label) + ": keine Treffer mit dieser Lizenz");
                continue;
            }

            // mischen, dann die ersten nehmen, die noch nicht im Ordner liegen
            for (int i = hits.size() - 1; i > 0; --i)
                hits.swap (i, random.nextInt (i + 1));

            int chosen = 0;
            for (const auto& hit : hits)
            {
                if (chosen >= wanted)
                    break;

                const auto id = hit["id"].toString();
                if (id.isEmpty() || ! id.containsOnly ("0123456789") || known.contains (id)) continue;
                const auto target = dir.getChildFile ("fs" + id + ".ogg");
                if (! hit["previews"]["preview-hq-ogg"].toString().startsWith ("https://") || target.existsAsFile())
                    continue;

                known.emplace (id, std::make_pair (target, c));
                jobs.push_back ({ c, hit, target });
                ++chosen;
            }
            if (chosen == 0)
                notes.add (juce::String (cat.label) + ": nichts Neues gefunden");
        }

        // --- 2. laden, vier Dateien gleichzeitig: freesound.org drosselt jede Verbindung auf rund 90 kB/s ---
        const int total = (int) jobs.size();
        std::atomic<int> next { 0 }, done { 0 }, added { 0 };
        std::array<std::atomic<int>, found::numCategories> perTopf {};
        juce::CriticalSection metaLock;

        auto worker = [&]
        {
            for (;;)
            {
                const int i = next.fetch_add (1);
                if (i >= total || threadShouldExit())
                    return;

                const auto& job = jobs[(size_t) i];
                if (download (job.hit["previews"]["preview-hq-ogg"].toString(), job.target))
                {
                    const juce::ScopedLock lock (metaLock);
                    const auto dir = job.target.getParentDirectory();
                    auto meta = readMeta (dir);
                    auto* entry = new juce::DynamicObject();
                    entry->setProperty ("file", job.target.getFileName());
                    entry->setProperty ("id", job.hit["id"].toString());
                    entry->setProperty ("name", job.hit["name"].toString());
                    entry->setProperty ("username", job.hit["username"].toString());
                    entry->setProperty ("license", job.hit["license"].toString());
                    entry->setProperty ("url", job.hit["url"].toString());
                    entry->setProperty ("duration", (double) job.hit["duration"]);
                    meta.add (juce::var (entry));
                    dir.getChildFile (metaName).replaceWithText (juce::JSON::toString (juce::var (meta)));
                    added.fetch_add (1);
                    perTopf[(size_t) job.category].fetch_add (1);
                    owner.requestScan();
                }
                owner.setStatus (U ("Lädt: ") + juce::String (done.fetch_add (1) + 1) + " von " + juce::String (total) + " fertig");
            }
        };

        if (total > 0 && ! threadShouldExit())
        {
            owner.setStatus (U ("Lädt: 0 von ") + juce::String (total) + " fertig");
            juce::ThreadPool pool (juce::jmin (4, total));
            for (int i = 0; i < juce::jmin (4, total); ++i)
                pool.addJob ([&worker] { worker(); });
            while (pool.getNumJobs() > 0)
                wait (100);
        }

        writeCredits();

        int categoriesDone = 0;
        for (const auto& n : perTopf)
            if (n.load() > 0)
                ++categoriesDone;

        juce::String text = threadShouldExit() ? juce::String ("Abgebrochen. ") : juce::String ("Fertig. ");
        text << added.load() << (added.load() == 1 ? U (" neuer Klang") : U (" neue Klänge")) << " in " << categoriesDone
             << (categoriesDone == 1 ? U (" Topf.") : U (" Töpfen."));
        if (added.load() < total && ! threadShouldExit())
            text << " " << (total - added.load()) << " fehlgeschlagen.";
        if (! notes.isEmpty())
            text << " " << notes.joinIntoString (", ") << ".";
        return text;
    }

    static constexpr int pageSize = 40;

    juce::var search (const juce::String& key, const juce::String& query, int page, int& status)
    {
        juce::String filter ("duration:[20 TO 120]");
        if (license == FoundLibrary::onlyCc0)
            filter << " license:\"Creative Commons 0\"";
        else if (license == FoundLibrary::cc0AndAttribution)
            filter << " license:(\"Creative Commons 0\" OR \"Attribution\")";

        const auto url = juce::URL ("https://freesound.org/apiv2/search/")
                             .withParameter ("query", query)
                             .withParameter ("filter", filter)
                             .withParameter ("fields", "id,name,username,license,duration,previews,url")
                             .withParameter ("page_size", juce::String (pageSize))
                             .withParameter ("page", juce::String (page));

        // Der Schluessel steht im Kopf der Anfrage, nicht in der Adresse
        status = 0;
        const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                 .withExtraHeaders ("Authorization: Token " + key)
                                 .withConnectionTimeoutMs (10000)
                                 .withNumRedirectsToFollow (3)
                                 .withStatusCode (&status);
        if (auto stream = url.createInputStream (options))
            return juce::JSON::parse (stream->readEntireStreamAsString());
        return {};
    }

    static juce::String problemText (int status, const juce::var& result)
    {
        if (status == 200 && result.isObject())
            return {};
        if (status == 401 || status == 403)
            return U ("Freesound nimmt den Schlüssel nicht an (HTTP ") + juce::String (status) + ").";
        if (status == 429)
            return U ("Freesound meldet: Limit erreicht (60 Anfragen je Minute, 2000 je Tag). Später noch einmal versuchen.");
        if (status == 0)
            return "Keine Verbindung zu freesound.org.";
        return "Freesound antwortet mit HTTP " + juce::String (status) + ".";
    }

    bool download (const juce::String& address, const juce::File& target)
    {
        int status = 0;
        const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                 .withConnectionTimeoutMs (10000)
                                 .withNumRedirectsToFollow (3)
                                 .withStatusCode (&status);
        auto stream = juce::URL (address).createInputStream (options);
        if (stream == nullptr || status != 200)
            return false;

        const auto part = target.withFileExtension ("part");
        part.deleteFile();
        {
            juce::FileOutputStream out (part);
            if (! out.openedOk())
                return false;

            juce::HeapBlock<char> chunk (65536);
            juce::int64 total = 0;
            while (! stream->isExhausted())
            {
                if (threadShouldExit() || total > 12 * 1024 * 1024)         // Abbruch, oder groesser als jede Vorhoerfassung von 2 min
                {
                    out.flush();
                    part.deleteFile();
                    return false;
                }
                const int n = stream->read (chunk.getData(), 65536);
                if (n <= 0)
                    break;
                out.write (chunk.getData(), (size_t) n);
                total += n;
            }
            out.flush();
            if (total < 4096)
            {
                part.deleteFile();
                return false;
            }
        }
        return part.moveFileTo (target);
    }

public:
    /** Quellen.txt: alle geladenen Klaenge mit Urheber, Lizenz und Adresse. */
    static void writeCredits()
    {
        juce::String text;
        text << U ("Fundklänge im Filterlabor, geladen von freesound.org\n")
             << U ("CC0: frei verwendbar. CC BY: der Urheber muss genannt werden. CC BY-NC: zusätzlich keine kommerzielle Nutzung.\n")
             << U ("Geladen wurde jeweils die Vorhörfassung (OGG), nicht die Originaldatei.\n");

        for (int c = 0; c < found::numCategories; ++c)
        {
            const auto dir = FoundLibrary::categoryFolder (c);
            const auto meta = readMeta (dir);
            juce::StringArray lines;
            for (const auto& m : meta)
                if (dir.getChildFile (m["file"].toString()).existsAsFile())
                    lines.add ("  \"" + m["name"].toString() + "\" von " + m["username"].toString()
                               + ", Lizenz " + FoundLibrary::licenseName (m["license"].toString()) + ", " + m["url"].toString());
            if (lines.isEmpty())
                continue;
            text << "\n" << found::categories[(size_t) c].label << "\n" << lines.joinIntoString ("\n") << "\n";
        }
        FoundLibrary::creditsFile().replaceWithText (text);
    }

    FoundLibrary& owner;
    const unsigned mask;
    const int license, perCategory;
    juce::Random random;
};

//==============================================================================
FoundLibrary::FoundLibrary (found::Mixer& m) : mixer (m) {}

FoundLibrary::~FoundLibrary()
{
    fetcher.reset();
    feeder.reset();
}

void FoundLibrary::start()
{
    if (feeder == nullptr)
    {
        feeder = std::make_unique<Feeder> (*this);
        feeder->startThread (juce::Thread::Priority::low);
    }
}

int FoundLibrary::totalCount() const noexcept
{
    int total = 0;
    for (const auto& c : counts)
        total += c.load (std::memory_order_relaxed);
    return total;
}

bool FoundLibrary::fetch (unsigned mask, int license, int perCategory, int target)
{
    if (fetching.exchange (true))
        return false;

    fetcher.reset();                                    // ein frueherer Lauf ist fertig, sein Thread wird hier abgeraeumt
    if ((mask & 0xfffu) == 0u)
    {
        setStatus ("Kein Topf angehakt.");
        fetching.store (false);
        return false;
    }

    setStatus ("Verbinde mit freesound.org");
    fetcher = std::make_unique<Fetcher> (*this, mask, license, juce::jlimit (1, 10, perCategory));
    fetcher->batchTarget = target;
    fetcher->startThread (juce::Thread::Priority::low);
    return true;
}

void FoundLibrary::cancelFetch()
{
    if (fetcher != nullptr)
        fetcher->signalThreadShouldExit();
}

juce::String FoundLibrary::status() const
{
    const juce::ScopedLock lock (textLock);
    return statusText;
}

void FoundLibrary::setStatus (const juce::String& text)
{
    const juce::ScopedLock lock (textLock);
    statusText = text;
}

FoundLibrary::Info FoundLibrary::info (int token) const
{
    const juce::ScopedLock lock (textLock);
    const auto it = playing.find (token);
    return it != playing.end() ? it->second : Info();
}

std::vector<FoundLibrary::Hit> FoundLibrary::results() const
{
    const juce::ScopedLock lock (textLock);
    return hits;
}

bool FoundLibrary::browse (int category, const juce::String& query, int license, bool online, bool favouritesOnly)
{
    if (category < 0 || category >= found::numCategories || fetching.exchange (true)) return false;
    preview.stop();
    {
        const juce::ScopedLock lock (textLock);
        hits.clear();
        ++resultVersion;
    }
    setStatus (online ? "Suche auf Freesound ..." : "Lese Bibliothek ...");
    fetcher = std::make_unique<Fetcher> (*this, 0, license, 0);
    fetcher->task = online ? Fetcher::searchOnline : Fetcher::searchLocal;
    fetcher->category = category;
    fetcher->favouritesOnly = favouritesOnly;
    fetcher->query = query.trim().substring (0, 120);
    if (! fetcher->startThread (juce::Thread::Priority::low)) fetching.store (false);
    return true;
}

bool FoundLibrary::selectHit (int index, bool save, int license)
{
    const auto list = results();
    if (index < 0 || index >= (int) list.size() || fetching.exchange (true)) return false;
    auto hit = list[(size_t) index];
    if (! hit.local && license != anyLicense && hit.info.license != "CC0"
        && (license != cc0AndAttribution || ! hit.info.license.startsWith ("CC BY ")))
    {
        setStatus (U ("Lizenzwahl geändert. Bitte suche erneut."));
        fetching.store (false);
        return false;
    }
    if (! save) preview.stop();
    setStatus (save ? "Speichere Aufnahme ..." : U ("Lade Hörprobe ..."));
    fetcher = std::make_unique<Fetcher> (*this, 0, license, 0);
    fetcher->task = save ? Fetcher::saveHit : Fetcher::listen;
    fetcher->ticket = preview.ticket();
    fetcher->selected = std::move (hit);
    if (! fetcher->startThread (juce::Thread::Priority::low)) fetching.store (false);
    return true;
}

juce::String FoundLibrary::Fetcher::browserWork()
{
    if (task == searchLocal || task == searchOnline)
    {
        std::vector<Hit> list;
        const auto dir = categoryFolder (category);
        if (task == searchLocal)
        {
            const auto meta = metadataByFile (dir);
            const auto stars = favourites (dir);
            for (const auto& file : dir.findChildFiles (juce::File::findFiles, false))
            {
                if (! isAudioFile (file)) continue;
                Hit h { { file.getFileNameWithoutExtension(), "Eigene Datei", {}, category }, file, {}, true };
                if (auto it = meta.find (file.getFileName()); it != meta.end())
                {
                    const auto& m = it->second;
                    h.meta = m;
                    h.info = { m["name"].toString(), m["username"].toString(), licenseName (m["license"].toString()), category };
                }
                h.favourite = stars.contains (file.getFileName());
                if (favouritesOnly && ! h.favourite) continue;
                if (query.isEmpty() || (h.info.name + " " + h.info.author).containsIgnoreCase (query))
                    list.push_back (std::move (h));
            }
            std::sort (list.begin(), list.end(), [] (const Hit& a, const Hit& b) { return a.info.name.compareNatural (b.info.name) < 0; });
        }
        else
        {
            const auto key = keyFile().loadFileAsString().trim();
            if (key.isEmpty()) return U ("Zum Suchen fehlt freesound.key im Filterlabor-Ordner.");
            int status = 0;
            const auto data = search (key, query.isEmpty() ? juce::String (found::categories[category].query) : query, 1, status);
            if (auto error = problemText (status, data); error.isNotEmpty()) return error;
            const auto known = savedSounds();
            if (const auto* rows = data["results"].getArray())
                for (const auto& hit : *rows)
                {
                    const auto id = hit["id"].toString();
                    if (id.isEmpty() || ! id.containsOnly ("0123456789") || ! hit["previews"]["preview-hq-ogg"].toString().startsWith ("https://")) continue;
                    const auto it = known.find (id);
                    const auto file = it == known.end() ? dir.getChildFile ("fs" + id + ".ogg") : it->second.first;
                    const int source = it == known.end() ? category : it->second.second;
                    const bool local = file.existsAsFile();
                    list.push_back ({ { hit["name"].toString(), hit["username"].toString(), licenseName (hit["license"].toString()), source },
                                      file, hit, local, local && favourites (file.getParentDirectory()).contains (file.getFileName()) });
                }
        }
        if (threadShouldExit()) return "Abgebrochen.";
        const juce::ScopedLock lock (owner.textLock);
        owner.hits = std::move (list);
        ++owner.resultVersion;
        return juce::String ((int) owner.hits.size()) + (task == searchOnline ? " Treffer auf Freesound." : " lokale Aufnahmen.");
    }

    auto file = selected.file;
    const auto dir = file.getParentDirectory();
    if (task == saveHit)
    {
        if (file.existsAsFile()) return "Bereits gespeichert.";
        if (! dir.createDirectory().wasOk()) return "Zielordner nicht erreichbar.";
        if (savedSounds().contains (selected.meta["id"].toString()))
            return U ("Bereits gespeichert. Bitte Suche aktualisieren.");
    }

    juce::TemporaryFile temp (".ogg");
    if (! file.existsAsFile())
    {
        const auto url = selected.meta["previews"]["preview-hq-ogg"].toString();
        if (selected.local || ! url.startsWith ("https://")) return "Aufnahme fehlt.";
        if (! download (url, temp.getFile())) return threadShouldExit() ? "Abgebrochen." : "OGG konnte nicht geladen werden.";
        file = temp.getFile();
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (! reader || reader->lengthInSamples <= 0 || reader->sampleRate < 8000 || reader->sampleRate > 192000)
        return "Kein lesbares Audio.";
    if (threadShouldExit()) return "Abgebrochen.";
    if (task == saveHit)
    {
        reader.reset();
        if (selected.file.existsAsFile() || ! file.copyFileTo (selected.file)) return "Speichern fehlgeschlagen.";
        auto meta = readMeta (dir);
        auto* entry = new juce::DynamicObject();
        for (auto key : { "id", "name", "username", "license", "url", "duration" }) entry->setProperty (key, selected.meta[key]);
        entry->setProperty ("file", selected.file.getFileName());
        entry->setProperty ("selected", true);
        meta.add (juce::var (entry));
        if (! dir.getChildFile (metaName).replaceWithText (juce::JSON::toString (juce::var (meta))))
        {
            selected.file.deleteFile();
            return "Quellennachweis konnte nicht gespeichert werden.";
        }
        writeCredits();
        const juce::ScopedLock lock (owner.textLock);
        for (auto& h : owner.hits) if (h.file == selected.file) h.local = true;
        ++owner.resultVersion;
        return juce::String ("Gespeichert in ") + found::categories[selected.info.category].label + ".";
    }

    const int n = (int) std::min (reader->lengthInSamples, (juce::int64) (15.0 * reader->sampleRate));
    const int channels = reader->numChannels > 1 ? 2 : 1;
    juce::AudioBuffer<float> data (channels, n);
    if (! reader->read (&data, 0, n, 0, true, channels == 2)) return "Lesefehler.";
    const float peak = data.getMagnitude (0, n);
    if (! std::isfinite (peak) || peak < 0.00001f) return "Die Aufnahme beginnt mit Stille.";
    auto sample = std::make_unique<found::Sample>();
    sample->sampleRate = reader->sampleRate;
    sample->gain = std::min (0.32f / peak, 0.075f / std::max (0.0025f, data.getRMSLevel (0, 0, n)));
    sample->left.assign (data.getReadPointer (0), data.getReadPointer (0) + n);
    if (channels == 2) sample->right.assign (data.getReadPointer (1), data.getReadPointer (1) + n);
    if (ticket != owner.preview.ticket() || threadShouldExit()) return "Vorschau beendet.";
    owner.preview.offer (std::move (sample), ticket);
    return U ("Hörprobe · ") + selected.info.name;
}

FoundLibrary::Selection FoundLibrary::selection (int slot) const
{
    const juce::ScopedLock lock (textLock);
    return choices[slot];
}

void FoundLibrary::assign (int slot, Info info, int token)
{
    const juce::ScopedLock lock (textLock);
    ++imports[slot].serial;
    imports[slot].file = juce::File();
    choices[slot] = { std::move (info), false };
    mixer.commands[slot].store (token > 0 ? token : ++nextToken);
}

void FoundLibrary::automatic (int slot, bool empty)
{
    const juce::ScopedLock lock (textLock);
    ++imports[slot].serial;
    imports[slot].file = juce::File();
    choices[slot] = { {}, empty };
    mixer.commands[slot].store (empty ? -1 : -1 - ++nextToken);
}

void FoundLibrary::importFile (int slot, const juce::File& file, int category)
{
    if (! isAudioFile (file)) return;
    const juce::ScopedLock lock (textLock);
    imports[slot] = { file, category, imports[slot].serial + 1 };
    statusText = U ("Import läuft …");
}

bool FoundLibrary::setFavourite (const juce::File& file, bool enabled)
{
    const auto dir = file.getParentDirectory();
    bool known = false;
    for (int c = 0; c < found::numCategories; ++c) known |= dir == categoryFolder (c);
    if (! known || dir.isSymbolicLink() || ! isAudioFile (file) || (enabled && ! file.existsAsFile())) return false;
    auto stars = favourites (dir);
    if (enabled) stars.insert (file.getFileName());
    else if (! stars.erase (file.getFileName())) return true;
    juce::Array<juce::var> names;
    for (const auto& name : stars) names.add (name);
    if (! favouriteList (dir).replaceWithText (juce::JSON::toString (juce::var (names))))
    {
        setStatus ("Favoriten konnten nicht gespeichert werden.");
        return false;
    }
    const juce::ScopedLock lock (textLock);
    for (auto& h : hits) if (h.file == file) h.favourite = enabled;
    ++resultVersion;
    requestScan();
    return true;
}

bool FoundLibrary::trash (const juce::File& file)
{
    if (busy() || ! isAudioFile (file) || ! file.existsAsFile()) return false;
    const auto dir = file.getParentDirectory();
    bool known = false;
    for (int c = 0; c < found::numCategories; ++c) known |= dir == categoryFolder (c);
    if (! known || dir.isSymbolicLink() || file.isSymbolicLink() || ! file.moveToTrash()) return false;
    preview.stop();
    setFavourite (file, false);
    auto meta = readMeta (dir);
    const int size = meta.size();
    meta.removeIf ([&] (const juce::var& v) { return v["file"].toString() == file.getFileName(); });
    if (size != meta.size())
    {
        dir.getChildFile (metaName).replaceWithText (juce::JSON::toString (juce::var (meta)));
        Fetcher::writeCredits();
    }
    const juce::ScopedLock lock (textLock);
    for (int i = 0; i < 3; ++i)
    {
        if (choices[i].fixed.file == file) automatic (i, true);
        else if (! choices[i].empty && choices[i].fixed.category < 0 && info (mixer.tokenNow[i].load()).file == file) automatic (i);
    }
    for (auto& h : hits) if (h.file == file) h.local = false;
    ++resultVersion;
    ++localRevision;
    requestScan();
    statusText = "In den Papierkorb verschoben.";
    return true;
}

void FoundLibrary::saveSlots (juce::XmlElement& xml) const
{
    const juce::ScopedLock lock (textLock);
    for (int i = 0; i < 3; ++i)
    {
        auto key = "audioSlot" + juce::String (i);
        const auto& choice = choices[i];
        const auto& f = choice.fixed;
        xml.setAttribute (key + "Name", f.name);
        xml.setAttribute (key + "Author", f.author);
        xml.setAttribute (key + "License", f.license);
        xml.setAttribute (key, choice.empty ? "-" : f.category < 0 ? juce::String()
                           : juce::String (f.category) + "/" + f.file.getFileName());
    }
}

void FoundLibrary::restoreSlots (const juce::XmlElement* xml)
{
    const juce::ScopedLock stateLock (textLock);
    importReady.store (false);
    for (int i = 0; i < 3; ++i)
    {
        const auto value = xml ? xml->getStringAttribute ("audioSlot" + juce::String (i)) : juce::String();
        const int c = value.getIntValue();
        const auto name = value.fromFirstOccurrenceOf ("/", false, false);
        if (c >= 0 && c < found::numCategories && value == juce::String (c) + "/" + name
            && name.isNotEmpty() && ! name.containsAnyOf ("/\\") && isAudioFile (categoryFolder (c).getChildFile (name)))
        {
            const auto file = categoryFolder (c).getChildFile (name);
            const auto key = "audioSlot" + juce::String (i);
            assign (i, { xml->getStringAttribute (key + "Name", file.getFileNameWithoutExtension()),
                         xml->getStringAttribute (key + "Author"), xml->getStringAttribute (key + "License"), c, file });
        }
        else
        {
            if (value == "-" || mixer.commands[i].load() != 0 || imports[i].serial != 0)
                automatic (i, value == "-");
        }
    }
}
