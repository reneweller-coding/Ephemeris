/**
 * @file GuitarAmp.cpp
 * @brief The guitar amplifier: triodes, the Bassman tone stack, the power stage, the transformer, the cabinet
 *        (see GuitarAmp.h).
 * @note Copied from Nacreous `Core/src/fx/GuitarAmp.cpp` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#include "eph/fx/GuitarAmp.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace eph
{

namespace
{

constexpr double PiD = 3.14159265358979323846;   ///< pi, in double

// ------------------------------------------------------------------------------------------------- the 12AX7

// Koren's 12AX7.
constexpr double Mu = 100.0;        ///< the amplification factor
constexpr double Ex = 1.4;          ///< the exponent
constexpr double Kg1 = 1060.0;      ///< Kg1
constexpr double Kp = 600.0;        ///< Kp
constexpr double Kvb = 300.0;       ///< Kvb
constexpr double GridK = 2e-4;      ///< the grid's current above 0 V: GridK u^1.5, A
constexpr double TableG0 = -10.0;   ///< the table's lowest grid voltage
constexpr double TableG1 = 3.0;     ///< ... its highest
constexpr double TableP1 = 450.0;   ///< ... its highest plate voltage (from 0)
constexpr int    TableNg = 261;     ///< its grid steps (0.05 V a step)
constexpr int    TableNp = 451;     ///< its plate steps (1 V a step)

/**
 * @brief Koren's plate current, A.
 * @param[in] vgk  the grid to the cathode
 * @param[in] vpk  the plate to the cathode
 * @return the current
 */
double korenIp( double vgk, double vpk )
{
    vpk = std::max( 0.0, vpk );
    const double x = Kp * ( 1.0 / Mu + vgk / std::sqrt( Kvb + vpk * vpk ) );
    const double e1 = vpk / Kp * ( x > 30.0 ? x : std::log1p( std::exp( x ) ) );
    return e1 > 0.0 ? 2.0 * std::pow( e1, Ex ) / Kg1 : 0.0;
}

/**
 * @brief The plate current over the grid and the plate voltage, built once.
 * @return the table, the plate's steps within each grid step
 */
const std::vector<float> &triodeTable()
{
    static const std::vector<float> t = []
    {
        std::vector<float> v( static_cast<size_t>( TableNg * TableNp ) );
        for ( int i = 0; i < TableNg; ++i )
            for ( int j = 0; j < TableNp; ++j )
                v[static_cast<size_t>( i * TableNp + j )] = static_cast<float>(
                    korenIp( TableG0 + i * ( TableG1 - TableG0 ) / ( TableNg - 1 ), j * TableP1 / ( TableNp - 1 ) ) );
        return v;
    }();
    return t;
}

/**
 * @brief The plate current and its slope over the plate voltage, from the table (bilinear).
 * @param[in]  vgk  the grid to the cathode
 * @param[in]  vpk  the plate to the cathode
 * @param[out] dvp  dIp / dVpk
 * @return the current, A
 */
double plateCurrent( double vgk, double vpk, double &dvp )
{
    const std::vector<float> &t = triodeTable();
    const double gx = std::clamp( ( vgk - TableG0 ) / ( TableG1 - TableG0 ) * ( TableNg - 1 ), 0.0, TableNg - 1.001 );
    const double px = std::clamp( vpk / TableP1 * ( TableNp - 1 ), 0.0, TableNp - 1.001 );
    const int    i = static_cast<int>( gx ), j = static_cast<int>( px );
    const double fg = gx - i, fp = px - j;
    const auto   at = [&]( int a, int b ) { return static_cast<double>( t[static_cast<size_t>( a * TableNp + b )] ); };
    const double lo = ( 1.0 - fg ) * at( i, j ) + fg * at( i + 1, j );
    const double hi = ( 1.0 - fg ) * at( i, j + 1 ) + fg * at( i + 1, j + 1 );
    dvp = ( hi - lo ) / ( TableP1 / ( TableNp - 1 ) );
    return lo + fp * ( hi - lo );
}

// The stages' parts.
constexpr double Bplus = 300.0;   ///< the supply, V
constexpr double Rp = 100e3;      ///< the plate resistor
constexpr double Rk = 1500.0;     ///< the cathode resistor
constexpr double Ck = 22e-6;      ///< the cathode's bypass
constexpr double Rs = 68e3;       ///< the grid stopper (the source's resistance)
constexpr double Rg = 1e6;        ///< the grid leak
constexpr double Cc = 22e-9;      ///< the coupling capacitor

