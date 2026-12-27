/**
 * @file GuitarString.cpp
 * @brief The electric guitar's string and pickups (see GuitarString.h).
 * @note Copied from Nacreous `Core/src/synth/GuitarString.cpp` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#include "eph/synth/GuitarString.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace eph
{

namespace
{

constexpr double PiD = 3.14159265358979323846;    ///< pi, in double
constexpr int    Mask = GuitarString::Line - 1;   ///< the lines' index mask
constexpr double MmPerUnit = 1.5;                 ///< a displacement of 1 is 1.5 mm (a hard pluck's swing)

/**
 * @brief The phase delay of the first-order all-pass (a + z^-1) / (1 + a z^-1) at @p w, samples.
 * @param[in] a  its coefficient
 * @param[in] w  the angle a sample
 * @return the delay
 */
double allpassDelay( double a, double w )
{
    const std::complex<double> z = std::polar( 1.0, -w );
    return -std::arg( ( a + z ) / ( 1.0 + a * z ) ) / w;
}

/**
 * @brief The phase delay of the one-pole low pass (1 - a) / (1 - a z^-1) at @p w, samples.
 * @param[in] a  its pole
 * @param[in] w  the angle a sample
 * @return the delay
 */
double lowpassDelay( double a, double w )
{
    return std::atan2( a * std::sin( w ), 1.0 - a * std::cos( w ) ) / w;
}

}   // namespace

void GuitarString::prepare( double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m_leak = 1.0 - 1.0 / m_sr;
    for ( auto &pol : m_line )
        for ( auto &l : pol ) l.assign( Line, 0.0f );
    reset();
}

void GuitarString::reset()
{
    for ( auto &pol : m_line )
        for ( auto &l : pol ) std::fill( l.begin(), l.end(), 0.0f );
    m_write = 0;
    for ( int p = 0; p < 2; ++p )
    {
        m_lpY[p] = 0.0;
        for ( int s = 0; s < 2; ++s ) m_apX[p][s] = m_apY[p][s] = 0.0;
    }
    m_tm = 0.0;
    m_bend = 0.0;
    m_noise.clear();
    m_noiseAt = 0;
    m_pkAt = -1;
    m_bowY = m_bowU = 0.0;
    m_bowAt[0] = m_bowAt[1] = m_bowSettled = 0;
    lift();
}

