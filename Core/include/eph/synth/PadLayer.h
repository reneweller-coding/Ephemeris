/**
 * @file PadLayer.h
 * @brief What makes a pad wide, deep and alive (27.12.2026): a second body behind the pad synth and a slow movement over
 *        both. Every generator's pad runs through it; its home is Ephemeris.
 *
 * All pads were two detuned oscillators on one wave, a low pass and a chorus, so a thousand presets sounded like one. What
 * the pads of the records have beyond that, and what this file adds:
 *
 * **The tone.** PADsynth after Nasca Octavian Paul (Studia Univ. Babes-Bolyai, Informatica, 2011; the algorithm is in the
 * public domain): every harmonic is a narrow band around its exact frequency instead of a line, and one inverse Fourier
 * transform with random phases makes a long loop of it. That is the width of an ensemble or a choir without any oscillator
 * being out of tune: the bands are centred on the harmonics. Fifteen spectra (PadToneNames), each with a dark and a bright
 * frame, for five registers an octave apart, so a choir keeps its formants wherever it sings. A key reads the loop at two
 * places at once, one for each side, and walks slowly between the two frames, each key in its own time.
 *
 * **Dust** breaks the tone into grains, a tenth of a second to a second long, each from its own place in the loop, at the
 * key or an octave over it, somewhere between the sides: the stars in the cloud. **Air** is noise in a band that wanders, breathing with the keys. **Low** is a sine an octave under the lowest key: the
 * depth of a pad without the mud of a whole chord down there.
 *
 * **The motion** (PadMotionNames) goes over the pad and the tone together: the triple ensemble of the string machines, the
 * slow phaser of Jarre's Eminent, a flanger, vowels, a rotary speaker, a dimension that widens and does not wobble, an endless
 * phaser, bands that breathe against each other, and a bloom that smears.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace eph
{

constexpr int            PadToneCount = 16;                ///< the spectra, "Off" first
constexpr int            PadMotionCount = 10;              ///< the motions, "Off" first
extern const char *const PadToneNames[PadToneCount];       ///< their names, for the parameter tables
extern const char *const PadMotionNames[PadMotionCount];   ///< the motions' names

/** @brief Settings for the following samples; only 4-byte members (the engines compare them bit for bit). */
struct PadLayerSettings
{
    int   m_tone = 0;             ///< PadToneNames; 0: none
    float m_mix = 0.5f;           ///< 0 the pad synth alone .. 1 the tone alone
    float m_colour = 0.4f;        ///< 0 the dark frame .. 1 the bright one
    float m_walk = 0.5f;          ///< 0..1 how far every key wanders between them
    float m_walkHz = 0.06f;       ///< how fast
    float m_dust = 0.0f;          ///< 0 the tone held .. 1 all of it in grains
    float m_air = 0.0f;           ///< 0..1 the breath
    float m_low = 0.0f;           ///< 0..1 the sine under the lowest key
    int   m_motion = 0;           ///< PadMotionNames; 0: none
    float m_depth = 0.6f;         ///< 0..1 how much of it
    float m_rateHz = 0.12f;       ///< how fast it moves
    float m_tint = 0.4f;          ///< 0..1 its colour: feedback, the vowel, the size
    float m_cutoffHz = 3000.0f;   ///< the pad's low pass, which the tone follows
    float m_resonance = 0.15f;    ///< its resonance, 0..1: with it the walk is a slow sweep
    float m_envOctaves = 0.5f;    ///< how far the envelope opens it, octaves
    float m_attackS = 1.5f;       ///< the pad's attack
    float m_releaseS = 4.0f;      ///< its release
    float m_decayS = 1.0f;        ///< its decay towards the sustain level
    float m_sustain = 1.0f;       ///< the level held
    float m_gain = 1.0f;          ///< what brings the tone to the level of the host's pad synth
};

/**
 * @brief One key of a tone (a spectrum of padTone's list) for another synth: the tape keys' further tapes. Mono; no
 *        envelope of its own. start() needs no lock and allocates nothing once prepare() has built the loops.
 */
class PadTone
{
public:
    /** @brief Builds the loops, if no other synth has. */
    static void prepare();
    /**
     * @param[in] tone   the spectrum, 1..PadToneCount - 1
     * @param[in] pitch  the MIDI note
     * @param[in] sr     the sample rate
     * @param[in] at     where in the loop to begin, 0..1
     */
    void start( int tone, int pitch, double sr, double at );
    /**
     * @param[in] cents   off the note
     * @param[in] bright  0 the dark frame .. 1 the bright one
     * @return the next sample, about 0.16 rms
     */
    float tick( double cents, float bright );

private:
    int    m_tone = 1;     ///< the spectrum
    int    m_zone = 0;     ///< the register
    double m_at = 0.0;     ///< the place in the loop
    double m_step = 0.5;   ///< its step at the note
};

