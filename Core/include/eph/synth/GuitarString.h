/**
 * @file GuitarString.h
 * @brief The electric guitar's string and its pickups (20.10.2026; the user: "Bitte verwende für alle einzelnen
 *        Bausteine den jeweiligen SOTA."): a bidirectional digital waveguide in two polarisations with dispersion and
 *        tension modulation, plucked by a plectrum that slips off it, heard by magnetic pickups through the circuit of
 *        coil, cable and pots.
 *
 * **The string** is the digital waveguide of Smith (1992) in its bidirectional form, two delay lines of half the period
 * meeting at the nut (a rigid, inverting end) and at the bridge, where the reflection carries the losses and the
 * stiffness. Following Karjalainen, Välimäki and Tolonen ("Plucked-string models: from the Karplus-Strong algorithm to
 * digital waveguides and beyond", CMJ 22(3), 1998) it vibrates in **two polarisations**, vertical and horizontal, a
 * little apart in tuning and loss and coupled at the bridge, which gives a guitar note its two-stage decay and its life.
 * The lines are read at a fractional length by third-order Lagrange interpolation (Laakso, Välimäki, Karjalainen and
 * Laine 1996), which may move: the **tension modulation** of Tolonen, Välimäki and Karjalainen ("Modeling of tension
 * modulation nonlinearity in plucked strings", IEEE TSAP 8(3), 2000) shortens it with the string's elongation, so a
 * hard pluck starts sharp and settles. The **loss** is a one-pole low pass at the bridge (Välimäki, Huopaniemi,
 * Karjalainen and Jánosy 1996) whose gain and pole give the fundamental its ring and the upper partials a shorter one;
 * the **dispersion** of the stiff string, f_n = n f0 sqrt(1 + B n^2), two first-order all-passes designed to fit the
 * partials' delays (after Rauhala and Välimäki, "Tunable dispersion filter design for piano synthesis", IEEE SPL 13(5),
 * 2006).
 *
 * **The pluck** is the displacement the pick leaves -- a triangle peaking at the picking point, its corner rounded the
 * softer the pick (a pick or a finger) -- added to where the string is, so a string still ringing is plucked again from
 * there. Since 21.10.2026 the string is let go over the pick's slip rather than in one sample: the triangle grows in
 * over 0.12 ms (a hard pick) to 0.7 ms (a finger), a raised cosine -- the plectrum as a spring that lets go once its
 * force is reached (Smith, "Physical Audio Signal Processing", plucking), its release finite as a real pick's is.
 * Set in one sample, the pickups, which hear the flux's change, heard every stroke as an impulse 25 dB over the note,
 * a click to 16 kHz on each tremolo stroke; the slip keeps the triangle's partials below a few kilohertz and takes the
 * highs off the click. (A held contact -- the pick as a junction on the waveguide, after Cuzzucoli and Lombardo and
 * Eckerholm and Evangelista, DAFx 2008 -- was tried and set aside: in displacement waves a held deflection is a pair
 * of ramps growing without end, and a pick that held the string for a few milliseconds left it 60 cents sharp.)
 * With the slip, the short noise of the pick leaving the string, its highs softened.
 *
 * **The touch** (part two, 20.10.2026): a finger resting on the string at a point pulls the displacement there towards
 * rest, half into each direction of travel -- a lossy junction. The modes with a node there do not move there and pass
 * untouched: a finger at a twelfth of the string's length leaves the modes that have a node there, the natural
 * harmonic (Jaffe and Smith's string model, CMJ 7(2), 1983, damps a point the same way). A hand's edge by the bridge,
 * lighter and held, is the palm mute.
 *
 * **The bow** -- post-rock bows its guitars -- after McIntyre, Schumacher and Woodhouse ("On the oscillations of
 * musical instruments", JASA 74(5), 1983): at the bowing point the friction drives the string's velocity towards the
 * bow's, strongly while they stick, weakly once the string slips, the hyperbolic friction curve as Smith's reflection
 * table ("Physical Audio Signal Processing", the bowed string; the STK's BowTable), its slope from the pressure. The
 * velocity the bow adds is integrated into the displacement the lines carry, so the Helmholtz corner forms and
 * circulates. **The EBow** is a loop of its own: a sensing coil hears the string's velocity, a small amplifier (a band
 * pass of two poles at 1.2 kHz, a limiter that holds the swing) drives the coil beside it, 20 mm on -- its force
 * following the velocity, so the displacement it adds follows the sensed displacement. The polarity can be reversed,
 * as the EBow's harmonic switch does; in this waveguide that did not settle on a musical partial (over the octave's
 * node the loop died at every gain the coils' direct path allows, between the pickups it whistled on the tenth
 * partial), so the guitar plays its harmonic mode as players hold an octave with an EBow: a light finger on the node
 * (Guitar.h).
 *
 * **The pickups** hear the string's displacement at their places (bridge, middle, neck; a humbucker's two coils a few
 * millimetres apart) through the magnetic field: the flux through the coil falls off with the string's distance to the
 * pole piece as the field of a magnetised pole does, Phi ~ (1 + ((h - x) / w)^2)^(-3/2) (Horton and Moore, "Modeling the
 * magnetic pickup of an electric guitar", Am. J. Phys. 77(2), 2009; Paiva, Pakarinen and Välimäki, "Acoustics and
 * modeling of pickups", JAES 60(10), 2012; measured by Novák et al., DAFx 2018) -- the voltage is its change, and the
 * nearer the string comes the louder and more asymmetric it gets. The voltage then sees the **circuit**: the coil's
 * inductance and resistance, its capacitance and the cable's, the volume pot and the amp's input, the tone pot with
 * its capacitor -- a third-order low pass with the resonance (2 to 5 kHz) that tells a single coil from a humbucker,
 * discretised by the bilinear transform.
 * @note Copied from Nacreous `Core/include/cine/synth/GuitarString.h` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include <cstdint>
#include <vector>

namespace eph
{

/** @brief A pickup's kind (guitar.pickup_type). */
enum class PickupTypeE : int
{
    SINGLE_COIL,   ///< one coil: 2.5 H, 6 kOhm, a 250 k pot, 22 nF tone cap -- bright, a peak near 4 kHz
    HUMBUCKER,     ///< two coils in series, 18 mm apart: 4.5 H, 8.5 kOhm, 500 k pots, 47 nF -- warm, near 2.7 kHz
    COUNT
};

