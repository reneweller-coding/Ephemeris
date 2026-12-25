/**
 * @file GuitarPedals.cpp
 * @brief The guitar's pedals (see GuitarPedals.h).
 * @note Copied from Nacreous `Core/src/fx/GuitarPedals.cpp` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#include "eph/fx/GuitarPedals.h"
#include <algorithm>
#include <cmath>

namespace eph
{

namespace
{

constexpr double PiD = 3.14159265358979323846;   ///< pi, in double
constexpr double TauD = 6.283185307179586;       ///< two pi, in double
constexpr double Is = 2.52e-9;                   ///< the 1N914's saturation current, A
constexpr double NVt = 1.752 * 0.02585;          ///< ... its n Vt, V

/**
 * @brief A one-pole low pass's coefficient for @p hz at @p sr.
 * @param[in] hz  the corner
 * @param[in] sr  the rate
 * @return the coefficient (y += k (x - y))
 */
double onePole( double hz, double sr )
{
    return 1.0 - std::exp( -TauD * hz / sr );
}

}   // namespace

// ------------------------------------------------------------------------------------------------- the compressor

void PedalCompressor::prepare( double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m_aA = static_cast<float>( std::exp( -1.0 / ( 0.002 * m_sr ) ) );
    m_aR = static_cast<float>( std::exp( -1.0 / ( 0.15 * m_sr ) ) );
    m_yL = 0.0f;
    set( m_amount );
}

void PedalCompressor::set( float amount )
{
    m_amount = std::clamp( amount, 0.0f, 1.0f );
    m_t = -6.0f - 24.0f * m_amount;
    m_r = 1.0f + 7.0f * m_amount;
    m_makeup = -m_t * ( 1.0f - 1.0f / m_r ) * 0.5f;
}

float PedalCompressor::process( float x )
{
    if ( m_amount <= 0.0f ) return x;
    // The gain computer with a 6 dB soft knee, the smooth branching peak detector on its reduction (Giannoulis 2012).
    constexpr float W = 6.0f;
    const float     xg = 20.0f * std::log10( std::fabs( x ) + 1e-9f );
    const float     over = xg - m_t;
    float           yg = xg;
    if ( 2.0f * over > W )
        yg = m_t + over / m_r;
    else if ( 2.0f * over > -W )
        yg = xg + ( 1.0f / m_r - 1.0f ) * ( over + 0.5f * W ) * ( over + 0.5f * W ) / ( 2.0f * W );
    const float xl = xg - yg;
    m_yL = xl > m_yL ? m_aA * m_yL + ( 1.0f - m_aA ) * xl : m_aR * m_yL + ( 1.0f - m_aR ) * xl;
    return x * std::pow( 10.0f, ( m_makeup - m_yL ) / 20.0f );
}

// ------------------------------------------------------------------------------------------------- the diodes

void DiodeFeedback::set( double r, double c, double dt )
{
    m_r = r;
    m_c = c;
    m_dt = dt;
}

double DiodeFeedback::process( double i )
{
    // Backward Euler: v - v0 - dt / C (i - v / R - 2 Is sinh(v / nVt)) = 0, Newton's method, the steps limited (the
    // exponential would throw a first guess far off).
    const double k = m_dt / m_c;
    double       v = m_v;
    for ( int it = 0; it < 6; ++it )
    {
        const double e = std::exp( std::clamp( v / NVt, -40.0, 40.0 ) );
        const double sh = 0.5 * ( e - 1.0 / e ), ch = 0.5 * ( e + 1.0 / e );
        const double f = v - m_v - k * ( i - v / m_r - 2.0 * Is * sh );
        const double df = 1.0 + k * ( 1.0 / m_r + 2.0 * Is * ch / NVt );
        v -= std::clamp( f / df, -0.1, 0.1 );
    }
    m_v = v;
    return v;
}

// ------------------------------------------------------------------------------------------------- the drives

void DrivePedal::prepare( double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m_kHp = std::exp( -TauD * 100.0 / ( 4.0 * m_sr ) );
    set( m_type, m_gain, m_tone, m_level );
    reset();
}

