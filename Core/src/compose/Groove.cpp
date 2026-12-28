/**
 * @file Groove.cpp
 * @brief The groove of a sequence phase (Groove.h).
 * @author Rene Weller
 */
#include "eph/compose/Groove.h"
#include <algorithm>
#include <cmath>

namespace eph
{

int Groove::place( double beat, int row ) const
{
    static const int Later[] = { 0, 0, 2, 4, 6, 2, 4, 6 };   // by row: the counter rows answer
    const auto       step = static_cast<long long>( std::floor( beat * 4.0 + 1e-6 ) );
    const int        at = static_cast<int>( ( ( step % GrooveSteps ) + GrooveSteps ) % GrooveSteps );
    const int        later = Later[std::clamp( row, 0, 7 )];
    return ( at + GrooveSteps - ( m_dotted && later != 0 ? 8 : later ) ) % GrooveSteps;
}

bool Groove::bassPlays( int k ) const
{
    const auto in = [k]( unsigned mask ) { return ( ( mask >> ( k % GrooveSteps ) ) & 1u ) != 0; };
    switch ( m_bass )
    {
    case BassFeelE::EIGHTHS: return k % 2 == 0 || in( m_pickups | m_figure );
    case BassFeelE::GALLOP: return k % 4 != 1;
    case BassFeelE::PUSH: return in( m_figure ) || in( ( m_figure >> 1 ) | ( m_figure << 15 ) );
    default: return true;
    }
}

Groove drawGroove( StyleE style, float depth, Rng &rng )
{
    // The figures: eighths; eighths with the last of each half left out; dotted to the bar's end; 3+3+2; the gallop; the
    // beats alone. Their weights after the recordings (prof: eighths 36 %, with a gap 22 %, dotted 18 %, beats 7 %).
    static const unsigned Figures[6] = { 0x5555u, 0x1515u, 0x1249u, 0x4949u, 0xDDDDu, 0x1111u };
    static const float    Weights[5][6] = {
        { 0.40f, 0.25f, 0.10f, 0.08f, 0.07f, 0.10f },   // Cosmic
        { 0.30f, 0.25f, 0.05f, 0.05f, 0.15f, 0.20f },   // Doom
        { 0.36f, 0.26f, 0.12f, 0.08f, 0.10f, 0.08f },   // Melodic
        { 0.30f, 0.24f, 0.18f, 0.12f, 0.08f, 0.08f },   // Modern
        { 0.42f, 0.22f, 0.12f, 0.08f, 0.04f, 0.12f },   // Drift
    };
    static const float Feels[5][4] = {
        { 0.40f, 0.35f, 0.10f, 0.15f },   // Cosmic: running, eighths, gallop, push
        { 0.30f, 0.45f, 0.15f, 0.10f },   // Doom
        { 0.40f, 0.30f, 0.15f, 0.15f },   // Melodic
        { 0.35f, 0.25f, 0.15f, 0.25f },   // Modern
        { 0.40f, 0.40f, 0.05f, 0.15f },   // Drift
    };
    const int  si = std::clamp( static_cast<int>( style ), 0, 4 );
    const auto draw = [&rng]( const float *w, int n )
    {
        float u = rng.uniform();
        for ( int i = 0; i < n; ++i )
            if ( ( u -= w[i] ) < 0.0f ) return i;
        return 0;
    };
    Groove g;
    g.m_depth = std::clamp( depth, 0.0f, 1.0f );
    const int kind = draw( Weights[si], 6 );
    g.m_figure = Figures[kind];
    g.m_dotted = kind == 2 || kind == 3;
    // The turn: in most bars the second half has a step the first has not, a sixteenth pushed in or an eighth left out.
    static const unsigned Turns[6] = { 0x8000u, 0x2000u, 0x0800u, 0x8000u, 0x0400u, 0x4000u };
    const bool            turned = rng.uniform() < 0.75f, pushed = rng.uniform() < 0.5f;
    const unsigned        turn = Turns[rng.below( 6 )];
    if ( turned && !g.m_dotted ) g.m_figure ^= turn;
    // The accents: the figure itself where it is a dotted one, else some of its eighths, the downbeat always.
    static const unsigned Eighths[5] = { 0x1111u, 0x0101u, 0x1141u, 0x1041u, 0x4111u };
    const int             pick = rng.below( 5 );
    g.m_accent = g.m_dotted ? g.m_figure : ( kind >= 4 ? 0x1111u : ( Eighths[pick] & g.m_figure ) | 1u );
    if ( turned && pushed && !g.m_dotted ) g.m_accent |= turn;
    g.m_accent &= g.m_figure;
    // How heavy the sixteenths are. What lies between the figure's is soft; no two of them weigh the same, and the second
    // half of the bar is like the first, not equal to it.
    float ghost[8];
    for ( float &x : ghost ) x = 0.3f * rng.uniform();
    for ( int k = 0; k < GrooveSteps; ++k )
    {
        const bool  on = ( ( g.m_figure >> k ) & 1u ) != 0, loud = ( ( g.m_accent >> k ) & 1u ) != 0;
        const float own = rng.uniform();
        g.m_level[k] = k == 0 ? 1.0f
                       : loud ? 0.8f + 0.18f * own
                       : on   ? 0.5f + 0.25f * own
                              : ( k % 2 == 0 ? 0.3f : 0.04f ) + ghost[k % 8] * ( 0.5f + 0.5f * own );
    }
    // The air: one or two of the soft sixteenths in each half that nobody plays, in two grooves of three.
    const int holes = rng.uniform() < 0.34f ? 0 : 1 + rng.below( 2 );
    for ( int h = 0, tries = 0; h < holes && tries < 32; ++tries )
    {
        const int k = 1 + 2 * rng.below( 4 );
        if ( ( ( g.m_figure | g.m_air ) >> k & 1u ) != 0 || ( ( g.m_figure >> ( k + 8 ) ) & 1u ) != 0 ) continue;
        g.m_air |= 0x0101u << k;
        ++h;
    }
    g.m_bass = static_cast<BassFeelE>( draw( Feels[si], static_cast<int>( BassFeelE::COUNT ) ) );
    // (Eighths or a gallop in the bass would cover a dotted figure: there it plays the figure or runs.)
    if ( g.m_dotted && ( g.m_bass == BassFeelE::EIGHTHS || g.m_bass == BassFeelE::GALLOP ) ) g.m_bass = BassFeelE::PUSH;
    static const unsigned Pickups[4] = { 0x8000u, 0x8080u, 0x0800u, 0u };
    g.m_pickups = Pickups[rng.below( 4 )];
    return g;
}

}   // namespace eph