/** @brief Which pickups play (guitar.pickup). */
enum class PickupSelectE : int
{
    BRIDGE,
    MIDDLE,
    NECK,
    BRIDGE_NECK,   ///< both together, in parallel
    COUNT
};

/** @brief The scale and the places of the pickups, mm from the bridge saddle (a 25.5-inch Strat-like instrument). */
namespace guitarscale
{
constexpr double Scale = 648.0;    ///< the open string's length
constexpr double Bridge = 41.0;    ///< the bridge pickup's pole pieces
constexpr double Middle = 101.0;   ///< the middle pickup's
constexpr double Neck = 160.0;     ///< the neck pickup's
constexpr double Coils = 18.0;     ///< a humbucker's two coils apart
}   // namespace guitarscale

/** @brief How one string sounds: its pitch, its loss, its stiffness, the pluck's place. */
struct StringSpec
{
    double m_f0 = 110.0;          ///< the fundamental, Hz
    double m_vibrating = 648.0;   ///< the vibrating length, mm (the fret shortens it)
    double m_t60 = 4.0;           ///< the fundamental's ring, s
    double m_bright = 0.6;        ///< 0 dark .. 1 bright: the loss filter's pole
    double m_inharm = 1.0;        ///< a factor on the stiffness, B = 4e-5 at 1
    double m_tension = 0.5;       ///< the tension modulation, 0 none .. 1 a hard pluck 20 cents sharp
    double m_polar = 0.5;         ///< the second polarisation's share, 0 none .. 1 as much as the first
};

/** @brief One string in two polarisations, with its pickups' flux (see the file comment). */
class GuitarString
{
public:
    /** @brief The longest line: down to 24 Hz at 48 kHz (a baritone's low B is 61.7 Hz). */
    static constexpr int Line = 1024;

