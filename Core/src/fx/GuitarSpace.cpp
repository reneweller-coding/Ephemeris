/**
 * @file GuitarSpace.cpp
 * @brief The guitar's time effects (see GuitarSpace.h).
 * @note Copied from Nacreous `Core/src/fx/GuitarSpace.cpp` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#include "eph/fx/GuitarSpace.h"
#include <algorithm>
#include <cmath>

namespace eph
{

namespace
{
constexpr double PiD = 3.14159265358979323846;   ///< pi, in double
constexpr double TauD = 6.283185307179586;       ///< two pi, in double
constexpr int    Frames = 6;                     ///< the frames a freeze averages

/**
 * @brief An angle wrapped into -pi .. pi.
 * @param[in] a  the angle
 * @return the wrapped angle
 */
double princarg( double a )
{
    return a - TauD * std::floor( ( a + PiD ) / TauD );
}
}   // namespace

// ------------------------------------------------------------------------------------------------- the reverse delay

void ReverseDelay::prepare( double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    int size = 1;
    while ( size < static_cast<int>( 4.2 * m_sr ) ) size <<= 1;
    m_line.assign( static_cast<size_t>( size ), 0.0f );
    m_mask = size - 1;
    m_kTone = 1.0 - std::exp( -TauD * 4000.0 / m_sr );
    reset();
}

void ReverseDelay::reset()
{
    std::fill( m_line.begin(), m_line.end(), 0.0f );
    m_write = 0;
    m_tone = 0.0;
    m_window[0] = m_window[1] = m_target;
    m_age[0] = 0.0;
    m_age[1] = 0.5 * m_target;
}

void ReverseDelay::set( double seconds, double feedback )
{
    m_target = std::clamp( seconds, 0.05, 2.0 ) * m_sr;
    m_feedback = std::clamp( feedback, 0.0, 0.95 );
}

double ReverseDelay::read( double delay ) const
{
    const int    i = static_cast<int>( delay );
    const double f = delay - i;
    return ( 1.0 - f ) * m_line[static_cast<size_t>( ( m_write - i ) & m_mask )] +
           f * m_line[static_cast<size_t>( ( m_write - i - 1 ) & m_mask )];
}

float ReverseDelay::process( float x )
{
    double y = 0.0;
    for ( int h = 0; h < 2; ++h )
    {
        if ( m_age[h] >= m_window[h] )
        {
            // The head starts again at the write point, silent: here it takes the length set.
            m_age[h] -= m_window[h];
            m_window[h] = m_target;
        }
        y += std::sin( PiD * m_age[h] / m_window[h] ) * read( 1.0 + 2.0 * m_age[h] );
        m_age[h] += 1.0;
    }
    m_tone += m_kTone * ( y - m_tone );
    m_write = ( m_write + 1 ) & m_mask;
    m_line[static_cast<size_t>( m_write )] = static_cast<float>( x + m_feedback * m_tone );
    return static_cast<float>( y );
}

// ------------------------------------------------------------------------------------------------- the freeze

void SpectralFreeze::prepare( double sampleRate, uint64_t seed )
{
    const double sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m_n = sr > 70000.0 ? 8192 : 4096;   // about 85 ms either way
    m_hop = m_n / 4;
    m_fft = Fft( m_n );
    m_win.resize( static_cast<size_t>( m_n ) );
    for ( int i = 0; i < m_n; ++i ) m_win[static_cast<size_t>( i )] = 0.5 - 0.5 * std::cos( TauD * i / m_n );
    m_in.assign( static_cast<size_t>( m_n + ( Frames - 1 ) * m_hop ), 0.0f );
    m_buf.assign( static_cast<size_t>( m_n ), {} );
    m_mag.assign( static_cast<size_t>( m_n / 2 + 1 ), 0.0 );
    m_rel.assign( m_mag.size(), 0.0 );
    m_peakOf.assign( m_mag.size(), -1 );
    m_outL.assign( static_cast<size_t>( m_n ), 0.0f );
    m_outR.assign( static_cast<size_t>( m_n ), 0.0f );
    m_kGain = static_cast<float>( 1.0 - std::exp( -1.0 / ( 0.12 * sr ) ) );
    m_rng.seed( seed );
    reset();
}

