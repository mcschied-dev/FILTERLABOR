#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

/**
    Bach fugue subjects for the drone generator. Pitches are semitone offsets from the tonic and durations use
    the shortest note as one unit. Checked against Wikipedia score excerpts and the Mutopia edition for BWV
    565. Rests extend the previous note and the final note is lengthened for looping. The chord sequences are
    original simplified harmonisations of the subjects, not transcriptions of Bach’s counterpoint.
*/
namespace bach
{
    enum Quality : uint8_t { Dur, Moll, Vermindert, Dom7, Moll7, Verm7 };

    struct Note  { int8_t semitones; uint8_t length; };
    struct Chord { uint8_t length, root, quality, bass; };          // root and bass as a semitone above the root of the key, 0..11

    struct Fugue
    {
        const char*  name;
        const Note*  melody;
        int          numNotes;
        const Chord* chords;
        int          numChords;
        int          total;         // Subject length in time units
    };

    // The Art of Fugue, Contrapunctus I in D minor, eighth notes
    inline constexpr Note artOfFugueMelody[] = {
        { 0, 4 }, { 7, 4 }, { 3, 4 }, { 0, 4 }, { -1, 4 }, { 0, 2 }, { 2, 2 }, { 3, 5 }, { 5, 1 }, { 3, 1 }, { 2, 1 }, { 0, 4 } };
    inline constexpr Chord artOfFugueChords[] = {
        { 8, 0, Moll, 0 }, { 4, 0, Moll, 3 }, { 4, 0, Moll, 0 }, { 4, 7, Dur, 7 }, { 2, 0, Moll, 0 }, { 2, 7, Dur, 11 },
        { 4, 0, Moll, 0 }, { 2, 0, Moll, 7 }, { 2, 7, Dom7, 7 }, { 4, 0, Moll, 0 } };

    // The Well-Tempered Clavier I, C major BWV 846, thirty-second notes
    inline constexpr Note wtcCMajorMelody[] = {
        { 0, 4 }, { 2, 4 }, { 4, 4 }, { 5, 6 }, { 7, 1 }, { 5, 1 }, { 4, 4 }, { 9, 4 }, { 2, 4 }, { 7, 6 }, { 9, 2 }, { 7, 2 }, { 5, 2 }, { 4, 4 } };
    inline constexpr Chord wtcCMajorChords[] = {
        { 8, 0, Dur, 0 }, { 4, 0, Dur, 4 }, { 8, 5, Dur, 5 }, { 4, 0, Dur, 4 }, { 4, 9, Moll, 9 }, { 4, 2, Moll, 5 },
        { 6, 7, Dur, 7 }, { 6, 7, Dom7, 7 }, { 4, 0, Dur, 0 } };

    // The Well-Tempered Clavier I, C minor BWV 847, sixteenth notes
    inline constexpr Note wtcCMinorMelody[] = {
        { 0, 1 }, { -1, 1 }, { 0, 2 }, { -5, 2 }, { -4, 2 }, { 0, 1 }, { -1, 1 }, { 0, 2 }, { 2, 2 },
        { -5, 2 }, { 0, 1 }, { -1, 1 }, { 0, 2 }, { 2, 2 }, { -7, 1 }, { -5, 1 }, { -4, 4 }, { -5, 1 }, { -7, 1 }, { -9, 4 } };
    inline constexpr Chord wtcCMinorChords[] = {
        { 6, 0, Moll, 0 }, { 4, 5, Moll, 8 }, { 2, 0, Moll, 7 }, { 2, 7, Dur, 7 }, { 4, 0, Moll, 0 }, { 2, 0, Moll, 7 },
        { 2, 7, Dur, 7 }, { 6, 5, Moll, 5 }, { 2, 7, Dom7, 7 }, { 4, 0, Moll, 3 } };

    // Little Fugue in G minor BWV 578, first three bars, sixteenth notes
    inline constexpr Note littleGMinorMelody[] = {
        { 0, 4 }, { 7, 4 }, { 3, 6 }, { 2, 2 },
        { 0, 2 }, { 3, 2 }, { 2, 2 }, { 0, 2 }, { -1, 2 }, { 2, 2 }, { -5, 4 },
        { 0, 2 }, { -5, 2 }, { 2, 2 }, { -5, 2 }, { 3, 2 }, { 2, 1 }, { 0, 1 }, { 2, 2 }, { -5, 2 } };
    inline constexpr Chord littleGMinorChords[] = {
        { 8, 0, Moll, 0 }, { 6, 0, Moll, 3 }, { 2, 7, Dur, 11 }, { 8, 0, Moll, 0 }, { 8, 7, Dur, 7 },
        { 4, 0, Moll, 0 }, { 4, 7, Dur, 7 }, { 4, 0, Moll, 3 }, { 4, 7, Dur, 7 } };