    /**
     * @brief Takes the rate and falls silent.
     * @param[in] sampleRate  the rate
     */
    void prepare( double sampleRate );
    /** @brief Silence. */
    void reset();
    /**
     * @brief Tunes the string: the lines' length, the loss, the dispersion's all-passes (allocates nothing).
     * @param[in] s  the string
     */
    void tune( const StringSpec &s );
    /**
     * @brief Moves the pitch by @p cents from the tuned one (a bend, a slide, the vibrato), the lines' length alone.
     * @param[in] cents  the offset
     */
    void bendCents( double cents ) { m_bend = cents; }
    /**
     * @brief Plucks the string: a triangle peaking at @p place added to where the string is, over the pick's slip (the
     *        next samples; see the file comment).
     * @param[in] amplitude  the displacement's peak (1: a hard pluck; negative: an upstroke)
     * @param[in] place      the picking point, a share of the vibrating length from the bridge
     * @param[in] hardness   the pick, 0 a finger .. 1 a hard pick
     * @param[in] angle      the share of the horizontal polarisation, 0 .. 1
     * @param[in] seed       the pick noise's stream
     */
    void pluck( double amplitude, double place, double hardness, double angle, uint64_t seed );
    /**
     * @brief A force at @p place this sample (the sustainer's driver, the amp's feedback): a displacement step into
     *        both lines there, vertical polarisation.
     * @param[in] place  a share of the vibrating length from the bridge
     * @param[in] value  the step
     */
    void inject( double place, double value );
    /**
     * @brief A finger on the string at @p place this sample: the displacement there pulled towards rest, both
     *        polarisations (the modes with a node there pass: the natural harmonic).
     * @param[in] place  a share of the vibrating length from the bridge
     * @param[in] grip   the share of the displacement taken a sample, 0 .. 1
     */
    void touch( double place, double grip );
    /**
     * @brief The bow at @p place this sample: the friction drives the string's velocity there towards the bow's.
     * @param[in] place     a share of the vibrating length from the bridge
     * @param[in] velocity  the bow's velocity, displacement a second
     * @param[in] pressure  its pressure, 0 .. 1
     */
    void bow( double place, double velocity, double pressure );
    /** @brief The bow off the string this sample: what it pushed stays, forgotten over a second. */
    void bowRest();
    /**
     * @brief The EBow this sample: its sensing coil hears the string's velocity, its amplifier drives the other coil.
     * @param[in] sensor    the sensing coil's place, a share from the bridge
     * @param[in] driver    the driving coil's
     * @param[in] gain      the loop's gain
     * @param[in] polarity  +1, or -1 in the harmonic mode
     * @param[in] target    the swing its limiter holds at the sensor, displacement
     */
    void ebow( double sensor, double driver, double gain, double polarity, double target );
    /** @brief The bow and the EBow off the string: the EBow's states cleared, the bow's push left to bowRest(). */
    void lift();
    /**
     * @brief One sample: the waves travel one step, the bridge and the nut reflect.
     * @param[in] damp  a factor on the bridge's reflection this sample (the fingers on a released string: below 1)
     */
    void tick( double damp );
    /**
     * @brief The displacement at @p place, the vertical and a share of the horizontal polarisation.
     * @param[in] place  a share of the vibrating length from the bridge
     * @return the displacement
     */
    double displacement( double place ) const;
    /**
     * @brief The vibrating length now, mm.
     * @return the length
     */
    double vibrating() const { return m_spec.m_vibrating; }
    /**
     * @brief The string's energy (the sum of its squared displacement differences, its elongation's measure).
     * @return the measure
     */
    double elongation() const;
    /**
     * @brief Updates the tension modulation from the elongation (a control step's work).
     */
    void control();
    /**
     * @brief A test aid: the loop's delay now, samples (the period).
     * @return the delay
     */
    double period() const { return 2.0 * m_d[0] + m_extra; }
    /**
     * @brief The vertical polarisation's gain a pass round the string at its fundamental (its ring as tuned).
     * @return the gain
     */
    double loss() const { return m_loss; }

private:
    /**
     * @brief Reads line @p l of polarisation @p p at age @p age (fractional, Lagrange).
     * @param[in] p    the polarisation
     * @param[in] l    0 the line to the bridge, 1 the line to the nut
     * @param[in] age  samples ago
     * @return the sample
     */
    double read( int p, int l, double age ) const;
    /** @brief Sets both polarisations' half delays from the tuned period, the bend and the tension. */
    void lengths();
    /**
     * @brief The vertical polarisation's displacement at @p place on the nearest samples (the junctions' point).
     * @param[in]  place  a share of the vibrating length from the bridge
     * @param[out] a      the line to the bridge's index there
     * @param[out] b      the line to the nut's
     * @return the displacement
     */
    double point( double place, size_t &a, size_t &b ) const;
    /**
     * @brief The string at the bow's place without the bow's push, and which slots it takes.
     * @param[out] at  the slots' ages in the two waves
     * @return the displacement
     */
    double underBow( int ( &at )[2] ) const;
    /**
     * @brief The bow's push into both waves: every slot that passes the bow gets it once.
     * @param[in] u  the push
     * @param[in] at  the slots' ages in the two waves
     */
    void push( double u, const int ( &at )[2] );
    /**
     * @brief The bow's mean force out of the waves: on either side of the bow what one wave has too much and the other too
     *        little moves nothing, but grows as long as the bow plays, and every loss and every finger damping would make
     *        a swing of it.
     */
    void settle();
    /** @brief The plectrum's sample: the next share of its triangle let go. */
    void contact();

