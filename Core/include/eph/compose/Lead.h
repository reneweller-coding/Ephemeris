/**
 * @file Lead.h
 * @brief Lead solos over the rows (PLAN 6.7).
 *
 * A lead in this music sings above the sequences: long notes with vibrato, a glide into a note from a
 * whole tone below, phrases of four or eight bars with rests between -- and a tune that comes back. Since
 * 23.12.2026 the phrases are no longer random walks (every one of them was new, so none was remembered) but
 * statements of one **theme**, drawn once for the piece (drawTheme):
 * - **Head**: two bars, the hook. Its rhythm is one cell, mostly used in both bars; its notes are the best of a few
 *   dozen drawn (a range of a fifth to an octave, one highest note, steps with a leap or two that turn back).
 * - **Answers**: the head's first bar again, then a long note -- on the fifth or the fourth (open) or on the third or
 *   the fifth (closing).
 * - **Contrast**: two bars on another rhythm, starting where the head has its top.
 * - **Phrases**: head, open answer, head, closing answer; a short one of head and closing answer; one that sets out
 *   from the contrast and comes home. At the peak the later phrases lie an octave higher.
 * - **Chords**: every note is fitted to the chord under it -- chord tones on the strong beats and for the long notes,
 *   no semitone against a chord tone anywhere; a note ends where a new chord would rub it.
 * Monophonic by construction: a note ends before the next begins, except the glide from below, which
 * overlaps so the voice slides instead of retriggering.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include "eph/Score.h"
#include <utility>
#include <vector>

namespace eph
{

/** @brief One note of a theme. */
struct ThemeNote
{
    double m_beat;     ///< its onset in beats from the unit's start
    double m_length;   ///< its length in beats
    int    m_step;     ///< its step on the scale above the tonic, negative below
};

/** @brief A piece's tune, in units of two bars. */
struct LeadTheme
{
    std::vector<ThemeNote> m_head;       ///< the hook
    std::vector<ThemeNote> m_open;       ///< its answer, left open
    std::vector<ThemeNote> m_close;      ///< its answer, closing
    std::vector<ThemeNote> m_contrast;   ///< another figure to come home from
};

/**
 * @name The lead's register, E3 .. D5 (27.12.2026)
 * It was E4 .. D6, E5 on average. The lead tracks of 105 transcriptions lie at F4 (quartiles A#2 .. C#5).
 * @{ */
constexpr int LeadLow = 52;    ///< its lowest note; a tune that lies high over its tonic may go a fifth under it
constexpr int LeadHigh = 74;   ///< its highest; a lifted phrase may go a third over it
/** @} */

/** @brief Where and how a lead plays. */
struct LeadPlan
{
    int                                 m_keyRoot = 9;        ///< pitch class of the key
    int                                 m_scale = 0;          ///< compose.scale order
    int                                 m_low = LeadLow;      ///< lowest note of the register (MIDI)
    int                                 m_high = LeadHigh;    ///< highest note
    float                               m_intensity = 0.5f;   ///< 0..1: density of the phrases, fewer rests
    std::vector<std::pair<double, int>> m_shifts;             ///< the transposer's roots over time (Rack::shifts)
    std::vector<std::pair<double, int>> m_scales;   ///< the scale over time (Score::scaleShifts; empty: @p scale)
    std::vector<std::pair<double, int>> m_chords;   ///< the chord track's degrees over time (empty: the tonic)
    std::vector<std::pair<double, int>> m_kinds;    ///< the chords' kinds over time (planChordKinds; empty: triads)
    const LeadTheme                    *m_theme = nullptr;   ///< the piece's theme (null: one drawn for this call)
    bool                                m_lift = false;      ///< the later phrases an octave higher, where they fit
};

/**
 * @brief Draws a theme.
 * @param[in]     scale      the scale
 * @param[in]     intensity  how busy its rhythm is, 0..1
 * @param[in,out] rng        the random stream
 * @return the theme
 */
LeadTheme drawTheme( int scale, float intensity, Rng &rng );

/**
 * @brief The pitch of a note of the theme's head over a tonic, for fragments of it elsewhere in the piece.
 * @param[in] theme  the theme
 * @param[in] note   the note's index, wrapped
 * @param[in] scale  the scale
 * @param[in] tonic  the pitch of the tonic
 * @return the pitch
 */
int themePitch( const LeadTheme &theme, size_t note, int scale, int tonic );

/**
 * @brief Writes lead phrases between two beats.
 * @param[in,out] score  the score (notes appended, part Lead)
 * @param[in]     plan   register, key, roots and intensity
 * @param[in]     from   first beat (rounded up to a bar)
 * @param[in]     to     last beat; no note reaches past it
 * @param[in,out] rng    the lead's stream
 */
void writeLead( Score &score, const LeadPlan &plan, double from, double to, Rng &rng );

/**
 * @brief Whether @p pitch belongs to the scale on root @p rootPc (for the tests).
 * @param[in] pitch   the note
 * @param[in] rootPc  the root's pitch class
 * @param[in] scale   the scale
 * @return true when the note is in the scale
 */
bool inScale( int pitch, int rootPc, int scale );

}   // namespace eph
