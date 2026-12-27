/**
 * @file TapeKeys.h
 * @brief The tape keyboard (PLAN 5.4): a Mellotron made without recordings.
 *
 * A Mellotron is a tape machine per key: pressing a key presses a strip of tape against a capstan that
 * turns all the time, and a head reads about eight seconds of a recorded instrument until the tape runs
 * out. What it sounds like is the recording *and* the machine; both are modelled here (the name on the
 * panel is "Tape Keys": "Mellotron" is a trade name).
 *
 * **The sources**, one per key, synthesised:
 * - **Choir**: an ensemble of singers per key. Each singer is a glottal-like source -- a band-limited
 *   saw through a two-pole low pass at 1.1 kHz, the -12 dB/octave tilt of glottal flow (a cheap stand-in
 *   for the LF model of Fant, Liljencrants and Lin 1985, PLAN 5.4) -- with its own detune, vibrato rate
 *   and depth, and slow pitch and level wander (jitter and shimmer). The singers of a key are summed and
 *   pass one formant bank of five band passes on an "aah" that can lean towards "ooh" (the vowel knob),
 *   with formant frequencies and bandwidths after Klatt (1980) for a mixed choir.
 * - **Strings**: five saws detuned against each other through a two-pole low pass at 1.1 kHz, with a
 *   little of its band pass added as the body's resonance.
 * - **Flute**: a sine with a little second and third harmonic, breath noise band-passed around the pitch
 *   and a chiff at the onset.
 *
 * - **The further tapes** (27.12.2026), as Mellotrons had them: a men's choir, a cello, brass, an organ, an oboe, pipes and
 *   vibes, their spectra PadLayer.h's; the vowel knob goes from their dark recording to their bright one.
 *
 * **The second tape** (27.12.2026): a Mellotron's tape carries three recordings side by side, and players set the head
 * between two of them -- the famous strings with a choir under them. Here any second recording can run beside the first, on
 * the same capstan, at the same pitch or an octave off, mixed in by `m_mix2`.
 *
 * **The machine**:
 * - Every key has its own tape: a detune of a few cents, a level, a tone and an onset lag of its own,
 *   fixed per key and seed (an instrument has one set of tapes; they do not change between notes).
 * - One capstan for all keys: wow (a slow sine with a drift) and flutter (a fast small sine) move the
 *   pitch of every sounding key together.
 * - Motor load: every key pressed slows the capstan a little, so a full chord sits lower than a single
 *   note (`sag` cents per key beyond the first).
 * - The pressure pad's onset: a short thump of noise and a rise over some tens of milliseconds.
 * - The tape end: after `TapeSeconds` the sound fades out over a third of a second, whatever the key
 *   does. A player re-strikes; the chord writer does too (Pads.h).
 * - The heads and the electronics: a low pass (tone) per key, gentle tanh saturation on the sum, and a
 *   hiss while any key is down.
 * **The player's envelope and modulation** (26.09.2026): over the machine's own envelope a swell (a volume pedal),
 * a decay to a sustain level, and the release after the key, which is the machine's fall (70 ms by default); two
 * LFOs and four slots (Modulation.h) on the whole keyboard -- pitch, the heads' tone, the level, the pan -- as a
 * player's hand on the machine would reach them.
 * The magnitudes are first settings; PLAN 5.4 wants them measured on Mellotron recordings (statistics
 * only), which has not happened yet.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include "eph/ScoreNotes.h"
#include "eph/synth/Oscillator.h"
#include "eph/synth/PadLayer.h"
#include "eph/synth/Modulation.h"
#include <cstdint>

namespace eph
{

constexpr int    TapeKeyCount = 8;    ///< keys that can sound at once
constexpr int    Singers = 6;         ///< voices per choir key at most (the Quest plays fewer: setSingers)
constexpr double TapeSeconds = 8.0;   ///< length of a tape

/** @brief Which recordings are on the tapes. */
enum class TapeSetE : int
{
    CHOIR = 0,
    STRINGS,
    FLUTE,
    MEN,   ///< 27.12.2026, from here on: PadLayer.h's spectra on tape
    CELLO,
    BRASS,
    ORGAN,
    OBOE,
    PIPES,
    VIBES,
    COUNT
};