void GuitarString::tune( const StringSpec &s )
{
    m_spec = s;
    const double f0 = std::clamp( s.m_f0, 20.0, 0.2 * m_sr );
    const double P = m_sr / f0;
    const double w0 = 2.0 * PiD * f0 / m_sr;
    // The loss filter's pole: a darker string, a slower pole; the high strings a little brighter.
    const double a = std::clamp( 0.6 * ( 1.0 - std::clamp( s.m_bright, 0.0, 1.0 ) ) *
                                     ( 1.0 - 0.3 * std::clamp( ( f0 - 82.0 ) / 600.0, 0.0, 1.0 ) ),
                                 0.0, 0.9 );
    // The stiffness: B = 4e-5 for the open string, growing with the inverse square of the vibrating length.
    const double len = std::clamp( s.m_vibrating, 50.0, guitarscale::Scale * 1.5 );
    const double B = 4e-5 * std::max( 0.0, s.m_inharm ) * std::pow( guitarscale::Scale / len, 2.0 );
    // The dispersion's two all-passes: the coefficient whose loop puts the first ten partials nearest
    // f_n = n f0 sqrt(1 + B n^2), the fundamental held exactly (golden-section search).
    const auto error = [&]( double ad )
    {
        const double extra0 = 2.0 * allpassDelay( ad, w0 ) + lowpassDelay( a, w0 );
        const double lines = P - extra0;
        double       e = 0.0;
        for ( int n = 2; n <= 10; ++n )
        {
            const double target = n * f0 * std::sqrt( 1.0 + B * n * n );
            if ( target > 0.4 * m_sr ) break;
            double f = n * f0;
            for ( int it = 0; it < 4; ++it )
            {
                const double w = 2.0 * PiD * f / m_sr;
                f = n * m_sr / ( lines + 2.0 * allpassDelay( ad, w ) + lowpassDelay( a, w ) );
            }
            e += ( f / target - 1.0 ) * ( f / target - 1.0 );
        }
        return e;
    };
    double       lo = -0.95, hi = 0.0;
    const double g = 0.5 * ( std::sqrt( 5.0 ) - 1.0 );
    double       x1 = hi - g * ( hi - lo ), x2 = lo + g * ( hi - lo ), e1 = error( x1 ), e2 = error( x2 );
    for ( int it = 0; it < 30; ++it )
    {
        if ( e1 < e2 )
        {
            hi = x2;
            x2 = x1;
            e2 = e1;
            x1 = hi - g * ( hi - lo );
            e1 = error( x1 );
        }
        else
        {
            lo = x1;
            x1 = x2;
            e1 = e2;
            x2 = lo + g * ( hi - lo );
            e2 = error( x2 );
        }
    }
    m_apA = B > 0.0 ? 0.5 * ( lo + hi ) : 0.0;
    m_extra = 2.0 * allpassDelay( m_apA, w0 ) + lowpassDelay( a, w0 );
    m_period = P;
    // The two polarisations: the horizontal 1.2 cents lower and ringing 1.4 times as long (the bridge yields less that
    // way), coupled at the bridge.
    m_detune[0] = 1.0;
    m_detune[1] = std::exp2( 1.2 / 1200.0 );
    const double lpGain = ( 1.0 - a ) / std::abs( 1.0 - a * std::polar( 1.0, -w0 ) );
    for ( int p = 0; p < 2; ++p )
    {
        const double t60 = std::max( 0.05, s.m_t60 * ( p == 0 ? 1.0 : 1.4 ) );
        m_lpA[p] = a;
        m_lpG[p] = std::min( 0.99999, std::pow( 10.0, -3.0 * P / ( t60 * m_sr ) ) / lpGain );
    }
    m_couple = 0.005;
    m_loss = std::pow( 10.0, -3.0 * P / ( std::max( 0.05, s.m_t60 ) * m_sr ) );
    // The tension modulation's scale: the elongation of a hard pluck (amplitude 1) at a sixth of the string.
    const double D = 0.5 * std::max( 4.0, P - m_extra );
    m_tmRef = 1.0 / ( D / 6.0 ) + 1.0 / ( D * 5.0 / 6.0 );
    lengths();
}

void GuitarString::lengths()
{
    for ( int p = 0; p < 2; ++p )
    {
        const double loop = m_period * m_detune[p] * std::exp2( -m_bend / 1200.0 ) * ( 1.0 - m_tm );
        m_d[p] = std::clamp( 0.5 * ( loop - m_extra ), 2.0, static_cast<double>( Line - 4 ) );
    }
}

double GuitarString::read( int p, int l, double age ) const
{
    const std::vector<float> &b = m_line[p][l];
    const int                 i = static_cast<int>( age );
    const double              f = age - i;
    const double              s0 = b[static_cast<size_t>( ( m_write - i + 1 ) & Mask )],
                              s1 = b[static_cast<size_t>( ( m_write - i ) & Mask )];
    const double              s2 = b[static_cast<size_t>( ( m_write - i - 1 ) & Mask )],
                              s3 = b[static_cast<size_t>( ( m_write - i - 2 ) & Mask )];
    // Lagrange, third order, the points at ages i - 1, i, i + 1, i + 2.
    const double cm = -f * ( f - 1.0 ) * ( f - 2.0 ) / 6.0, c0 = ( f + 1.0 ) * ( f - 1.0 ) * ( f - 2.0 ) / 2.0;
    const double c1 = -( f + 1.0 ) * f * ( f - 2.0 ) / 2.0, c2 = ( f + 1.0 ) * f * ( f - 1.0 ) / 6.0;
    return cm * s0 + c0 * s1 + c1 * s2 + c2 * s3;
}

