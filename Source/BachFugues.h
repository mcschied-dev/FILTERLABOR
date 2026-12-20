#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

/**
    Bach fugue subjects and excerpts of other pieces for the drone generator. Pitches are semitone offsets
    from the tonic and durations use the shortest note as one unit. Checked against Wikipedia score excerpts
    and Mutopia editions (BWV 565, and all six pieces added on 20.12.2026: tools/bach_tabellen.py compares
    them with the LilyPond sources). Rests extend the previous note and the final note of the fugue subjects
    is lengthened for looping. Grace notes and trills are left out. The chord sequences are original
    simplified harmonisations, not transcriptions of Bach's counterpoint.

    The value of the parameter droneFugue is fixed for good: 0 = off, 1 to 7 = the first seven subjects,
    8 = the custom MIDI file, 9 and above = pieces added later. New pieces go to the end of the table.
*/
namespace bach
{
    enum Quality : uint8_t { Dur, Moll, Vermindert, Dom7, Moll7, Verm7, Maj7 };     // imported MIDI files use the first six only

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

    // Air from Orchestral Suite No. 3 in D major BWV 1068, first part (six bars), thirty-second notes
    inline constexpr Note airMelody[] = {
        { 4, 36 }, { 9, 2 }, { 5, 2 }, { 2, 2 }, { 0, 2 }, { -1, 2 }, { 0, 2 }, { -1, 8 }, { -5, 8 }, { 7, 18 },
        { 4, 2 }, { -2, 2 }, { -3, 2 }, { 2, 2 }, { 1, 2 }, { 7, 2 }, { 5, 2 }, { 5, 18 }, { 2, 2 }, { -3, 2 },
        { -5, 2 }, { 0, 2 }, { -1, 2 }, { 5, 2 }, { 4, 2 }, { 4, 12 }, { 6, 2 }, { 7, 2 }, { 0, 4 }, { 0, 1 },
        { 2, 1 }, { 4, 4 }, { 2, 2 }, { 2, 2 }, { 0, 2 }, { -1, 2 }, { -3, 2 }, { -3, 1 }, { -1, 1 }, { 0, 6 },
        { -1, 2 }, { -3, 2 }, { -5, 16 } };
    inline constexpr Chord airChords[] = {
        { 8, 0, Dur, 0 }, { 8, 0, Maj7, 11 }, { 8, 9, Moll, 9 }, { 8, 9, Moll7, 7 }, { 8, 5, Dur, 5 }, { 8, 2, Dom7, 6 },
        { 8, 7, Dur, 7 }, { 8, 7, Dom7, 5 }, { 8, 0, Dur, 4 }, { 8, 4, Moll7, 2 }, { 8, 9, Dom7, 1 }, { 8, 9, Dom7, 9 },
        { 8, 2, Moll, 2 }, { 8, 2, Moll7, 0 }, { 8, 7, Dom7, 11 }, { 8, 7, Dom7, 7 }, { 8, 0, Dur, 0 }, { 8, 4, Moll, 11 },
        { 8, 9, Moll, 9 }, { 4, 2, Dom7, 6 }, { 4, 2, Dom7, 2 }, { 4, 7, Dur, 7 }, { 4, 9, Moll, 0 }, { 8, 2, Dom7, 2 },
        { 16, 7, Dur, 7 } };