/** @brief Settings for the following samples. */
struct TapeSettings
{
    TapeSetE m_set = TapeSetE::CHOIR;   ///< the tapes of the next keys pressed
    float    m_vowel = 0.0f;            ///< 0 "aah" .. 1 "ooh" (choir)
    float    m_wowCents = 6.0f;         ///< capstan wow depth
    float    m_flutterCents = 2.0f;     ///< capstan flutter depth
    float    m_sagCents = 1.0f;         ///< pitch drop per key pressed beyond the first
    float    m_toneHz = 7000.0f;        ///< head and electronics low pass
    float    m_age = 0.5f;              ///< 0..1: spread of the tapes, hiss, onset thump
    // 26.09.2026 (compared bit for bit: 4-byte members only).
    float       m_swellMs = 1.0f;      ///< the swell over the pressure pad's rise; at 1 ms and below, none
    float       m_decayMs = 1500.0f;   ///< the decay towards the sustain level
    float       m_sustain = 1.0f;      ///< the sustain level (1: no decay)
    float       m_releaseMs = 70.0f;   ///< the fall after the key (the machine's)
    // 27.12.2026: the second recording beside the first.
    TapeSetE    m_set2 = TapeSetE::STRINGS;   ///< what is on it
    float       m_mix2 = 0.0f;                ///< 0 the first alone .. 1 the second alone
    int32_t     m_octave2 = 0;                ///< its octave against the first, -1 .. 1
    ModSettings m_mod;                 ///< two LFOs and four slots (the destinations mapped by shortModDest)
};

/** @brief The tape keyboard: eight keys, one output (mono). */
class TapeKeys
{
public:
    /**
     * @brief Sample rate and seed (the seed fixes the tapes).
     * @param[in] sampleRate  the sample rate in Hz
     * @param[in] seed        the seed that fixes the tapes
     */
    void prepare( double sampleRate, uint64_t seed );
    /** @brief Silences everything. */
    void reset();
    /**
     * @brief Takes the settings; call at every 32-sample cell.
     * @param[in] s  the settings
     */
    void set( const TapeSettings &s );
    /**
     * @brief How many of a choir key's singers sound (1 .. Singers; the Quest's quality level plays 3). The
     *        sum is scaled by 1 / sqrt(6 n), which keeps the level of a choir of random phases the same for any
     *        n and is exactly 1/6 for all six, so the desktop's sound does not move by a bit.
     * @param[in] n  the singers per choir key
     */
    void setSingers( int n ) { m_singers = n < 1 ? 1 : ( n > Singers ? Singers : n ); }
    /**
     * @brief Presses a key; if all keys sound, the oldest is taken.
     * @param[in] pitch     the MIDI note
     * @param[in] velocity  the velocity, 0..1
     * @param[in] id        the note's id
     */
    void noteOn( int pitch, float velocity, int id );
    /**
     * @brief Releases the key started with @p id.
     * @param[in] id  the note's id
     */
    void noteOff( int id );
    /**
     * @brief Whether anything sounds.
     * @return true while anything sounds
     */
    bool active() const;
    /**
     * @brief Renders @p n samples into @p out (overwritten).
     * @param[out] out  receives the output (overwritten)
     * @param[in]  n    how many samples
     */
    void process( float *out, int n );
    /**
     * @brief The capstan's speed factor for @p keysDown keys pressed (for the tests).
     * @param[in] keysDown  how many keys are pressed
     * @return the capstan's speed factor
     */
    double speedFor( int keysDown ) const;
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
        for ( int i = 0; i < TapeKeyCount && n < most; ++i )
        {
            const Key &k = m_keys[i];
            if ( !k.m_on ) continue;
            ScoreNote &s = out[n++];
            s.m_slot = static_cast<uint32_t>( i );
            s.m_born = k.m_order;
            s.m_hz = midiToHz( k.m_pitch );
            s.m_gain = k.m_velocity * k.m_gain * static_cast<float>( k.m_rise * k.m_fall * k.m_decay );
            s.m_voice = tapeName( k.m_reels[k.m_mix2 > 0.5f ? 1 : 0].m_set );
        }
        return n;
    }

