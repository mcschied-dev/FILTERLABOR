#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
#include "BachFugues.h"

/**
    Eigene Fuge aus einer MIDI-Datei. Reines C++ ohne JUCE: das Lesen der Datei liegt im Processor,
    hier wird aus einer Liste von Noten dieselbe Form wie bei den eingebauten Themen (bach::Fugue).

    Melodie: der hoechste klingende Ton, also bei mehreren Stimmen die Oberstimme. Gewechselt wird nur, wenn ein
    Ton neu einsetzt: setzt die Oberstimme ab oder pausiert sie, bleibt ihr letzter Ton liegen (wie bei den
    eingebauten Themen, wo Pausen dem Ton davor zugeschlagen sind). Erst nach zwei Vierteln ohne neuen Einsatz
    geht die Melodie auf die naechste Stimme darunter ueber.
    Akkorde: je Viertel der Akkord, der zu den klingenden Toenen am besten passt, mit dem tiefsten Ton als Bass.
    Tonart: aus der Verteilung der Tonhoehen geschaetzt (Profile nach Krumhansl und Kessler). Alles wird relativ
    zu dieser Tonart abgelegt, die Datei laeuft dann in der Tonart des gewaehlten Grundtons.

    Das sind Schaetzungen: eine falsch erkannte Tonart verschiebt nur die Lage (das Stueck bleibt in sich richtig),
    und bei zwei Stimmen ist ein Akkord oft mehrdeutig.
*/
namespace bach
{
    inline constexpr int userChoice     = numFugues + 1;     // Wert des Parameters droneFugue fuer die eigene Datei
    inline constexpr int unitsPerBeat   = 24;                // Einheiten je Viertel (Zweiunddreissigstel = 3, Achteltriole = 8)
    inline constexpr int maxUserEntries = 4096;              // mehr Toene oder Akkorde nimmt eine eigene Fuge nicht auf

    struct MidiNote { double start = 0.0, end = 0.0; int pitch = 60; };     // Zeiten in Vierteln

    struct UserFugue
    {
        UserFugue()     { alive.fetch_add (1, std::memory_order_relaxed); }
        ~UserFugue()    { alive.fetch_sub (1, std::memory_order_relaxed); }
        UserFugue (const UserFugue&) = delete;
        UserFugue& operator= (const UserFugue&) = delete;

        std::string name;
        std::vector<Note> melody;
        std::vector<Chord> chords;
        int total = 0;              // Laenge in Einheiten
        int tonic = 0;              // erkannter Grundton der Tonart, 0 = C
        bool minor = false;
        int beatsMilli = 0;         // Laenge in Tausendstel Vierteln
        int sourceNotes = 0;        // Noten in der Datei
        bool truncated = false;     // die Datei war laenger als maxUserEntries

        bool empty() const noexcept     { return melody.empty() || chords.empty() || total <= 0; }
        Fugue view() const noexcept     { return { name.c_str(), melody.data(), (int) melody.size(), chords.data(), (int) chords.size(), total }; }

        inline static std::atomic<int> alive { 0 };     // Zaehler fuer Tests: am Ende muss alles wieder geloescht sein
    };

    namespace detail
    {
        inline constexpr int chordSets[6][4] = {
            { 0, 4, 7, -1 }, { 0, 3, 7, -1 }, { 0, 3, 6, -1 }, { 0, 4, 7, 10 }, { 0, 3, 7, 10 }, { 0, 3, 6, 9 } };