    // The Well-Tempered Clavier I, Prelude in C major BWV 846, bars 1 to 19, right hand, sixteenth notes
    inline constexpr Note preludeCMajorMelody[] = {
        { -8, 2 }, { -5, 1 }, { 0, 1 }, { 4, 1 }, { -5, 1 }, { 0, 1 }, { 4, 3 }, { -5, 1 }, { 0, 1 }, { 4, 1 },
        { -5, 1 }, { 0, 1 }, { 4, 3 }, { -3, 1 }, { 2, 1 }, { 5, 1 }, { -3, 1 }, { 2, 1 }, { 5, 3 }, { -3, 1 },
        { 2, 1 }, { 5, 1 }, { -3, 1 }, { 2, 1 }, { 5, 3 }, { -5, 1 }, { 2, 1 }, { 5, 1 }, { -5, 1 }, { 2, 1 },
        { 5, 3 }, { -5, 1 }, { 2, 1 }, { 5, 1 }, { -5, 1 }, { 2, 1 }, { 5, 3 }, { -5, 1 }, { 0, 1 }, { 4, 1 },
        { -5, 1 }, { 0, 1 }, { 4, 3 }, { -5, 1 }, { 0, 1 }, { 4, 1 }, { -5, 1 }, { 0, 1 }, { 4, 3 }, { -3, 1 },
        { 4, 1 }, { 9, 1 }, { -3, 1 }, { 4, 1 }, { 9, 3 }, { -3, 1 }, { 4, 1 }, { 9, 1 }, { -3, 1 }, { 4, 1 },
        { 9, 3 }, { -6, 1 }, { -3, 1 }, { 2, 1 }, { -6, 1 }, { -3, 1 }, { 2, 3 }, { -6, 1 }, { -3, 1 }, { 2, 1 },
        { -6, 1 }, { -3, 1 }, { 2, 3 }, { -5, 1 }, { 2, 1 }, { 7, 1 }, { -5, 1 }, { 2, 1 }, { 7, 3 }, { -5, 1 },
        { 2, 1 }, { 7, 1 }, { -5, 1 }, { 2, 1 }, { 7, 3 }, { -8, 1 }, { -5, 1 }, { 0, 1 }, { -8, 1 }, { -5, 1 },
        { 0, 3 }, { -8, 1 }, { -5, 1 }, { 0, 1 }, { -8, 1 }, { -5, 1 }, { 0, 3 }, { -8, 1 }, { -5, 1 }, { 0, 1 },
        { -8, 1 }, { -5, 1 }, { 0, 3 }, { -8, 1 }, { -5, 1 }, { 0, 1 }, { -8, 1 }, { -5, 1 }, { 0, 3 }, { -10, 1 },
        { -6, 1 }, { 0, 1 }, { -10, 1 }, { -6, 1 }, { 0, 3 }, { -10, 1 }, { -6, 1 }, { 0, 1 }, { -10, 1 }, { -6, 1 },
        { 0, 3 }, { -10, 1 }, { -5, 1 }, { -1, 1 }, { -10, 1 }, { -5, 1 }, { -1, 3 }, { -10, 1 }, { -5, 1 }, { -1, 1 },
        { -10, 1 }, { -5, 1 }, { -1, 3 }, { -8, 1 }, { -5, 1 }, { 1, 1 }, { -8, 1 }, { -5, 1 }, { 1, 3 }, { -8, 1 },
        { -5, 1 }, { 1, 1 }, { -8, 1 }, { -5, 1 }, { 1, 3 }, { -10, 1 }, { -3, 1 }, { 2, 1 }, { -10, 1 }, { -3, 1 },
        { 2, 3 }, { -10, 1 }, { -3, 1 }, { 2, 1 }, { -10, 1 }, { -3, 1 }, { 2, 3 }, { -10, 1 }, { -7, 1 }, { -1, 1 },
        { -10, 1 }, { -7, 1 }, { -1, 3 }, { -10, 1 }, { -7, 1 }, { -1, 1 }, { -10, 1 }, { -7, 1 }, { -1, 3 }, { -12, 1 },
        { -5, 1 }, { 0, 1 }, { -12, 1 }, { -5, 1 }, { 0, 3 }, { -12, 1 }, { -5, 1 }, { 0, 1 }, { -12, 1 }, { -5, 1 },
        { 0, 3 }, { -15, 1 }, { -12, 1 }, { -7, 1 }, { -15, 1 }, { -12, 1 }, { -7, 3 }, { -15, 1 }, { -12, 1 }, { -7, 1 },
        { -15, 1 }, { -12, 1 }, { -7, 3 }, { -15, 1 }, { -12, 1 }, { -7, 1 }, { -15, 1 }, { -12, 1 }, { -7, 3 }, { -15, 1 },
        { -12, 1 }, { -7, 1 }, { -15, 1 }, { -12, 1 }, { -7, 3 }, { -17, 1 }, { -13, 1 }, { -7, 1 }, { -17, 1 }, { -13, 1 },
        { -7, 3 }, { -17, 1 }, { -13, 1 }, { -7, 1 }, { -17, 1 }, { -13, 1 }, { -7, 3 }, { -17, 1 }, { -12, 1 }, { -8, 1 },
        { -17, 1 }, { -12, 1 }, { -8, 3 }, { -17, 1 }, { -12, 1 }, { -8, 1 }, { -17, 1 }, { -12, 1 }, { -8, 1 } };
    inline constexpr Chord preludeCMajorChords[] = {
        { 16, 0, Dur, 0 }, { 16, 2, Moll7, 0 }, { 16, 7, Dom7, 11 }, { 16, 0, Dur, 0 }, { 16, 9, Moll, 0 }, { 16, 2, Dom7, 0 },
        { 16, 7, Dur, 11 }, { 16, 0, Maj7, 11 }, { 16, 9, Moll7, 9 }, { 16, 2, Dom7, 2 }, { 16, 7, Dur, 7 }, { 16, 1, Verm7, 7 },
        { 16, 2, Moll, 5 }, { 16, 11, Verm7, 5 }, { 16, 0, Dur, 4 }, { 16, 5, Maj7, 4 }, { 16, 2, Moll7, 2 }, { 16, 7, Dom7, 7 },
        { 16, 0, Dur, 0 } };