void SpectralFreeze::reset()
{
    std::fill( m_in.begin(), m_in.end(), 0.0f );
    std::fill( m_outL.begin(), m_outL.end(), 0.0f );
    std::fill( m_outR.begin(), m_outR.end(), 0.0f );
    m_inAt = m_outAt = m_countdown = 0;
    m_target = m_gain = 0.0f;
    m_holding = false;
    m_peaks.clear();
}

void SpectralFreeze::setLevel( float level )
{
    level = std::clamp( level, 0.0f, 1.0f );
    if ( level > 0.0f && m_target <= 0.0f ) capture();
    m_target = level;
}

void SpectralFreeze::capture()
{
    const int           size = static_cast<int>( m_in.size() );
    const int           bins = m_n / 2 + 1;
    std::vector<double> ph0( static_cast<size_t>( bins ) ), ph1( static_cast<size_t>( bins ) );
    std::fill( m_mag.begin(), m_mag.end(), 0.0 );
    for ( int f = 0; f < Frames; ++f )
    {
        // Frame f ends (Frames - 1 - f) hops before the newest sample; m_inAt is the oldest.
        const int start = m_inAt + f * m_hop;
        for ( int i = 0; i < m_n; ++i )
            m_buf[static_cast<size_t>( i )] = {
                m_win[static_cast<size_t>( i )] * m_in[static_cast<size_t>( ( start + i ) % size )], 0.0
            };
        m_fft.transform( m_buf, false );
        for ( int k = 0; k < bins; ++k )
        {
            const std::complex<double> X = m_buf[static_cast<size_t>( k )];
            m_mag[static_cast<size_t>( k )] += std::abs( X ) / Frames;
            if ( f == Frames - 2 ) ph0[static_cast<size_t>( k )] = std::arg( X );
            if ( f == Frames - 1 ) ph1[static_cast<size_t>( k )] = std::arg( X );
        }
    }
    // The peaks: above both neighbours on each side, within 80 dB of the strongest.
    const double top = *std::max_element( m_mag.begin(), m_mag.end() );
    m_peaks.clear();
    for ( int k = 2; k < bins - 2; ++k )
    {
        const double m = m_mag[static_cast<size_t>( k )];
        if ( m > 1e-4 * top && m > m_mag[static_cast<size_t>( k - 1 )] && m >= m_mag[static_cast<size_t>( k + 1 )] &&
             m > m_mag[static_cast<size_t>( k - 2 )] && m >= m_mag[static_cast<size_t>( k + 2 )] )
            m_peaks.push_back( k );
    }
    if ( m_peaks.empty() || top < 1e-9 ) return;
    // Each bin belongs to the peak of its region (the trough between two peaks divides them), its phase kept relative.
    std::fill( m_peakOf.begin(), m_peakOf.end(), -1 );
    const int np = static_cast<int>( m_peaks.size() );
    m_omega.resize( static_cast<size_t>( np ) );
    m_phiL.resize( static_cast<size_t>( np ) );
    m_phiR.resize( static_cast<size_t>( np ) );
    int from = 1;
    for ( int j = 0; j < np; ++j )
    {
        const int p = m_peaks[static_cast<size_t>( j )];
        int       to = bins - 2;
        if ( j + 1 < np )
        {
            to = p;
            for ( int k = p; k <= m_peaks[static_cast<size_t>( j + 1 )]; ++k )
                if ( m_mag[static_cast<size_t>( k )] < m_mag[static_cast<size_t>( to )] ) to = k;
        }
        for ( int k = from; k <= to; ++k )
        {
            m_peakOf[static_cast<size_t>( k )] = j;
            m_rel[static_cast<size_t>( k )] = ph1[static_cast<size_t>( k )] - ph1[static_cast<size_t>( p )];
        }
        from = to + 1;
        // The peak's own frequency from its phase's advance over the hop (the phase vocoder's estimate).
        const double bin = TauD * p / m_n;
        m_omega[static_cast<size_t>( j )] =
            bin + princarg( ph1[static_cast<size_t>( p )] - ph0[static_cast<size_t>( p )] - bin * m_hop ) / m_hop;
        m_phiL[static_cast<size_t>( j )] = ph1[static_cast<size_t>( p )];
        m_phiR[static_cast<size_t>( j )] = ph1[static_cast<size_t>( p )] + TauD * m_rng.uniform();
    }
    if ( !m_holding )
    {
        std::fill( m_outL.begin(), m_outL.end(), 0.0f );
        std::fill( m_outR.begin(), m_outR.end(), 0.0f );
        m_countdown = 0;
    }
    m_holding = true;
}

