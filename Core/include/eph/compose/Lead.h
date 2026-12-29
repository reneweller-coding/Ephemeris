/**
 * @file Lead.h
 * @brief Lead solos over the rows (PLAN 6.7).
 *
 * A lead in this music sings above the sequences: long notes with vibrato, a glide into a note from a
 * whole tone below, phrases with rests between -- and a tune that comes back. Since
 * 23.12.2026 the phrases are no longer random walks (every one of them was new, so none was remembered) but
 * statements of one **theme**, drawn once for the piece (drawTheme):
 * - **Head**: two bars, the hook. Its rhythm is one cell, mostly used in both bars; its notes are the best of a few
 *   dozen drawn (a range of a fifth to an octave, one highest note, steps with a leap or two that turn back).
 * - **Answers**: the head's first bar again, then a long note -- on the fifth or the fourth (open) or on the third or
 *   the fifth (closing).
 * - **Contrast**: two bars on another rhythm, starting where the head has its top.
 * - **Phrases** (29.12.2026): four to sixteen bars from ten patterns of these units -- question and answer with the
 *   sequence alone between them, the head said again a step or a third higher, the contrast coming home -- each ending
 *   on a long third or fifth of the chord. One to three make a passage, a breath or two bars apart; between passages
 *   the sequence has the word for four to sixteen bars. Until then they were four or eight bars in a fixed turn of
 *   three.
 * - **The arc**: a solo comes in with its section or four bars after it, sets out calm with short phrases and
 *   long rests, grows denser, takes the octave above at its climax and ends on its longest note (m_arcFrom, m_arcTo).
 * - **Chords**: every note is fitted to the chord under it -- a core tone (coreTones) on the bar line, for the long
 *   notes and wherever the next note does not take it up by step, passing tones between them that keep off the rows'
 *   notes, no semitone against a chord tone anywhere; a note ends where a new chord would rub it or leave it hanging.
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
    bool  m_lift = false;      ///< the solo's climax lies here: an octave higher there, where the tune fits
    float m_arcFrom = 0.2f;    ///< how far on in its arc a solo is at the start: 0 calm, 1 the climax (29.12.2026)
    float m_arcTo = 0.7f;      ///< and at the end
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
 * @brief Writes one short phrase of four bars, the head and its closing answer: the tune hinted at in a build before
 *        the solo, or remembered in a breakdown (29.12.2026).
 * @param[in,out] score  the score (notes appended, part Lead)
 * @param[in]     plan   register, key, roots and theme
 * @param[in]     from   its first beat (rounded up to a bar)
 * @param[in]     to     no note reaches past it; where there is no room nothing is written
 * @param[in,out] rng    the random stream
 */
void writeStatement( Score &score, const LeadPlan &plan, double from, double to, Rng &rng );

/**
 * @brief The nearest tone of the chord a lead note may rest on, for fragments of the theme elsewhere in the piece.
 * @param[in] plan    the lead's plan (register, key, roots, chords)
 * @param[in] beat    the note's beat
 * @param[in] pitch   the pitch wished for
 * @param[in] before  the note before it, which it does not repeat (-1: none)
 * @return the pitch
 */
int leadChordTone( const LeadPlan &plan, double beat, int pitch, int before );

/**
 * @brief Whether @p pitch belongs to the scale on root @p rootPc (for the tests).
 * @param[in] pitch   the note
 * @param[in] rootPc  the root's pitch class
 * @param[in] scale   the scale
 * @return true when the note is in the scale
 */
bool inScale( int pitch, int rootPc, int scale );

}   // namespace eph
