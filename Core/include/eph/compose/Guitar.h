/**
 * @file Guitar.h
 * @brief What the electric guitar plays in a piece (25.12.2026).
 *
 * The guitar has been in this music from its start: Edgar Froese's solos over Tangerine Dream's sequences, Manuel
 * Goettsching's echo guitar, which is a sequencer of its own, Michael Hoenig's and Ashra's swells. It gets no line of its
 * own invention here: it takes notes the piece already has, so what is in key, on the chord and in the form stays so. A
 * piece that has it gives it one of three parts:
 * - **Line** (GuitarPartE::LINE): it takes the lead's sections over, all of them or every other one, so that synth and
 *   guitar answer each other. The lead's glides from below become slides on the string, the long notes get the finger's
 *   vibrato, some of those reached by a step are bent up to.
 * - **Pulse** (PULSE): it takes a counter row over for a build or the peak, under the palm, the accents open, into the
 *   tape echo; before and after the row's own voice plays the figure. The row moves by octaves to where a hand plays.
 * - **Swell** (SWELL): where no sequence runs -- the atmosphere, the breakdowns, the bridges, the coda -- it plays the
 *   highest note of the pads' chords, there or an octave above, each brought in out of nothing.
 *
 * Whether a piece has a guitar is the style's chance or the user's word (compose.guitar). The fingering comes last
 * (fingerGuitar), when the sound and with it the tuning is known: a hand that stays where it is as long as it can.
 * @author Rene Weller
 */
#pragma once
#include "eph/Params.h"
#include "eph/Score.h"
#include "eph/compose/Form.h"
#include <cstdint>

namespace eph
{

/** @brief What the guitar does in a piece. */
enum class GuitarPartE : int
{
    NONE = 0,   ///< it is not there
    LINE,       ///< the lead's sections
    PULSE,      ///< a counter row under the palm
    SWELL       ///< the pads' highest note, swelling
};

/**
 * @brief Gives the guitar its part: notes of the score move to it (line, pulse) or are doubled by it (swell).
 * @param[in,out] score     the score, complete but for the guitar
 * @param[in]     form      the form
 * @param[in]     style     the style (its chance of a guitar, and which part)
 * @param[in]     use       compose.guitar: 0 by style, 1 never, 2 always
 * @param[in]     counters  how many counter rows play (rows 2 ..)
 * @param[in]     seed      its own stream
 * @return its part
 */
GuitarPartE writeGuitar( Score &score, const PieceForm &form, StyleE style, int use, int counters, uint64_t seed );

/**
 * @brief The fingering: a string for every note of the guitar, on the tuning its sound has.
 * @param[in,out] score   the score
 * @param[in]     tuning  the tuning
 */
void fingerGuitar( Score &score, TuningE tuning );

}   // namespace eph