void SpectralFreeze::synthesise()
{
    constexpr double Walk = 0.25;   // the phases' random walk a hop, radians
    const int        np = static_cast<int>( m_peaks.size() );
    for ( int j = 0; j < np; ++j )
    {
        const double adv = m_omega[static_cast<size_t>( j )] * m_hop;
        m_phiL[static_cast<size_t>( j )] =
            princarg( m_phiL[static_cast<size_t>( j )] + adv + Walk * ( m_rng.uniform() - 0.5 ) * 2.0 );
        m_phiR[static_cast<size_t>( j )] =
            princarg( m_phiR[static_cast<size_t>( j )] + adv + Walk * ( m_rng.uniform() - 0.5 ) * 2.0 );
    }
    // Left in the real part, right in the imaginary: both spectra are Hermitian, one inverse transform gives both.
    std::fill( m_buf.begin(), m_buf.end(), std::complex<double>() );
    const int bins = m_n / 2 + 1;
    for ( int k = 1; k < bins - 1; ++k )
    {
        const int j = m_peakOf[static_cast<size_t>( k )];
        if ( j < 0 ) continue;
        const double               m = m_mag[static_cast<size_t>( k )], rel = m_rel[static_cast<size_t>( k )];
        const std::complex<double> yl = std::polar( m, m_phiL[static_cast<size_t>( j )] + rel );
        const std::complex<double> yr = std::polar( m, m_phiR[static_cast<size_t>( j )] + rel );
        const std::complex<double> I( 0.0, 1.0 );
        m_buf[static_cast<size_t>( k )] = yl + I * yr;
        m_buf[static_cast<size_t>( m_n - k )] = std::conj( yl ) + I * std::conj( yr );
    }
    m_fft.transform( m_buf, true );
    // Hann twice over a quarter's hop sums to 1.5.
    constexpr double Norm = 1.0 / 1.5;
    for ( int i = 0; i < m_n; ++i )
    {
        const double w = m_win[static_cast<size_t>( i )] * Norm;
        const size_t o = static_cast<size_t>( ( m_outAt + i ) % m_n );
        m_outL[o] += static_cast<float>( w * m_buf[static_cast<size_t>( i )].real() );
        m_outR[o] += static_cast<float>( w * m_buf[static_cast<size_t>( i )].imag() );
    }
}

void SpectralFreeze::process( float x, float &l, float &r )
{
    m_in[static_cast<size_t>( m_inAt )] = x;
    m_inAt = ( m_inAt + 1 ) % static_cast<int>( m_in.size() );
    if ( !m_holding )
    {
        l = r = 0.0f;
        return;
    }
    m_gain += m_kGain * ( m_target - m_gain );
    if ( m_countdown <= 0 )
    {
        synthesise();
        m_countdown = m_hop;
    }
    --m_countdown;
    const size_t o = static_cast<size_t>( m_outAt );
    l = m_gain * m_outL[o];
    r = m_gain * m_outR[o];
    m_outL[o] = m_outR[o] = 0.0f;
    m_outAt = ( m_outAt + 1 ) % m_n;
    if ( m_target <= 0.0f && m_gain < 1e-5f ) m_holding = false;
}

}   // namespace eph
