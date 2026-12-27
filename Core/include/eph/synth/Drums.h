/**
 * @file Drums.h
 * @brief A small analogue drum kit for the styles that have drums (PLAN 5.7: "Melodic", "Modern").
 *
 * PLAN 4 meant to copy Phosphene's percussion kit. It is not copied: that kit is twelve lanes of five
 * engines tied to Phosphene's parameter tables, its harmony and a psytrance rhythm module, and this music
 * wants a handful of sounds late in a piece. This kit is eight instruments, one voice each, the classic
 * analogue recipes:
 * Since 27.12.2026 every instrument has knobs of its own (DrumSettings); the defaults are the recipes below.
 * - **kick**: a sine whose pitch falls from about 170 Hz to `kickHz` in some tens of milliseconds, a
 *   quarter- to half-second decay, a click, a little drive;
 * - **snare**: two sine modes (180 and 330 Hz) and band-passed noise;
 * - **hats**: six square waves at the TR-808's metal frequencies, band-passed high, short (closed) or
 *   long (open; the closed chokes it);
 * - **toms**: sines falling onto a pitch the composer gives (the root or the fifth of the moment);
 * - **rim** and **shaker**: a click with a short tone, and band-passed noise with a soft attack.
 * Notes arrive as General MIDI numbers (36 kick, 38 snare, 42/46 hats, 45/48 toms, 37 rim, 70 shaker),
 * so the MIDI export and the render agree.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include <cstdint>

namespace eph
{

/** @brief Settings for the following samples. */
struct DrumSettings
{
    float m_kickHz = 50.0f;   ///< the register the kick's pitch ends in (on the root nearest it: DrumKit::kickOnRoot)
    float m_decay = 1.0f;     ///< scales every decay
    float m_tone = 0.5f;      ///< 0 dark .. 1 bright (hats, snare noise)
    /** @name Each instrument's own (27.12.2026; Params.h, drums::KICK_DECAY and on)
     *  @{ */
    float m_kickDecay = 1.0f;      ///< a factor
    float m_kickSweep = 170.0f;    ///< where the pitch falls from, Hz
    float m_kickFall = 0.035f;     ///< how fast, s
    float m_kickClick = 0.6f;      ///< the click
    float m_kickDrive = 1.8f;      ///< the drive
    float m_kickShape = 0.0f;      ///< sine .. triangle
    float m_snareTune = 1.0f;      ///< a factor on the modes
    float m_snareNoise = 0.5f;     ///< skin .. wires
    float m_snareDecay = 1.0f;     ///< a factor
    float m_snareColour = 1.0f;    ///< a factor on the noise's band
    float m_hatTune = 1.0f;        ///< a factor on the squares
    float m_hatNoise = 0.2f;       ///< metal .. noise
    float m_hatDecay = 1.0f;       ///< a factor
    float m_tomDecay = 1.0f;       ///< a factor
    float m_tomFall = 0.5f;        ///< octaves, roughly
    float m_tomSkin = 0.0f;        ///< the stroke's noise and a second mode
    float m_rimTune = 1.0f;        ///< a factor
    float m_shakerColour = 1.0f;   ///< a factor on the band
    /** @} */
};

/** @brief The kit; stereo out. */
class DrumKit
{
public:
    /**
     * sample rate and the noise's seed
     * @param[in] sampleRate  the sample rate in Hz
     * @param[in] seed        the noise's seed
     */
    void prepare( double sampleRate, uint64_t seed );
    /**
     * call at every 32-sample cell
     * @param[in] s  the settings
     */
    void set( const DrumSettings &s );
    /**
     * @brief Strikes the instrument of General MIDI note @p note; toms take @p tomHz as their pitch, and the kick ends
     *        on the root @p rootPc (kickOnRoot).
     *
     * 03.12.2026: the kick ended on its knob's Hz, a note of its own -- 44.3 Hz, F1 +26 cents, under a piece in A
     * minor, a minor sixth or second against the bass and a quarter of a semitone off the grid (harmony_check). It now
     * ends on the root of the moment, as the toms do; the knob keeps the register.
     * @param[in] note      the General MIDI note
     * @param[in] velocity  the velocity, 0..1
     * @param[in] tomHz     the toms' pitch in Hz
     * @param[in] rootPc    the pitch class of the root of the moment (0 = C); negative: the kick on the knob's Hz
     */
    void hit( int note, float velocity, float tomHz, int rootPc = -1 );
    /**
     * @brief The kick's end pitch: the root @p rootPc in the octave nearest to the Kick Pitch knob @p knobHz -- at most
     *        a tritone from it, so the knob still sets how deep the kick is.
     * @param[in] knobHz  the Kick Pitch knob, Hz
     * @param[in] rootPc  the pitch class of the root (0 = C); negative: none
     * @return the end pitch in Hz; @p knobHz for a negative root
     */
    static float kickOnRoot( float knobHz, int rootPc );
    /**
     * whether anything still rings
     * @return true while anything rings
     */
    bool active() const;
    /**
     * @brief Renders @p n samples into @p L and @p R (overwritten).
     * @param[out] L  receives the left channel (overwritten)
     * @param[out] R  receives the right channel (overwritten)
     * @param[in]  n  how many samples
     */
    void process( float *L, float *R, int n );

private:
    /** @brief The kit's instruments. */
    enum InstE
    {
        KICK,
        SNARE,
        CLOSED,
        OPEN,
        TOM_LOW,
        TOM_HIGH,
        RIM,
        SHAKER,
        INSTS
    };
    /** @brief One instrument sounding. */
    struct Voice
    {
        double m_age = 1e9;         ///< seconds since the hit
        float  m_velocity = 0.0f;   ///< its velocity, 0..1
        double m_phase = 0.0;       ///< its tone's phase
        double m_phase2 = 0.0;      ///< its second tone's phase
        float  m_hz = 100.0f;       ///< its pitch, Hz (the kick: where it ends, set at the hit)
        Svf    m_bp;                ///< its noise's band pass
    };
    /**
     * @brief White noise, -1 .. 1.
     * @return a white noise sample, -1 .. 1
     */
    float noise() { return m_rng.bipolar(); }
    double       m_sr = 48000.0;    ///< the sample rate, Hz
    DrumSettings m_s;               ///< the settings
    Voice        m_v[INSTS];        ///< the instruments
    double       m_metal[6] = {};   ///< the hats' six square phases
    Svf          m_hatBp;           ///< the hats' band pass
    Svf          m_hatHp;           ///< the hats' high pass
    Rng          m_rng;             ///< the noise's stream
};

}   // namespace eph