/**
 * @brief The bilinear transform of a third-order H(s) = sum n_i s^i / sum d_i s^i.
 * @param[in]  n  the numerator
 * @param[in]  d  the denominator
 * @param[in]  K  2 fs
 * @param[out] b  the digital numerator
 * @param[out] a  the digital denominator (a0 = 1)
 */
void bilinear3( const double n[4], const double d[4], double K, double b[4], double a[4] )
{
    const double basis[4][4] = { { 1, 3, 3, 1 }, { 1, 1, -1, -1 }, { 1, -1, -1, 1 }, { 1, -3, 3, -1 } };
    double       bb[4] = {}, aa[4] = {};
    for ( int i = 0; i < 4; ++i )
    {
        const double k = std::pow( K, i );
        for ( int j = 0; j < 4; ++j )
        {
            bb[j] += n[i] * k * basis[i][j];
            aa[j] += d[i] * k * basis[i][j];
        }
    }
    for ( int j = 0; j < 4; ++j )
    {
        b[j] = bb[j] / aa[0];
        a[j] = aa[j] / aa[0];
    }
}

/**
 * @brief The '59 Bassman tone stack's analog coefficients (Yeh and Smith 2006).
 * @param[in]  t  the treble pot, 0 .. 1
 * @param[in]  m  the middle pot
 * @param[in]  l  the bass pot (its taper applied)
 * @param[out] n  the numerator, s^0 .. s^3
 * @param[out] d  the denominator
 */
void bassman( double t, double m, double l, double n[4], double d[4] )
{
    const double C1 = 250e-12, C2 = 20e-9, C3 = 20e-9, R1 = 250e3, R2 = 1e6, R3 = 25e3, R4 = 56e3;
    n[0] = 0.0;
    n[1] = t * C1 * R1 + m * C3 * R3 + l * ( C1 * R2 + C2 * R2 ) + ( C1 * R3 + C2 * R3 );
    n[2] = t * ( C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 ) - m * m * ( C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3 ) +
           m * ( C1 * C3 * R1 * R3 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3 ) +
           l * ( C1 * C2 * R1 * R2 + C1 * C2 * R2 * R4 + C1 * C3 * R2 * R4 ) +
           l * m * ( C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3 ) +
           ( C1 * C2 * R1 * R3 + C1 * C2 * R3 * R4 + C1 * C3 * R3 * R4 );
    n[3] = l * m * ( C1 * C2 * C3 * R1 * R2 * R3 + C1 * C2 * C3 * R2 * R3 * R4 ) -
           m * m * ( C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4 ) +
           m * ( C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4 ) + t * C1 * C2 * C3 * R1 * R3 * R4 -
           t * m * C1 * C2 * C3 * R1 * R3 * R4 + t * l * C1 * C2 * C3 * R1 * R2 * R4;
    d[0] = 1.0;
    d[1] = ( C1 * R1 + C1 * R3 + C2 * R3 + C2 * R4 + C3 * R4 ) + m * C3 * R3 + l * ( C1 * R2 + C2 * R2 );
    d[2] = m * ( C1 * C3 * R1 * R3 - C2 * C3 * R3 * R4 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3 ) +
           l * m * ( C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3 ) - m * m * ( C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3 ) +
           l * ( C1 * C2 * R2 * R4 + C1 * C2 * R1 * R2 + C1 * C3 * R2 * R4 + C2 * C3 * R2 * R4 ) +
           ( C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 + C1 * C2 * R3 * R4 + C1 * C2 * R1 * R3 + C1 * C3 * R3 * R4 +
             C2 * C3 * R3 * R4 );
    d[3] = l * m * ( C1 * C2 * C3 * R1 * R2 * R3 + C1 * C2 * C3 * R2 * R3 * R4 ) -
           m * m * ( C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4 ) +
           m * ( C1 * C2 * C3 * R3 * R3 * R4 + C1 * C2 * C3 * R1 * R3 * R3 - C1 * C2 * C3 * R1 * R3 * R4 ) +
           l * C1 * C2 * C3 * R1 * R2 * R4 + C1 * C2 * C3 * R1 * R3 * R4;
}