        /** Tonart aus den Gewichten der zwoelf Tonhoehen. */
        inline void detectKey (const double weight[12], int& tonic, bool& minor) noexcept
        {
            static constexpr double major[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
            static constexpr double minorP[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

            double mean = 0.0;
            for (int i = 0; i < 12; ++i)
                mean += weight[i] / 12.0;

            double best = -2.0;
            tonic = 0;
            minor = false;
            for (int mode = 0; mode < 2; ++mode)
            {
                const double* profile = mode == 0 ? major : minorP;
                double profileMean = 0.0;
                for (int i = 0; i < 12; ++i)
                    profileMean += profile[i] / 12.0;

                for (int t = 0; t < 12; ++t)
                {
                    double xy = 0.0, xx = 0.0, yy = 0.0;
                    for (int i = 0; i < 12; ++i)
                    {
                        const double x = weight[(t + i) % 12] - mean, y = profile[i] - profileMean;
                        xy += x * y;
                        xx += x * x;
                        yy += y * y;
                    }
                    const double r = xx > 0.0 ? xy / std::sqrt (xx * yy) : 0.0;
                    if (r > best)
                    {
                        best = r;
                        tonic = t;
                        minor = mode == 1;
                    }
                }
            }
        }

        template <typename Entry>
        void appendSplit (std::vector<Entry>& list, Entry entry, int length)
        {
            while (length > 0)
            {
                const int part = std::min (length, 255);
                entry.length = (uint8_t) part;
                list.push_back (entry);
                length -= part;
            }
        }

        /** Kuerzt eine Liste auf eine Gesamtlaenge in Einheiten. */
        template <typename Entry>
        void trimTo (std::vector<Entry>& list, int total)
        {
            int sum = 0;
            for (size_t i = 0; i < list.size(); ++i)
            {
                if (sum + (int) list[i].length >= total)
                {
                    list[i].length = (uint8_t) (total - sum);
                    list.resize (list[i].length > 0 ? i + 1 : i);
                    return;
                }
                sum += list[i].length;
            }
        }

        template <typename Entry>
        int sumOf (const std::vector<Entry>& list)
        {
            int sum = 0;
            for (const auto& e : list)
                sum += e.length;
            return sum;
        }
    }

    /** Baut aus Noten eine Fuge. Liefert nullptr, wenn nichts Brauchbares darin ist. Der Aufrufer loescht. */
    inline UserFugue* fromNotes (std::vector<MidiNote> notes, const std::string& name)
    {
        notes.erase (std::remove_if (notes.begin(), notes.end(), [] (const MidiNote& n)
                     {
                         return ! std::isfinite (n.start) || ! std::isfinite (n.end) || n.end <= n.start || n.pitch < 0 || n.pitch > 127;
                     }), notes.end());
        if (notes.empty())
            return nullptr;

        double first = notes[0].start;
        for (const auto& n : notes)
            first = std::min (first, n.start);

        // auf das Raster legen, der erste Ton beginnt bei 0
        struct Quantised { int start, end, pitch; };
        const int maxUnits = unitsPerBeat * 20000;
        std::vector<Quantised> quantised;
        quantised.reserve (notes.size());
        int total = 0;
        for (const auto& n : notes)
        {
            const double s = (n.start - first) * unitsPerBeat, e = (n.end - first) * unitsPerBeat;
            if (s >= (double) maxUnits)
                continue;
            const int start = (int) std::lround (s);
            if (start >= maxUnits)
                continue;                   // aufgerundet genau auf der Grenze: kein gueltiger Platz mehr
            const int end = std::min (maxUnits, std::max (start + 1, (int) std::lround (std::min (e, (double) maxUnits))));
            quantised.push_back ({ start, end, n.pitch });
            total = std::max (total, end);
        }
        if (quantised.empty() || total <= 0)
            return nullptr;

        // hoechster und tiefster klingender Ton je Einheit, Gewichte der Tonhoehen fuer die Tonart
        std::vector<int> top ((size_t) total, -1), low ((size_t) total, 128), onset ((size_t) total, -1);
        double weight[12] = {};
        // Ein Durchlauf entlang der Zeit statt je Ton ueber seine ganze Laenge: die Arbeit haengt an der Zahl der
        // Toene plus der Laenge, nicht an ihrem Produkt. Eine Datei mit sehr vielen sehr langen Toenen hielt den
        // Aufrufer (die Oberflaeche) sonst minutenlang auf.
        std::vector<std::pair<int, int>> begins, ends;      // (Einheit, Tonhoehe)
        begins.reserve (quantised.size());
        ends.reserve (quantised.size());
        for (const auto& q : quantised)
        {
            weight[q.pitch % 12] += (double) (q.end - q.start);
            onset[(size_t) q.start] = std::max (onset[(size_t) q.start], q.pitch);
            begins.emplace_back (q.start, q.pitch);
            ends.emplace_back (q.end, q.pitch);
        }
        std::sort (begins.begin(), begins.end());
        std::sort (ends.begin(), ends.end());
        {
            int sounding[128] = {};
            size_t nextBegin = 0, nextEnd = 0;
            int highest = -1, lowest = 128;
            for (int u = 0; u < total; ++u)
            {
                bool changed = false;
                for (; nextEnd < ends.size() && ends[nextEnd].first == u; ++nextEnd, changed = true)
                    --sounding[ends[nextEnd].second];
                for (; nextBegin < begins.size() && begins[nextBegin].first == u; ++nextBegin, changed = true)
                    ++sounding[begins[nextBegin].second];
                if (changed)
                {
                    highest = -1;
                    lowest = 128;
                    for (int pitch = 0; pitch < 128; ++pitch)
                        if (sounding[pitch] > 0)
                        {
                            if (lowest == 128)
                                lowest = pitch;
                            highest = pitch;
                        }
                }
                top[(size_t) u] = highest;
                low[(size_t) u] = lowest;
            }
        }

        auto* fugue = new UserFugue();
        fugue->name = name;
        fugue->sourceNotes = (int) notes.size();
        detail::detectKey (weight, fugue->tonic, fugue->minor);

        // --- Melodie: Oberstimme, Pausen gehoeren zum Ton davor ---
        struct Run { int pitch, length; };
        std::vector<Run> runs;
        int held = 60;
        for (int u = 0; u < total; ++u)
            if (top[(size_t) u] >= 0)
            {
                held = top[(size_t) u];
                break;
            }
        const int patience = 2 * unitsPerBeat;
        int waited = 0;
        for (int u = 0; u < total; ++u)
        {
            const int now = top[(size_t) u];
            if (now >= held || now < 0)
            {
                held = std::max (held, now);        // ein hoeherer Ton setzt ein, derselbe klingt weiter, oder es ist Pause
                waited = 0;
            }
            else if (onset[(size_t) u] == now || ++waited > patience)
            {
                held = now;                         // darunter setzt ein Ton neu ein, oder die Oberstimme schweigt schon lange
                waited = 0;
            }
            if (! runs.empty() && runs.back().pitch == held)
                ++runs.back().length;
            else
                runs.push_back ({ held, 1 });
        }

        auto mergeEqual = [] (std::vector<Run>& list)
        {
            std::vector<Run> merged;
            for (const auto& r : list)
            {
                if (! merged.empty() && merged.back().pitch == r.pitch)
                    merged.back().length += r.length;
                else
                    merged.push_back (r);
            }
            list.swap (merged);
        };

        // Was dann noch an Splittern bleibt (kuerzer als ein Zweiunddreissigstel, tiefer als beide Nachbarn), gehoert zum Ton davor.
        for (size_t i = 1; i + 1 < runs.size(); ++i)
            if (runs[i].length < 3 && runs[i].pitch < runs[i - 1].pitch && runs[i].pitch < runs[i + 1].pitch)
                runs[i].pitch = runs[i - 1].pitch;
        mergeEqual (runs);

        // Lage: der Grundton der Tonart knapp unter die Mitte der Melodie, Ausreisser um Oktaven zurueckholen
        std::vector<std::pair<int, int>> byPitch;
        for (const auto& r : runs)
            byPitch.push_back ({ r.pitch, r.length });
        std::sort (byPitch.begin(), byPitch.end());
        int median = byPitch[0].first, seen = 0;
        for (const auto& p : byPitch)
        {
            seen += p.second;
            if (2 * seen >= total)
            {
                median = p.first;
                break;
            }
        }
        const int anchor = median + 2;
        const int tonicPitch = anchor - pitchClass (anchor - fugue->tonic);
        for (auto& r : runs)
        {
            int rel = r.pitch - tonicPitch;
            while (rel > 19)  rel -= 12;
            while (rel < -12) rel += 12;
            r.pitch = rel;
        }
        mergeEqual (runs);
        for (const auto& r : runs)
            detail::appendSplit (fugue->melody, Note { (int8_t) r.pitch, 0 }, r.length);

        // --- Akkorde: je Viertel der Akkord, der zu den klingenden Toenen passt ---
        const int numBeats = (total + unitsPerBeat - 1) / unitsPerBeat;
        std::vector<std::array<double, 12>> perBeat ((size_t) numBeats);
        for (auto& b : perBeat)
            b.fill (0.0);
        // Angeschnittene Viertel am Anfang und Ende eines Tons einzeln, die vollen dazwischen ueber eine
        // Differenzenliste (gleicher Grund wie oben: ein langer Ton kostet sonst einen Schritt je Viertel).
        // Alle Werte sind ganze Zahlen, die Summen bleiben also unabhaengig von der Reihenfolge genau.
        std::vector<std::array<int, 12>> whole ((size_t) numBeats + 1);
        for (auto& b : whole)
            b.fill (0);
        for (const auto& q : quantised)
        {
            const int firstBeat = q.start / unitsPerBeat, lastBeat = (q.end - 1) / unitsPerBeat;
            const auto pc = (size_t) (q.pitch % 12);
            if (firstBeat == lastBeat)
            {
                perBeat[(size_t) firstBeat][pc] += (double) (q.end - q.start);
                continue;
            }
            perBeat[(size_t) firstBeat][pc] += (double) ((firstBeat + 1) * unitsPerBeat - q.start);
            perBeat[(size_t) lastBeat][pc] += (double) (q.end - lastBeat * unitsPerBeat);
            ++whole[(size_t) firstBeat + 1][pc];
            --whole[(size_t) lastBeat][pc];
        }
        {
            std::array<int, 12> running {};
            for (int b = 0; b < numBeats; ++b)
                for (size_t pc = 0; pc < 12; ++pc)
                {
                    running[pc] += whole[(size_t) b][pc];
                    perBeat[(size_t) b][pc] += (double) (running[pc] * unitsPerBeat);
                }
        }

        const unsigned scale = fugue->minor ? 0xDADu /* 0 2 3 5 7 8 10 11 */ : 0xAB5u /* 0 2 4 5 7 9 11 */;
        struct Harmony { int root, quality, bass; bool operator== (const Harmony& o) const { return root == o.root && quality == o.quality && bass == o.bass; } };
        Harmony previous { fugue->tonic, fugue->minor ? (int) Moll : (int) Dur, fugue->tonic };
        std::vector<std::pair<Harmony, int>> harmonies;

        for (int b = 0; b < numBeats; ++b)
        {
            const auto& w = perBeat[(size_t) b];
            double sum = 0.0;
            for (double v : w)
                sum += v;

            Harmony chosen = previous;
            if (sum > 0.0)
            {
                // Bass: die Tonhoehe, die in diesem Viertel am laengsten unten liegt
                int bassCount[12] = {};
                for (int u = b * unitsPerBeat; u < std::min (total, (b + 1) * unitsPerBeat); ++u)
                    if (low[(size_t) u] < 128)
                        ++bassCount[low[(size_t) u] % 12];
                int bass = 0;
                for (int pc = 1; pc < 12; ++pc)
                    if (bassCount[pc] > bassCount[bass])
                        bass = pc;

                double bestScore = -1.0e9;
                for (int root = 0; root < 12; ++root)
                    for (int quality = 0; quality < 6; ++quality)
                    {
                        double inside = 0.0;
                        int missing = 0, size = 0, diatonic = 0;
                        for (int t : detail::chordSets[quality])
                            if (t >= 0)
                            {
                                const int pc = (root + t) % 12;
                                inside += w[(size_t) pc];
                                missing += w[(size_t) pc] <= 0.0 ? 1 : 0;
                                diatonic += (scale >> pitchClass (pc - fugue->tonic)) & 1u ? 1 : 0;
                                ++size;
                            }
                        if (quality >= Dom7 && w[(size_t) ((root + detail::chordSets[quality][3]) % 12)] <= 0.0)
                            continue;                               // ein Septakkord braucht seine Septime

                        const Harmony candidate { root, quality, bass };
                        double score = inside - (sum - inside)
                                     - 0.12 * sum * missing
                                     + (root == bass ? 0.20 * sum : 0.0)
                                     + (candidate.root == previous.root && candidate.quality == previous.quality ? 0.10 * sum : 0.0)
                                     + 0.06 * sum * (double) diatonic / (double) size
                                     - (quality >= Dom7 ? 0.05 * sum : 0.0)
                                     - (quality == Vermindert ? 0.03 * sum : 0.0);
                        if (score > bestScore)
                        {
                            bestScore = score;
                            chosen = candidate;
                        }
                    }

                // ein Bass, der nicht zum Akkord gehoert (Durchgang), wird zum Grundton
                unsigned mask = 0;
                for (int t : detail::chordSets[chosen.quality])
                    if (t >= 0)
                        mask |= 1u << ((chosen.root + t) % 12);
                if ((mask & (1u << chosen.bass)) == 0u)
                    chosen.bass = chosen.root;
            }

            const int length = std::min (total, (b + 1) * unitsPerBeat) - b * unitsPerBeat;
            if (! harmonies.empty() && harmonies.back().first == chosen)
                harmonies.back().second += length;
            else
                harmonies.push_back ({ chosen, length });
            previous = chosen;
        }
        for (const auto& h : harmonies)
            detail::appendSplit (fugue->chords, Chord { 0, (uint8_t) pitchClass (h.first.root - fugue->tonic), (uint8_t) h.first.quality,
                                                         (uint8_t) pitchClass (h.first.bass - fugue->tonic) }, h.second);

        // --- zu lange Dateien am Ende kappen, beide Listen bleiben gleich lang ---
        if ((int) fugue->melody.size() > maxUserEntries)
        {
            fugue->melody.resize ((size_t) maxUserEntries);
            fugue->truncated = true;
        }
        if ((int) fugue->chords.size() > maxUserEntries)
        {
            fugue->chords.resize ((size_t) maxUserEntries);
            fugue->truncated = true;
        }
        fugue->total = std::min (detail::sumOf (fugue->melody), detail::sumOf (fugue->chords));
        detail::trimTo (fugue->melody, fugue->total);
        detail::trimTo (fugue->chords, fugue->total);
        fugue->beatsMilli = (int) std::lround (1000.0 * (double) fugue->total / unitsPerBeat);

        if (fugue->empty())
        {
            delete fugue;
            return nullptr;
        }
        return fugue;
    }

    /** Die Fuge als Text, fuer den Zustand des Plugins (der Name steht daneben). */
    inline std::string encode (const UserFugue& f)
    {
        std::string text = "1," + std::to_string (f.tonic) + "," + std::to_string (f.minor ? 1 : 0) + "," + std::to_string (f.beatsMilli) + ","
                         + std::to_string (f.sourceNotes) + "," + std::to_string (f.truncated ? 1 : 0) + "," + std::to_string (f.melody.size());
        for (const auto& n : f.melody)
            text += "," + std::to_string ((int) n.semitones) + "," + std::to_string ((int) n.length);
        text += "," + std::to_string (f.chords.size());
        for (const auto& c : f.chords)
            text += "," + std::to_string ((int) c.length) + "," + std::to_string ((int) c.root) + "," + std::to_string ((int) c.quality) + "," + std::to_string ((int) c.bass);
        return text;
    }

    /** Liest den Text wieder ein. Liefert nullptr, wenn er nicht stimmig ist. Der Aufrufer loescht. */
    inline UserFugue* decode (const std::string& text, const std::string& name)
    {
        std::vector<long> values;
        const char* p = text.c_str();
        while (*p != 0)
        {
            char* end = nullptr;
            const long v = std::strtol (p, &end, 10);
            if (end == p)
                return nullptr;
            values.push_back (v);
            p = end;
            if (*p == ',')
                ++p;
            else if (*p != 0)
                return nullptr;
            if (values.size() > (size_t) (16 + 6 * maxUserEntries))
                return nullptr;
        }

        size_t at = 0;
        auto next = [&] (long lo, long hi, bool& ok) -> long
        {
            if (at >= values.size() || values[at] < lo || values[at] > hi)
            {
                ok = false;
                return lo;
            }
            return values[at++];
        };

        bool ok = true;
        if (next (1, 1, ok) != 1 || ! ok)
            return nullptr;

        auto* f = new UserFugue();
        f->name = name;
        f->tonic = (int) next (0, 11, ok);
        f->minor = next (0, 1, ok) == 1;
        f->beatsMilli = (int) next (1, 2000000000L, ok);
        f->sourceNotes = (int) next (0, 2000000000L, ok);
        f->truncated = next (0, 1, ok) == 1;

        const long numNotes = next (1, maxUserEntries, ok);
        for (long i = 0; ok && i < numNotes; ++i)
        {
            const long semitones = next (-24, 36, ok), length = next (1, 255, ok);
            f->melody.push_back ({ (int8_t) semitones, (uint8_t) length });
        }
        const long numChords = next (1, maxUserEntries, ok);
        for (long i = 0; ok && i < numChords; ++i)
        {
            const long length = next (1, 255, ok), root = next (0, 11, ok), quality = next (0, 5, ok), bass = next (0, 11, ok);
            f->chords.push_back ({ (uint8_t) length, (uint8_t) root, (uint8_t) quality, (uint8_t) bass });
        }

        f->total = detail::sumOf (f->melody);
        if (! ok || at != values.size() || f->total != detail::sumOf (f->chords) || f->empty())
        {
            delete f;
            return nullptr;
        }
        return f;
    }

    /** "D-Moll", "C-Dur": die Namen der Toene wie auf den Tasten fuer den Grundton. */
    inline std::string keyName (const UserFugue& f)
    {
        static constexpr const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return std::string (names[f.tonic % 12]) + (f.minor ? "-Moll" : "-Dur");
    }
}
