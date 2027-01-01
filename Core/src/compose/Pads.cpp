/**
 * @file Pads.cpp
 * @brief Held chords with the least movement.
 * @author Rene Weller
 */
#include "eph/compose/Pads.h"
#include "eph/compose/Harmony.h"
#include "eph/Rack.h"
#include <algorithm>
#include <cmath>

namespace eph
{

/**
 * @brief The drone's note over a root, E2 .. E3.
 * @param[in] keyRoot  the key's pitch class
 * @param[in] shift    the root's shift in semitones
 * @return the MIDI note
 */
static int droneNote( int keyRoot, int shift )
{
    int pitch = 45 + ( ( keyRoot - 9 + 12 ) % 12 ) + shift;
    while ( pitch > 52 ) pitch -= 12;
    while ( pitch < 40 ) pitch += 12;
    return pitch;
}

void writeDrone( Score &s, int keyRoot, double from, double to, const std::vector<std::pair<double, int>> *roots )
{
    const std::vector<std::pair<double, int>> &r = roots != nullptr ? *roots : s.m_rootShifts;
    for ( size_t i = 0; i < r.size(); ++i )
    {
        const double b0 = std::max( from, r[i].first );
        const double b1 = std::min( to, i + 1 < r.size() ? r[i + 1].first : to );
        if ( b1 <= b0 + 1.0 ) continue;
        s.m_notes.push_back(
            { b0, b1 - b0 - 0.05, PartE::DRONE, droneNote( keyRoot, r[i].second ), 0.8f, false, false } );
    }
}

/** @brief G#3: under it two notes a semitone or a whole tone apart beat instead of sounding like an interval. */
constexpr int LowSecondsTop = 56;

int writeChords( Score &score, const PadPlan &plan, double from, double to, Rng &rng )
{
    // The span in segments: a new one wherever the root, the chord or the scale changes.
    std::vector<double> seg = { from };
    for ( const auto *list : { &plan.m_shifts, &plan.m_chords, &plan.m_scales } )
        for ( const auto &e : *list )
            if ( e.first > from && e.first < to ) seg.push_back( e.first );
    std::sort( seg.begin(), seg.end() );
    seg.erase( std::unique( seg.begin(), seg.end() ), seg.end() );

    std::vector<int> voices;   // the sounding voicing, low to high
    int              struck = 0;
    for ( size_t i = 0; i < seg.size(); ++i )
    {
        const double s0 = seg[i], s1 = i + 1 < seg.size() ? seg[i + 1] : to;
        const int    shift = rootShiftAt( plan.m_shifts, s0 );
        const int    degree = plan.m_openFifth ? 0 : rootShiftAt( plan.m_chords, s0 );
        const int    scale = plan.m_scales.empty() ? plan.m_scale : rootShiftAt( plan.m_scales, s0 );
        // The chord: on the chord track's degree of the scale on the transposer's root. The transposer moves
        // the whole sequence in parallel -- a row in A minor transposed to E plays in E minor -- so the chord is
        // built the way the rows are, not diatonically in the home key.
        const int        base = plan.m_keyRoot + shift;
        const ChordKindE kind = plan.m_openFifth       ? ChordKindE::FIFTH
                                : plan.m_kinds.empty() ? drawChordKind( scale, degree, plan.m_choir, rng )
                                                       : static_cast<ChordKindE>( rootShiftAt( plan.m_kinds, s0 ) );
        std::vector<int> tones;
        for ( int t : chordTones( scale, degree, kind ) ) tones.push_back( pitchClass( base + t ) );
        // 03.12.2026: the drone holds the centre while the transposer and the chord track move (writeDrone), and a
        // chord tone a semitone or a tritone from it rubbed it for the whole chord -- Db of Bb minor over a C drone,
        // A# of F# major over E, a sus2's D# over E (harmony_check: up to 1.4 s a minute against the bass outside
        // Doom). Such a tone goes; the root stays, so Doom's bII over the centre keeps its edge.
        if ( !plan.m_drone.empty() )
        {
            const int drone = pitchClass( plan.m_keyRoot + rootShiftAt( plan.m_drone, s0 ) );
            for ( size_t a = 1; a < tones.size(); ++a )
            {
                const int iv = pitchClass( tones[a] - drone );
                if ( iv == 1 || iv == 11 || iv == 6 ) tones.erase( tones.begin() + static_cast<std::ptrdiff_t>( a-- ) );
            }
            // 27.12.2026: in the strings' low register there is no room two octaves over the drone, so there the root on
            // its minor second (and its octave) goes too, what else the chord has stays; the rows and the higher pads
            // keep the edge.
            const auto rubs = [&]( int t ) { return pitchClass( t - drone ) == 1; };
            if ( plan.m_high < 60 && !std::all_of( tones.begin(), tones.end(), rubs ) )
                tones.erase( std::remove_if( tones.begin(), tones.end(), rubs ), tones.end() );
        }
        // A doubled tone (the open fifth's octave) only where the register holds two of it.
        for ( size_t a = 1; a < tones.size(); ++a )
        {
            const bool doubled = std::find( tones.begin(), tones.begin() + static_cast<std::ptrdiff_t>( a ),
                                            tones[a] ) != tones.begin() + static_cast<std::ptrdiff_t>( a );
            int        room = 0;
            for ( int p = plan.m_low; p <= plan.m_high; ++p ) room += p % 12 == tones[a] ? 1 : 0;
            if ( doubled && room < 2 ) tones.erase( tones.begin() + static_cast<std::ptrdiff_t>( a-- ) );
        }
        // Voicing with the least movement: every combination of octaves inside the register is tried (a
        // few dozen at most) and the one kept whose voices lie nearest to those of the last chord, with a
        // small pull towards the middle of the register and a penalty for a spread wider than a tenth.
        const int                     mid = ( plan.m_low + plan.m_high ) / 2;
        std::vector<std::vector<int>> options;
        // (The low register is too narrow to keep a ninth or a seventh off its neighbours: every tone but the root may
        // go a fourth over it, for a price.)
        const int over = plan.m_high < 60 ? 5 : 0;
        for ( int pc : tones )
        {
            std::vector<int> o;
            for ( int p = plan.m_low; p <= plan.m_high + ( pc == tones.front() ? 0 : over ); ++p )
                if ( p % 12 == pc ) o.push_back( p );
            if ( !o.empty() ) options.push_back( o );
        }
        std::vector<int> next, pick( options.size(), 0 );
        double           bestCost = 1e30;
        for ( ;; )
        {
            std::vector<int> v;
            for ( size_t t = 0; t < options.size(); ++t ) v.push_back( options[t][static_cast<size_t>( pick[t] )] );
            std::sort( v.begin(), v.end() );
            if ( std::adjacent_find( v.begin(), v.end() ) == v.end() )
            {
                double cost = 0.0, mean = 0.0;
                for ( int x : v )
                {
                    mean += x;
                    if ( x > plan.m_high ) cost += 4.0;
                    if ( !voices.empty() )
                    {
                        int d = 1000;
                        for ( int y : voices ) d = std::min( d, std::abs( x - y ) );
                        cost += d;
                    }
                }
                mean /= static_cast<double>( v.size() );
                cost += 0.15 * std::fabs( mean - mid ) + ( v.back() - v.front() > 16 ? 4.0 : 0.0 );
                // 03.12.2026: no two neighbouring voices a semitone apart. The least movement laid a minor chord's
                // ninth beside its third (A4 B4 C5 E5) -- a cluster that rubbed for the whole chord (harmony_check:
                // 2 to 4 s a minute in five of eight pieces). The chord keeps its ninth, an octave away from the third.
                for ( size_t k = 1; k < v.size(); ++k )
                    if ( v[k] - v[k - 1] == 1 ) cost += 12.0;
                // 27.12.2026: under C3 a third is mud; the chord opens to the root, the fifth and the tenth there.
                // (Up to E3 as well, and over the drone, 01.01.2027: in D, where the drone is D3, the third stood on it.)
                for ( size_t k = 1; k < v.size(); ++k )
                    if ( v[k - 1] < 52 && v[k] - v[k - 1] < 5 ) cost += 6.0;
                if ( !plan.m_drone.empty() )
                    for ( int x : v )
                    {
                        const int held = droneNote( plan.m_keyRoot, rootShiftAt( plan.m_drone, s0 ) );
                        if ( std::min( x, held ) < 52 && ( std::abs( x - held ) == 3 || std::abs( x - held ) == 4 ) ) cost += 6.0;
                    }
                // 28.12.2026: nor a whole tone under G#3, where it beats: between two voices, or beside the drone or its
                // octave partial.
                for ( size_t k = 1; k < v.size(); ++k )
                    if ( v[k] < LowSecondsTop && v[k] - v[k - 1] == 2 ) cost += 12.0;
                if ( !plan.m_drone.empty() )
                    for ( int x : v )
                    {
                        const int d = std::abs( x - droneNote( plan.m_keyRoot, rootShiftAt( plan.m_drone, s0 ) ) );
                        if ( x < LowSecondsTop && ( d == 1 || d == 2 ) ) cost += 12.0;
                        if ( x < LowSecondsTop && d >= 10 && d <= 14 && d != 12 ) cost += 3.0;
                    }
                // 26.12.2026, since the strings went down: a root on bII (Doom's) an octave further from the drone than
                // a minor ninth, where the register has room for it.
                if ( !plan.m_drone.empty() )
                    for ( int x : v )
                    {
                        const int d = x - droneNote( plan.m_keyRoot, rootShiftAt( plan.m_drone, s0 ) );
                        if ( d == 1 || d == -1 || d == 11 || d == 13 ) cost += 12.0;
                    }
                if ( cost < bestCost )
                {
                    bestCost = cost;
                    next = v;
                }
            }
            size_t t = 0;
            while ( t < pick.size() && ++pick[t] == static_cast<int>( options[t].size() ) ) pick[t++] = 0;
            if ( t == pick.size() ) break;
        }
        voices = next;
        // Strike, and strike again before the tape runs out.
        for ( double t = s0; t < s1 - 0.25; )
        {
            const double maxBeats = plan.m_restrikeSeconds * score.m_tempo.bpmAt( t ) / 60.0;
            const double end = std::min( s1, t + maxBeats );
            for ( size_t v = 0; v < voices.size(); ++v )
            {
                NoteEvent e;
                e.m_part = plan.m_part;
                e.m_beat = t + 0.02 * static_cast<double>( rng.uniform() );   // fingers, a few ms apart
                e.m_length = std::max( 0.25, end - e.m_beat - 0.05 );
                e.m_pitch = voices[v];
                e.m_velocity = 0.7f + 0.1f * rng.uniform();
                score.m_notes.push_back( e );
            }
            ++struck;
            t = end;
        }
    }
    return struck;
}

}   // namespace eph