    // Cello Suite No. 1 in G major BWV 1007, Prelude, bars 1 to 4, sixteenth notes
    inline constexpr Note celloPreludeMelody[] = {
        { -12, 1 }, { -5, 1 }, { 4, 1 }, { 2, 1 }, { 4, 1 }, { -5, 1 }, { 4, 1 }, { -5, 1 }, { -12, 1 }, { -5, 1 },
        { 4, 1 }, { 2, 1 }, { 4, 1 }, { -5, 1 }, { 4, 1 }, { -5, 1 }, { -12, 1 }, { -3, 1 }, { 5, 1 }, { 4, 1 },
        { 5, 1 }, { -3, 1 }, { 5, 1 }, { -3, 1 }, { -12, 1 }, { -3, 1 }, { 5, 1 }, { 4, 1 }, { 5, 1 }, { -3, 1 },
        { 5, 1 }, { -3, 1 }, { -12, 1 }, { -1, 1 }, { 5, 1 }, { 4, 1 }, { 5, 1 }, { -1, 1 }, { 5, 1 }, { -1, 1 },
        { -12, 1 }, { -1, 1 }, { 5, 1 }, { 4, 1 }, { 5, 1 }, { -1, 1 }, { 5, 1 }, { -1, 1 }, { -12, 1 }, { 0, 1 },
        { 4, 1 }, { 2, 1 }, { 4, 1 }, { 0, 1 }, { 4, 1 }, { 0, 1 }, { -12, 1 }, { 0, 1 }, { 4, 1 }, { 2, 1 },
        { 4, 1 }, { 0, 1 }, { 4, 1 }, { -1, 1 } };
    inline constexpr Chord celloPreludeChords[] = {
        { 16, 0, Dur, 0 }, { 16, 5, Dur, 0 }, { 16, 7, Dom7, 11 }, { 16, 0, Dur, 0 } };

