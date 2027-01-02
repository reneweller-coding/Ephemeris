/**
 * @file PadLayer.cpp
 * @brief The pads' second body and their motion (PadLayer.h).
 */
#include "eph/synth/PadLayer.h"
#include "eph/Dsp.h"
#include "eph/Fft.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <string>

namespace eph
{

const char *const PadToneNames[PadToneCount] = { "Off",    "Strings",  "Choir",    "Monks", "Organ",  "Pipes",
                                                 "Glass",  "Hollow",   "Octaves",  "Brass", "Breath", "Abyss",
                                                 "Nebula", "Overtone", "Fantasia", "Reeds" };
const char *const PadMotionNames[PadMotionCount] = { "Off",    "Ensemble",  "Phaser",  "Flanger", "Vowel",
                                                     "Rotary", "Dimension", "Endless", "Tide",    "Bloom" };

namespace
{
/** @brief The spectra, in PadToneNames' order. */
enum ToneE : int
{
    OFF,
    STRINGS,
    CHOIR,
    MONKS,
    ORGAN,
    PIPES,
    GLASS,
    HOLLOW,
    OCTAVES,
    BRASS,
    BREATH,
    ABYSS,
    NEBULA,
    OVERTONE,
    FANTASIA,
    REEDS
};
/** @brief The motions, in PadMotionNames' order. */
enum MotionE : int
{
    STILL,
    ENSEMBLE,
    PHASER,
    FLANGER,
    VOWEL,
    ROTARY,
    DIMENSION,
    ENDLESS,
    TIDE,
    BLOOM
};

constexpr double HalfTurn = 3.141592653589793;          ///< pi
constexpr int    LoopBits = 16;                         ///< a loop's length as a power of two
constexpr int    Loop = 1 << LoopBits;                  ///< a loop's length: 2.7 s
constexpr double LoopRate = 24000.0;                    ///< its sample rate; nothing in it lies over HighestHz
constexpr double HighestHz = 9000.0;                    ///< the highest partial
constexpr int    Zones = 5;                             ///< the registers
constexpr int    ZoneLow = 42;                          ///< the first one's note (F#2); the others an octave apart each
constexpr float  LoopRms = 0.16f;                       ///< a loop's level

/**
 * @brief A bump on the frequency axis.
 * @param[in] f  the frequency, Hz
 * @param[in] centre  its middle, Hz
 * @param[in] width  how wide it is, Hz
 * @return 0..1
 */
double bump( double f, double centre, double width )
{
    const double x = ( f - centre ) / width;
    return std::exp( -0.5 * x * x );
}
/**
 * @brief A low pass of 12 dB per octave.
 * @param[in] f  the frequency, Hz
 * @param[in] corner  where it begins, Hz
 * @return its gain
 */
double under( double f, double corner )
{
    return 1.0 / ( 1.0 + ( f / corner ) * ( f / corner ) );
}
/**
 * @brief Whether a harmonic is an octave of the first one.
 * @param[in] n  its number
 * @return true for the powers of two
 */
bool isOctave( int n )
{
    return ( n & ( n - 1 ) ) == 0;
}

/**
 * @brief The level of a spectrum's harmonic. Formants stand where they are; everything else goes with the key. No spectrum
 *        leans on the fifth or the seventh harmonic alone: over a minor chord they are its false third and its seventh.
 * @param[in] tone    ToneE
 * @param[in] bright  the bright frame
 * @param[in] n       the harmonic, from 1
 * @param[in] f       its frequency, Hz
 * @return its amplitude
 */
double partial( int tone, bool bright, int n, double f )
{
    const double k = n;
    switch ( tone )
    {
    case STRINGS:
        return std::pow( k, bright ? -0.65 : -1.7 ) * under( f, bright ? 3600.0 : 450.0 ) *
               ( 1.0 + 0.8 * bump( f, 450.0, 130.0 ) + 0.8 * bump( f, 1300.0, 300.0 ) );
    case CHOIR:   // Oo and Ah: the valleys between the formants are what makes a voice
    {
        const double v = bright
                             ? bump( f, 720.0, 110.0 ) + 0.6 * bump( f, 1180.0, 130.0 ) +
                                   0.3 * bump( f, 2800.0, 220.0 ) + 0.18 * bump( f, 3600.0, 300.0 )
                             : bump( f, 330.0, 90.0 ) + 0.18 * bump( f, 750.0, 90.0 ) + 0.05 * bump( f, 2500.0, 200.0 );
        return std::max( std::pow( k, -0.4 ) * ( v + 0.008 ), n == 1 ? 0.3 : 0.0 );
    }
    case MONKS:   // Uh and Oh, men's voices
    {
        const double v = bright ? bump( f, 470.0, 80.0 ) + 0.7 * bump( f, 850.0, 90.0 ) + 0.1 * bump( f, 2500.0, 200.0 )
                                : bump( f, 280.0, 70.0 ) + 0.1 * bump( f, 620.0, 80.0 );
        return std::max( std::pow( k, -0.4 ) * ( v + 0.006 ), n == 1 ? 0.35 : 0.0 );
    }
    case ORGAN:
        switch ( n )
        {
        case 1: return 1.0;
        case 2: return bright ? 0.95 : 0.12;
        case 3: return bright ? 0.6 : 0.3;
        case 4: return bright ? 0.7 : 0.02;
        case 6: return bright ? 0.35 : 0.0;
        case 8: return bright ? 0.5 : 0.0;
        case 16: return bright ? 0.2 : 0.0;
        default: return 0.0;
        }
    case PIPES:   // a flute, and the principals with their mixture
        if ( !bright ) return n <= 4 ? std::pow( k, -3.2 ) : 0.0;
        return isOctave( n ) && n <= 32 ? std::pow( k, -0.55 ) : ( n == 3 || n == 6 || n == 12 ? 0.9 / k : 0.0 );
    case GLASS:   // nothing between the key and its double octave
        switch ( n )
        {
        case 1: return 1.0;
        case 2: return 0.05;
        case 4: return bright ? 0.6 : 0.14;
        case 8: return bright ? 0.42 : 0.01;
        case 16: return bright ? 0.25 : 0.0;
        case 32: return bright ? 0.1 : 0.0;
        default: return 0.0;
        }
    case HOLLOW: return n % 2 == 1 ? std::pow( k, bright ? -0.7 : -2.6 ) * under( f, 3500.0 ) : 0.0;
    case OCTAVES:
        return isOctave( n ) && n <= 32 ? std::pow( k, bright ? -0.35 : -2.2 ) * under( f, bright ? 5000.0 : 900.0 )
                                        : 0.0;
    case BRASS:   // the horn's own hump carries it when it opens, not the key
        return bright ? ( 0.25 + bump( f, 850.0, 380.0 ) ) * std::pow( k, -0.35 ) * under( f, 2200.0 )
                      : std::pow( k, -1.5 ) * under( f, 380.0 );
    case BREATH: return std::pow( k, bright ? -0.8 : -1.8 ) * under( f, bright ? 4500.0 : 450.0 );
    case ABYSS: return n <= 4 ? std::pow( k, bright ? -1.8 : -3.6 ) : 0.0;
    case NEBULA:   // combs that stand between each other: walking from one to the other is a phaser that never repeats
    {
        const double c = std::cos( HalfTurn * ( ( k - 1.0 ) / 5.0 + ( bright ? 0.5 : 0.0 ) ) );
        return std::max( std::pow( k, -0.55 ) * ( 0.004 + std::pow( c, 8.0 ) ) * under( f, 4500.0 ),
                         n == 1 ? 0.35 : 0.0 );
    }
    case OVERTONE:   // a singer's drone and the one harmonic over it: the octave's fifth, then the third octave
    {
        const int    peak = bright ? 8 : 6;
        const double rest = std::pow( k, -2.4 );
        return n == peak ? 0.6 : ( n == peak - 1 || n == peak + 1 ? std::min( rest, 0.02 ) : rest );
    }
    case FANTASIA:   // strings under a bell of octaves
    {
        const double body = std::pow( k, -2.0 ) * under( f, 900.0 );
        if ( !bright ) return body;
        return 0.7 * body + ( n == 4 ? 0.5 : n == 8 ? 0.45 : n == 16 ? 0.3 : n == 32 ? 0.12 : 0.0 );
    }
    case REEDS:
        return ( 0.12 + bump( f, bright ? 850.0 : 480.0, bright ? 330.0 : 160.0 ) ) * std::pow( k, -0.3 ) *
               under( f, bright ? 4500.0 : 700.0 );
    default: return 0.0;
    }
}

/**
 * @brief How wide a harmonic's band is: an ensemble 25 cents, a choir 35, an organ hardly at all.
 * @param[in] tone  the spectrum
 * @param[in] bright  the bright frame, not the dark one
 * @return cents
 */
double widthOf( int tone, bool bright )
{
    static const double Width[PadToneCount][2] = { { 1, 1 },   { 26, 22 }, { 34, 30 },  { 24, 24 },
                                                   { 7, 7 },   { 9, 11 },  { 9, 16 },   { 16, 16 },
                                                   { 34, 40 }, { 15, 17 }, { 80, 115 }, { 26, 40 },
                                                   { 28, 28 }, { 12, 12 }, { 24, 20 },  { 8, 8 } };
    return Width[tone][bright ? 1 : 0];
}

/** @brief How much of a harmonic is a line on its exact frequency, the rest is the band around it: an organ stands still, a
 *         choir floats. With bands alone every tone shimmered alike and no motion was heard over it. */
constexpr double Steady[PadToneCount] = { 1.0, 0.35, 0.4, 0.55, 0.96, 0.9,  0.88, 0.75,
                                          0.5, 0.8,  0.3, 0.6,  0.55, 0.85, 0.6,  0.92 };

/**
 * @brief A register's key, moved by a cent or two so that its harmonics are whole turns of the loop.
 * @param[in] zone  the register
 * @return its frequency, Hz
 */
double zoneHz( int zone )
{
    return std::round( midiToHz( ZoneLow + 12 * zone ) * Loop / LoopRate ) * LoopRate / Loop;
}

/** @brief How far a tone's sides part: a choir stands all over the stage, an organ and a reed in one place. */
constexpr float Apart[PadToneCount] = { 0.0f, 1.0f, 1.0f, 0.6f,  0.3f, 0.35f, 0.8f, 0.5f,
                                        0.9f, 0.7f, 1.0f, 0.45f, 0.9f, 0.6f,  0.8f, 0.25f };

/**
 * @brief The ear's weight on a frequency (ITU-R BS.1770's curve, roughly): the frames of one tone are equally loud.
 * @param[in] f  the frequency, Hz
 * @return the weight
 */
double heard( double f )
{
    const double low = f * f / ( f * f + 45.0 * 45.0 ), high = f * f / ( f * f + 1500.0 * 1500.0 );
    return low * ( 1.0 + 0.58 * high );
}

/** @brief Every spectrum's loops, the same for every instance in the process: 40 MB as floats, half of it as here. */
struct Loops
{
    std::vector<int16_t> m_data[PadToneCount][Zones]
                               [2];   ///< tone, register, frame; Loop + 3 samples (the interpolation)