/** @brief The tone's keys and the motion; stereo, over the pad synth's output. */
class PadLayer
{
public:
    static constexpr int Keys = 10;   ///< polyphony
    /**
     * sample rate; builds the spectra once per process (a fifth of a second) and allocates the lines
     * @param[in] sampleRate  the sample rate in Hz
     * @param[in] seed        the seed
     */
    void prepare( double sampleRate, uint64_t seed );
    /**
     * takes the settings (at every control block)
     * @param[in] s  the settings
     */
    void set( const PadLayerSettings &s );
    /**
     * presses a key
     * @param[in] pitch     the MIDI note
     * @param[in] velocity  the velocity, 0..1
     * @param[in] id        the note's id
     * @param[in] cents     how far the piece's tuning puts the note off that pitch
     */
    void noteOn( int pitch, float velocity, int id, double cents = 0.0 );
    /**
     * releases a key
     * @param[in] id  the note's id
     */
    void noteOff( int id );
    void silence();   ///< every key off at once and the lines empty
    /**
     * whether anything sounds or rings
     * @return true while it must be processed even without the pad synth
     */
    bool active() const { return m_live > 0 || m_ring > 1e-5f; }
    /**
     * the pad synth's sound in, the finished pad out
     * @param[in,out] L  the left channel
     * @param[in,out] R  the right channel
     * @param[in]     n  how many samples
     */
    void process( float *L, float *R, int n );

private:
    /** @brief One grain of a key: a short window on the loop. */
    struct Grain
    {
        double m_at = 0.0;                       ///< its place in the loop
        float  m_octave = 1.0f;                  ///< 1 at the key's pitch, 2 an octave over it
        float  m_phase = 1.0f;                   ///< 0..1 through its window; under 0 it waits, from 1 on it is over
        float  m_inc = 0.0f;                     ///< the phase's step
        float  m_l = 0.0f;                       ///< its gain on the left
        float  m_r = 0.0f;                       ///< its gain on the right
        float  m_dark = 1.0f;                    ///< the dark frame's gain
        float  m_bright = 0.0f;                  ///< the bright frame's gain
    };
    static constexpr int Grains = 3;   ///< grains a key has at once
    /** @brief One key of the tone. */
    struct Key
    {
        bool     m_on = false;                             ///< it sounds
        bool     m_held = false;                           ///< it is held
        int      m_pitch = 60;                             ///< MIDI note
        int      m_id = -1;                                ///< the note's id
        float    m_velocity = 0.8f;                        ///< its velocity
        uint32_t m_order = 0;                              ///< when it was pressed
        float    m_env = 0.0f;                             ///< its envelope
        bool     m_topped = false;                         ///< ... has been at the top: it decays
        int      m_zone = 0;                               ///< the register it reads
        double   m_at = 0.0;                               ///< the left head's place in the loop, samples
        double   m_step = 1.0;                             ///< loop samples per sample
        uint32_t m_apart = 0;                              ///< the right head's distance
        float    m_walkA = 0.0f;                           ///< its place in the first slow sine
        float    m_walkB = 0.0f;                           ///< its place in the second slow sine
        float    m_dark = 1.0f;                            ///< the dark frame's gain
        float    m_bright = 0.0f;                          ///< the bright frame's gain
        float    m_darkStep = 0.0f;                        ///< its step to the next control point
        float    m_brightStep = 0.0f;                      ///< the bright frame's step
        float    m_swell = 1.0f;                           ///< its coming and going
        float    m_swellStep = 0.0f;                       ///< its step
        Grain    m_grain[Grains];                          ///< its grains
        float    m_g = 0.1f;                               ///< the low pass
        float    m_a1 = 1.0f;                              ///< its first coefficient
        float    m_a2 = 0.0f;                              ///< its second coefficient
        float    m_s1[2] = { 0.0f, 0.0f };                 ///< its states
        float    m_s2[2] = { 0.0f, 0.0f };                 ///< ...
        double   m_subPhase = 0.0;                         ///< the sine an octave below
        double   m_subInc = 0.0;                           ///< its step
        float    m_sub = 0.0f;                             ///< its level
        float    m_subTo = 0.0f;                           ///< where its level goes
    };
    void control();                               ///< the slow things, every ControlEvery samples
    /**
     * @brief The motion, one sample.
     * @param[in,out] l  the left channel
     * @param[in,out] r  the right channel
     */
    void move( float &l, float &r );
    /**
     * @brief The motion's coefficients at its phase of the moment.
     * @param[out] to  the coefficients
     */
    void motionPoint( float ( &to )[8] ) const;
    void clearMotion();                           ///< its states and lines empty
    /**
     * @brief A new grain.
     * @param[out] g  the grain
     * @param[in] first  the key's first ones, which begin apart
     */
    void scatter( Grain &g, bool first );
    /**
     * @brief A random number.
     * @return 0..1
     */
    double chance();
    /**
     * @brief The delay line, read between samples.
     * @param[in] side  0 left, 1 right
     * @param[in] delay  how far back, samples
     * @return the sample
     */
    float line( int side, float delay ) const;
    /**
     * @brief A chain of first-order all-passes.
     * @param[in] side  0 left, 1 right
     * @param[in] first  its first state
     * @param[in] stages  how many
     * @param[in] a  their coefficient
     * @param[in] in  the sample
     * @return the sample after them
     */
    float allpass( int side, int first, int stages, float a, float in );

