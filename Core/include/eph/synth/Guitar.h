/**
 * @file Guitar.h
 * @brief The electric guitar (20.10.2026): post-rock's own instrument -- the clean arpeggio into the dotted eighths, the
 *        tremolo picking, the swells and the fuzzed wall (the user: "Setz alle Vorschläge um, auch die Swell-Stimme und
 *        den Höhepunkt. Wobei auch eine simulierte E-Gitarre erlaubt ist, wenn sie Sinn macht."; then "Bitte verwende
 *        für alle einzelnen Bausteine den jeweiligen SOTA.").
 *
 * Six strings (GuitarString.h: bidirectional waveguides in two polarisations, dispersion, tension modulation), tuned
 * standard, drop D, DADGAD or as a baritone (a fourth down on a 27-inch scale). A note plays on the string its score
 * gives it (the fingering, compose/Fingering.h) or, without one, on the string that plays it lowest on the neck; the
 * same pitch ringing is picked again on its string (the tremolo picking, its strokes down and up in turn), a new note
 * on a string ends the one it held. The pickups hear them at their places through the magnet and the circuit of coil,
 * cable and pots (single coils or humbuckers; bridge, middle, neck or bridge and neck).
 *
 * **The articulations** (part two; NoteEvent::m_artic): the natural harmonic (a finger touching the string at a node
 * as it is picked -- GuitarString::touch -- the string open, the node chosen for the sounding pitch: the octave at the
 * twelfth fret, the twelfth at the seventh, two octaves at the fifth, the third above at the fourth), the palm mute (the
 * hand's edge by the bridge), the slide (the ringing string's length glides to the new fret, not picked again), the
 * bend (picked a whole tone under, or a semitone under after a step, and bent up in 130 ms), the finger's vibrato
 * (upward only, as a bend is, coming in after a quarter of a second; 21.10.2026: as a hand plays it rather than an LFO,
 * its rate drawn per note from 5 to 6 Hz, each cycle 7 % faster or slower and 20 % deeper or shallower than the
 * last -- a vibrato's rate and extent vary within a note, as Prame measured for singers, JASA 96(4), 1994, and
 * 102(1), 1997), let ring (not damped at its end).
 *
 * **What sets the strings going** (guitar.excite): the pick; the bow (GuitarString::bow, the pick's place its place,
 * the pick's hardness its pressure, its speed rising over 120 ms; no pitch glide, its swing is constant; since
 * 27.12.2026 a true stick and slip, played between the bridge and a seventh of the string, whatever the knob); the EBow
 * (GuitarString::ebow; the pick's hardness its gain, from 0.012 to 0.06), barely picked to start from and swelling out
 * of it; its harmonic mode the octave, a light finger on the octave's node holding the odd modes still and the EBow
 * a quarter of the string from the bridge, where the octave swings most. The bow and the EBow keep to their string
 * (21.10.2026): a new note within its reach is fretted under the moving string in 15 ms, a legato, the driver going on.
 * **The
 * sustainer** (the swell instance's means): while a note is held the string's loss is made good and its level held at
 * a target, and the **volume swell** (the pedal) brings each note in out of nothing.
 *
 * **The amp's feedback** after Sullivan ("Extending the Karplus-Strong algorithm to synthesize electric guitar timbres
 * with distortion and feedback", CMJ 14(3), 1990): the amp's sound, from a cabinet a metre and a half away (4.4 ms),
 * back into the ringing strings at the pick's place -- held long enough, loud enough, a note blooms into the partial
 * the loop's delay favours. With it on the amp runs a sample at a time.
 *
 * **The chain** (GuitarPedals.h, GuitarAmp.h, GuitarSpace.h): the compressor, the drive pedal (off, the Tube Screamer,
 * the Big Muff) at four times the rate, the modulation pedal (off, the Phase 90, a flanger), the amplifier (two 12AX7
 * stages, the Bassman stack, the push-pull power stage with its sag, the transformer, the speaker's load, the cabinet
 * and the microphone), the reverse delay (its window in beats), the optical tremolo, the bucket-brigade chorus, the
 * spectral freeze (rising from nothing it holds the moment), the spring tank (Spring.h, after Välimäki, Parker and Abel:
 * the twang's reverb; after the amp here, where a Fender has it before the power stage -- clean the order hardly
 * tells), the width.
 *
 * **Modulation**: the family's block (Modulation.h) per string on the pitch, the pick's place, the brightness (the
 * cutoff), the sustain (the decay), the level; the newest string's on the amp's drive.
 * @note Copied from Nacreous `Core/include/cine/synth/Guitar.h` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include "eph/Oversample.h"
#include "eph/ScoreNotes.h"
#include "eph/fx/GuitarAmp.h"
#include "eph/fx/GuitarPedals.h"
#include "eph/fx/GuitarSpace.h"
#include "eph/fx/Spring.h"
#include "eph/synth/GuitarString.h"
#include "eph/synth/Modulation.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace eph
{

constexpr int GuitarVoices = 6;   ///< strings

/** @brief What sets the strings going (guitar.excite). */
enum class ExciteE : int
{
    PICK,            ///< the pick
    BOW,             ///< a bow: the friction's stick and slip
    EBOW,            ///< the EBow: the string's own sound amplified back into it
    EBOW_HARMONIC,   ///< its harmonic mode: the octave, a light finger on its node
    COUNT
};

