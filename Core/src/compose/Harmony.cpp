/**
 * @file Harmony.cpp
 * @brief The chord track, the transposer's chain and the chord vocabulary (the style guide's 3.x).
 * @author Rene Weller
 */
#include "eph/compose/Harmony.h"
#include "eph/Rack.h"
#include <algorithm>
#include <cmath>

namespace eph
{

namespace
{

/**
 * @brief The index of @p style, clamped into the styles.
 * @param[in] style  the style
 * @return its index
 */
int styleIndex( StyleE style )
{
    return std::clamp( static_cast<int>( style ), 0, static_cast<int>( StyleE::COUNT ) - 1 );
}

/** @brief The transposer's moves of a style (3.7) and their weights. */
struct StyleMoves
{
    std::vector<int>   m_roots;     ///< the moves, semitones
    std::vector<float> m_weights;   ///< their weights
};

/**
 * @brief The transposer's moves of @p style.
 * @param[in] style  the style
 * @return its transposer's moves
 */
const StyleMoves &movesOf( StyleE style )
{
    static const StyleMoves Styles[] = {
        { { 7, 5 }, { 0.55f, 0.45f } },             // Cosmic
        { { 5, -3 }, { 0.6f, 0.4f } },              // Doom
        { { 7, 5, -3 }, { 0.4f, 0.35f, 0.25f } },   // Melodic
        { { 7, 5 }, { 0.5f, 0.5f } },               // Modern
        { { 5 }, { 1.0f } },                        // Drift
    };
    return Styles[styleIndex( style )];
}

/** @brief A style's chord classes (Static, Pendulum, Loop, Walk), harmonic rhythm and the Markov table's "stays". */
struct StyleChords
{
    float m_cls[4];     ///< the weights of the chord classes: Static, Pendulum, Loop, Walk
    int   m_barsLow;    ///< the harmonic rhythm: a chord's least bars
    int   m_barsHigh;   ///< ... and its most
    float m_stay;       ///< the Markov table's chance that a chord stays
};

/**
 * @brief The chord classes, harmonic rhythm and stays of @p style.
 * @param[in] style  the style
 * @return its chord classes, harmonic rhythm and stays
 */
const StyleChords &chordsOf( StyleE style )
{
    static const StyleChords Styles[] = {
        // Calibrated 25.09.2026: half the style guide's values, half the reference measurement (Tools/analyze_harmony.py,
        // Tools/ref_harmony.json; six recordings a style, so the measurement is rough and weighs no more than the guide).
        // 25.12.2026: Doom, Modern and Drift moved about half as often as their recordings (2.3, 3.4 and 1.4 changes a
        // minute against 3.5, 5.3 and 4.6); they come towards them, Modern with chords of two bars as well.
        // 01.01.2027, by the living school (docs/research): the bass stands on i for 91 % of the time in 17 pieces of
        // Stuertzer, for 81 in 23 of Syndromeda, for 64 in 8 of Quaeschning and Schnauss -- here it was 78 in Cosmic, but
        // 69 in Doom and 55 in Drift, the two still ones. They stand more now; Melodic and Modern have more loops.
        { { 0.55f, 0.22f, 0.15f, 0.08f }, 8, 16, 0.75f },   // Cosmic: one chord, or two or three in long spans
        { { 0.45f, 0.35f, 0.17f, 0.03f }, 8, 16, 0.55f },   // Doom: one chord and its relatives, slow
        { { 0.12f, 0.28f, 0.45f, 0.15f }, 4, 8, 0.45f },    // Melodic: loops, a chord every four to eight bars
        { { 0.20f, 0.28f, 0.38f, 0.14f }, 2, 8, 0.50f },    // Modern: loops, chords of two bars as well
        { { 0.50f, 0.34f, 0.16f, 0.00f }, 8, 16, 0.55f },   // Drift: mostly one chord
    };
    return Styles[styleIndex( style )];
}

/** @brief A progression and its weight. */
struct Weighted
{
    std::vector<int> m_degrees;   ///< its chords, as scale degrees
    float            m_weight;    ///< how often it is drawn
};

/**
 * @brief The pendulum partners of the tonic per mode (3.5 B), as degrees of the mode.
 * @param[in] scale  the mode
 * @return the tonic's pendulum partners
 */
const std::vector<Weighted> &pendulumsOf( int scale )
{
    static const std::vector<Weighted> Modes[Scales] = {
        { { { 6 }, 0.25f },
          { { 5 }, 0.25f },
          { { 3 }, 0.15f },
          { { 4 }, 0.10f },
          { { 2 }, 0.25f } },   // Aeolian (III measured as often as VI, VII)
        { { { 3 }, 0.35f },
          { { 6 }, 0.30f },
          { { 4 }, 0.15f },
          { { 2 }, 0.10f },
          { { 1 }, 0.10f } },                                                         // Dorian: IV major
        { { { 1 }, 0.50f }, { { 3 }, 0.25f }, { { 6 }, 0.15f }, { { 5 }, 0.10f } },   // Phrygian: bII
        { { { 5 }, 0.50f }, { { 3 }, 0.50f } },                                       // Harmonic minor
        { { { 4 }, 0.40f }, { { 2 }, 0.35f }, { { 3 }, 0.25f } },                     // Pentatonic: bVII, iv, v
        { { { 6 }, 0.50f }, { { 3 }, 0.35f }, { { 4 }, 0.15f } },                     // Mixolydian: bVII, IV
        { { { 1 }, 0.60f }, { { 4 }, 0.25f }, { { 6 }, 0.15f } },                     // Lydian: II
        { { { 1 }, 0.50f }, { { 4 }, 0.25f }, { { 6 }, 0.25f } },                     // Locrian
    };
    return Modes[std::clamp( scale, 0, Scales - 1 )];
}

/**
 * @brief Three- and four-chord loops per mode (3.5 C), the tonic first.
 * @param[in] scale  the mode
 * @return its chord loops
 */
const std::vector<Weighted> &loopsOf( int scale )
{
    static const std::vector<Weighted> Modes[Scales] = {
        // (01.01.2027: seven loops until then, mostly of VI and VII. The chord sets named for Quaeschning and Schnauss are
        // i, III, iv, v, VI, VII without a major dominant or a leading tone; a degree twice in a row is held longer.)
        { { { 0, 5, 6 }, 0.10f },
          { { 0, 6, 5 }, 0.08f },
          { { 0, 3, 5 }, 0.07f },
          { { 0, 2, 6 }, 0.05f },
          { { 0, 5, 2, 6 }, 0.11f },
          { { 0, 6, 5, 6 }, 0.05f },
          { { 0, 2, 3, 2 }, 0.03f },
          { { 0, 5, 3, 6 }, 0.11f },
          { { 0, 5, 3, 3 }, 0.07f },
          { { 0, 6, 5, 4 }, 0.06f },
          { { 0, 4, 3, 6 }, 0.06f },
          { { 0, 2, 3, 5 }, 0.07f },
          { { 0, 6, 3, 5 }, 0.06f },
          { { 0, 3, 2, 0 }, 0.04f },
          { { 0, 5, 3, 5 }, 0.04f } },   // Aeolian
        { { { 0, 3, 6 }, 0.25f },
          { { 0, 6, 3 }, 0.20f },
          { { 0, 2, 6 }, 0.12f },
          { { 0, 4, 3, 0 }, 0.15f },
          { { 0, 2, 3, 3 }, 0.14f },
          { { 0, 6, 2, 3 }, 0.14f } },                                                   // Dorian
        { { { 0, 1, 0, 6 }, 0.50f }, { { 0, 1, 6 }, 0.30f }, { { 0, 6, 5 }, 0.20f } },   // Phrygian
        { { { 0, 5, 3 }, 0.50f }, { { 0, 3, 5 }, 0.50f } },                              // Harmonic minor
        { { { 0, 4, 2 }, 0.50f }, { { 0, 2, 4 }, 0.30f }, { { 0, 3, 4 }, 0.20f } },      // Pentatonic
        { { { 0, 6, 3 }, 0.60f }, { { 0, 3, 6 }, 0.40f } },                              // Mixolydian
        { { { 0, 1, 4 }, 0.50f }, { { 0, 1, 0, 6 }, 0.50f } },                           // Lydian
        { { { 0, 1, 6 }, 0.50f }, { { 0, 6, 1 }, 0.50f } },                              // Locrian
    };
    return Modes[std::clamp( scale, 0, Scales - 1 )];
}

/**
 * @brief The Markov table of 3.6 over the degrees i, bII, III, iv, v, VI, VII (0 .. 6), rows from, columns to,
 *        without the "stays" column (the style's). bII only in Phrygian, where it is a degree; in Dorian the
 *        column iv is IV and 5 points heavier; in Phrygian bII from i rises to 15, VI and VII give 7 each.
 * @param[in] scale  the mode
 * @param[in] from   the degree moved from, 0..6
 * @param[in] to     the degree moved to, 0..6
 * @return the weight of the move
 */
float markov( int scale, int from, int to )
{
    //                         i     bII   III   iv    v     VI    VII
    static const float T[7][7] = {
        /* i   */ { 0.0f, 0.01f, 0.04f, 0.08f, 0.04f, 0.14f, 0.14f },
        /* bII */ { 0.70f, 0.0f, 0.0f, 0.05f, 0.05f, 0.0f, 0.0f },
        /* III */ { 0.30f, 0.0f, 0.0f, 0.05f, 0.0f, 0.10f, 0.25f },
        /* iv  */ { 0.35f, 0.0f, 0.05f, 0.0f, 0.05f, 0.15f, 0.10f },
        /* v   */ { 0.45f, 0.0f, 0.0f, 0.10f, 0.0f, 0.10f, 0.05f },
        /* VI  */ { 0.25f, 0.0f, 0.10f, 0.05f, 0.0f, 0.0f, 0.30f },
        /* VII */ { 0.40f, 0.0f, 0.05f, 0.05f, 0.0f, 0.20f, 0.0f },
    };
    float w = T[std::clamp( from, 0, 6 )][std::clamp( to, 0, 6 )];
    if ( to == 1 && scale != 2 ) return 0.0f;
    if ( scale == 1 && to == 3 ) w += 0.05f;
    if ( scale == 2 && from == 0 )
    {
        if ( to == 1 ) w = 0.15f;
        if ( to == 5 || to == 6 ) w -= 0.07f;
    }
    return std::max( 0.0f, w );
}

template <typename T>
/**
 * @brief One of @p v, drawn from @p rng with the weights @p w.
 * @param[in]     v    the choices
 * @param[in]     w    their weights
 * @param[in,out] rng  the random stream
 * @return the choice drawn
 */
const T &pick( const std::vector<T> &v, const std::vector<float> &w, Rng &rng )
{
    float total = 0.0f;
    for ( float x : w ) total += x;
    float u = rng.uniform() * total;
    for ( size_t i = 0; i < v.size(); ++i )
    {
        u -= w[i];
        if ( u <= 0.0f && w[i] > 0.0f ) return v[i];
    }
    return v.back();
}

/**
 * @brief One of @p list, those with a degree the mode cannot carry left out (the list's first if none is left).
 * @param[in]     list   the weighted lists of degrees
 * @param[in]     scale  the mode
 * @param[in,out] rng    the random stream
 * @return the degrees drawn
 */
const std::vector<int> &pickDegrees( const std::vector<Weighted> &list, int scale, Rng &rng )
{
    std::vector<std::vector<int>> v;
    std::vector<float>            w;
    for ( const Weighted &x : list )
    {
        bool ok = true;
        for ( int d : x.m_degrees ) ok = ok && usableDegree( scale, d );
        v.push_back( x.m_degrees );
        w.push_back( ok ? x.m_weight : 0.0f );
    }
    float total = 0.0f;
    for ( float x : w ) total += x;
    if ( total <= 0.0f ) return list.front().m_degrees;
    const std::vector<int> &chosen = pick( v, w, rng );
    for ( const Weighted &x : list )
        if ( x.m_degrees == chosen ) return x.m_degrees;
    return list.front().m_degrees;
}

/**
 * @brief The tones of a chord as its name has them, rubbing or not (chordTones drops the ones that rub).
 * @param[in] scale   the mode
 * @param[in] degree  the chord's degree
 * @param[in] kind    the chord's kind
 * @return its tones in semitones above the centre
 */
std::vector<int> rawChordTones( int scale, int degree, ChordKindE kind )
{
    auto             st = [&]( int k ) { return scaleSemitones( scale, degree + k ); };
    const int        root = st( 0 );
    const CoreTones  core = coreTones( scale, degree, kind );
    std::vector<int> tones( core.m_tone, core.m_tone + core.m_count );
    if ( scale == 4 )
    {
        // (29.12.2026: every second note of the five until then, A D G over A, which no figure and no tune of it
        // plays.)
        if ( core.m_count == 3 && kind == ChordKindE::FIFTH && core.m_tone[2] - root == 7 )
            return { root, root + 7, root + 12 };
        if ( core.m_count == 2 ) tones.push_back( root + 12 );
        return tones;
    }
    const std::vector<int> triad = { root, st( 2 ), st( 4 ) };
    const bool             fifthOk = st( 4 ) - root == 7;
    switch ( kind )
    {
    case ChordKindE::FIFTH:
        if ( fifthOk ) return { root, st( 4 ), root + 12 };
        break;
    case ChordKindE::SUS2:
    case ChordKindE::SUS4: return tones;
    case ChordKindE::ADD9:
        // 03.12.2026: only a major ninth. On a degree with a minor second above its root (v in Aeolian, i in Phrygian)
        // the ninth was a minor ninth against the root, held the whole chord; there the triad stays plain.
        if ( st( 8 ) - root == 14 ) tones.push_back( st( 8 ) );
        return tones;
    case ChordKindE::QUARTAL:
        // Fourths stacked from the root (D G C F): only where all three are perfect.
        if ( tones != triad ) tones.push_back( st( 9 ) );
        return tones;
    case ChordKindE::STACK:
        // The triad and the triad a fifth up (Dm + Am = Dm9) -- with a major ninth only (03.12.2026, as ADD9).
        if ( fifthOk && st( 8 ) - root == 14 ) return { root, st( 2 ), st( 4 ), st( 6 ), st( 8 ) };
        break;
    case ChordKindE::SEVENTH: tones.push_back( st( 6 ) ); return tones;
    default: break;
    }
    return triad;
}

}   // namespace

const std::vector<int> &progressionRoots( StyleE style )
{
    return movesOf( style ).m_roots;
}

std::vector<int> drawProgression( StyleE style, int scale, int steps, int barsPerStep, Rng &rng )
{
    StyleMoves m;
    for ( size_t k = 0; k < movesOf( style ).m_roots.size(); ++k )
    {
        const int move = movesOf( style ).m_roots[k];
        bool      centreIn = false;
        for ( int d = 0; d < scaleSize( scale ); ++d )
            centreIn = centreIn || pitchClass( scaleSemitones( scale, d ) + move ) == 0;
        if ( !centreIn ) continue;
        m.m_roots.push_back( move );
        m.m_weights.push_back( movesOf( style ).m_weights[k] );
    }
    const int        n = std::max( steps, 1 );
    std::vector<int> out( static_cast<size_t>( n ), 0 );
    int              pos = 0, current = 0, lastMove = 0;
    if ( m.m_roots.empty() ) return out;
    while ( pos < n )
    {
        // A stage of four or eight bars, now and then sixteen on the tonic; at least one step.
        const int bars = current == 0 && rng.uniform() < 0.25f ? 16 : ( rng.uniform() < 0.5f ? 4 : 8 );
        int       hold = std::max( 1, bars / std::max( 1, barsPerStep ) );
        if ( lastMove == 0 )
            hold = std::min( hold, std::max( 1, n / 2 ) );   // the row's first move within its first half
        for ( int i = 0; i < hold && pos < n; ++i ) out[static_cast<size_t>( pos++ )] = current;
        if ( current != 0 )
        {
            current = 0;
            continue;
        }
        // The next move, another than the last where the style has one: tonic, fifth, tonic, fourth, tonic.
        std::vector<float> w = m.m_weights;
        if ( m.m_roots.size() > 1 )
            for ( size_t k = 0; k < m.m_roots.size(); ++k )
                if ( m.m_roots[k] == lastMove ) w[k] *= 0.25f;
        current = lastMove = pick( m.m_roots, w, rng );
    }
    out.back() = 0;
    return out;
}

CoreTones coreTones( int scale, int degree, ChordKindE kind )
{
    const int n = scaleSize( scale );
    const int octave = degree >= 0 ? degree / n : -( ( n - 1 - degree ) / n );
    CoreTones c;
    if ( scale == 4 )
    {
        // The pentatonic's five chords as its own notes have them: i, III, the open fifth on iv, III over v, the open
        // fifth on VII (the triads of iv and VII need a tone it lacks).
        static const CoreTones Pentatonic[5] = {
            { { 0, 3, 7 }, 3 }, { { 3, 7, 10 }, 3 }, { { 5, 12, 0 }, 2 }, { { 7, 10, 15 }, 3 }, { { 10, 17, 0 }, 2 } };
        c = Pentatonic[degree - n * octave];
        for ( int k = 0; k < c.m_count; ++k ) c.m_tone[k] += 12 * octave;
        return c;
    }
    auto       st = [&]( int k ) { return scaleSemitones( scale, degree + k ); };
    const int  root = st( 0 );
    const bool fifthOk = st( 4 ) - root == 7;
    c.m_count = 3;
    c.m_tone[0] = root;
    c.m_tone[1] = st( 2 );
    c.m_tone[2] = st( 4 );
    if ( kind == ChordKindE::SUS2 && fifthOk && st( 1 ) - root == 2 ) c.m_tone[1] = st( 1 );
    if ( kind == ChordKindE::SUS4 && fifthOk && st( 3 ) - root == 5 ) c.m_tone[1] = st( 3 );
    if ( kind == ChordKindE::QUARTAL && st( 3 ) - root == 5 && st( 6 ) - st( 3 ) == 5 && st( 9 ) - st( 6 ) == 5 )
    {
        c.m_tone[1] = st( 3 );
        c.m_tone[2] = st( 6 );
    }
    return c;
}

int underTonic( int scale, int degree, ChordKindE tonic )
{
    const int       n = scaleSize( scale );
    const CoreTones home = coreTones( scale, 0, tonic );
    for ( const int by : { 0, 2, -2 } )
    {
        const int d = ( ( degree + by ) % n + n ) % n;
        if ( d == 0 && by != 0 ) continue;
        const int root = scaleSemitones( scale, d );
        bool      good = usableDegree( scale, d );
        for ( int k = 0; k < home.m_count; ++k )
            for ( const int low : { root, root + 7 } )
            {
                const int iv = pitchClass( home.m_tone[k] - low );
                // (Nor a semitone under the bass for the chord's middle tone, 30.12.2026: over III the second of a
                // suspended bed drew the row down to itself, and the drone stayed a semitone above it.)
                good = good && iv != 1 && iv != 6 && ( iv != 11 || k != 1 );
            }
        if ( good || d == 0 ) return d;
    }
    return 0;
}

bool overTonic( int scale, int degree, ChordKindE kind )
{
    const CoreTones core = coreTones( scale, degree, kind );
    for ( int k = 0; k < core.m_count; ++k )
    {
        const int iv = pitchClass( core.m_tone[k] );
        if ( iv == 1 || iv == 6 || iv == 11 ) return false;
    }
    return true;
}

ChordKindE ChordBook::of( int scale, int degree ) const
{
    const int n = scaleSize( scale );
    return m_kind[std::clamp( scale, 0, Scales - 1 )][( ( degree % n ) + n ) % n];
}

ChordBook drawChordBook( uint64_t seed, StyleE style )
{
    static_assert( Scales == sizeof( ChordBook::m_kind ) / sizeof( ChordBook::m_kind[0] ) );
    ChordBook book;
    for ( int scale = 0; scale < Scales; ++scale )
        for ( int d = 0; d < scaleSize( scale ); ++d )
        {
            Rng rng;   // (one of its own for every chord: a further mode in a piece moves no other)
            rng.seed( mixSeed( seed, static_cast<uint64_t>( 16 * scale + d + 1 ) ) );
            book.m_kind[scale][d] = drawChordKind( scale, d, false, rng, style );
        }
    return book;
}

bool usableDegree( int scale, int degree )
{
    if ( scale == 4 ) return true;   // the pentatonic's chords have a perfect fifth or no fifth at all (coreTones)
    const int n = scaleSize( scale );
    const int d = ( ( degree % n ) + n ) % n;
    if ( d == 0 ) return true;
    return scaleSemitones( scale, d + 4 ) - scaleSemitones( scale, d ) == 7;
}

int bassDegree( int scale, int degree )
{
    const int n = scaleSize( scale );
    const int d = ( ( degree % n ) + n ) % n;
    return scaleSemitones( scale, d ) > 6 ? d - n : d;
}

std::vector<std::pair<double, int>> drawChordTrack( StyleE style, int scale, double from, double to, Rng &rng,
                                                    ChordClassE *drawn )
{
    const StyleChords                  &sc = chordsOf( style );
    std::vector<std::pair<double, int>> out;
    out.push_back( { from, 0 } );
    const ChordClassE cls = pick(
        std::vector<ChordClassE>{ ChordClassE::STATIC, ChordClassE::PENDULUM, ChordClassE::LOOP, ChordClassE::WALK },
        std::vector<float>{ sc.m_cls[0], sc.m_cls[1], sc.m_cls[2], sc.m_cls[3] }, rng );
    if ( drawn != nullptr ) *drawn = cls;
    // The harmonic rhythm: 4, 8, 16 or 32 bars, inside the style's range.
    std::vector<int> choices;
    for ( int b : { 2, 4, 8, 16, 32 } )
        if ( b >= sc.m_barsLow && b <= sc.m_barsHigh ) choices.push_back( b );
    const double span =
        static_cast<double>( choices[static_cast<size_t>( rng.below( static_cast<int>( choices.size() ) ) )] ) *
        BeatsPerBar;
    if ( cls == ChordClassE::STATIC || to - from < 2.0 * span ) return out;

    std::vector<int> cycle;
    if ( cls == ChordClassE::PENDULUM )
        cycle = { 0, pickDegrees( pendulumsOf( scale ), scale, rng ).front() };
    else if ( cls == ChordClassE::LOOP )
        cycle = pickDegrees( loopsOf( scale ), scale, rng );
    if ( !cycle.empty() )
    {
        size_t k = 1;
        for ( double b = from + span; b < to - BeatsPerBar; b += span, k = ( k + 1 ) % cycle.size() )
            if ( cycle[k] != out.back().second ) out.push_back( { b, cycle[k] } );
        return out;
    }
    // The walk (3.6): one draw per block; the minor modes on the guide's table, the others among their pendulums.
    const bool minor = scale <= 3;
    int        current = 0;
    for ( double b = from + span; b < to - BeatsPerBar; b += span )
    {
        const float stay = current == 0 ? sc.m_stay : std::max( 0.2f, sc.m_stay - 0.25f );
        if ( rng.uniform() < stay ) continue;
        std::vector<int>   to7;
        std::vector<float> w;
        if ( minor )
        {
            for ( int d = 0; d < 7; ++d )
            {
                if ( d == current || !usableDegree( scale, d ) ) continue;
                to7.push_back( d );
                w.push_back( markov( scale, current, d ) );
            }
        }
        else if ( current != 0 )
        {
            to7 = { 0 };
            w = { 1.0f };
        }
        else
        {
            for ( const Weighted &x : pendulumsOf( scale ) )
                if ( usableDegree( scale, x.m_degrees.front() ) )
                {
                    to7.push_back( x.m_degrees.front() );
                    w.push_back( x.m_weight );
                }
        }
        float total = 0.0f;
        for ( float x : w ) total += x;
        if ( to7.empty() || total <= 0.0f ) continue;
        current = pick( to7, w, rng );
        out.push_back( { b, current } );
    }
    return out;
}

ChordKindE drawChordKind( int scale, int degree, bool choir, Rng &rng, StyleE style )
{
    using KT = ChordKindE;
    static const std::vector<KT> kinds = { KT::FIFTH, KT::TRIAD,   KT::SUS2,  KT::SUS4,
                                           KT::ADD9,  KT::QUARTAL, KT::STACK, KT::SEVENTH };
    // The choirs (3.4: "simple minor triads are the standard") and the pads' whole vocabulary.
    static const std::vector<float> Choir = { 0.15f, 0.70f, 0.05f, 0.05f, 0.05f, 0.0f, 0.0f, 0.0f };
    // 29.12.2026: half the chords plain triads and fewer suspensions, which every row now plays as well (coreTones).
    // With the drone and the rows on top the minor seventh chords and those of four tones were 38 % of the time; in
    // pieces of Jarre and Vangelis they are 9 %.
    // 01.01.2027: by style, and with the open chords back. In 48 pieces of the living school the plain minor triad is the
    // rarest of them (3 % of the time at Stuertzer, 9 at Quaeschning, 14 at Syndromeda), the chords are open fifths (32
    // to 44 %) and suspended ones (39 % at Stuertzer, sus4 before sus2; 18 at Quaeschning, all sus2; 9 at Syndromeda);
    // here minor triads were 25 to 36 % and suspensions 2 to 7. A little of the triad stays: it is what the ear knows.
    static const std::vector<float> Pads[] = {
        // fifth  triad  sus2   sus4   add9   quart. stack  seventh
        { 0.20f, 0.25f, 0.15f, 0.12f, 0.11f, 0.04f, 0.03f, 0.10f },   // Cosmic
        { 0.26f, 0.15f, 0.15f, 0.22f, 0.06f, 0.08f, 0.00f, 0.08f },   // Doom
        { 0.10f, 0.32f, 0.17f, 0.05f, 0.16f, 0.01f, 0.07f, 0.12f },   // Melodic
        { 0.12f, 0.22f, 0.20f, 0.06f, 0.16f, 0.02f, 0.09f, 0.13f },   // Modern
        { 0.18f, 0.18f, 0.18f, 0.17f, 0.11f, 0.08f, 0.04f, 0.06f },   // Drift
    };
    std::vector<float> w = choir ? Choir : Pads[styleIndex( style )];
    // The seventh as the guide has it: a major seventh held over VI; elsewhere a little less often.
    const int n = scaleSize( scale );
    if ( ( ( degree % n ) + n ) % n != 5 ) w[7] *= 0.4f;
    return pick( kinds, w, rng );
}

std::vector<int> chordTones( int scale, int degree, ChordKindE kind )
{
    // 23.12.2026: no two tones of a chord a semitone apart in any octave. A minor chord's ninth against its third and
    // a major seventh against the root were held for whole chords and were the greater part of the friction measured
    // over 60 pieces. The colour that is left -- minor sevenths, suspensions, the ninth over a major third -- is clean.
    std::vector<int> tones = rawChordTones( scale, degree, kind );
    for ( size_t a = 1; a < tones.size(); )
    {
        bool rubs = false;
        for ( size_t b = 0; b < a; ++b )
        {
            const int iv = pitchClass( tones[a] - tones[b] );
            rubs = rubs || iv == 1 || iv == 11;
        }
        if ( rubs )
            tones.erase( tones.begin() + static_cast<std::ptrdiff_t>( a ) );
        else
            ++a;
    }
    return tones;
}

std::vector<std::pair<double, int>> planChordKinds( int scale, const std::vector<std::pair<double, int>> &shifts,
                                                    const std::vector<std::pair<double, int>> &chords,
                                                    const std::vector<std::pair<double, int>> &scales,
                                                    const ChordBook                           &book )
{
    std::vector<double> at = { 0.0 };
    for ( const auto *list : { &shifts, &chords, &scales } )
        for ( const auto &e : *list ) at.push_back( std::max( 0.0, e.first ) );
    std::sort( at.begin(), at.end() );
    at.erase( std::unique( at.begin(), at.end() ), at.end() );
    std::vector<std::pair<double, int>> out;
    for ( double b : at )
    {
        const int mode = scales.empty() ? scale : rootShiftAt( scales, b );
        const int degree = chords.empty() ? 0 : rootShiftAt( chords, b );
        out.push_back( { b, static_cast<int>( book.of( mode, degree ) ) } );
    }
    return out;
}

std::pair<int, int> drawKeyAndScale( StyleE style, Rng &rng )
{
    static const std::vector<int>   Keys = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
    static const std::vector<float> KeyWeights = { 1.0f, 0.8f, 1.4f, 0.8f, 1.5f, 1.2f,
                                                   0.8f, 1.2f, 0.8f, 1.5f, 1.0f, 0.8f };
    // Aeolian, Dorian, Phrygian, harmonic minor, pentatonic, Mixolydian, Lydian (compose.scale order; no Locrian).
    static const std::vector<int>   Modes = { 0, 1, 2, 3, 4, 5, 6 };
    static const std::vector<float> Weights[] = {
        { 0.45f, 0.25f, 0.12f, 0.04f, 0.06f, 0.04f, 0.04f },   // Cosmic
        { 0.40f, 0.08f, 0.38f, 0.12f, 0.02f, 0.00f, 0.00f },   // Doom
        { 0.45f, 0.30f, 0.05f, 0.06f, 0.05f, 0.06f, 0.03f },   // Melodic
        { 0.45f, 0.30f, 0.12f, 0.05f, 0.05f, 0.03f, 0.00f },   // Modern
        { 0.40f, 0.28f, 0.08f, 0.02f, 0.10f, 0.06f, 0.06f },   // Drift
    };
    const int key = pick( Keys, KeyWeights, rng );
    return { key, pick( Modes, Weights[std::clamp( static_cast<int>( style ), 0, 4 )], rng ) };
}

std::vector<std::pair<double, int>> droneRoots( const std::vector<std::pair<double, int>> &keys,
                                                const std::vector<std::pair<double, int>> &shifts,
                                                const std::vector<std::pair<double, int>> &chords,
                                                const std::vector<std::pair<double, int>> &scales,
                                                const std::vector<std::pair<double, int>> &kinds, int scale,
                                                const std::vector<std::pair<double, int>> *bed,
                                                const std::vector<std::pair<double, int>> *above )
{
    std::vector<double> at;
    for ( const auto *list : { &keys, &shifts, &chords, &scales, bed } )
        if ( list != nullptr )
            for ( const auto &e : *list ) at.push_back( std::max( 0.0, e.first ) );
    std::sort( at.begin(), at.end() );
    std::vector<std::pair<double, int>> out;
    for ( double b : at )
    {
        const int mode = scales.empty() ? scale : rootShiftAt( scales, b );
        const int degree = chords.empty() ? 0 : rootShiftAt( chords, b );
        const int key = rootShiftAt( keys, b ), shift = rootShiftAt( shifts, b );
        const CoreTones core =
            coreTones( mode, degree,
                       kinds.empty() ? ChordKindE::TRIAD : static_cast<ChordKindE>( rootShiftAt( kinds, b ) ) );
        bool rubs = false;
        if ( bed != nullptr && above != nullptr )
        {
            const CoreTones over = coreTones( mode, rootShiftAt( *bed, b ), static_cast<ChordKindE>( rootShiftAt( *above, b ) ) );
            rubs = over.has( key - shift + 1 ) || over.has( key - shift - 1 );
        }
        const int up = pitchClass( shift + core.m_tone[0] - key );
        const int root = key + ( core.has( key - shift ) && !rubs ? 0 : ( up > 6 ? up - 12 : up ) );
        if ( out.empty() || out.back().second != root ) out.push_back( { b, root } );
    }
    return out;
}

int easeFrictions( Score &score, int keyRoot, int scale )
{
    std::vector<const NoteEvent *> held;
    for ( const NoteEvent &n : score.m_notes )
        if ( ( n.m_part == PartE::TAPE_KEYS || n.m_part == PartE::STRINGS || n.m_part == PartE::PAD ) &&
             n.m_length >= 1.0 )
            held.push_back( &n );
    std::sort( held.begin(), held.end(),
               []( const NoteEvent *a, const NoteEvent *b ) { return a->m_beat < b->m_beat; } );
    double longest = 0.0;
    for ( const NoteEvent *h : held ) longest = std::max( longest, h->m_length );
    int moved = 0;
    for ( NoteEvent &n : score.m_notes )
    {
        if ( n.m_part > PartE::LEAD ) continue;
        const double end = n.m_beat + n.m_length;
        // The chord tones that sound with the note for more than a moment.
        std::vector<int> under;
        auto             it = std::lower_bound( held.begin(), held.end(), n.m_beat - longest,
                                                []( const NoteEvent *h, double b ) { return h->m_beat < b; } );
        for ( ; it != held.end() && ( *it )->m_beat < end; ++it )
            if ( std::min( end, ( *it )->m_beat + ( *it )->m_length ) - std::max( n.m_beat, ( *it )->m_beat ) > 0.06 )
                under.push_back( ( *it )->m_pitch );
        if ( under.empty() ) continue;
        auto rubs = [&]( int p )
        {
            for ( int h : under )
            {
                const int d = std::abs( p - h ), iv = d % 12;
                if ( ( iv == 1 || iv == 11 ) && d <= 26 ) return true;
            }
            return false;
        };
        if ( !rubs( n.m_pitch ) ) continue;
        const int root = pitchClass( keyRoot + score.rootAt( n.m_beat ) );
        const int mode = score.scaleAt( n.m_beat, scale ), size = scaleSize( mode );
        int       best = n.m_pitch;
        double    bestCost = 1e9;
        for ( int d = -4; d <= 4; ++d )
        {
            const int p = n.m_pitch + d;
            bool      in = false, chord = false;
            for ( int k = 0; k < size; ++k ) in = in || scaleSemitones( mode, k ) % 12 == pitchClass( p - root );
            for ( int h : under ) chord = chord || ( p - h ) % 12 == 0;
            if ( d == 0 || !( in || chord ) || rubs( p ) ) continue;
            const double cost = std::abs( d ) + ( chord ? 0.0 : 0.6 ) + ( d > 0 ? 0.1 : 0.0 );
            if ( cost < bestCost )
            {
                bestCost = cost;
                best = p;
            }
        }
        moved += best != n.m_pitch ? 1 : 0;
        n.m_pitch = best;
    }
    return moved;
}

}   // namespace eph
