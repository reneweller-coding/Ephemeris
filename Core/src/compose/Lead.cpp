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
    bool m_chord[12] = {};    ///< the pitch classes above the root a note may rest on: the chord's core tones
    bool m_ending[12] = {};   ///< where a phrase may end: the chord's third and fifth, no suspension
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
    // (The core alone since 29.12.2026: a ninth or a seventh is the pads' colour, and the lead rested on it over the
    // rows.)
    const CoreTones core = coreTones( g.m_scale, degree, kind );
    for ( int k = 0; k < core.m_count; ++k ) g.m_chord[pitchClass( core.m_tone[k] )] = true;
    const bool hangs = kind == ChordKindE::SUS2 || kind == ChordKindE::SUS4 || kind == ChordKindE::QUARTAL;
    for ( int k = 1; k < core.m_count; ++k )
        if ( !hangs || pitchClass( core.m_tone[k] - core.m_tone[0] ) == 7 )
            g.m_ending[pitchClass( core.m_tone[k] )] = true;
    if ( core.m_count < 3 || ( hangs && kind == ChordKindE::QUARTAL ) )
        g.m_ending[pitchClass( core.m_tone[0] )] = true;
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
 * @brief The beat up to which a note may sound: the next change of the chord or the root it would rub, or that would
 *        leave it hanging over a chord it does not belong to for a beat and more, or its end.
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
            if ( !g.m_in[pc] || rubsChord( g, pc ) || ( !g.m_chord[pc] && until - e.first >= 1.0 ) ) until = e.first;
        }
    return until;
}

/** @brief What the rows play under a solo, sixteenth by sixteenth: the lead's short notes step aside for it. */
struct RowsUnder
{
    double                m_from = 0.0;   ///< the first beat
    std::vector<uint16_t> m_pcs;          ///< the pitch classes sounding in every sixteenth, a bit each
    /**
     * @brief Reads the rows out of the score.
     * @param[in] score  the score
     * @param[in] from   the first beat
     * @param[in] to     the last
     */
    RowsUnder( const Score &score, double from, double to )
        : m_from( from ), m_pcs( static_cast<size_t>( std::max( 0.0, 4.0 * ( to - from ) ) ) + 1, uint16_t{ 0 } )
    {
        for ( const NoteEvent &n : score.m_notes )
        {
            if ( n.m_part >= PartE::LEAD || n.m_beat >= to || n.m_beat + n.m_length <= from ) continue;
            const int first = std::max( 0, static_cast<int>( 4.0 * ( n.m_beat - from ) + 0.01 ) );
            const int last = static_cast<int>( std::ceil( 4.0 * ( n.m_beat + n.m_length - from ) - 0.05 ) );
            for ( int k = first; k < std::min( last, static_cast<int>( m_pcs.size() ) ); ++k )
                m_pcs[static_cast<size_t>( k )] |= static_cast<uint16_t>( 1u << pitchClass( n.m_pitch ) );
        }
    }
    /**
     * @brief How much of a note stands in a second, a seventh or a tritone against a row.
     * @param[in] beat    its start
     * @param[in] length  its length in beats
     * @param[in] pitch   the note
     * @return the share of its sixteenths, 0..1
     */
    float against( double beat, double length, int pitch ) const
    {
        unsigned bad = 0;
        for ( int iv : { 1, 2, 6, 10, 11 } ) bad |= 1u << pitchClass( pitch + iv );
        const int first = std::max( 0, static_cast<int>( 4.0 * ( beat - m_from ) + 0.01 ) );
        const int count = std::max( 1, static_cast<int>( std::lround( 4.0 * length ) ) );
        int       hit = 0;
        for ( int k = first; k < first + count && k < static_cast<int>( m_pcs.size() ); ++k )
            hit += ( m_pcs[static_cast<size_t>( k )] & bad ) != 0 ? 1 : 0;
        return static_cast<float>( hit ) / static_cast<float>( count );
    }
};

/** @brief How two bars of the theme were played over their chords: where both come again, so do the notes. */
struct Played
{
    const std::vector<ThemeNote> *m_unit = nullptr;   ///< the two bars
    int                           m_steps = 0;        ///< their steps (UnitPlay)
    std::vector<int>              m_chords;           ///< under every note the root's shift and the chord's tones
    std::vector<int>              m_pitch;            ///< the notes, in the tune's own octave
};

