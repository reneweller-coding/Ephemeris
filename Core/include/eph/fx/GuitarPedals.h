/**
 * @file GuitarPedals.h
 * @brief The guitar's pedals (20.10.2026): a compressor, an overdrive and a fuzz, a phaser and a flanger, a chorus, an
 *        optical tremolo -- each after the circuit or the method that leads its field.
 *
 * - **The compressor**: a feed-forward design in the log domain with a soft knee and a smooth branching peak detector
 *   (Giannoulis, Massberg and Reiss, "Digital dynamic range compressor design -- a tutorial and analysis", JAES 60(6),
 *   2012), set as a pedal compressor sets it: quick to catch, slow to let go.
 * - **The overdrive** is the Tube Screamer's clipping stage: a non-inverting op-amp whose feedback holds the diode pair,
 *   its resistor (and the drive pot) and capacitor, its ground leg the resistor and capacitor that set the mid hump at
 *   720 Hz. Its ordinary differential equation is solved implicitly with Newton's method every sample at four times the
 *   rate, the diodes by Shockley's equation (Yeh, Abel and Smith, "Simplified, physically-informed models of distortion
 *   and overdrive guitar effects pedals", DAFx 2007; Yeh, "Digital implementation of musical distortion circuits by
 *   analysis and simulation", PhD, Stanford 2009). Its tone control and level follow.
 * - **The fuzz** is the Big Muff Pi: an input booster, two clipping stages whose diodes sit in the transistor's feedback
 *   (the same implicit solution, driven by current), the passive tone stack that blends a low and a high pass into the
 *   famous scooped middle, the level.
 * - **The phaser** is the MXR Phase 90: four all-pass stages whose resistors are JFETs swept by the LFO, their
 *   resistance by the triode region's law R = Ron / (1 - Vgs / Vp) (as the wave-digital model of DAFx 2024 takes them,
 *   time-varying resistors), with a little feedback.
 * - **The flanger and the chorus** are bucket-brigade delays: a delay swept by a triangle, the BBD's anti-aliasing and
 *   reconstruction filters around it (Holters and Parker, "A combined model for a bucket brigade device and its input
 *   and output filters", DAFx 2018), the flanger with feedback, the chorus two taps apart for the two sides.
 * - **The tremolo** is optical: the LFO lights a lamp, the lamp a light-dependent resistor that shunts the signal; the
 *   resistor follows the light quickly as it brightens and slowly as it dims -- the throb of the old opto circuits. In
 *   its harmonic mode the low and the high band are dimmed in turns.
 * @note Copied from Nacreous `Core/include/cine/fx/GuitarPedals.h` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include <vector>

namespace eph
{

/** @brief The drive pedal (guitar.pedal). */
enum class DrivePedalE : int
{
    OFF,
    OVERDRIVE,   ///< the Tube Screamer
    FUZZ,        ///< the Big Muff Pi
    COUNT
};

/** @brief The modulation pedal (guitar.mod). */
enum class ModPedalE : int
{
    OFF,
    PHASER,    ///< the Phase 90
    FLANGER,   ///< a bucket-brigade flanger
    COUNT
};

/** @brief The tremolo's kind (guitar.trem_shape). */
enum class TremoloE : int
{
    OPTO,       ///< the whole signal dimmed
    HARMONIC,   ///< the low and the high band dimmed in turns
    COUNT
};

/** @brief The feed-forward compressor (see the file comment). */
class PedalCompressor
{
public:
    /**
     * @brief Takes the rate.
     * @param[in] sampleRate  the rate
     */
    void prepare( double sampleRate );
    /**
     * @brief Sets how much it compresses.
     * @param[in] amount  0 off .. 1 a hard squeeze
     */
    void set( float amount );
    /**
     * @brief One sample.
     * @param[in] x  in
     * @return out
     */
    float process( float x );

private:
    double m_sr = 48000.0;    ///< the rate
    float  m_amount = 0.0f;   ///< how much
    float  m_t = -6.0f;       ///< the threshold, dB
    float  m_r = 1.0f;        ///< the ratio
    float  m_makeup = 0.0f;   ///< the make-up, dB
    float  m_aA = 0.0f;       ///< the attack's coefficient
    float  m_aR = 0.0f;       ///< the release's
    float  m_yL = 0.0f;       ///< the detector's state, dB
};

/**
 * @brief A diode pair in an amplifier's feedback, its ordinary differential equation solved implicitly (Yeh 2009):
 *        C dv/dt = i - v / R - 2 Is sinh(v / (n Vt)).
 */
class DiodeFeedback
{
public:
    /**
     * @brief Its parts.
     * @param[in] r   the feedback resistor, Ohm
     * @param[in] c   the feedback capacitor, F
     * @param[in] dt  the step, s
     */
    void set( double r, double c, double dt );
    /** @brief Silence. */
    void reset() { m_v = 0.0; }
    /**
     * @brief One step (backward Euler, Newton's method).
     * @param[in] i  the current driven into the network, A
     * @return the voltage across it
     */
    double process( double i );

private:
    double m_r = 51e3;     ///< the feedback resistor
    double m_c = 51e-12;   ///< the feedback capacitor
    double m_dt = 1e-5;    ///< the time step, s
    double m_v = 0.0;      ///< the voltage across the network
};