    // Toccata and Fugue d minor BWV 565, Fugue theme, unit sixteenths
    inline constexpr Note toccataDMinorMelody[] = {
        { 7, 1 }, { 5, 1 }, { 7, 1 }, { 3, 1 }, { 7, 1 }, { 2, 1 }, { 7, 1 },
        { 0, 1 }, { 7, 1 }, { -1, 1 }, { 7, 1 }, { 0, 1 }, { 7, 1 }, { 2, 1 }, { 7, 1 }, { 3, 1 },
        { 7, 1 }, { -5, 1 }, { 7, 1 }, { -3, 1 }, { 7, 1 }, { -1, 1 }, { 7, 1 }, { 0, 2 } };
    inline constexpr Chord toccataDMinorChords[] = {
        { 9, 0, Moll, 0 }, { 2, 7, Dur, 7 }, { 2, 0, Moll, 0 }, { 2, 7, Dur, 11 }, { 2, 0, Moll, 3 }, { 2, 0, Moll, 7 },
        { 4, 7, Dom7, 7 }, { 2, 0, Moll, 0 } };

    // A Musical Offering BWV 1079, royal theme in C minor, eighth notes
    inline constexpr Note royalThemeMelody[] = {
        { 0, 4 }, { 3, 4 }, { 7, 4 }, { 8, 4 }, { -1, 6 }, { 7, 2 }, { 6, 4 }, { 5, 4 }, { 4, 4 }, { 3, 6 },
        { 2, 2 }, { 1, 2 }, { 0, 2 }, { -1, 2 }, { -3, 1 }, { -5, 1 }, { 0, 2 }, { 5, 2 }, { 3, 4 }, { 2, 4 }, { 0, 4 } };
    inline constexpr Chord royalThemeChords[] = {
        { 8, 0, Moll, 0 }, { 4, 0, Moll, 3 }, { 4, 5, Moll, 8 }, { 6, 11, Verm7, 11 }, { 2, 0, Moll, 0 }, { 4, 2, Dom7, 2 },
        { 4, 7, Dom7, 2 }, { 4, 0, Dom7, 0 }, { 6, 5, Moll7, 8 }, { 2, 7, Dur, 7 }, { 2, 1, Dur, 5 }, { 2, 0, Moll, 7 },
        { 4, 7, Dur, 7 }, { 2, 0, Moll, 3 }, { 2, 5, Moll, 5 }, { 4, 0, Moll, 7 }, { 4, 7, Dom7, 7 }, { 4, 0, Moll, 0 } };

    // Passacaglia and Fugue C minor BWV 582: the bass theme, the first half of which is the Fugue theme.
    inline constexpr Note passacagliaMelody[] = {
        { 0, 1 }, { 7, 2 }, { 3, 1 }, { 5, 2 }, { 7, 1 }, { 8, 2 }, { 5, 1 }, { 7, 2 },
        { 2, 1 }, { 3, 2 }, { -1, 1 }, { 0, 2 }, { -7, 1 }, { -5, 3 }, { -12, 2 } };
    inline constexpr Chord passacagliaChords[] = {
        { 1, 0, Moll, 0 }, { 2, 7, Dur, 7 }, { 1, 0, Moll, 3 }, { 2, 5, Moll, 5 }, { 1, 0, Moll, 7 }, { 2, 8, Dur, 8 },
        { 1, 5, Moll, 5 }, { 2, 7, Dur, 7 }, { 1, 7, Dur, 2 }, { 2, 0, Moll, 3 }, { 1, 7, Dur, 11 }, { 2, 0, Moll, 0 },
        { 1, 5, Moll, 5 }, { 3, 7, Dom7, 7 }, { 2, 0, Moll, 0 } };

    template <size_t N, size_t M>
    constexpr Fugue make (const char* name, const Note (&melody)[N], const Chord (&chords)[M]) noexcept
    {
        int total = 0;
        for (const auto& n : melody)
            total += n.length;
        return { name, melody, (int) N, chords, (int) M, total };
    }

    inline constexpr int numFugues = 7;
    inline constexpr Fugue fugues[numFugues] = {
        make ("Kunst der Fuge, BWV 1080",     artOfFugueMelody,    artOfFugueChords),
        make ("C-Dur, BWV 846 (WTK I)",       wtcCMajorMelody,     wtcCMajorChords),
        make ("c-Moll, BWV 847 (WTK I)",      wtcCMinorMelody,     wtcCMinorChords),
        make ("g-Moll, BWV 578",              littleGMinorMelody,  littleGMinorChords),
        make ("d-Moll, BWV 565",              toccataDMinorMelody, toccataDMinorChords),
        make ("Musikalisches Opfer, BWV 1079", royalThemeMelody,   royalThemeChords),
        make ("Passacaglia c-Moll, BWV 582",  passacagliaMelody,   passacagliaChords),
    };