    double             m_sr = 48000.0;               ///< the rate
    StringSpec         m_spec;                       ///< the string as tuned
    std::vector<float> m_line[2][2];                 ///< [polarisation][to the bridge, to the nut]
    int                m_write = 0;                  ///< the lines' write position
    double             m_period = 400.0;             ///< the tuned loop delay, samples
    double             m_extra = 0.0;                ///< the filters' delay at the fundamental, samples
    double             m_loss = 0.99;                ///< the vertical polarisation's gain a pass at the fundamental
    double             m_d[2] = { 200, 200 };        ///< each polarisation's half delay now
    double             m_detune[2] = { 1.0, 1.0 };   ///< each polarisation's factor on the period
    double             m_lpA[2] = {};                ///< the loss filters' poles
    double             m_lpG[2] = {};                ///< their gains
    double             m_lpY[2] = {};                ///< their states
    double             m_apA = 0.0;                  ///< the dispersion all-passes' coefficient
    double             m_apX[2][2] = {};             ///< their last inputs [polarisation][section]
    double             m_apY[2][2] = {};             ///< their last outputs
    double             m_couple = 0.02;      ///< the bridge's coupling between the polarisations, a rotation, rad
    double             m_horizontal = 0.3;   ///< the horizontal share the pickups hear
    double             m_bend = 0.0;         ///< the pitch's offset, cents
    double             m_tm = 0.0;           ///< the tension modulation's shortening now, a share
    double             m_tmRef = 1.0;        ///< the elongation of a hard pluck (the modulation's scale)
    std::vector<float> m_noise;              ///< the pick's noise still to be fed in
    int                m_noiseAt = 0;        ///< where in it
    double             m_noisePlace = 0.1;   ///< where it enters
    int                m_pkAt = -1;          ///< the pick's sample in its slip (-1: none)
    int                m_pkSlip = 8;         ///< the samples it slips off over
    double             m_pkD[2] = {};        ///< each polarisation's half delay at the pluck
    std::vector<float> m_pkY[2];             ///< the triangle it leaves, each polarisation
    double             m_bowY = 0.0;         ///< the string at the bow last sample, the bow's own push left out
    double             m_bowU = 0.0;         ///< the displacement the bow has pushed (its velocity integrated)
    bool               m_bowSlips = false;   ///< the string slips under the bow now
    int                m_bowAt[2] = {};      ///< where it pushes, samples from the nut and from the bridge (0: nowhere)
    double             m_bowPlace = 0.1;     ///< its place, a share from the bridge
    int                m_bowSettled = 0;     ///< samples since settle()
    double             m_eU = 0.0;           ///< the displacement its driver pushes
    double             m_eHp = 0.0;          ///< its amplifier's high pass, state
    double             m_eHpIn = 0.0;        ///< ... last input
    double             m_eLp1 = 0.0;         ///< its low pass, the first pole
    double             m_eLp = 0.0;          ///< ... the second
    double             m_eEnv = 0.0;         ///< its limiter's measure of the swing
    double             m_leak = 0.99998;     ///< the leak of the bow's push a sample (a second's memory)
};

/** @brief A pickup's circuit: coil, cable, pots, the amp's input -- a third-order low pass (see the file comment). */
class PickupCircuit
{
public:
    /**
     * @brief Designs it for @p type with the tone pot at @p tone (0 dark .. 1 open), by the bilinear transform.
     * @param[in] type        the pickup
     * @param[in] tone        the tone pot
     * @param[in] sampleRate  the rate
     */
    void design( PickupTypeE type, double tone, double sampleRate );
    /** @brief Silence. */
    void reset();
    /**
     * @brief One sample.
     * @param[in] x  the coil's voltage
     * @return the voltage at the amp's input
     */
    double process( double x );
    /**
     * @brief A test aid: the magnitude response at @p hz.
     * @param[in] hz  the frequency
     * @return |H|
     */
    double magnitude( double hz ) const;

private:
    double m_b[4] = {};      ///< the numerator
    double m_a[4] = {};      ///< the denominator (a0 = 1)
    double m_x[3] = {};      ///< the last inputs
    double m_y[3] = {};      ///< the last outputs
    double m_sr = 48000.0;   ///< the rate
};

/**
 * @brief The magnetic flux through a pickup's coil for a string displaced by @p x towards it (normalised so 0 gives 1).
 * @param[in] x       the displacement, mm (positive: towards the pole piece)
 * @param[in] height  the string's distance to the pole piece at rest, mm
 * @return the flux
 */
double pickupFlux( double x, double height );

}   // namespace eph
