/**
 * @file PresetGroups.h
 * @brief What a group of factory presets is made of (for Presets.cpp, PresetsMore.cpp and the composer's choice).
 *
 * The first sixteen groups of every synth stand in Presets.cpp, their filters, modulations and oscillators in tables
 * of their own. The groups of 25.12.2026 (PresetsMore.cpp) carry everything in one place, and with it how well they
 * fit each style and which row they are for, so the composer knows them without a list of names.
 * @author Rene Weller
 */
#pragma once
#include "eph/Params.h"
#include <vector>

namespace eph::bank
{

/** @brief A knob's range in a group and the axis that moves it: 'A' the adjective's, 'B' the noun's, 'R' a draw. */
struct Axis
{
    int   m_k;      ///< the knob (its index in the module)
    float m_lo;     ///< the low end of its range in the group
    float m_hi;     ///< the high end
    char  m_axis;   ///< what moves it: 'A' the adjective, 'B' the noun, 'R' a draw
};

/** @brief A filter a group's presets may take: the model, the range of its mode, and how much filter FM. */
struct FilterChoice
{
    int   m_model;    ///< the filter model (Filters.h)
    float m_modeLo;   ///< the low end of its mode's range
    float m_modeHi;   ///< ... the high end
    float m_fm;       ///< how much filter FM
};

/** @brief A knob a modulation sets, by key, drawn from its range. In an atom of modulation "lfo@_..." is the LFO the
 *         atom is given, "mod#_..." its slot of the matrix, and a source of -1 that LFO. */
struct KnobRange
{
    const char *m_key;   ///< the knob's key ("lfo@_rate", "mod#_amount" ...)
    float       m_lo;    ///< the low end of its range
    float       m_hi;    ///< ... the high end
};

/** @brief A modulation a group's presets may carry: how often, and its knobs. */
struct ModRecipe
{
    float                  m_chance;   ///< how often a preset of the group carries it, 0..1
    std::vector<KnobRange> m_knobs;    ///< the knobs it sets
};

/** @brief A VCO a group's presets may take: the model, hard sync (VCO 2's interval and the filter envelope's sweep of
 *         it, the Prophet's Poly-Mod), and cross mod. Without sync the interval sets VCO 2 apart (an octave). */
struct VcoChoice
{
    int   m_model;    ///< the VCO model (Vco.h)
    bool  m_sync;     ///< hard sync
    float m_osc2Lo;   ///< VCO 2's interval: the low end of its range, semitones
    float m_osc2Hi;   ///< ... the high end
    float m_sweep;    ///< the filter envelope's sweep of it (the Prophet's Poly-Mod)
    float m_cross;    ///< cross mod
};

/** @brief A wavetable of the pad synth and the range of its place. */
struct PolyTable
{
    const char *m_table;   ///< the table's name
    float       m_posLo;   ///< the low end of its place's range
    float       m_posHi;   ///< ... the high end
};

/** @brief Which row a group of the modular voice is for; which part one of the guitar. */
enum class RowPartE
{
    NONE,      ///< no row's: another synth
    BASS,      ///< the bass row (the foundation: no modulation of the pitch)
    MAIN,      ///< the main sequence
    COUNTER,   ///< the counter rows after it
    LINE,      ///< the guitar over the sequences: the lead's sections
    PULSE,     ///< the guitar as a sequence, muted, into the echo
    SWELL,     ///< the guitar where no sequence runs, each note out of nothing
};

/** @brief A group with all that belongs to it. */
struct MoreGroup
{
    const char               *m_name;         ///< the group's name
    int                       m_adjectives;   ///< which of the synth's four adjective rows it uses
    const char               *m_nouns[8];     ///< its eight nouns
    float                     m_fit[5];       ///< how well it fits Cosmic, Doom, Melodic, Modern, Drift (0: not at all)
    RowPartE                  m_part;         ///< the row it is for
    std::vector<Axis>         m_axes;         ///< its knobs
    std::vector<FilterChoice> m_filters;      ///< the filters it draws from (none: the axes' or the default)
    std::vector<ModRecipe>    m_mods;         ///< the modulation that makes it what it is
    std::vector<VcoChoice>    m_vcos;         ///< the oscillators it draws from
    std::vector<PolyTable>    m_tables;       ///< the pad synth's tables it draws from instead of its axis
};

/**
 * @brief The groups of 25.12.2026 of a synth, behind its first sixteen.
 * @param[in] module  the synth
 * @return its further groups, empty for a synth without any
 */
const std::vector<MoreGroup> &moreGroups( ModuleE module );

/**
 * @brief The index of a wavetable by name (Wavetable.h), as a knob value.
 * @param[in] name  the wavetable's name
 * @return its index as a knob value
 */
float tableOf( const char *name );

}   // namespace eph::bank
