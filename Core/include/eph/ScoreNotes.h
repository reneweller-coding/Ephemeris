/**
 * @file ScoreNotes.h
 * @brief What sounds, told to a visualiser (25.12.2026): every note and every layer of the sound, as messages.
 *
 * KaleidoscopeEnhanced hears the music and guesses what plays; a quiet note over a drone it hardly sees. The instrument
 * knows the note, so it says it: `note id pitch velocity voice` and `layer number level brightness name`, after the
 * protocol of docs/score-notes.md in Kaleidoscope's repository. An engine hands over what sounds now (ScoreNote,
 * ScoreLayer), some thirty times a second; ScoreNotes makes of it when a note begins, what has changed enough to be said
 * and when it is over. Where the messages go is the Sink's: a socket (Cue.h's SoundTap) or a file (NoteSheet.h).
 *
 * The ambient instruments have the same file, with its home in Noctuary; this one is the generators'.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace eph
{

/** @brief A note that sounds now, as an engine sees it. */
struct ScoreNote
{
    std::uint32_t m_slot = 0;         ///< the voice that plays it
    std::uint32_t m_born = 0;         ///< a number that voice changes with every note it begins
    double        m_hz = 0.0;         ///< what sounds: tuning, glide and octave shifts included
    float         m_gain = 0.0f;      ///< how loud it is now, its envelope included: 1 a loud note at the ear
    const char   *m_voice = "pad";    ///< the protocol's word for what plays it; a literal
};

/** @brief One part of the sound as it is now. */
struct ScoreLayer
{
    const char *m_name = nullptr;   ///< its name, a literal; null: there is no such layer
    float       m_power = 0.0f;     ///< its mean square now
    float       m_hz = 0.0f;        ///< where its sound lies
};

constexpr int ScoreLayers = 8;        ///< layers the protocol has room for
constexpr int ScoreHeardMost = 64;    ///< notes an engine may hand over at once

/**
 * @brief Listens to one part of the sound on the audio thread: its power, and where in the spectrum it lies (the
 *        root mean square of its frequency, from the power of its slope). Any number of signals are added in a block.
 */
class ScoreMeter
{
public:
    /**
     * @brief A signal that belongs to the part.
     * @param[in] x  its samples
     * @param[in] n  how many
     * @param[in] gain  what it is multiplied by where it is heard
     * @param[in] step  from one of its samples to the next (channels side by side)
     */
    void add( const float *x, int n, float gain = 1.0f, int step = 1 )
    {
        float p = 0.0f, d = 0.0f, last = n > 0 ? x[0] : 0.0f;
        for ( int i = 0; i < n; ++i )
        {
            const float v = x[static_cast<std::ptrdiff_t>( i ) * step], s = v - last;
            p += v * v;
            d += s * s;
            last = v;
        }
        m_sum += p * gain * gain;
        m_slope += d * gain * gain;
    }
    /**
     * @brief What a stage has added to a signal.
     * @param[in] now     the signal after it
     * @param[in] before  and before it
     * @param[in] n       how many samples
     */
    void addChange( const float *now, const float *before, int n )
    {
        float p = 0.0f, d = 0.0f, last = n > 0 ? now[0] - before[0] : 0.0f;
        for ( int i = 0; i < n; ++i )
        {
            const float v = now[i] - before[i], s = v - last;
            p += v * v;
            d += s * s;
            last = v;
        }
        m_sum += p;
        m_slope += d;
    }
    /**
     * @brief The block is over: its sums into what is shown, over a fifth of a second.
     * @param[in] n           samples in the block
     * @param[in] sampleRate  the rate, Hz
     */
    void close( int n, double sampleRate )
    {
        if ( n <= 0 ) return;
        const float a = 1.0f - std::exp( -static_cast<float>( n / ( 0.2 * sampleRate ) ) );
        const float per = 1.0f / static_cast<float>( n );
        m_slowPower += a * ( m_sum * per - m_slowPower );
        m_slowSlope += a * ( m_slope * per - m_slowSlope );
        m_sum = m_slope = 0.0f;
        if ( !std::isfinite( m_slowPower ) || !std::isfinite( m_slowSlope ) ) m_slowPower = m_slowSlope = 0.0f;
        // a sine of angle w a sample has a slope of 4 sin^2( w / 2 ) times its power
        const float half = std::sqrt( std::clamp( m_slowSlope / std::max( m_slowPower, 1.0e-20f ), 0.0f, 4.0f ) ) * 0.5f;
        m_power.store( m_slowPower, std::memory_order_relaxed );
        m_hz.store( static_cast<float>( 2.0 * std::asin( static_cast<double>( half ) ) * sampleRate / 6.283185307179586 ),
                    std::memory_order_relaxed );
    }
    /**
     * @brief The part as a layer, from any thread.
     * @param[in] name  its name
     * @return it
     */
    ScoreLayer layer( const char *name ) const
    {
        return { name, m_power.load( std::memory_order_relaxed ), m_hz.load( std::memory_order_relaxed ) };
    }

private:
    float              m_sum = 0.0f;         ///< this block's squares
    float              m_slope = 0.0f;       ///< this block's squared steps from sample to sample
    float              m_slowPower = 0.0f;   ///< the power, smoothed
    float              m_slowSlope = 0.0f;   ///< the slope's, smoothed
    std::atomic<float> m_power{ 0.0f };      ///< for the reader: the mean square
    std::atomic<float> m_hz{ 0.0f };         ///< for the reader: where it lies
};