/** @brief The guitar's settings (guitar:: in Params.h). */
struct GuitarSettings
{
    float       m_pickPos = 0.2f;    ///< where the pick strikes, a share of the string from the bridge
    float       m_pickHard = 0.5f;   ///< the pick, a finger 0 .. a hard pick 1 (the bow's pressure, the EBow's gain)
    float       m_bright = 0.6f;     ///< the strings' brightness, 0 .. 1
    float       m_sustainS = 4.0f;   ///< the strings' ring at A3, s
    float       m_inharm = 1.0f;     ///< a factor on their stiffness
    float       m_tension = 0.5f;    ///< the tension modulation, 0 .. 1
    float       m_polar = 0.5f;      ///< the second polarisation, 0 .. 1
    int         m_pickupType = 0;    ///< PickupTypeE
    int         m_pickup = 0;        ///< PickupSelectE
    float       m_pickupHeight = 2.5f;      ///< the strings over the pole pieces, mm
    float       m_tone = 1.0f;              ///< the tone pot, 0 .. 1
    float       m_sustainer = 0.0f;         ///< the sustainer, 0 .. 1
    float       m_swellMs = 0.0f;           ///< the volume swell's rise (0: none)
    float       m_releaseMs = 150.0f;       ///< a note let go: the fingers' damping
    float       m_comp = 0.0f;              ///< the compressor, 0 .. 1
    int         m_pedal = 0;                ///< DrivePedalE
    float       m_pedalGain = 0.5f;         ///< its drive (sustain)
    float       m_pedalTone = 0.5f;         ///< its tone
    float       m_pedalLevel = 0.5f;        ///< its level
    int         m_modPedal = 0;             ///< ModPedalE
    float       m_modRate = 0.5f;           ///< its rate, Hz
    float       m_modDepth = 0.6f;          ///< its depth
    float       m_modFeedback = 0.2f;       ///< its feedback
    AmpSettings m_amp;                      ///< the amplifier
    float       m_trem = 0.0f;              ///< the tremolo's depth
    float       m_tremRate = 5.0f;          ///< its rate, Hz
    int         m_tremShape = 0;            ///< TremoloE
    float       m_chorus = 0.2f;            ///< the chorus, 0 .. 1
    float       m_width = 0.5f;             ///< the width, 0 .. 1
    float       m_lowCutHz = 80.0f;         ///< the low cut
    int         m_tuning = 0;               ///< TuningE
    int         m_excite = 0;               ///< ExciteE
    float       m_vibrato = 20.0f;          ///< the finger's vibrato, cents
    float       m_feedback = 0.0f;          ///< the amp back into the strings, 0 .. 1
    float       m_reverse = 0.0f;           ///< the reverse delay's level
    float       m_reverseBeats = 1.0f;      ///< its window, beats
    float       m_reverseFeedback = 0.3f;   ///< its feedback
    float       m_freeze = 0.0f;            ///< the freeze's level
    float       m_spring = 0.0f;            ///< the spring tank's level
    ModSettings m_mod;                      ///< the modulation (Modulation.h)
};