void DrivePedal::reset()
{
    m_c3 = m_i1 = 0.0;
    m_ts.reset();
    for ( DiodeFeedback &d : m_muff ) d.reset();
    for ( int i = 0; i < 3; ++i ) m_hp[i] = m_hpIn[i] = 0.0;
    m_lp = m_lp2 = m_hpT = m_hpTIn = 0.0;
}

void DrivePedal::set( int type, float gain, float tone, float level )
{
    m_type = std::clamp( type, 0, static_cast<int>( DrivePedalE::COUNT ) - 1 );
    m_gain = std::clamp( gain, 0.0f, 1.0f );
    m_tone = std::clamp( tone, 0.0f, 1.0f );
    m_level = std::clamp( level, 0.0f, 1.0f );
    const double dt = 1.0 / ( 4.0 * m_sr );
    // The Tube Screamer: 51 k and the 500 k drive pot (audio taper) across 51 pF.
    m_ts.set( 51e3 + 500e3 * m_gain * m_gain, 51e-12, dt );
    // The Big Muff's stages: 470 k across 470 pF and the diodes.
    for ( DiodeFeedback &d : m_muff ) d.set( 470e3, 470e-12, dt );
}

float DrivePedal::fast( float x )
{
    const double dt = 1.0 / ( 4.0 * m_sr );
    if ( m_type == static_cast<int>( DrivePedalE::OVERDRIVE ) )
    {
        // The ground leg: 4.7 k in series with 47 nF from the inverting input, trapezoidal; its current flows through the
        // feedback network.
        constexpr double R4 = 4.7e3, C3 = 47e-9;
        const double     v = x;
        const double     c3 = ( m_c3 + dt / ( 2.0 * C3 ) * ( m_i1 + v / R4 ) ) / ( 1.0 + dt / ( 2.0 * R4 * C3 ) );
        const double     i1 = ( v - c3 ) / R4;
        m_c3 = c3;
        m_i1 = i1;
        return static_cast<float>( v + m_ts.process( i1 ) );
    }
    if ( m_type == static_cast<int>( DrivePedalE::FUZZ ) )
    {
        // The booster (gain 10, the transistor's swing limited), the sustain pot, two clipping stages driven through
        // 10 k each, the couplings' 100 Hz high passes between them.
        const auto hp = [&]( int k, double in )
        {
            m_hp[k] = m_kHp * ( m_hp[k] + in - m_hpIn[k] );
            m_hpIn[k] = in;
            return m_hp[k];
        };
        double v = 4.0 * std::tanh( 10.0 * hp( 0, x ) / 4.0 );
        v *= 0.05 + 0.95 * m_gain * m_gain;
        v = -m_muff[0].process( hp( 1, v ) / 10e3 );
        v = -m_muff[1].process( hp( 2, v ) / 10e3 );
        return static_cast<float>( v );
    }
    return x;
}

float DrivePedal::tone( float x )
{
    if ( m_type == static_cast<int>( DrivePedalE::OVERDRIVE ) )
    {
        // The Tube Screamer's tone: its 723 Hz low pass, the treble control giving back the highs; the level.
        m_lp += onePole( 723.0, m_sr ) * ( x - m_lp );
        const double y = m_lp + ( 0.15 + 0.85 * m_tone ) * ( x - m_lp );
        return static_cast<float>( y * 2.0 * m_level );
    }
    if ( m_type == static_cast<int>( DrivePedalE::FUZZ ) )
    {
        // The Big Muff's tone stack: a 400 Hz low pass and a 1.2 kHz high pass blended (the scooped middle); the level.
        m_lp2 += onePole( 400.0, m_sr ) * ( x - m_lp2 );
        const double k = std::exp( -TauD * 1200.0 / m_sr );
        m_hpT = k * ( m_hpT + x - m_hpTIn );
        m_hpTIn = x;
        const double y = ( 1.0 - m_tone ) * m_lp2 + m_tone * m_hpT;
        return static_cast<float>( y * 1.5 * m_level );
    }
    return x;
}

