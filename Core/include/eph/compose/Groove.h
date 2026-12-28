/**
 * @file Groove.h
 * @brief The groove of a sequence phase (28.12.2026): one bar of sixteenths that says how heavy each of them is, and all
 *        rows play by it.
 *
 * Before, every row drew its own accents, nearly as loud as the notes between them, and its lanes of timbre ran in lengths
 * of 3, 5, 7 or 12 steps: no accent ever came back, and at the peak 99 % of the sixteenths were filled alike. In 79
 * recordings of the school with a clear grid the accents return with the bar (95 % of them after 4, 8 or 16 sixteenths),
 * and what they return to is mostly a skeleton of eighths with soft sixteenths between (58 %), or dotted figures (18 %).
 * They have no swing: the sixteenths between lie on the grid to a millisecond, so nothing is moved in time here.
 * The tones of a row may still run against the bar in a length of their own; the weight stays with the bar.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include "eph/Params.h"

namespace eph
{

constexpr int GrooveSteps = 16;   ///< sixteenths in the bar of a groove

/** @brief How the bass row runs through the bar. */
enum class BassFeelE : int
{
    RUNNING,   ///< sixteenths, as its pattern has them
    EIGHTHS,   ///< the chugging eighths, now and then a sixteenth before a beat
    GALLOP,    ///< an eighth and two sixteenths
    PUSH,      ///< the groove's own figure and the sixteenths that lead into it
    COUNT
};

/** @brief The groove of a phase. */
struct Groove
{
    float     m_depth = 0.0f;                ///< how much the rows follow it, 0 (not at all) .. 1
    float     m_level[GrooveSteps] = {};     ///< how heavy each sixteenth of the bar is, 0..1
    unsigned  m_figure = 0;                  ///< the sixteenths that carry the figure, bit 0 the downbeat
    unsigned  m_accent = 0;                  ///< those of them that are accented
    unsigned  m_air = 0;                     ///< sixteenths the bass and the main sequence both leave free
    unsigned  m_pickups = 0;                 ///< sixteenths before a beat the eighths' bass plays
    BassFeelE m_bass = BassFeelE::RUNNING;   ///< how the bass runs
    bool      m_dotted = false;              ///< a dotted figure: the counter rows answer half a bar later
    /**
     * @brief The sixteenth of the bar @p beat falls into, for row @p row: the bass and the main sequence stand on the
     *        groove, the counter rows answer it an eighth or a beat later (half a bar where the figure is dotted).
     * @param[in] beat  the beat
     * @param[in] row   the row's index
     * @return the place in the groove, 0..15
     */
    int place( double beat, int row ) const;
    /**
     * @brief Whether the bass feel @p m_bass plays the sixteenth @p k.
     * @param[in] k  the sixteenth of the bar
     * @return true where the bass may sound
     */
    bool bassPlays( int k ) const;
};

/**
 * @brief A groove for a phase.
 * @param[in]     style  the style
 * @param[in]     depth  how much the rows follow it (compose.groove)
 * @param[in,out] rng    the random stream
 * @return the groove
 */
Groove drawGroove( StyleE style, float depth, Rng &rng );

}   // namespace eph
