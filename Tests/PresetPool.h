/**
 * @file PresetPool.h
 * @brief The preset banks chosen by ear (27.12.2026; shared, Tools/family): plays every draw of a synth, keeps what an ear
 *        might keep of it and writes that to a file, from which Tools/preset_select.py takes the sounds that differ most.
 *
 * Until then every bank was a grid: eight steps of brightness by eight of decay, sixty-four neighbours a knob's turn
 * apart. Now a bank's places are filled from many free draws of its groups, by how they sound.
 * @author Rene Weller
 */
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace pool
{

constexpr int Bands = 36;                                ///< bands of hearing, 40 Hz .. 14 kHz
constexpr int Hop = 4800;                                ///< a moment every tenth of a second at 48 kHz
constexpr int Frame = 8192;                              ///< the moment's window
constexpr int Moments = 100;                             ///< ten seconds
constexpr int Samples = ( Moments - 1 ) * Hop + Frame;   ///< what a sound is played for, 48 kHz

/** @brief What a synth plays while it is listened to. */
enum class PlayE
{
    SEQUENCE,   ///< one note, then short ones of a broken chord
    BASS,       ///< the same two octaves lower
    ACID,       ///< a sequence with accents and slides: half of what an acid line is
    LINE,       ///< one note, then a line of longer ones
    CHORD,      ///< one note, then a held chord
    DRONE       ///< one low note, then its fifth
};
/** @brief A note of the phrase. */
struct Note
{
    double m_at;               ///< its start, seconds
    double m_length;           ///< its length, seconds
    int    m_pitch;            ///< MIDI note
    bool   m_accent = false;   ///< accented (an acid line's)
    bool   m_slide = false;    ///< slides into the next note
};

/**
 * @brief The phrase: a note alone for three seconds, from the fourth second on six seconds of what the synth is for.
 * @param[in] play  the synth's part
 * @param[in] base  the lowest note
 * @return its notes
 */
inline std::vector<Note> phrase( PlayE play, int base )
{
    std::vector<Note> out{ { 0.0, 3.0, base } };
    switch ( play )
    {
    case PlayE::SEQUENCE:
    case PlayE::BASS:
        for ( int s = 0; s < 24; ++s )
            out.push_back( { 4.0 + 0.25 * s, 0.15, base + ( s % 4 == 3 ? 12 : ( s % 4 == 2 ? 7 : 3 * ( s % 4 ) ) ) } );
        break;
    case PlayE::ACID:
        for ( int s = 0; s < 24; ++s )
        {
            const bool slide = s % 6 == 2 || s % 6 == 5;
            out.push_back( { 4.0 + 0.25 * s, slide ? 0.26 : 0.15,
                             base + ( s % 4 == 3 ? 12 : ( s % 4 == 2 ? 7 : 3 * ( s % 4 ) ) ), s % 4 == 1, slide } );
        }
        break;
    case PlayE::LINE:
        for ( int s = 0; s < 6; ++s )
            out.push_back( { 4.0 + s, 0.95, base + ( s % 3 == 0 ? 0 : ( s % 3 == 1 ? 3 : 7 ) ) } );
        break;
    case PlayE::CHORD:
        for ( int k : { 0, 7, 12, 16 } ) out.push_back( { 4.0, 6.0, base + k } );
        break;
    case PlayE::DRONE: out.push_back( { 4.0, 6.0, base + 7 } ); break;
    }
    return out;
}

/**
 * @brief The highest note of the phrase over @p base: what "far over its keys" is measured from.
 * @param[in] play  the synth's part
 * @return semitones
 */
inline int reach( PlayE play )
{
    return play == PlayE::CHORD ? 16
                                : ( play == PlayE::SEQUENCE || play == PlayE::BASS || play == PlayE::ACID ? 12 : 7 );
}

/**
 * @brief A plain radix-two transform in place.
 * @param[in,out] a  the samples, then the spectrum; a power of two of them
 */
inline void transform( std::vector<std::complex<double>> &a )
{
    const size_t n = a.size();
    for ( size_t i = 1, j = 0; i < n; ++i )
    {
        size_t bit = n >> 1;
        for ( ; j & bit; bit >>= 1 ) j ^= bit;
        j ^= bit;
        if ( i < j ) std::swap( a[i], a[j] );
    }
    for ( size_t len = 2; len <= n; len <<= 1 )
    {
        const std::complex<double>        step = std::polar( 1.0, -6.283185307179586 / static_cast<double>( len ) );
        std::vector<std::complex<double>> w( len / 2 );
        w[0] = 1.0;
        for ( size_t k = 1; k < len / 2; ++k ) w[k] = w[k - 1] * step;
        for ( size_t i = 0; i < n; i += len )
            for ( size_t k = 0; k < len / 2; ++k )
            {
                const std::complex<double> u = a[i + k], v = a[i + k + len / 2] * w[k];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
    }
}

/**
 * @brief A sound as an ear might keep it: both sides' sum and difference every tenth of a second in the bands of hearing.
 * @param[in] l  left, Samples long
 * @param[in] r  right
 * @return Moments times 2 x Bands bytes, half decibels (0: -127 dB and less)
 */
inline std::vector<uint8_t> heard( const std::vector<float> &l, const std::vector<float> &r )
{
    std::vector<int> bandOf( Frame / 2 );
    const auto       erb = []( double hz ) { return 21.4 * std::log10( 1.0 + 0.00437 * hz ); };
    for ( int k = 0; k < Frame / 2; ++k )
        bandOf[static_cast<size_t>( k )] = static_cast<int>(
            std::floor( Bands * ( erb( k * 48000.0 / Frame ) - erb( 40.0 ) ) / ( erb( 14000.0 ) - erb( 40.0 ) ) ) );
    std::vector<uint8_t>              out;
    std::vector<std::complex<double>> a( Frame );
    for ( int m = 0; m < Moments; ++m )
    {
        // The sum as the real part, the difference as the imaginary: one transform for both.
        for ( int i = 0; i < Frame; ++i )
        {
            const double w = 0.5 - 0.5 * std::cos( 6.283185307179586 * i / Frame );
            const size_t n = static_cast<size_t>( m * Hop + i );
            a[static_cast<size_t>( i )] = { w * 0.5 * static_cast<double>( l[n] + r[n] ),
                                            w * 0.5 * static_cast<double>( l[n] - r[n] ) };
        }
        transform( a );
        double power[2][Bands] = {};
        for ( int k = 1; k < Frame / 2; ++k )
        {
            const int b = bandOf[static_cast<size_t>( k )];
            if ( b < 0 || b >= Bands ) continue;
            const std::complex<double> x = a[static_cast<size_t>( k )],
                                       y = std::conj( a[static_cast<size_t>( Frame - k )] );
            power[0][b] += std::norm( 0.5 * ( x + y ) );
            power[1][b] += std::norm( 0.5 * ( x - y ) );
        }
        for ( const auto &side : power )
            for ( const double e : side )
                out.push_back( static_cast<uint8_t>( std::clamp(
                    std::lround( 2.0 * ( 10.0 * std::log10( e / 1048576.0 + 1e-14 ) + 127.0 ) ), 0L, 255L ) ) );
    }
    return out;
}

/** @brief One sound of a pool. */
struct Job
{
    int32_t m_group;   ///< the bank's group, -1 a plain sound (the scale of a clear difference)
    int32_t m_draw;    ///< its draw, its place in the group, or the plain sound's number
};
/** @brief A pool: whose sounds, which. */
struct Pool
{
    const char      *m_name = "";      ///< the bank's name in PresetPicks.inl
    int              m_highest = 64;   ///< the phrase's highest note
    bool             m_held = true;    ///< its notes are held: a sound that dies under them is of no use
    int              m_groups = 0;     ///< the bank's groups
    int              m_draws = 0;      ///< POOL_DRAWS: draws a group; 0 the bank itself, -1 its old grid
    std::vector<Job> m_jobs;           ///< the sounds
};

/**
 * @brief A number from the environment.
 * @param[in] name       the variable
 * @param[in] otherwise  what holds when it is not set
 * @return the number
 */
inline int number( const char *name, int otherwise )
{
    const char *t = std::getenv( name );
    return t != nullptr && t[0] != 0 ? std::atoi( t ) : otherwise;
}

/**
 * @brief The pool the environment asks for: POOL_DRAWS (draws a group; 0 the bank, -1 its old grid), POOL_FROM (the first
 *        draw's number), POOL_STEP (every n-th sound of a bank), POOL_GROUPS (only these groups, "3,7,9").
 * @param[in] name        the bank's name
 * @param[in] play        what the synth plays
 * @param[in] base        the phrase's lowest note
 * @param[in] groups      the bank's groups, 64 places each
 * @param[in] references  how many plain sounds come first
 * @return the pool
 */
inline Pool plan( const char *name, PlayE play, int base, int groups, int references = 0 )
{
    Pool p;
    p.m_name = name;
    p.m_highest = base + reach( play );
    p.m_held = play != PlayE::SEQUENCE && play != PlayE::BASS && play != PlayE::ACID;
    p.m_groups = groups;
    p.m_draws = number( "POOL_DRAWS", 0 );
    for ( int i = 0; i < references; ++i ) p.m_jobs.push_back( { -1, i } );
    const int   from = number( "POOL_FROM", 0 ), step = std::max( 1, number( "POOL_STEP", 1 ) );
    const char *only = std::getenv( "POOL_GROUPS" );
    if ( p.m_draws > 0 )
    {
        for ( int g = 0; g < groups; ++g )
            if ( only == nullptr || std::strstr( ( "," + std::string( only ) + "," ).c_str(),
                                                 ( "," + std::to_string( g ) + "," ).c_str() ) )
                for ( int d = 0; d < p.m_draws; ++d ) p.m_jobs.push_back( { g, from + d } );
    }
    else
    {
        for ( int n = 0; n < 64 * groups; n += step ) p.m_jobs.push_back( { n / 64, n % 64 } );
    }
    return p;
}

/**
 * @brief Calls @p job for 0 .. @p count - 1 on four threads.
 * @param[in] count  how many
 * @param[in] job    what to do; called from several threads
 */
inline void each( size_t count, const std::function<void( size_t )> &job )
{
    std::atomic<size_t>      next{ 0 };
    std::vector<std::thread> threads;
    for ( unsigned k = 0; k < std::min( 4u, std::max( 1u, std::thread::hardware_concurrency() ) ); ++k )
        threads.emplace_back(
            [&]()
            {
                for ( size_t i = next++; i < count; i = next++ ) job( i );
            } );
    for ( std::thread &t : threads ) t.join();
}

/**
 * @brief POOL_WAV=\<file\>: the pool's sounds one after the other for a person's ears, six seconds of each -- the held chord or the
 *        line -- brought to one loudness, in a 16 bit WAV at 48 kHz.
 * @param[in] path   the file
 * @param[in] parts  each sound's six seconds, left and right in turns
 */
inline void writeWav( const char *path, const std::vector<std::vector<float>> &parts )
{
    std::vector<int16_t> pcm;
    for ( const std::vector<float> &x : parts )
    {
        double power = 1e-12;
        for ( const float s : x ) power += static_cast<double>( s ) * static_cast<double>( s );
        const size_t frames = x.size() / 2;
        const float  gain = static_cast<float>( 0.1 / std::sqrt( power / static_cast<double>( x.size() ) ) );
        for ( size_t i = 0; i < x.size(); ++i )
        {
            const float ends = std::min( { 1.0f, static_cast<float>( i / 2 ) / 480.0f,
                                           static_cast<float>( frames - i / 2 ) / 14400.0f } );
            pcm.push_back( static_cast<int16_t>( 32767.0f * std::tanh( gain * ends * x[i] ) ) );
        }
    }
    std::FILE *f = std::fopen( path, "wb" );
    if ( f == nullptr ) return;
    const uint32_t bytes = static_cast<uint32_t>( pcm.size() * 2 ), riff = bytes + 36, format[4] = { 16, 0x20001, 48000,
                                                                                                      192000 };
    const uint32_t last = 0x100004;   // four bytes a frame, sixteen bits
    std::fwrite( "RIFF", 1, 4, f );
    std::fwrite( &riff, 4, 1, f );
    std::fwrite( "WAVEfmt ", 1, 8, f );
    std::fwrite( format, 4, 4, f );
    std::fwrite( &last, 4, 1, f );
    std::fwrite( "data", 1, 4, f );
    std::fwrite( &bytes, 4, 1, f );
    std::fwrite( pcm.data(), 2, pcm.size(), f );
    std::fclose( f );
}

/**
 * @brief Plays every sound of @p p on four threads and writes what is kept of it to @p path.
 * @param[in] path    the file
 * @param[in] p       the pool
 * @param[in] render  plays a sound into two buffers of Samples at 48 kHz; called from several threads
 */
inline void write( const char *path, const Pool &p,
                   const std::function<void( const Job &, std::vector<float> &, std::vector<float> & )> &render )
{
    std::vector<std::vector<uint8_t>> kept( p.m_jobs.size() );
    const char                       *wav = std::getenv( "POOL_WAV" );
    std::vector<std::vector<float>>   parts( wav != nullptr ? p.m_jobs.size() : 0 );
    each( kept.size(),
          [&]( size_t i )
          {
              std::vector<float> l( Samples ), r( Samples );
              render( p.m_jobs[i], l, r );
              kept[i] = heard( l, r );
              for ( size_t k = 4 * 48000; wav != nullptr && k < std::min<size_t>( 10 * 48000, l.size() ); ++k )
                  parts[i].insert( parts[i].end(), { l[k], r[k] } );
          } );
    if ( wav != nullptr ) writeWav( wav, parts );
    std::FILE *f = std::fopen( path, "wb" );
    if ( f == nullptr ) return;
    char name[16] = {};
    std::strncpy( name, p.m_name, sizeof( name ) - 1 );
    const int32_t head[8] = {
        static_cast<int32_t>( kept.size() ), p.m_groups, p.m_draws, Moments, Bands, p.m_held ? 1 : 0, p.m_highest, 0
    };
    std::fwrite( name, 1, sizeof( name ), f );
    std::fwrite( head, sizeof( int32_t ), 8, f );
    std::fwrite( p.m_jobs.data(), sizeof( Job ), p.m_jobs.size(), f );
    for ( const auto &k : kept ) std::fwrite( k.data(), 1, k.size(), f );
    std::fclose( f );
}

/** @brief A knob of a synth, for knobs(). */
struct Knob
{
    std::string m_key;           ///< its name in its module
    float       m_low = 0.0f;    ///< its lowest value
    float       m_high = 1.0f;   ///< its highest
    int         m_index = 0;     ///< its index in the module
};

/**
 * @brief POOL_KNOBS=1: which of a synth's knobs do nothing. Until 27.12.2026 nobody had asked: a wavetable menu of 464 played six
 *        stand-ins because its file was never loaded, and the decay of a bass did nothing to it.
 *
 * Every knob goes to its ends on six free draws of the bank (other groups each, so that what it hangs on is on somewhere) until
 * one of them changes, the silent ones then on thirty more: a filter's mode is heard on a filter that has modes. Prints the
 * knobs whose difference stays 50 dB and more under the sound. The modulation's own knobs are left out (an LFO nobody uses
 * changes nothing), and the ways into effects that a dry run leaves out: those are counted, not looked at. Six seconds of the
 * phrase are enough here: the note alone and the first bar.
 * @param[in] name    the synth
 * @param[in] list    its knobs
 * @param[in] render  plays draw @p base (0 .. 35) with a knob (null: none) at a value; called from several threads
 */
inline void
knobs( const char *name, const std::vector<Knob> &list,
       const std::function<void( int, const Knob *, float, std::vector<float> &, std::vector<float> & )> &render )
{
    constexpr size_t                Bases = 6, More = 30, Length = Samples * 6 / 10;
    std::vector<std::vector<float>> l( Bases + More ), r( Bases + More );
    std::vector<std::once_flag>     ready( Bases + More );
    auto                            power = []( const std::vector<float> &x, const std::vector<float> &y )
    {
        double e = 1e-14;
        for ( const auto *v : { &x, &y } )
            for ( const float s : *v ) e += static_cast<double>( s ) * static_cast<double>( s );
        return e;
    };
    // How far a knob's two ends change draw b, in dB against the draw as it is (played once, for all knobs).
    auto change = [&]( size_t b, const Knob &knob, double enough )
    {
        std::call_once( ready[b],
                        [&]
                        {
                            l[b].resize( Length );
                            r[b].resize( Length );
                            render( static_cast<int>( b ), nullptr, 0.0f, l[b], r[b] );
                        } );
        double gap = -200.0;
        for ( const float v : { knob.m_low, knob.m_high } )
        {
            std::vector<float> x( Length ), y( Length );
            render( static_cast<int>( b ), &knob, v, x, y );
            for ( size_t i = 0; i < Length; ++i ) x[i] -= l[b][i], y[i] -= r[b][i];
            gap = std::max( gap, 10.0 * std::log10( power( x, y ) / power( l[b], r[b] ) ) );
            if ( gap >= enough ) break;
        }
        return gap;
    };
    std::vector<double> most( list.size(), -200.0 );
    std::vector<char>   own( list.size() );
    int                 away = 0;
    for ( size_t k = 0; k < list.size(); ++k )
    {
        const std::string &key = list[k].m_key;
        const bool         numbered =
            key.size() > 4 && key.find_first_of( "0123456789" ) <= 4 && key.find( '_' ) != std::string::npos;
        own[k] = !( ( key.compare( 0, 3, "lfo" ) == 0 && numbered ) || ( key.compare( 0, 2, "mx" ) == 0 && numbered ) ||
                    ( key.compare( 0, 3, "mod" ) == 0 && numbered ) || key.compare( 0, 5, "menv_" ) == 0 );
        const bool effect = key.compare( 0, 6, "delay_" ) == 0 || key.find( "send" ) != std::string::npos;
        away += own[k] && effect ? 1 : 0;
        own[k] = own[k] && !effect;
    }
    each( list.size(),
          [&]( size_t k )
          {
              for ( size_t b = 0; b < Bases && own[k] && most[k] < -40.0; ++b )
                  most[k] = std::max( most[k], change( b, list[k], -40.0 ) );
          } );
    each( list.size(),
          [&]( size_t k )
          {
              for ( size_t b = Bases; b < Bases + More && own[k] && most[k] < -50.0; ++b )
                  most[k] = std::max( most[k], change( b, list[k], -50.0 ) );
          } );
    std::string dead;
    int         played = 0;
    for ( size_t k = 0; k < list.size(); ++k )
    {
        played += own[k] ? 1 : 0;
        if ( own[k] && most[k] < -50.0 ) dead += " " + list[k].m_key;
    }
    std::printf( "KNOBS %s: %d of %d looked at, %d lead into effects; without effect:%s\n", name, played,
                 static_cast<int>( list.size() ), away, dead.empty() ? " none" : dead.c_str() );
}

}   // namespace pool