void GuitarString::pluck( double amplitude, double place, double hardness, double angle, uint64_t seed )
{
    const double h = std::clamp( hardness, 0.0, 1.0 );
    // A pick still slipping off: what it had left to let go, at once.
    while ( m_pkAt >= 0 ) contact();
    for ( int p = 0; p < 2; ++p )
    {
        const double        share = p == 0 ? 1.0 - 0.6 * std::clamp( angle, 0.0, 1.0 ) : std::clamp( angle, 0.0, 1.0 );
        std::vector<float> &y = m_pkY[p];
        const double        D = m_d[p];
        const int           n = static_cast<int>( D );
        m_pkD[p] = D;
        y.assign( static_cast<size_t>( n + 1 ), 0.0f );
        if ( share <= 0.0 ) continue;
        const double xp = std::clamp( place, 0.02, 0.5 ) * D;
        for ( int x = 0; x <= n; ++x )
            y[static_cast<size_t>( x )] =
                static_cast<float>( amplitude * share * ( x < xp ? x / xp : ( D - x ) / std::max( 1e-6, D - xp ) ) );
        // A softer pick rounds the corner: a box of up to 8 % of the half length.
        const int w = std::max( 1, static_cast<int>( ( 1.0 - h ) * 0.08 * D ) );
        if ( w > 1 )
        {
            std::vector<float> s( y.size(), 0.0f );
            for ( int x = 0; x <= n; ++x )
            {
                double sum = 0.0;
                int    k = 0;
                for ( int j = x - w / 2; j <= x + w / 2; ++j )
                    if ( j >= 0 && j <= n )
                    {
                        sum += y[static_cast<size_t>( j )];
                        ++k;
                    }
                s[static_cast<size_t>( x )] = static_cast<float>( sum / std::max( 1, k ) );
            }
            y.swap( s );
        }
    }
    // The slip: 0.12 ms (a hard pick) to 0.72 ms (a finger).
    m_pkSlip = std::max( 1, static_cast<int>( std::lround( ( 0.12 + 0.6 * ( 1.0 - h ) ) * 1e-3 * m_sr ) ) );
    m_pkAt = 0;
    // The pick leaving the string: 2 ms of noise, louder the harder the pick, low-passed at 3 kHz -- fed in as
    // displacement, the pickups hear its change, which lifts it 6 dB an octave: a scrape around 1 to 3 kHz (21.10.2026:
    // the first difference fed in reached 16 kHz on every stroke, 10 dB louder).
    Rng r;
    r.seed( seed );
    const int len = static_cast<int>( 0.002 * m_sr );
    m_noise.assign( static_cast<size_t>( len ), 0.0f );
    const float k = 1.0f - std::exp( -2.0f * 3.14159265f * 3000.0f / static_cast<float>( m_sr ) );
    float       lp = 0.0f;
    for ( int i = 0; i < len; ++i )
    {
        lp += k * ( r.bipolar() - lp );
        const float env = 1.0f - static_cast<float>( i ) / static_cast<float>( len );
        m_noise[static_cast<size_t>( i )] = static_cast<float>( std::fabs( amplitude ) * 0.01 * h ) * env * lp;
    }
    m_noiseAt = 0;
    m_noisePlace = place;
}

void GuitarString::contact()
{
    // The share of the triangle let go this sample (a raised cosine over the slip), half into each line: the line to the
    // bridge holds a point at age D - x, the line to the nut at age x.
    const int    k = m_pkAt++;
    const double share = std::cos( PiD * k / m_pkSlip ) - std::cos( PiD * ( k + 1 ) / m_pkSlip );
    for ( int p = 0; p < 2; ++p )
    {
        const std::vector<float> &y = m_pkY[p];
        const double              D = m_pkD[p];
        const int                 n = static_cast<int>( y.size() ) - 1;
        for ( int x = 1; x <= n; ++x )
        {
            const float v = static_cast<float>( 0.25 * share * y[static_cast<size_t>( x )] );
            if ( v == 0.0f ) continue;
            const int ageA = std::max( 1, static_cast<int>( std::lround( D - x ) ) );
            m_line[p][0][static_cast<size_t>( ( m_write - ageA ) & Mask )] += v;
            m_line[p][1][static_cast<size_t>( ( m_write - x ) & Mask )] += v;
        }
    }
    if ( m_pkAt >= m_pkSlip ) m_pkAt = -1;
}