private:
    /**
     * @brief What a visualiser calls a tape.
     * @param[in] set  the tape
     * @return its name
     */
    static const char *tapeName( TapeSetE set )
    {
        return set == TapeSetE::CHOIR || set == TapeSetE::MEN ? "choir" : set == TapeSetE::FLUTE ? "flute" : "string";
    }
    /** @brief One singer of the choir tape: a saw through the glottal tilt, his detune, vibrato and wander. */
    struct Singer
    {
        VaOscillator m_osc;                  ///< the band-limited saw
        Svf          m_tilt;                 ///< the glottal tilt: a two-pole low pass at 1.1 kHz
        double       m_detune = 0.0;         ///< his detune, cents
        double       m_vibHz = 5.5;          ///< his vibrato's rate, Hz
        double       m_vibDepth = 20.0;      ///< his vibrato's depth, cents
        double       m_vibPhase = 0.0;       ///< his vibrato's phase, radians
        double       m_wander = 0.0;         ///< the slow wander of his pitch and level
        double       m_wanderTarget = 0.0;   ///< where it wanders to
        double       m_level = 1.0;          ///< his level
    };
    /** @brief One recording on a key's tape and what makes it sound. */
    struct Reel
    {
        TapeSetE m_set = TapeSetE::CHOIR;   ///< what is recorded: a switch takes the next press
        int      m_pitch = 60;              ///< the MIDI note it was recorded at
        Singer   m_singers[Singers];        ///< the choir tape: its singers
        PadTone  m_recording;               ///< the further tapes: what is recorded on them
        Svf      m_formant[5];              ///< the choir tape: its five formants
        double   m_phase = 0.0;             ///< flute
        Svf      m_breath;                  ///< the flute tape: its breath noise's band pass
    };
    /** @brief One key: its tape, its pressure pad, its sources, its envelope. */
    struct Key
    {
        bool     m_on = false;              ///< it sounds
        bool     m_held = false;            ///< it is held
        int      m_pitch = 60;              ///< MIDI note
        int      m_id = -1;                 ///< the note id it plays (the engine pairs offs with it), -1 none
        float    m_velocity = 0.8f;         ///< its velocity, 0..1
        double   m_age = 0.0;               ///< seconds since the key went down
        double   m_released = -1.0;         ///< seconds since release, -1 while held
        double   m_rise = 0.0;              ///< the pressure pad's rise, 0 .. 1 (a one-pole towards 1 after the lag)
        double   m_riseCoef = 0.0;          ///< its coefficient per sample
        double   m_fall = 1.0;              ///< the release, 1 .. 0 (a one-pole towards 0 after the key is let go)
        double   m_lag = 0.0;               ///< this tape's onset lag, seconds
        double   m_cents = 0.0;             ///< this tape's detune
        float    m_gain = 1.0f;             ///< this tape's level
        Svf      m_tone;                    ///< this tape's tone: the head's low pass
        Reel     m_reels[2];                ///< the recording, and the second beside it
        uint32_t m_order = 0;               ///< for taking the oldest key
        float    m_mix2 = 0.0f;             ///< the second recording's share when the key was pressed
        double   m_decay = 1.0;   ///< the player's envelope: what is left of the decay towards the sustain level
    };
    /**
     * @brief One sample of key @p k at the capstan speed @p speedCents (cents off the true speed).
     * @param[in,out] k           the key
     * @param[in]     speedCents  the capstan speed in cents off the true speed
     * @return the key's sample
     */
    float render( Key &k, double speedCents );
    /**
     * @brief Puts a recording on @p k's tape.
     * @param[in,out] reel   the recording
     * @param[in]     set    what is on it
     * @param[in]     pitch  its MIDI note
     * @param[in,out] tape   the tape's random numbers
     */
    void startReel( Reel &reel, TapeSetE set, int pitch, Rng &tape );
    /**
     * @brief One sample of a recording.
     * @param[in,out] reel   the recording
     * @param[in]     age    seconds since the key went down
     * @param[in]     cents  the tape's speed, cents off the true one
     * @return the sample, before the head's low pass and the envelope
     */
    float play( Reel &reel, double age, double cents );
    /**
     * @brief Presses key @p k for @p pitch at @p velocity, note id @p id: its tape drawn, its sources set.
     * @param[in,out] k         the key
     * @param[in]     pitch     the MIDI note
     * @param[in]     velocity  the velocity, 0..1
     * @param[in]     id        the note's id
     */
    void startKey( Key &k, int pitch, float velocity, int id );
    double       m_sr = 48000.0;          ///< the sample rate, Hz
    uint64_t     m_seed = 1;              ///< the seed of the tapes
    TapeSettings m_s;                     ///< the settings
    Key          m_keys[TapeKeyCount];    ///< the keys
    Rng          m_rng;                   ///< the noise's stream
    uint32_t     m_counter = 0;           ///< counts the keys pressed (the oldest is taken)
    double       m_wowPhase = 0.0;        ///< the wow's phase
    double       m_flutterPhase = 0.0;    ///< the flutter's phase
    double       m_drift = 0.0;           ///< the wow's slow drift
    double       m_driftTarget = 0.0;     ///< where it drifts to
    int64_t      m_count = 0;             ///< samples rendered
    float        m_thump = 0.0f;          ///< the pressure pads' thump, decaying
    double       m_fallCoef = 0.0;        ///< the release's factor per sample (70 ms time constant)
    float        m_formantGain[5] = {};   ///< the choir's formant levels at the current vowel
    int          m_singers = Singers;     ///< setSingers()
    double       m_decayCoef = 1.0;       ///< the player's decay per sample
    Modulator    m_mod;                   ///< the keyboard's LFOs and matrix
    float        m_mo[ModDests] = {};     ///< its last sums
    double       m_beat0 = 0.0;           ///< the clock: the beat at m_clockAt
    double       m_bps = 0.0;             ///< beats per sample
    int64_t      m_clockAt = 0;           ///< the sample setClock() was called at
    /**
     * @brief The beat at sample @p at.
     * @param[in] at  the sample
     * @return the beat there
     */
    double beatAt( int64_t at ) const { return m_beat0 + static_cast<double>( at - m_clockAt ) * m_bps; }
};

}   // namespace eph
