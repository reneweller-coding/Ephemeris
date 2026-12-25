/**
 * @file GuitarAmp.h
 * @brief The guitar amplifier (20.10.2026): two triode stages, the Bassman tone stack, a push-pull power stage with sag
 *        and presence, the output transformer, the speaker's load and the cabinet -- each after its physics.
 *
 * **The preamp**: two common-cathode 12AX7 stages, the plate current by Koren's triode equations ("Improved VT models
 * for SPICE simulations", Glass Audio 1996; the WDF triode family of D'Angelo, Pakarinen and Välimäki, IEEE TASLP
 * 21(2), 2013, uses them too), read from a table built once and solved at the plate node by Newton's method every
 * sample; the cathode's bypassed resistor and the grid's coupling capacitor are states. The grid draws current when
 * driven positive, charges its coupling capacitor and shifts the bias -- the blocking distortion of a cranked amp. The
 * preamp's gain pot sits between the stages.
 *
 * **The tone stack** is the '59 Fender Bassman's, its third-order transfer function from its components and the three
 * pots (Yeh and Smith, "Discretization of the '59 Fender Bassman tone stack", DAFx 2006), by the bilinear transform:
 * the controls interact, and the middle scoops as it does.
 *
 * **The power stage**: a push-pull pair in class AB (each half a smooth three-halves-power law, the crossover where
 * both are near cut-off), the supply sagging under the average current (the compression a valve rectifier gives), the
 * negative feedback taken through a low pass whose corner the presence moves (less feedback in the treble: brighter).
 * All of the above runs at four times the rate (Oversample.h), so the clipping's partials do not fold back.
 *
 * **The output transformer**: the primary inductance's high pass, steepening as the core saturates at low
 * frequencies and high level (the anhysteretic part of Jiles and Atherton's magnetisation, as Holters and Zölzer use it,
 * DAFx 2016), and the leakage's low pass. **The speaker's load**: a valve stage of high output impedance follows the
 * speaker's impedance -- a bump at its resonance, a rise with its coil's inductance --, less the more feedback.
 *
 * **The cabinet**: the loudspeaker's response from its physics rather than a recording -- the box's high pass at the
 * speaker's resonance (open back looser, closed tighter), the cone's break-up peaks and dip, the steep fall above them
 * (Thiele and Small; the measured shapes of 12-inch guitar speakers) --, the microphone towards the cone's edge darker,
 * further away with the floor's reflection.
 * @note Copied from Nacreous `Core/include/cine/fx/GuitarAmp.h` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#pragma once
#include "eph/Oversample.h"

namespace eph
{

/** @brief The cabinets (guitar.cab). */
enum class CabE : int
{
    OPEN_1X12,     ///< an open-back 1x12 combo: loose bass, sweet top
    CLOSED_2X12,   ///< a closed 2x12: tighter, a bump at 120 Hz
    CLOSED_4X12,   ///< a closed 4x12 with British speakers: the low-mid push, a hard 2 kHz
    COUNT
};

/** @brief The amplifier's knobs (guitar:: in Params.h). */
struct AmpSettings
{
    float m_gain = 0.35f;       ///< the preamp's gain pot, 0 .. 1
    float m_bass = 0.5f;        ///< the tone stack, 0 .. 1
    float m_mid = 0.5f;         ///< ...
    float m_treble = 0.5f;      ///< ...
    float m_presence = 0.3f;    ///< the power stage's presence, 0 .. 1
    float m_master = 0.4f;      ///< the power stage's drive, 0 .. 1
    float m_sag = 0.4f;         ///< the supply's sag, 0 .. 1
    int   m_cab = 1;            ///< CabE
    float m_mic = 0.3f;         ///< the microphone, the cone's centre 0 .. its edge 1
    float m_micDist = 0.2f;     ///< its distance, close 0 .. a metre 1
    float m_extraDriveDb = 0;   ///< more preamp gain from the matrix, dB
};

/** @brief One common-cathode 12AX7 stage (see the file comment). */
class TriodeStage
{
public:
    /**
     * @brief The stage's parts.
     * @param[in] coupled  whether a coupling capacitor (22 nF) and a grid leak (1 MOhm) feed the grid
     * @param[in] dt       the time step, s (four times the rate)
     */
    void prepare( bool coupled, double dt );
    /** @brief Settles at the operating point. */
    void reset();
    /**
     * @brief One step.
     * @param[in] source  the voltage driving the grid's network
     * @return the plate's voltage
     */
    double process( double source );
    /**
     * @brief The plate's voltage at rest.
     * @return the voltage
     */
    double restPlate() const { return m_vp0; }

private:
    bool   m_coupled = false;       ///< a coupling capacitor in front
    double m_dt = 1.0 / 192000.0;   ///< the time step, s
    double m_vk = 1.0;              ///< the cathode's voltage
    double m_vp = 200.0;            ///< the plate's
    double m_vcc = 0.0;             ///< the coupling capacitor's
    double m_vg = 0.0;              ///< the grid's
    double m_vp0 = 200.0;           ///< the plate at rest
    double m_vk0 = 1.0;             ///< the cathode at rest
};