/** @brief How two bars of the theme are played this time. */
struct UnitPlay
{
    double                        m_beat = 0.0;          ///< their first beat
    double                        m_to = 0.0;            ///< no note starts at or sounds past it
    int                           m_tonic = 0;           ///< the pitch of step 0 in the home key
    int                           m_steps = 0;           ///< the figure this many steps higher: a sequence
    double                        m_hold = 0.0;          ///< the length of a phrase's last note, else 0
    bool                          m_adorn = false;       ///< the first long note turns into a note and its neighbour
    bool                          m_pickup = false;      ///< one or two notes lead into the first
    const std::vector<ThemeNote> *m_next = nullptr;      ///< the two bars that follow in the phrase, or none
    int                           m_nextSteps = 0;       ///< and their steps
    int                           m_octave = 0;          ///< semitones over the tune's own octave, in m_tonic already
    std::vector<Played>          *m_played = nullptr;    ///< what the solo has played so far
};

/**
 * @brief Writes two bars of the theme, each note fitted to the chord under it, the contour kept.
 *
 * The heavy notes first: those of two beats and more, and on a bar line or of a beat those that the next one does not
 * take up by step (that is a suspension), stand on a tone of the chord. The light ones then, from the last to the
 * first: a tone of the chord too, or a passing tone, a step beside the note that follows it, no semitone from the
 * chord, and rather one no row plays a second or a tritone against. (Until 29.12.2026 any tone of the scale did for a
 * light one: 9 % of the lead's notes were foreign to the chord and left by a leap.)
 * @param[in,out] score  the score written to
 * @param[in]     plan   the lead's plan
 * @param[in]     rows   what the rows play under it
 * @param[in]     unit   the two bars
 * @param[in]     how    where and how they are played
 * @param[in,out] rng    the random stream
 */
