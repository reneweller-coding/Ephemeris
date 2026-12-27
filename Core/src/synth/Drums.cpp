/**
 * @file Drums.cpp
 * @brief The analogue kit.
 * @author Rene Weller
 */
#include "eph/synth/Drums.h"
#include <algorithm>
#include <cmath>

namespace eph
{

namespace
{
constexpr double MetalHz[6] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };        ///< the TR-808's hat oscillators
constexpr float  Pan[8] = { 0.0f, 0.05f, 0.3f, 0.3f, -0.4f, 0.4f, -0.2f, 0.5f };   ///< kick .. shaker
}   // namespace

void DrumKit::prepare( double sampleRate, uint64_t seed )
{
    m_sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    m_rng.seed( seed );
    for ( Voice &v : m_v ) v = Voice{};
    for ( double &m : m_metal ) m = 0.0;
    m_hatBp.reset();
    m_hatHp.reset();
    set( m_s );
}

void DrumKit::set( const DrumSettings &s )
{
    m_s = s;
    const float sr = static_cast<float>( m_sr );
    m_hatBp.setQ( std::min( 0.45f * sr, 7000.0f + 4000.0f * s.m_tone ), 1.2f, sr );
    m_hatHp.setQ( std::min( 0.45f * sr, 6000.0f + 2000.0f * s.m_tone ), 0.7f, sr );
    m_v[SNARE].m_bp.setQ( std::min( 0.45f * sr, ( 2500.0f + 3000.0f * s.m_tone ) * s.m_snareColour ), 0.8f, sr );
    m_v[SHAKER].m_bp.setQ( std::min( 0.45f * sr, 6000.0f * s.m_shakerColour ), 1.5f, sr );
}

float DrumKit::kickOnRoot( float knobHz, int rootPc )
{
    if ( rootPc < 0 || knobHz <= 0.0f ) return knobHz;
    // The knob as a (fractional) MIDI note, and the root's octave nearest to it.
    const double knob = 69.0 + 12.0 * std::log2( static_cast<double>( knobHz ) / 440.0 );
    const int    pc = rootPc % 12;
    const double octave = std::round( ( knob - static_cast<double>( pc ) ) / 12.0 );
    double       note = static_cast<double>( pc ) + 12.0 * octave;
    // Not under 30 Hz (04.12.2026): a knob under ~39 Hz in A landed on A0, 27.5 Hz -- a pressure more than a tone.
    if ( midiToHz( note ) < 30.0 ) note += 12.0;
    return static_cast<float>( midiToHz( note ) );
}

void DrumKit::hit( int note, float velocity, float tomHz, int rootPc )
{
    InstE i;
    switch ( note )
    {
    case 36: i = KICK; break;
    case 38:
    case 40: i = SNARE; break;
    case 42:
    case 44: i = CLOSED; break;
    case 46: i = OPEN; break;
    case 45:
    case 41:
    case 43: i = TOM_LOW; break;
    case 48:
    case 47:
    case 50: i = TOM_HIGH; break;
    case 37: i = RIM; break;
    case 70:
    case 69: i = SHAKER; break;
    default: return;
    }
    Voice &v = m_v[i];
    v.m_age = 0.0;
    v.m_velocity = velocity;
    v.m_phase = v.m_phase2 = 0.0;
    if ( i == TOM_LOW || i == TOM_HIGH ) v.m_hz = tomHz;
    if ( i == KICK ) v.m_hz = kickOnRoot( m_s.m_kickHz, rootPc );   // held for the hit: no step in a ringing kick
    if ( i == CLOSED ) m_v[OPEN].m_age = 1e9;   // the closed hat chokes the open one
}

bool DrumKit::active() const
{
    for ( const Voice &v : m_v )
        if ( v.m_age < 2.0 ) return true;
    return false;
}