/** @brief The cabinets: the box's high pass, the bump, two break-up peaks, the dip, the fall (CabE's order). */
struct CabShape
{
    double hp;       ///< the box's high pass, Hz
    double hpQ;      ///< ... its Q
    double bump;     ///< the box's bump, Hz
    double bumpDb;   ///< ... dB
    double b1;       ///< the cone's first break-up peak, Hz
    double b1Db;     ///< ... dB
    double b1Q;      ///< ... its Q
    double b2;       ///< the second, Hz
    double b2Db;     ///< ... dB
    double b2Q;      ///< ... its Q
    double dip;      ///< the dip above them, Hz
    double dipDb;    ///< ... dB
    double lp;       ///< the fall, Hz
};
/** @brief The cabinets' shapes, Hz, Q and dB. */
constexpr CabShape Cabs[static_cast<int>( CabE::COUNT )] = {
    { 75, 0.6, 110, 2, 1600, 3, 2, 2600, 4, 3, 4000, -5, 5500 },
    { 85, 1.0, 120, 3, 1800, 3, 2, 2900, 4, 3, 4400, -5, 5000 },
    { 90, 1.2, 100, 4, 2200, 5, 2.5, 3400, 3, 3, 4800, -6, 4500 },
};

}   // namespace

// ------------------------------------------------------------------------------------------------- one stage

void TriodeStage::prepare( bool coupled, double dt )
{
    m_coupled = coupled;
    m_dt = dt;
    (void)triodeTable();
    reset();
}

void TriodeStage::reset()
{
    // The operating point: the grid at 0 V, the cathode where its current holds it.
    double vk = 1.0, vp = 200.0;
    for ( int it = 0; it < 80; ++it )
    {
        for ( int k = 0; k < 4; ++k )
        {
            double       dvp;
            const double ip = plateCurrent( -vk, vp - vk, dvp );
            vp -= ( vp - Bplus + Rp * ip ) / ( 1.0 + Rp * dvp );
            vp = std::clamp( vp, vk, Bplus );
        }
        double dvp;
        vk = 0.5 * vk + 0.5 * Rk * plateCurrent( -vk, vp - vk, dvp );
    }
    m_vk = m_vk0 = vk;
    m_vp = m_vp0 = vp;
    m_vcc = 0.0;
    m_vg = 0.0;
}

double TriodeStage::process( double source )
{
    const double node = m_coupled ? source - m_vcc : source;
    // The grid: through its stopper, drawing current above the cathode.
    double vg = m_vg;
    for ( int it = 0; it < 2; ++it )
    {
        const double u = vg - m_vk;
        const double ig = u > 0.0 ? GridK * u * std::sqrt( u ) : 0.0;
        const double dig = u > 0.0 ? 1.5 * GridK * std::sqrt( u ) : 0.0;
        vg -= ( vg - node + Rs * ig ) / ( 1.0 + Rs * dig );
    }
    const double u = vg - m_vk;
    const double ig = u > 0.0 ? GridK * u * std::sqrt( u ) : 0.0;
    // The plate: Newton on Bplus - vp = Rp Ip(vg - vk, vp - vk).
    double vp = m_vp, ip = 0.0;
    for ( int it = 0; it < 3; ++it )
    {
        double dvp;
        ip = plateCurrent( vg - m_vk, vp - m_vk, dvp );
        vp -= ( vp - Bplus + Rp * ip ) / ( 1.0 + Rp * dvp );
        vp = std::clamp( vp, m_vk, Bplus );
    }
    double dvp;
    ip = plateCurrent( vg - m_vk, vp - m_vk, dvp );
    // The cathode's bypass capacitor and the coupling capacitor, a step on.
    m_vk += m_dt / Ck * ( ip + ig - m_vk / Rk );
    if ( m_coupled ) m_vcc += m_dt / Cc * ( node / Rg + ig );
    m_vg = vg;
    m_vp = vp;
    return vp;
}

// ------------------------------------------------------------------------------------------------- the amp

