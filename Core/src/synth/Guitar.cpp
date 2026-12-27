/**
 * @file Guitar.cpp
 * @brief The electric guitar: six strings, the pickups, the sustainer, the pedals and the amplifier (see Guitar.h).
 * @note Copied from Nacreous `Core/src/synth/Guitar.cpp` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#include "eph/synth/Guitar.h"
#include "eph/Params.h"
#include "eph/Score.h"
#include <cstdlib>
#include <algorithm>
#include <cmath>

namespace eph
{

namespace
{

constexpr int    Control = 32;   ///< samples between the control steps
constexpr double EmfScale =
    10.0;                      ///< the coils' voltage per change of flux a sample (a hard pluck 0.75 V at the peak)
constexpr float  Out = 1.6f;   ///< the microphone's signal to the bus (the cabinet's output at real levels is low)
constexpr double MmPerUnit = 1.5;                ///< a displacement of 1 is 1.5 mm
constexpr double PiD = 3.14159265358979323846;   ///< pi, in double
constexpr double SlideS = 0.07;                  ///< a slide's glide, s
constexpr double LegatoS = 0.015;                ///< the bow's and the EBow's legato onto a new fret, s
constexpr double BendS = 0.13;                   ///< a bend's rise, s
constexpr double VibratoHz = 5.5;                ///< the finger's vibrato, its middle rate
constexpr double VibratoDelayS = 0.25;           ///< ... coming in after
constexpr double TouchS = 0.04;                  ///< a harmonic's finger on the node
constexpr double PalmMm = 20.0;                  ///< the palm's edge from the bridge
constexpr double EbowSensorMm = 210.0;           ///< the EBow's sensing coil from the bridge (by the fingerboard's end)
constexpr double EbowDriverMm = 190.0;           ///< its driving coil, 20 mm towards the bridge
constexpr double HarmonicGrip = 0.05;            ///< the harmonic mode's light finger on the octave's node, a sample
constexpr double FeedbackS = 0.0044;             ///< the cabinet's sound back at the strings (1.5 m)

/**
 * @brief The smooth step: 0 at 0, 1 at 1, level at both ends.
 * @param[in] t  0 .. 1
 * @return the step
 */
double smooth( double t )
{
    t = std::clamp( t, 0.0, 1.0 );
    return t * t * ( 3.0 - 2.0 * t );
}

}   // namespace

void Guitar::prepare( double sampleRate, uint64_t seed )
{
    m_sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m_seed = seed;
    m_mod.prepare( m_sr, mixSeed( seed, 0x4D4F44ull ) );   // "MOD"
    for ( Voice &v : m_voice ) v.m_string.prepare( m_sr );
    m_kTail = std::exp( -1.0 / ( 0.0015 * m_sr ) );
    m_comp.prepare( m_sr );
    m_drive.prepare( m_sr );
    m_modPedal.prepare( m_sr );
    m_amp.prepare( m_sr );
    m_reverse.prepare( m_sr );
    m_trem.prepare( m_sr );
    m_chorus.prepare( m_sr );
    m_freeze.prepare( m_sr, mixSeed( seed, 0x46525A ) );   // "FRZ"
    m_spring.prepare( m_sr );
    m_spring.set( 2.8f, 4000.0f );
    m_mono.assign( 8192, 0.0f );
    m_bl.assign( 8192, 0.0f );
    m_br.assign( 8192, 0.0f );
    m_tl.assign( 8192, 0.0f );
    m_tr.assign( 8192, 0.0f );
    m_fbDelay = std::max( 1, static_cast<int>( std::lround( FeedbackS * m_sr ) ) );
    int size = 1;
    while ( size < m_fbDelay + 2 ) size <<= 1;
    m_fbLine.assign( static_cast<size_t>( size ), 0.0f );
    set( m_s );
    reset();
}