// ------------------------------------------------------------------------------------------------- the modulation

void ModPedal::prepare( double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m_line.assign( static_cast<size_t>( 0.012 * m_sr ) + 8, 0.0f );
    m_kLp = onePole( 9000.0, m_sr );
    reset();
}

void ModPedal::reset()
{
    for ( int i = 0; i < 4; ++i ) m_apX[i] = m_apY[i] = 0.0;
    m_last = 0.0;
    std::fill( m_line.begin(), m_line.end(), 0.0f );
    m_write = 0;
    for ( int i = 0; i < 2; ++i ) m_lpIn[i] = m_lpOut[i] = 0.0;
    m_phase = 0.0;
}

void ModPedal::set( int type, float rateHz, float depth, float feedback )
{
    m_type = std::clamp( type, 0, static_cast<int>( ModPedalE::COUNT ) - 1 );
    m_rate = std::clamp( rateHz, 0.02f, 12.0f );
    m_depth = std::clamp( depth, 0.0f, 1.0f );
    m_fb = std::clamp( feedback, -0.95f, 0.95f );
}

float ModPedal::process( float x )
{
    if ( m_type == static_cast<int>( ModPedalE::OFF ) ) return x;
    m_phase += m_rate / m_sr;
    m_phase -= std::floor( m_phase );
    const double tri = m_phase < 0.5 ? 4.0 * m_phase - 1.0 : 3.0 - 4.0 * m_phase;   // -1 .. 1
    if ( m_type == static_cast<int>( ModPedalE::PHASER ) )
    {
        // The JFETs' gates swept between -2.1 V and -2.1 + 1.6 depth V; their resistance R = Ron / (1 - Vgs / Vp).
        constexpr double Ron = 2200.0, Vp = -2.5, C = 47e-9;
        const double     vgs = -2.1 + 1.6 * m_depth * ( 0.5 + 0.5 * tri );
        const double     R = Ron / ( 1.0 - vgs / Vp );
        const double     K = 2.0 * m_sr * R * C;
        const double     a = ( 1.0 - K ) / ( 1.0 + K );
        double           v = x + 0.5 * m_fb * m_last;
        for ( int s = 0; s < 4; ++s )
        {
            const double y = a * v + m_apX[s] - a * m_apY[s];
            m_apX[s] = v;
            m_apY[s] = y;
            v = y;
        }
        m_last = v;
        return static_cast<float>( 0.5 * ( x + v ) );
    }
    // The flanger: 0.5 to 7 ms by the triangle, the BBD's two-pole filters before and after the line, the feedback.
    const double d = ( 0.0005 + 0.0065 * m_depth * ( 0.5 + 0.5 * tri ) ) * m_sr;
    const int    n = static_cast<int>( m_line.size() );
    const double pos = m_write - d;
    const int    i0 = static_cast<int>( std::floor( pos ) );
    const double f = pos - i0;
    const auto   at = [&]( int i ) { return static_cast<double>( m_line[static_cast<size_t>( ( i % n + n ) % n )] ); };
    double       wet = ( 1.0 - f ) * at( i0 ) + f * at( i0 + 1 );
    m_lpOut[0] += m_kLp * ( wet - m_lpOut[0] );
    m_lpOut[1] += m_kLp * ( m_lpOut[0] - m_lpOut[1] );
    wet = m_lpOut[1];
    const double in = x + m_fb * wet;
    m_lpIn[0] += m_kLp * ( in - m_lpIn[0] );
    m_lpIn[1] += m_kLp * ( m_lpIn[0] - m_lpIn[1] );
    m_line[static_cast<size_t>( m_write )] = static_cast<float>( m_lpIn[1] );
    m_write = ( m_write + 1 ) % n;
    return static_cast<float>( 0.5 * ( x + wet ) );
}

// ------------------------------------------------------------------------------------------------- the chorus

