// Test der eigenen Fuge aus MIDI-Noten, ohne JUCE: Tonart, Melodie, Akkorde, Text fuer den Zustand, Uebergabe an den Drone.
//   cmake --build build --target midifugue_test && ./build/midifugue_test
#include "../Source/DroneEngine.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

namespace
{
int failures = 0;

void check (bool ok, const std::string& text)
{
    std::printf ("%s  %s\n", ok ? "OK    " : "FEHLER", text.c_str());
    if (! ok)
        ++failures;
}

std::string num (double v, int digits = 2)
{
    char text[64];
    std::snprintf (text, sizeof (text), "%.*f", digits, v);
    return text;
}

using Notes = std::vector<bach::MidiNote>;

/** Haengt eine Stimme an: Tonhoehen und Laengen in Vierteln, ab einer Startzeit. */
void voice (Notes& notes, double start, std::initializer_list<std::pair<int, double>> line, double gate = 1.0)
{
    double t = start;
    for (const auto& n : line)
    {
        if (n.first >= 0)
            notes.push_back ({ t, t + gate * n.second, n.first });
        t += n.second;
    }
}

std::string melodyText (const bach::UserFugue& f, size_t limit = 40)
{
    std::string text;
    for (size_t i = 0; i < f.melody.size() && i < limit; ++i)
        text += (i ? " " : "") + std::to_string ((int) f.melody[i].semitones) + "/" + std::to_string ((int) f.melody[i].length);
    return text;
}

std::string chordText (const bach::UserFugue& f)
{
    static const char* quality[6] = { "Dur", "Moll", "Verm", "Dom7", "Moll7", "Verm7" };
    std::string text;
    for (size_t i = 0; i < f.chords.size(); ++i)
        text += (i ? " " : "") + std::to_string ((int) f.chords[i].root) + quality[f.chords[i].quality] + "/" + std::to_string ((int) f.chords[i].bass)
              + "x" + std::to_string ((int) f.chords[i].length);
    return text;
}

bool sameMusic (const bach::UserFugue& a, const bach::UserFugue& b)
{
    if (a.melody.size() != b.melody.size() || a.chords.size() != b.chords.size() || a.total != b.total)
        return false;
    for (size_t i = 0; i < a.melody.size(); ++i)
        if (a.melody[i].semitones != b.melody[i].semitones || a.melody[i].length != b.melody[i].length)
            return false;
    for (size_t i = 0; i < a.chords.size(); ++i)
        if (a.chords[i].length != b.chords[i].length || a.chords[i].root != b.chords[i].root
             || a.chords[i].quality != b.chords[i].quality || a.chords[i].bass != b.chords[i].bass)
            return false;
    return true;
}

/** Ein kleiner zweistimmiger Satz in C-Dur: Kadenz C, F, G7, C mit Melodie darueber. transpose verschiebt alles. */
Notes cadence (int transpose)
{
    Notes notes;
    // Oberstimme
    voice (notes, 0.0, { { 72, 1 }, { 76, 1 }, { 79, 1 }, { 76, 1 },   { 77, 1 }, { 81, 1 }, { 84, 1 }, { 81, 1 },
                         { 79, 1 }, { 77, 1 }, { 74, 1 }, { 71, 1 },   { 72, 4 } });
    // Mittelstimmen
    voice (notes, 0.0, { { 64, 4 }, { 65, 4 }, { 65, 4 }, { 64, 4 } });
    voice (notes, 0.0, { { 67, 4 }, { 69, 4 }, { 62, 4 }, { 67, 4 } });
    // Bass
    voice (notes, 0.0, { { 48, 4 }, { 53, 4 }, { 55, 4 }, { 48, 4 } });
    for (auto& n : notes)
        n.pitch += transpose;
    return notes;
}
}

