/**
 * @file StringMachine.h
 * @brief The string machine (PLAN 5.5): divide-down registers, a registration that morphs and moves, and the
 *        ensemble and phaser that make them strings -- after the example of Waldorf's Streichfett.
 *
 * **Divide-down.** A string ensemble of the seventies had no oscillator per key: a top-octave generator
 * made the twelve highest notes and flip-flops divided them down, so every C on the keyboard is locked
 * in phase to every other C. Here each pitch class has one phase counter at the top octave (C8 up),
 * kept modulo 2^8, and a note's phase is that counter divided by the power of two of its octave -- so
 * the octaves of a note are phase-locked, and a chord has the static, organ-like sound the ensemble then
 * animates.
 *
 * **Registers and registration** (25.09.2026, the user: "das Mischen der verschiedenen Stimmen sowie das
 * langsame Animieren der Mischung"). Every key sounds five divide-down registers: sawtooths at 16', 8' and 4'
 * and squares at 8' and 4' (the hollow, reedy half of those machines). A registration is a mix of them and a
 * tone: Violins, Violas, Cellos, Basses, Full, Hollow, Brass, Organ. `registration` morphs continuously through
 * the eight, as the registration knob of a Streichfett does, with the loudness kept; `animate` moves it with a
 * slow sine (`animateHz`) across up to three and a half registrations either way, so the mix of the voices
 * wanders by itself; `feet` tilts the footages (0: the low ones, 1: the high ones).
 *
 * **The ensemble.** What the ear knows as the sound of these machines is the chorus after them: bucket-brigade
 * delays of a few milliseconds, swept by slow and fast LFOs, mixed to two channels. Three types: Solina (three
 * lines around 6 ms, a 0.6 Hz and a 6 Hz sweep, a third of a cycle apart -- the widely described design of the
 * ARP Solina's ensemble), Chorus (two lines, a slower single sweep) and Wide (three longer, deeper lines, a
 * very slow sweep, spread wider). Each line loses its highs as a BBD does (a low pass at 7 kHz).
 *
 * **The phaser**, after the ensemble: four first-order all-passes per side swept between 200 Hz and 2.5 kHz by
 * a 0.3 Hz sine, the right side a quarter of a cycle behind, with feedback -- the swirl of a string machine
 * through a phase shifter.
 *
 * Polyphonic (12 keys), slow attack and release after the machines' crescendo and sustain sliders; 26.09.2026 a decay
 * to a sustain level between them, and two LFOs and four slots (Modulation.h) on the whole machine: pitch (the
 * top-octave generator's vibrato), the tone, the level, the pan.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include "eph/ScoreNotes.h"
#include "eph/synth/Modulation.h"
#include <cstdint>
#include <vector>

namespace eph
{

/** @brief Settings for the following samples. */
struct StringSettings
{
    float m_attackS = 0.35f;       ///< crescendo
    float m_releaseS = 1.2f;       ///< sustain after the key
    float m_feet = 0.4f;           ///< balance of the footages: 0 the low ones .. 1 the high ones
    float m_toneHz = 5000.0f;      ///< low pass after the registers (times the registration's tone)
    float m_ensemble = 0.8f;       ///< 0..1 depth of the ensemble
    float m_registration = 0.0f;   ///< 0..7 through Violins, Violas, Cellos, Basses, Full, Hollow, Brass, Organ
    float m_animate = 0.3f;        ///< 0..1 how far the slow sine moves the registration
    float m_animateHz = 0.05f;     ///< its rate
    int   m_ensembleType = 0;      ///< 0 Solina, 1 Chorus, 2 Wide
    float m_phaser = 0.0f;         ///< 0..1 amount of the phaser
    // 26.09.2026 (compared bit for bit: 4-byte members only).
    float       m_decayS = 2.0f;    ///< the decay after the crescendo, towards
    float       m_sustain = 1.0f;   ///< the sustain level (1: none)
    ModSettings m_mod;              ///< two LFOs and four slots (the destinations mapped by shortModDest)
};