/**
 * @brief Shares out a sound that is only there as a whole -- voices summed on a graphics card -- among the parts that
 *        play in it, by the gains and the pitches of their notes.
 */
class ScoreShares
{
public:
    /**
     * @brief A note in the whole.
     * @param[in] part  whose, 0 .. ScoreLayers - 1
     * @param[in] gain  its gain
     * @param[in] hz    its pitch
     */
    void add( int part, float gain, double hz )
    {
        if ( part < 0 || part >= ScoreLayers || !( gain > 0.0f ) || !( hz > 1.0 ) ) return;
        const double w = static_cast<double>( gain ) * static_cast<double>( gain ), octaves = std::log2( hz );
        m_power[part] += w;
        m_octaves[part] += w * octaves;
        m_powerAll += w;
        m_octavesAll += w * octaves;
    }
    /**
     * @brief A part's share: of the power by its notes', and as much higher or lower than the whole as its notes are.
     * @param[in] part   which
     * @param[in] whole  the whole as it was heard
     * @param[in] name   the part's name
     * @return it as a layer
     */
    ScoreLayer of( int part, const ScoreLayer &whole, const char *name ) const
    {
        if ( m_power[part] <= 0.0 ) return { name, 0.0f, whole.m_hz };
        const double higher = m_octaves[part] / m_power[part] - m_octavesAll / m_powerAll;
        return { name, whole.m_power * static_cast<float>( m_power[part] / m_powerAll ),
                 whole.m_hz * static_cast<float>( std::exp2( higher ) ) };
    }

private:
    double m_power[ScoreLayers] = {};     ///< the parts' squared gains
    double m_octaves[ScoreLayers] = {};   ///< ... times their pitches in octaves
    double m_powerAll = 0.0;              ///< all of them
    double m_octavesAll = 0.0;            ///< likewise
};

/** @brief Says what sounds: which notes begin, change and end, and how the layers move. One thread. */
class ScoreNotes
{
public:
    /** @brief Where the messages go. */
    struct Sink
    {
        virtual ~Sink() = default;
        /**
         * @brief A note begins, changes or ends.
         * @param[in] id        its number; -1: every note ends
         * @param[in] pitch     as a MIDI number with fractions
         * @param[in] velocity  how loud it is now, 0 .. 1; 0 ends it
         * @param[in] voice     the word for what plays it
         */
        virtual void note( int id, float pitch, float velocity, const char *voice ) = 0;
        /**
         * @brief A layer stands or moves.
         * @param[in] number      0 .. ScoreLayers - 1
         * @param[in] level       0 .. 1 over 48 dB below its loudest
         * @param[in] brightness  0 .. 1 over seven octaves above 55 Hz
         * @param[in] name        its name
         */
        virtual void layer( int number, float level, float brightness, const char *name ) = 0;
    };

    /**
     * @brief Says nothing until step().
     * @param[in] sink  where the messages go; it outlives this
     * @param[in] live  they may get lost on the way: what sounds is said again every five seconds, and the start and
     *                  the end put out everything
     */
    ScoreNotes( Sink &sink, bool live ) : m_sink( sink ), m_live( live ) {}

    /**
     * @brief Starts anew: nothing sounds.
     * @param[in] firstId  the number of the first note
     */
    void begin( int firstId )
    {
        if ( m_live ) m_sink.note( -1, 0.0f, 0.0f, "all" );
        m_id = firstId;
        m_count = 0;
        for ( Shown &l : m_layers ) l = Shown{};
    }