    Loops()
    {
        const Fft                         fft( Loop );
        std::vector<std::complex<double>> a( Loop );
        std::vector<double>               size( Loop / 2 );
        const double                      bin = LoopRate / Loop;
        for ( int tone = 1; tone < PadToneCount; ++tone )
            for ( int zone = 0; zone < Zones; ++zone )
            {
                // Both frames in one transform: the dark one's samples come out as the real part, the bright one's as
                // the imaginary.
                std::fill( a.begin(), a.end(), std::complex<double>( 0.0, 0.0 ) );
                const double f0 = zoneHz( zone );
                for ( int frame = 0; frame < 2; ++frame )
                {
                    std::fill( size.begin(), size.end(), 0.0 );
                    double power = 0.0;
                    for ( int n = 1; n * f0 < HighestHz; ++n )
                    {
                        const double f = n * f0, level = partial( tone, frame == 1, n, f );
                        if ( level <= 0.0 ) continue;
                        const double centre = f / bin,
                                     sigma = std::max(
                                         0.6,
                                         0.5 * ( std::exp2( widthOf( tone, frame == 1 ) / 1200.0 ) - 1.0 ) * f / bin );
                        const int    from = std::max( 1, static_cast<int>( centre - 4.0 * sigma ) ),
                                     to = std::min( Loop / 2 - 1, static_cast<int>( centre + 4.0 * sigma ) + 1 );
                        double       sum = 0.0;
                        for ( int b = from; b <= to; ++b )
                            sum += std::exp( -( b - centre ) * ( b - centre ) / ( sigma * sigma ) );
                        // The same power, however wide.
                        const double scale = level * std::sqrt( ( 1.0 - Steady[tone] ) / std::max( sum, 1e-9 ) );
                        for ( int b = from; b <= to; ++b )
                            size[static_cast<size_t>( b )] +=
                                scale * std::exp( -0.5 * ( b - centre ) * ( b - centre ) / ( sigma * sigma ) );
                        size[static_cast<size_t>( std::lround( centre ) )] += level * std::sqrt( Steady[tone] );
                        const double w = level * heard( f );
                        power += w * w;
                    }
                    const double gain = power > 0.0 ? 1.0 / std::sqrt( power ) : 0.0;
                    Rng          rng;
                    rng.seed( mixSeed( 0x7061646Cull, static_cast<uint64_t>( 100 * tone + 10 * zone + frame ) ) );
                    for ( int b = 1; b < Loop / 2; ++b )
                    {
                        const double turn = 2.0 * HalfTurn * static_cast<double>( rng.uniform() );
                        const double m = gain * size[static_cast<size_t>( b )];
                        if ( m == 0.0 ) continue;
                        const std::complex<double> v( m * std::cos( turn ), m * std::sin( turn ) );
                        const std::complex<double> i( 0.0, 1.0 );
                        a[static_cast<size_t>( b )] += frame == 0 ? v : i * v;
                        a[static_cast<size_t>( Loop - b )] += frame == 0 ? std::conj( v ) : i * std::conj( v );
                    }
                }
                fft.transform( a, true );
                // A sine of amplitude m is two bins of m each over Loop: the power of the frame is half of what they sum to.
                const double level = LoopRms * Loop / std::sqrt( 2.0 ) * 32767.0;
                for ( int frame = 0; frame < 2; ++frame )
                {
                    std::vector<int16_t> &d = m_data[tone][zone][frame];
                    d.resize( Loop + 3 );
                    for ( int i = 0; i < Loop; ++i )
                    {
                        const double v =
                            frame == 0 ? a[static_cast<size_t>( i )].real() : a[static_cast<size_t>( i )].imag();
                        d[static_cast<size_t>( i )] =
                            static_cast<int16_t>( std::lround( std::clamp( level * v, -32767.0, 32767.0 ) ) );
                    }
                    for ( int i = 0; i < 3; ++i ) d[static_cast<size_t>( Loop + i )] = d[static_cast<size_t>( i )];
                }
            }
    }
};
/**
 * @brief The loops, built at the first call.
 * @return them
 */
const Loops &loops()
{
    static const Loops all;
    return all;
}

/**
 * @brief The loop between two samples, through four points (Catmull-Rom).
 * @param[in] d  the loop
 * @param[in] i  the sample before the first of the two
 * @param[in] x  how far between them, 0..1
 * @return the sample
 */
inline float readLoop( const int16_t *d, uint32_t i, float x )
{
    const int16_t *p = d + i;
    const float    a = p[0], b = p[1], c = p[2], e = p[3];
    return ( b +
             0.5f * x * ( c - a + x * ( 2.0f * a - 5.0f * b + 4.0f * c - e + x * ( 3.0f * ( b - c ) + e - a ) ) ) ) *
           ( 1.0f / 32768.0f );
}

/**
 * @brief The sine of an angle in turns.
 * @param[in] turns  the angle
 * @return its sine
 */
float turnSin( double turns )
{
    return static_cast<float>( std::sin( 2.0 * HalfTurn * ( turns - std::floor( turns ) ) ) );
}
/**
 * @brief The part after the point.
 * @param[in] turns  an angle in turns
 * @return it, 0..1
 */
double wrap( double turns )
{
    return turns - std::floor( turns );
}

/** @brief The vowels a pad sings through, dark to bright: U, O, A, E -- three formants each, Hz. */
constexpr float Vowels[4][3] = {
    { 320.0f, 800.0f, 2300.0f }, { 450.0f, 850.0f, 2600.0f }, { 720.0f, 1200.0f, 2700.0f }, { 480.0f, 1800.0f, 2600.0f }
};
/** @brief The bloom's lines, ms, left and right. */
constexpr float SmearMs[2][4] = { { 29.3f, 43.1f, 61.7f, 83.9f }, { 31.9f, 40.7f, 66.1f, 79.3f } };
}   // namespace

PadLayerSettings padBody( const char *recipe, float bright, Rng &rng )
{
    // A tone: its colour from the darkest preset to the brightest, how far it walks. How much of it: two thirds of the
    // presets are the tone, with a little of the synth, the others the synth with a little of the tone. Half and half
    // makes every pad the mean of all (measured on 27.12.2026: the bank's sounds came closer to each other).
    static const float Tone[PadToneCount][4] = { { 0, 0, 0, 0 },
                                                 { 0.0f, 1.0f, 0.3f, 0.8f },
                                                 { 0.0f, 1.0f, 0.4f, 1.0f },
                                                 { 0.0f, 1.0f, 0.4f, 0.9f },
                                                 { 0.0f, 1.0f, 0.2f, 0.6f },
                                                 { 0.0f, 1.0f, 0.2f, 0.7f },
                                                 { 0.0f, 0.9f, 0.4f, 1.0f },
                                                 { 0.0f, 1.0f, 0.4f, 0.9f },
                                                 { 0.0f, 0.9f, 0.5f, 1.0f },
                                                 { 0.0f, 1.0f, 0.4f, 0.9f },
                                                 { 0.0f, 0.9f, 0.5f, 1.0f },
                                                 { 0.0f, 1.0f, 0.4f, 1.0f },
                                                 { 0.1f, 0.9f, 0.7f, 1.0f },
                                                 { 0.0f, 0.9f, 0.7f, 1.0f },
                                                 { 0.0f, 0.9f, 0.4f, 0.9f },
                                                 { 0.0f, 1.0f, 0.2f, 0.6f } };
    // A motion: its depth, its rate, its tint.
    static const float Move[PadMotionCount][6] = { { 0, 0, 0.1f, 0.1f, 0, 0 },
                                                   { 0.55f, 1.0f, 0.35f, 0.8f, 0.2f, 0.8f },
                                                   { 0.8f, 1.0f, 0.03f, 0.2f, 0.3f, 0.9f },
                                                   { 0.75f, 1.0f, 0.02f, 0.12f, 0.2f, 0.8f },
                                                   { 0.7f, 1.0f, 0.03f, 0.2f, 0.1f, 0.9f },
                                                   { 0.8f, 1.0f, 0.12f, 0.9f, 0.3f, 1.0f },
                                                   { 0.6f, 1.0f, 0.05f, 0.2f, 0.0f, 1.0f },
                                                   { 0.75f, 1.0f, 0.015f, 0.06f, 0.0f, 1.0f },
                                                   { 0.7f, 1.0f, 0.04f, 0.25f, 0.0f, 1.0f },
                                                   { 0.5f, 0.9f, 0.05f, 0.1f, 0.2f, 0.8f } };
    PadLayerSettings   s;
    bool               dust = false, air = false, low = false, lush = false, fast = false;
    const std::string  all = recipe;
    for ( size_t from = 0; from < all.size(); )
    {
        const size_t      to = std::min( all.find( ' ', from ), all.size() );
        const std::string word = all.substr( from, to - from );
        for ( int i = 1; i < PadToneCount; ++i )
            if ( word == PadToneNames[i] ) s.m_tone = i;
        for ( int i = 1; i < PadMotionCount; ++i )
            if ( word == PadMotionNames[i] ) s.m_motion = i;
        dust = dust || word == "dust";
        air = air || word == "air";
        low = low || word == "low";
        lush = lush || word == "lush";
        fast = fast || word == "fast";
        from = to + 1;
    }
    auto         draw = [&]( float a, float b ) { return a + ( b - a ) * rng.uniform(); };
    auto         drawLog = [&]( float a, float b ) { return a * std::pow( b / a, rng.uniform() ); };
    const float *t = Tone[s.m_tone], *m = Move[s.m_motion];
    const bool   leads = rng.uniform() < 0.67f || lush;
    s.m_mix = leads ? draw( 0.78f, 1.0f ) : draw( 0.2f, 0.42f );
    s.m_colour = std::clamp( t[0] + ( t[1] - t[0] ) * bright + 0.5f * ( rng.uniform() - 0.5f ), 0.0f, 1.0f );
    // Away from the middle, where all are the mean of their two frames; and some stand nearly still while the others walk
    // far, or all of them move alike.
    const float off = 2.0f * s.m_colour - 1.0f;
    s.m_colour = 0.5f + 0.5f * std::copysign( std::sqrt( std::abs( off ) ), off );
    s.m_walk = rng.uniform() < 0.35f ? 0.4f * t[2] : draw( 0.5f * ( t[2] + t[3] ), t[3] );
    s.m_walkHz = drawLog( 0.03f, 0.2f );
    s.m_dust = dust ? draw( 0.45f, 0.95f ) : 0.0f * rng.uniform();
    s.m_air = air ? draw( 0.3f, 0.8f ) : 0.0f * rng.uniform();   // (a breath in all of them makes them alike)
    s.m_low = low ? draw( 0.4f, 0.9f ) : 0.0f * rng.uniform();
    s.m_depth = draw( m[0], m[1] );
    s.m_rateHz = drawLog( m[2], m[3] ) * ( fast ? 3.0f : 1.0f );
    s.m_tint = draw( m[4], m[5] );
    return s;
}

double padToneMiddle( int tone, bool bright, int pitch )
{
    const double f0 = midiToHz( pitch );
    double       sum = 0.0, half = 0.0;
    for ( int n = 1; n * f0 < HighestHz; ++n )
    {
        const double p = partial( tone, bright, n, n * f0 );
        sum += p * p;
    }
    for ( int n = 1; n * f0 < HighestHz; ++n )
    {
        const double p = partial( tone, bright, n, n * f0 );
        half += p * p;
        if ( 2.0 * half >= sum ) return n * f0;
    }
    return 0.0;
}

void PadTone::prepare()
{
    loops();
}

void PadTone::start( int tone, int pitch, double sr, double at )
{
    m_tone = std::clamp( tone, 1, PadToneCount - 1 );
    m_zone = std::clamp( ( pitch - ZoneLow + 6 ) / 12, 0, Zones - 1 );
    m_step = midiToHz( pitch ) / zoneHz( m_zone ) * LoopRate / sr;
    m_at = wrap( at ) * Loop;
}

float PadTone::tick( double cents, float bright )
{
    const auto    &frames = loops().m_data[m_tone][m_zone];
    const uint32_t i = static_cast<uint32_t>( m_at );
    const float    x = static_cast<float>( m_at - i ), b = std::clamp( bright, 0.0f, 1.0f );
    const float    y = ( 1.0f - b ) * readLoop( frames[0].data(), i, x ) + b * readLoop( frames[1].data(), i, x );
    m_at += m_step * std::exp2( cents / 1200.0 );
    while ( m_at >= Loop ) m_at -= Loop;
    return y;
}

void PadLayer::prepare( double sampleRate, uint64_t seed )
{
    m_sr = sampleRate;
    loops();
    m_rng = mixSeed( seed, 0x506164ull ) | 1ull;
    size_t len = 1;
    while ( len < static_cast<size_t>( 0.06 * sampleRate ) ) len <<= 1;
    for ( std::vector<float> &l : m_line ) l.assign( len, 0.0f );
    m_mask = len - 1;
    for ( int c = 0; c < 2; ++c )
        for ( int j = 0; j < Smears; ++j )
            m_smear[c][j].assign( static_cast<size_t>( 0.001 * SmearMs[c][j] * sampleRate ) + 1, 0.0f );
    m_sideG = 1.0f - std::exp( static_cast<float>( -2.0 * HalfTurn * 130.0 / sampleRate ) );
    m_count = 0;
    m_walk = m_lfo = m_fast = 0.0;
    m_order = 0;
    m_wet = 0.0f;
    m_mixPad = 1.0f;
    m_mixTone = 0.0f;
    silence();
    set( m_s );
}

void PadLayer::set( const PadLayerSettings &s )
{
    const bool other = s.m_motion != m_s.m_motion;
    if ( other ) clearMotion();
    m_s = s;
    m_s.m_tone = std::clamp( s.m_tone, 0, PadToneCount - 1 );
    m_s.m_motion = std::clamp( s.m_motion, 0, PadMotionCount - 1 );
    if ( other )
    {
        // The new motion's numbers at once, not at the next control point (02.01.2027): up to 32 samples it ran on the old
        // one's, and a delay in samples as an all-pass coefficient blew up for good.
        motionPoint( m_now );
        std::fill( std::begin( m_by ), std::end( m_by ), 0.0f );
    }
    // The attack aims a little over the top and arrives in its time; the release is 40 dB down after its own.
    m_attack = 1.0f - std::exp( static_cast<float>( -1.466 / ( std::max( 0.005f, s.m_attackS ) * m_sr ) ) );
    m_release = 1.0f - std::exp( static_cast<float>( -4.6 / ( std::max( 0.03f, s.m_releaseS ) * m_sr ) ) );
    m_decay = 1.0f - std::exp( static_cast<float>( -3.0 / ( std::max( 0.03f, s.m_decayS ) * m_sr ) ) );
}

double PadLayer::chance()
{
    m_rng ^= m_rng << 13;
    m_rng ^= m_rng >> 7;
    m_rng ^= m_rng << 17;
    return static_cast<double>( m_rng >> 11 ) / 9007199254740992.0;
}

void PadLayer::scatter( Grain &g, bool first )
{
    const double seconds = 0.1 * std::pow( 9.0, chance() );
    g.m_inc = static_cast<float>( 1.0 / ( seconds * m_sr ) );
    g.m_phase =
        -static_cast<float>( chance() * ( first ? 1.0 : 0.5 ) );   // a pause before it, of its own length at most
    g.m_at = chance() * Loop;
    g.m_octave = chance() < 0.4 ? 2.0f : 1.0f;
    const float side = static_cast<float>( chance() ), at = static_cast<float>( chance() );
    const float quiet = g.m_octave > 1.5f ? 0.5f : 1.0f;
    g.m_l = quiet * std::cos( 0.5f * static_cast<float>( HalfTurn ) * side );
    g.m_r = quiet * std::sin( 0.5f * static_cast<float>( HalfTurn ) * side );
    g.m_dark = std::cos( 0.5f * static_cast<float>( HalfTurn ) * at );
    g.m_bright = std::sin( 0.5f * static_cast<float>( HalfTurn ) * at );
}

void PadLayer::noteOn( int pitch, float velocity, int id, double cents )
{
    Key *k = nullptr;
    for ( Key &c : m_keys )
        if ( !c.m_on )
        {
            k = &c;
            break;
        }
    if ( k == nullptr )
    {
        k = &m_keys[0];
        for ( Key &c : m_keys )
            if ( c.m_order < k->m_order ) k = &c;
    }
    const float env = k->m_on ? k->m_env : 0.0f;
    *k = Key{};
    k->m_env = env;
    k->m_on = k->m_held = true;
    k->m_pitch = pitch;
    k->m_id = id;
    k->m_velocity = velocity;
    k->m_order = ++m_order;
    k->m_zone = std::clamp( ( pitch - ZoneLow + 6 ) / 12, 0, Zones - 1 );
    const double off = std::exp2( cents / 1200.0 );
    k->m_step = off * midiToHz( pitch ) / zoneHz( k->m_zone ) * LoopRate / m_sr;
    k->m_at = chance() * Loop;
    k->m_apart = static_cast<uint32_t>( ( 0.35 + 0.3 * chance() ) * Loop );
    k->m_walkA = static_cast<float>( chance() );
    k->m_walkB = static_cast<float>( chance() );
    for ( Grain &g : k->m_grain ) scatter( g, true );
    k->m_subPhase = 0.0;
    const double sub = midiToHz( pitch >= 40 ? pitch - 12 : pitch );   // not under 41 Hz
    k->m_subInc = off * sub / m_sr;
}

void PadLayer::noteOff( int id )
{
    for ( Key &k : m_keys )
        if ( k.m_on && k.m_held && k.m_id == id ) k.m_held = false;
}

void PadLayer::clearMotion()
{
    for ( int c = 0; c < 2; ++c )
    {
        std::fill( m_line[c].begin(), m_line[c].end(), 0.0f );
        for ( int j = 0; j < Smears; ++j )
        {
            std::fill( m_smear[c][j].begin(), m_smear[c][j].end(), 0.0f );
            m_smearAt[c][j] = 0;
        }
        for ( float &v : m_ap[c] ) v = 0.0f;
        for ( float &v : m_band[c] ) v = 0.0f;
        m_fb[c] = 0.0f;
    }
    m_wet = 0.0f;
    m_fresh = true;
}

void PadLayer::silence()
{
    for ( Key &k : m_keys ) k = Key{};
    m_live = 0;
    m_airLevel = 0.0f;
    m_side = 0.0f;
    for ( auto &s : m_airState ) s[0] = s[1] = 0.0f;
    clearMotion();
    m_ring = 0.0f;
}

void PadLayer::motionPoint( float ( &to )[8] ) const
{
    const float  tint = std::clamp( m_s.m_tint, 0.0f, 1.0f ), fs = static_cast<float>( m_sr );
    const double turn = m_lfo;
    auto         corner = [&]( float hz )
    {
        const float g = std::tan( static_cast<float>( HalfTurn ) * std::min( hz, 0.4f * fs ) / fs );
        return ( g - 1.0f ) / ( g + 1.0f );
    };
    switch ( m_s.m_motion )
    {
    case ENSEMBLE:   // three lines a third of a turn apart, a slow sweep and a fast shiver on it
        for ( int i = 0; i < 3; ++i )
            to[i] = fs * 0.001f *
                    ( 6.0f + 2.0f * tint + ( 0.5f + 0.6f * tint ) * turnSin( turn + i / 3.0 ) +
                      0.07f * turnSin( m_fast + i / 3.0 ) );
        break;
    case PHASER:
        for ( int c = 0; c < 2; ++c ) to[c] = corner( 560.0f * std::exp2( 2.1f * turnSin( turn + 0.21 * c ) ) );
        break;
    case FLANGER:
        for ( int c = 0; c < 2; ++c ) to[c] = fs * 0.001f * ( 0.7f + 2.6f * ( 1.0f + turnSin( turn + 0.25 * c ) ) );
        break;
    case VOWEL:
        for ( int c = 0; c < 2; ++c )
        {
            const float at = std::clamp( 3.0f * tint + 0.9f * turnSin( turn + 0.12 * c ), 0.0f, 2.999f );
            const int   v = static_cast<int>( at );
            for ( int b = 0; b < 3; ++b )
            {
                const float hz =
                    Vowels[v][b] * std::pow( Vowels[v + 1][b] / Vowels[v][b], at - static_cast<float>( v ) );
                to[3 * c + b] = std::tan( static_cast<float>( HalfTurn ) * hz / fs );
            }
        }
        break;
    case ROTARY:
        to[0] = turnSin( turn );
        to[1] = turnSin( 0.83 * turn + 0.25 );
        to[2] = fs * 0.001f * ( 0.6f + ( 0.05f + 0.2f * tint ) * turnSin( turn + 0.25 ) );
        to[3] = fs * 0.001f * ( 0.6f - ( 0.05f + 0.2f * tint ) * turnSin( turn + 0.25 ) );
        break;
    case DIMENSION:
        to[0] = fs * 0.001f * ( 7.1f + 0.35f * turnSin( turn ) );
        to[1] = fs * 0.001f * ( 17.3f + 6.0f * tint - 0.35f * turnSin( turn ) );
        to[2] = fs * 0.001f * ( 11.9f - 0.35f * turnSin( turn ) );
        to[3] = fs * 0.001f * ( 23.7f + 6.0f * tint + 0.35f * turnSin( turn ) );
        break;
    case ENDLESS:   // two sweeps half a run apart, each heard only while it is far from its ends
        for ( int c = 0; c < 2; ++c )
            for ( int i = 0; i < 2; ++i )
            {
                double p = wrap( turn + 0.5 * i + 0.25 * c );
                to[4 + 2 * c + i] = static_cast<float>( std::sin( HalfTurn * p ) * std::sin( HalfTurn * p ) );
                if ( tint < 0.5f ) p = 1.0 - p;
                to[2 * c + i] = corner( 110.0f * static_cast<float>( std::exp2( 5.2 * p ) ) );
            }
        break;
    case TIDE:
        for ( int c = 0; c < 2; ++c )
            for ( int b = 0; b < 3; ++b )
                to[3 * c + b] =
                    1.0f + ( b == 0 ? 0.4f : 0.97f ) * turnSin( ( b == 2 ? 1.27 : 1.0 ) * turn + b / 3.0 + 0.17 * c );
        break;
    default: break;
    }
}

void PadLayer::control()
{
    const double seconds = ControlEvery / m_sr;
    m_walk += seconds * static_cast<double>( m_s.m_walkHz );
    // (An endless sweep shifts the pitch by its rate: it runs slower, or it would bend the pad.)
    m_lfo += seconds * static_cast<double>( m_s.m_rateHz ) * ( m_s.m_motion == ENDLESS ? 0.3 : 1.0 );
    m_fast += seconds * ( 4.6 + 2.0 * static_cast<double>( m_s.m_rateHz ) );
    // The blend at equal power, the depth, gliding in a tenth of a second.
    const float glide = 1.0f - std::exp( static_cast<float>( -seconds / 0.1 ) );
    const float mix = m_s.m_tone == 0 ? 0.0f : std::clamp( m_s.m_mix, 0.0f, 1.0f );
    m_mixPad += glide * ( std::cos( 0.5f * static_cast<float>( HalfTurn ) * mix ) - m_mixPad );
    m_mixTone += glide * ( std::sin( 0.5f * static_cast<float>( HalfTurn ) * mix ) * m_s.m_gain - m_mixTone );
    m_wet += glide * ( ( m_s.m_motion == 0 ? 0.0f : std::clamp( m_s.m_depth, 0.0f, 1.0f ) ) - m_wet );
    // Every key's place between the frames, its low pass, whether it is the lowest one.
    const float damp = 1.41421356f - 1.2f * std::clamp( m_s.m_resonance, 0.0f, 1.0f );
    m_live = 0;
    const Key *lowest = nullptr;
    float      breath = 0.0f;
    for ( const Key &k : m_keys )
        if ( k.m_on && ( lowest == nullptr || ( k.m_held && !lowest->m_held ) ||
                         ( k.m_held == lowest->m_held && k.m_pitch < lowest->m_pitch ) ) )
            lowest = &k;
    for ( Key &k : m_keys )
    {
        if ( !k.m_on ) continue;
        ++m_live;
        breath += k.m_env * k.m_velocity;
        const float at = std::clamp( m_s.m_colour + 0.7f * m_s.m_walk *
                                                        ( 0.62f * turnSin( m_walk + k.m_walkA ) +
                                                          0.38f * turnSin( 1.618 * m_walk + k.m_walkB ) ),
                                     0.0f, 1.0f );
        const float dark = std::cos( 0.5f * static_cast<float>( HalfTurn ) * at ),
                    bright = std::sin( 0.5f * static_cast<float>( HalfTurn ) * at );
        const bool  first = k.m_g == 0.1f && k.m_a2 == 0.0f;
        if ( first )
        {
            k.m_dark = dark;
            k.m_bright = bright;
        }
        // The keys of a chord come forward and step back, each in its own time.
        const float swell = 1.0f - 0.36f * m_s.m_walk * ( 1.0f + turnSin( 0.73 * m_walk + 0.5 + k.m_walkB ) );
        if ( first ) k.m_swell = swell;
        k.m_swellStep = ( swell - k.m_swell ) / ControlEvery;
        k.m_darkStep = ( dark - k.m_dark ) / ControlEvery;
        k.m_brightStep = ( bright - k.m_bright ) / ControlEvery;
        // The pad's cutoff a little up (a spectrum falls off by itself), following the key by half; never so low that the
        // key itself is gone.
        const float hz = static_cast<float>( midiToHz( k.m_pitch ) );
        const float fc = std::clamp( 1.3f * m_s.m_cutoffHz *
                                         std::exp2( static_cast<float>( k.m_pitch - 60 ) / 24.0f +
                                                    m_s.m_envOctaves * k.m_env + 1.6f * m_s.m_walk * ( at - 0.5f ) ),
                                     1.5f * hz, static_cast<float>( 0.4 * m_sr ) );
        k.m_g = std::tan( static_cast<float>( HalfTurn ) * fc / static_cast<float>( m_sr ) );
        k.m_a1 = 1.0f / ( 1.0f + k.m_g * ( k.m_g + damp ) );
        k.m_a2 = k.m_g * k.m_a1;
        k.m_subTo = &k == lowest ? 1.0f : 0.0f;
        k.m_sub += glide * 0.4f * ( k.m_subTo - k.m_sub );
    }
    m_dust += glide * ( std::clamp( m_s.m_dust, 0.0f, 1.0f ) - m_dust );
    m_airLevel += glide * ( m_s.m_air * std::min( breath, 2.5f ) * 0.05f - m_airLevel );
    m_airG = 1.0f - std::exp( -2.0f * static_cast<float>( HalfTurn ) * 900.0f *
                              std::exp2( 1.1f * turnSin( 0.7 * m_walk ) + 0.5f * turnSin( 1.9 * m_walk + 0.3 ) ) /
                              static_cast<float>( m_sr ) );
    float to[8] = {};
    motionPoint( to );
    for ( int i = 0; i < 8; ++i )
    {
        if ( m_fresh ) m_now[i] = to[i];
        m_by[i] = ( to[i] - m_now[i] ) / ControlEvery;
    }
    m_fresh = false;
}

float PadLayer::line( int side, float delay ) const
{
    const float  pos = static_cast<float>( m_write + m_mask + 1 ) - delay;
    const size_t i = static_cast<size_t>( pos );
    const float  x = pos - static_cast<float>( i );
    return m_line[side][i & m_mask] + x * ( m_line[side][( i + 1 ) & m_mask] - m_line[side][i & m_mask] );
}

float PadLayer::allpass( int side, int first, int stages, float a, float in )
{
    float *z = m_ap[side] + first;
    for ( int s = 0; s < stages; ++s )
    {
        const float out = a * in + z[s];
        z[s] = in - a * out;
        in = out;
    }
    return in;
}

void PadLayer::move( float &l, float &r )
{
    const float d = m_wet, tint = std::clamp( m_s.m_tint, 0.0f, 1.0f );
    float       x[2] = { l, r };
    switch ( m_s.m_motion )
    {
    case ENSEMBLE:
    {
        m_line[0][m_write] = 0.5f * ( l + r );
        const float a = line( 0, m_now[0] ), b = line( 0, m_now[1] ), c = line( 0, m_now[2] );
        const float dry = 1.0f - 0.55f * d;
        l = dry * l + d * ( 0.8f * a + 0.45f * b );
        r = dry * r + d * ( 0.8f * c + 0.45f * b );
        break;
    }
    case PHASER:
        for ( int c = 0; c < 2; ++c )
        {
            const float w = allpass( c, 0, 6, m_now[c], x[c] + 0.82f * tint * m_fb[c] );
            m_fb[c] = w;
            x[c] = ( 1.0f - 0.42f * d ) * x[c] + 0.58f * d * w;
        }
        l = x[0];
        r = x[1];
        break;
    case FLANGER:
        for ( int c = 0; c < 2; ++c )
        {
            const float w = line( c, m_now[c] );
            m_line[c][m_write] = x[c] - 0.7f * tint * w;
            x[c] = ( 1.0f - 0.4f * d ) * x[c] + 0.55f * d * w;
        }
        l = x[0];
        r = x[1];
        break;
    case VOWEL:
        for ( int c = 0; c < 2; ++c )
        {
            static constexpr float Level[3] = { 1.0f, 0.6f, 0.22f };
            float                  sum = 0.0f;
            for ( int b = 0; b < 3; ++b )
            {
                const float g = m_now[3 * c + b], k = 0.16f + 0.03f * static_cast<float>( b );
                float      *z = m_band[c] + 2 * b;
                const float h = ( x[c] - ( k + g ) * z[0] - z[1] ) / ( 1.0f + g * ( g + k ) );
                const float v1 = g * h, bp = v1 + z[0];
                z[0] = bp + v1;
                const float v2 = g * bp, lp = v2 + z[1];
                z[1] = lp + v2;
                sum += Level[b] * k * bp;
            }
            x[c] = ( 1.0f - 0.65f * d ) * x[c] + 2.6f * d * sum;
        }
        l = x[0];
        r = x[1];
        break;
    case ROTARY:
    {
        // The horn over 600 Hz throws the sound from side to side, the drum below it hardly does.
        const float g = m_sideG * 4.0f;
        for ( int c = 0; c < 2; ++c )
        {
            m_band[c][0] += g * ( x[c] - m_band[c][0] );
            m_line[c][m_write] = x[c] - m_band[c][0];
        }
        const float horn = 0.6f * d * m_now[0], drum = 0.25f * d * m_now[1];
        l = m_band[0][0] * ( 1.0f + drum ) + line( 0, m_now[2] ) * ( 1.0f + horn );
        r = m_band[1][0] * ( 1.0f - drum ) + line( 1, m_now[3] ) * ( 1.0f - horn );
        break;
    }
    case DIMENSION:
    {
        m_line[0][m_write] = l;
        m_line[1][m_write] = r;
        const float w = 0.55f * d, dry = 1.0f - 0.25f * d;
        const float a = line( 0, m_now[0] ) - line( 1, m_now[1] ), b = line( 1, m_now[2] ) - line( 0, m_now[3] );
        l = dry * l + w * a;
        r = dry * r + w * b;
        break;
    }
    case ENDLESS:
        for ( int c = 0; c < 2; ++c )
        {
            const float a = allpass( c, 0, 8, m_now[2 * c], x[c] ), b = allpass( c, 8, 8, m_now[2 * c + 1], x[c] );
            x[c] = ( 1.0f - 0.35f * d ) * x[c] + 0.75f * d * ( m_now[4 + 2 * c] * a + m_now[5 + 2 * c] * b );
        }
        l = x[0];
        r = x[1];
        break;
    case TIDE:
        for ( int c = 0; c < 2; ++c )
        {
            m_band[c][0] += 2.6f * m_sideG * ( x[c] - m_band[c][0] );   // 350 Hz
            const float rest = x[c] - m_band[c][0];
            m_band[c][1] += 8.0f * m_sideG * ( rest - m_band[c][1] );   // 1.2 kHz
            const float  low = m_band[c][0], mid = m_band[c][1], high = rest - mid;
            const float *g = m_now + 3 * c;
            x[c] += d * ( ( g[0] - 1.0f ) * low + ( g[1] - 1.0f ) * mid + ( g[2] - 1.0f ) * high );
        }
        l = x[0];
        r = x[1];
        break;
    case BLOOM:
        for ( int c = 0; c < 2; ++c )
        {
            const float g = 0.45f + 0.25f * tint;
            float       v = x[c];
            for ( int j = 0; j < Smears; ++j )
            {
                std::vector<float> &z = m_smear[c][j];
                size_t             &at = m_smearAt[c][j];
                const float         old = z[at], in = v + g * old;
                z[at] = in;
                v = old - g * in;
                if ( ++at >= z.size() ) at = 0;
            }
            x[c] = ( 1.0f - 0.7f * d ) * x[c] + 0.75f * d * v;
        }
        l = x[0];
        r = x[1];
        break;
    default: break;
    }
    m_write = ( m_write + 1 ) & m_mask;
    for ( int i = 0; i < 8; ++i ) m_now[i] += m_by[i];
}

void PadLayer::process( float *L, float *R, int n )
{
    const Loops &all = loops();
    const float  far = Apart[m_s.m_tone], near = std::sqrt( 1.0f - far * far );
    for ( int i = 0; i < n; ++i, ++m_count )
    {
        if ( m_count % ControlEvery == 0 ) control();
        float l = 0.0f, r = 0.0f, deep = 0.0f, breath[2] = { 0.0f, 0.0f };
        for ( Key &k : m_keys )
        {
            if ( !k.m_on ) continue;
            if ( k.m_held && !k.m_topped )
            {
                k.m_env = std::min( 1.0f, k.m_env + m_attack * ( 1.3f - k.m_env ) );
                k.m_topped = k.m_env >= 1.0f;
            }
            else if ( k.m_held )
                k.m_env += m_decay * ( m_s.m_sustain - k.m_env );
            else
            {
                k.m_env -= m_release * k.m_env;
                if ( k.m_env < 1e-4f )
                {
                    k.m_on = false;
                    continue;
                }
            }
            const float amp = k.m_env * k.m_velocity * k.m_swell;
            k.m_swell += k.m_swellStep;
            float y[2] = { 0.0f, 0.0f };
            if ( m_s.m_tone > 0 )
            {
                const int16_t *a = all.m_data[m_s.m_tone][k.m_zone][0].data(),
                              *b = all.m_data[m_s.m_tone][k.m_zone][1].data();
                const uint32_t at = static_cast<uint32_t>( k.m_at );
                const float    x = static_cast<float>( k.m_at - at );
                const uint32_t other = ( at + k.m_apart ) & ( Loop - 1 );
                y[0] = k.m_dark * readLoop( a, at, x ) + k.m_bright * readLoop( b, at, x );
                y[1] = k.m_dark * readLoop( a, other, x ) + k.m_bright * readLoop( b, other, x );
                y[1] = near * y[0] + far * y[1];
                if ( m_dust > 0.001f )
                {
                    float dl = 0.0f, dr = 0.0f;
                    for ( Grain &g : k.m_grain )
                    {
                        g.m_phase += g.m_inc;
                        if ( g.m_phase >= 1.0f ) scatter( g, false );
                        if ( g.m_phase <= 0.0f ) continue;
                        const float    w = 4.0f * g.m_phase * ( 1.0f - g.m_phase ), v = w * w;
                        const uint32_t gi = static_cast<uint32_t>( g.m_at );
                        const float    gx = static_cast<float>( g.m_at - gi );
                        const float s = v * ( g.m_dark * readLoop( a, gi, gx ) + g.m_bright * readLoop( b, gi, gx ) );
                        dl += g.m_l * s;
                        dr += g.m_r * s;
                        g.m_at += k.m_step * static_cast<double>( g.m_octave );
                        while ( g.m_at >= Loop ) g.m_at -= Loop;
                    }
                    const float hold = 1.0f - m_dust;
                    y[0] = hold * y[0] + 1.7f * m_dust * dl;
                    y[1] = hold * y[1] + 1.7f * m_dust * dr;
                }
            }
            k.m_dark += k.m_darkStep;
            k.m_bright += k.m_brightStep;
            k.m_at += k.m_step;
            if ( k.m_at >= Loop ) k.m_at -= Loop;
            for ( int c = 0; c < 2; ++c )
            {
                const float v3 = y[c] - k.m_s2[c], v1 = k.m_a1 * k.m_s1[c] + k.m_a2 * v3, v2 = k.m_s2[c] + k.m_g * v1;
                k.m_s1[c] = 2.0f * v1 - k.m_s1[c];
                k.m_s2[c] = 2.0f * v2 - k.m_s2[c];
                y[c] = v2;
            }
            // The sine an octave under the lowest key, with a little of its own octave so that small speakers show it.
            if ( m_s.m_low > 0.0f && k.m_sub > 1e-4f )
            {
                deep += amp * 0.16f * m_s.m_low * k.m_sub *
                        ( turnSin( k.m_subPhase ) + 0.12f * turnSin( 2.0 * k.m_subPhase ) );
                k.m_subPhase += k.m_subInc;
                if ( k.m_subPhase >= 1.0 ) k.m_subPhase -= 1.0;
            }
            l += amp * y[0];
            r += amp * y[1];
        }
        // Under 130 Hz the two sides are one: a wide bass is a weak one.
        const float side = 0.5f * ( l - r );
        m_side += m_sideG * ( side - m_side );
        l -= m_side;
        r += m_side;
        if ( m_airLevel > 1e-6f )
            for ( int c = 0; c < 2; ++c )
            {
                m_rng ^= m_rng << 13;
                m_rng ^= m_rng >> 7;
                m_rng ^= m_rng << 17;
                const float w = static_cast<float>( static_cast<int32_t>( m_rng >> 32 ) ) * ( 1.0f / 2147483648.0f );
                float      *z = m_airState[c];
                z[0] += m_airG * ( w - z[0] );              // under the band's top
                z[1] += 0.45f * m_airG * ( z[0] - z[1] );   // and over its bottom
                breath[c] = m_airLevel * 4.0f * ( z[0] - z[1] );
            }
        l = m_mixPad * L[i] + m_mixTone * l + m_s.m_gain * ( deep + breath[0] );
        r = m_mixPad * R[i] + m_mixTone * r + m_s.m_gain * ( deep + breath[1] );
        if ( m_s.m_motion != 0 ) move( l, r );
        L[i] = l;
        R[i] = r;
        m_ring = std::max( m_ring * 0.9999f, std::max( std::fabs( l ), std::fabs( r ) ) );
    }
}

}   // namespace eph