void BbdChorus::prepare( double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m_line.assign( static_cast<size_t>( 0.025 * m_sr ) + 8, 0.0f );
    m_kLp = onePole( 7000.0, m_sr );
    reset();
}

void BbdChorus::reset()
{
    std::fill( m_line.begin(), m_line.end(), 0.0f );
    m_write = 0;
    m_phase = 0.0;
    m_lp[0] = m_lp[1] = 0.0;
}

void BbdChorus::process( float x, float mix, float &l, float &r )
{
    // The BBD's filter at 7 kHz, the line read at 7 ms swaying 2.5 ms, the two sides half a cycle apart.
    m_lp[0] += m_kLp * ( x - m_lp[0] );
    m_lp[1] += m_kLp * ( m_lp[0] - m_lp[1] );
    const int n = static_cast<int>( m_line.size() );
    m_line[static_cast<size_t>( m_write )] = static_cast<float>( m_lp[1] );
    m_phase += 0.7 / m_sr;
    m_phase -= std::floor( m_phase );
    const auto tap = [&]( double offset )
    {
        const double sw = std::sin( TauD * ( m_phase + offset ) );
        const double pos = m_write - ( 0.007 + 0.0025 * sw ) * m_sr;
        const int    i0 = static_cast<int>( std::floor( pos ) );
        const double f = pos - i0;
        const auto   at = [&]( int i )
        { return static_cast<double>( m_line[static_cast<size_t>( ( i % n + n ) % n )] ); };
        return ( 1.0 - f ) * at( i0 ) + f * at( i0 + 1 );
    };
    const double cl = tap( 0.0 ), cr = tap( 0.5 );
    m_write = ( m_write + 1 ) % n;
    const float c = 0.5f * std::clamp( mix, 0.0f, 1.0f );
    l = static_cast<float>( x + c * ( cl - x ) );
    r = static_cast<float>( x + c * ( cr - x ) );
}

// ------------------------------------------------------------------------------------------------- the tremolo

void OptoTremolo::prepare( double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m_kSplit = onePole( 650.0, m_sr );
    reset();
}

void OptoTremolo::reset()
{
    m_phase = 0.0;
    m_lamp[0] = m_lamp[1] = 0.0;
    m_ldr[0] = m_ldr[1] = 0.0;
    m_split = 0.0;
}

void OptoTremolo::set( float depth, float rateHz, int shape )
{
    m_depth = std::clamp( depth, 0.0f, 1.0f );
    m_rate = std::clamp( rateHz, 0.2f, 15.0f );
    m_shape = std::clamp( shape, 0, static_cast<int>( TremoloE::COUNT ) - 1 );
}

float OptoTremolo::process( float x )
{
    if ( m_depth <= 0.0f ) return x;
    m_phase += m_rate / m_sr;
    m_phase -= std::floor( m_phase );
    // The lamp glows with the LFO's power (a thermal lag of 15 ms); the LDR follows it in 6 ms brightening, 70 ms dimming.
    const double kLamp = onePole( 1.0 / ( TauD * 0.015 ), m_sr );
    const double kUp = onePole( 1.0 / ( TauD * 0.006 ), m_sr ), kDown = onePole( 1.0 / ( TauD * 0.07 ), m_sr );
    double       gain[2];
    for ( int k = 0; k < 2; ++k )
    {
        const double s = 0.5 + 0.5 * std::sin( TauD * ( m_phase + 0.5 * k ) );
        m_lamp[k] += kLamp * ( s * s - m_lamp[k] );
        const double target = std::pow( m_lamp[k], 0.9 );
        m_ldr[k] += ( target > m_ldr[k] ? kUp : kDown ) * ( target - m_ldr[k] );
        gain[k] = 1.0 - m_depth * m_ldr[k];
    }
    if ( m_shape == static_cast<int>( TremoloE::HARMONIC ) )
    {
        m_split += m_kSplit * ( x - m_split );
        return static_cast<float>( gain[0] * m_split + gain[1] * ( x - m_split ) );
    }
    return static_cast<float>( gain[0] * x );
}

}   // namespace eph