void GuitarAmp::design( Biquad &f, int kind, double hz, double q, double db, double sr )
{
    const double w = 2.0 * PiD * std::clamp( hz, 10.0, 0.45 * sr ) / sr, c = std::cos( w ), s = std::sin( w );
    const double alpha = s / ( 2.0 * q ), A = std::pow( 10.0, db / 40.0 );
    double       b0, b1, b2, a0, a1, a2;
    switch ( kind )
    {
    case 0:   // peak
        b0 = 1 + alpha * A, b1 = -2 * c, b2 = 1 - alpha * A, a0 = 1 + alpha / A, a1 = -2 * c, a2 = 1 - alpha / A;
        break;
    case 1:   // high pass
        b0 = ( 1 + c ) / 2, b1 = -( 1 + c ), b2 = ( 1 + c ) / 2, a0 = 1 + alpha, a1 = -2 * c, a2 = 1 - alpha;
        break;
    case 2:   // low pass
        b0 = ( 1 - c ) / 2, b1 = 1 - c, b2 = ( 1 - c ) / 2, a0 = 1 + alpha, a1 = -2 * c, a2 = 1 - alpha;
        break;
    default:   // high shelf
    {
        const double sq = 2.0 * std::sqrt( A ) * alpha;
        b0 = A * ( ( A + 1 ) + ( A - 1 ) * c + sq ), b1 = -2 * A * ( ( A - 1 ) + ( A + 1 ) * c );
        b2 = A * ( ( A + 1 ) + ( A - 1 ) * c - sq ), a0 = ( A + 1 ) - ( A - 1 ) * c + sq;
        a1 = 2 * ( ( A - 1 ) - ( A + 1 ) * c ), a2 = ( A + 1 ) - ( A - 1 ) * c - sq;
        break;
    }
    }
    f.b0 = b0 / a0, f.b1 = b1 / a0, f.b2 = b2 / a0, f.a1 = a1 / a0, f.a2 = a2 / a0;
}

void GuitarAmp::prepare( double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const double dt = 1.0 / ( 4.0 * m_sr );
    m_v1.prepare( false, dt );
    m_v2.prepare( true, dt );
    m_kHp = std::exp( -2.0 * PiD * 20.0 * dt );
    design( m_leak, 2, 14000.0, 0.707, 0.0, 4.0 * m_sr );
    m_designed = true;
    designStack();
    designCab();
    set( m_s );
    reset();
}

void GuitarAmp::reset()
{
    m_v1.reset();
    m_v2.reset();
    m_hpPre = m_hpPreIn = 0.0;
    for ( int i = 0; i < 3; ++i ) m_sx[i] = m_sy[i] = 0.0;
    m_sag = m_fb = m_flux = 0.0;
    m_leak.z1 = m_leak.z2 = 0.0;
    for ( Biquad &b : m_load ) b.z1 = b.z2 = 0.0;
    for ( Biquad &b : m_cab ) b.z1 = b.z2 = 0.0;
    std::fill( std::begin( m_floor ), std::end( m_floor ), 0.0f );
    m_floorAt = 0;
    m_os.reset();
}

void GuitarAmp::set( const AmpSettings &s )
{
    const bool stack = s.m_bass != m_s.m_bass || s.m_mid != m_s.m_mid || s.m_treble != m_s.m_treble;
    const bool cab = s.m_cab != m_s.m_cab || s.m_mic != m_s.m_mic || s.m_micDist != m_s.m_micDist;
    m_s = s;
    // The per-sample factors, once a setting.
    const double dt = 1.0 / ( 4.0 * m_sr );
    m_gainK = 0.003 * std::pow( 1000.0, static_cast<double>( s.m_gain ) ) *
              std::pow( 10.0, static_cast<double>( s.m_extraDriveDb ) / 20.0 );
    m_driveK = 0.004 + 0.1 * s.m_master * s.m_master;
    const double presenceHz = 20000.0 * std::pow( 0.1, std::clamp( static_cast<double>( s.m_presence ), 0.0, 1.0 ) );
    m_presK = 1.0 - std::exp( -2.0 * PiD * presenceHz * dt );
    m_sagK = dt / 0.08;
    if ( !m_designed ) return;
    if ( stack ) designStack();
    if ( cab ) designCab();
}

void GuitarAmp::designStack()
{
    double       n[4], d[4];
    const double bass = std::clamp( static_cast<double>( m_s.m_bass ), 0.0, 1.0 );
    bassman( std::clamp( static_cast<double>( m_s.m_treble ), 0.0, 1.0 ),
             std::clamp( static_cast<double>( m_s.m_mid ), 0.0, 1.0 ), bass * bass, n,
             d );   // the bass pot's audio taper
    bilinear3( n, d, 2.0 * 4.0 * m_sr, m_sb, m_sa );
}

double GuitarAmp::toneStackMagnitude( double hz ) const
{
    const std::complex<double> z1 = std::polar( 1.0, -2.0 * PiD * hz / ( 4.0 * m_sr ) );
    std::complex<double>       num = 0.0, den = 0.0, zk = 1.0;
    for ( int k = 0; k < 4; ++k )
    {
        num += m_sb[k] * zk;
        den += m_sa[k] * zk;
        zk *= z1;
    }
    return std::abs( num / den );
}