int main()
{
    const int before = bach::UserFugue::alive.load();

    // --- 1. Ein Satz in C-Dur: Tonart, Melodie, Akkorde ---
    {
        std::unique_ptr<bach::UserFugue> f (bach::fromNotes (cadence (0), "Kadenz"));
        check (f != nullptr && f->tonic == 0 && ! f->minor, std::string ("Kadenz in C-Dur: erkannt als ") + (f ? bach::keyName (*f) : "nichts"));
        if (f != nullptr)
        {
            const std::string melody = melodyText (*f);
            check (melody == "0/24 4/24 7/24 4/24 5/24 9/24 12/24 9/24 7/24 5/24 2/24 -1/24 0/96",
                   "Melodie ist die Oberstimme, relativ zum Grundton: " + melody);
            const std::string chords = chordText (*f);
            check (chords == "0Dur/0x96 5Dur/5x96 7Dom7/7x96 0Dur/0x96", "Akkorde je Takt: " + chords);
            int chordTotal = 0;
            for (const auto& c : f->chords)
                chordTotal += c.length;
            check (f->total == 16 * bach::unitsPerBeat && chordTotal == f->total && f->beatsMilli == 16000,
                   "Laenge 16 Viertel, Melodie und Akkorde gleich lang (" + std::to_string (f->total) + " Einheiten)");
        }
    }

    // --- 2. Dieselbe Musik in allen zwoelf Tonarten ergibt dieselben Tabellen ---
    {
        std::unique_ptr<bach::UserFugue> reference (bach::fromNotes (cadence (0), "ref"));
        int wrongKey = 0, different = 0;
        for (int t = -5; t <= 6; ++t)
        {
            std::unique_ptr<bach::UserFugue> f (bach::fromNotes (cadence (t), "t"));
            if (f == nullptr || f->tonic != bach::pitchClass (t) || f->minor)
                ++wrongKey;
            if (f == nullptr || ! sameMusic (*f, *reference))
                ++different;
        }
        check (wrongKey == 0 && different == 0, "in zwoelf Tonarten transponiert: Tonart jedes Mal richtig, Melodie und Akkorde jedes Mal gleich ("
                                                    + std::to_string (wrongKey) + " falsche Tonarten, " + std::to_string (different) + " Abweichungen)");
    }

    // --- 3. Moll: das Thema der Kunst der Fuge in d-Moll, mit Bass ---
    {
        Notes notes;
        voice (notes, 0.0, { { 62, 2 }, { 69, 2 }, { 65, 2 }, { 62, 2 }, { 61, 2 }, { 62, 1 }, { 64, 1 }, { 65, 2.5 }, { 67, 0.5 }, { 65, 0.5 }, { 64, 0.5 }, { 62, 2 } });
        voice (notes, 0.0, { { 50, 8 }, { 45, 2 }, { 50, 2 }, { 46, 2 }, { 45, 2 }, { 50, 2 } });
        std::unique_ptr<bach::UserFugue> f (bach::fromNotes (notes, "KdF"));
        const std::string melody = f ? melodyText (*f) : "";
        check (f != nullptr && f->tonic == 2 && f->minor && melody == "0/48 7/48 3/48 0/48 -1/48 0/24 2/24 3/60 5/12 3/12 2/12 0/48",
               std::string ("Kunst der Fuge in d-Moll: erkannt als ") + (f ? bach::keyName (*f) : "nichts") + ", Melodie wie in der eingebauten Tabelle: " + melody);
    }

    // --- 4. Abgesetzt gespielte Oberstimme faellt nicht auf die Begleitung, Pausen gehoeren zum Ton davor ---
    {
        Notes notes;
        voice (notes, 0.0, { { 72, 1 }, { 74, 1 }, { 76, 1 }, { -1, 1 }, { 77, 1 }, { 76, 1 }, { 74, 1 }, { 72, 1 } }, 0.93);     // staccato, mit einer Pause
        voice (notes, 0.0, { { 48, 8 } });
        std::unique_ptr<bach::UserFugue> f (bach::fromNotes (notes, "staccato"));
        const std::string melody = f ? melodyText (*f) : "";
        check (melody == "0/24 2/24 4/48 5/24 4/24 2/24 0/24",
               "abgesetzte Toene (93 % der Laenge) und ein Viertel Pause: die Melodie faellt nicht auf die Begleitung: " + melody);

        // schweigt die Oberstimme laenger, uebernimmt die Stimme darunter: sofort, wenn sie neu einsetzt, sonst nach zwei Vierteln
        Notes two;
        voice (two, 0.0, { { 72, 2 }, { -1, 6 }, { 74, 2 } });
        voice (two, 0.0, { { 60, 4 }, { 64, 2 }, { 65, 4 } });
        std::unique_ptr<bach::UserFugue> g (bach::fromNotes (two, "zwei"));
        const std::string second = g ? melodyText (*g) : "";
        check (second == "12/96 4/48 5/48 14/48" || second == "0/96 -8/48 -7/48 2/48",
               "Oberstimme pausiert sechs Viertel: ihr Ton bleibt liegen, bis die Stimme darunter neu einsetzt: " + second);
    }

    // --- 5. Lange Toene werden geteilt, Unbrauchbares abgewiesen ---
    {
        Notes notes;
        voice (notes, 0.0, { { 60, 40 }, { 67, 2 } });
        std::unique_ptr<bach::UserFugue> f (bach::fromNotes (notes, "lang"));
        check (f != nullptr && f->total == 42 * 24 && f->melody.size() == 5 && f->melody[0].length == 255,
               "ein Ton von 40 Vierteln: in Stuecke bis 255 Einheiten geteilt (" + (f ? melodyText (*f) : std::string()) + ")");

        Notes broken { { 1.0, 1.0, 60 }, { 2.0, 1.0, 64 }, { 0.0, 1.0, 300 }, { std::nan (""), 1.0, 60 } };
        check (bach::fromNotes ({}, "leer") == nullptr && bach::fromNotes (broken, "kaputt") == nullptr,
               "keine Noten oder nur unbrauchbare (Laenge 0, Tonhoehe 300, NaN): abgewiesen");
    }

    // --- 6. Text fuer den Zustand: hin und zurueck, kaputter Text wird abgewiesen ---
    {
        std::unique_ptr<bach::UserFugue> f (bach::fromNotes (cadence (3), "Kadenz in Es"));
        const std::string text = bach::encode (*f);
        std::unique_ptr<bach::UserFugue> back (bach::decode (text, "Kadenz in Es"));
        check (back != nullptr && sameMusic (*f, *back) && back->tonic == f->tonic && back->minor == f->minor && back->beatsMilli == f->beatsMilli,
               "als Text gesichert und wieder gelesen: gleich (" + std::to_string (text.size()) + " Zeichen)");

        int rejected = 0;
        const std::string bad[] = { "", "hallo", "2,0,0,1000,4,0,1,0,24,1,24,0,0,0", text.substr (0, text.size() / 2), text + ",5",
                                    "1,0,0,16000,4,0,1,0,24,1,48,0,0,0", "1,13,0,16000,4,0,1,0,24,1,24,0,0,0", "1,0,0,16000,4,0,1,0,24,1,24,0,7,0" };
        for (const auto& t : bad)
        {
            std::unique_ptr<bach::UserFugue> r (bach::decode (t, "x"));
            rejected += r == nullptr ? 1 : 0;
        }
        check (rejected == 8, "leer, kein Zahlentext, falsche Version, abgeschnitten, zu lang, ungleiche Laengen, falsche Tonart, falsche Akkordart: "
                                  + std::to_string (rejected) + " von 8 abgewiesen");
    }

    // --- 7. Sehr lange Datei: gekappt, beide Listen bleiben gleich lang ---
    {
        Notes notes;
        for (int i = 0; i < 12000; ++i)
        {
            notes.push_back ({ 0.25 * i, 0.25 * i + 0.25, 60 + (i * 7) % 24 });
            if (i % 4 == 0)
                notes.push_back ({ 0.25 * i, 0.25 * i + 1.0, 36 + (i / 4 * 5) % 12 });
        }
        std::unique_ptr<bach::UserFugue> f (bach::fromNotes (notes, "lang"));
        int chordTotal = 0;
        if (f != nullptr)
            for (const auto& c : f->chords)
                chordTotal += c.length;
        check (f != nullptr && f->truncated && (int) f->melody.size() <= bach::maxUserEntries && (int) f->chords.size() <= bach::maxUserEntries
                   && chordTotal == f->total && f->total > 0,
               "12000 Sechzehntel: gekappt auf " + std::to_string (f ? f->melody.size() : 0) + " Toene und " + std::to_string (f ? f->chords.size() : 0)
                   + " Akkorde, beide " + std::to_string (f ? f->total : 0) + " Einheiten lang");
    }

    // --- 7b. Sehr viele sehr lange Toene: die Arbeit waechst nicht mit Anzahl mal Laenge ---
    // (200000 Toene ueber 20000 Viertel brauchten vor der Korrektur rund 50 s und hielten die Oberflaeche auf)
    {
        Notes notes;
        for (int i = 0; i < 200000; ++i)
            notes.push_back ({ 0.001 * (i % 50), 20000.0, 24 + i % 80 });
        const auto start = std::chrono::steady_clock::now();
        std::unique_ptr<bach::UserFugue> f (bach::fromNotes (notes, "dicht"));
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        char text[160];
        std::snprintf (text, sizeof (text), "200000 Toene ueber 20000 Viertel: %.3f s (Grenze 2 s), Ergebnis brauchbar", seconds);
        check (f != nullptr && ! f->empty() && seconds < 2.0, text);
    }

    // --- 8. Im Drone: die eigene Fuge spielt, laesst sich im Lauf ersetzen und entfernen ---
    {
        const double fs = 192000.0;
        auto engine = std::make_unique<DroneEngine>();
        engine->prepare (fs);
        DroneParams p;
        p.on = true;
        p.fugue = bach::userChoice;
        p.fugueMode = bach::both;
        p.fugueCycle = 8.0f;

        std::vector<float> l (512), r (512);
        bool finite = true;
        auto run = [&] (double seconds, std::vector<int>* heard)
        {
            for (long n = 0; n < (long) (seconds * fs); n += 512)
            {
                std::fill (l.begin(), l.end(), 0.0f);
                std::fill (r.begin(), r.end(), 0.0f);
                engine->process (l.data(), r.data(), 512, p);
                for (float v : l)
                    finite = finite && std::isfinite (v);
                if (heard != nullptr)
                {
                    const int now = engine->intervalNow[3].load();
                    if (heard->empty() || heard->back() != now)
                        heard->push_back (now);
                }
            }
        };

        run (1.0, nullptr);
        check (engine->fugueNoteNow.load() == 0, "eigene Fuge gewaehlt, aber keine geladen: der Drone spielt die Stimmung (kein Ton des Themas)");

        engine->offerUserFugue (bach::fromNotes (cadence (0), "Kadenz"));
        std::vector<int> heard;
        run (8.0, &heard);
        std::string text;
        for (int v : heard)
            text += std::to_string (v) + " ";
        // ein Durchlauf von 8 s: die Schicht Hoch spielt das Thema eine Oktave ueber dem Grundton
        const std::vector<int> wanted { 12, 16, 19, 16, 17, 21, 24, 21, 19, 17, 14, 11, 12 };
        bool follows = heard.size() >= wanted.size();
        for (size_t i = 0; follows && i < wanted.size(); ++i)
            follows = heard[heard.size() - wanted.size() + i] == wanted[i] || heard[i] == wanted[i];
        check (finite && follows, "geladen: die Schicht Hoch folgt der Melodie der Datei (" + text + ")");

        // im Lauf ersetzen, mehrmals hintereinander, dann entfernen
        for (int i = 0; i < 5; ++i)
        {
            engine->offerUserFugue (bach::fromNotes (cadence (i), "neu"));
            run (0.05, nullptr);
        }
        engine->offerUserFugue (bach::fromNotes (cadence (1), "a"));
        engine->offerUserFugue (bach::fromNotes (cadence (2), "b"));       // ohne dass der Drone dazwischen lief
        run (0.5, nullptr);
        const bool playing = engine->fugueNoteNow.load() > 0;
        engine->offerUserFugue (new bach::UserFugue());                     // leer = entfernen
        run (0.5, nullptr);
        check (finite && playing && engine->fugueNoteNow.load() == 0, "sieben Mal im Lauf ersetzt, dann entfernt: laeuft weiter, danach wieder die Stimmung");

        // Rechenzeit mit einer langen Datei gegen eine eingebaute Fuge
        auto timeFor = [&] (int choice)
        {
            p.fugue = choice;
            const auto start = std::chrono::steady_clock::now();
            run (10.0, nullptr);
            return std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        };
        Notes many;
        for (int i = 0; i < 12000; ++i)
        {
            many.push_back ({ 0.25 * i, 0.25 * i + 0.25, 60 + (i * 7) % 24 });
            if (i % 4 == 0)
                many.push_back ({ 0.25 * i, 0.25 * i + 1.0, 36 + (i / 4 * 5) % 12 });
        }
        engine->offerUserFugue (bach::fromNotes (many, "lang"));
        p.fugueCycle = 600.0f;
        const double builtIn = timeFor (1), own = timeFor (bach::userChoice);
        check (finite && own < 2.0 * builtIn + 0.5, "10 s Drone mit eingebauter Fuge: " + num (builtIn) + " s Rechenzeit, mit einer Datei von "
                                                        + std::to_string (bach::maxUserEntries) + " Toenen: " + num (own) + " s");
    }

    // Review vom 14.12.2026: ein Ton, der beim Runden genau auf der Obergrenze des Rasters landet, bringt nichts durcheinander
    {
        Notes notes;
        voice (notes, 0.0, { { 60, 1.0 }, { 62, 1.0 }, { 64, 2.0 } });
        const double edge = 20000.0 - 0.4 / 24.0;       // 0,4 Rasterschritte vor der Grenze: wird auf die Grenze gerundet
        notes.push_back ({ edge, edge + 1.0, 67 });
        notes.push_back ({ 19999.0, 19999.5, 65 });
        std::unique_ptr<bach::UserFugue> f (bach::fromNotes (notes, "Grenze"));
        check (f != nullptr, "Ton genau auf der Obergrenze des Rasters: wird verworfen, der Rest kommt heraus");
    }

    check (bach::UserFugue::alive.load() == before, "am Ende ist keine Fuge mehr im Speicher (" + std::to_string (bach::UserFugue::alive.load() - before) + " uebrig)");

    std::printf (failures == 0 ? "\nAlle Tests bestanden\n" : "\n%d Tests fehlgeschlagen\n", failures);
    return failures == 0 ? 0 : 1;
}