void GuitarString::inject( double place, double value )
{
    const double D = m_d[0];
    const double x = std::clamp( place, 0.0, 1.0 ) * D;
    const int    ageB = std::max( 1, static_cast<int>( std::lround( x ) ) );
    const int    ageA = std::max( 1, static_cast<int>( std::lround( D - x ) ) );
    m_line[0][0][static_cast<size_t>( ( m_write - ageA ) & Mask )] += static_cast<float>( 0.5 * value );
    m_line[0][1][static_cast<size_t>( ( m_write - ageB ) & Mask )] += static_cast<float>( 0.5 * value );
}

double GuitarString::point( double place, size_t &a, size_t &b ) const
{
    const double D = m_d[0];
    const double x = std::clamp( place, 0.0, 1.0 ) * D;
    a = static_cast<size_t>( ( m_write - std::max( 1, static_cast<int>( std::lround( D - x ) ) ) ) & Mask );
    b = static_cast<size_t>( ( m_write - std::max( 1, static_cast<int>( std::lround( x ) ) ) ) & Mask );
    return static_cast<double>( m_line[0][0][a] ) + m_line[0][1][b];
}

void GuitarString::touch( double place, double grip )
{
    for ( int p = 0; p < 2; ++p )
    {
        const double D = m_d[p];
        const double x = std::clamp( place, 0.0, 1.0 ) * D;
        const size_t a =
            static_cast<size_t>( ( m_write - std::max( 1, static_cast<int>( std::lround( D - x ) ) ) ) & Mask );
        const size_t b =
            static_cast<size_t>( ( m_write - std::max( 1, static_cast<int>( std::lround( x ) ) ) ) & Mask );
        // Half the pull into each direction: what moves there is taken, what rests there (a node) is not.
        const float d = static_cast<float>( -0.5 * std::clamp( grip, 0.0, 1.0 ) *
                                            ( static_cast<double>( m_line[p][0][a] ) + m_line[p][1][b] ) );
        m_line[p][0][a] += d;
        m_line[p][1][b] += d;
    }
}

void GuitarString::bow( double place, double velocity, double pressure )
{
    m_bowPlace = place;
    int          at[2];
    const double y = underBow( at );   // the string there; the bow's earlier pushes have travelled on
    const double vh = ( y - m_bowY ) * m_sr;
    m_bowY = y;
    // Stick and slip (27.12.2026; Friedlander's construction, McIntyre and Woodhouse). A force on the string sends F / 2Z into
    // either direction, and the point moves with it. Sticking, the string takes the bow's velocity while the friction holds;
    // slipping, the friction falls with the velocity between them, and where line and curve meet is the solution of a
    // square. A string that slips goes on slipping while it can. The pressure stands between Schelleng's limits: the bow's
    // force is a share of vb / (beta dmu), the range the string sings in measured at 131 to 330 Hz, narrower towards the
    // bridge; over it the string sticks for good, under it it whistles. (Until then half of a reflection table's push went
    // each way, the string never stuck, and three bowed notes in four whistled in high partials.)
    constexpr double MuStick = 0.8, MuSlip = 0.3, Fall = MuStick - MuSlip;
    const double     speed = std::max( 1e-9, std::fabs( velocity ) );
    const double     beta = std::max( 0.02, place );
    const double     most = std::clamp( 1.2 * beta + 0.06, 0.1, 0.28 );
    const double     share = 0.08 * std::pow( most / 0.08, 0.6 * std::clamp( pressure, 0.0, 1.0 ) );
    const double     force = share * speed / ( beta * Fall );
    const double     dv = velocity - vh, d = std::fabs( dv ), v0 = 0.4 * speed;
    const double     p = v0 + force * MuSlip - d, disc = p * p - 4.0 * v0 * ( force * MuStick - d );
    const double     slip = disc >= 0.0 ? 0.5 * ( std::sqrt( disc ) - p ) : -1.0;
    const bool       holds = d <= force * MuStick;
    m_bowSlips = m_bowSlips ? ( slip > 0.0 || !holds ) : !holds;
    const double u = m_bowSlips ? std::copysign( std::max( 0.0, d - std::max( 0.0, slip ) ), dv ) : dv;
    push( m_bowU * m_leak + u / m_sr, at );
    if ( ++m_bowSettled >= static_cast<int>( m_d[0] ) ) settle();
}