    static constexpr int ControlEvery = 32;   ///< samples between two control points
    static constexpr int Stages = 16;         ///< all-pass states per side (two chains of eight for the endless one)
    static constexpr int Smears = 4;          ///< the bloom's all-pass lines per side
    double               m_sr = 48000.0;      ///< sample rate
    PadLayerSettings     m_s;                 ///< the settings
    Key                  m_keys[Keys];        ///< the keys
    int                  m_live = 0;          ///< how many sound
    uint32_t             m_order = 0;         ///< counts the keys pressed
    int64_t              m_count = 0;         ///< samples rendered
    double               m_walk = 0.0;        ///< the walk's time, turns
    double               m_lfo = 0.0;         ///< the motion's, turns
    double               m_fast = 0.0;        ///< the ensemble's fast sine, turns
    uint64_t             m_rng = 1;           ///< its random numbers
    float                m_attack = 0.0f;     ///< the attack's step
    float                m_release = 0.0f;    ///< the release's step
    float                m_decay = 0.0f;      ///< the decay's step
    float                m_mixPad = 1.0f;     ///< the pad's share, smoothed
    float                m_mixTone = 0.0f;    ///< the tone's share, smoothed
    float                m_wet = 0.0f;                                        ///< the motion's depth, smoothed
    float                m_dust = 0.0f;                                       ///< the grains' share, smoothed
    float                m_airLevel = 0.0f;                                   ///< the breath's level, smoothed
    float                m_airG = 0.1f;                                       ///< the breath's band
    float                m_airState[2][2] = {};                               ///< its band's states
    float                m_side = 0.0f;                                       ///< the low end's middle
    float                m_sideG = 0.02f;                                     ///< its corner
    float                m_now[8] = {};               ///< the motion's coefficients of the moment
    float                m_by[8] = {};                ///< ... their steps to the next control point
    bool                 m_fresh = true;              ///< the coefficients jump instead of gliding
    float                m_ap[2][Stages] = {};        ///< all-pass states
    float                m_fb[2] = {};                ///< feedback
    float                m_band[2][6] = {};           ///< band filter states
    std::vector<float>   m_line[2];                   ///< the delay lines
    size_t               m_mask = 0;                  ///< the lines' size - 1
    size_t               m_write = 0;                 ///< where the next sample goes
    std::vector<float>   m_smear[2][Smears];          ///< the bloom's lines
    size_t               m_smearAt[2][Smears] = {};   ///< where each writes
    float                m_ring = 0.0f;               ///< decaying peak of the output
};

/**
 * @brief Draws a second body for a preset: the tone, the motion and every knob in the range that suits them.
 * @param[in]     recipe  a tone and a motion by name ("Choir Bloom"), and if wanted "dust", "air", "low", "lush" (more of the
 *                        tone) or "fast" (a motion one hears as a pulse)
 * @param[in]     bright  0 the darkest preset of its group .. 1 the brightest
 * @param[in,out] rng     the preset's random numbers; the same count is drawn whatever the recipe
 * @return the settings from m_tone to m_tint; the pad's own (cutoff, envelope, gain) are left as they are
 */
PadLayerSettings padBody( const char *recipe, float bright, Rng &rng );

/**
 * @brief Where half the energy of a spectrum lies, for the tests.
 * @param[in] tone    PadToneNames
 * @param[in] bright  false: the dark frame, true: the bright one
 * @param[in] pitch   the MIDI note
 * @return the frequency in Hz
 */
double padToneMiddle( int tone, bool bright, int pitch );

}   // namespace eph