/** @brief The guitar amplifier (see the file comment). Mono. */
class GuitarAmp
{
public:
    /**
     * @brief Takes the rate, designs the filters, settles the valves.
     * @param[in] sampleRate  the rate
     */
    void prepare( double sampleRate );
    /** @brief Silence at the operating point. */
    void reset();
    /**
     * @brief Takes the knobs (the tone stack and the cabinet redesigned where they changed).
     * @param[in] s  the knobs
     */
    void set( const AmpSettings &s );
    /**
     * @brief Renders @p n samples in place: the guitar's voltage in, the microphone's signal out.
     * @param[in,out] x  the samples
     * @param[in]     n  how many
     */
    void process( float *x, int n );
    /**
     * @brief A test aid: the tone stack's magnitude response at @p hz for the knobs set.
     * @param[in] hz  the frequency
     * @return |H|
     */
    double toneStackMagnitude( double hz ) const;

private:
    /** @brief A second-order section (direct form II transposed). */
    struct Biquad
    {
        double b0 = 1;   ///< the numerator
        double b1 = 0;   ///< ...
        double b2 = 0;   ///< ...
        double a1 = 0;   ///< the denominator (a0 = 1)
        double a2 = 0;   ///< ...
        double z1 = 0;   ///< the states
        double z2 = 0;   ///< ...
        /**
         * @brief One sample.
         * @param[in] x  the input
         * @return the output
         */
        double process( double x )
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    /**
     * @brief Designs a peak, a high pass or a low pass (Bristow-Johnson's cookbook).
     * @param[out] f     the section
     * @param[in]  kind  0 peak, 1 high pass, 2 low pass, 3 high shelf
     * @param[in]  hz    the frequency
     * @param[in]  q     the quality
     * @param[in]  db    the gain (peak, shelf)
     * @param[in]  sr    the rate
     */
    static void design( Biquad &f, int kind, double hz, double q, double db, double sr );
    /** @brief The tone stack's coefficients from the pots. */
    void designStack();
    /** @brief The cabinet's and the speaker load's sections from the knobs. */
    void designCab();
    /**
     * @brief One sample at four times the rate: the preamp, the tone stack, the power stage, the transformer.
     * @param[in] x  the guitar's voltage
     * @return the transformer's secondary, normalised
     */
    float fast( float x );

    double       m_sr = 48000.0;       ///< the rate
    AmpSettings  m_s;                  ///< the knobs
    bool         m_designed = false;   ///< prepared
    TriodeStage  m_v1;                 ///< the preamp's first stage
    TriodeStage  m_v2;                 ///< ... its second
    double       m_hpPre = 0.0;        ///< the coupling into the tone stack, its state
    double       m_hpPreIn = 0.0;      ///< ... its last input
    double       m_kHp = 0.999;        ///< ... its coefficient
    double       m_sb[4] = {};         ///< the tone stack's numerator
    double       m_sa[4] = {};         ///< ... its denominator
    double       m_sx[3] = {};         ///< ... its last inputs
    double       m_sy[3] = {};         ///< ... its last outputs
    double       m_gainK = 0.03;       ///< the gain pot's factor (its taper, the matrix's drive)
    double       m_driveK = 0.02;      ///< the power stage's drive (the master)
    double       m_presK = 0.5;        ///< the presence's low pass coefficient
    double       m_sagK = 0.0;         ///< the sag's averaging coefficient
    double       m_sag = 0.0;          ///< the supply's average current
    double       m_fb = 0.0;           ///< the feedback's low pass
    double       m_flux = 0.0;         ///< the transformer's core flux
    Biquad       m_leak;               ///< the transformer's leakage low pass
    Biquad       m_load[2];            ///< the speaker's load: its resonance, its coil
    Biquad       m_cab[7];             ///< the cabinet
    float        m_floor[64] = {};     ///< the microphone's floor reflection
    int          m_floorAt = 0;        ///< ... where it writes
    int          m_floorDelay = 40;    ///< ... its delay, samples
    float        m_floorGain = 0.0f;   ///< ... its gain
    Oversampler4 m_os;                 ///< four times the rate
};

}   // namespace eph
