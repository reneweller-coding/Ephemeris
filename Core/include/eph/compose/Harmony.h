/**
 * @file Harmony.h
 * @brief The harmony of a piece (PLAN 2.5, 6.5; since 25.09.2026 after the "Harmonie- und Stilguide Moderne
 *        Berlin School", its sections 3.x): a chord track over the centre, the transposer's moves, the chords.
 *
 * This music is drone harmony in church modes, not functional harmony: a centre is held for minutes by the
 * bass and the drone, chords are surfaces above it, and they change rarely -- most elegantly by moving only
 * the bass note under an unchanged sequence (the guide's 3.5 D). The harmony has three layers:
 *
 * **The chord track** (drawChordTrack): degrees of the mode over time, in one of four classes (3.5) --
 * *Static* (one chord for the whole phase), *Pendulum* (two chords alternating, i-VII, i-VI, i-iv, i-IV in
 * Dorian, i-bII in Phrygian ...), *Loop* (three or four chords round, i-VI-VII, i-VII-VI, i-iv-VI ...) and
 * *Walk* (the guide's Markov table 3.6, one draw per block). The classes' weights and the harmonic rhythm
 * (how many bars a chord lasts) are the style's:
 *
 * | Style   | Static | Pendulum | Loop | Walk | bars per chord | stays (3.6) |
 * |---------|--------|----------|------|------|----------------|-------------|
 * | Cosmic  | 60 %   | 22 %     | 10 % |  8 % | 8 .. 16        | 75 %        |
 * | Doom    | 25 %   | 43 %     | 27 % |  5 % | 4 .. 16        | 50 %        |
 * | Melodic | 15 %   | 37 %     | 30 % | 18 % | 2 .. 8         | 45 %        |
 * | Modern  | 37 %   | 35 %     | 15 % | 13 % | 4 .. 16        | 55 %        |
 * | Drift   | 35 %   | 45 %     | 20 % |  0 % | 8 .. 32        | 55 %        |
 *
 * Calibrated on 25.09.2026 against the reference recordings (Tools/analyze_harmony.py; the bass's pitch class per
 * two seconds): half the guide's first values, half the measurement -- Cosmic sits 94 % of the time on i, Melodic
 * swings in pendulums (III, VI, VII after the tonic) with chords of about three bars, Modern, Doom and Drift move
 * more than the guide assumed. The modes were not changed: the bass's fifth harmonic reads as a major third, so a
 * chroma this simple cannot tell the minor modes apart.
 *
 * Only degrees whose fifth is perfect are drawn (no diminished chord; the tonic of Locrian excepted), and
 * nothing chromatic: bII exists in Phrygian, where it is a degree of the mode. The composer plays the track
 * on the bass row (RackOp::Chord), and since 29.12.2026 every other voice reads the same chord at the same beat: its
 * kind comes from one table a piece (ChordBook), the counter rows play their figure on its tones (Rack::fitted), the
 * pads, the strings, the lead and the guitar on the same ones, and the drone goes along where the centre is no tone of
 * it. Until then the counter rows kept the tonic's notes over the wandering bass: a quarter of them were foreign to the
 * chord.
 *
 * **The transposer** (drawProgression): the sequencer transposition of 3.7 -- the whole sequence up a fifth,
 * up a fourth or down a minor third and back, in the chain tonic, move, tonic, other move, tonic; four to
 * sixteen bars a stage. Cosmic moves by +7 and +5, Doom by +5 and -3, Melodic by all three, Modern by +7
 * and +5, Drift by +5 alone.
 *
 * **The chords** (chordTones): the vocabulary of 3.4 -- open fifth, the mode's triad (minor on i, major on
 * VI, VII, III), sus2 and sus4, add9, stacked fourths, a triad over the triad a fifth up (m9), the seventh
 * (a major seventh over VI) -- for the string machine; the tape keys' choirs play plain triads mostly. No
 * dominant with a leading tone, no suspension that is not a perfect fourth or a whole tone.
 * @author Rene Weller
 */
#pragma once
#include "eph/Score.h"
#include "eph/Dsp.h"
#include "eph/Params.h"
#include <utility>
#include <vector>