/** @brief The drive pedals' fast part (four times the rate) and their tone (see the file comment). */
class DrivePedal
{
public:
    /**
     * @brief Takes the rate (the clipping runs at four times it).
     * @param[in] sampleRate  the base rate
     */
    void prepare( double sampleRate );
    /** @brief Silence. */
    void reset();
    /**
     * @brief Sets the pedal.
     * @param[in] type   DrivePedalE
     * @param[in] gain   the drive (Tube Screamer) or the sustain (Big Muff), 0 .. 1
     * @param[in] tone   the tone, 0 dark .. 1 bright
     * @param[in] level  the output level, 0 .. 1
     */
    void set( int type, float gain, float tone, float level );
    /**
     * @brief One sample at four times the rate: the clipping.
     * @param[in] x  the guitar's voltage
     * @return the clipped voltage
     */
    float fast( float x );
    /**
     * @brief One sample at the base rate: the tone and the level.
     * @param[in] x  the clipped voltage, down at the base rate
     * @return out
     */
    float tone( float x );
    /**
     * @brief Whether a pedal is on.
     * @return true then
     */
    bool on() const { return m_type != static_cast<int>( DrivePedalE::OFF ); }

private:
    double        m_sr = 48000.0;   ///< the rate
    int           m_type = 0;       ///< DrivePedalE
    float         m_gain = 0.5f;    ///< the drive (the sustain)
    float         m_tone = 0.5f;    ///< the tone
    float         m_level = 0.5f;   ///< the level
    double        m_c3 = 0.0;       ///< the Tube Screamer's 47 nF ground leg, its voltage
    double        m_i1 = 0.0;       ///< ... its current last step
    DiodeFeedback m_ts;             ///< the Tube Screamer's feedback
    DiodeFeedback m_muff[2];        ///< the Big Muff's two clipping stages
    double        m_hp[3] = {};     ///< the Big Muff's couplings (one-pole high passes), states
    double        m_hpIn[3] = {};   ///< ... their last inputs
    double        m_kHp = 0.99;     ///< ... their coefficient (100 Hz)
    double        m_lp = 0.0;       ///< the tone's low pass
    double        m_lp2 = 0.0;      ///< the Big Muff's tone stack: its low pass
    double        m_hpT = 0.0;      ///< ... its high pass
    double        m_hpTIn = 0.0;    ///< ... its last input
};

/** @brief The modulation pedal: the Phase 90 or a bucket-brigade flanger (see the file comment). */
class ModPedal
{
public:
    /**
     * @brief Takes the rate.
     * @param[in] sampleRate  the rate
     */
    void prepare( double sampleRate );
    /** @brief Silence. */
    void reset();
    /**
     * @brief Sets the pedal.
     * @param[in] type      ModPedalE
     * @param[in] rateHz    the sweep's rate
     * @param[in] depth     its depth, 0 .. 1
     * @param[in] feedback  the feedback, -1 .. 1
     */
    void set( int type, float rateHz, float depth, float feedback );
    /**
     * @brief One sample.
     * @param[in] x  in
     * @return out
     */
    float process( float x );

private:
    double             m_sr = 48000.0;    ///< the rate
    int                m_type = 0;        ///< ModPedalE
    float              m_rate = 0.5f;     ///< the rate, Hz
    float              m_depth = 0.6f;    ///< the depth
    float              m_fb = 0.2f;       ///< the feedback
    double             m_phase = 0.0;     ///< the LFO, cycles
    double             m_apX[4] = {};     ///< the all-passes' last inputs
    double             m_apY[4] = {};     ///< ... outputs
    double             m_last = 0.0;      ///< the phaser's output last sample (its feedback)
    std::vector<float> m_line;            ///< the flanger's delay
    int                m_write = 0;       ///< ... where it writes
    double             m_lpIn[2] = {};    ///< the BBD's input filter (two poles)
    double             m_lpOut[2] = {};   ///< ... its output filter
    double             m_kLp = 0.5;       ///< ... their coefficient
};

/** @brief The bucket-brigade chorus: two taps swaying against each other, the BBD's filters (see the file comment). */
class BbdChorus
{
public:
    /**
     * @brief Takes the rate.
     * @param[in] sampleRate  the rate
     */
    void prepare( double sampleRate );
    /** @brief Silence. */
    void reset();
    /**
     * @brief One sample.
     * @param[in]  x    in
     * @param[in]  mix  the chorus, 0 .. 1
     * @param[out] l    the left side
     * @param[out] r    the right side
     */
    void process( float x, float mix, float &l, float &r );

private:
    double             m_sr = 48000.0;   ///< the rate
    std::vector<float> m_line;           ///< the delay
    int                m_write = 0;      ///< ... where it writes
    double             m_phase = 0.0;    ///< the LFO, cycles
    double             m_lp[2] = {};     ///< the BBD's filter
    double             m_kLp = 0.5;      ///< ... its coefficient
};

/** @brief The optical tremolo (see the file comment). */
class OptoTremolo
{
public:
    /**
     * @brief Takes the rate.
     * @param[in] sampleRate  the rate
     */
    void prepare( double sampleRate );
    /** @brief Silence and the lamp dark. */
    void reset();
    /**
     * @brief Sets it.
     * @param[in] depth   0 off .. 1 full
     * @param[in] rateHz  the LFO
     * @param[in] shape   TremoloE
     */
    void set( float depth, float rateHz, int shape );
    /**
     * @brief One sample.
     * @param[in] x  in
     * @return out
     */
    float process( float x );

private:
    double m_sr = 48000.0;   ///< the rate
    float  m_depth = 0.0f;   ///< the depth
    float  m_rate = 5.0f;    ///< the rate, Hz
    int    m_shape = 0;      ///< TremoloE
    double m_phase = 0.0;    ///< the LFO, cycles
    double m_lamp[2] = {};   ///< the lamps' glow (the harmonic mode's second one half a cycle on)
    double m_ldr[2] = {};    ///< the resistors' conductance, 0 .. 1
    double m_split = 0.0;    ///< the harmonic mode's band split, its low pass
    double m_kSplit = 0.1;   ///< ... its coefficient (650 Hz)
};

}   // namespace eph