void Guitar::set( const GuitarSettings &s )
{
    const bool circuit = s.m_pickupType != m_s.m_pickupType || s.m_tone != m_s.m_tone;
    m_s = s;
    m_kSwell = s.m_swellMs <= 1.0f ? 1.0f : static_cast<float>( 1.0 / ( 0.001 * s.m_swellMs * m_sr ) );
    m_mod.set( s.m_mod );
    if ( circuit || m_counter == 0 )
        for ( PickupCircuit &c : m_circuit )
            c.design( static_cast<PickupTypeE>( std::clamp( s.m_pickupType, 0, 1 ) ), s.m_tone, m_sr );
    m_comp.set( s.m_comp );
    m_drive.set( s.m_pedal, s.m_pedalGain, s.m_pedalTone, s.m_pedalLevel );
    m_modPedal.set( s.m_modPedal, s.m_modRate, s.m_modDepth, s.m_modFeedback );
    AmpSettings a = s.m_amp;
    a.m_extraDriveDb = m_ampDrive;
    m_amp.set( a );
    m_trem.set( s.m_trem, s.m_tremRate, s.m_tremShape );
    m_freeze.setLevel( s.m_freeze );
    for ( Svf &f : m_lowCut ) f.setQ( s.m_lowCutHz, 0.707f, static_cast<float>( m_sr ) );
}

void Guitar::reset()
{
    for ( Voice &v : m_voice )
    {
        v.m_string.reset();
        v.m_on = v.m_held = false;
        v.m_id = -1;
        for ( double &f : v.m_flux ) f = 0.0;
        for ( int c = 0; c < 2; ++c ) v.m_out[c] = v.m_tail[c] = 0.0;
        v.m_env = 0.0;
        v.m_touchLeft = 0;
        v.m_bendFrom = v.m_slideCents = 0.0;
        v.m_slideLen = v.m_slideAt = 0;
    }
    m_counter = 0;
    for ( PickupCircuit &c : m_circuit ) c.reset();
    m_os.reset();
    m_drive.reset();
    m_modPedal.reset();
    m_amp.reset();
    m_reverse.reset();
    m_trem.reset();
    m_chorus.reset();
    m_freeze.reset();
    m_spring.reset();
    std::fill( m_fbLine.begin(), m_fbLine.end(), 0.0f );
    m_fbLow[0] = m_fbLow[1] = 0.0;
    m_fbAt = 0;
    for ( Svf &f : m_lowCut ) f = Svf{};
    m_ring = 0;
    m_pos = 0;
    m_ampDrive = 0.0f;
    m_inputPeak = 0.0;
    m_lastPitch = -1;
    m_mod.reset();
    set( m_s );
}

int Guitar::open( int s ) const
{
    return openString( static_cast<TuningE>( std::clamp( m_s.m_tuning, 0, static_cast<int>( TuningE::COUNT ) - 1 ) ),
                       s );
}

double Guitar::scale() const
{
    return m_s.m_tuning == static_cast<int>( TuningE::BARITONE ) ? 686.0 : guitarscale::Scale;
}

void Guitar::tune( int i )
{
    Voice    &v = m_voice[i];
    const int fret = std::max( 0, v.m_fretPitch - open( i ) );
    float     decay = 0.0f, cut = 0.0f;
    if ( m_mod.on() )
    {
        decay = std::clamp( m_mod.get( i, ModDestE::DECAY ), -3.0f, 3.0f );
        cut = std::clamp( m_mod.get( i, ModDestE::CUTOFF ) / 4.0f, -1.0f, 1.0f );
    }
    StringSpec spec;
    spec.m_f0 = m_a4 * std::exp2( ( v.m_fretPitch - 69 ) / 12.0 );
    spec.m_vibrating = scale() * std::exp2( -std::min( fret, 22 ) / 12.0 );
    spec.m_t60 = m_s.m_sustainS * std::pow( 220.0 / spec.m_f0, 0.35 ) * std::exp2( decay );
    spec.m_bright = std::clamp( m_s.m_bright + cut, 0.0f, 1.0f );
    spec.m_inharm = m_s.m_inharm;
    // A bowed or driven string swings at a constant amplitude: its tension's rise is an offset the finger tunes away,
    // no glide (and the bow's static drag would read as one).
    spec.m_tension = m_s.m_excite == static_cast<int>( ExciteE::PICK ) ? m_s.m_tension : 0.0f;
    spec.m_polar = m_s.m_polar;
    v.m_string.tune( spec );
}

