/**
 * @file Shifter.cpp
 * @brief The spectral pitch shifter: frame analysis, peak-locked shifting and overlap-add (Shifter.h).
 *
 * Noctuary's SpectralShifter (its Core/src/Shifter.cpp), one channel, on Ephemeris' complex CycleFft: the forward
 * transform takes the windowed frame with a zero imaginary part, the inverse takes the shifted half-spectrum mirrored
 * into its conjugate, so its real part is the signal.
 * @author Rene Weller
 */
#include "eph/fx/Shifter.h"
#include <algorithm>
#include <cmath>

namespace eph
{

namespace
{
constexpr double Tau = 6.283185307179586;   ///< 2 pi: the window and every phase in frame() are in radians
/** Gain of the overlap-add, so a frame passed through unchanged comes out at unity: Hann analysis and Hann synthesis
 *  at a quarter-frame hop add up to one and a half. */
constexpr float OverlapGain = 2.0f / 3.0f;
}   // namespace

void SpectralShifter::prepare( double ratio )
{
    m_ratio = ratio > 0.0 ? ratio : 2.0;
    m_window.resize( N );
    for ( int i = 0; i < N; ++i )
        m_window[static_cast<size_t>( i )] = static_cast<float>( 0.5 - 0.5 * std::cos( Tau * i / N ) );
    const size_t half = static_cast<size_t>( N / 2 + 1 );
    m_in.assign( N, 0.0f );
    m_out.assign( 2 * N, 0.0f );
    m_re.assign( N, 0.0f );
    m_im.assign( N, 0.0f );
    for ( std::vector<float> *v : { &m_power, &m_prevRe, &m_prevIm, &m_accRe, &m_accIm, &m_prevOutRe, &m_prevOutIm } )
        v->assign( half, 0.0f );
    m_peaks.assign( static_cast<size_t>( N / 2 ), 0 );
    m_inPos = m_outPos = m_hop = 0;
}

void SpectralShifter::reset()
{
    for ( std::vector<float> *v : { &m_in, &m_out, &m_re, &m_im, &m_power, &m_prevRe, &m_prevIm, &m_accRe, &m_accIm,
                                    &m_prevOutRe, &m_prevOutIm } )
        std::fill( v->begin(), v->end(), 0.0f );
    m_inPos = m_outPos = m_hop = 0;
}

void SpectralShifter::frame()
{
    constexpr int K = N / 2;
    const int     inMask = N - 1, outMask = 2 * N - 1;
    for ( int i = 0; i < N; ++i )
    {
        m_re[static_cast<size_t>( i )] =
            m_in[static_cast<size_t>( ( m_inPos - N + i ) & inMask )] * m_window[static_cast<size_t>( i )];
        m_im[static_cast<size_t>( i )] = 0.0f;
    }
    m_fft.transform( m_re.data(), m_im.data(), false );
    float top = 0.0f;
    for ( int k = 0; k <= K; ++k )
    {
        const size_t s = static_cast<size_t>( k );
        m_power[s] = m_re[s] * m_re[s] + m_im[s] * m_im[s];
        top = std::max( top, m_power[s] );
    }
    std::fill( m_accRe.begin(), m_accRe.end(), 0.0f );
    std::fill( m_accIm.begin(), m_accIm.end(), 0.0f );
    if ( top > 1.0e-18f )
    {
        // The peaks: local maxima over two bins either side, no more than 70 dB under the loudest.
        const float floor = top * 1.0e-7f;
        int         np = 0;
        for ( int k = 2; k < K - 2; ++k )
        {
            const float p = m_power[static_cast<size_t>( k )];
            if ( p > floor && p >= m_power[static_cast<size_t>( k - 1 )] && p > m_power[static_cast<size_t>( k + 1 )] &&
                 p >= m_power[static_cast<size_t>( k - 2 )] && p > m_power[static_cast<size_t>( k + 2 )] )
                m_peaks[static_cast<size_t>( np++ )] = k;
        }
        const double w0 = Tau / N;
        int          lo = 1;
        for ( int j = 0; j < np; ++j )
        {
            const int kp = m_peaks[static_cast<size_t>( j )];
            // A peak's region runs to the trough between it and the next peak.
            int hi = K - 1;
            if ( j + 1 < np )
            {
                const int kn = m_peaks[static_cast<size_t>( j + 1 )];
                hi = kp;
                float least = m_power[static_cast<size_t>( kp )];
                for ( int k = kp + 1; k < kn; ++k )
                    if ( m_power[static_cast<size_t>( k )] < least )
                    {
                        least = m_power[static_cast<size_t>( k )];
                        hi = k;
                    }
            }
            const int kq = static_cast<int>( std::lround( static_cast<double>( kp ) * m_ratio ) );
            if ( kq >= 1 && kq < K - 1 )
            {
                const int    dk = kq - kp;
                const size_t sp = static_cast<size_t>( kp ), sq = static_cast<size_t>( kq );
                // The peak's own frequency, from how far its phase moved since the last frame beyond what the centre
                // of its bin accounts for.
                const double ph = std::atan2( m_im[sp], m_re[sp] );
                double       dev = ph - std::atan2( m_prevIm[sp], m_prevRe[sp] ) - w0 * kp * Hop;
                dev -= Tau * std::round( dev / Tau );
                const double omega = w0 * kp + dev / Hop;
                // At its new place it continues the phase that bin had at the shifted frequency, and the whole region
                // is turned by the same angle, so it moves as one.
                const double rot = std::atan2( m_prevOutIm[sq], m_prevOutRe[sq] ) + omega * m_ratio * Hop - ph;
                const float  cr = static_cast<float>( std::cos( rot ) ), sr = static_cast<float>( std::sin( rot ) );
                for ( int k = lo; k <= hi; ++k )
                {
                    const int q = k + dk;
                    if ( q < 1 || q >= K ) continue;
                    const float re = m_re[static_cast<size_t>( k )], im = m_im[static_cast<size_t>( k )];
                    m_accRe[static_cast<size_t>( q )] += re * cr - im * sr;
                    m_accIm[static_cast<size_t>( q )] += re * sr + im * cr;
                }
            }
            lo = hi + 1;
        }
    }
    // What the next frame measures its phases against.
    std::copy( m_re.begin(), m_re.begin() + K + 1, m_prevRe.begin() );
    std::copy( m_im.begin(), m_im.begin() + K + 1, m_prevIm.begin() );
    std::copy( m_accRe.begin(), m_accRe.end(), m_prevOutRe.begin() );
    std::copy( m_accIm.begin(), m_accIm.end(), m_prevOutIm.begin() );
    // Back to time: the shifted half-spectrum mirrored into its conjugate (a real signal), windowed and overlapped.
    std::fill( m_re.begin(), m_re.end(), 0.0f );
    std::fill( m_im.begin(), m_im.end(), 0.0f );
    for ( int k = 1; k < K; ++k )
    {
        m_re[static_cast<size_t>( k )] = m_accRe[static_cast<size_t>( k )];
        m_im[static_cast<size_t>( k )] = m_accIm[static_cast<size_t>( k )];
        m_re[static_cast<size_t>( N - k )] = m_accRe[static_cast<size_t>( k )];
        m_im[static_cast<size_t>( N - k )] = -m_accIm[static_cast<size_t>( k )];
    }
    m_fft.transform( m_re.data(), m_im.data(), true );
    for ( int i = 0; i < N; ++i )
        m_out[static_cast<size_t>( ( m_outPos + i ) & outMask )] +=
            m_re[static_cast<size_t>( i )] * m_window[static_cast<size_t>( i )] * OverlapGain;
}

void SpectralShifter::process( const float *in, float *out, int n )
{
    const int inMask = N - 1, outMask = 2 * N - 1;
    for ( int i = 0; i < n; ++i )
    {
        const float x = in[i];   // read before the write: in place is allowed
        m_in[static_cast<size_t>( m_inPos )] = x;
        m_inPos = ( m_inPos + 1 ) & inMask;
        const size_t o = static_cast<size_t>( m_outPos );
        out[i] = m_out[o];
        m_out[o] = 0.0f;
        m_outPos = ( m_outPos + 1 ) & outMask;
        if ( ++m_hop >= Hop )
        {
            m_hop = 0;
            frame();
        }
    }
}

}   // namespace eph