void writeUnit( Score &score, const LeadPlan &plan, const RowsUnder &rows, const std::vector<ThemeNote> &unit,
                const UnitPlay &how, Rng &rng )
{
    const size_t        size = unit.size();
    std::vector<Ground> under;
    std::vector<int>    want, pitch( size, -1 );
    std::vector<char>   heavy;
    const auto          wanted = [&]( const Ground &g, int step )
    {
        int ladder[LadderSteps];
        ladderOf( g.m_scale, ladder );
        return how.m_tonic + pitchClass( g.m_shift + 6 ) - 6 + semitonesOf( ladder, step );
    };
    const auto onChord = [&]( const Ground &g, int near, bool up, int not_, bool ends )
    {
        return nearestPitch( near, up, plan,
                             [&]( int p )
                             {
                                 const int pc = pitchClass( p - g.m_root );
                                 return ( ends ? g.m_ending[pc] : g.m_chord[pc] ) && p != not_;
                             } );
    };
    for ( size_t k = 0; k < size; ++k )
    {
        const ThemeNote &n = unit[k];
        const double     b = how.m_beat + n.m_beat;
        under.push_back( groundAt( plan, b ) );
        want.push_back( wanted( under[k], n.m_step + how.m_steps ) );
        const bool last = k + 1 == size;
        const int  next = !last                                           ? unit[k + 1].m_step + how.m_steps
                          : how.m_next != nullptr && !how.m_next->empty() ? how.m_next->front().m_step + how.m_nextSteps
                                                                          : 99;
        const bool step = std::abs( next - n.m_step - how.m_steps ) == 1;
        const bool bar = std::fmod( b, BeatsPerBar ) < 1e-6;
        // (A half note off the bar may pass by step as well, 30.12.2026: slow tunes had none but chord tones.)
        const bool passes = step && n.m_length <= ( bar ? 1.5 : 2.0 );
        heavy.push_back( ( last && how.m_hold > 0.0 ) || next == 99 || ( ( bar || n.m_length >= 1.0 ) && !passes ) );
        if ( heavy[k] == 0 ) continue;
        const bool again = k > 0 && n.m_step == unit[k - 1].m_step;
        pitch[k] = onChord( under[k], want[k], k == 0 || n.m_step >= unit[k - 1].m_step,
                            k > 0 && heavy[k - 1] != 0 && !again ? pitch[k - 1] : -1, last && how.m_hold > 0.0 );
    }
    // The light notes of these two bars over the same chords, the last time: a tune is known by coming back as it was.
    const Played    *known = nullptr;
    std::vector<int> chords;
    for ( const Ground &g : under )
    {
        int tones = pitchClass( g.m_shift ) << 12;
        for ( int pc = 0; pc < 12; ++pc ) tones |= g.m_chord[pc] ? 1 << pc : 0;
        chords.push_back( tones );
    }
    if ( how.m_played != nullptr )
        for ( const Played &p : *how.m_played )
            if ( p.m_unit == &unit && p.m_steps == how.m_steps && p.m_chords == chords ) known = &p;
    for ( size_t k = size; k-- > 0; )
    {
        if ( heavy[k] != 0 ) continue;
        const Ground &g = under[k];
        const bool    last = k + 1 == size;
        const int     nextStep = last ? how.m_next->front().m_step + how.m_nextSteps - how.m_steps : unit[k + 1].m_step;
        int           next = last ? 0 : pitch[k + 1];
        if ( last )
        {
            const Ground there = groundAt( plan, how.m_beat + UnitBeats );
            next = onChord( there, wanted( there, how.m_next->front().m_step + how.m_nextSteps ), true, -1, false );
        }
        const int before = k > 0 ? pitch[k - 1] : -1;   // (-1 where that is a light one as well, not placed yet)
        float     least = 1e9f;
        // An eighth beside the beat may pass a semitone from a tone of the chord, as long as it goes on by step
        // (30.12.2026): over a minor chord the second and the sixth were missing, and the tunes went in thirds.
        const double b = how.m_beat + unit[k].m_beat;
        const bool   brief = unit[k].m_length <= 0.5 + 1e-6 && std::fmod( b, 1.0 ) > 1e-6;
        pitch[k] = onChord( g, want[k], true, -1, false );
        for ( int p = std::max( plan.m_low, want[k] - 5 ); p <= std::min( plan.m_high, want[k] + 5 ); ++p )
        {
            const int pc = pitchClass( p - g.m_root ), to = next - p;
            if ( !g.m_chord[pc] && ( !g.m_in[pc] || ( !brief && rubsChord( g, pc ) ) || to == 0 || std::abs( to ) > 2 ) )
                continue;
            const int   wish = nextStep - unit[k].m_step, came = k > 0 ? unit[k].m_step - unit[k - 1].m_step : 0;
            // Where the theme goes on by step, by step (30.12.2026: the chord's next tone, a third away, had taken its
            // place, and the tunes had half as many steps as those of real pieces).
            const bool  skips = std::abs( wish ) == 1 && std::abs( to ) > 2;
            const bool  jumped = std::abs( came ) == 1 && before >= 0 && std::abs( p - before ) > 2;
            const float cost = static_cast<float>( std::abs( p - want[k] ) ) + ( to == 0 && wish != 0 ? 5.0f : 0.0f ) +
                               ( to * wish < 0 ? 1.0f : 0.0f ) + ( skips ? 3.5f : 0.0f ) + ( jumped ? 1.0f : 0.0f ) +
                               ( p == before && unit[k].m_step != unit[k - 1].m_step ? 2.5f : 0.0f ) +
                               rows.against( how.m_beat + unit[k].m_beat, unit[k].m_length, p ) -
                               ( known != nullptr && p == known->m_pitch[k] + how.m_octave ? 4.0f : 0.0f );
            if ( cost < least )
            {
                least = cost;
                pitch[k] = p;
            }
        }
    }
    if ( how.m_played != nullptr && known == nullptr )
    {
        how.m_played->push_back( { &unit, how.m_steps, chords, pitch } );
        for ( int &p : how.m_played->back().m_pitch ) p -= how.m_octave;
    }
    if ( how.m_pickup && size > 0 && unit[0].m_beat < 0.1 )
    {
        // An eighth or two before the bar, by step into the first note, from below mostly.
        const Ground g = groundAt( plan, how.m_beat - 0.5 );
        const int    sign = rng.uniform() < 0.7f ? -1 : 1;
        const auto   beside = [&]( int from )
        {
            for ( int d : { 2, 1, 3 } )
            {
                const int p = from + sign * d, pc = pitchClass( p - g.m_root );
                if ( p >= plan.m_low && p <= plan.m_high && g.m_in[pc] && !rubsChord( g, pc ) &&
                     ( d < 3 || g.m_chord[pc] ) )
                    return p;
            }
            return -1;
        };
        const int one = beside( pitch[0] ), two = one >= 0 ? beside( one ) : -1;
        if ( one >= 0 && two >= 0 && rng.uniform() < 0.6f )
            writeNote( score, plan, g, two, how.m_beat - 1.0, 0.5, false, rng );
        if ( one >= 0 ) writeNote( score, plan, g, one, how.m_beat - 0.5, 0.5, false, rng );
    }
    bool adorn = how.m_adorn;
    for ( size_t k = 0; k < size; ++k )
    {
        const ThemeNote &n = unit[k];
        const Ground    &g = under[k];
        const double     b = how.m_beat + n.m_beat;
        if ( b >= how.m_to - 0.05 ) return;
        const bool   ends = k + 1 == size && how.m_hold > 0.0;
        const double full = std::min( how.m_to, b + ( ends ? how.m_hold : n.m_length ) );
        const double end = holdsUntil( plan, b, full, pitch[k] );
        const double len = end - b;
        if ( adorn && n.m_length >= 1.5 && len >= 1.5 && k + 1 < size )
        {
            // The long note, then a neighbour on the way to the next, which that takes up by step.
            const auto fits = [&]( int p )
            {
                const int  pc = pitchClass( p - g.m_root ), to = std::abs( pitch[k + 1] - p );
                const bool step = to <= 2 && g.m_in[pc] && !rubsChord( g, pc );
                return p != pitch[k] && to > 0 && std::abs( p - pitch[k] ) <= 4 && ( g.m_chord[pc] || step );
            };
            const int turn = nearestPitch( pitch[k] + 2, true, plan, fits );
            if ( fits( turn ) )
            {
                writeNote( score, plan, g, pitch[k], b, len - 0.5, k == 0, rng );
                writeNote( score, plan, g, turn, b + len - 0.5, 0.5, false, rng );
                adorn = false;
                continue;
            }
        }
        writeNote( score, plan, g, pitch[k], b, len, ( k == 0 && !how.m_pickup ) || n.m_length >= 2.0, rng );
    }
}

