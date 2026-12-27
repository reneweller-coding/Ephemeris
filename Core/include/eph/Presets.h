/**
 * @file Presets.h
 * @brief Factory sound presets for every synth (25.09.2026, after Phosphene's SoundPresets and the names of
 *        Noctuary's presets): 1024 and more per synth -- the modular voice of the rows, the lead, the drone, the tape
 *        keys, the string machine, the pad synth, the drums, the atmosphere and the guitar.
 *
 * **How they are made.** Each synth has sixteen groups and more (Presets.cpp; since 25.12.2026 PresetsMore.cpp: 48 for
 * the rows' voice, 32 for the lead and the pad, 28 for the tape keys and the string machine, 25 for the guitar, 24 for the
 * drone, 16 for the drums and the atmosphere) -- "Ladder Bass", "Glass Arp", "Cathedral Choir", "Slow Swell" ... -- and each
 * group sixty-four presets.
 *
 * Until 27.12.2026 those stood on an eight by eight grid: a group moved a few knobs in even steps, and what it did not name kept
 * its default, so its sixty-four were hard to tell apart. Now a group says what its sounds have in common (its ranges, Group),
 * and beyond that every preset is a free draw over the whole synth: waves, second oscillator, filter, envelopes, the pads'
 * second body and motion, modulations (widenVoice, widenPad ... in Presets.cpp). A hundred draws a group are played and
 * measured (Tests/PresetPool.h), and Tools/preset_select.py keeps the sixty-four that sound least alike, never one that
 * whistles far over its keys, is hardly there, or dies under a held note. PresetPicks.inl holds the numbers of the draws kept.
 * The atmosphere alone keeps its grid: the composer moves it.
 *
 * The name says where a sound lies: the adjective runs from dark to bright as measured ("Umbral", "Midnight", ... "Radiant"),
 * the noun is one of the group's own ("Keel", "Anchor", "Engine" ...), so every name is two words and unique within its synth.
 *
 * **What they leave alone.** A preset is the sound, not the mix: level, pan, the sends, the low cut, the
 * distance, the drone's auto pan, the tape keys' spread stay where the mix and the composer put them; so do
 * the atmosphere's amounts (wind, sweeps, bleeps, grains), which the composer moves along the form.
 *
 * **How loud they are.** Each carries what brings it to the loudness of its synth's middle preset (m_trimDb,
 * 23.12.2026; measured on a short phrase by testPresetTrims, PresetTrims.inl). It belongs to the sound: the engine adds it
 * to the voice's fader as it plays (Engine::played), the knob stays where the mix or a hand has put it (until 25.12.2026
 * it stood on the knob, and in the plugin it added up from piece to piece).
 *
 * **Tuning.** Nothing a preset sets moves the pitch away from the rest: there is no transposition among the
 * knobs, the detune stays between 0 and 3 cents in the foundation (the drone, the bass groups: the pure
 * intervals of the dark-ambient addon) and at most 12 elsewhere, the drift at most 7, the lead's vibrato at
 * most 40 cents, the tape's wow, flutter and motor load inside the range of their defaults.
 * @author Rene Weller
 */
#pragma once
#include "eph/Params.h"
#include <string>
#include <utility>
#include <vector>

namespace eph
{

/** @brief One preset: its group (a submenu), its name, and the values it sets (knob index in its module, value). */
struct SoundPreset
{
    std::string m_group;   ///< its group (a submenu)
    std::string m_name;    ///< its name
    std::vector<std::pair<int, float>>
          m_values;          ///< every knob it sets (all but presetLeaves), by index in the module
    float m_trimDb = 0.0f;   ///< what brings it to the loudness of its synth's middle preset (PresetTrims.inl), dB
};

/**
 * @brief The factory presets of a synth: Module::Voice, Lead, Drone, Tape, Strings, Poly, Drums, Atmos or Guitar; empty for
 *        any other module. Built once, thread-safe.
 * @param[in] module  the module
 * @return its factory presets
 */
const std::vector<SoundPreset> &factoryPresets( ModuleE module );

/**
 * @brief A sound as it is drawn, chosen for the bank or not (Tools/preset_select.py chooses: PresetPicks.inl).
 * @param[in] module     the synth: the rows' voice, the lead, the drone, the tape keys, the strings or the pads
 * @param[in] group      the synth's group, from 0
 * @param[in] candidate  the number of the draw, 0..32767; -1 .. -64: the places of the grid the bank was until 27.12.2026
 * @return the sound, its name not yet its own
 */
SoundPreset presetCandidate( ModuleE module, int group, int candidate );

/**
 * @brief Whether a preset leaves knob @p k of @p module alone (the mix, the composer's amounts).
 * @param[in] module  the module
 * @param[in] k       the knob's index within the module
 * @return true when presets leave it alone
 */
bool presetLeaves( ModuleE module, int k );

/**
 * @brief The fader a preset's loudness trim (SoundPreset::m_trimDb) corrects: the row's for the voice of a row, else the
 *        synth's own.
 * @param[in] params    the parameters
 * @param[in] module    the preset's module
 * @param[in] instance  its instance
 * @return the parameter id of the level knob, -1 for a module without one
 */
int presetLevel( const ParamStore &params, ModuleE module, int instance );

/**
 * @brief The values a preset gives every knob of its module it does not leave: its own, the defaults for the
 *        rest -- the whole sound, so a preset sounds the same whatever was loaded before.
 * @param[in] module  the preset's module
 * @param[in] preset  the preset
 * @return (parameter id, value) for every knob the preset sets
 */
std::vector<std::pair<int, float>> presetKnobs( ModuleE module, const SoundPreset &preset );

/**
 * @brief Whether a preset is the foundation: the drone, or a bass of the rows' modular voice. Nothing moves its pitch.
 * @param[in] module  the preset's module
 * @param[in] preset  the preset
 * @return true if it is
 */
bool presetIsFoundation( ModuleE module, const SoundPreset &preset );

/**
 * @brief The knobs a preset of @p module sets, as they stand on @p instance, as `key=value` lines (a user preset).
 * @param[in] params    the parameters
 * @param[in] module    the module
 * @param[in] instance  its instance
 * @param[in] trimDb    the loudness trim it is heard with, dB
 * @return the knobs as key=value lines, the trim as "trim=..."
 */
std::string presetText( const ParamStore &params, ModuleE module, int instance, float trimDb = 0.0f );

/**
 * @brief A user preset read back from such lines; false if none of them belongs to @p module.
 * @param[in]  module  the module
 * @param[in]  name    the preset's name
 * @param[in]  text    the key=value lines
 * @param[out] out     the preset read
 * @return false when no line belongs to the module
 */
bool presetFromText( ModuleE module, const std::string &name, const std::string &text, SoundPreset &out );

/**
 * @brief Applies @p preset to instance @p instance of @p module in @p params (the offline tools and the tests).
 * @param[in,out] params    the knobs, set here
 * @param[in]     module    the module
 * @param[in]     instance  its instance
 * @param[in]     preset    the preset
 */
void applyPreset( ParamStore &params, ModuleE module, int instance, const SoundPreset &preset );

}   // namespace eph