/** @brief The electric guitar (see the file comment). */
class Guitar
{
public:
    /**
     * @brief Sets the rate and the seed of the strings' streams, and falls silent.
     * @param[in] sampleRate  the rate
     * @param[in] seed        the seed
     */
    void prepare( double sampleRate, uint64_t seed );
    /**
     * @brief Takes the settings.
     * @param[in] s  the settings
     */
    void set( const GuitarSettings &s );
    /**
     * @brief A note: its string is picked (or bowed, or driven; the same pitch ringing picked again; slid into).
     * @param[in] pitch         the MIDI note (a harmonic's sounding pitch)
     * @param[in] velocity      0 .. 1
     * @param[in] id            the note's id (its end names it)
     * @param[in] string        its string, 1 the lowest .. 6; 0 the guitar's choice
     * @param[in] articulation  its articulations (artic:: in Score.h)
     */
    void noteOn( int pitch, float velocity, int id, int string = 0, int articulation = 0 );
    /**
     * @brief The note @p id ends: the fingers damp its string (a let-ring note rings on).
     * @param[in] id  the note's id
     */
    void noteOff( int id );
    /** @brief Silence: every string still. */
    void reset();
    /**
     * @brief Renders @p n samples, replacing @p L and @p R.
     * @param[out] L  the left channel
     * @param[out] R  the right
     * @param[in]  n  the samples
     */
    void process( float *L, float *R, int n );
    /**
     * @brief Whether a string rings (or the effects' tails, or the freeze holds).
     * @return true then
     */
    bool active() const;
    /**
     * @brief The most strings at once (the Quest's quality: fewer).
     * @param[in] n  the strings, 1 .. GuitarVoices
     */
    void setVoiceLimit( int n ) { m_limit = n < 1 ? 1 : ( n > GuitarVoices ? GuitarVoices : n ); }
    /**
     * @brief Tunes the whole guitar off A = 440 Hz (a piece's own tuning; the next note's strings take it).
     * @param[in] cents  how far
     */
    void setTuning( double cents ) { m_a4 = 440.0 * std::exp2( cents / 1200.0 ); }
    /**
     * @brief The beat now and the beats per sample (the synced LFOs, the reverse delay's window).
     * @param[in] beat            the beat
     * @param[in] beatsPerSample  the beats per sample
     */
    void setClock( double beat, double beatsPerSample )
    {
        m_bps = beatsPerSample;
        m_mod.setClock( m_pos, beat, beatsPerSample );
    }
    /**
     * @brief A test aid: the loop delay of the newest ringing string, samples (0 for none).
     * @return the period
     */
    double period() const;
    /**
     * @brief A test aid: the largest voltage at the amp's input since the reset (the pickups through their circuit).
     * @return the voltage
     */
    double inputPeak() const { return m_inputPeak; }
    /**
     * @brief A test aid: the string the newest note plays on, 1 the lowest .. 6 (0 none).
     * @return the string
     */
    int newestString() const;
    /**
     * @brief The strings that ring, for a visualiser (ScoreNotes.h).
     * @param[out] out   receives them
     * @param[in]  most  how many it has room for
     * @return how many ring
     */
    int sounding( ScoreNote *out, int most ) const
    {
        int n = 0;
        for ( int i = 0; i < GuitarVoices && n < most; ++i )
        {
            const Voice &v = m_voice[i];
            if ( !v.m_on ) continue;
            ScoreNote &s = out[n++];
            s.m_slot = static_cast<uint32_t>( i );
            s.m_born = static_cast<uint32_t>( v.m_order );
            s.m_hz = m_a4 * std::exp2( ( v.m_pitch - 69 ) / 12.0 );
            s.m_gain = std::min( 1.0f, 4.0f * static_cast<float>( v.m_env ) * v.m_swell * v.m_level );
            s.m_voice = "guitar";
        }
        return n;
    }

private:
    /** @brief One string with its note. */
    struct Voice
    {
        GuitarString m_string;              ///< the string
        bool         m_on = false;          ///< it rings
        bool         m_held = false;        ///< its note is held
        int          m_id = -1;             ///< the note it plays
        int          m_pitch = 60;          ///< its MIDI note (sounding)
        int          m_fretPitch = 60;      ///< the pitch its fret gives (a harmonic's: the open string)
        float        m_vel = 0.7f;          ///< its velocity
        int64_t      m_order = 0;           ///< when it was picked
        double       m_damp = 1.0;          ///< the fingers' damping a pass once let go
        float        m_swell = 1.0f;        ///< the volume swell now
        float        m_level = 1.0f;        ///< the matrix's level
        float        m_drive = 0.0f;        ///< the matrix's drive, dB
        double       m_flux[4] = {};        ///< the coils' flux last sample
        double       m_out[2] = {};         ///< its voltage into each pickup's circuit last sample
        double       m_tail[2] = {};        ///< what a new fret cut off, fading (21.10.2026)
        double       m_env = 0.0;           ///< the string's swing at the neck (the sustainer's measure)
        Rng          m_rng;                 ///< its noise
        int          m_artic = 0;           ///< its articulations (artic::)
        int64_t      m_age = 0;             ///< samples since it began
        int64_t      m_picked = -1000000;   ///< m_pos at its last pick (the strokes' alternation)
        bool         m_up = false;          ///< its last stroke was up
        double       m_bendFrom = 0.0;      ///< the bend's start under the note, cents (0: none)
        double       m_slideCents = 0.0;    ///< the slide's start from the note, cents
        int64_t      m_slideLen = 0;        ///< its length, samples
        int64_t      m_slideAt = 0;         ///< samples into it
        double       m_touchPlace = 0.0;    ///< a finger's place on the string, a share from the bridge
        double       m_touchGrip = 0.0;     ///< its grip a sample
        int64_t      m_touchLeft = 0;       ///< samples it stays (-1: while the note is held)
        float        m_bowEnv = 0.0f;       ///< the bow's speed, 0 .. 1
        double       m_vibPhase = 0.0;      ///< the vibrato's phase, rad
        double       m_vibRate = 5.5;       ///< its rate on this note, Hz
        double       m_vibCycle = 1.0;      ///< this cycle's factor on the rate
        double       m_vibDepth = 1.0;      ///< this cycle's factor on the depth
        int64_t      m_vibAge = 0;          ///< m_age at the last control step
    };
    /**
     * @brief Tunes string @p i for its note and the matrix's offsets.
     * @param[in] i  the string
     */
    void tune( int i );
    /**
     * @brief A string's control step: the matrix, the bend, the slide, the vibrato, the tension.
     * @param[in] i  the string
     */
    void control( int i );
    /**
     * @brief The coils' places for the pickups set: millimetres from the bridge, and the channel each feeds.
     * @param[out] mm       the places
     * @param[out] channel  their channels (0 the first pickup, 1 the second)
     * @return how many coils
     */
    int coils( double mm[4], int channel[4] ) const;
    /**
     * @brief The open string @p s of the tuning set.
     * @param[in] s  the string, 0 the lowest
     * @return its MIDI note
     */
    int open( int s ) const;
    /**
     * @brief The scale of the tuning set (a baritone's is longer), mm.
     * @return the length
     */
    double scale() const;