void Guitar::noteOn( int pitch, float velocity, int id, int string, int articulation )
{
    // A natural harmonic: an open string whose node sounds the pitch -- the octave, the twelfth, two octaves, the
    // third above them -- the string the score gives if it has one, else the one with the lowest node.
    static constexpr int Steps[4] = { 12, 19, 24, 28 };
    int                  best = -1, harmonic = 0;
    if ( ( articulation & artic::HARMONIC ) != 0 )
    {
        for ( int k = 0; k < 4 && harmonic == 0; ++k )
            for ( int s = 0; s < GuitarVoices; ++s )
                if ( pitch - open( s ) == Steps[k] && ( best < 0 || s == string - 1 ) )
                {
                    best = s;
                    harmonic = k + 2;
                }
        if ( harmonic == 0 ) best = -1;   // no node sounds it: played fretted
    }
    // The score's string where it reaches the pitch.
    if ( best < 0 && string >= 1 && string <= GuitarVoices )
    {
        const int fret = pitch - open( string - 1 );
        if ( fret >= 0 && fret <= 22 ) best = string - 1;
    }
    // The same pitch ringing: picked again on its string. Else the string that plays it lowest on the neck, a held one
    // only where none is free.
    bool again = false;
    if ( best < 0 )
    {
        for ( int i = 0; i < GuitarVoices && best < 0; ++i )
            if ( m_voice[i].m_on && m_voice[i].m_pitch == pitch && m_voice[i].m_fretPitch == pitch ) best = i;
        again = best >= 0;
    }
    else
        again =
            m_voice[best].m_on && m_voice[best].m_pitch == pitch && harmonic == 0 && m_voice[best].m_fretPitch == pitch;
    if ( best < 0 )
    {
        int cost = 1 << 30;
        for ( int i = 0; i < GuitarVoices; ++i )
        {
            const int fret = pitch - open( i );
            if ( fret < 0 || fret > 19 ) continue;
            const int c = fret + ( m_voice[i].m_held ? 100 : m_voice[i].m_on ? 10 : 0 );
            if ( c < cost )
            {
                cost = c;
                best = i;
            }
        }
        if ( best < 0 ) best = pitch < open( 0 ) ? 0 : GuitarVoices - 1;   // out of reach: the string tuned to it
    }
    // The bow and the EBow keep to their string (21.10.2026): a new note within its reach is fretted under the moving
    // string -- a legato, the driver going on -- rather than started from nothing on another (a line's notes, too short
    // for an EBow to grow in, came out 18 dB and more too quiet).
    const auto excite = static_cast<ExciteE>( std::clamp( m_s.m_excite, 0, static_cast<int>( ExciteE::COUNT ) - 1 ) );
    bool       legato = false;
    if ( excite != ExciteE::PICK && !again && harmonic == 0 )
    {
        int newest = -1;
        for ( int i = 0; i < GuitarVoices; ++i )
            if ( m_voice[i].m_on && m_voice[i].m_fretPitch == m_voice[i].m_pitch &&
                 ( newest < 0 || m_voice[i].m_order > m_voice[newest].m_order ) )
                newest = i;
        if ( newest >= 0 && pitch - open( newest ) >= 0 && pitch - open( newest ) <= 22 )
        {
            best = newest;
            legato = true;
        }
    }
    Voice &v = m_voice[best];
    // A slide: the ringing string's length glides to the new fret; it is not picked again. The bow's and the EBow's
    // legato the same, in 15 ms (a finger put down).
    const bool slide = ( ( articulation & artic::SLIDE ) != 0 || legato ) && v.m_on && !again && harmonic == 0 &&
                       v.m_fretPitch == v.m_pitch && ( legato || std::abs( pitch - v.m_pitch ) <= 12 );
    if ( slide )
    {
        const int from = v.m_pitch;
        v.m_pitch = v.m_fretPitch = pitch;
        v.m_held = true;
        v.m_id = id;
        v.m_damp = 1.0;
        v.m_order = ++m_counter;
        v.m_artic = articulation;
        v.m_age = 0;
        v.m_vibAge = 0;
        v.m_bendFrom = 0.0;
        v.m_slideCents = 100.0 * ( from - pitch );
        v.m_slideLen = std::max<int64_t>( 1, static_cast<int64_t>( ( legato ? LegatoS : SlideS ) * m_sr ) );
        v.m_slideAt = 0;
        m_mod.noteOn( best, m_pos, pitch, velocity );
        if ( m_mod.on() ) m_mod.evaluate( best, m_pos );
        tune( best );
        control( best );
        m_lastPitch = pitch;
        return;
    }
    if ( !again )
    {
        // A new note on a string stops what it held -- the old swing fading over 1.5 ms where the string is let go
        // (21.10.2026: cut in a sample, the voltage it carried fell to nothing, a click at each new fret).
        for ( int c = 0; c < 2; ++c ) v.m_tail[c] += v.m_out[c];
        v.m_string.reset();
        for ( double &f : v.m_flux ) f = pickupFlux( 0.0, m_s.m_pickupHeight );
        v.m_env = 0.0;
        v.m_swell = m_s.m_swellMs > 1.0f ? 0.0f : 1.0f;
        v.m_bowEnv = 0.0f;
    }
    v.m_on = v.m_held = true;
    v.m_id = id;
    v.m_pitch = pitch;
    v.m_fretPitch = harmonic > 0 ? open( best ) : pitch;
    v.m_vel = std::clamp( velocity, 0.0f, 1.0f );
    v.m_damp = 1.0;
    v.m_order = ++m_counter;
    v.m_artic = articulation;
    v.m_age = 0;
    v.m_slideLen = v.m_slideAt = 0;
    v.m_slideCents = 0.0;
    v.m_rng.seed( mixSeed( m_seed, static_cast<uint64_t>( m_counter ) ) );
    v.m_vibPhase = 0.0;
    v.m_vibRate = VibratoHz * ( 0.91 + 0.18 * v.m_rng.uniform() );
    v.m_vibCycle = v.m_vibDepth = 1.0;
    v.m_vibAge = 0;
    // Bent up into the note from a whole tone under it, a semitone after a step up.
    v.m_bendFrom =
        ( articulation & artic::BEND ) != 0 && harmonic == 0 ? ( m_lastPitch == pitch - 1 ? -100.0 : -200.0 ) : 0.0;
    m_mod.noteOn( best, m_pos, pitch, velocity );
    if ( m_mod.on() ) m_mod.evaluate( best, m_pos );
    if ( !again ) tune( best );
    control( best );
    // More strings ringing than the quality allows: the oldest other one is damped quickly.
    int ringing = 0, oldest = -1;
    for ( int i = 0; i < GuitarVoices; ++i )
        if ( i != best && m_voice[i].m_on )
        {
            ++ringing;
            if ( oldest < 0 || m_voice[i].m_order < m_voice[oldest].m_order ) oldest = i;
        }
    if ( ringing >= m_limit && oldest >= 0 )
    {
        m_voice[oldest].m_held = false;
        m_voice[oldest].m_damp = std::pow( 10.0, -3.0 * m_voice[oldest].m_string.period() / ( 0.03 * m_sr ) );
    }
    // The fingers: on a harmonic's node for the pick's moment, the palm by the bridge while the note lasts.
    const double vib = v.m_string.vibrating();
    v.m_touchLeft = 0;
    if ( harmonic > 0 )
    {
        v.m_touchPlace = 1.0 / harmonic;
        v.m_touchGrip = 0.5;
        v.m_touchLeft = static_cast<int64_t>( TouchS * m_sr );
    }
    else if ( ( articulation & artic::PALM ) != 0 )
    {
        v.m_touchPlace = PalmMm / vib;
        v.m_touchGrip = 0.08;
        v.m_touchLeft = -1;
    }
    // The strokes: picked again within a quarter of a second, the next stroke goes the other way.
    const bool quick = again && m_pos - v.m_picked < static_cast<int64_t>( 0.25 * m_sr );
    v.m_up = quick ? !v.m_up : ( articulation & artic::UP ) != 0;
    v.m_picked = m_pos;
    m_lastPitch = pitch;
    // The pluck: the pick a fixed distance from the bridge (a share of the vibrating length), its force by the velocity;
    // an upstroke a little softer and flatter. The bow and the EBow start from a string barely moving.
    float place = 0.0f;
    if ( m_mod.on() ) place = m_mod.get( best, ModDestE::POSITION );
    const double beta = std::clamp( ( m_s.m_pickPos + place + ( v.m_up ? 0.01 : 0.0 ) ) * scale() / vib, 0.03, 0.5 );
    const double angle =
        std::clamp( m_s.m_polar, 0.0f, 1.0f ) * ( 0.2 + 0.3 * v.m_rng.uniform() ) + ( v.m_up ? 0.15 : 0.0 );
    // An upstroke pushes the string the other way.
    double amp = v.m_vel * ( v.m_up ? -0.85 : 1.0 );
    if ( excite == ExciteE::BOW ) amp = 0.0;
    if ( excite == ExciteE::EBOW || excite == ExciteE::EBOW_HARMONIC ) amp = 0.02 * v.m_vel;
    if ( amp != 0.0 )
        v.m_string.pluck( amp, beta, m_s.m_pickHard, std::min( 1.0, angle ),
                          mixSeed( m_seed, 0x5049434Bull + m_counter ) );
}