void GuitarString::settle()
{
    m_bowSettled = 0;
    if ( m_bowAt[0] == 0 ) return;
    const int D = static_cast<int>( m_d[0] );
    float    *line[2] = { m_line[0][0].data(), m_line[0][1].data() };
    // Which side a slot is on: pushed, it has passed the bow. The bridge's side first.
    const auto bridge = [&]( int l, int age ) { return ( age >= m_bowAt[l] ) == ( l == 0 ); };
    double     sum[2] = {};
    int        count[2] = {};
    for ( int l = 0; l < 2; ++l )
        for ( int age = 1; age <= D; ++age )
        {
            const int side = bridge( l, age ) ? 0 : 1;
            sum[side] += ( l == 0 ? 1.0 : -1.0 ) * line[l][( m_write - age ) & Mask];
            ++count[side];
        }
    const double off[2] = { sum[0] / std::max( 1, count[0] ), sum[1] / std::max( 1, count[1] ) };
    for ( int l = 0; l < 2; ++l )
        for ( int age = 1; age <= D + 4; ++age )
            line[l][( m_write - age ) & Mask] -=
                static_cast<float>( ( l == 0 ? 1.0 : -1.0 ) * off[bridge( l, age ) ? 0 : 1] );
    for ( int s = 0; s < 2; ++s )
    {
        m_apX[0][s] -= off[0];
        m_apY[0][s] -= off[0];
    }
    m_lpY[0] -= m_lpG[0] * off[0];
    m_bowU -= off[0] - off[1];
    m_bowY += off[0] - off[1];
}

void GuitarString::bowRest()
{
    if ( m_bowAt[0] == 0 ) return;
    int at[2];
    m_bowY = underBow( at );
    push( m_bowU * m_leak, at );
}

double GuitarString::underBow( int ( &at )[2] ) const
{
    size_t a, b;
    double y = point( m_bowPlace, a, b );
    at[0] = static_cast<int>( ( m_write - static_cast<int>( a ) ) & Mask );
    at[1] = static_cast<int>( ( m_write - static_cast<int>( b ) ) & Mask );
    // Where the bow has moved along the string with the wave, the slot has had its push already.
    for ( int l = 0; l < 2; ++l )
        if ( m_bowAt[l] > 0 && at[l] > m_bowAt[l] ) y -= m_bowU;
    return y;
}

void GuitarString::push( double u, const int ( &at )[2] )
{
    // The mean of the friction makes the push grow far past the string's swing: a slot left out or pushed twice, as the
    // length changes under a vibrato or a new fret, would be a crack.
    for ( int l = 0; l < 2; ++l )
    {
        auto      &line = m_line[0][l];
        const int  first = m_bowAt[l] > 0 ? m_bowAt[l] + 1 : at[l] + 1;   // the last slot pushed, a sample older now
        const auto add = [&]( int age, double x )
        { line[static_cast<size_t>( ( m_write - age ) & Mask )] += static_cast<float>( x ); };
        if ( at[l] >= first )
        {
            add( at[l], u - m_bowU );
            for ( int k = first; k < at[l]; ++k ) add( k, -m_bowU );
        }
        else
            for ( int k = at[l]; k < first; ++k ) add( k, u );
        m_bowAt[l] = at[l];
    }
    m_bowU = u;
}

void GuitarString::ebow( double sensor, double driver, double gain, double polarity, double target )
{
    size_t       a, b;
    const double y = point( sensor, a, b );
    // The amplifier: a band pass, 80 Hz to 1.2 kHz (two poles: a small driver's bandwidth), and a limiter holding the
    // swing at the target. Its force follows the sensed velocity; integrated into the displacement the lines carry,
    // that is the sensed displacement itself.
    const double kH = std::exp( -2.0 * 3.141592653589793 * 80.0 / m_sr );
    const double kL = 1.0 - std::exp( -2.0 * 3.141592653589793 * 1200.0 / m_sr );
    m_eHp = kH * ( m_eHp + y - m_eHpIn );
    m_eHpIn = y;
    m_eLp1 += kL * ( m_eHp - m_eLp1 );
    m_eLp += kL * ( m_eLp1 - m_eLp );
    m_eEnv = std::max( std::fabs( m_eLp ), m_eEnv * ( 1.0 - 20.0 / m_sr ) );
    const double agc = std::clamp( 2.0 * ( 1.0 - m_eEnv / std::max( 1e-6, target ) ), 0.0, 1.0 );
    m_eU = 2.0 * polarity * gain * agc * m_eLp;
    size_t da, db;
    point( driver, da, db );
    m_line[0][0][da] += static_cast<float>( 0.5 * m_eU );
    m_line[0][1][db] += static_cast<float>( 0.5 * m_eU );
}