    /** The melody and chords of each fugue must be the same length. */
    constexpr bool consistent() noexcept
    {
        for (const auto& f : fugues)
        {
            int chordTotal = 0;
            for (int i = 0; i < f.numChords; ++i)
                chordTotal += f.chords[i].length;
            if (chordTotal != f.total || f.total <= 0)
                return false;
        }
        return true;
    }
    static_assert (consistent(), "Melodie und Akkorde einer Fuge sind unterschiedlich lang");

    /** Parameter order, 0 = off, 1..numFugues = fugue. */
    inline const Fugue* fugue (int choice) noexcept
    {
        return choice >= 1 && choice <= numFugues ? &fugues[choice - 1] : nullptr;
    }

    inline int noteAt (const Fugue& f, double position) noexcept
    {
        int end = 0;
        for (int i = 0; i < f.numNotes; ++i)
        {
            end += f.melody[i].length;
            if (position < (double) end)
                return i;
        }
        return f.numNotes - 1;
    }

    inline int chordAt (const Fugue& f, double position) noexcept
    {
        int end = 0;
        for (int i = 0; i < f.numChords; ++i)
        {
            end += f.chords[i].length;
            if (position < (double) end)
                return i;
        }
        return f.numChords - 1;
    }

    inline int pitchClass (int semitones) noexcept      { return ((semitones % 12) + 12) % 12; }

    /** Tones of the chord as bit mask of the half-tones 0..11 above the root note of the key. */
    inline unsigned tones (const Chord& c) noexcept
    {
        static constexpr int sets[6][4] = {
            { 0, 4, 7, -1 }, { 0, 3, 7, -1 }, { 0, 3, 6, -1 }, { 0, 4, 7, 10 }, { 0, 3, 7, 10 }, { 0, 3, 6, 9 } };
        unsigned mask = 0;
        for (int t : sets[c.quality < 6 ? c.quality : 0])
            if (t >= 0)
                mask |= 1u << pitchClass (c.root + t);
        return mask;
    }

    /** Place a tone (0..11) in the octave that is closest to the middle of the layer. */
    inline int place (int pc, int centre) noexcept
    {
        const int d = centre - pc + 6;
        return pc + 12 * (d >= 0 ? d / 12 : -((11 - d) / 12));
    }

    /**
        Choose the chord tone that is closest to the position. "avoid" is shunned as possible, "soft" is
        abandoned first.
    */
    inline int pick (unsigned all, unsigned avoid, unsigned soft, int centre) noexcept
    {
        unsigned mask = all & ~(avoid | soft);
        if (mask == 0) mask = all & ~avoid;
        if (mask == 0) mask = all;

        int best = centre, bestDistance = 1000;
        for (int pc = 0; pc < 12; ++pc)
            if (mask & (1u << pc))
            {
                const int note = place (pc, centre);
                const int distance = note > centre ? note - centre : centre - note;
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = note;
                }
            }
        return best;
    }

    enum Mode { chordsOnly = 0, melodyOnly = 1, both = 2 };

    /**
        Intervals of the five layers (sub, ground, middle, high, air) at one point on the theme. Chords: bass
        in sub and ground (octave), the three upper layers take chord notes in their position. Melody: sub,
        ground and center hold the mood as Bordun, high plays the theme, air plays the octave over it. Both:
        bass in sub and ground, middle and air fill the chord, high plays the theme.
    */
    inline std::array<int, 5> voicing (const Fugue& f, double position, int mode, const std::array<int, 5>& mood) noexcept
    {
        const int melody = 12 + f.melody[noteAt (f, position)].semitones;
        if (mode == melodyOnly)
            return { mood[0], mood[1], mood[2], melody, melody + 12 };

        const auto& chord = f.chords[chordAt (f, position)];
        const unsigned all = tones (chord);
        const unsigned bassBit = 1u << pitchClass (chord.bass);
        const int sub = place (pitchClass (chord.bass), -10);
        const int middleCentre = 10, highCentre = 16, airCentre = 22;

        if (mode == both)
        {
            const unsigned melodyBit = 1u << pitchClass (melody);
            const int middle = pick (all, bassBit, melodyBit, middleCentre);
            const int air = pick (all, 1u << pitchClass (middle), melodyBit | bassBit, airCentre);
            return { sub, sub + 12, middle, melody, air };
        }

        const int middle = pick (all, bassBit, 0u, middleCentre);
        const int high = pick (all, 1u << pitchClass (middle), bassBit, highCentre);
        const int air = pick (all, 1u << pitchClass (high), (1u << pitchClass (middle)) | bassBit, airCentre);
        return { sub, sub + 12, middle, high, air };
    }
}