void Guitar::noteOff( int id )
{
    for ( int i = 0; i < GuitarVoices; ++i )
    {
        Voice &v = m_voice[i];
        if ( !v.m_on || !v.m_held || v.m_id != id ) continue;
        v.m_held = false;
        if ( v.m_touchLeft < 0 ) v.m_touchLeft = 0;
        v.m_string.lift();
        // A factor a pass round the string: down 60 dB over the release; a let-ring note rings on.
        v.m_damp =
            ( v.m_artic & artic::RING ) != 0
                ? 1.0
                : std::pow( 10.0, -3.0 * v.m_string.period() / ( std::max( 5.0f, m_s.m_releaseMs ) * 0.001 * m_sr ) );
        m_mod.noteOff( i );
    }
}

void Guitar::control( int i )
{
    Voice &v = m_voice[i];
    float  semis = 0.0f, level = 1.0f, drive = 0.0f;
    if ( m_mod.on() )
    {
        m_mod.evaluate( i, m_pos );
        semis = std::clamp( m_mod.get( i, ModDestE::PITCH ), -12.0f, 12.0f );
        level = std::clamp( 1.0f + m_mod.get( i, ModDestE::LEVEL ), 0.0f, 2.0f );
        drive = 24.0f * std::clamp( m_mod.get( i, ModDestE::DRIVE ), -1.0f, 1.0f );
    }
    v.m_level = level;
    v.m_drive = drive;
    double cents = 100.0 * semis;
    if ( v.m_bendFrom != 0.0 )
    {
        const double t = v.m_age / ( BendS * m_sr );
        cents += v.m_bendFrom * ( 1.0 - smooth( t ) );
        if ( t >= 1.0 ) v.m_bendFrom = 0.0;
    }
    if ( v.m_slideLen > 0 )
    {
        cents += v.m_slideCents * ( 1.0 - smooth( static_cast<double>( v.m_slideAt ) / v.m_slideLen ) );
        if ( v.m_slideAt >= v.m_slideLen ) v.m_slideLen = 0;
    }
    const double dt = static_cast<double>( v.m_age - v.m_vibAge ) / m_sr;
    v.m_vibAge = v.m_age;
    if ( ( v.m_artic & artic::VIBRATO ) != 0 && v.m_held )
    {
        // The finger pushes the string across the fret and lets it back: upward only. Each cycle its own rate and depth,
        // drawn where it starts (at rest, so the pitch never jumps).
        const double t = v.m_age / m_sr - VibratoDelayS;
        if ( t > 0.0 )
        {
            v.m_vibPhase += 2.0 * PiD * v.m_vibRate * v.m_vibCycle * dt;
            if ( v.m_vibPhase >= 2.0 * PiD )
            {
                v.m_vibPhase -= 2.0 * PiD;
                v.m_vibCycle = 1.0 + 0.07 * v.m_rng.bipolar();
                v.m_vibDepth = 1.0 + 0.2 * v.m_rng.bipolar();
            }
            cents += m_s.m_vibrato * v.m_vibDepth * std::min( 1.0, t / 0.4 ) * 0.5 * ( 1.0 - std::cos( v.m_vibPhase ) );
        }
    }
    v.m_string.bendCents( cents );
    v.m_string.control();
}