    double                       m_sr = 48000.0;           ///< the rate
    double                       m_a4 = 440.0;             ///< what its A4 is tuned to, Hz
    uint64_t                     m_seed = 1;               ///< the strings' streams' seed
    GuitarSettings               m_s;                      ///< the settings
    int                          m_limit = GuitarVoices;   ///< setVoiceLimit
    Voice                        m_voice[GuitarVoices];    ///< the strings, low E to high E
    int64_t                      m_counter = 0;            ///< notes picked
    float                        m_kSwell = 1.0f;          ///< the volume swell's step a sample
    double                       m_kTail = 0.99;           ///< a new fret's tail: its fall a sample (1.5 ms)
    PickupCircuit                m_circuit[2];             ///< the pickups' circuits
    PedalCompressor              m_comp;                   ///< the compressor
    DrivePedal                   m_drive;                  ///< the drive pedal
    Oversampler4                 m_os;                     ///< the drive pedal's four times the rate
    ModPedal                     m_modPedal;               ///< the modulation pedal
    GuitarAmp                    m_amp;                    ///< the amplifier
    ReverseDelay                 m_reverse;                ///< the reverse delay
    OptoTremolo                  m_trem;                   ///< the tremolo
    BbdChorus                    m_chorus;                 ///< the chorus
    SpectralFreeze               m_freeze;                 ///< the freeze
    Spring                       m_spring;                 ///< the spring tank
    Svf                          m_lowCut[2];              ///< the low cut, per side
    std::vector<float>           m_mono;                   ///< a block of the guitar's signal
    std::vector<float>           m_bl;                     ///< a block after the chorus, left
    std::vector<float>           m_br;                     ///< ... right
    std::vector<float>           m_tl;                     ///< the spring tank's return, left
    std::vector<float>           m_tr;                     ///< ... right
    std::vector<float>           m_fbLine;                 ///< the amp's sound on its way back to the strings
    int                          m_fbAt = 0;               ///< where it writes
    double                       m_fbLow[2] = { 0.0, 0.0 };   ///< its low part, two poles
    int                          m_fbDelay = 211;          ///< its delay, samples (1.5 m)
    int                          m_ring = 0;               ///< samples the effects ring after the last string
    float                        m_ampDrive = 0.0f;        ///< the newest string's drive from the matrix, dB
    NoteModulation<GuitarVoices> m_mod;                    ///< the modulation, a slot a string
    int64_t                      m_pos = 0;                ///< samples since the reset
    double                       m_bps = 0.0;              ///< beats a sample (setClock)
    int                          m_lastPitch = -1;         ///< the last note's pitch (the bend's step)
    double                       m_inputPeak = 0.0;        ///< inputPeak
};

}   // namespace eph