namespace eph
{

/**
 * @brief Draws the roots of a transposer row: the chain of sequencer transpositions.
 * @param[in]     style        the style profile
 * @param[in]     scale        the mode: a move is left out where the centre would fall outside the moved scale (a fifth
 *                             up in Lydian, a fourth up in Locrian, a minor third down in Mixolydian), so the drone
 *                             held on the centre always belongs to the rows' scale
 * @param[in]     steps        how many steps (the transposer row's length)
 * @param[in]     barsPerStep  bars per step (the row's division), so a stage lasts four to sixteen bars
 * @param[in,out] rng          the row's stream
 * @return semitone offsets from the tonic, first and last 0
 */
std::vector<int> drawProgression( StyleE style, int scale, int steps, int barsPerStep, Rng &rng );

/**
 * @brief The roots a style moves between, for tests and for mutating a transposer row.
 * @param[in] style  the style
 * @return its roots as degrees
 */
const std::vector<int> &progressionRoots( StyleE style );

/** @brief The classes of chord progression (the guide's 3.5). */
enum class ChordClassE : int
{
    STATIC,
    PENDULUM,
    LOOP,
    WALK
};

/**
 * @brief Draws a chord track between two beats: (beat, degree of the mode), starting on the tonic at @p from.
 *        Changes fall on whole bars from @p from on; the caller returns to the tonic at @p to.
 * @param[in]     style  the style (classes' weights, harmonic rhythm)
 * @param[in]     scale  the mode (compose.scale order)
 * @param[in]     from   first beat (a bar line)
 * @param[in]     to     end (no change at or after it)
 * @param[in,out] rng    the harmony's stream
 * @param[in,out] drawn  if not null, receives the class drawn
 * @return (beat, degree of the mode) for every change
 */
std::vector<std::pair<double, int>> drawChordTrack( StyleE style, int scale, double from, double to, Rng &rng,
                                                    ChordClassE *drawn = nullptr );

/**
 * @brief Whether the chord on @p degree of @p scale has a perfect fifth (the tonic of Locrian counts as usable).
 * @param[in] scale   the mode
 * @param[in] degree  the degree
 * @return true when its chord has a perfect fifth
 */
bool usableDegree( int scale, int degree );

/**
 * @brief The degree to move a bass row by for @p degree: the same, or an octave of degrees lower, whichever
 *        keeps the bass within a tritone of the centre (VI and VII go down, iv and III up).
 * @param[in] scale   the mode
 * @param[in] degree  the chord's degree
 * @return the degree to move the bass row by
 */
int bassDegree( int scale, int degree );

/** @brief The chord kinds of the vocabulary (the guide's 3.4). */
enum class ChordKindE : int
{
    FIFTH,
    TRIAD,
    SUS2,
    SUS4,
    ADD9,
    QUARTAL,
    STACK,
    SEVENTH
};

/**
 * @brief The tones of a chord that every voice may rest on (29.12.2026): the root, the third -- or the suspension in
 *        its place -- and the fifth. Sevenths and ninths are the pads' colour alone.
 */
struct CoreTones
{
    int m_tone[3] = {};   ///< semitones above the centre, the root first
    int m_count = 0;      ///< how many there are: three, on two degrees of the pentatonic two
    /**
     * @brief Whether @p pc is one of them.
     * @param[in] pc  a pitch class above the centre
     * @return true for a core tone
     */
    bool has( int pc ) const
    {
        for ( int k = 0; k < m_count; ++k )
            if ( pitchClass( m_tone[k] - pc ) == 0 ) return true;
        return false;
    }
};

/**
 * @brief The core tones of a chord; no allocation, for the audio thread as well.
 * @param[in] scale   the mode
 * @param[in] degree  the chord's degree, any integer
 * @param[in] kind    the chord's kind
 * @return its core tones; an open fifth has the mode's third among them, which nothing contradicts
 */
CoreTones coreTones( int scale, int degree, ChordKindE kind );

/**
 * @brief The kinds of a piece's chords (29.12.2026): one for each degree of each mode, drawn before anything plays, so
 *        the rows, the pads, the strings, the lead and the drone all read the same chord. Triads until drawn.
 */
struct ChordBook
{
    ChordKindE m_kind[8][7];   ///< by mode (compose.scale order) and degree
    /** @brief Triads throughout. */
    ChordBook()
    {
        for ( auto &mode : m_kind )
            for ( ChordKindE &kind : mode ) kind = ChordKindE::TRIAD;
    }
    /**
     * @brief The kind of the chord on @p degree of @p scale.
     * @param[in] scale   the mode
     * @param[in] degree  the degree, any integer
     * @return its kind
     */
    ChordKindE of( int scale, int degree ) const;
};

/**
 * @brief Draws a piece's chord kinds.
 * @param[in] seed   the seed of the pads' unit
 * @param[in] style  the style whose chords they are
 * @return the table
 */
ChordBook drawChordBook( uint64_t seed, StyleE style );

/**
 * @brief Draws a kind for a chord on @p degree: plain triads for a choir (@p choir), the whole vocabulary otherwise.
 * @param[in]     scale   the mode
 * @param[in]     degree  the chord's degree
 * @param[in]     choir   true for a choir
 * @param[in,out] rng     the random stream
 * @param[in]     style   the style, whose pads have chords of their own (01.01.2027)
 * @return the kind drawn
 */
ChordKindE drawChordKind( int scale, int degree, bool choir, Rng &rng, StyleE style = StyleE::COSMIC );

/**
 * @brief Whether the chord on @p degree can stand over the tonic in the bass (a pedal point, RackOpE::BED 2): none of its
 *        tones a semitone or a tritone from it.
 * @param[in] scale   the mode
 * @param[in] degree  the chord's degree
 * @param[in] kind    the chord's kind
 * @return true when it can
 */
bool overTonic( int scale, int degree, ChordKindE kind );

/**
 * @brief The tones of a chord in semitones above the centre (may pass the octave; the open fifth doubles its
 *        root an octave up). A kind the degree cannot carry -- a sus4 on a tritone, a fifth that is not perfect --
 *        falls back to the triad.
 * @param[in] scale   the mode
 * @param[in] degree  the chord's degree
 * @param[in] kind    the chord's kind
 * @return its tones in semitones above the centre
 */
std::vector<int> chordTones( int scale, int degree, ChordKindE kind );

/**
 * @brief The degree a bass may take under a tonic that is held over it (29.12.2026): @p degree where no tone of the
 *        tonic stands a minor ninth or a tritone over its root or its fifth, nor its middle tone a semitone under them,
 *        else its relative a third up or down, else the tonic. In minor iv, VI, VII and III stay; v goes to VII, the Phrygian II to iv.
 * @param[in] scale   the mode
 * @param[in] degree  the degree drawn
 * @param[in] tonic   the kind of the chord held over it
 * @return the degree for the bass, from 0 to the scale's size
 */
int underTonic( int scale, int degree, ChordKindE tonic );

/**
 * @brief The kinds of a piece's chords over time, read from its table: a chord that comes back is the same chord, and
 *        every voice that plays it plays the same tones.
 * @param[in] scale   the scale where @p scales is empty
 * @param[in] shifts  the transposer's roots over time
 * @param[in] chords  the chord track's degrees over time
 * @param[in] scales  the scale over time
 * @param[in] book    the piece's chord kinds
 * @return (beat, ChordKindE) at every change
 */
std::vector<std::pair<double, int>> planChordKinds( int scale, const std::vector<std::pair<double, int>> &shifts,
                                                    const std::vector<std::pair<double, int>> &chords,
                                                    const std::vector<std::pair<double, int>> &scales,
                                                    const ChordBook                           &book );

/**
 * @brief A key and a scale for a new piece: any of the twelve keys, the low-lying ones a little more often, and a
 *        mode by the style's taste (the style guide's 3.2: Aeolian first, Dorian next, Phrygian in the dark styles).
 *        The composer itself plays what the knobs say; this is what a new seed turns them to.
 * @param[in]     style  the style
 * @param[in,out] rng    the random stream
 * @return the key's pitch class and the scale (compose.scale order)
 */
std::pair<int, int> drawKeyAndScale( StyleE style, Rng &rng );

/**
 * @brief The drone's roots over time: the phases' keys as long as that tone is one of the chord's (VI, iv, the
 *        transposer a fourth up or a minor third down), else the chord's root. Since 23.12.2026 it left a root a
 *        semitone beside it and since 28.12.2026 one a whole tone beside it; under III, v and the transposer's fifth up
 *        it stayed, and the held A under C major or E minor made a minor seventh chord of every one of them
 *        (29.12.2026: a quarter of all chords).
 * @param[in] keys    the phases' keys over time, in semitones
 * @param[in] shifts  the transposer's roots over time (the keys included)
 * @param[in] chords  the chord track's degrees over time
 * @param[in] scales  the scale over time
 * @param[in] kinds   the chords' kinds over time (planChordKinds; empty: triads)
 * @param[in] scale   the scale where @p scales is empty
 * @param[in] bed     the degrees of the chords above it where they are others than @p chords (a pedal point, 01.01.2027):
 *                    the drone leaves a key's tone a semitone beside one of theirs as well; null: the same chords
 * @param[in] above   their kinds
 * @return (beat, semitones) at every change
 */
std::vector<std::pair<double, int>> droneRoots( const std::vector<std::pair<double, int>> &keys,
                                                const std::vector<std::pair<double, int>> &shifts,
                                                const std::vector<std::pair<double, int>> &chords,
                                                const std::vector<std::pair<double, int>> &scales,
                                                const std::vector<std::pair<double, int>> &kinds, int scale,
                                                const std::vector<std::pair<double, int>> *bed = nullptr,
                                                const std::vector<std::pair<double, int>> *above = nullptr );

/**
 * @brief Moves the notes of the rows and the lead that stand a semitone (in any of the near octaves) from a held chord
 *        tone to the nearest scale tone that does not, a chord tone first. The safety net under the rows' and the
 *        lead's own fitting (Rack::fitted, Lead.cpp): what is left for it are passing tones beside a held one.
 * @param[in,out] score    the score
 * @param[in]     keyRoot  pitch class of the key
 * @param[in]     scale    the scale where the score has no scale changes
 * @return the notes moved
 */
int easeFrictions( Score &score, int keyRoot, int scale );

}   // namespace eph