    // Bourree from the Lute Suite in E minor BWV 996, first part, eighth notes
    inline constexpr Note bourreeMelody[] = {
        { 0, 1 }, { 2, 1 }, { 3, 2 }, { 2, 1 }, { 0, 1 }, { -1, 2 }, { 0, 1 }, { 2, 1 }, { -5, 2 }, { -3, 1 },
        { -1, 1 }, { 0, 2 }, { -2, 1 }, { -4, 1 }, { -5, 2 }, { -7, 1 }, { -9, 1 }, { -10, 2 }, { -9, 1 }, { -7, 1 },
        { -5, 1 }, { -7, 1 }, { -9, 1 }, { -10, 1 }, { -12, 2 }, { 0, 1 }, { 2, 1 }, { 3, 2 }, { 2, 1 }, { 0, 1 },
        { -1, 2 }, { 0, 1 }, { 2, 1 }, { -5, 2 }, { -3, 1 }, { -1, 1 }, { 0, 2 }, { -2, 1 }, { -4, 1 }, { -5, 2 },
        { -7, 1 }, { -9, 1 }, { -10, 3 }, { -9, 1 }, { -9, 6 } };
    inline constexpr Chord bourreeChords[] = {
        { 2, 0, Moll, 3 }, { 2, 0, Moll, 0 }, { 2, 5, Moll, 5 }, { 2, 7, Dur, 7 }, { 2, 7, Dom7, 5 }, { 2, 0, Moll, 3 },
        { 2, 7, Dur, 2 }, { 2, 0, Moll, 0 }, { 2, 10, Dom7, 2 }, { 2, 3, Dur, 3 }, { 2, 5, Moll, 5 }, { 2, 7, Dur, 7 },
        { 2, 5, Moll, 5 }, { 2, 0, Moll, 3 }, { 2, 0, Moll, 7 }, { 2, 0, Moll, 0 }, { 2, 0, Moll, 3 }, { 2, 0, Moll, 0 },
        { 2, 5, Moll, 5 }, { 2, 7, Dur, 7 }, { 2, 7, Dom7, 5 }, { 2, 0, Moll, 3 }, { 2, 7, Dur, 2 }, { 2, 0, Moll, 0 },
        { 2, 10, Dom7, 2 }, { 2, 3, Dur, 3 }, { 2, 5, Moll, 8 }, { 2, 10, Dur, 10 }, { 2, 10, Dom7, 10 }, { 6, 3, Dur, 3 } };

    // Goldberg Variations BWV 988, the eight fundamental bass notes of the Aria, one unit per bar
    inline constexpr Note goldbergBassMelody[] = {
        { 0, 1 }, { -1, 1 }, { -3, 1 }, { -5, 1 }, { -8, 1 }, { -7, 1 }, { -5, 1 }, { -12, 1 } };
    inline constexpr Chord goldbergBassChords[] = {
        { 1, 0, Dur, 0 }, { 1, 7, Dur, 11 }, { 1, 9, Moll, 9 }, { 1, 7, Dur, 7 }, { 1, 0, Dur, 4 }, { 1, 5, Dur, 5 },
        { 1, 7, Dom7, 7 }, { 1, 0, Dur, 0 } };

    // The Well-Tempered Clavier I, Fugue in C sharp minor BWV 849, subject and continuation in the bass, eighth notes
    inline constexpr Note wtcCSharpMinorMelody[] = {
        { 0, 8 }, { -1, 4 }, { 3, 4 }, { 2, 8 }, { 0, 2 }, { 2, 2 }, { 3, 6 }, { 2, 1 }, { 0, 1 }, { 2, 2 },
        { 7, 2 } };
    inline constexpr Chord wtcCSharpMinorChords[] = {
        { 8, 0, Moll, 0 }, { 4, 7, Dom7, 11 }, { 4, 0, Moll, 3 }, { 8, 7, Dur, 7 }, { 8, 0, Moll, 0 }, { 4, 0, Moll, 3 },
        { 4, 7, Dom7, 7 } };

