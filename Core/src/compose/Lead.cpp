/**
 * @file Lead.cpp
 * @brief The lead: a theme drawn once for the piece, and the phrases that state and answer it.
 * @author Rene Weller
 */
#include "eph/compose/Lead.h"
#include "eph/compose/Harmony.h"
#include "eph/Rack.h"
#include <algorithm>
#include <cmath>

namespace eph
{

namespace
{

constexpr double UnitBeats = 2.0 * BeatsPerBar;   ///< a unit of the theme: two bars

/** @brief One bar's rhythm: (onset, length) in beats. */
using Cell = std::vector<std::pair<double, double>>;

constexpr int LadderSteps = 7;    ///< a theme's steps in an octave
constexpr int LowestStep = -4;    ///< the lowest step of a theme: the fifth under the tonic (a fourth down)
constexpr int HighestStep = 10;   ///< the highest: the fourth over the octave

/**
 * @brief The rhythms a theme is made of, from calm to busy: figures of one bar that carry a tune. Made of halves of a bar,
 *        and of figures that hold over its middle (24.12.2026; a dozen written ones until then, and of fourteen pieces nine
 *        shared their rhythm with another: of sixteen pieces of Jarre and Vangelis fourteen have their own).
 * @return the cells, two to five notes each
 */
const std::vector<Cell> &cells()
{
    static const std::vector<Cell> List = []
    {
        const std::vector<Cell> halves = {
            { { 0.0, 2.0 } },
            { { 0.0, 1.0 }, { 1.0, 1.0 } },
            { { 0.0, 1.5 }, { 1.5, 0.5 } },
            { { 0.0, 0.5 }, { 0.5, 1.5 } },
            { { 0.5, 0.5 }, { 1.0, 1.0 } },
            { { 0.0, 0.5 }, { 0.5, 0.5 }, { 1.0, 1.0 } },
            { { 0.0, 1.0 }, { 1.0, 0.5 }, { 1.5, 0.5 } },
            { { 0.0, 0.75 }, { 0.75, 0.75 }, { 1.5, 0.5 } },
        };
        std::vector<Cell> list = {
            { { 0.0, 3.0 }, { 3.0, 1.0 } },
            { { 0.0, 1.5 }, { 1.5, 2.5 } },
            { { 0.0, 1.0 }, { 1.0, 3.0 } },
            { { 0.0, 1.5 }, { 1.5, 1.5 }, { 3.0, 1.0 } },
            { { 0.0, 1.5 }, { 1.5, 1.0 }, { 2.5, 1.5 } },
            { { 0.0, 3.0 }, { 3.0, 0.5 }, { 3.5, 0.5 } },
            { { 0.0, 1.0 }, { 1.0, 2.0 }, { 3.0, 1.0 } },
            { { 0.0, 0.5 }, { 0.5, 1.0 }, { 1.5, 1.0 }, { 2.5, 1.5 } },
            { { 0.0, 1.0 }, { 1.0, 0.5 }, { 1.5, 1.5 }, { 3.0, 0.5 }, { 3.5, 0.5 } },
        };
        for ( const Cell &a : halves )
            for ( const Cell &b : halves )
            {
                if ( a.size() + b.size() < 2 || a.size() + b.size() > 5 ) continue;
                Cell bar = a;
                for ( const auto &n : b ) bar.push_back( { 2.0 + n.first, n.second } );
                list.push_back( bar );
            }
        std::stable_sort( list.begin(), list.end(),
                          []( const Cell &a, const Cell &b ) { return a.size() < b.size(); } );
        return list;
    }();
    return List;
}

/**
 * @brief The seven notes of the octave a theme walks on: the scale (the natural minor for the pentatonic, whose missing
 *        tones writeUnit() replaces). Until 24.12.2026 a theme walked on five, and a step of it was a third as often as
 *        not: one interval in three was a leap, in 85 pieces of Jarre and Vangelis one in five.
 * @param[in]  scale   the scale
 * @param[out] ladder  the seven semitones above the tonic, rising
 */
void ladderOf( int scale, int *ladder )
{
    for ( int d = 0; d < LadderSteps; ++d )
        ladder[d] = scaleSemitones( scaleSize( scale ) == LadderSteps ? scale : 0, d );
}

/**
 * @brief The semitones above the tonic of a step on the ladder.
 * @param[in] ladder  the seven semitones of the octave
 * @param[in] step    the step, negative below the tonic
 * @return its semitones
 */
int semitonesOf( const int *ladder, int step )
{
    const int octave = step >= 0 ? step / LadderSteps : -( ( LadderSteps - 1 - step ) / LadderSteps );
    return 12 * octave + ladder[step - LadderSteps * octave];
}

/**
 * @brief How well a figure sticks: a range of a fifth to an octave, one highest note, mostly steps with one leap
 *        that turns back, rests on chord tones, few repeated notes.
 * @param[in] notes   the figure
 * @param[in] ladder  the seven semitones of the octave
 * @return the score, higher is better
 */
float catchiness( const std::vector<ThemeNote> &notes, const int *ladder )
{
    std::vector<int> p;
    for ( const ThemeNote &n : notes ) p.push_back( semitonesOf( ladder, n.m_step ) );
    const int top = *std::max_element( p.begin(), p.end() ), low = *std::min_element( p.begin(), p.end() );
    float     s = 0.0f;
    const int range = top - low;
    s -= 0.35f * static_cast<float>( std::max( 0, 7 - range ) + std::max( 0, range - 12 ) );
    s += std::count( p.begin(), p.end(), top ) == 1 ? 1.0f : -0.5f;
    int leaps = 0, same = 0, turns = 0, dir = 0;
    for ( size_t i = 1; i < p.size(); ++i )
    {
        const int d = p[i] - p[i - 1], a = std::abs( d );
        same += d == 0 ? 1 : 0;
        if ( a >= 5 )
        {
            ++leaps;
            if ( i + 1 < p.size() ) s += ( p[i + 1] - p[i] ) * d < 0 ? 0.5f : -0.5f;
        }
        if ( d != 0 )
        {
            const int now = d > 0 ? 1 : -1;
            turns += dir != 0 && now != dir ? 1 : 0;
            dir = now;
        }
    }
    // (One leap a figure; two were as good until 24.12.2026, of five notes, and one interval in three was a leap.)
    s += leaps == 0 ? 0.0f : 0.8f - 0.9f * static_cast<float>( leaps - 1 );
    s -= 0.6f * static_cast<float>( std::max( 0, same - 1 ) );
    s -= 0.4f * static_cast<float>( std::max( 0, turns - static_cast<int>( p.size() ) / 2 ) );
    for ( size_t i = 0; i < p.size(); ++i )
    {
        const int pc = pitchClass( p[i] );
        if ( notes[i].m_length >= 1.5 ) s += pc == 0 || pc == ladder[4] || pc == ladder[2] ? 0.4f : -0.6f;
    }
    std::sort( p.begin(), p.end() );
    const int distinct = static_cast<int>( std::unique( p.begin(), p.end() ) - p.begin() );
    s += distinct >= 3 && distinct <= 6 ? 0.6f : -0.4f;
    return s;
}

/**
 * @brief One step of a tune: mostly to the next note of the ladder, now and then a leap or the same note again.
 * @param[in,out] rng  the random stream
 * @return the step
 */
int drawStep( Rng &rng )
{
    const float u = rng.uniform();
    const int   size = u < 0.08f ? 0 : ( u < 0.70f ? 1 : ( u < 0.86f ? 2 : ( u < 0.93f ? 3 : 4 ) ) );
    return rng.uniform() < 0.5f ? -size : size;
}

/**
 * @brief Two bars of a tune on two given rhythms: the best of a few dozen drawn (catchiness). Where both bars share
 *        the rhythm, the second mostly repeats the first a step or two away (a sequence).
 * @param[in]     a       the first bar's rhythm
 * @param[in]     b       the second bar's
 * @param[in]     start   the step it starts around
 * @param[in]     ladder  the seven semitones of the octave
 * @param[in,out] rng     the random stream
 * @return the notes
 */
std::vector<ThemeNote> drawFigure( const Cell &a, const Cell &b, int start, const int *ladder, Rng &rng )
{
    std::vector<ThemeNote> best;
    float                  bestScore = -1e9f;
    for ( int trial = 0; trial < 48; ++trial )
    {
        std::vector<ThemeNote> v;
        const int              beside = rng.below( 3 ) - 1;   // (two draws, two statements: in one they have no order)
        int                    step = start + ( rng.uniform() < 0.5f ? beside : 0 );
        for ( const auto &c : a )
        {
            if ( !v.empty() ) step += drawStep( rng );
            step = std::clamp( step, LowestStep, HighestStep );
            v.push_back( { c.first, c.second, step } );
        }
        const bool sequence = a == b && rng.uniform() < 0.75f;
        const int  shift = ( rng.uniform() < 0.5f ? 1 : 2 ) * ( rng.uniform() < 0.5f ? 1 : -1 );
        for ( size_t k = 0; k < b.size(); ++k )
        {
            step = sequence && k + 1 < b.size() ? v[k].m_step + shift : step + drawStep( rng );
            step = std::clamp( step, LowestStep, HighestStep );
            v.push_back( { BeatsPerBar + b[k].first, b[k].second, step } );
        }
        const float score = catchiness( v, ladder ) + ( sequence ? 0.6f : 0.0f );
        if ( score > bestScore )
        {
            bestScore = score;
            best = v;
        }
    }
    return best;
}

/**
 * @brief The answer to a head: its first bar again, then a long note on one of two steps, the nearer one.
 * @param[in] head     the head
 * @param[in] one      the first step it may rest on, in any octave
 * @param[in] other    the second
 * @param[in] length   the long note's length in beats
 * @return the notes
 */
std::vector<ThemeNote> answerTo( const std::vector<ThemeNote> &head, int one, int other, double length )
{
    std::vector<ThemeNote> v;
    for ( const ThemeNote &n : head )
        if ( n.m_beat < BeatsPerBar ) v.push_back( n );
    const int from = v.empty() ? 0 : v.back().m_step;
    int       rest = one;
    for ( int octave = -LadderSteps; octave <= LadderSteps; octave += LadderSteps )
        for ( int step : { one + octave, other + octave } )
            if ( step >= LowestStep && step <= HighestStep && std::abs( step - from ) < std::abs( rest - from ) )
                rest = step;
    v.push_back( { BeatsPerBar, length, rest } );
    return v;
}

/** @brief What a note of the lead has to fit at its beat. */
struct Ground
{
    int  m_root = 0;          ///< pitch class of the transposer's root
    int  m_shift = 0;         ///< its semitones from the key
    int  m_scale = 0;         ///< the scale
    bool m_in[12] = {};       ///< the scale's pitch classes above the root
    bool m_chord[12] = {};    ///< the chord's pitch classes above the root
    bool m_ending[12] = {};   ///< where a phrase may end: the chord's third and fifth
};

/**
 * @brief The scale and the chord at a beat.
 * @param[in] plan  the lead's plan
 * @param[in] beat  the beat
 * @return what a note there has to fit
 */
Ground groundAt( const LeadPlan &plan, double beat )
{
    Ground g;
    g.m_shift = rootShiftAt( plan.m_shifts, beat );
    g.m_root = pitchClass( plan.m_keyRoot + g.m_shift );
    g.m_scale = plan.m_scales.empty() ? plan.m_scale : rootShiftAt( plan.m_scales, beat );
    const int degree = plan.m_chords.empty() ? 0 : rootShiftAt( plan.m_chords, beat );
    const int n = scaleSize( g.m_scale );
    for ( int d = 0; d < n; ++d ) g.m_in[scaleSemitones( g.m_scale, d ) % 12] = true;
    const ChordKindE kind =
        plan.m_kinds.empty() ? ChordKindE::TRIAD : static_cast<ChordKindE>( rootShiftAt( plan.m_kinds, beat ) );
    for ( int t : chordTones( g.m_scale, degree, kind ) ) g.m_chord[pitchClass( t )] = true;
    for ( int k : { 2, 4 } ) g.m_ending[pitchClass( scaleSemitones( g.m_scale, degree + k ) )] = true;
    return g;
}

/**
 * @brief True where a note stands a semitone (in any octave) from a tone of the chord.
 * @param[in] g   the scale and the chord
 * @param[in] pc  the note's pitch class above the root
 * @return true where it rubs
 */
bool rubsChord( const Ground &g, int pc )
{
    return !g.m_chord[pc] && ( g.m_chord[( pc + 1 ) % 12] || g.m_chord[( pc + 11 ) % 12] );
}

/**
 * @brief The nearest pitch the test accepts, inside the register; the pitch itself if there is none within a fifth.
 * @param[in] pitch  the note
 * @param[in] up     true to try upwards first
 * @param[in] plan   the lead's plan (its register)
 * @param[in] test   whether a pitch will do
 * @return the pitch
 */
template <typename Test>
int nearestPitch( int pitch, bool up, const LeadPlan &plan, Test test )
{
    for ( int d = 0; d < 8; ++d )
        for ( int sign : { up ? 1 : -1, up ? -1 : 1 } )
        {
            const int p = pitch + sign * d;
            if ( p >= plan.m_low && p <= plan.m_high && test( p ) ) return p;
        }
    return pitch;
}

/**
 * @brief One lead note; where @p glideSpot allows (a phrase's start, a long note) sometimes with a glide
 *        from the scale tone below (a whole tone, or a half where the scale has no whole).
 * @param[in,out] score      the score written to
 * @param[in]     plan       the lead's plan
 * @param[in]     g          the scale and the chord at the note
 * @param[in]     pitch      the note
 * @param[in]     beat       its start in beats
 * @param[in]     len        its length in beats
 * @param[in]     glideSpot  true where a glide may come
 * @param[in,out] rng        the random stream
 */
void writeNote( Score &score, const LeadPlan &plan, const Ground &g, int pitch, double beat, double len, bool glideSpot,
                Rng &rng )
{
    // A little behind the beat, as a player over a machine (the style guide's 5.4): 8 to 23 ms at 120 BPM.
    const double lag = 0.015 + 0.03 * static_cast<double>( rng.uniform() );
    beat += lag;
    const double noteLen = len - lag;
    // The glide's start: a scale tone below that does not rub the chord.
    int grace = -1;
    for ( int d : { 1, 2 } )
    {
        const int pc = pitchClass( pitch - d - g.m_root );
        if ( g.m_in[pc] && !rubsChord( g, pc ) ) grace = pitch - d;
    }
    NoteEvent e;
    e.m_part = PartE::LEAD;
    e.m_pitch = pitch;
    if ( glideSpot && rng.uniform() < 0.3f && grace >= plan.m_low && len >= 1.0 )
    {
        NoteEvent s;
        s.m_beat = beat;
        s.m_length = 0.3;   // overlaps the target, so the voice glides
        s.m_part = PartE::LEAD;
        s.m_pitch = grace;
        s.m_velocity = 0.75f;
        s.m_slide = true;
        score.m_notes.push_back( s );
        e.m_beat = beat + 0.25;
        e.m_length = std::max( 0.2, noteLen - 0.25 - 0.05 );
        e.m_velocity = 0.8f;
    }
    else
    {
        e.m_beat = beat;
        e.m_length = std::max( 0.1, noteLen * ( len <= 0.5 ? 0.85 : 0.95 ) );
        e.m_velocity = 0.72f + 0.12f * rng.uniform();
    }
    score.m_notes.push_back( e );
}

/**
 * @brief The beat up to which a note may sound: the next change of the chord or the root it would rub, or its end.
 * @param[in] plan   the lead's plan
 * @param[in] beat   the note's start
 * @param[in] end    its end
 * @param[in] pitch  the note
 * @return the end it keeps
 */
double holdsUntil( const LeadPlan &plan, double beat, double end, int pitch )
{
    double until = end;
    for ( const auto *list : { &plan.m_shifts, &plan.m_chords, &plan.m_scales } )
        for ( const auto &e : *list )
        {
            if ( e.first <= beat + 0.5 || e.first >= until ) continue;
            const Ground g = groundAt( plan, e.first );
            const int    pc = pitchClass( pitch - g.m_root );
            if ( !g.m_in[pc] || rubsChord( g, pc ) ) until = e.first;
        }
    return until;
}

/**
 * @brief Writes two bars of the theme, each note fitted to the chord under it: chord tones on the strong beats and
 *        for the long notes, no semitone against the chord anywhere, the contour kept.
 * @param[in,out] score   the score written to
 * @param[in]     plan    the lead's plan
 * @param[in]     unit    the two bars
 * @param[in]     beat    their first beat
 * @param[in]     to      no note starts at or sounds past it
 * @param[in]     tonic   the pitch of step 0 in the home key
 * @param[in]     last    true for a phrase's last two bars: they end on the chord's third or fifth
 * @param[in]     adorn   true to turn the first long note into a note and its neighbour
 * @param[in,out] rng     the random stream
 */
void writeUnit( Score &score, const LeadPlan &plan, const std::vector<ThemeNote> &unit, double beat, double to,
                int tonic, bool last, bool adorn, Rng &rng )
{
    int before = -1, stepBefore = 0;
    for ( size_t k = 0; k < unit.size(); ++k )
    {
        const ThemeNote &n = unit[k];
        const double     b = beat + n.m_beat;
        if ( b >= to - 0.05 ) return;
        const Ground g = groundAt( plan, b );
        int          ladder[LadderSteps];
        ladderOf( g.m_scale, ladder );
        const int  shift = pitchClass( g.m_shift + 6 ) - 6;
        const int  want = tonic + shift + semitonesOf( ladder, n.m_step );
        const bool up = before < 0 || n.m_step >= stepBefore;
        // (Beat 3 too until 24.12.2026: every note of a calm theme then stood on a chord tone, a third or more from the last.)
        const bool strong = std::fmod( b, BeatsPerBar ) < 1e-6 || n.m_length >= 2.0;
        const bool ends = last && k + 1 == unit.size();
        auto       pcOf = [&]( int p ) { return pitchClass( p - g.m_root ); };
        // A step of the theme stays a step: the note before is no candidate unless the theme repeats it.
        auto         moves = [&]( int p ) { return before < 0 || n.m_step == stepBefore || p != before; };
        int          pitch = nearestPitch( want, up, plan,
                                           [&]( int p )
                                           {
                                      if ( ends ) return g.m_ending[pcOf( p )];
                                      if ( strong ) return g.m_chord[pcOf( p )] && moves( p );
                                      return g.m_in[pcOf( p )] && !rubsChord( g, pcOf( p ) ) && moves( p );
                                           } );
        const double end = holdsUntil( plan, b, std::min( to, b + n.m_length ), pitch );
        const double len = end - b;
        if ( adorn && n.m_length >= 1.5 && len >= 1.5 && !ends )
        {
            // The long note, then its upper neighbour on the way to the next.
            const int turn = nearestPitch( pitch + 2, true, plan, [&]( int p )
                                           { return p != pitch && g.m_in[pcOf( p )] && !rubsChord( g, pcOf( p ) ); } );
            writeNote( score, plan, g, pitch, b, len - 0.5, k == 0, rng );
            writeNote( score, plan, g, turn, b + len - 0.5, 0.5, false, rng );
            adorn = false;
        }
        else
            writeNote( score, plan, g, pitch, b, len, k == 0 || n.m_length >= 2.0, rng );
        before = pitch;
        stepBefore = n.m_step;
    }
}

}   // namespace

bool inScale( int pitch, int rootPc, int scale )
{
    const int n = scaleSize( scale );
    for ( int d = 0; d < n; ++d )
        if ( scaleSemitones( scale, d ) % 12 == pitchClass( pitch - rootPc ) ) return true;
    return false;
}

int themePitch( const LeadTheme &theme, size_t note, int scale, int tonic )
{
    int ladder[LadderSteps];
    ladderOf( scale, ladder );
    return theme.m_head.empty() ? tonic
                                : tonic + semitonesOf( ladder, theme.m_head[note % theme.m_head.size()].m_step );
}

LeadTheme drawTheme( int scale, float intensity, Rng &rng )
{
    LeadTheme theme;
    int       ladder[LadderSteps];
    ladderOf( scale, ladder );
    // The rhythm first: a cell from the calm or the busy end by the intensity, and in the second bar the same cell
    // (the tune is its rhythm), a long note, or another cell.
    const int  count = static_cast<int>( cells().size() );
    const auto at = [&]( int k ) -> const Cell &
    { return cells()[static_cast<size_t>( std::clamp( k, 0, count - 1 ) )]; };
    // (Two and three notes a bar are the first quarter of the cells, five the last third.)
    const float      centre = static_cast<float>( count ) * ( 0.08f + 0.5f * intensity );
    const float      spread = 0.3f * static_cast<float>( count );
    const float      up = rng.uniform(), down = rng.uniform();
    const int        pick = static_cast<int>( std::lround( centre + spread * ( up - down ) ) );
    const Cell      &a = at( pick );
    const float      u = rng.uniform();
    const Cell      &b = u < 0.55f ? a : ( u < 0.8f ? at( rng.below( 2 ) ) : at( pick - 1 - rng.below( count / 4 ) ) );
    static const int Starts[] = { 0, 2, 4, 4, 7 };
    theme.m_head = drawFigure( a, b, Starts[rng.below( 5 )], ladder, rng );
    theme.m_open = answerTo( theme.m_head, 4, 3, 3.0 );    // the fifth or the fourth: it asks
    theme.m_close = answerTo( theme.m_head, 2, 4, 4.0 );   // the third or the fifth: it rests
    // The contrast: another rhythm, starting where the head has its top.
    int top = LowestStep;
    for ( const ThemeNote &n : theme.m_head ) top = std::max( top, n.m_step );
    const Cell &c = at( pick + ( pick > count / 2 ? -1 : 1 ) * ( count / 5 + rng.below( count / 6 ) ) );
    theme.m_contrast = drawFigure( c, c, std::min( HighestStep - 1, top ), ladder, rng );
    return theme;
}

void writeLead( Score &score, const LeadPlan &plan, double from, double to, Rng &rng )
{
    LeadTheme own;
    if ( plan.m_theme == nullptr ) own = drawTheme( plan.m_scale, plan.m_intensity, rng );
    const LeadTheme &theme = plan.m_theme != nullptr ? *plan.m_theme : own;

    // The octave: the lowest in which the whole theme fits the register, or the one below it where the tune then lies
    // nearer the register's middle and passes its lower end by a fifth at most (27.12.2026: a theme that lies high over
    // its tonic put the whole lead of one piece in six at B4). The one above for the last statements, while that stays
    // around C5.
    int    lowest = 0, highest = 0, least = 99, ladder[LadderSteps];   // (the lowest counts the tonic too)
    double sum = 0.0, length = 0.0;
    ladderOf( plan.m_scale, ladder );
    for ( const auto *unit : { &theme.m_head, &theme.m_open, &theme.m_close, &theme.m_contrast } )
        for ( const ThemeNote &n : *unit )
        {
            lowest = std::min( lowest, semitonesOf( ladder, n.m_step ) );
            highest = std::max( highest, semitonesOf( ladder, n.m_step ) );
            least = std::min( least, semitonesOf( ladder, n.m_step ) );
            sum += n.m_length * semitonesOf( ladder, n.m_step );
            length += n.m_length;
        }
    const double mean = length > 0.0 ? sum / length : 0.0, middle = 0.5 * ( plan.m_low + plan.m_high );
    int          tonic = pitchClass( plan.m_keyRoot );
    while ( tonic + lowest < plan.m_low ) tonic += 12;
    if ( tonic + mean > middle + 3.0 && tonic - 12 + least >= plan.m_low - 7 ) tonic -= 12;
    LeadPlan here = plan;   // the register as this tune uses it
    here.m_low = std::min( plan.m_low, tonic + least );
    const bool lift = plan.m_lift && tonic + 12 + highest <= plan.m_high + 4 && tonic + 12 + mean <= middle + 9.0;

    double t = std::ceil( from / BeatsPerBar - 1e-9 ) * BeatsPerBar;
    for ( int phrase = 0; t < to - 4.0 * BeatsPerBar + 1e-6; ++phrase )
    {
        // Phrases of four or eight bars (the style guide's 3.8): the statement (head, open answer, head, closing
        // answer), a short one, and one that sets out from the contrast and comes home to the head.
        std::vector<const std::vector<ThemeNote> *> units;
        const bool                                  room = t + 8.0 * BeatsPerBar <= to + 1e-6;
        const int                                   kind = phrase % 3;
        if ( !room || ( kind == 1 && rng.uniform() < 0.5f ) )
            units = { &theme.m_head, &theme.m_close };
        else if ( kind == 2 )
            units = { &theme.m_contrast, &theme.m_open, &theme.m_head, &theme.m_close };
        else
            units = { &theme.m_head, &theme.m_open, &theme.m_head, &theme.m_close };
        // The octave above for the last third (until 27.12.2026 for all but the first phrase).
        const int octave = lift && phrase > 0 && t >= from + ( to - from ) * 2.0 / 3.0 ? 12 : 0;
        for ( size_t k = 0; k < units.size(); ++k )
            writeUnit( score, here, *units[k], t + UnitBeats * static_cast<double>( k ), to, tonic + octave,
                       k + 1 == units.size(), plan.m_intensity > 0.6f && k == 2, rng );
        // A rest of two or four bars, so the next phrase starts on an even bar again (3.8).
        const double rest = plan.m_intensity > 0.6f && rng.uniform() < 0.6f ? 2.0 : 4.0;
        t += UnitBeats * static_cast<double>( units.size() ) + rest * BeatsPerBar;
    }
}

}   // namespace eph