    /**
     * @brief What sounds now.
     * @param[in] seconds  the time, running on
     * @param[in] notes    the notes
     * @param[in] count    how many
     * @param[in] layers   the layers, ScoreLayers of them, or null: none
     */
    void step( double seconds, const ScoreNote *notes, int count, const ScoreLayer *layers )
    {
        for ( int i = 0; i < m_count; ++i ) m_playing[i].m_heard = false;
        for ( int k = 0; k < count; ++k ) follow( seconds, notes[k] );
        for ( int i = m_count - 1; i >= 0; --i )
            if ( !m_playing[i].m_heard ) stop( i );   // it was cut, or its voice plays another
        for ( int k = 0; k < count; ++k ) start( seconds, notes[k] );
        const double passed = std::clamp( seconds - m_last, 0.0, 1.0 );
        m_last = seconds;
        for ( int k = 0; k < ScoreLayers; ++k )
            show( seconds, passed, k, layers != nullptr ? layers[k] : ScoreLayer{} );
    }

    /** @brief The piece or the program is over: every note ends, every layer falls to 0. */
    void end()
    {
        while ( m_count > 0 ) stop( m_count - 1 );
        if ( m_live ) m_sink.note( -1, 0.0f, 0.0f, "all" );
        for ( int k = 0; k < ScoreLayers; ++k )
            if ( m_layers[k].m_level > 0.0f )
            {
                m_sink.layer( k, 0.0f, m_layers[k].m_brightness, m_layers[k].m_name );
                m_layers[k].m_level = 0.0f;
            }
    }

    /** @brief Whether notes sound. @return how many */
    int playing() const { return m_count; }

    /**
     * @brief How loud a note is as a MIDI velocity means it: the root of its gain, so -12 dB is a soft half.
     * @param[in] gain  its gain
     * @return 0 .. 1
     */
    static float velocityOf( float gain ) { return std::sqrt( std::clamp( gain, 0.0f, 1.0f ) ); }

private:
    static constexpr int    Most = 24;             ///< notes the protocol allows at once
    static constexpr float  Begins = 0.05f;        ///< the velocity a note begins at (-52 dB)
    static constexpr float  Ends = 0.03f;          ///< and the one it is over at (-61 dB)
    static constexpr float  Louder = 1.25f;        ///< a note takes the softest one's place when it is louder by this
    static constexpr float  VelocityStep = 0.05f;  ///< a change worth saying
    static constexpr float  PitchStep = 0.1f;      ///< a glide worth saying, semitones
    static constexpr float  LayerStep = 0.02f;     ///< a layer's
    static constexpr double Gap = 0.1;             ///< s between two words about one note
    static constexpr double LayerGap = 0.2;        ///< s between two words about one layer
    static constexpr double Again = 5.0;           ///< s after which what sounds is said again
    static constexpr float  Range = 48.0f;         ///< dB a layer's level spans
    static constexpr float  Softest = 1.0e-4f;     ///< the least a layer's loudest is taken for, mean square
    static constexpr double Forgets = 1.0;         ///< dB a minute the memory of a layer's loudest falls by

    /** @brief A note that was said to begin. */
    struct Playing
    {
        std::uint32_t m_slot = 0;            ///< its voice
        std::uint32_t m_born = 0;            ///< and which of its notes
        int           m_id = 0;              ///< its number
        float         m_pitch = 0.0f;        ///< the pitch said last
        float         m_velocity = 0.0f;     ///< the velocity said last
        float         m_now = 0.0f;          ///< the velocity it has
        double        m_said = 0.0;          ///< when
        const char   *m_voice = "";          ///< its word
        bool          m_heard = false;       ///< it sounds still
    };
    /** @brief A layer as it was said. */
    struct Shown
    {
        float       m_level = 0.0f;        ///< the level said last
        float       m_brightness = 0.0f;   ///< the brightness said last
        float       m_loudest = 0.0f;      ///< its loudest so far, mean square, slowly forgotten
        double      m_said = -1.0e9;       ///< when
        const char *m_name = "";           ///< its name
    };

    /** @brief A pitch as a MIDI number. @param[in] hz  the frequency @return it, or -1 outside the protocol's range */
    static float pitchOf( double hz )
    {
        if ( !( hz > 8.2 ) || !( hz < 20000.0 ) ) return -1.0f;
        return static_cast<float>( std::min( 69.0 + 12.0 * std::log2( hz / 440.0 ), 136.0 ) );
    }

    /** @brief Which of the notes said this is. @param[in] n  the note @return its place, or -1 */
    int find( const ScoreNote &n ) const
    {
        for ( int i = 0; i < m_count; ++i )
            if ( m_playing[i].m_slot == n.m_slot && m_playing[i].m_born == n.m_born ) return i;
        return -1;
    }