    template <size_t N, size_t M>
    constexpr Fugue make (const char* name, const Note (&melody)[N], const Chord (&chords)[M]) noexcept
    {
        int total = 0;
        for (const auto& n : melody)
            total += n.length;
        return { name, melody, (int) N, chords, (int) M, total };
    }

    inline constexpr int numFugues  = 13;
    inline constexpr int numClassic = 7;                    // the subjects in front of the custom MIDI file
    inline constexpr int userChoice = numClassic + 1;       // value of droneFugue for your own file, never changes
    inline constexpr int numChoices = numFugues + 2;        // off, the built-in pieces, the custom file
    inline constexpr Fugue fugues[numFugues] = {
        make ("Kunst der Fuge, BWV 1080",     artOfFugueMelody,    artOfFugueChords),
        make ("C-Dur, BWV 846 (WTK I)",       wtcCMajorMelody,     wtcCMajorChords),
        make ("c-Moll, BWV 847 (WTK I)",      wtcCMinorMelody,     wtcCMinorChords),
        make ("g-Moll, BWV 578",              littleGMinorMelody,  littleGMinorChords),
        make ("d-Moll, BWV 565",              toccataDMinorMelody, toccataDMinorChords),
        make ("Musikalisches Opfer, BWV 1079", royalThemeMelody,   royalThemeChords),
        make ("Passacaglia c-Moll, BWV 582",  passacagliaMelody,   passacagliaChords),
        make ("Air, BWV 1068",                airMelody,           airChords),
        make ("Präludium C-Dur, BWV 846",     preludeCMajorMelody, preludeCMajorChords),
        make ("Cello-Suite Nr. 1, BWV 1007",  celloPreludeMelody,  celloPreludeChords),
        make ("Bourrée e-Moll, BWV 996",      bourreeMelody,       bourreeChords),
        make ("Goldberg-Bass, BWV 988",       goldbergBassMelody,  goldbergBassChords),
        make ("cis-Moll, BWV 849 (WTK I)",    wtcCSharpMinorMelody, wtcCSharpMinorChords),
    };

    inline constexpr int chordSets[7][4] = {
        { 0, 4, 7, -1 }, { 0, 3, 7, -1 }, { 0, 3, 6, -1 }, { 0, 4, 7, 10 }, { 0, 3, 7, 10 }, { 0, 3, 6, 9 }, { 0, 4, 7, 11 } };

    /** The melody and chords of each piece must be the same length, and the bass is a tone of its chord. */
    constexpr bool consistent() noexcept
    {
        for (const auto& f : fugues)
        {
            int chordTotal = 0;
            for (int i = 0; i < f.numChords; ++i)
            {
                const auto& c = f.chords[i];
                chordTotal += c.length;
                if (c.quality > Maj7 || c.root > 11 || c.bass > 11)
                    return false;
                bool bassInChord = false;
                for (int t : chordSets[c.quality])
                    if (t >= 0 && (c.root + t) % 12 == c.bass)
                        bassInChord = true;
                if (! bassInChord)
                    return false;
            }
            if (chordTotal != f.total || f.total <= 0)
                return false;
        }
        return true;
    }
    static_assert (consistent(), "Melodie und Akkorde eines Stuecks sind unterschiedlich lang, oder ein Bass liegt nicht im Akkord");

    /** Value of droneFugue for an entry of the table: the custom file sits between the first seven and the rest. */
    constexpr int choiceFor (int index) noexcept            { return index < numClassic ? index + 1 : index + 2; }

    /** The piece for a value of droneFugue, nullptr for off, the custom file and anything out of range. */
    inline const Fugue* fugue (int choice) noexcept
    {
        if (choice >= 1 && choice <= numClassic)
            return &fugues[choice - 1];
        if (choice > userChoice && choice < numChoices)
            return &fugues[choice - 2];
        return nullptr;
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
        unsigned mask = 0;
        for (int t : chordSets[c.quality <= Maj7 ? c.quality : 0])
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