void GuitarString::lift()
{
    settle();
    m_bowSlips = false;
    m_eU = m_eHp = m_eHpIn = m_eLp1 = m_eLp = m_eEnv = 0.0;
}

void GuitarString::tick( double damp )
{
    if ( m_pkAt >= 0 ) contact();
    if ( m_noiseAt < static_cast<int>( m_noise.size() ) )
        inject( m_noisePlace, m_noise[static_cast<size_t>( m_noiseAt++ )] );
    double refl[2], nut[2], arriving[2];
    for ( int p = 0; p < 2; ++p )
    {
        arriving[p] = read( p, 0, m_d[p] );
        nut[p] = -read( p, 1, m_d[p] );
        // The bridge: the dispersion's all-passes, the loss, the inversion.
        double x = arriving[p];
        for ( int s = 0; s < 2; ++s )
        {
            const double y = m_apA * x + m_apX[p][s] - m_apA * m_apY[p][s];
            m_apX[p][s] = x;
            m_apY[p][s] = y;
            x = y;
        }
        m_lpY[p] = m_lpG[p] * ( 1.0 - m_lpA[p] ) * x + m_lpA[p] * m_lpY[p];
        refl[p] = -m_lpY[p] * damp;
    }
    // The bridge couples the polarisations a little: a rotation, so it passes energy between them and adds none.
    const double cs = std::cos( m_couple ), sn = std::sin( m_couple );
    const double v = cs * refl[0] - sn * refl[1], h = sn * refl[0] + cs * refl[1];
    const size_t w = static_cast<size_t>( m_write & Mask );
    m_line[0][0][w] = static_cast<float>( nut[0] );
    m_line[0][1][w] = static_cast<float>( v );
    m_line[1][0][w] = static_cast<float>( nut[1] );
    m_line[1][1][w] = static_cast<float>( h );
    m_write = ( m_write + 1 ) & Mask;
}

double GuitarString::displacement( double place ) const
{
    double y[2];
    // The bow's push stands once in the string: in the wave towards the bridge past it, in the one towards the nut before
    // it. Within a sample of the bow both have it, or neither (27.12.2026: a pickup there heard the push itself, which
    // drove it to its stop: a silent note).
    double pushed = 0.0;
    for ( int p = 0; p < 2; ++p )
    {
        const double D = m_d[p];
        const double x = std::clamp( place, 0.0, 1.0 ) * D;
        if ( p == 0 && m_bowAt[0] > 0 )
            for ( int l = 0; l < 2; ++l )
                pushed += std::clamp( std::clamp( l == 0 ? D - x : x, 1.0, D ) - m_bowAt[l] + 1.0, 0.0, 1.0 );
        const auto lin = [&]( int l, double age )
        {
            age = std::clamp( age, 1.0, D );
            const int                 i = static_cast<int>( age );
            const double              f = age - i;
            const std::vector<float> &b = m_line[p][l];
            return ( 1.0 - f ) * b[static_cast<size_t>( ( m_write - i ) & Mask )] +
                   f * b[static_cast<size_t>( ( m_write - i - 1 ) & Mask )];
        };
        y[p] = lin( 0, D - x ) + lin( 1, x );
    }
    if ( m_bowAt[0] > 0 ) y[0] -= ( pushed - 1.0 ) * m_bowU;
    return y[0] + m_horizontal * y[1];
}