    /** @brief A note said before: how it stands now. @param[in] seconds  now @param[in] n  the note */
    void follow( double seconds, const ScoreNote &n )
    {
        const int i = find( n );
        if ( i < 0 ) return;
        Playing    &p = m_playing[i];
        const float pitch = pitchOf( n.m_hz );
        p.m_now = velocityOf( n.m_gain );
        if ( pitch < 0.0f || p.m_now < Ends ) return;   // over: step() ends it
        p.m_heard = true;
        const double since = seconds - p.m_said;
        const bool   moved =
            std::fabs( p.m_now - p.m_velocity ) >= VelocityStep || std::fabs( pitch - p.m_pitch ) >= PitchStep;
        if ( ( moved && since >= Gap ) || ( m_live && since >= Again ) ) say( p, seconds, pitch );
    }

    /** @brief A note not said yet: it begins, if it is loud enough and there is room. @param[in] seconds  now @param[in] n  it */
    void start( double seconds, const ScoreNote &n )
    {
        const float pitch = pitchOf( n.m_hz ), velocity = velocityOf( n.m_gain );
        if ( pitch < 0.0f || velocity < Begins || find( n ) >= 0 ) return;
        if ( m_count == Most )
        {
            int softest = 0;
            for ( int i = 1; i < m_count; ++i )
                if ( m_playing[i].m_now < m_playing[softest].m_now ) softest = i;
            if ( velocity < Louder * m_playing[softest].m_now ) return;
            stop( softest );
        }
        Playing &p = m_playing[m_count++];
        p = Playing{};
        p.m_slot = n.m_slot;
        p.m_born = n.m_born;
        p.m_id = m_id;
        m_id = m_id >= ( 1 << 30 ) ? 0 : m_id + 1;
        p.m_voice = n.m_voice;
        p.m_now = velocity;
        say( p, seconds, pitch );
    }

    /** @brief A note as it stands. @param[in,out] p  it @param[in] seconds  now @param[in] pitch  its pitch */
    void say( Playing &p, double seconds, float pitch )
    {
        p.m_pitch = pitch;
        p.m_velocity = std::max( p.m_now, 0.01f );
        p.m_said = seconds;
        m_sink.note( p.m_id, p.m_pitch, p.m_velocity, p.m_voice );
    }

    /** @brief A note is over. @param[in] i  its place */
    void stop( int i )
    {
        m_sink.note( m_playing[i].m_id, m_playing[i].m_pitch, 0.0f, m_playing[i].m_voice );
        m_playing[i] = m_playing[--m_count];
    }

    /**
     * @brief A layer as it is now.
     * @param[in] seconds  now
     * @param[in] passed   since the step before
     * @param[in] number   which
     * @param[in] l        it
     */
    void show( double seconds, double passed, int number, const ScoreLayer &l )
    {
        Shown &s = m_layers[number];
        if ( l.m_name == nullptr && s.m_level <= 0.0f ) return;
        const float power = l.m_name != nullptr && l.m_power > 0.0f ? l.m_power : 0.0f;
        s.m_loudest = std::max( { s.m_loudest * static_cast<float>( std::pow( 10.0, -0.1 * Forgets * passed / 60.0 ) ),
                                  power, Softest } );
        const float level = std::clamp(
            1.0f + 10.0f * std::log10( std::max( power, 1.0e-20f ) / s.m_loudest ) / Range, 0.0f, 1.0f );
        const float bright = level > 0.0f && l.m_hz > 0.0f ? std::clamp( std::log2( l.m_hz / 55.0f ) / 7.0f, 0.0f, 1.0f )
                                                           : s.m_brightness;
        const double since = seconds - s.m_said;
        const bool   moved = std::fabs( level - s.m_level ) >= LayerStep || ( level == 0.0f ) != ( s.m_level == 0.0f ) ||
                           ( level > 0.0f && std::fabs( bright - s.m_brightness ) >= LayerStep );
        if ( !( moved && since >= LayerGap ) && !( m_live && level > 0.0f && since >= Again ) ) return;
        if ( l.m_name != nullptr ) s.m_name = l.m_name;
        s.m_level = level;
        s.m_brightness = bright;
        s.m_said = seconds;
        m_sink.layer( number, level, bright, s.m_name );
    }

    Sink   &m_sink;                    ///< where the messages go
    bool    m_live;                    ///< they may get lost: what sounds is said again
    int     m_id = 0;                  ///< the next note's number
    int     m_count = 0;               ///< notes said to sound
    double  m_last = 0.0;              ///< the step before
    Playing m_playing[Most];           ///< them
    Shown   m_layers[ScoreLayers];     ///< the layers as they were said
};

}   // namespace eph