/** @brief A phrase: the theme's units in order (H the head, O and C its answers, K the contrast, - a rest). */
struct PhraseKind
{
    const char *m_units;      ///< the units
    int         m_steps[8];   ///< how many steps higher each is played: a head said again, rising
    float       m_calm;       ///< how likely it is where the solo is calm
    float       m_high;       ///< and at its climax
};

/**
 * @brief The phrases a solo is made of, four to sixteen bars. Four and eight bars each with a rest after it, in a fixed
 *        turn, were nine phrases in ten until 29.12.2026.
 */
constexpr PhraseKind Phrases[] = {
    { "HC", { 0, 0 }, 1.0f, 0.3f },
    { "O-C", { 0, 0, 0 }, 0.5f, 0.1f },   // a question, the sequence alone, the answer
    { "HOC", { 0, 0, 0 }, 0.7f, 0.4f },
    { "HOHC", { 0, 0, 0, 0 }, 1.6f, 1.4f },
    { "HHC", { 0, 0, 0 }, 0.4f, 0.5f },
    { "KC", { 0, 0 }, 0.2f, 0.4f },
    { "KOHC", { 0, 0, 0, 0 }, 0.3f, 0.8f },
    { "HHHC", { 0, 1, 2, 0 }, 0.1f, 0.6f },
    { "HOHHC", { 0, 0, 0, 2, 0 }, 0.0f, 0.6f },
    { "HOHCKOHC", { 0, 0, 0, 0, 0, 0, 0, 0 }, 0.0f, 0.9f },
};

/** @brief Where a tune lies in the lead's register. */
struct Place
{
    LeadPlan m_plan;           ///< the plan, its register as this tune uses it
    int      m_tonic = 0;      ///< the pitch of step 0
    bool     m_lift = false;   ///< whether the octave above holds it too
};

/**
 * @brief The octave for a theme: the lowest in which the whole theme fits the register, or the one below it where the
 *        tune then lies nearer the register's middle and passes its lower end by a fifth at most (27.12.2026: a theme
 *        that lies high over its tonic put the whole lead of one piece in six at B4).
 * @param[in] theme  the theme
 * @param[in] plan   the lead's plan
 * @return where it lies
 */
Place placeOf( const LeadTheme &theme, const LeadPlan &plan )
{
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
    Place at{ plan, tonic, false };
    at.m_plan.m_low = std::min( plan.m_low, tonic + least );
    // The octave above at the climax, while that stays around C5.
    at.m_lift = plan.m_lift && tonic + 12 + highest <= plan.m_high + 4 && tonic + 12 + mean <= middle + 7.0;
    return at;
}

/**
 * @brief The bars of a phrase.
 * @param[in] kind  the phrase
 * @return its length in bars, two for every unit of its form
 */
double barsOf( const PhraseKind &kind )
{
    double units = 0.0;
    for ( const char *u = kind.m_units; *u != 0; ++u ) units += 1.0;
    return 2.0 * units;
}