void DrumKit::process( float *L, float *R, int n )
{
    const double dt = 1.0 / m_sr;
    const float  dk = std::max( 0.2f, m_s.m_decay );
    for ( int i = 0; i < n; ++i )
    {
        float out[INSTS] = {};
        // Kick: falling sine, click, drive.
        if ( Voice &k = m_v[KICK]; k.m_age < 1.5 )
        {
            const double from = std::max<double>( m_s.m_kickSweep, k.m_hz );
            const double f = k.m_hz + ( from - k.m_hz ) * std::exp( -k.m_age / m_s.m_kickFall );
            k.m_phase += f * dt;
            const float env = static_cast<float>( std::exp( -k.m_age / ( 0.28 * dk * m_s.m_kickDecay ) ) );
            const float click = k.m_age < 0.002 ? m_s.m_kickClick * noise() : 0.0f;
            float       tone = sin01( k.m_phase );
            if ( m_s.m_kickShape > 0.0f )
            {
                const double q = k.m_phase + 0.25 - std::floor( k.m_phase + 0.25 );
                tone += m_s.m_kickShape * ( static_cast<float>( q < 0.5 ? 4.0 * q - 1.0 : 3.0 - 4.0 * q ) - tone );
            }
            out[KICK] = std::tanh( m_s.m_kickDrive * ( env * tone + click ) ) * k.m_velocity;
            k.m_age += dt;
        }
        // Snare: two modes and noise.
        if ( Voice &s = m_v[SNARE]; s.m_age < 1.0 )
        {
            s.m_phase += 180.0 * m_s.m_snareTune * dt;
            s.m_phase2 += 330.0 * m_s.m_snareTune * dt;
            const float body = static_cast<float>( std::exp( -s.m_age / ( 0.08 * dk * m_s.m_snareDecay ) ) ) *
                               ( 0.6f * sin01( s.m_phase ) + 0.4f * sin01( s.m_phase2 ) );
            float       lo, bp, hi;
            s.m_bp.tick( noise(), lo, bp, hi );
            out[SNARE] = ( 1.2f * ( 1.0f - m_s.m_snareNoise ) * body +
                           1.8f * m_s.m_snareNoise * bp * s.m_bp.m_k *
                               static_cast<float>( std::exp( -s.m_age / ( 0.16 * dk * m_s.m_snareDecay ) ) ) ) *
                         s.m_velocity;
            s.m_age += dt;
        }
        // Hats: the six squares, band passed and high passed; the envelopes of the two differ.
        const bool hats = m_v[CLOSED].m_age < 0.5 || m_v[OPEN].m_age < 2.0;
        if ( hats )
        {
            float metal = 0.0f;
            for ( int m = 0; m < 6; ++m )
            {
                m_metal[m] += MetalHz[m] * m_s.m_hatTune * dt;
                if ( m_metal[m] >= 1.0 ) m_metal[m] -= 1.0;
                metal += m_metal[m] < 0.5 ? 1.0f : -1.0f;
            }
            float lo, bp, hi;
            m_hatBp.tick( 1.25f * ( 1.0f - m_s.m_hatNoise ) * metal * ( 1.0f / 6.0f ) + 1.5f * m_s.m_hatNoise * noise(),
                          lo, bp, hi );
            float l2, b2, h2;
            m_hatHp.tick( bp * m_hatBp.m_k, l2, b2, h2 );
            if ( Voice &c = m_v[CLOSED]; c.m_age < 0.5 )
            {
                out[CLOSED] =
                    h2 * static_cast<float>( std::exp( -c.m_age / ( 0.035 * dk * m_s.m_hatDecay ) ) ) * c.m_velocity;
                c.m_age += dt;
            }
            if ( Voice &o = m_v[OPEN]; o.m_age < 2.0 )
            {
                out[OPEN] =
                    h2 * static_cast<float>( std::exp( -o.m_age / ( 0.3 * dk * m_s.m_hatDecay ) ) ) * o.m_velocity;
                o.m_age += dt;
            }
        }
        // Toms: falling onto their pitch.
        for ( int t : { TOM_LOW, TOM_HIGH } )
        {
            Voice &v = m_v[t];
            if ( v.m_age >= 1.5 ) continue;
            const double f = v.m_hz * ( 1.0 + m_s.m_tomFall * std::exp( -v.m_age / 0.04 ) );
            v.m_phase += f * dt;
            float x = static_cast<float>( std::exp( -v.m_age / ( 0.35 * dk * m_s.m_tomDecay ) ) ) * sin01( v.m_phase );
            if ( m_s.m_tomSkin > 0.0f )
            {
                // A drum's skin: its second mode, 1.59 times the first, and the stroke.
                v.m_phase2 += 1.59 * f * dt;
                x = ( 1.0f - 0.3f * m_s.m_tomSkin ) * x +
                    m_s.m_tomSkin *
                        ( 0.5f * static_cast<float>( std::exp( -v.m_age / ( 0.12 * dk ) ) ) * sin01( v.m_phase2 ) +
                          0.4f * static_cast<float>( std::exp( -v.m_age / 0.012 ) ) * noise() );
            }
            out[t] = x * v.m_velocity;
            v.m_age += dt;
        }
        // Rim: a click and a short tone.
        if ( Voice &r = m_v[RIM]; r.m_age < 0.3 )
        {
            r.m_phase += 1700.0 * m_s.m_rimTune * dt;
            out[RIM] = ( 0.7f * sin01( r.m_phase ) + ( r.m_age < 0.001 ? noise() : 0.0f ) ) *
                       static_cast<float>( std::exp( -r.m_age / 0.018 ) ) * r.m_velocity;
            r.m_age += dt;
        }
        // Shaker: noise with a soft attack.
        if ( Voice &sh = m_v[SHAKER]; sh.m_age < 0.6 )
        {
            float lo, bp, hi;
            sh.m_bp.tick( noise(), lo, bp, hi );
            const double env = ( 1.0 - std::exp( -sh.m_age / 0.006 ) ) * std::exp( -sh.m_age / ( 0.06 * dk ) );
            out[SHAKER] = 0.8f * bp * sh.m_bp.m_k * static_cast<float>( env ) * sh.m_velocity;
            sh.m_age += dt;
        }
        float l = 0.0f, r = 0.0f;
        for ( int k = 0; k < INSTS; ++k )
        {
            l += out[k] * ( 0.5f - 0.5f * Pan[k] );
            r += out[k] * ( 0.5f + 0.5f * Pan[k] );
        }
        L[i] = l;
        R[i] = r;
    }
}

}   // namespace eph