void GuitarAmp::designCab()
{
    const CabShape &c = Cabs[std::clamp( m_s.m_cab, 0, static_cast<int>( CabE::COUNT ) - 1 )];
    const double    mic = std::clamp( static_cast<double>( m_s.m_mic ), 0.0, 1.0 );
    const double    dist = std::clamp( static_cast<double>( m_s.m_micDist ), 0.0, 1.0 );
    const double    edge = 1.0 - 0.6 * mic;
    design( m_cab[0], 1, c.hp, c.hpQ, 0.0, m_sr );
    design( m_cab[1], 0, c.bump, 1.4, c.bumpDb * ( 1.0 - 0.5 * dist ), m_sr );
    design( m_cab[2], 0, c.b1, c.b1Q, c.b1Db * edge, m_sr );
    design( m_cab[3], 0, c.b2, c.b2Q, c.b2Db * edge, m_sr );
    design( m_cab[4], 0, c.dip, 3.0, c.dipDb, m_sr );
    design( m_cab[5], 2, c.lp * ( 1.0 - 0.45 * mic ), 0.54, 0.0, m_sr );
    design( m_cab[6], 2, c.lp * ( 1.0 - 0.45 * mic ), 1.31, 0.0, m_sr );
    // The speaker's load on a valve stage of high output impedance: its resonance and its coil's rise.
    design( m_load[0], 0, 95.0, 1.5, 3.5, m_sr );
    design( m_load[1], 3, 3000.0, 0.7, 2.0, m_sr );
    // The floor's reflection: 0.8 ms close, 2.3 ms a metre away.
    m_floorDelay = std::clamp( static_cast<int>( ( 0.0008 + 0.0015 * dist ) * m_sr ), 1, 63 );
    m_floorGain = static_cast<float>( 0.45 * dist );
}

float GuitarAmp::fast( float x )
{
    // The preamp: the first stage, the gain pot, the second.
    const double v1 = m_v1.process( x );
    const double v2 = m_v2.process( m_gainK * ( v1 - m_v1.restPlate() ) );
    // The coupling into the tone stack (20 Hz) and the stack.
    const double ac = v2 - m_v2.restPlate();
    m_hpPre = m_kHp * ( m_hpPre + ac - m_hpPreIn );
    m_hpPreIn = ac;
    const double ts = m_sb[0] * m_hpPre + m_sb[1] * m_sx[0] + m_sb[2] * m_sx[1] + m_sb[3] * m_sx[2] -
                      m_sa[1] * m_sy[0] - m_sa[2] * m_sy[1] - m_sa[3] * m_sy[2];
    m_sx[2] = m_sx[1];
    m_sx[1] = m_sx[0];
    m_sx[0] = m_hpPre;
    m_sy[2] = m_sy[1];
    m_sy[1] = m_sy[0];
    m_sy[0] = ts;
    // The power stage: push-pull in class AB, the feedback through the presence's low pass, the sagging supply.
    const double u = m_driveK * ts - 0.3 * m_fb;
    const auto   half = []( double v )
    {
        const double k = 6.0 * ( v + 0.15 );
        const double sp = ( k > 30.0 ? k : std::log1p( std::exp( k ) ) ) / 6.0;
        return sp * std::sqrt( sp );
    };
    const double pos = half( u ), neg = half( -u );
    const double supply = 1.0 / ( 1.0 + 0.6 * m_s.m_sag * m_sag );
    const double y = supply * std::tanh( ( pos - neg ) / supply );
    const double dt = 1.0 / ( 4.0 * m_sr );
    m_sag += ( pos + neg - m_sag ) * m_sagK;
    m_fb += ( y - m_fb ) * m_presK;
    // The transformer: the primary's high pass, steeper as the core saturates; the leakage's low pass.
    constexpr double Alpha = 2.0 * PiD * 25.0, Saturation = 0.006;
    const double     r = m_flux / Saturation;
    const double     out = y - Alpha * m_flux * ( 1.0 + r * r * r * r );
    m_flux += out * dt;
    return static_cast<float>( m_leak.process( out ) );
}

void GuitarAmp::process( float *x, int n )
{
    for ( int i = 0; i < n; ++i )
    {
        double y = m_os.process( x[i], [this]( float v ) { return fast( v ); } );
        for ( Biquad &b : m_load ) y = b.process( y );
        for ( Biquad &b : m_cab ) y = b.process( y );
        // The microphone hears the floor's reflection too.
        m_floor[m_floorAt] = static_cast<float>( y );
        y += m_floorGain * m_floor[( m_floorAt - m_floorDelay ) & 63];
        m_floorAt = ( m_floorAt + 1 ) & 63;
        x[i] = static_cast<float>( 0.7 * y );
    }
}

}   // namespace eph