double GuitarString::elongation() const
{
    const double D = m_d[0];
    const int    n = static_cast<int>( D );
    const int    step = std::max( 1, n / 48 );
    double       e = 0.0, prev = 0.0;
    for ( int x = 0; x <= n; x += step )
    {
        const double y = displacement( x / D );
        if ( x > 0 ) e += ( y - prev ) * ( y - prev ) / step;
        prev = y;
    }
    return e;
}

void GuitarString::control()
{
    const double shift = 0.0116 * std::clamp( m_spec.m_tension, 0.0, 2.0 ) * elongation() / std::max( 1e-9, m_tmRef );
    m_tm = std::min( 0.03, shift );
    lengths();
}

// ------------------------------------------------------------------------------------------------- the pickup

double pickupFlux( double x, double height )
{
    constexpr double W = 2.5;   // the pole piece's field width, mm
    const double     r0 = 1.0 + ( height / W ) * ( height / W );
    const double     d = std::max( 0.2, height - x );
    const double     r = 1.0 + ( d / W ) * ( d / W );
    return ( r0 * std::sqrt( r0 ) ) / ( r * std::sqrt( r ) );   // (r0 / r)^(3/2)
}

void PickupCircuit::design( PickupTypeE type, double tone, double sampleRate )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const bool   hb = type == PickupTypeE::HUMBUCKER;
    const double L = hb ? 4.5 : 2.5, Rp = hb ? 8500.0 : 6000.0, Cp = hb ? 150e-12 : 100e-12;
    const double Ccable = 600e-12, Rvol = hb ? 500e3 : 250e3, Rin = 1e6, Ct = hb ? 47e-9 : 22e-9;
    const double Rt = 1e3 + std::clamp( tone, 0.0, 1.0 ) * ( hb ? 500e3 : 250e3 );
    const double G = 1.0 / Rvol + 1.0 / Rin, C = Cp + Ccable, tau = Rt * Ct;
    // H(s) = (1 + s tau) / (d0 + d1 s + d2 s^2 + d3 s^3): the coil (Rp + s L) into C, the pots and the tone branch.
    const double n[4] = { 1.0, tau, 0.0, 0.0 };
    const double d[4] = { 1.0 + Rp * G, tau + Rp * ( C + G * tau + Ct ) + L * G,
                          Rp * C * tau + L * ( C + G * tau + Ct ), L * C * tau };
    // The bilinear transform, s = K (1 - z^-1) / (1 + z^-1).
    const double K = 2.0 * m_sr;
    const double basis[4][4] = { { 1, 3, 3, 1 }, { 1, 1, -1, -1 }, { 1, -1, -1, 1 }, { 1, -3, 3, -1 } };
    double       b[4] = {}, a[4] = {};
    for ( int i = 0; i < 4; ++i )
    {
        const double k = std::pow( K, i );
        for ( int j = 0; j < 4; ++j )
        {
            b[j] += n[i] * k * basis[i][j];
            a[j] += d[i] * k * basis[i][j];
        }
    }
    for ( int j = 0; j < 4; ++j )
    {
        m_b[j] = b[j] / a[0];
        m_a[j] = a[j] / a[0];
    }
}

void PickupCircuit::reset()
{
    for ( int i = 0; i < 3; ++i ) m_x[i] = m_y[i] = 0.0;
}

double PickupCircuit::process( double x )
{
    const double y = m_b[0] * x + m_b[1] * m_x[0] + m_b[2] * m_x[1] + m_b[3] * m_x[2] - m_a[1] * m_y[0] -
                     m_a[2] * m_y[1] - m_a[3] * m_y[2];
    m_x[2] = m_x[1];
    m_x[1] = m_x[0];
    m_x[0] = x;
    m_y[2] = m_y[1];
    m_y[1] = m_y[0];
    m_y[0] = y;
    return y;
}

double PickupCircuit::magnitude( double hz ) const
{
    const std::complex<double> z1 = std::polar( 1.0, -2.0 * PiD * hz / m_sr );
    std::complex<double>       num = 0.0, den = 0.0, zk = 1.0;
    for ( int k = 0; k < 4; ++k )
    {
        num += m_b[k] * zk;
        den += m_a[k] * zk;
        zk *= z1;
    }
    return std::abs( num / den );
}

}   // namespace eph