int Guitar::coils( double mm[4], int channel[4] ) const
{
    double     at[2];
    int        pickups = 1;
    const auto sel = static_cast<PickupSelectE>( std::clamp( m_s.m_pickup, 0, 3 ) );
    switch ( sel )
    {
    case PickupSelectE::MIDDLE: at[0] = guitarscale::Middle; break;
    case PickupSelectE::NECK: at[0] = guitarscale::Neck; break;
    case PickupSelectE::BRIDGE_NECK:
        at[0] = guitarscale::Bridge;
        at[1] = guitarscale::Neck;
        pickups = 2;
        break;
    default: at[0] = guitarscale::Bridge; break;
    }
    const bool hb = m_s.m_pickupType == static_cast<int>( PickupTypeE::HUMBUCKER );
    int        n = 0;
    for ( int p = 0; p < pickups; ++p )
    {
        if ( hb )
        {
            mm[n] = at[p] - 0.5 * guitarscale::Coils;
            channel[n++] = p;
            mm[n] = at[p] + 0.5 * guitarscale::Coils;
            channel[n++] = p;
        }
        else
        {
            mm[n] = at[p];
            channel[n++] = p;
        }
    }
    return n;
}

void Guitar::process( float *L, float *R, int n )
{
    std::fill( L, L + n, 0.0f );
    std::fill( R, R + n, 0.0f );
    if ( !active() ) return;
    double       mm[4];
    int          channel[4];
    const int    nc = coils( mm, channel );
    const bool   both = m_s.m_pickup == static_cast<int>( PickupSelectE::BRIDGE_NECK );
    const bool   hb = m_s.m_pickupType == static_cast<int>( PickupTypeE::HUMBUCKER );
    const double height = std::clamp( static_cast<double>( m_s.m_pickupHeight ), 1.0, 5.0 );
    const auto   excite = static_cast<ExciteE>( std::clamp( m_s.m_excite, 0, static_cast<int>( ExciteE::COUNT ) - 1 ) );
    const bool   feedback = m_s.m_feedback > 0.0f;
    const int    fbMask = static_cast<int>( m_fbLine.size() ) - 1;
    const double fbGain = 0.08 * m_s.m_feedback;
    const double fbCorner = 1.0 - std::exp( -2.0 * 3.141592653589793 * 450.0 / m_sr );
    const float  kBow = static_cast<float>( 1.0 / ( 0.12 * m_sr ) );
    AmpSettings  a = m_s.m_amp;
    a.m_extraDriveDb = m_ampDrive;
    m_amp.set( a );
    bool any = false;
    for ( int s0 = 0; s0 < n; s0 += Control )
    {
        const int len = std::min( Control, n - s0 );
        int64_t   newest = -1;
        for ( int i = 0; i < GuitarVoices; ++i )
        {
            Voice &v = m_voice[i];
            if ( !v.m_on ) continue;
            control( i );
            if ( v.m_order > newest )
            {
                newest = v.m_order;
                m_ampDrive = v.m_drive;
            }
        }
        for ( int s = 0; s < len; ++s )
        {
            double       ch[2] = { 0.0, 0.0 };
            double       back = 0.0;
            if ( feedback )
            {
                m_fbLow[0] +=
                    fbCorner * ( m_fbLine[static_cast<size_t>( ( m_fbAt - m_fbDelay ) & fbMask )] - m_fbLow[0] );
                m_fbLow[1] += fbCorner * ( m_fbLow[0] - m_fbLow[1] );
                back = m_fbLow[1];
            }
            for ( int i = 0; i < GuitarVoices; ++i )
            {
                Voice &v = m_voice[i];
                if ( v.m_tail[0] != 0.0 || v.m_tail[1] != 0.0 )
                    for ( int c = 0; c < 2; ++c )
                    {
                        ch[c] += v.m_tail[c];
                        v.m_tail[c] = std::fabs( v.m_tail[c] ) < 1e-9 ? 0.0 : v.m_tail[c] * m_kTail;
                    }
                if ( !v.m_on ) continue;
                any = true;
                // The sustainer: the loss made good, the swing held at a target; the fingers on a released string.
                // The bow takes its share of the swing each time it passes (the string twists under it).
                double gain = !v.m_held ? v.m_damp : excite == ExciteE::BOW ? 0.975 : 1.0;
                if ( v.m_held && m_s.m_sustainer > 0.0f )
                {
                    const double target = 0.25 * v.m_vel;
                    const double drive = std::clamp( 1.0 - v.m_env / target, -1.0, 1.0 );
                    const double sus = ( 1.0 + 0.02 * drive ) / std::max( 0.2, v.m_string.loss() );
                    gain = 1.0 + m_s.m_sustainer * ( sus - 1.0 );
                }
                v.m_string.tick( gain );
                const double vib = v.m_string.vibrating();
                if ( v.m_touchLeft != 0 )
                {
                    v.m_string.touch( v.m_touchPlace, v.m_touchGrip );
                    if ( v.m_touchLeft > 0 ) --v.m_touchLeft;
                }
                if ( v.m_held )
                {
                    const double f0 = m_a4 * std::exp2( ( v.m_fretPitch - 69 ) / 12.0 );
                    if ( excite == ExciteE::BOW )
                    {
                        // The bow's speed for a Helmholtz swing of 2 at full velocity (as loud as a pick): v = 8 f0 beta Y.
                        v.m_bowEnv += kBow * ( 1.0f - v.m_bowEnv );
                        // (Its place: a bow plays between bridge and a seventh of the string, never at the middle.)
                        const double beta = std::clamp( ( 0.06 + 0.22 * m_s.m_pickPos ) * scale() / vib, 0.07, 0.15 );
                        v.m_string.bow( beta, v.m_bowEnv * 16.0 * f0 * beta * v.m_vel, m_s.m_pickHard );
                    }
                    else if ( excite == ExciteE::EBOW || excite == ExciteE::EBOW_HARMONIC )
                    {
                        // The harmonic mode: the octave, a light finger on its node holding the odd modes still, the
                        // EBow moved to where the octave swings most, a quarter of the string from the bridge.
                        const bool harm = excite == ExciteE::EBOW_HARMONIC;
                        if ( harm ) v.m_string.touch( 0.5, HarmonicGrip );
                        const double half = 0.5 * ( EbowSensorMm - EbowDriverMm ) / vib;
                        v.m_string.ebow( harm ? 0.25 + half : EbowSensorMm / vib,
                                         harm ? 0.25 - half : EbowDriverMm / vib,
                                         0.012 * std::pow( 5.0, m_s.m_pickHard ), 1.0, 0.9 * v.m_vel );
                    }
                }
                else
                    v.m_string.bowRest();
                // The amp's sound back into the string at the pick's place (Sullivan), the low part of it: a body and a
                // string are moved by the long waves. With all of it the loop was strongest at the pickup's and the
                // speaker's peak, and every note's feedback ended as the same whistle near 2 kHz (27.12.2026).
                if ( feedback )
                    v.m_string.inject( std::clamp( m_s.m_pickPos * scale() / vib, 0.03, 0.5 ), fbGain * back );
                const double g = EmfScale * v.m_swell * v.m_level * ( hb ? 0.5 : 1.0 );
                v.m_out[0] = v.m_out[1] = 0.0;
                for ( int c = 0; c < nc; ++c )
                {
                    const double x = MmPerUnit * v.m_string.displacement( std::min( 0.5, mm[c] / vib ) );
                    const double flux = pickupFlux( x, height );
                    v.m_out[channel[c]] += g * ( flux - v.m_flux[c] );
                    v.m_flux[c] = flux;
                }
                ch[0] += v.m_out[0];
                ch[1] += v.m_out[1];
                if ( ( s & 3 ) == 0 )
                {
                    const double neck =
                        std::fabs( v.m_string.displacement( std::min( 0.5, guitarscale::Neck / vib ) ) );
                    v.m_env += 0.008 * ( neck - v.m_env );
                }
                v.m_swell = std::min( 1.0f, v.m_swell + m_kSwell );
            }
            double y = m_circuit[0].process( ch[0] );
            if ( both ) y = 0.5 * ( y + m_circuit[1].process( ch[1] ) );
            m_inputPeak = std::max( m_inputPeak, std::fabs( y ) );
            float f = m_comp.process( static_cast<float>( y ) );
            if ( m_drive.on() )
            {
                f = m_os.process( f, [this]( float v ) { return m_drive.fast( v ); } );
                f = m_drive.tone( f );
            }
            f = m_modPedal.process( f );
            if ( feedback )
            {
                // The loop closes within the block: the amp a sample at a time.
                m_amp.process( &f, 1 );
                m_fbLine[static_cast<size_t>( m_fbAt )] = f;
                m_fbAt = ( m_fbAt + 1 ) & fbMask;
            }
            m_mono[static_cast<size_t>( s0 + s )] = f;
        }
        // A released string fallen silent stops; the strings age.
        for ( Voice &v : m_voice )
        {
            if ( v.m_on && !v.m_held && v.m_env < 1e-6 ) v.m_on = false;
            v.m_age += len;
            if ( v.m_slideLen > 0 ) v.m_slideAt += len;
        }
        m_pos += len;
    }
    if ( !feedback ) m_amp.process( m_mono.data(), n );
    const double secondsPerBeat = m_bps > 1e-12 ? 1.0 / ( m_bps * m_sr ) : 0.5;
    m_reverse.set( m_s.m_reverseBeats * secondsPerBeat, m_s.m_reverseFeedback );
    for ( int i = 0; i < n; ++i )
    {
        float y = m_mono[static_cast<size_t>( i )];
        if ( m_s.m_reverse > 0.0f ) y += m_s.m_reverse * m_reverse.process( y );
        float fl, fr;
        m_freeze.process( y, fl, fr );
        y = m_trem.process( y );
        float l, r;
        m_chorus.process( y, m_s.m_chorus, l, r );
        m_bl[static_cast<size_t>( i )] = l + fl;
        m_br[static_cast<size_t>( i )] = r + fr;
    }
    if ( m_s.m_spring > 0.0f )
    {
        std::fill( m_tl.begin(), m_tl.begin() + n, 0.0f );
        std::fill( m_tr.begin(), m_tr.begin() + n, 0.0f );
        m_spring.process( m_bl.data(), m_br.data(), m_tl.data(), m_tr.data(), n );
        for ( int i = 0; i < n; ++i )
        {
            m_bl[static_cast<size_t>( i )] += m_s.m_spring * m_tl[static_cast<size_t>( i )];
            m_br[static_cast<size_t>( i )] += m_s.m_spring * m_tr[static_cast<size_t>( i )];
        }
    }
    for ( int i = 0; i < n; ++i )
    {
        const float l = m_bl[static_cast<size_t>( i )], r = m_br[static_cast<size_t>( i )];
        const float mid = 0.5f * ( l + r ), side = 0.5f * ( l - r ) * ( 0.5f + m_s.m_width );
        float       lp, bp, hp;
        m_lowCut[0].tick( mid + side, lp, bp, hp );
        L[i] = hp * Out;
        m_lowCut[1].tick( mid - side, lp, bp, hp );
        R[i] = hp * Out;
    }
    if ( any )
    {
        // The tails: the strings' last ring, the reverse delay's two windows, the springs.
        double tail = 0.4;
        if ( m_s.m_reverse > 0.0f ) tail = std::max( tail, 2.5 * m_s.m_reverseBeats * secondsPerBeat + 0.5 );
        if ( m_s.m_spring > 0.0f ) tail = std::max( tail, 3.0 );
        m_ring = static_cast<int>( tail * m_sr );
    }
    else
        m_ring -= n;
}

bool Guitar::active() const
{
    if ( m_ring > 0 || m_freeze.holding() ) return true;
    for ( const Voice &v : m_voice )
        if ( v.m_on ) return true;
    return false;
}

double Guitar::period() const
{
    const Voice *newest = nullptr;
    for ( const Voice &v : m_voice )
        if ( v.m_on && ( newest == nullptr || v.m_order > newest->m_order ) ) newest = &v;
    return newest == nullptr ? 0.0 : newest->m_string.period();
}

int Guitar::newestString() const
{
    int best = -1;
    for ( int i = 0; i < GuitarVoices; ++i )
        if ( m_voice[i].m_on && ( best < 0 || m_voice[i].m_order > m_voice[best].m_order ) ) best = i;
    return best + 1;
}

}   // namespace eph