/**
 * @brief Writes a phrase.
 * @param[in,out] score   the score written to
 * @param[in]     at      where the tune lies
 * @param[in]     rows    what the rows play under it
 * @param[in]     theme   the theme
 * @param[in]     kind    the phrase
 * @param[in]     beat    its first beat
 * @param[in]     to      no note sounds past it
 * @param[in]     octave  semitones over the tune's own octave
 * @param[in]     hold    the length of its last note in beats
 * @param[in]     pickup  whether notes lead into it
 * @param[in]     adorn   whether a head that comes again is adorned
 * @param[in,out] played  what the solo has played so far
 * @param[in,out] rng     the random stream
 */
void writePhrase( Score &score, const Place &at, const RowsUnder &rows, const LeadTheme &theme, const PhraseKind &kind,
                  double beat, double to, int octave, double hold, bool pickup, bool adorn, std::vector<Played> &played,
                  Rng &rng )
{
    const auto unitOf = [&]( char u ) -> const std::vector<ThemeNote> *
    {
        return u == 'H'   ? &theme.m_head
               : u == 'O' ? &theme.m_open
               : u == 'C' ? &theme.m_close
               : u == 'K' ? &theme.m_contrast
                          : nullptr;
    };
    int heads = 0;
    for ( int k = 0; kind.m_units[k] != 0; ++k )
    {
        const char                    u = kind.m_units[k];
        const std::vector<ThemeNote> *unit = unitOf( u );
        if ( unit == nullptr ) continue;
        UnitPlay how;
        how.m_beat = beat + UnitBeats * k;
        how.m_to = to;
        how.m_tonic = at.m_tonic + octave;
        how.m_octave = octave;
        how.m_played = &played;
        how.m_steps = kind.m_steps[k];
        const char after = kind.m_units[k + 1];
        if ( after == 0 || after == '-' )
            how.m_hold = after == 0 ? hold : 3.0;
        else
        {
            how.m_next = unitOf( after );
            how.m_nextSteps = kind.m_steps[k + 1];
        }
        how.m_pickup = pickup && k == 0;
        heads += u == 'H' ? 1 : 0;
        how.m_adorn = adorn && u == 'H' && heads > 1;
        writeUnit( score, at.m_plan, rows, *unit, how, rng );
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

int leadChordTone( const LeadPlan &plan, double beat, int pitch, int before )
{
    const Ground g = groundAt( plan, beat );
    return nearestPitch( pitch, pitch >= before, plan,
                         [&]( int p ) { return g.m_chord[pitchClass( p - g.m_root )] && p != before; } );
}

void writeStatement( Score &score, const LeadPlan &plan, double from, double to, Rng &rng )
{
    LeadTheme own;
    if ( plan.m_theme == nullptr ) own = drawTheme( plan.m_scale, plan.m_intensity, rng );
    const LeadTheme &theme = plan.m_theme != nullptr ? *plan.m_theme : own;
    const double     t = std::ceil( from / BeatsPerBar - 1e-9 ) * BeatsPerBar;
    if ( t + 4.0 * BeatsPerBar > to + 1e-6 ) return;
    const RowsUnder     rows( score, t, to );
    std::vector<Played> played;
    writePhrase( score, placeOf( theme, plan ), rows, theme, Phrases[0], t, to, 0,
                 std::min( 6.0, to - t - 3.0 * BeatsPerBar ), false, false, played, rng );
}

void writeLead( Score &score, const LeadPlan &plan, double from, double to, Rng &rng )
{
    LeadTheme own;
    if ( plan.m_theme == nullptr ) own = drawTheme( plan.m_scale, plan.m_intensity, rng );
    const LeadTheme &theme = plan.m_theme != nullptr ? *plan.m_theme : own;
    const Place      at = placeOf( theme, plan );
    const RowsUnder  rows( score, from, to );
    constexpr double Two = 2.0 * BeatsPerBar, Least = 4.0 * BeatsPerBar, MostRun = 16.0 * BeatsPerBar;

    double t = std::ceil( from / BeatsPerBar - 1e-9 ) * BeatsPerBar;
    // It comes in with the section or a little after it, as a player waits for the change to stand.
    if ( to - t >= 24.0 * BeatsPerBar )
    {
        const float u = rng.uniform();
        t += u < 0.55f ? 0.0 : Least;
    }
    const double        first = t;
    std::vector<Played> played;
    int    before = -1;       // the phrase before
    double rested = 1e9;      // the beats of rest before the next one
    double run = 0.0;         // the beats since the last rest of two bars
    double lifted = 0.0;      // the beats played an octave up: sixteen bars at most (01.01.2027, a long peak had minutes)
    while ( t + Least <= to + 1e-6 )
    {
        // A passage: one phrase to three, the later ones after a breath or two bars; then the sequence has the word,
        // for longer where the solo is calm.
        const float draw = rng.uniform();
        const auto  arcAt = [&]( double beat )
        {
            // (At the climax it is highest after three quarters and comes down for the end.)
            const auto  x = static_cast<float>( ( beat - from ) / std::max( 1.0, to - from ) );
            const float up = plan.m_lift ? std::min( 1.0f, x / 0.75f ) - std::max( 0.0f, 2.0f * ( x - 0.8f ) ) : x;
            return std::clamp( plan.m_arcFrom + ( plan.m_arcTo - plan.m_arcFrom ) * up, 0.0f, 1.0f );
        };
        const float arc = arcAt( t );
        const int   phrases = 1 + ( draw < 0.4f + 0.35f * arc ? 1 : 0 ) + ( draw < 0.35f * arc ? 1 : 0 );
        const float busy = 0.5f * ( plan.m_intensity + arc );
        const auto  rest = [&]( bool inside )
        {
            const float u = rng.uniform();
            if ( inside ) return u < 0.5f ? 0.0 : Two;
            return u < busy ? 2.0 * Two : ( u < 0.5f + 0.5f * busy ? 3.0 * Two : 4.0 * Two );
        };
        for ( int k = 0; k < phrases && t + Least <= to + 1e-6; ++k )
        {
            const float here = arcAt( t );
            float       w[std::size( Phrases )], total = 0.0f;
            for ( size_t i = 0; i < std::size( Phrases ); ++i )
            {
                const double length = barsOf( Phrases[i] ) * BeatsPerBar;
                w[i] = Phrases[i].m_calm + ( Phrases[i].m_high - Phrases[i].m_calm ) * here;
                if ( t + length > to + 1e-6 || run + length > MostRun + 1e-6 ) w[i] = 0.0f;
                if ( static_cast<int>( i ) == before ) w[i] *= 0.15f;
                // A solo opens with its tune.
                if ( before < 0 && Phrases[i].m_units[0] != 'H' ) w[i] = 0.0f;
                total += w[i];
            }
            if ( total <= 0.0f ) w[0] = total = 1.0f;
            float  x = rng.uniform() * total;
            size_t pick = 0;
            while ( pick + 1 < std::size( Phrases ) && ( x -= w[pick] ) >= 0.0f ) ++pick;
            while ( w[pick] <= 0.0f ) pick = pick > 0 ? pick - 1 : std::size( Phrases ) - 1;
            const PhraseKind &kind = Phrases[pick];
            const double      length = barsOf( kind ) * BeatsPerBar;
            double            pause = rest( k + 1 < phrases );
            if ( run + length + Least > MostRun ) pause = std::max( pause, Two );
            // Every phrase enters on the four bars counted from the first one, with the sequence's own periods: beside
            // them a tune that comes back is not heard as the same.
            pause = first + std::ceil( ( t + length + pause - first ) / Least - 1e-6 ) * Least - t - length;
            // (Nothing comes after it: the last note of the solo stands as long as there is room.)
            const bool   over = t + length + pause + Least > to + 1e-6;
            const double room = over ? std::min( to - t - length + 4.0, 10.0 ) : ( pause > Two ? 7.0 : 4.5 );
            const double drawn = ( over ? 6.0 : 4.0 ) + 3.0 * static_cast<double>( rng.uniform() );
            const double hold = pause < 1.0 && !over ? 3.0 : std::max( 3.0, std::min( room, drawn ) );
            const bool pickup = rested >= Two && t - 1.0 >= from && rng.uniform() < 0.25f + 0.2f * here;
            // The octave above at the climax.
            const int octave =
                at.m_lift && here > 0.72f && before >= 0 && lifted + length <= 16.0 * BeatsPerBar + 1e-6 ? 12 : 0;
            if ( octave != 0 ) lifted += length;
            const bool adorn = here > 0.55f && rng.uniform() < 0.4f;
            writePhrase( score, at, rows, theme, kind, t, to, octave, hold, pickup, adorn, played, rng );
            before = static_cast<int>( pick );
            t += length + pause;
            rested = pause;
            run = pause >= Two ? 0.0 : run + length;
            if ( over ) return;
        }
    }
}

}   // namespace eph