/** @brief The string machine; stereo out (the ensemble makes the width). */
class StringMachine
{
public:
    static constexpr int Keys = 12;           ///< polyphony
    static constexpr int Registers = 5;       ///< saw 16', saw 8', saw 4', square 8', square 4'
    static constexpr int Registrations = 8;   ///< the registrations the knob morphs through
    /**
     * @brief Sample rate; allocates the ensemble's lines.
     * @param[in] sampleRate  the sample rate in Hz
     * @param[in] seed        the seed
     */
    void prepare( double sampleRate, uint64_t seed );
    /**
     * takes the settings (every 32-sample cell)
     * @param[in] s  the settings
     */
    void set( const StringSettings &s );
    /**
     * presses a key (the oldest is taken when all sound)
     * @param[in] pitch     the MIDI note
     * @param[in] velocity  the velocity, 0..1
     * @param[in] id        the note's id
     */
    void noteOn( int pitch, float velocity, int id );
    /**
     * releases a key
     * @param[in] id  the note's id
     */
    void noteOff( int id );
    void silence();   ///< every key off at once (a jump in the song)
    /**
     * whether anything sounds or rings in the ensemble
     * @return true while anything sounds or rings
     */
    bool active() const;
    /**
     * @brief Renders @p n samples into @p L and @p R (overwritten).
     * @param[out] L  receives the left channel (overwritten)
     * @param[out] R  receives the right channel (overwritten)
     * @param[in]  n  how many samples
     */
    void process( float *L, float *R, int n );
    /**
     * @brief The name of registration @p i (0..7).
     * @param[in] i  the registration, 0..7
     * @return its name
     */
    static const char *registrationName( int i );
    /**
     * @brief The piece's beat at the next sample and beats per sample (the synced LFOs); call at every cell.
     * @param[in] beat            the beat at the next sample
     * @param[in] beatsPerSample  beats per sample from there
     */
    void setClock( double beat, double beatsPerSample )
    {
        m_beat0 = beat;
        m_bps = beatsPerSample;
        m_clockAt = m_count;
    }
    /**
     * @brief The matrix's pan offset (the engine adds it to the strip's pan).
     * @return the pan offset, -1..1
     */
    float panMod() const { return m_mod.offset( m_mo, ModDestE::PAN ); }
    /**
     * @brief The keys that sound, for a visualiser (ScoreNotes.h): the slot is the key, the gain its envelope times its velocity.
     * @param[out] out   receives them
     * @param[in]  most  room in it
     * @return how many
     */
    int sounding( ScoreNote *out, int most ) const
    {
        int n = 0;
        for ( int i = 0; i < Keys && n < most; ++i )
        {
            const Key &k = m_keys[i];
            if ( !k.m_on ) continue;
            ScoreNote &s = out[n++];
            s.m_slot = static_cast<uint32_t>( i );
            s.m_born = k.m_order;
            s.m_hz = midiToHz( k.m_pitch );
            s.m_gain = k.m_velocity * k.m_env;
            s.m_voice = "string";
        }
        return n;
    }

private:
    /** @brief One key: its divider taps, its envelope. */
    struct Key
    {
        bool     m_on = false;         ///< it sounds
        bool     m_held = false;       ///< it is held
        int      m_pitch = 60;         ///< MIDI note
        int      m_id = -1;            ///< the note id it plays, -1 none
        float    m_velocity = 0.8f;    ///< its velocity, 0..1
        float    m_env = 0.0f;         ///< its envelope
        bool     m_decaying = false;   ///< past the crescendo, on the way to the sustain level
        uint32_t m_order = 0;          ///< when it was pressed (the oldest is taken)
        int      m_pc = 0;             ///< pitch class: the top-octave generator the key divides
        double   m_inv16 = 1.0;        ///< 1 / the 16' divider
        double   m_inv8 = 1.0;         ///< 1 / the 8' divider
        double   m_inv4 = 1.0;         ///< 1 / the 4' divider (powers of two, so exact)
    };
    /**
     * @brief The registration at @p position (0..7): register weights, tone factor and loudness.
     * @param[in] position  the registration, 0..7
     */
    void registrationAt( float position );
    double             m_sr = 48000.0;       ///< the sample rate, Hz
    StringSettings     m_s;                  ///< the settings
    Key                m_keys[Keys];         ///< the keys
    double             m_counter[12] = {};   ///< top-octave phase counters per pitch class, modulo 256
    uint32_t           m_order = 0;          ///< counts the keys pressed
    Svf                m_tone;               ///< the tone low pass on the sum
    std::vector<float> m_line;               ///< the ensemble's delay line
    size_t             m_mask = 0;           ///< its size - 1
    size_t             m_write = 0;          ///< where the next sample goes
    double             m_slow = 0.0;         ///< the ensemble's slow LFO phase
    double             m_fast = 0.0;         ///< ... its fast one
    Svf                m_bbd[3];             ///< the ensemble's three taps' low passes (the BBD's)
    float              m_ring = 0.0f;        ///< decaying peak of the output, for active()
    // The registration, renewed every 32 samples.
    float   m_weight[Registers] = { 0.0f, 1.0f, 0.4f, 0.0f, 0.0f };   ///< the registers' weights at the registration
    float   m_regGain = 1.0f;                                         ///< the registration's loudness
    double  m_animPhase = 0.0;                                        ///< the registration's animation: its LFO phase
    int64_t m_count = 0;                                              ///< samples rendered
    // The phaser: four all-passes per side.
    float  m_apX[2][4] = {};               ///< the phaser's all-passes: last inputs, per side
    float  m_apY[2][4] = {};               ///< ... last outputs, per side
    float  m_apCoef[2] = { 0.0f, 0.0f };   ///< the phaser's all-pass coefficient, per side
    float  m_phFb[2] = { 0.0f, 0.0f };     ///< the phaser's feedback, per side
    double m_phPhase = 0.0;                ///< the phaser's LFO phase
    /// The machine's LFOs and matrix.
    Modulator m_mod;
    float     m_mo[ModDests] = {};   ///< the matrix's last sums
    double    m_pitchMul = 1.0;      ///< the matrix's pitch on the top-octave generator
    float     m_toneMul = 1.0f;      ///< ... and on the tone
    double    m_beat0 = 0.0;         ///< the clock: the beat at m_clockAt
    double    m_bps = 0.0;           ///< beats per sample
    int64_t   m_clockAt = 0;         ///< the sample setClock() was called at
    /**
     * @brief The beat at sample @p at.
     * @param[in] at  the sample
     * @return the beat there
     */
    double beatAt( int64_t at ) const { return m_beat0 + static_cast<double>( at - m_clockAt ) * m_bps; }
};

}   // namespace eph
