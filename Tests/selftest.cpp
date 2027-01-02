/**
 * @file selftest.cpp
 * @brief eph_selftest: every building block measured against an independently derived value.
 *
 * Sections are registered in the table at the bottom; `eph_selftest --list` prints their names (ctest
 * registers one test per name) and `--only a,b` runs the named ones. Only checks that protect
 * something real belong here (the user's rule, 24.09.2026): no test of what cannot break.
 * @author Rene Weller
 */
#include "PresetPool.h"
#include "eph/Clock.h"
#include "eph/compose/Composer.h"
#include "eph/Engine.h"
#include "eph/Loudness.h"
#include "eph/Leveler.h"
#include "eph/FactorySets.h"
#include "eph/Presets.h"
#include "eph/Cue.h"
#include "eph/NoteSheet.h"
#include "eph/fx/Plate.h"
#include "eph/fx/Shifter.h"
#include "eph/synth/Atmos.h"
#include "eph/synth/Drums.h"
#include "eph/synth/Modulation.h"
#include "eph/synth/Vco.h"
#include "eph/synth/VoiceKernel.h"
#include "eph/synth/Wavetable.h"
#include "eph/synth/StringMachine.h"
#include "eph/fx/Bbd.h"
#if defined( _WIN32 )
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
using socklen_t = int;
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <sys/time.h>
  #include <unistd.h>
#endif
#include "eph/compose/Form.h"
#include "eph/compose/GestureEngine.h"
#include "eph/compose/Harmony.h"
#include "eph/compose/Lead.h"
#include "eph/Midi.h"
#include "eph/NoteTap.h"
#include "eph/Fft.h"
#include "eph/synth/ModVoice.h"
#include "eph/compose/Pads.h"
#include "eph/Params.h"
#include "eph/synth/Filters.h"
#include "eph/synth/Wavetable.h"
#include "eph/synth/PadLayer.h"
#include "eph/synth/Poly.h"
#include "eph/Rack.h"
#include "eph/Score.h"
#include "eph/SetFile.h"
#include "eph/Study.h"
#include "eph/fx/TapeEcho.h"
#include "eph/synth/TapeKeys.h"
#include "eph/synth/Guitar.h"
#include "TestSupport.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <complex>
#include <cstdio>
#include <cstring>
#include <functional>
#include <sstream>
#include <string>
#include <set>
#include <thread>
#include <vector>

using namespace eph;
using namespace ephtest;

namespace
{

/**
 * @brief Knob @p id where piece @p s begins: its setting on the knob (Score::knobs, 26.09.2026), else the knob in @p p.
 * @param[in] p   the parameters
 * @param[in] s   the piece
 * @param[in] id  the knob
 * @return the knob's value where the piece begins
 */
float knobAt( const ParamStore &p, const Score &s, int id )
{
    float v = p.get( id );
    for ( const KnobSet &k : s.m_knobs )
        if ( k.m_param == id && k.m_beat <= 1e-9 ) v = k.m_value;
    return v;
}

/**
 * The tempo map converts beats to seconds in closed form. Measured against a numerical integral of
 * 60/bpm over a ramp that spans a whole 20-minute piece, the way a piece that speeds up from its
 * atmosphere into its sequence would: the two must agree, and beatAt must invert secondsAt.
 */
void testTempoMap()
{
    section( "tempo map against numerical integration" );
    TempoMap m;
    m.add( 0.0, 96.0, true );
    m.add( 1200.0, 128.0, false );
    m.add( 1600.0, 110.0, false );
    double       integral = 0.0, maxErr = 0.0, maxInv = 0.0;
    const int    steps = 400000;
    const double end = 2000.0, h = end / steps;
    for ( int i = 0; i < steps; ++i )
    {
        const double b0 = i * h;
        // Simpson over one step; the tempo is continuous inside each step except at 1600 (held segment).
        const double f0 = 60.0 / m.bpmAt( b0 ), f1 = 60.0 / m.bpmAt( b0 + 0.5 * h ),
                     f2 = 60.0 / m.bpmAt( b0 + h - 1e-12 );
        integral += h / 6.0 * ( f0 + 4.0 * f1 + f2 );
        if ( ( i + 1 ) % 1000 == 0 )
        {
            const double b = b0 + h;
            maxErr = std::max( maxErr, std::fabs( m.secondsAt( b ) - integral ) );
            maxInv = std::max( maxInv, std::fabs( m.beatAt( m.secondsAt( b ) ) - b ) );
        }
    }
    check( maxErr < 1e-6, "secondsAt equals the integral of 60/bpm",
           fmt( "max error %.3g s over %.0f s", maxErr, integral ) );
    check( maxInv < 1e-9, "beatAt inverts secondsAt", fmt( "max error %.3g beats", maxInv ) );
}

/**
 * Gestures are the melody of this music (PLAN 6.4), so their curves are checked for the properties
 * the ear relies on: they start and end where they say, the minimum-jerk path is monotonic and
 * starts and ends at rest, and a knob keeps the value the last gesture left it at.
 */
void testGestures()
{
    section( "gesture curves" );
    // Minimum jerk: x(0)=0, x(1)=1, x(1/2)=1/2, monotonic, and velocity zero at both ends.
    bool   mono = true;
    double prev = -1.0;
    for ( int i = 0; i <= 1000; ++i )
    {
        const double x = gestureShape( GestureShapeE::MINIMUM_JERK, i / 1000.0 );
        if ( x < prev ) mono = false;
        prev = x;
    }
    const double v0 = gestureShape( GestureShapeE::MINIMUM_JERK, 1e-4 ) / 1e-4;
    const double v1 = ( 1.0 - gestureShape( GestureShapeE::MINIMUM_JERK, 1.0 - 1e-4 ) ) / 1e-4;
    check( mono && gestureShape( GestureShapeE::MINIMUM_JERK, 0.5 ) == 0.5, "minimum jerk monotonic and symmetric",
           "" );
    check( v0 < 1e-6 && v1 < 1e-6, "minimum jerk starts and ends at rest", fmt( "end speeds %.2g, %.2g", v0, v1 ) );
    // Peak speed of the minimum-jerk profile is 15/8 of the mean speed (Flash and Hogan 1985).
    const double vPeak = ( gestureShape( GestureShapeE::MINIMUM_JERK, 0.5 + 1e-5 ) -
                           gestureShape( GestureShapeE::MINIMUM_JERK, 0.5 - 1e-5 ) ) /
                         2e-5;
    check( std::fabs( vPeak - 1.875 ) < 1e-6, "peak speed 15/8 of the mean", fmt( "%.6f", vPeak ) );

    Score s;
    s.clear( 120.0 );
    s.m_gestures.push_back( { 7, 16.0, 32.0, 0.0f, 0.6f, GestureShapeE::MINIMUM_JERK, 0 } );
    s.m_gestures.push_back( { 7, 80.0, 8.0, 0.6f, -0.2f, GestureShapeE::LINEAR, 1 } );
    s.m_gestures.push_back( { 3, 0.0, 4.0, 0.0f, 1.0f, GestureShapeE::LINEAR, 0 } );
    s.sort();
    check( s.gestureOffset( 7, 0.0 ) == 0.0f, "no offset before the first gesture", "" );
    check( s.gestureOffset( 7, 32.0 ) == 0.3f, "half way through a symmetric gesture",
           fmt( "%.6f", static_cast<double>( s.gestureOffset( 7, 32.0 ) ) ) );
    check( s.gestureOffset( 7, 60.0 ) == 0.6f, "the knob stays where the hand let go", "" );
    check( std::fabs( s.gestureOffset( 7, 84.0 ) - 0.2f ) < 1e-6f, "the next gesture takes over",
           fmt( "%.6f", static_cast<double>( s.gestureOffset( 7, 84.0 ) ) ) );
    check( s.gestureOffset( 3, 100.0 ) == 1.0f, "another knob is independent", "" );
}

/** Presets and `.ephset` files are the parameter text form; it has to come back exactly. */
void testParams()
{
    section( "parameter text form" );
    ParamStore  a, b;
    std::string err;
    const bool  ok = a.parseText( "compose.key=F# compose.scale=Harmonic Minor row3.active=on row3.length=13\n"
                                  "row5.mutation=0.37; master.level=-3.25 # comment",
                                  &err );
    check( ok, "assignments parse", err );
    check( a.getInt( a.find( "compose.scale" ) ) == 3, "a choice name with a space",
           a.format( a.find( "compose.scale" ) ) );
    b.parseText( a.toText( true ) );
    bool same = true;
    for ( int i = 0; i < a.count(); ++i ) same = same && a.get( i ) == b.get( i );
    check( same, "toText round-trips every value", "" );
    check( a.id( ModuleE::ROW, 2, row::LENGTH ) == a.find( "row3.length" ), "ids and keys agree", "" );
    check( !a.parseText( "row9.length=3" ), "an unknown key is refused", "" );
}

/** The MIDI file must hold the tempo map so that every beat lands where the audio has it. */
void testMidiTempo()
{
    section( "MIDI tempo map in time with the render" );
    Score s;
    s.clear( 100.0 );
    s.m_tempo.add( 0.0, 100.0, true );
    s.m_tempo.add( 64.0, 124.0, false );
    s.m_lengthBeats = 96.0;
    const std::vector<uint8_t> f = encodeMidi( s );
    // Walk the conductor track's tempo events and integrate the file's own time per beat.
    size_t  i = 14 + 8;   // header chunk, then the first track's header
    double  tickUs = 0.0, fileSec = 0.0;
    int64_t tick = 0, lastTick = 0;
    double  maxErr = 0.0;
    int     tempos = 0;
    while ( i + 3 < f.size() )
    {
        uint32_t d = 0;
        while ( f[i] & 0x80 ) d = ( d << 7 ) | ( f[i++] & 0x7F );
        d = ( d << 7 ) | f[i++];
        tick += d;
        if ( f[i] != 0xFF ) break;
        const uint8_t type = f[i + 1];
        const uint8_t len = f[i + 2];
        if ( type == 0x2F ) break;
        fileSec += static_cast<double>( tick - lastTick ) * tickUs * 1e-6;
        lastTick = tick;
        if ( type == 0x51 )
        {
            const uint32_t us =
                ( static_cast<uint32_t>( f[i + 3] ) << 16 ) | ( static_cast<uint32_t>( f[i + 4] ) << 8 ) | f[i + 5];
            tickUs = us / static_cast<double>( MidiPpq );
            ++tempos;
            const double beat = static_cast<double>( tick ) / MidiPpq;
            maxErr = std::max( maxErr, std::fabs( fileSec - s.m_tempo.secondsAt( beat ) ) );
        }
        i += 3 + len;
    }
    check( tempos == 65, "one tempo event per beat of the ramp, one after", fmt( "%d events", tempos ) );
    check( maxErr < 64e-6, "every beat within a microsecond per beat of the render", fmt( "max %.3g s", maxErr ) );
}

/**
 * The rack (PLAN 5.1): a transposition lands on the first step at or after its beat and never inside a
 * note; the same seed plays the same notes; a mutation chance of one changes exactly one step per
 * cycle and never silences step 0.
 */
void testRack()
{
    section( "sequencer rack" );
    ParamStore p;
    p.parseText( "row1.active=1 row1.length=16 row1.division=1/16 row1.mutation=0 row2.length=13 row2.division=1/16" );
    auto play = [&]( uint64_t seed, float mutation, Score &s )
    {
        p.set( p.find( "row1.mutation" ), mutation );
        s.clear( 120.0 );
        s.m_lengthBeats = 64.0;
        s.m_rack.push_back( { 10.1, 0, RackOpE::TRANSPOSE, 5 } );
        s.m_rack.push_back( { 0.0, 1, RackOpE::START, 0 } );
        Rack r;
        r.setup( p, seed );
        r.generate( 0, RowRoleE::BASS );
        r.generate( 1, RowRoleE::COUNTER );
        s.sort();
        r.run( s, 32.0 );   // in two runs, as the composer's lookahead would
        s.sort();
        r.run( s, 64.0 );
        s.sort();
        return r.mutations( 0 );
    };
    Score a, b, c;
    play( 3, 0.0f, a );
    play( 3, 0.0f, b );
    bool same = a.m_notes.size() == b.m_notes.size();
    for ( size_t i = 0; same && i < a.m_notes.size(); ++i )
        same = a.m_notes[i].m_beat == b.m_notes[i].m_beat && a.m_notes[i].m_pitch == b.m_notes[i].m_pitch &&
               a.m_notes[i].m_part == b.m_notes[i].m_part;
    check( same && !a.m_notes.empty(), "same seed, same notes", fmt( "%zu notes", a.m_notes.size() ) );
    play( 4, 0.0f, c );
    bool differ = c.m_notes.size() != a.m_notes.size();
    for ( size_t i = 0; !differ && i < a.m_notes.size(); ++i ) differ = a.m_notes[i].m_pitch != c.m_notes[i].m_pitch;
    check( differ, "another seed, another row", "" );

    // Transposition at 10.1 beats: the first transposed step of row 1 is the one at 10.25.
    int wrong = 0;
    for ( const NoteEvent &n : a.m_notes )
    {
        if ( n.m_part != PartE::ROW1 ) continue;
        // Row 1 is a bass row: its pitches are the root 33 plus scale steps and octaves; transposed by 5.
        const bool transposed = ( ( n.m_pitch - 33 - 5 ) % 12 == 0 ) || n.m_beat >= 10.25;
        if ( n.m_beat < 10.25 && transposed && ( n.m_pitch - 33 ) % 12 != 0 && ( n.m_pitch - 38 ) % 12 == 0 ) ++wrong;
        if ( n.m_beat < 10.1 && n.m_beat + n.m_length > 10.1 && n.m_beat + n.m_length > 10.25 )
            ++wrong;   // a note across the change
    }
    check( wrong == 0, "transposition only at step boundaries", fmt( "%d notes wrong", wrong ) );

    Score     m;
    const int mutations = play( 3, 1.0f, m );
    // Row 1 runs 64 beats = 16 bars: one 16-bar block, so a chance of one mutates once, at its end.
    check( mutations == 1, "one mutation per 16-bar block at chance 1", fmt( "%d mutations", mutations ) );
    int silentDownbeats = 0;
    for ( double beat = 0.0; beat < 64.0; beat += 4.0 )
    {
        bool found = false;
        for ( const NoteEvent &n : m.m_notes ) found = found || ( n.m_part == PartE::ROW1 && n.m_beat == beat );
        if ( !found ) ++silentDownbeats;
    }
    check( silentDownbeats == 0, "step 0 of the row always sounds", fmt( "%d silent", silentDownbeats ) );
    check( conjunctionSteps( 16, 13 ) == 208, "sixteen against thirteen meet after 208 steps", "" );
}

/**
 * The transposer row (PLAN 5.1): every note of a note row is shifted by the root of the transposer step
 * that sounds at its beat -- from the downbeat of the bar on, never a step late -- and the progression
 * starts and ends on the tonic.
 */
void testTransposer()
{
    section( "transposer row" );
    auto play = []( bool transposer, std::vector<int> *roots )
    {
        ParamStore p;
        p.parseText( "compose.style=Melodic row1.active=1 row1.length=16 row1.division=1/16 "
                     "row3.length=8 row3.division=1 Bar row3.mode=Transposer" );
        p.set( p.find( "row3.active" ), transposer ? 1.0f : 0.0f );
        Score s;
        s.clear( 120.0 );
        Rack r;
        r.setup( p, 11 );
        r.generate( 0, RowRoleE::BASS );
        r.generate( 2, RowRoleE::TRANSPOSER );
        if ( roots != nullptr )
            for ( int i = 0; i < 8; ++i ) roots->push_back( r.steps( 2 )[i].m_degree );
        r.run( s, 64.0 );
        s.sort();
        return s;
    };
    std::vector<int> roots;
    const Score      plain = play( false, nullptr ), moved = play( true, &roots );
    int              wrong = 0, moves = 0;
    for ( size_t i = 0; i < plain.m_notes.size() && i < moved.m_notes.size(); ++i )
    {
        const int bar = static_cast<int>( plain.m_notes[i].m_beat / 4.0 );
        if ( moved.m_notes[i].m_pitch - plain.m_notes[i].m_pitch != roots[static_cast<size_t>( bar % 8 )] ) ++wrong;
        moves += roots[static_cast<size_t>( bar % 8 )] != 0 ? 1 : 0;
    }
    check( plain.m_notes.size() == moved.m_notes.size() && wrong == 0, "each note in the root of its bar",
           fmt( "%d of %zu wrong", wrong, plain.m_notes.size() ) );
    check( moves > 0 && roots.front() == 0 && roots.back() == 0, "the progression moves and comes home",
           fmt( "roots %d %d %d %d %d %d %d %d", roots[0], roots[1], roots[2], roots[3], roots[4], roots[5], roots[6],
                roots[7] ) );
}

/**
 * The hands (PLAN 6.4): never more than two movements at once, never a jump (every movement starts where
 * the knob was left), every target inside the knob's range, and the rate the defaults are calibrated to
 * (GestureEngine.h: the references move about five times a minute).
 */
void testHands()
{
    section( "the player's hands" );
    Score s;
    s.clear( 118.0 );
    std::vector<HandKnob> knobs;
    for ( int k = 0; k < 5; ++k )
    {
        HandKnob h;
        h.m_param = 100 + k;
        h.m_low = -0.3f;
        h.m_high = 0.35f;
        h.m_atRest = -0.2f;
        h.m_atPeak = 0.25f;
        h.m_throws = k == 4;
        knobs.push_back( h );
    }
    Rng rng;
    rng.seed( 21 );
    const double end = 118.0 * 10.0;   // ten minutes
    playHands( s, knobs, HandStyle{}, [&]( double b ) { return static_cast<float>( b / end ); }, 0.0, end, rng );
    s.sort();
    // Concurrency: sweep over starts and ends of the movements (steps of zero length excluded).
    std::vector<std::pair<double, int>> edges;
    int                                 moves = 0;
    for ( const Gesture &g : s.m_gestures )
    {
        if ( g.m_length <= 0.0 ) continue;
        edges.push_back( { g.m_beat, 1 } );
        edges.push_back( { g.m_beat + g.m_length, -1 } );
        ++moves;
    }
    std::sort( edges.begin(), edges.end() );   // ends (-1) before starts (+1) at equal beats
    int live = 0, most = 0;
    for ( const auto &e : edges )
    {
        live += e.second;
        most = std::max( most, live );
    }
    check( most <= 2, "never more than two hands", fmt( "%d at once", most ) );
    int jumps = 0, outside = 0;
    for ( const HandKnob &k : knobs )
    {
        float last = 0.0f;
        bool  first = true;
        for ( const Gesture &g : s.m_gestures )
        {
            if ( g.m_param != k.m_param ) continue;
            if ( !first && std::fabs( g.m_from - last ) > 1e-6f ) ++jumps;
            if ( g.m_to < k.m_low - 1e-6f || g.m_to > k.m_high + 1e-6f ) ++outside;
            last = g.m_to;
            first = false;
        }
    }
    check( jumps == 0, "every movement starts where the knob was left", fmt( "%d jumps", jumps ) );
    check( outside == 0, "every target inside the knob's range", fmt( "%d outside", outside ) );
    const double perMinute = moves / 10.0;
    check( perMinute > 3.5 && perMinute < 6.5, "4 to 6 movements a minute (references: about 5)",
           fmt( "%.1f per minute", perMinute ) );
    // A planned run over a knob the hands were on (23.12.2026): its legs alone in its stretch, and no jump into it, in it
    // or out of it.
    playRun( s, knobs[1].m_param, 400.0, { { 128.0, 0.3f }, { 32.0, 0.25f } } );
    s.sort();
    int   within = 0, seams = 0;
    float at = 0.0f;
    bool  first = true;
    for ( const Gesture &g : s.m_gestures )
    {
        if ( g.m_param != knobs[1].m_param ) continue;
        within += g.m_beat >= 400.0 && g.m_beat < 560.0;
        seams += !first && std::fabs( g.m_from - at ) > 1e-6f;
        at = g.m_to;
        first = false;
    }
    check( within == 2 && seams == 0 && std::fabs( s.gestureOffset( knobs[1].m_param, 528.0 ) - 0.3f ) < 1e-5f &&
               std::fabs( s.gestureOffset( knobs[1].m_param, 560.0 ) - 0.25f ) < 1e-5f,
           "a planned run has its stretch of the knob to itself, without a jump",
           fmt( "%d movements in it, %d jumps", within, seams ) );
}

/**
 * The lead (Lead.h): every note in the scale of the root sounding at its beat, inside the register,
 * one note at a time except the glides from below, and phrases with rests between them.
 */
void testLead()
{
    section( "lead phrases" );
    LeadPlan lp;
    lp.m_keyRoot = 9;
    lp.m_scale = 3;   // harmonic minor: the glide from a whole tone below is not always in the scale
    lp.m_low = 64;
    lp.m_high = 86;
    lp.m_intensity = 0.6f;
    lp.m_shifts = { { 0.0, 0 }, { 64.0, -4 }, { 128.0, -2 }, { 192.0, 0 } };
    Score s;
    s.clear( 118.0 );
    Rng rng;
    rng.seed( 5 );
    writeLead( s, lp, 0.0, 256.0, rng );
    s.sort();
    int    outOfScale = 0, outOfRange = 0, overlaps = 0, phrases = 0;
    double lastEnd = -100.0;
    for ( size_t i = 0; i < s.m_notes.size(); ++i )
    {
        const NoteEvent &n = s.m_notes[i];
        int              shift = 0;
        for ( const auto &e : lp.m_shifts )
            if ( e.first <= n.m_beat ) shift = e.second;
        if ( !inScale( n.m_pitch, ( ( lp.m_keyRoot + shift ) % 12 + 12 ) % 12, lp.m_scale ) ) ++outOfScale;
        if ( n.m_pitch < lp.m_low - 7 || n.m_pitch > lp.m_high ) ++outOfRange;
        if ( i > 0 && n.m_beat < lastEnd - 1e-9 && !s.m_notes[i - 1].m_slide ) ++overlaps;
        if ( n.m_beat - lastEnd >= BeatsPerBar - 1e-9 ) ++phrases;
        lastEnd = n.m_beat + n.m_length;
    }
    check( !s.m_notes.empty() && outOfScale == 0, "every note in the scale of its root",
           fmt( "%d of %zu out", outOfScale, s.m_notes.size() ) );
    check( outOfRange == 0, "every note inside the register or at most a fifth under it",
           fmt( "%d outside", outOfRange ) );
    check( overlaps == 0, "one note at a time, except a glide", fmt( "%d overlaps", overlaps ) );
    check( phrases >= 4, "phrases with rests of a bar or more between them", fmt( "%d phrases in 64 bars", phrases ) );
}

/**
 * The tape keyboard's machine (TapeKeys.h): a held key falls silent when its tape ends, however long it
 * is held; it sounds before that; and the capstan slows with every key pressed.
 */
void testTapeKeys()
{
    section( "tape keyboard" );
    TapeKeys t;
    t.prepare( 48000.0, 3 );
    TapeSettings s;
    s.m_age = 0.0f;   // no hiss, so silence is silence
    t.set( s );
    t.noteOn( 57, 0.8f, 1 );
    std::vector<float> out( 48000 * 10 );
    for ( size_t i = 0; i < out.size(); i += 32 ) t.process( out.data() + i, 32 );
    auto energy = [&]( double a, double b )
    {
        double e = 0.0;
        for ( size_t i = static_cast<size_t>( a * 48000 ); i < static_cast<size_t>( b * 48000 ); ++i )
            e += static_cast<double>( out[i] ) * out[i];
        return e;
    };
    const double sounding = energy( 2.0, 3.0 ), after = energy( 8.2, 9.2 );
    check( sounding > 1.0, "a pressed key sounds", fmt( "%.1f", sounding ) );
    check( after < sounding * 1e-6, "silent after the tape ends, key still held",
           fmt( "%.1f dB below", 10.0 * std::log10( sounding / std::max( after, 1e-30 ) ) ) );
    check( !t.active(), "the key is free again", "" );
    s.m_sagCents = 1.5f;
    t.set( s );
    check( t.speedFor( 1 ) == 1.0 && t.speedFor( 3 ) < 1.0 && t.speedFor( 6 ) < t.speedFor( 3 ),
           "the capstan slows with every key",
           fmt( "%.2f and %.2f cents at 3 and 6 keys", 1200.0 * std::log2( t.speedFor( 3 ) ),
                1200.0 * std::log2( t.speedFor( 6 ) ) ) );
}

/**
 * The chords (Pads.h): every tone in the scale built on the root sounding at its beat, no chord longer
 * than a tape can hold, and the voices moving little from chord to chord.
 */
void testChords()
{
    section( "held chords" );
    PadPlan pp;
    pp.m_keyRoot = 9;
    pp.m_scale = 0;
    pp.m_shifts = { { 0.0, 0 }, { 32.0, -4 }, { 64.0, -2 }, { 96.0, 3 }, { 128.0, 0 } };
    Score s;
    s.clear( 118.0 );
    Rng rng;
    rng.seed( 8 );
    const int chords = writeChords( s, pp, 0.0, 160.0, rng );
    s.sort();
    int    outside = 0;
    double longest = 0.0;
    for ( const NoteEvent &n : s.m_notes )
    {
        int shift = 0;
        for ( const auto &e : pp.m_shifts )
            if ( e.first <= n.m_beat ) shift = e.second;
        if ( !inScale( n.m_pitch, ( ( pp.m_keyRoot + shift ) % 12 + 12 ) % 12, pp.m_scale ) ) ++outside;
        longest = std::max( longest, s.m_tempo.secondsAt( n.m_beat + n.m_length ) - s.m_tempo.secondsAt( n.m_beat ) );
    }
    // Movement: the mean distance of each chord's lowest voice from the one before.
    // A chord is the notes struck within a tenth of a beat of its first (the fingers are a few ms apart).
    std::vector<int> lows;
    double           chordStart = -1.0;
    for ( const NoteEvent &n : s.m_notes )
    {
        if ( n.m_beat - chordStart > 0.1 )
        {
            lows.push_back( n.m_pitch );
            chordStart = n.m_beat;
        }
        else
            lows.back() = std::min( lows.back(), n.m_pitch );
    }
    double move = 0.0;
    for ( size_t i = 1; i < lows.size(); ++i ) move += std::abs( lows[i] - lows[i - 1] );
    move /= std::max<size_t>( 1, lows.size() - 1 );
    check( chords >= 5 && outside == 0, "every tone in the scale of its root",
           fmt( "%d chords, %d tones outside", chords, outside ) );
    check( longest < TapeSeconds - 0.5, "no chord held longer than a tape", fmt( "longest %.2f s", longest ) );
    check( move <= 3.0, "the lowest voice moves little", fmt( "%.1f semitones on average", move ) );
}

/**
 * The form (Form.h) for every style and a handful of seeds: sections follow each other without gap or
 * overlap, the piece opens with the atmosphere and closes with the coda, every phase has an entry, a
 * build and a peak, phases are joined by bridges, no section is shorter than its floor.
 */
void testForm()
{
    section( "form grammar" );
    int         bad = 0, pieces = 0;
    std::string why;
    for ( int st = 0; st < static_cast<int>( StyleE::COUNT ); ++st )
    {
        for ( uint64_t seed = 1; seed <= 6; ++seed )
        {
            Rng rng;
            rng.seed( seed );
            const PieceForm f = drawForm( styleProfile( static_cast<StyleE>( st ) ), 14.0, 110.0, rng );
            ++pieces;
            double at = 0.0;
            int    entries = 0, peaks = 0, bridges = 0;
            bool   ok =
                f.m_sections.front().m_type == SectionTypeE::ATMO && f.m_sections.back().m_type == SectionTypeE::CODA;
            for ( const Section &s : f.m_sections )
            {
                ok = ok && std::fabs( s.m_beat - at ) < 1e-9 && s.m_length >= 4 * BeatsPerBar - 1e-9;
                if ( ( s.m_type == SectionTypeE::PEAK || s.m_type == SectionTypeE::LEAD ) &&
                     s.m_length < 8 * BeatsPerBar )
                    ok = false;
                at = s.m_beat + s.m_length;
                entries += s.m_type == SectionTypeE::ENTRY;
                peaks += s.m_type == SectionTypeE::PEAK;
                bridges += s.m_type == SectionTypeE::BRIDGE;
            }
            const int phases = static_cast<int>( f.m_phaseBpm.size() );
            ok = ok && std::fabs( at - f.m_lengthBeats ) < 1e-9 && entries == phases && peaks == phases &&
                 bridges == phases - 1;
            if ( !ok )
            {
                ++bad;
                if ( why.empty() ) why = fmt( "style %d seed %llu", st, static_cast<unsigned long long>( seed ) );
            }
        }
    }
    check( bad == 0, "every form follows the grammar", fmt( "%d of %d bad %s", bad, pieces, why.c_str() ) );

    // The courses (01.01.2027): every style takes at least four of them, as its weights have it; the sequence enters at
    // many places; an afterglow lies between the last peak and the coda, and an early lead comes back at the peak.
    int         least = Courses, strays = 0, misplaced = 0, glows = 0, early = 0;
    double      soonest = 1.0, latest = 0.0;
    std::string text;
    for ( int st = 0; st < static_cast<int>( StyleE::COUNT ); ++st )
    {
        const StyleProfile &prof = styleProfile( static_cast<StyleE>( st ) );
        int                 seen[Courses] = {};
        for ( uint64_t seed = 1; seed <= 200; ++seed )
        {
            Rng rng;
            rng.seed( 7919 * seed );
            const PieceForm f = drawForm( prof, 0.5 * ( prof.m_minutesLow + prof.m_minutesHigh ), 110.0, rng );
            ++seen[static_cast<int>( f.m_course )];
            strays += prof.m_courses[static_cast<size_t>( f.m_course )] <= 0.0f;
            const double enters = f.find( SectionTypeE::ENTRY, 0 )->m_beat / f.m_lengthBeats;
            soonest = std::min( soonest, enters );
            latest = std::max( latest, enters );
            const size_t n = f.m_sections.size();
            if ( const Section *glow = f.afterglow() )
            {
                ++glows;
                misplaced += n < 3 || glow != &f.m_sections[n - 2] || f.m_sections[n - 3].m_type != SectionTypeE::PEAK;
            }
            for ( int ph = 0; ph < static_cast<int>( f.m_phaseBpm.size() ); ++ph )
                early += f.find( SectionTypeE::LEAD, ph ) != nullptr && f.plateau( ph ) == nullptr;
        }
        int kinds = 0;
        for ( int k : seen ) kinds += k > 0;
        least = std::min( least, kinds );
        text += fmt( "%s%d", st ? "/" : "", kinds );
    }
    check( least >= 4 && strays == 0, "every style takes several courses, and only its own",
           fmt( "%s courses, %d others", text.c_str(), strays ) );
    check( soonest < 0.03 && latest > 0.2, "the sequence enters at once in one piece and late in another",
           fmt( "%.0f .. %.0f %% of the piece", 100.0 * soonest, 100.0 * latest ) );
    check( glows > 300 && misplaced == 0 && early > 50, "afterglows before the coda, leads before the peak",
           fmt( "%d afterglows of 1000, %d misplaced, %d early leads", glows, misplaced, early ) );
}

/** Conjunctions as form boundaries (Form.h): builds end where their row meets the bass row, the grammar holds. */
void testConjunctions()
{
    section( "conjunctions as form boundaries" );
    const double              bass = 4.0;
    const std::vector<double> rows = { 13 * 0.25, 7 * 0.5, 9 * 0.25 };   // 13 sixteenths, 7 eighths, 9 sixteenths
    int                       bad = 0, builds = 0, onConjunction = 0, moved = 0;
    for ( int st = 0; st < static_cast<int>( StyleE::COUNT ); ++st )
    {
        for ( uint64_t seed = 1; seed <= 6; ++seed )
        {
            Rng rng;
            rng.seed( seed );
            PieceForm    f = drawForm( styleProfile( static_cast<StyleE>( st ) ), 14.0, 110.0, rng );
            const double length = f.m_lengthBeats;
            moved += snapToConjunctions( f, bass, rows );
            double at = 0.0;
            for ( const Section &sec : f.m_sections )
            {
                if ( std::fabs( sec.m_beat - at ) > 1e-9 || sec.m_length < 4 * BeatsPerBar - 1e-9 ) ++bad;
                if ( std::fmod( sec.m_beat, BeatsPerBar ) > 1e-9 ) ++bad;
                at = sec.m_beat + sec.m_length;
                if ( sec.m_type == SectionTypeE::BUILD && sec.m_index < static_cast<int>( rows.size() ) )
                {
                    ++builds;
                    const double period = sec.m_index == 0   ? 52.0
                                          : sec.m_index == 1 ? 28.0
                                                             : 36.0;   // lcm with the bass
                    const double q = sec.m_length / period;
                    if ( std::fabs( q - std::round( q ) ) < 1e-9 ) ++onConjunction;
                }
            }
            if ( std::fabs( at - length ) > 1e-9 ) ++bad;
        }
    }
    check( bad == 0, "the form stays whole: no gaps, bars, floors, the same length", fmt( "%d problems", bad ) );
    check( onConjunction * 2 > builds, "most builds end on a conjunction of their row with the bass",
           fmt( "%d of %d (%d moved)", onConjunction, builds, moved ) );
}

/** The style morph of a concert (Style.h, morphProfile): the ends exact, the middle between them. */
void testMorph()
{
    section( "style morph" );
    const StyleProfile &a = styleProfile( StyleE::COSMIC );
    const StyleProfile &b = styleProfile( StyleE::MODERN );
    const StyleProfile  m0 = morphProfile( a, b, 0.0f ), m1 = morphProfile( a, b, 1.0f ),
                        mh = morphProfile( a, b, 0.5f );
    const bool          ends = m0.m_bpmLow == a.m_bpmLow && m0.m_hallSeconds == a.m_hallSeconds &&
                               m0.m_peakRows == a.m_peakRows && m1.m_bpmHigh == b.m_bpmHigh &&
                               m1.m_drumsChance == b.m_drumsChance && m1.m_tape == b.m_tape;
    auto between = []( float x, float lo, float hi ) { return x >= std::min( lo, hi ) && x <= std::max( lo, hi ); };
    const bool         middle = between( mh.m_bpmLow, a.m_bpmLow, b.m_bpmLow ) &&
                                between( mh.m_hallSeconds, a.m_hallSeconds, b.m_hallSeconds ) &&
                                between( mh.m_drumsChance, a.m_drumsChance, b.m_drumsChance ) &&
                                mh.m_phasesHigh >= mh.m_phasesLow;
    const StyleProfile flat = arcProfile( a, 0.3f, 0.0f ), high = arcProfile( a, 0.5f, 1.0f ),
                       low = arcProfile( a, -0.5f, 1.0f );
    const bool arc = flat.m_peakRows == a.m_peakRows && flat.m_leadChance == a.m_leadChance &&
                     high.m_peakRows > low.m_peakRows && high.m_leadChance > low.m_leadChance &&
                     high.m_bpmHigh > low.m_bpmHigh && concertArc( 0.0f ) < 0.01f && concertArc( 1.0f ) < 0.01f &&
                     concertArc( 0.6f ) > 0.99f;
    check( arc, "the concert's arc: nothing at strength 0, denser at the height than at the ends, its peak at 60 %",
           fmt( "rows %d / %d, lead %.2f / %.2f", low.m_peakRows, high.m_peakRows,
                static_cast<double>( low.m_leadChance ), static_cast<double>( high.m_leadChance ) ) );
    // The user's own style: Cosmic plays three rows at the peak; the custom style with six, once it is switched on.
    auto rowsStarted = []( const char *set )
    {
        ParamStore q;
        q.parseText( set );
        const Score sc = composePiece( q, 9, 8.0 );
        bool        started[Rows] = {};
        for ( const RackEvent &e : sc.m_rack )
            if ( e.m_op == RackOpE::START && e.m_row >= 0 && e.m_row < Rows ) started[e.m_row] = true;
        int n = 0;
        for ( bool b : started ) n += b;
        return n;
    };
    const int plain = rowsStarted( "compose.style=Cosmic custom.peak_rows=6" ),
              own = rowsStarted( "compose.style=Cosmic custom.use=1 custom.peak_rows=6" );
    check( own > plain, "the custom style is used when it is switched on",
           fmt( "rows started: %d off, %d on", plain, own ) );
    check( ends && middle, "the ends are the two profiles, the middle lies between them",
           fmt( "bpm %.0f-%.0f / %.0f-%.0f / %.0f-%.0f", static_cast<double>( m0.m_bpmLow ),
                static_cast<double>( m0.m_bpmHigh ), static_cast<double>( mh.m_bpmLow ),
                static_cast<double>( mh.m_bpmHigh ), static_cast<double>( m1.m_bpmLow ),
                static_cast<double>( m1.m_bpmHigh ) ) );
}

/**
 * The composer (Composer.h): the same seed writes the same piece; a piece is as long as asked (to the
 * bar rounding); every note of the rows, the lead, the chords and the drone is in the scale of the root
 * sounding at its beat; the hands never exceed two; a concert moves through keys.
 */
void testComposer()
{
    section( "composer" );
    ParamStore p;
    p.parseText( "compose.style=Melodic compose.scale=Aeolian" );
    const Score a = composePiece( p, 77, 10.0 ), b = composePiece( p, 77, 10.0 );
    bool        same = a.m_notes.size() == b.m_notes.size() && a.m_gestures.size() == b.m_gestures.size();
    for ( size_t i = 0; same && i < a.m_notes.size(); ++i )
        same = a.m_notes[i].m_beat == b.m_notes[i].m_beat && a.m_notes[i].m_pitch == b.m_notes[i].m_pitch;
    check( same && a.m_notes.size() > 1000, "same seed, same piece",
           fmt( "%zu notes, %zu gestures", a.m_notes.size(), a.m_gestures.size() ) );
    const double secs = a.m_tempo.secondsAt( a.m_lengthBeats );
    check( std::fabs( secs - 600.0 ) < 60.0, "as long as asked", fmt( "%.0f s for 600", secs ) );
    int outside = 0, total = 0;
    for ( const NoteEvent &n : a.m_notes )
    {
        if ( n.m_part == PartE::DRUMS ) continue;   // General MIDI instrument numbers, not pitches
        int shift = 0;
        for ( const auto &e : a.m_rootShifts )
        {
            if ( e.first > n.m_beat ) break;
            shift = e.second;
        }
        ++total;
        if ( !inScale( n.m_pitch, ( ( a.m_keyRoot + shift ) % 12 + 12 ) % 12, a.scaleAt( n.m_beat, 0 ) ) ) ++outside;
    }
    check( outside == 0, "every note in the scale of the root at its beat", fmt( "%d of %d outside", outside, total ) );
    std::vector<std::pair<double, int>> edges;
    for ( const Gesture &g : a.m_gestures )
    {
        if ( g.m_length <= 0.0 || g.m_hand > 1 ) continue;
        edges.push_back( { g.m_beat, 1 } );
        edges.push_back( { g.m_beat + g.m_length, -1 } );
    }
    std::sort( edges.begin(), edges.end() );
    int live = 0, most = 0;
    for ( const auto &e : edges )
    {
        live += e.second;
        most = std::max( most, live );
    }
    // The hands' two, plus the composer's own slow moves of the wind on the atmosphere (hand 1's knob).
    check( most <= 3, "the hands and the wind: never more than three movements at once", fmt( "%d", most ) );
    // No filter rests under its part's fundamental (23.12.2026: the darkness was taken off twice, Doom's lead lay at
    // 149 Hz): the cutoff along the piece against the part's lowest, or the preset's own where that is lower.
    {
        struct Part
        {
            ModuleE m_module;
            int     m_inst, m_index;
            float   m_hz;
        };
        const Part parts[] = { { ModuleE::VOICE, 0, voice::CUTOFF, 75.0f },
                               { ModuleE::VOICE, 1, voice::CUTOFF, 140.0f },
                               { ModuleE::LEAD, 0, lead::CUTOFF, 600.0f },
                               { ModuleE::DRONE, 0, drone::CUTOFF, 90.0f } };
        int        under = 0, looked = 0;
        for ( int st = 0; st < 5; ++st )
            for ( uint64_t seed = 1; seed <= 6; ++seed )
            {
                ParamStore q;
                q.set( q.id( ModuleE::COMPOSE, 0, compose::STYLE ), static_cast<float>( st ) );
                const Score sc = composePiece( q, seed, 8.0 );
                for ( const Part &pt : parts )
                {
                    const int id = q.id( pt.m_module, pt.m_inst, pt.m_index );
                    float     own = q.get( id );
                    for ( const KnobSet &k : sc.m_knobs )
                        if ( k.m_param == id && k.m_beat <= 1e-9 ) own = k.m_value;
                    const float at = q.toNormalised( id, own );
                    const float least = std::min( at, q.toNormalised( id, pt.m_hz ) );
                    for ( double b = 0.0; b < sc.m_lengthBeats; b += 16.0 )
                    {
                        ++looked;
                        under += at + sc.gestureOffset( id, b ) < least - 0.002f;
                    }
                }
            }
        check( under == 0 && looked > 1000, "no filter rests under its part's fundamental",
               fmt( "%d of %d places", under, looked ) );
    }
    // Into every peak the main sequence's filter opens (23.12.2026): two octaves and a half at the least from its lowest
    // point in the 64 bars before.
    {
        int   peaks = 0, open = 0;
        float least = 9.0f;
        for ( int st = 0; st < 5; ++st )
            for ( uint64_t seed = 1; seed <= 4; ++seed )
            {
                ParamStore q;
                q.set( q.id( ModuleE::COMPOSE, 0, compose::STYLE ), static_cast<float>( st ) );
                const Score sc = composePiece( q, seed, 12.0 );
                const int   cut = q.id( ModuleE::VOICE, 1, voice::CUTOFF );
                // A high pass opens downwards.
                float model = 0.0f, mode = 0.0f;
                for ( const KnobSet &k : sc.m_knobs )
                {
                    if ( k.m_param == q.id( ModuleE::VOICE, 1, voice::FILTER ) ) model = k.m_value;
                    if ( k.m_param == q.id( ModuleE::VOICE, 1, voice::FILTER_MODE ) ) mode = k.m_value;
                }
                const float sign = filterPassesHighs( static_cast<int>( model ), mode ) ? -1.0f : 1.0f;
                double      from = 1e9;
                for ( const NoteEvent &n : sc.m_notes )
                    if ( n.m_part == PartE::ROW2 ) from = std::min( from, n.m_beat );
                for ( const Marker &m : sc.m_markers )
                {
                    if ( m.m_text.find( sectionName( SectionTypeE::PEAK ) ) == std::string::npos ||
                         m.m_beat - from < 64.0 )
                        continue;
                    ++peaks;
                    float low = 9.0f;
                    for ( double at = std::max( from, m.m_beat - 256.0 ); at < m.m_beat; at += 4.0 )
                        low = std::min( low, sign * sc.gestureOffset( cut, at ) );
                    const float up = sign * sc.gestureOffset( cut, m.m_beat ) - low;
                    least = std::min( least, up );
                    open += up > 0.28f;
                }
            }
        check( peaks > 10 && open == peaks, "the main sequence's filter opens into every peak",
               fmt( "%d of %d, the least run %.2f of the knob", open, peaks, least ) );
    }
    const Score c = composeConcert( p, 5, 40.0 );
    int         pieces = 0;
    for ( const Marker &m : c.m_markers ) pieces += m.m_text.find( ": Atmo" ) != std::string::npos;
    std::vector<int> keys;
    for ( const auto &e : c.m_rootShifts ) keys.push_back( e.second );
    check( pieces >= 3 && std::fabs( c.m_tempo.secondsAt( c.m_lengthBeats ) - 2400.0 ) < 600.0,
           "a concert of pieces, about as long as asked",
           fmt( "%d pieces, %.0f s", pieces, c.m_tempo.secondsAt( c.m_lengthBeats ) ) );
}

/**
 * Curation (SetFile.h): rerolling the lead draws new lead notes and leaves every other note and every
 * gesture as it was; a set file brings the same piece back.
 */
void testCuration()
{
    section( "curation and set files" );
    ParamStore p;
    p.parseText( "compose.style=Cosmic" );
    const Score a = composePiece( p, 21, 8.0 );
    Curation    c;
    c.reroll( "lead" );
    const Score b = composePiece( p, 21, 8.0, 0, &c );
    auto        without = []( const Score &s, PartE part )
    {
        std::vector<std::pair<double, int>> v;
        for ( const NoteEvent &n : s.m_notes )
            if ( n.m_part != part ) v.push_back( { n.m_beat, n.m_pitch } );
        return v;
    };
    auto only = []( const Score &s, PartE part )
    {
        std::vector<std::pair<double, int>> v;
        for ( const NoteEvent &n : s.m_notes )
            if ( n.m_part == part ) v.push_back( { n.m_beat, n.m_pitch } );
        return v;
    };
    bool gesturesSame = a.m_gestures.size() == b.m_gestures.size();
    for ( size_t i = 0; gesturesSame && i < a.m_gestures.size(); ++i )
        gesturesSame = a.m_gestures[i].m_beat == b.m_gestures[i].m_beat && a.m_gestures[i].m_to == b.m_gestures[i].m_to;
    const bool hasLead = !only( a, PartE::LEAD ).empty();
    check( without( a, PartE::LEAD ) == without( b, PartE::LEAD ) && gesturesSame,
           "a reroll of the lead leaves the rest bit for bit", "" );
    check( !hasLead || only( a, PartE::LEAD ) != only( b, PartE::LEAD ), "and draws the lead again",
           hasLead ? "" : "no lead in this piece" );

    SetFile sf;
    sf.m_seed = 21;
    sf.m_minutes = 8.0;
    sf.m_curation = c;
    const std::string path = "eph_selftest.ephset";
    const bool        saved = saveSet( path.c_str(), sf, p );
    ParamStore        q;
    SetFile           back;
    std::string       err;
    const bool        loaded = loadSet( path.c_str(), back, q, &err );
    std::remove( path.c_str() );
    const Score d = composePiece( q, back.m_seed, back.m_minutes, 0, &back.m_curation );
    check( saved && loaded && without( d, PartE::COUNT ) == without( b, PartE::COUNT ),
           "a set file brings the same piece back", err );
}

/** The perform controls (Params.h, perform): neutral at their defaults, audible when moved. */
void testPerform()
{
    section( "perform controls" );
    ParamStore base;
    // The voices as the settings make them (not a drawn preset), and only the rows: the brightness is theirs.
    base.parseText( "compose.style=Melodic compose.pick_sounds=0 drone.level=-60 tape.level=-60 strings.level=-60 "
                    "lead.level=-60 atmos.level=-60 drums.level=-60 poly.level=-60" );
    const Score score = composePiece( base, 5, 4.0 );
    double      peak = 96.0;   // in the last build
    for ( const Marker &m : score.m_markers )
        if ( m.m_text.rfind( "Aufbau", 0 ) == 0 ) peak = m.m_beat + 16.0;
    auto render = [&]( const char *setting )
    {
        Engine e;
        e.params().copyValuesFrom( base );
        e.params().parseText( setting );
        e.prepare( 48000.0, 256 );
        e.load( score );
        e.seek( peak );
        std::vector<float> out;
        std::vector<float> L( 256 ), R( 256 );
        for ( int done = 0; done < 48000 * 10; done += 256 )
        {
            e.process( L.data(), R.data(), 256 );
            out.insert( out.end(), L.begin(), L.end() );
        }
        return out;
    };
    auto rms = []( const std::vector<float> &v )
    {
        double s = 0.0;
        for ( float x : v ) s += double( x ) * x;
        return std::sqrt( s / double( v.size() ) );
    };
    // Brightness: the energy of the first difference against the energy of the signal.
    auto bright = []( const std::vector<float> &v )
    {
        double d = 0.0, e = 0.0;
        for ( size_t i = 1; i < v.size(); ++i )
        {
            d += double( v[i] - v[i - 1] ) * ( v[i] - v[i - 1] );
            e += double( v[i] ) * v[i];
        }
        return d / std::max( 1e-12, e );
    };
    auto diff = []( const std::vector<float> &a, const std::vector<float> &b )
    {
        double s = 0.0;
        for ( size_t i = 0; i < a.size(); ++i ) s += double( a[i] - b[i] ) * ( a[i] - b[i] );
        return std::sqrt( s / double( a.size() ) );
    };
    const auto plain = render( "" );
    const auto neutral = render( "perform.filter=0 perform.transpose=0 perform.hold=0 perform.throw=0" );
    check( diff( plain, neutral ) == 0.0, "the controls at their defaults change nothing", "bit for bit" );
    const auto open = render( "perform.filter=2" ), shut = render( "perform.filter=-2" );
    check( bright( open ) > 1.2 * bright( plain ) && bright( shut ) < 0.8 * bright( plain ),
           "the filter hand opens and closes the rows",
           fmt( "brightness %.4f / %.4f / %.4f", bright( shut ), bright( plain ), bright( open ) ) );
    const auto up = render( "perform.transpose=7" );
    check( diff( up, plain ) > 0.2 * rms( plain ), "the transposition key moves the notes",
           fmt( "difference %.3f of rms %.3f", diff( up, plain ), rms( plain ) ) );
    const auto thrown = render( "perform.throw=1" );
    check( rms( thrown ) > rms( plain ) * 1.05, "the echo throw adds its repeats",
           fmt( "rms %.4f against %.4f", rms( thrown ), rms( plain ) ) );
    const auto held = render( "perform.hold=1" );
    check( diff( held, plain ) > 0.0, "the hold keeps the gestures where they stood",
           fmt( "difference %.4f", diff( held, plain ) ) );
}

/**
 * @brief The bow (27.12.2026): wherever it plays and however hard, the string sings at its pitch, and a note's end is no
 *        crack. (A pickup over the bow's place went silent, and the string whistled in its high partials.)
 */
void testBow()
{
    section( "the bowed guitar string" );
    double      quietest = 0.0, crack = 0.0;
    int         tuned = 0, count = 0;
    std::string where;
    for ( int note : { 48, 57, 64 } )
        for ( float place : { 0.03f, 0.05f, 0.07f, 0.1f, 0.17f, 0.4f } )
            for ( float hard : { 0.0f, 0.5f, 1.0f } )
            {
                auto           g = std::make_unique<Guitar>();
                GuitarSettings s;
                s.m_excite = static_cast<int>( ExciteE::BOW );
                s.m_pickPos = place;
                s.m_pickHard = hard;
                s.m_tone = 0.2f;
                s.m_bright = 0.3f;
                s.m_releaseMs = 300.0f;
                g->prepare( 48000.0, 7 );
                g->set( s );
                g->noteOn( note, 0.8f, 1 );
                std::vector<float> l( 48000 * 3 / 2 ), r( l.size() );
                for ( size_t at = 0; at < l.size(); at += 64 )
                {
                    if ( at == 750 * 64 ) g->noteOff( 1 );
                    g->process( l.data() + at, r.data() + at, 64 );
                }
                double level = 0.0, step = 0.0, end = 0.0;
                for ( size_t i = 24000; i < 48000; ++i )
                {
                    level += double( l[i] ) * l[i] / 24000.0;
                    step = std::max( step, std::fabs( double( l[i] ) - l[i - 1] ) );
                }
                for ( size_t i = 48000; i < 50400; ++i ) end = std::max( end, std::fabs( double( l[i] ) - l[i - 1] ) );
                quietest = std::min( quietest, 10.0 * std::log10( level + 1e-20 ) );
                crack = std::max( crack, end / std::max( step, 1e-9 ) );
                // Its period: the swing repeats after the note's, within the vibrato none of them has.
                const double period = 48000.0 / ( 440.0 * std::exp2( ( note - 69 ) / 12.0 ) );
                double       best = -1.0;
                for ( int lag = static_cast<int>( period * 0.985 ); lag <= static_cast<int>( period * 1.015 ) + 1;
                      ++lag )
                {
                    double ab = 0.0, aa = 1e-20, bb = 1e-20;
                    for ( size_t i = 36000; i < 47000; ++i )
                    {
                        ab += double( l[i] ) * l[i - static_cast<size_t>( lag )];
                        aa += double( l[i] ) * l[i];
                        bb += double( l[i - static_cast<size_t>( lag )] ) * l[i - static_cast<size_t>( lag )];
                    }
                    best = std::max( best, ab / std::sqrt( aa * bb ) );
                }
                ++count;
                if ( best > 0.7 )
                    ++tuned;
                else
                    where += fmt( " %d/%.2f/%.1f:%.2f", note, place, hard, best );
            }
    check( quietest > -50.0, "no place and no pressure silences it", fmt( "the quietest %.1f dB", quietest ) );
    check( tuned >= count * 9 / 10, "it sings at its pitch", fmt( "%d of %d;", tuned, count ) + where );
    check( crack < 3.0, "a note's end is no crack", fmt( "its largest step %.2f times the note's own", crack ) );
}

/**
 * @brief The electric guitar (25.12.2026): its parts hand notes over and invent none, everything else in the piece stays
 *        as it was, the fingering is one a hand can play, and "Never" leaves the piece of before.
 */
void testGuitar()
{
    section( "the electric guitar" );
    constexpr int Seeds = 24;
    int with = 0, parts[5][4] = {}, badString = 0, changed = 0, outOfScale = 0, notes = 0, jumps = 0, slides = 0;
    int lines = 0, pulses = 0, swells = 0;
    for ( int style = 0; style < 5; ++style )
        for ( int seed = 1; seed <= Seeds; ++seed )
        {
            ParamStore plain, p;
            plain.set( plain.id( ModuleE::COMPOSE, 0, compose::STYLE ), static_cast<float>( style ) );
            p.copyValuesFrom( plain );
            plain.set( plain.id( ModuleE::COMPOSE, 0, compose::GUITAR ), 1.0f );
            const Score before = composePiece( plain, static_cast<uint64_t>( seed ), 10.0 );
            const Score score = composePiece( p, static_cast<uint64_t>( seed ), 10.0 );
            auto        count = []( const Score &s, PartE part )
            {
                return std::count_if( s.m_notes.begin(), s.m_notes.end(),
                                      [part]( const NoteEvent &n ) { return n.m_part == part; } );
            };
            const auto played = count( score, PartE::GUITAR );
            if ( count( before, PartE::GUITAR ) != 0 ) ++changed;
            // The other notes, and where it took a line or a figure over, those with its own.
            const auto lead = count( before, PartE::LEAD ) - count( score, PartE::LEAD );
            long long  rows = 0;
            for ( int k = 0; k < Rows; ++k ) rows += count( before, rowPart( k ) ) - count( score, rowPart( k ) );
            if ( played == 0 )
            {
                changed += before.m_notes.size() != score.m_notes.size() || lead != 0 || rows != 0;
                ++parts[style][0];
                continue;
            }
            ++with;
            const int part = lead > 0 ? 1 : ( rows > 0 ? 2 : 3 );
            ++parts[style][part];
            ( part == 1 ? lines : ( part == 2 ? pulses : swells ) )++;
            if ( part != 3 )
                changed += before.m_notes.size() != score.m_notes.size() || lead + rows != played;
            else
                changed += before.m_notes.size() + static_cast<size_t>( played ) != score.m_notes.size() || rows != 0;
            const auto tuning = static_cast<TuningE>( p.getInt( p.id( ModuleE::GUITAR, 0, guitar::TUNING ) ) );
            std::vector<const NoteEvent *> line;
            for ( const NoteEvent &n : score.m_notes )
                if ( n.m_part == PartE::GUITAR ) line.push_back( &n );
            std::sort( line.begin(), line.end(),
                       []( const NoteEvent *a, const NoteEvent *b ) { return a->m_beat < b->m_beat; } );
            // Every pitch class is one that some other part of the piece had there: the notes only changed hands.
            std::set<int> classes;
            for ( const NoteEvent &n : before.m_notes )
                if ( n.m_part != PartE::DRUMS ) classes.insert( n.m_pitch % 12 );
            int lastFret = -1, lastString = 0;
            for ( const NoteEvent *n : line )
            {
                ++notes;
                outOfScale += classes.count( n->m_pitch % 12 ) == 0;
                const int fret = n->m_string >= 1 ? n->m_pitch - openString( tuning, n->m_string - 1 ) : -1;
                badString += n->m_string < 1 || n->m_string > 6 || fret < 0 || fret > 22;
                if ( fret > 0 && lastFret > 0 && std::abs( fret - lastFret ) > 7 ) ++jumps;
                if ( ( n->m_artic & artic::SLIDE ) != 0 )
                {
                    ++slides;
                    badString += n->m_string != lastString;
                }
                if ( fret > 0 ) lastFret = fret;
                lastString = n->m_string;
            }
        }
    check( changed == 0 && outOfScale == 0, "the notes change hands: none lost, none that the piece did not have",
           fmt( "%d pieces of %d with a guitar: %d lines, %d pulses, %d swells; %d notes, %d foreign", with, 5 * Seeds,
                lines, pulses, swells, notes, outOfScale ) );
    check( badString == 0 && jumps * 25 < notes, "a string and a fret for every note, the hand seldom far",
           fmt( "%d without, %d of %d notes more than seven frets away, %d slides", badString, jumps, notes, slides ) );
    std::string by;
    for ( const auto &s : parts ) by += fmt( " %d/%d/%d/%d", s[0], s[1], s[2], s[3] );
    check( lines > 0 && pulses > 0 && swells > 0 && with > Seeds && with < 3 * Seeds,
           "in a third of the pieces, by style", "none/line/pulse/swell:" + by );

    // It sounds, and falls silent.
    ParamStore p;
    Engine     e;
    Score      s;
    s.clear( 120.0 );
    s.m_lengthBeats = 8.0;
    s.m_notes.push_back( { 0.0, 2.0, PartE::GUITAR, 64, 0.8f, false, false } );
    e.params().copyValuesFrom( p );
    e.prepare( 48000.0, 256 );
    e.load( s );
    std::vector<float> L( 256 ), R( 256 );
    double             on = 0.0, off = 0.0;
    bool               finite = true;
    for ( int done = 0; done < 48000 * 14; done += 256 )
    {
        e.process( L.data(), R.data(), 256 );
        for ( size_t i = 0; i < L.size(); ++i )
        {
            finite = finite && std::isfinite( L[i] ) && std::isfinite( R[i] );
            const double v = static_cast<double>( L[i] ) * L[i];
            ( done < 48000 ? on : ( done > 48000 * 13 ? off : on ) ) += done > 48000 && done < 48000 * 13 ? 0.0 : v;
        }
    }
    check( finite && on > 1e-3 && off < 1e-4 * on, "a note sounds and dies away", fmt( "%.2e, then %.2e", on, off ) );
}

/**
 * What sounds, told to a visualiser (ScoreNotes.h, Engine::sounding, NoteSheet.h): the notes stand for the sound that
 * is heard, the file keeps to the protocol (docs/score-notes.md of KaleidoscopeEnhanced), the bytes of a message do too.
 */
void testSounding()
{
    section( "what sounds, for a visualiser" );
    const char                *drone = "drone";
    const int32_t              id = 17;
    const float                two[2] = { 45.0f, 0.6f };
    const std::vector<uint8_t> bytes = oscMessage( "/noct/note", "iffs", &id, two, &drone );
    const uint8_t              want[40] = { '/',  'n',  'o',  'c',  't', '/', 'n', 'o', 't', 'e', 0,    0,    ',', 'i',
                                            'f',  'f',  's',  0,    0,   0,   0,   0,   0,   17,  0x42, 0x34, 0,   0,
                                            0x3f, 0x19, 0x99, 0x9a, 'd', 'r', 'o', 'n', 'e', 0,   0,    0 };
    check( bytes.size() == 40 && std::memcmp( bytes.data(), want, 40 ) == 0,
           "a note's forty bytes as the protocol has them", fmt( "%zu bytes", bytes.size() ) );

    // Three places in a piece of every style, fourteen seconds each: the notes' power against what the strips put into the mix.
    constexpr int       Step = 1024;
    std::vector<double> off[Engine::Channels];
    size_t              told = 0;
    int                 most = 0, bad = 0, unended = 0;
    std::string         words;
    for ( int style = 0; style < 5; ++style )
    {
        ParamStore p;
        p.set( p.id( ModuleE::COMPOSE, 0, compose::STYLE ), static_cast<float>( style ) );
        const Score score = composePiece( p, 11 + static_cast<uint64_t>( style ), 10.0 );
        for ( const double place : { 0.3, 0.55, 0.8 } )
        {
            Engine e;
            e.params().copyValuesFrom( p );
            e.prepare( 48000.0, Step );
            e.load( score );
            e.seek( place * score.m_lengthBeats );
            e.setMetering( true );
            e.setListening( true );
            NoteSheet          sheet;
            std::vector<float> L( Step ), R( Step );
            ScoreNote          notes[ScoreHeardMost];
            ScoreLayer         layers[ScoreLayers];
            const int          steps = 48000 * 14 / Step;
            for ( int k = 0; k < steps; ++k )
            {
                e.process( L.data(), R.data(), Step );
                const int count = e.sounding( notes, ScoreHeardMost, layers );
                most = std::max( most, count );
                sheet.sounding( ( k + 0.5 ) * Step / 48000.0, notes, count, layers );
                float     peak[Engine::Channels];
                double    sum[Engine::Channels];
                const int got = e.takeMeters( peak, sum );
                for ( int c = 0; c < Engine::Channels; ++c )
                {
                    double told2 = 0.0;
                    for ( int i = 0; i < count; ++i )
                        if ( static_cast<int>( notes[i].m_slot / 64 ) == c )
                            told2 += static_cast<double>( notes[i].m_gain ) * notes[i].m_gain;
                    const double ms = sum[c] / std::max( 1, got );
                    if ( told2 > 1e-6 && ms > 1e-6 ) off[c].push_back( 10.0 * std::log10( ms / 0.04 / told2 ) );
                }
            }
            sheet.silence( 14.0 );
            told += sheet.notes();
            // The file read back: the times in order, what begins ends, no velocity or level outside 0 .. 1.
            std::istringstream    in( sheet.text( "test" ) );
            std::string           line;
            double                last = 0.0;
            std::map<int, double> open;
            while ( std::getline( in, line ) )
            {
                if ( line[0] == '#' ) continue;
                double t = 0.0, a = 0.0, b = 0.0;
                int    n = 0;
                char   where[16] = {}, word[24] = {};
                if ( std::sscanf( line.c_str(), "%lf\t%15s\t%d\t%lf\t%lf\t%23s", &t, where, &n, &a, &b, word ) != 6 ||
                     t + 1e-9 < last || t > 14.0005 )
                {
                    ++bad;
                    continue;
                }
                last = t;
                if ( std::strcmp( where, "/phos/note" ) != 0 )
                {
                    bad += std::strcmp( where, "/phos/layer" ) != 0 || n < 0 || n >= ScoreLayers || a < 0.0 ||
                           a > 1.0 || b < 0.0 || b > 1.0;
                    continue;
                }
                bad += a < 0.0 || a > 136.0 || b < 0.0 || b > 1.0;
                if ( b > 0.0 )
                    open[n] = t;
                else
                    bad += open.erase( n ) == 0;
                if ( open.size() > 24 ) ++bad;
                if ( words.find( word ) == std::string::npos ) words += std::string( words.empty() ? "" : " " ) + word;
            }
            unended += static_cast<int>( open.size() );
        }
    }
    check( told > 300 && bad == 0 && unended == 0 && most <= ScoreHeardMost,
           "the notes file keeps to the protocol: in order, within its ranges, every note ended",
           fmt( "%zu notes of five styles, at most %d at once, %d bad lines, %d not ended; %s", told, most, bad,
                unended, words.c_str() ) );
    std::string text;
    double      worst = 0.0;
    for ( int c = 0; c < Engine::Channels; ++c )
    {
        std::vector<double> &o = off[c];
        if ( o.size() < 50 ) continue;
        std::sort( o.begin(), o.end() );
        const double median = o[o.size() / 2];
        worst = std::max( worst, std::fabs( median ) );
        text += fmt( "%s %+.1f (%+.1f..%+.1f)  ", Engine::channelName( c ), median, o[o.size() / 10],
                     o[o.size() * 9 / 10] );
    }
    check( worst < 6.0, "a note is told as loud as it is heard (median per source, dB)", text );
}

/** The score cues (Cue.h): the OSC bytes as the specification lays them out, the marks of a piece, the tap. */
void testCues()
{
    section( "score cues (OSC)" );
    const char                *d = "D";
    const std::vector<uint8_t> key = oscMessage( "/eph/key", "s", nullptr, nullptr, &d );
    const uint8_t keyWant[20] = { '/', 'e', 'p', 'h', '/', 'k', 'e', 'y', 0, 0, 0, 0, ',', 's', 0, 0, 'D', 0, 0, 0 };
    const int32_t five = 5;
    const float   bpm = 132.0f;
    const std::vector<uint8_t> beat = oscMessage( "/eph/beat", "if", &five, &bpm, nullptr );
    const uint8_t              beatWant[24] = { '/', 'e', 'p', 'h', '/', 'b', 'e', 'a', 't',  0,    0, 0,
                                                ',', 'i', 'f', 0,   0,   0,   0,   5,   0x43, 0x04, 0, 0 };
    check( key.size() == 20 && std::memcmp( key.data(), keyWant, 20 ) == 0 && beat.size() == 24 &&
               std::memcmp( beat.data(), beatWant, 24 ) == 0,
           "OSC 1.0 byte layout (padding to four bytes, big-endian numbers)",
           fmt( "%zu and %zu bytes", key.size(), beat.size() ) );

    ParamStore p;
    p.parseText( "compose.style=Melodic" );
    const Score                score = composePiece( p, 5, 10.0 );
    const std::vector<CueMark> marks = cueMarksOf( score );
    int                        phases = 0, keys = 0, conj = 0, named = 0;
    bool                       ordered = true, twoOrMore = true;
    for ( size_t i = 0; i < marks.size(); ++i )
    {
        if ( i > 0 && marks[i].m_beat < marks[i - 1].m_beat ) ordered = false;
        if ( marks[i].m_kind == CueKindE::PHASE )
        {
            ++phases;
            named += marks[i].m_text[0] != 0;
        }
        if ( marks[i].m_kind == CueKindE::KEY ) ++keys;
        if ( marks[i].m_kind == CueKindE::CONJUNCTION )
        {
            ++conj;
            twoOrMore = twoOrMore && marks[i].m_a >= 2;
        }
    }
    check( ordered && phases == static_cast<int>( score.m_markers.size() ) && named == phases && keys >= 1 &&
               conj > 0 && twoOrMore,
           "the marks of a piece: every section named, the keys, conjunctions of two rows or more",
           fmt( "%d sections of %zu markers, %d keys, %d conjunctions", phases, score.m_markers.size(), keys, conj ) );

    // The tap over the whole piece in blocks: every mark once, in order, and a beat cue per beat.
    CueTap       tap;
    CueRing      ring;
    int          got = 0, beats = 0, lost = 0;
    const double step = 0.37;
    for ( double b = 0.0; b < score.m_lengthBeats; b += step )
    {
        lost += tap.scan( marks, b, b + step, 110.0f, 0, 0, 1000000, ring );
        Cue c;
        while ( ring.pop( c ) )
        {
            if ( c.m_kind == CueKindE::BEAT )
                ++beats;
            else
                ++got;
        }
    }
    check( lost == 0 && got == static_cast<int>( marks.size() ) &&
               std::abs( beats - static_cast<int>( std::ceil( score.m_lengthBeats ) ) ) <= 1,
           "the tap sends every mark once and a cue per beat",
           fmt( "%d of %zu marks, %d beats, %d lost", got, marks.size(), beats, lost ) );

    // The sender, for real: a datagram through the loopback to a socket of the test's own.
    const std::vector<uint8_t> want = oscOf(
        []
        {
            Cue c;
            c.m_kind = CueKindE::KEY;
            std::strcpy( c.m_text, "F#" );
            return c;
        }() );
    std::vector<uint8_t> heard;
    int                  ended = 0;
#if defined( _WIN32 )
    WSADATA wsa;
    WSAStartup( MAKEWORD( 2, 2 ), &wsa );
    const SOCKET rx = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
    DWORD        timeout = 2000;
    setsockopt( rx, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>( &timeout ), sizeof( timeout ) );
#else
    const int rx = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
    timeval   timeout{ 2, 0 };
    setsockopt( rx, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof( timeout ) );
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
    addr.sin_port = 0;
    bind( rx, reinterpret_cast<sockaddr *>( &addr ), sizeof( addr ) );
    socklen_t len = sizeof( addr );
    getsockname( rx, reinterpret_cast<sockaddr *>( &addr ), &len );
    CueSender sender;
    if ( sender.start( "127.0.0.1", ntohs( addr.sin_port ) ) )
    {
        Cue c;
        c.m_kind = CueKindE::KEY;
        std::strcpy( c.m_text, "F#" );
        c.m_dueNanos = CueSender::nowNanos();
        sender.ring().push( c );
        // A start and an end put out every note, whatever an earlier run left sounding (docs/score-notes.md).
        char buf[256];
        auto n = recv( rx, buf, sizeof( buf ), 0 );
        if ( n == 36 && std::memcmp( buf, "/eph/note\0\0\0,iffs\0\0\0\xff\xff\xff\xff", 24 ) == 0 ) ++ended;
        n = recv( rx, buf, sizeof( buf ), 0 );
        if ( n > 0 ) heard.assign( buf, buf + n );
        sender.stop();
        n = recv( rx, buf, sizeof( buf ), 0 );
        if ( n == 36 && std::memcmp( buf, "/eph/note\0\0\0,iffs\0\0\0\xff\xff\xff\xff", 24 ) == 0 ) ++ended;
    }
#if defined( _WIN32 )
    closesocket( rx );
    WSACleanup();
#else
    close( rx );
#endif
    check( heard == want, "the sender's datagram arrives through the loopback, byte for byte",
           fmt( "%zu bytes", heard.size() ) );
    check( ended == 2, "a start and an end put out every note", fmt( "%d of 2", ended ) );

    // The tap for what sounds: a note begins once, stays, glides, ends; a stop ends everything.
    SoundTap          sound;
    CueRing           said;
    ScoreNote         one;
    ScoreLayer        parts[ScoreLayers];
    std::vector<Cue>  list;
    constexpr int64_t Look = 10000000;
    one.m_voice = "lead";
    parts[2] = { "Lead", 0.01f, 440.0f };
    for ( int64_t k = 1; k <= 700; ++k )
    {
        one.m_born = k < 400 ? 1u : 2u;
        one.m_hz = k < 100 || k >= 400 ? 220.0 : 246.9;
        one.m_gain = k < 690 ? 0.25f : 0.0f;
        if ( sound.due( k * Look ) ) sound.scan( &one, 1, parts, k * Look, 5, said );
        Cue c;
        while ( said.pop( c ) ) list.push_back( c );
    }
    sound.end( 701 * Look, said );
    for ( Cue c; said.pop( c ); ) list.push_back( c );
    int all = 0, begun = 0, over = 0, moved = 0, silent = 0;
    int id = -2;
    for ( const Cue &c : list )
    {
        if ( c.m_kind == CueKindE::LAYER ) silent += c.m_b == 0.0f;
        if ( c.m_kind != CueKindE::NOTE ) continue;
        if ( c.m_a < 0 )
            ++all;
        else if ( c.m_c <= 0.0f )
            ++over;
        else if ( c.m_a != id )
        {
            ++begun;
            id = c.m_a;
        }
        else
            ++moved;
    }
    check( all == 2 && begun == 2 && over == 2 && moved == 1 && silent == 1,
           "the tap says a note when it begins, glides and ends, and a stop ends everything",
           fmt( "%d begun, %d changes, %d over, %d times all, %d layers down", begun, moved, over, all, silent ) );
}

/** The other rooms (PLAN 5.8): the plate decays as set, the BBD repeats on time and darker the longer it is. */
void testRooms()
{
    section( "plate and bucket-brigade delay" );
    const int sr = 48000;
    // The plate: an impulse, 4 s of response at a set T60 of 3 s.
    Plate plate;
    plate.prepare( sr );
    plate.set( 3.0f, 0.3f, 0.0f, 40.0f, 16000.0f );
    std::vector<float> inL( static_cast<size_t>( 4 * sr ), 0.0f ), inR = inL, outL = inL, outR = inL;
    inL[0] = inR[0] = 1.0f;
    for ( int i = 0; i < 4 * sr; i += 256 )
        plate.process( inL.data() + i, inR.data() + i, outL.data() + i, outR.data() + i, 256 );
    auto energy = [&]( double t0, double t1 )
    {
        double e = 0.0;
        for ( int i = static_cast<int>( t0 * sr ); i < static_cast<int>( t1 * sr ); ++i )
            e += double( outL[static_cast<size_t>( i )] ) * outL[static_cast<size_t>( i )] +
                 double( outR[static_cast<size_t>( i )] ) * outR[static_cast<size_t>( i )];
        return e / ( ( t1 - t0 ) * sr );
    };
    const double drop = 10.0 * std::log10( energy( 0.25, 0.45 ) / std::max( 1e-30, energy( 3.25, 3.45 ) ) );
    double       diff = 0.0;
    for ( size_t i = 0; i < outL.size(); ++i ) diff += std::fabs( outL[i] - outR[i] );
    check( drop > 45.0 && drop < 75.0 && diff > 0.1,
           "the plate falls about 60 dB over its T60 of 3 s, and its sides differ", fmt( "%.1f dB in 3 s", drop ) );

    // The BBD: repeats at 250 ms with feedback 0.5.
    auto run = [&]( double seconds, std::vector<float> &out )
    {
        BbdEcho b;
        b.prepare( sr, 2.5, 3 );
        EchoSettings es;
        es.m_delaySeconds = seconds;
        es.m_feedback = 0.5f;
        es.m_toneHz = 12000.0f;
        es.m_wowMs = 0.0f;
        es.m_pingPong = false;
        b.set( es );
        std::vector<float> xL( static_cast<size_t>( 2 * sr ), 0.0f ), xR = xL, yR = xL;
        out.assign( static_cast<size_t>( 2 * sr ), 0.0f );
        // A burst of noise, so the repeats carry a spectrum.
        Rng r;
        r.seed( 1 );
        for ( int i = 0; i < 480; ++i ) xL[static_cast<size_t>( i )] = xR[static_cast<size_t>( i )] = r.bipolar();
        for ( int i = 0; i < 2 * sr; i += 256 )
            b.process( xL.data() + i, xR.data() + i, out.data() + i, yR.data() + i, 256 );
    };
    std::vector<float> y;
    run( 0.25, y );
    auto window = [&]( const std::vector<float> &v, double t0, double t1 )
    {
        double e = 0.0, d = 0.0;
        for ( int i = static_cast<int>( t0 * sr ) + 1; i < static_cast<int>( t1 * sr ); ++i )
        {
            e += double( v[static_cast<size_t>( i )] ) * v[static_cast<size_t>( i )];
            d += double( v[static_cast<size_t>( i )] - v[static_cast<size_t>( i - 1 )] ) *
                 ( v[static_cast<size_t>( i )] - v[static_cast<size_t>( i - 1 )] );
        }
        return std::make_pair( e, d / std::max( 1e-30, e ) );
    };
    const double first = window( y, 0.24, 0.27 ).first, early = window( y, 0.02, 0.22 ).first,
                 second = window( y, 0.49, 0.52 ).first;
    check( first > 100.0 * early && second < first && second > 0.01 * first,
           "the BBD repeats on time, each repeat weaker",
           fmt( "first %.3g, before it %.3g, second %.3g", first, early, second ) );
    std::vector<float> shortY, longY;
    run( 0.1, shortY );
    run( 0.6, longY );
    const double brightShort = window( shortY, 0.09, 0.12 ).second, brightLong = window( longY, 0.59, 0.62 ).second;
    check( brightLong < 0.7 * brightShort, "a longer BBD delay is darker (its clock is slower)",
           fmt( "brightness %.4f at 100 ms, %.4f at 600 ms", brightShort, brightLong ) );

    // The granular cloud of the atmosphere: silent when off, a cloud when on.
    auto cloud = [&]( float gain )
    {
        Atmos a;
        a.prepare( sr, 5 );
        AtmosSettings as;
        as.m_grainGain = gain;
        as.m_grainsPerSecond = 20.0f;
        a.set( as );
        std::vector<float> l( static_cast<size_t>( sr ), 0.0f ), r = l, bl = l, br = l;
        for ( int i = 0; i < sr; i += 256 )
            a.process( l.data() + i, r.data() + i, bl.data() + i, br.data() + i, std::min( 256, sr - i ) );
        double e = 0.0;
        for ( size_t i = 0; i < l.size(); ++i ) e += double( l[i] ) * l[i] + double( r[i] ) * r[i];
        return std::sqrt( e / ( 2.0 * sr ) );
    };
    const double off = cloud( 0.0f ), on = cloud( 0.5f );
    check( off == 0.0 && on > 0.01, "the granular cloud is silent when off and sounds when on",
           fmt( "rms %.4f off, %.4f on", off, on ) );
}

/** The string machine after the Streichfett (StringMachine.h): registrations, their loudness, the animation, the phaser. */
void testStrings()
{
    section( "string machine: registration, animation, phaser" );
    const int sr = 48000;
    // A chord held for two seconds; returns the output and, per 100 ms, a brightness (first difference energy / energy).
    auto play = [&]( StringSettings st, std::vector<float> &out, std::vector<double> &bright )
    {
        StringMachine m;
        m.prepare( sr, 7 );
        m.set( st );
        for ( int k : { 57, 60, 64, 69 } ) m.noteOn( k, 0.8f, k );
        const int total = 2 * sr;
        out.assign( static_cast<size_t>( total ), 0.0f );
        std::vector<float> r( static_cast<size_t>( total ), 0.0f );
        for ( int i = 0; i < total; i += 256 ) m.process( out.data() + i, r.data() + i, std::min( 256, total - i ) );
        bright.clear();
        for ( int w = sr / 2; w + sr / 10 <= total; w += sr / 10 )
        {
            double e = 0.0, d = 0.0;
            for ( int i = w + 1; i < w + sr / 10; ++i )
            {
                e += double( out[static_cast<size_t>( i )] ) * out[static_cast<size_t>( i )];
                d += double( out[static_cast<size_t>( i )] - out[static_cast<size_t>( i - 1 )] ) *
                     ( out[static_cast<size_t>( i )] - out[static_cast<size_t>( i - 1 )] );
            }
            bright.push_back( d / std::max( 1e-30, e ) );
        }
    };
    auto rmsDb = []( const std::vector<float> &v )
    {
        double e = 0.0;
        for ( size_t i = v.size() / 4; i < v.size(); ++i ) e += double( v[i] ) * v[i];
        return 10.0 * std::log10( e / double( v.size() * 3 / 4 ) + 1e-30 );
    };
    std::vector<float>  out;
    std::vector<double> bright;
    StringSettings      st;
    st.m_animate = 0.0f;
    double lo = 1e9, hi = -1e9, violins = 0.0, basses = 0.0;
    for ( int r = 0; r < StringMachine::Registrations; ++r )
    {
        st.m_registration = static_cast<float>( r );
        play( st, out, bright );
        const double db = rmsDb( out );
        lo = std::min( lo, db );
        hi = std::max( hi, db );
        if ( r == 0 ) violins = bright.front();
        if ( r == 3 ) basses = bright.front();
    }
    check( basses < 0.6 * violins, "the registrations differ: the basses are darker than the violins",
           fmt( "brightness %.4f against %.4f", basses, violins ) );
    check( hi - lo < 1.5, "the eight registrations are about as loud as each other", fmt( "%.1f .. %.1f dB", lo, hi ) );
    // The animation moves the mix: the brightness wanders over the two seconds.
    st.m_registration = 3.0f;
    st.m_animate = 1.0f;
    st.m_animateHz = 0.5f;
    play( st, out, bright );
    const double bmin = *std::min_element( bright.begin(), bright.end() ),
                 bmax = *std::max_element( bright.begin(), bright.end() );
    check( bmax > 1.5 * bmin, "the animation moves the registration by itself",
           fmt( "brightness %.4f .. %.4f", bmin, bmax ) );
    // The phaser and the ensemble types change the sound.
    std::vector<float> plain, phased, chorus;
    st.m_animate = 0.0f;
    st.m_registration = 0.0f;
    play( st, plain, bright );
    st.m_phaser = 1.0f;
    play( st, phased, bright );
    st.m_phaser = 0.0f;
    st.m_ensembleType = 1;
    play( st, chorus, bright );
    double dp = 0.0, dc = 0.0;
    for ( size_t i = 0; i < plain.size(); ++i )
    {
        dp += std::fabs( plain[i] - phased[i] );
        dc += std::fabs( plain[i] - chorus[i] );
    }
    check( dp > 1.0 && dc > 1.0, "the phaser and the ensemble types change the sound",
           fmt( "differences %.1f and %.1f", dp, dc ) );
}

/**
 * The harmony after the style guide (Harmony.h): the chord track's classes and degrees, the bass row that follows
 * it under the unchanged counter rows, the transposer's moves, the drone on the centre, the open fifth at the end,
 * the parallel change of mode at the peak.
 */
void testHarmony()
{
    section( "harmony after the style guide" );
    // The chord track: starts on the tonic, changes on bar lines, only usable degrees, the style's classes.
    int badDegree = 0, offBar = 0, statics[static_cast<int>( StyleE::COUNT )] = {};
    for ( int st = 0; st < static_cast<int>( StyleE::COUNT ); ++st )
    {
        for ( int scale = 0; scale < Scales; ++scale )
        {
            Rng rng;
            rng.seed( static_cast<uint64_t>( 100 * st + scale + 1 ) );
            for ( int k = 0; k < 60; ++k )
            {
                ChordClassE cls;
                const auto track = drawChordTrack( static_cast<StyleE>( st ), scale, 64.0, 64.0 + 4.0 * 96, rng, &cls );
                statics[st] += cls == ChordClassE::STATIC ? 1 : 0;
                if ( track.front().first != 64.0 || track.front().second != 0 ) ++badDegree;
                for ( const auto &ch : track )
                {
                    if ( !usableDegree( scale, ch.second ) ) ++badDegree;
                    if ( std::fmod( ch.first - 64.0, 4.0 ) != 0.0 ) ++offBar;
                }
            }
        }
    }
    check( badDegree == 0 && offBar == 0, "the chord track: from the tonic, on bar lines, no diminished chord",
           fmt( "%d bad degrees, %d off the bar", badDegree, offBar ) );
    check( statics[static_cast<int>( StyleE::COSMIC )] > statics[static_cast<int>( StyleE::MELODIC )] * 3 / 2,
           "Cosmic stays on one chord far more often than Melodic",
           fmt( "%d against %d of 480", statics[static_cast<int>( StyleE::COSMIC )],
                statics[static_cast<int>( StyleE::MELODIC )] ) );
    // The transposer's moves leave the centre inside the moved scale (no fifth up in Lydian).
    bool lydianFifth = false;
    for ( int seed = 1; seed < 40; ++seed )
    {
        Rng rng;
        rng.seed( static_cast<uint64_t>( seed ) );
        for ( int r : drawProgression( StyleE::COSMIC, 6, 8, 1, rng ) ) lydianFifth = lydianFifth || r == 7;
    }
    check( !lydianFifth, "no fifth up in Lydian, where the centre would leave the scale", "" );

    // The bass row under a chord (RackOp::Chord): moved diatonically; the counter row keeps its rhythm and its register
    // and plays its figure on the chord's tones, passing ones between them (Rack::fitted; 29.12.2026: it stayed in the
    // tonic's chord until then, but for the tones a semitone beside the other's).
    {
        auto play = []( bool chord, bool still = false )
        {
            ParamStore p;
            p.parseText( "row1.active=1 row1.length=16 row1.division=1/16 row1.mutation=0 "
                         "row2.active=1 row2.length=12 row2.division=1/16 row2.mutation=0" );
            Score s;
            s.clear( 120.0 );
            Rack r;
            r.setup( p, 21 );
            r.generate( 0, RowRoleE::BASS );
            r.generate( 1, RowRoleE::COUNTER );
            if ( still ) s.m_rack.push_back( { 0.0, 0, RackOpE::BED, 1 } );
            if ( chord ) s.m_rack.push_back( { 16.0, 0, RackOpE::CHORD, -2 } );   // VI, below the centre
            r.run( s, 48.0 );
            s.sort();
            return s;
        };
        const Score plain = play( false ), moved = play( true );
        int         bassWrong = 0, counterWrong = 0, bassMoved = 0, led = 0, under = 0, foreign = 0, foreignBass = 0;
        const auto  inChord = []( int pitch )
        { return pitchClass( pitch ) == 5 || pitchClass( pitch ) == 9 || pitchClass( pitch ) == 0; };
        for ( size_t i = 0; i < plain.m_notes.size() && i < moved.m_notes.size(); ++i )
        {
            const NoteEvent &a = plain.m_notes[i], &b = moved.m_notes[i];
            if ( a.m_part == PartE::ROW2 )
            {
                // F A C over A minor: A and C stay, E goes to F; a passing tone may go a little further.
                const int d = b.m_pitch - a.m_pitch, from = pitchClass( a.m_pitch );
                if ( a.m_beat < 16.0 )
                {
                    counterWrong += d != 0 ? 1 : 0;
                    continue;
                }
                ++under;
                led += d != 0 ? 1 : 0;
                foreign += inChord( b.m_pitch ) ? 0 : 1;
                counterWrong += a.m_beat != b.m_beat || std::abs( d ) > 4 || !inScale( b.m_pitch, 9, 0 ) ? 1 : 0;
                counterWrong += ( from == 9 || from == 0 ) && d != 0 ? 1 : 0;
                counterWrong += from == 4 && d != 1 ? 1 : 0;
                continue;
            }
            const int d = b.m_pitch - a.m_pitch;
            if ( a.m_beat < 16.0 )
                bassWrong += d != 0 ? 1 : 0;
            else
            {
                bassWrong += d > -1 || d < -12 || !inScale( b.m_pitch, 9, 0 ) ? 1 : 0;
                foreignBass += inChord( b.m_pitch ) ? 0 : 1;
                ++bassMoved;
            }
        }
        check( plain.m_notes.size() == moved.m_notes.size() && bassWrong == 0 && counterWrong == 0 && bassMoved > 20 &&
                   led > 0 && foreign * 4 <= under && foreignBass * 4 <= bassMoved,
               "a chord moves the bass row down to VI in the scale and the counter row's figure onto its tones",
               fmt( "%d bass notes moved, %d wrong, %d foreign; %d of %d counter notes led, %d wrong, %d foreign",
                    bassMoved, bassWrong, foreignBass, led, under, counterWrong, foreign ) );
        // Under a bed that stands still the counter row plays as if no chord had come, the bass its root and fifth.
        const Score held = play( true, true );
        int         strayed = 0, off = 0, below = 0;
        for ( size_t i = 0; i < plain.m_notes.size() && i < held.m_notes.size(); ++i )
        {
            const NoteEvent &a = plain.m_notes[i], &b = held.m_notes[i];
            if ( b.m_part == PartE::ROW1 && b.m_beat >= 16.0 - 1e-6 )
            {
                ++below;
                off += pitchClass( b.m_pitch ) == 5 || pitchClass( b.m_pitch ) == 0 ? 0 : 1;   // F and C
            }
            if ( b.m_part != PartE::ROW1 && a.m_pitch != b.m_pitch ) ++strayed;
        }
        const int minor[] = { underTonic( 0, 3, ChordKindE::TRIAD ), underTonic( 0, 5, ChordKindE::TRIAD ),
                              underTonic( 0, 6, ChordKindE::TRIAD ), underTonic( 0, 4, ChordKindE::TRIAD ),
                              underTonic( 2, 1, ChordKindE::TRIAD ) };
        check( strayed == 0 && off == 0 && below > 0 && minor[0] == 3 && minor[1] == 5 && minor[2] == 6 &&
                   minor[3] == 6 && minor[4] == 3,
               "under a bed that stands still only the bass moves, to degrees the tonic can stand over",
               fmt( "%d notes strayed, %d of %d bass notes off; iv %d, VI %d, VII %d, v %d, II %d", strayed, off, below,
                    minor[0], minor[1], minor[2], minor[3], minor[4] ) );
    }

    // Pieces: the bass follows the chord, the transposer only moves by +7, +5, -3, the drone stays, the end is open.
    int         badMoves = 0, droneOff = 0, shifted = 0, fifthEnds = 0, ends = 0;
    std::string droneAt;
    for ( int seed = 1; seed <= 10; ++seed )
    {
        ParamStore p;
        p.parseText( seed % 2 ? "compose.style=Melodic" : "compose.style=Cosmic" );
        const Score sc = composePiece( p, static_cast<uint64_t>( seed ), 12.0 );
        auto        keyAt = [&]( double beat )
        {
            int k = 0;
            for ( const RackEvent &e : sc.m_rack )
                if ( e.m_op == RackOpE::KEY && e.m_beat <= beat ) k = e.m_value;
            return k;
        };
        for ( const auto &r : sc.m_rootShifts )
        {
            const int m = r.second - keyAt( r.first );
            if ( m != 0 && m != 7 && m != 5 && m != -3 ) ++badMoves;
        }
        for ( const NoteEvent &n : sc.m_notes )
            if ( n.m_part == PartE::DRONE )
            {
                // On the centre while that is a tone of the chord, else on the chord's root (droneRoots, 29.12.2026).
                const int       off = pitchClass( n.m_pitch - sc.m_keyRoot - keyAt( n.m_beat ) );
                const int       shift = sc.rootAt( n.m_beat ) - keyAt( n.m_beat );
                const int       apart = sc.chordAt( n.m_beat ) - sc.harmonyAt( n.m_beat );   // (the bass's an octave down)
                const CoreTones core = coreTones( sc.scaleAt( n.m_beat, 0 ), sc.chordAt( n.m_beat ),
                                                  apart % scaleSize( sc.scaleAt( n.m_beat, 0 ) ) != 0
                                                      ? ChordKindE::TRIAD   // a bed that stands still, a pedal point
                                                      : static_cast<ChordKindE>( sc.kindAt( n.m_beat ) ) );
                // (Nor a semitone beside a tone of the chords that go over a pedal point, 01.01.2027.)
                const CoreTones over = coreTones( sc.scaleAt( n.m_beat, 0 ), sc.harmonyAt( n.m_beat ),
                                                  static_cast<ChordKindE>( sc.kindAt( n.m_beat ) ) );
                const bool      stays = core.has( -shift ) && !over.has( 1 - shift ) && !over.has( -1 - shift );
                if ( off != ( stays ? 0 : pitchClass( shift + core.m_tone[0] ) ) )
                {
                    if ( droneOff++ == 0 )
                        droneAt = fmt( "the first at beat %.0f: %d over the key, shift %d, the bass's degree %d, the "
                                       "chords' %d, kind %d, mode %d",
                                       n.m_beat, off, shift, sc.chordAt( n.m_beat ), sc.harmonyAt( n.m_beat ),
                                       sc.kindAt( n.m_beat ), sc.scaleAt( n.m_beat, 0 ) );
                }
            }
        for ( const auto &e : sc.m_scaleShifts ) shifted += e.second != sc.m_scaleShifts.front().second ? 1 : 0;
        // The last chord of the piece: the open fifth on the centre.
        double last = -1.0;
        for ( const NoteEvent &n : sc.m_notes )
            if ( n.m_part == PartE::STRINGS || n.m_part == PartE::TAPE_KEYS ) last = std::max( last, n.m_beat );
        if ( last > 0.8 * sc.m_lengthBeats )
        {
            ++ends;
            bool open = true;
            for ( const NoteEvent &n : sc.m_notes )
                if ( ( n.m_part == PartE::STRINGS || n.m_part == PartE::TAPE_KEYS ) && n.m_beat >= last - 0.1 )
                {
                    const int pc = pitchClass( n.m_pitch - sc.m_keyRoot - keyAt( n.m_beat ) );
                    open = open && ( pc == 0 || pc == 7 );
                }
            fifthEnds += open ? 1 : 0;
        }
    }
    check( badMoves == 0, "the transposer moves only by a fifth up, a fourth up or a minor third down",
           fmt( "%d other moves", badMoves ) );
    check( droneOff == 0, "the drone stays on the centre while the chord has it, else it goes along with the root",
           fmt( "%d drone notes elsewhere; %s", droneOff, droneAt.c_str() ) );
    check( ends >= 3 && fifthEnds == ends, "the piece ends on the open fifth", fmt( "%d of %d", fifthEnds, ends ) );
    check( shifted > 0, "a parallel change of mode at some peak", fmt( "%d changes of mode in ten pieces", shifted ) );
}

/**
 * The sequencing after the style guide (Rack.h, 4.x): the figures, their rests and accents, the ratchets, the
 * probability gates, the doubled pulse, the thinning; in a piece, ratchets only on the plateau and at the peak.
 */
void testSequencing()
{
    section( "sequencing after the style guide" );
    // Figures: every archetype turns up; the first step sounds on the root or the fifth; rests and accents per eight.
    std::set<int> seen;
    int           badFirst = 0, badRests = 0, badAccents = 0, rows = 0, answers = 0, tritones = 0;
    for ( int seed = 1; seed <= 60; ++seed )
    {
        ParamStore p;
        p.parseText( seed % 3 == 0 ? "compose.scale=Phrygian" : "compose.scale=Dorian" );
        Rack r;
        r.setup( p, static_cast<uint64_t>( seed ) );
        r.generate( 0, RowRoleE::BASS );
        r.generate( 1, RowRoleE::COUNTER );
        r.generate( 2, RowRoleE::WALK );
        for ( int row = 0; row < 3; ++row )
        {
            const Step   *st = r.steps( row );
            const FigureE f = r.figure( row );
            seen.insert( static_cast<int>( f ) );
            ++rows;
            // A canon a fifth up answers every tone by its fifth or its fourth, never by a tritone.
            if ( f == FigureE::CANON && row > 0 )
            {
                const int   scale = p.getInt( p.id( ModuleE::COMPOSE, 0, compose::SCALE ) );
                const Step *before = r.steps( row - 1 );
                int         up = 0, bad = 0;
                for ( int i = 0; i < 4; ++i )
                {
                    const int d = st[i].m_degree - before[i].m_degree;
                    up += d == 3 || d == 4 ? 1 : 0;
                    bad += scaleSemitones( scale, st[i].m_degree ) - scaleSemitones( scale, before[i].m_degree ) == 6;
                }
                if ( up == 4 ) ++answers, tritones += bad;
            }
            if ( f != FigureE::CANON && ( !st[0].m_gate || ( st[0].m_degree != 0 && st[0].m_degree != 4 ) ) )
                ++badFirst;
            for ( int b = 0; b < 16; b += 8 )
            {
                int rests = 0;
                for ( int i = b; i < b + 8; ++i ) rests += st[i].m_gate ? 0 : 1;
                if ( f != FigureE::CANON && ( row == 0 ? rests > 2 : ( rests < 1 || rests > 3 ) ) ) ++badRests;
                if ( !st[b].m_accent ) ++badAccents;
            }
        }
    }
    check( seen.size() == static_cast<size_t>( FigureE::COUNT ), "every figure turns up",
           fmt( "%zu of %d", seen.size(), static_cast<int>( FigureE::COUNT ) ) );
    check( badFirst == 0 && badRests == 0 && badAccents == 0,
           "root or fifth first, the rests and accents of each eight",
           fmt( "%d first steps, %d rest counts, %d accents wrong of %d rows", badFirst, badRests, badAccents, rows ) );
    check( answers > 0 && tritones == 0, "a canon a fifth up is answered tonally, without a tritone",
           fmt( "%d tritones in %d canons", tritones, answers ) );

    // A row played with rack events: ratchets, the doubled pulse, the thinning.
    auto play = []( const std::vector<RackEvent> &events, const char *extra )
    {
        ParamStore p;
        p.parseText( std::string( "row1.active=1 row1.length=8 row1.division=1/16 row1.mutation=0 " ) + extra );
        Score s;
        s.clear( 120.0 );
        Rack r;
        r.setup( p, 5 );
        r.generate( 0, RowRoleE::COUNTER );
        s.m_rack = events;
        r.run( s, 64.0 );
        s.sort();
        return s;
    };
    auto notesIn = []( const Score &s, double from, double to )
    {
        int n = 0;
        for ( const NoteEvent &e : s.m_notes ) n += e.m_beat >= from && e.m_beat < to ? 1 : 0;
        return n;
    };
    const Score plain = play( {}, "" );
    const Score ratch = play( { { 32.0, 0, RackOpE::RATCHET, 2 } }, "" );
    double      closest = 1.0;
    for ( size_t i = 1; i < ratch.m_notes.size(); ++i )
        if ( ratch.m_notes[i].m_beat >= 32.0 )
            closest = std::min( closest, ratch.m_notes[i].m_beat - ratch.m_notes[i - 1].m_beat );
    check( notesIn( ratch, 0.0, 32.0 ) == notesIn( plain, 0.0, 32.0 ) &&
               notesIn( ratch, 32.0, 64.0 ) > notesIn( plain, 32.0, 64.0 ) && closest < 0.2,
           "ratchets split steps into quick triggers from their event on",
           fmt( "%d against %d notes after it, closest %.3f beats", notesIn( ratch, 32.0, 64.0 ),
                notesIn( plain, 32.0, 64.0 ), closest ) );
    const Score doubled =
        play( { { 32.0, 0, RackOpE::DIVISION, static_cast<int>( RowDivisionE::THIRTY_SECOND ) } }, "" );
    check( notesIn( doubled, 0.0, 32.0 ) == notesIn( plain, 0.0, 32.0 ) &&
               notesIn( doubled, 32.0, 64.0 ) > notesIn( plain, 32.0, 64.0 ) * 3 / 2,
           "a new division doubles the pulse from its event on",
           fmt( "%d against %d notes", notesIn( doubled, 32.0, 64.0 ), notesIn( plain, 32.0, 64.0 ) ) );
    std::vector<RackEvent> thin;
    for ( double b = 16.0; b < 48.0; b += 4.0 ) thin.push_back( { b, 0, RackOpE::THIN, 1 } );
    const Score thinned = play( thin, "" );
    bool        downbeats = true;
    for ( const NoteEvent &e : plain.m_notes )
        if ( std::fmod( e.m_beat, 2.0 ) == 0.0 )
        {
            bool found = false;
            for ( const NoteEvent &t : thinned.m_notes ) found = found || t.m_beat == e.m_beat;
            downbeats = downbeats && found;
        }
    check( notesIn( thinned, 48.0, 64.0 ) < notesIn( plain, 48.0, 64.0 ) && downbeats,
           "the thinned row loses steps but never its first",
           fmt( "%d against %d notes at the end", notesIn( thinned, 48.0, 64.0 ), notesIn( plain, 48.0, 64.0 ) ) );
    // Probability gates in Modern: a step that sounds on some rounds and not on others.
    {
        ParamStore p;
        p.parseText( "compose.style=Modern row3.active=1 row3.length=16 row3.division=1/16 row3.mutation=0" );
        int chancy = 0, varied = 0;
        for ( int seed = 1; seed <= 20; ++seed )
        {
            Rack r;
            r.setup( p, static_cast<uint64_t>( seed ) );
            r.generate( 2, RowRoleE::COUNTER );
            for ( int i = 0; i < 16; ++i ) chancy += r.steps( 2 )[i].m_chance < 1.0f && r.steps( 2 )[i].m_gate ? 1 : 0;
            Score s;
            s.clear( 120.0 );
            r.run( s, 64.0 );
            s.sort();
            int count[16] = {};
            for ( const NoteEvent &e : s.m_notes )
                if ( e.m_part == PartE::ROW3 ) ++count[static_cast<int>( std::lround( e.m_beat * 4.0 ) ) % 16];
            for ( int i = 0; i < 16; ++i ) varied += count[i] > 0 && count[i] < 16 ? 1 : 0;
        }
        check( chancy > 0 && varied > 0, "probability gates: steps that sound on some rounds only",
               fmt( "%d chance steps, %d varied", chancy, varied ) );
    }

    // In a piece: ratchets only on the plateau (the lead's section) and at the peak.
    int outside = 0, ratchets = 0;
    for ( int seed = 1; seed <= 6; ++seed )
    {
        ParamStore p;
        p.parseText( "compose.style=Melodic" );
        const Score                            sc = composePiece( p, static_cast<uint64_t>( seed ), 12.0 );
        std::vector<std::pair<double, double>> allowed;
        for ( size_t m = 0; m < sc.m_markers.size(); ++m )
        {
            const std::string &t = sc.m_markers[m].m_text;
            if ( t.rfind( "Lead", 0 ) == 0 || t.rfind( "Hoehepunkt", 0 ) == 0 )
                allowed.push_back( { sc.m_markers[m].m_beat,
                                     m + 1 < sc.m_markers.size() ? sc.m_markers[m + 1].m_beat : sc.m_lengthBeats } );
        }
        double last[Rows];
        for ( double &l : last ) l = -10.0;
        for ( const NoteEvent &n : sc.m_notes )
        {
            const int r = static_cast<int>( n.m_part ) - static_cast<int>( PartE::ROW1 );
            if ( r < 0 || r >= Rows ) continue;
            if ( n.m_beat - last[r] < 0.2 && n.m_beat - last[r] > 1e-6 )
            {
                ++ratchets;
                bool in = false;
                for ( const auto &a : allowed ) in = in || ( n.m_beat >= a.first && n.m_beat < a.second + 0.5 );
                outside += in ? 0 : 1;
            }
            last[r] = n.m_beat;
        }
    }
    check( ratchets > 0 && outside == 0, "ratchets only on the plateau and at the peak",
           fmt( "%d ratchet triggers, %d elsewhere", ratchets, outside ) );
}

/**
 * Friction and tune (23.12.2026): no chord with two tones a semitone apart, the planes on one chord plan, the rows
 * and the lead bent to the chords; a lead that comes back to its theme.
 */
void testFrictionAndTheme()
{
    section( "friction and theme" );
    int rubbing = 0;
    for ( int scale = 0; scale < Scales; ++scale )
        for ( int d = 0; d < scaleSize( scale ); ++d )
            for ( int k = 0; k <= static_cast<int>( ChordKindE::SEVENTH ); ++k )
            {
                const std::vector<int> v = chordTones( scale, d, static_cast<ChordKindE>( k ) );
                for ( size_t a = 0; a < v.size(); ++a )
                    for ( size_t b = 0; b < a; ++b )
                    {
                        const int iv = pitchClass( v[a] - v[b] );
                        rubbing += iv == 1 || iv == 11 ? 1 : 0;
                    }
            }
    check( rubbing == 0, "no chord holds two tones a semitone apart", fmt( "%d pairs", rubbing ) );

    // A new seed's key and mode: every key comes, Aeolian most often, no Locrian.
    int keys[12] = {}, modes[Scales] = {};
    Rng draw;
    draw.seed( 23 );
    for ( int k = 0; k < 600; ++k )
    {
        const auto d = drawKeyAndScale( static_cast<StyleE>( k % 5 ), draw );
        ++keys[d.first];
        ++modes[d.second];
    }
    check( *std::min_element( keys, keys + 12 ) > 10 && modes[7] == 0 &&
               modes[0] == *std::max_element( modes, modes + Scales ),
           "a new seed draws every key, and Aeolian most often", fmt( "%d of 600 Aeolian", modes[0] ) );

    ParamStore p;
    double     common = 0.0, rubs = 0.0;
    for ( int seed = 1; seed <= 10; ++seed )
    {
        p.set( p.id( ModuleE::COMPOSE, 0, compose::STYLE ), static_cast<float>( seed % 5 ) );
        const Score sc = composePiece( p, static_cast<uint64_t>( seed ), 8.0 );
        for ( const NoteEvent &h : sc.m_notes )
        {
            const bool held = h.m_part == PartE::TAPE_KEYS || h.m_part == PartE::STRINGS || h.m_part == PartE::PAD;
            if ( !held || h.m_length < 1.0 ) continue;
            for ( const NoteEvent &n : sc.m_notes )
            {
                if ( &n == &h || n.m_part > PartE::PAD ) continue;
                const double both =
                    std::min( h.m_beat + h.m_length, n.m_beat + n.m_length ) - std::max( h.m_beat, n.m_beat );
                if ( both <= 0.06 ) continue;
                const int d = std::abs( h.m_pitch - n.m_pitch );
                common += both;
                rubs += ( d % 12 == 1 || d % 12 == 11 ) && d <= 26 ? both : 0.0;
            }
        }
    }
    check( common > 0.0 && rubs < 0.005 * common, "hardly a semitone against a held chord, in ten pieces",
           fmt( "%.2f %% of the time two notes share", 100.0 * rubs / std::max( common, 1e-9 ) ) );

    // The theme: the rhythm of the head at the start of most of the units of two bars, in every key of the draw.
    int units = 0, heads = 0;
    for ( int seed = 1; seed <= 8; ++seed )
    {
        Rng rng;
        rng.seed( static_cast<uint64_t>( seed ) );
        const LeadTheme theme = drawTheme( 0, 0.5f, rng );
        LeadPlan        lp;
        lp.m_theme = &theme;
        Score s;
        s.clear( 120.0 );
        writeLead( s, lp, 0.0, 256.0, rng );
        std::map<int, std::vector<double>> bars;
        for ( const NoteEvent &n : s.m_notes )
            if ( !n.m_slide )
                bars[static_cast<int>( n.m_beat / BeatsPerBar )].push_back( std::fmod( n.m_beat, BeatsPerBar ) );
        std::vector<double> want;
        for ( const ThemeNote &n : theme.m_head )
            if ( n.m_beat < BeatsPerBar ) want.push_back( n.m_beat );
        for ( const auto &b : bars )
        {
            if ( b.first % 2 != 0 ) continue;
            ++units;
            bool same = b.second.size() == want.size();
            for ( size_t k = 0; same && k < want.size(); ++k ) same = std::abs( b.second[k] - want[k] ) < 0.35;
            heads += same ? 1 : 0;
        }
    }
    check( units > 60 && heads * 10 >= units * 7, "the lead comes back to its theme",
           fmt( "%d of %d units of two bars open with it", heads, units ) );
}

/**
 * Form, space and lead after the style guide (3.8, 5.3, 7.3): phrases of two to sixteen bars, not all as long
 * (29.12.2026: four and eight bars were nine in ten), with a breath of a beat every eight bars at least and rests of
 * two bars and more between them, ending on the fifth or the minor third, a little behind the beat; the drums between
 * 20 and 90 % of the piece; the bass dry; the hall shorter at the peak than in the spaces.
 */
void testFormAndSpace()
{
    section( "form, space and lead after the style guide" );
    LeadPlan lp;
    lp.m_keyRoot = 9;
    lp.m_scale = 0;
    Score ls;
    ls.clear( 120.0 );
    Rng rng;
    rng.seed( 31 );
    writeLead( ls, lp, 0.0, 4.0 * 128, rng );
    ls.sort();
    int           phrases = 0, longPhrases = 0, shortRests = 0, endings = 0, goodEndings = 0, early = 0;
    double        phraseStart = -1.0, lastEnd = -100.0, breath = 0.0, breathless = 0.0;
    int           lastPitch = -1;
    std::set<int> lengths;
    auto   closePhrase = [&]()
    {
        if ( phraseStart < 0.0 ) return;
        ++phrases;
        if ( lastEnd - phraseStart > 16 * 4.0 + 5.0 ) ++longPhrases;
        lengths.insert( static_cast<int>( std::lround( ( lastEnd - phraseStart ) / 8.0 ) ) );
        ++endings;
        const int pc = pitchClass( lastPitch - 9 );
        goodEndings += pc == 7 || pc == 3 ? 1 : 0;
    };
    for ( const NoteEvent &n : ls.m_notes )
    {
        if ( n.m_beat - lastEnd > 4.0 )
        {
            closePhrase();
            // (Two bars less a pickup.)
            if ( phraseStart >= 0.0 && n.m_beat - lastEnd < 2 * 4.0 - 1.5 ) ++shortRests;
            phraseStart = n.m_beat;
        }
        if ( n.m_beat - lastEnd > 0.75 ) breath = n.m_beat;
        breathless = std::max( breathless, n.m_beat + n.m_length - breath );
        const double off = std::fmod( n.m_beat, 0.25 );
        if ( off < 0.014 || off > 0.05 ) ++early;
        lastEnd = std::max( lastEnd, n.m_beat + n.m_length );
        lastPitch = n.m_pitch;
    }
    closePhrase();
    check( phrases >= 6 && longPhrases == 0 && shortRests == 0 && breathless <= 8 * 4.0 + 5.0 && lengths.size() >= 3,
           "lead phrases of two to sixteen bars, a breath in the long ones, rests of two or more",
           fmt( "%d phrases of %zu lengths, %d too long, %d rests too short, %.1f bars without a breath", phrases,
                lengths.size(), longPhrases, shortRests, breathless / 4.0 ) );
    check( goodEndings * 10 >= endings * 9, "the phrases end on the fifth or the minor third",
           fmt( "%d of %d", goodEndings, endings ) );
    check( early == 0, "the lead a little behind the beat", fmt( "%d notes on or before the grid", early ) );

    int drumsOutside = 0, drumPieces = 0, dryBass = 0, pieces = 0, hallShrinks = 0;
    for ( int seed = 1; seed <= 8; ++seed )
    {
        ParamStore p;
        p.parseText( "compose.style=Melodic" );
        const Score sc = composePiece( p, static_cast<uint64_t>( seed ), 14.0 );
        ++pieces;
        // Since 29.12.2026 the kick comes four bars after the second row (it was a fifth of the piece).
        std::vector<double> starts;
        for ( const RackEvent &e : sc.m_rack )
            if ( e.m_op == RackOpE::START ) starts.push_back( e.m_beat );
        std::sort( starts.begin(), starts.end() );
        const double bed = ( starts.size() > 1 ? starts[1] : 0.2 * sc.m_lengthBeats ) + 4 * BeatsPerBar;
        bool         drums = false;
        for ( const NoteEvent &n : sc.m_notes )
            if ( n.m_part == PartE::DRUMS )
            {
                drums = true;
                drumsOutside += n.m_beat < bed - 1e-6 || n.m_beat > 0.9 * sc.m_lengthBeats ? 1 : 0;
            }
        drumPieces += drums ? 1 : 0;
        const int echo = p.id( ModuleE::ROW, 0, row::ECHO_SEND );
        dryBass += p.fromNormalised( echo, p.toNormalised( echo, knobAt( p, sc, echo ) ) +
                                               sc.gestureOffset( echo, 1.0 ) ) < 0.01f
                       ? 1
                       : 0;
        const int hall = p.id( ModuleE::REVERB, 0, reverb::DECAY );
        double    peakEnd = -1.0, atmoMid = -1.0;
        for ( size_t m = 0; m < sc.m_markers.size(); ++m )
        {
            const double next = m + 1 < sc.m_markers.size() ? sc.m_markers[m + 1].m_beat : sc.m_lengthBeats;
            if ( sc.m_markers[m].m_text.rfind( "Hoehepunkt", 0 ) == 0 && peakEnd < 0.0 ) peakEnd = next - 1.0;
            if ( sc.m_markers[m].m_text.rfind( "Atmo", 0 ) == 0 ) atmoMid = next - 1.0;
        }
        if ( peakEnd > 0.0 && atmoMid > 0.0 && sc.gestureOffset( hall, peakEnd ) < sc.gestureOffset( hall, atmoMid ) )
            ++hallShrinks;
    }
    check( drumPieces > 0 && drumsOutside == 0, "the pulse and the drums from four bars after the second row to 90 % of the piece",
           fmt( "%d pieces with drums, %d hits outside", drumPieces, drumsOutside ) );
    // (01.01.2027: a style of one's own with Drums at 0 had the pulse all the same.)
    int kicks = 0;
    for ( int seed = 1; seed <= 10; ++seed )
    {
        ParamStore p;
        copyToCustom( styleProfile( static_cast<StyleE>( seed % 5 ) ), p );
        p.parseText( fmt( "compose.style=%s; custom.use=1; custom.drums=0", StyleNames[seed % 5] ) );
        const Score sc = composePiece( p, static_cast<uint64_t>( seed ), 10.0 );
        for ( const NoteEvent &n : sc.m_notes ) kicks += n.m_part == PartE::DRUMS ? 1 : 0;
    }
    check( kicks == 0, "a style with Drums at 0 has neither a kit nor a pulse", fmt( "%d hits in ten pieces", kicks ) );
    check( dryBass == pieces, "the bass without echo", fmt( "%d of %d", dryBass, pieces ) );
    check( hallShrinks == pieces, "the hall shorter at the peak than in the atmosphere",
           fmt( "%d of %d", hallShrinks, pieces ) );
}

/**
 * The knobs from piece to piece (25.12.2026): in the plugin a piece's settings go on the knobs and the next piece is
 * composed from them. Composed so or from fresh knobs, a piece sets the same -- the presets' loudness trims stood on the
 * faders until then and added up from piece to piece. The engine adds them now (Engine::played): the voice plays with its
 * preset's trim, the fader stays where the mix has it, the second phase's sequence comes with its own, and a preset put on
 * by hand brings its own until the composer changes that voice's sound.
 */
void testComposeAgain()
{
    section( "the knobs from piece to piece" );
    auto        fresh = std::make_unique<ParamStore>(), shown = std::make_unique<ParamStore>();
    int         differ = 0, settings = 0;
    std::string first;
    for ( uint64_t seed = 1; seed <= 10; ++seed )
    {
        auto start = []( const Score &s )
        {
            std::map<int, float> m;
            for ( const KnobSet &k : s.m_knobs )
                if ( k.m_beat <= 1e-9 ) m[k.m_param] = k.m_value;
            return m;
        };
        const int style = fresh->id( ModuleE::COMPOSE, 0, compose::STYLE );
        fresh->set( style, static_cast<float>( seed % 5 ) );
        shown->set( style, static_cast<float>( seed % 5 ) );
        const Score                a = composePiece( *fresh, seed, 8.0 ), b = composePiece( *shown, seed, 8.0 );
        const std::map<int, float> ka = start( a ), kb = start( b );
        bool                       same = ka.size() == kb.size() && a.m_notes.size() == b.m_notes.size();
        for ( const auto &[id, v] : ka )
        {
            ++settings;
            const auto it = kb.find( id );
            if ( it != kb.end() && std::fabs( it->second - v ) <= 1e-3f * ( 1.0f + std::fabs( v ) ) ) continue;
            same = false;
            if ( first.empty() )
                first = fmt( "; first: seed %d, %s", static_cast<int>( seed ), fresh->key( id ).c_str() );
        }
        differ += same ? 0 : 1;
        for ( const auto &[id, v] : kb ) shown->set( id, v );
    }
    check( differ == 0, "a piece composed after others sets the same as one composed from fresh knobs",
           fmt( "%d of 10 pieces differ, %d settings compared%s", differ, settings, first.c_str() ) );

    // The trims as they are played: at the start, in the second phase, after a jump back, under a hand's preset.
    ParamStore p;
    Score      s;
    double     second = -1.0;
    for ( uint64_t seed = 1; seed <= 40 && second < 0.0; ++seed )
    {
        s = composePiece( p, seed, 20.0 );
        for ( const SoundPick &k : s.m_sounds )
            if ( k.m_beat > 1e-9 && second < 0.0 ) second = k.m_beat;
    }
    auto e = std::make_unique<Engine>();
    e->prepare( 48000.0, 256 );
    e->load( s );
    std::vector<float> L( 256 ), R( 256 );
    auto               off = [&]( double beat )
    {
        // How many voices do not play their preset's trim at @p beat.
        e->seek( beat );
        e->process( L.data(), R.data(), 256 );
        std::map<int, float> want;
        for ( const SoundPick &k : s.m_sounds )
        {
            const auto m = static_cast<ModuleE>( k.m_module );
            if ( k.m_beat <= beat + 1e-9 )
                want[presetLevel( e->params(), m, k.m_instance )] =
                    factoryPresets( m )[static_cast<size_t>( k.m_preset )].m_trimDb;
        }
        int wrong = 0;
        for ( const auto &[id, trim] : want )
        {
            const float moved = e->playedNow( id );
            const bool  shut = moved <= e->params().desc( id ).m_minValue;
            wrong += std::fabs( e->played( id ) - moved - ( shut ? 0.0f : trim ) ) > 0.01f;
        }
        return want.empty() ? 99 : wrong;
    };
    const int atStart = off( 0.0 ), later = second > 0.0 ? off( second + 1.0 ) : 99, back = off( 0.0 );
    check( atStart == 0 && later == 0 && back == 0,
           "every voice plays with its preset's trim, the second phase's too, and after a jump back",
           fmt( "%d, %d and %d voices off", atStart, later, back ) );
    const int row = e->params().id( ModuleE::ROW, 1, row::LEVEL ),
              lead = e->params().id( ModuleE::LEAD, 0, lead::LEVEL );
    e->setPresetTrim( row, 3.0f );
    e->setPresetTrim( lead, 3.0f );
    const float byHand = e->played( row ) - e->playedNow( row );
    e->load( s, false );   // (a new host tempo: the same piece again, the knobs as they are)
    const bool kept = e->presetTrim( row ) == 3.0f;
    e->seek( second + 1.0 );
    check( std::fabs( byHand - 3.0f ) < 0.01f && kept && std::isnan( e->presetTrim( row ) ) &&
               e->presetTrim( lead ) == 3.0f,
           "a preset put on by hand brings its own, until the composer changes that voice's sound",
           fmt( "%+.1f dB on the row", static_cast<double>( byHand ) ) );
}

/**
 * The layer moves of the long sections (25.12.2026, planLayerMoves): in every style a row falls silent for a few bars and
 * comes back, the bass leaves the sequence alone, the main sequence rests or goes an octave up; nothing that stops inside
 * a section stays away, the peak keeps its bass and its main sequence, and the same rows never play on for much longer
 * than the style lets them.
 */
void testLayerMoves()
{
    section( "the rows come and go within a section" );
    static const char *Styles[] = { "Cosmic", "Doom", "Melodic", "Modern", "Drift" };
    constexpr double   Bar = 4.0;
    int                rests[3] = {}, lifts = 0, lost = 0, holes = 0, tooLong = 0;
    std::string        text, first;
    for ( int st = 0; st < 5; ++st )
    {
        std::vector<int> longest;
        for ( uint64_t seed = 1; seed <= 8; ++seed )
        {
            ParamStore p;
            p.parseText( std::string( "compose.style=" ) + Styles[st] );
            Score s = composePiece( p, seed, 20.0 );
            s.sort();
            auto sectionAt = [&]( double beat )
            {
                std::string name;
                for ( const Marker &m : s.m_markers )
                    if ( m.m_beat <= beat + 1e-6 ) name = m.m_text;
                return name;
            };
            auto border = [&]( double beat )
            {
                for ( const Marker &m : s.m_markers )
                    if ( std::abs( m.m_beat - beat ) < 1e-6 ) return true;
                return false;
            };
            // The rows that play in every bar, by the rack's own switches.
            const int         bars = static_cast<int>( s.m_lengthBeats / Bar );
            std::vector<int>  mask( static_cast<size_t>( std::max( 1, bars ) ), 0 );
            std::vector<bool> on( Rows, false );
            bool              lifted = false;
            size_t            e = 0;
            for ( int bar = 0; bar < bars; ++bar )
            {
                for ( ; e < s.m_rack.size() && s.m_rack[e].m_beat <= Bar * bar + 1e-6; ++e )
                {
                    const RackEvent &r = s.m_rack[e];
                    if ( r.m_row < 0 || r.m_row >= Rows - 1 ) continue;   // (the transposer is not heard)
                    if ( r.m_op == RackOpE::START ) on[static_cast<size_t>( r.m_row )] = true;
                    if ( r.m_op == RackOpE::TRANSPOSE && r.m_row == 1 )
                    {
                        lifted = r.m_value == 12;
                        lifts += lifted;
                    }
                    if ( r.m_op != RackOpE::STOP || !on[static_cast<size_t>( r.m_row )] ) continue;
                    on[static_cast<size_t>( r.m_row )] = false;
                    // (In the coda and in the afterglow before it they go for good, one after the other.)
                    if ( border( r.m_beat ) || sectionAt( r.m_beat ).rfind( "Ausklang", 0 ) == 0 ||
                         ( s.m_markers.size() > 1 && sectionAt( r.m_beat ).rfind( "Abbau", 0 ) == 0 &&
                           r.m_beat >= s.m_markers[s.m_markers.size() - 2].m_beat ) )
                        continue;
                    double back = -1.0;
                    for ( const RackEvent &later : s.m_rack )
                        if ( back < 0.0 && later.m_row == r.m_row && later.m_op == RackOpE::START &&
                             later.m_beat > r.m_beat )
                            back = later.m_beat;
                    ++rests[std::min( r.m_row, 2 )];
                    lost += back < 0.0 || back > r.m_beat + 8.0 * Bar + 1e-6;
                }
                for ( int r = 0; r < Rows - 1; ++r )
                    if ( on[static_cast<size_t>( r )] ) mask[static_cast<size_t>( bar )] |= 1 << r;
                if ( lifted && mask[static_cast<size_t>( bar )] != 0 ) mask[static_cast<size_t>( bar )] |= 1 << Rows;
            }
            int run = 0, best = 0, end = 0;
            for ( int bar = 0; bar < bars; ++bar )
            {
                const int m = mask[static_cast<size_t>( bar )];
                run = m != 0 && bar > 0 && m == mask[static_cast<size_t>( bar - 1 )] ? run + 1 : ( m != 0 ? 1 : 0 );
                if ( run > best ) best = run, end = bar;
                const std::string name = sectionAt( Bar * bar );
                if ( name.rfind( "Hoehepunkt", 0 ) != 0 ) continue;
                holes += ( m & 1 ) == 0 || ( p.getInt( p.id( ModuleE::ROW, 1, row::ACTIVE ) ) > 0 && ( m & 2 ) == 0 );
            }
            longest.push_back( best );
            const double still = styleProfile( static_cast<StyleE>( st ) ).m_stillBars;
            if ( best > 2.0 * still + 8.0 )
            {
                ++tooLong;
                if ( first.empty() )
                    first = fmt( "; first %s, seed %d: %d bars to bar %d (%s)", Styles[st], static_cast<int>( seed ),
                                 best, end + 1, sectionAt( Bar * end ).c_str() );
            }
        }
        std::sort( longest.begin(), longest.end() );
        text += fmt( "%s%s %d..%d..%d", st ? ", " : "", Styles[st], longest.front(), longest[longest.size() / 2],
                     longest.back() );
    }
    check( rests[0] >= 5 && rests[1] >= 5 && rests[2] >= 15 && lifts >= 3,
           "the bass, the main sequence and the counter rows rest, and the sequence is lifted",
           fmt( "%d, %d and %d rests, %d lifts in 40 pieces", rests[0], rests[1], rests[2], lifts ) );
    check( lost == 0, "whoever rests inside a section is back within eight bars", fmt( "%d are not", lost ) );
    check( holes == 0, "the peak keeps its bass and its main sequence", fmt( "%d bars without", holes ) );
    check( tooLong <= 2, "the same rows never play on for long",
           fmt( "%d of 40 pieces too long; %s", tooLong, text.c_str() ) + first );
}

/**
 * The style guide's further rules: shifts by a third between the phases, a mode of its own for a later phase
 * (the suite's parts), quantised random steps.
 */
void testGuideExtras()
{
    section( "the style guide's further rules" );
    std::set<int> moves;
    for ( int seed = 1; seed <= 200; ++seed )
    {
        Rng rng;
        rng.seed( static_cast<uint64_t>( seed ) );
        const PieceForm f = drawForm( styleProfile( StyleE::DRIFT ), 20.0, 100.0, rng );
        for ( int k : f.m_phaseKey ) moves.insert( k );
    }
    check( moves.count( -3 ) == 1 && moves.count( 4 ) == 1,
           "later phases shift by a third as well (a minor third down, a major third up)",
           fmt( "%zu different keys", moves.size() ) );
    int ownMode = 0, multi = 0;
    for ( int seed = 1; seed <= 40; ++seed )
    {
        ParamStore p;
        p.parseText( "compose.style=Doom" );
        const Score sc = composePiece( p, static_cast<uint64_t>( seed ), 20.0 );
        for ( const Marker &m : sc.m_markers )
            if ( m.m_text == "Einsatz 2" )
            {
                ++multi;
                ownMode += sc.scaleAt( m.m_beat + 0.01, 0 ) != sc.scaleAt( 0.0, 0 ) ? 1 : 0;
            }
    }
    check( ownMode > 0, "a later phase in a mode of its own", fmt( "%d of %d second phases", ownMode, multi ) );
    // Random steps: a new note through the quantiser each time round, always in the mode.
    {
        ParamStore p;
        p.parseText( "compose.style=Drift row3.active=1 row3.length=16 row3.division=1/16 row3.mutation=0" );
        int randomSteps = 0, varied = 0, outside = 0;
        for ( int seed = 1; seed <= 20; ++seed )
        {
            Rack r;
            r.setup( p, static_cast<uint64_t>( seed ) );
            r.generate( 2, RowRoleE::COUNTER );
            std::set<int> pitches[16];
            Score         sc;
            sc.clear( 120.0 );
            r.run( sc, 64.0 );
            for ( const NoteEvent &e : sc.m_notes )
            {
                pitches[static_cast<int>( std::lround( e.m_beat * 4.0 ) ) % 16].insert( e.m_pitch );
                outside += inScale( e.m_pitch, 9, 0 ) ? 0 : 1;
            }
            for ( int i = 0; i < 16; ++i )
            {
                if ( !r.steps( 2 )[i].m_random ) continue;
                ++randomSteps;
                varied += pitches[i].size() > 1 ? 1 : 0;
            }
        }
        check( randomSteps > 0 && varied * 2 > randomSteps && outside == 0,
               "random steps play new notes of the mode each time round",
               fmt( "%d random steps, %d varied, %d notes outside", randomSteps, varied, outside ) );
    }
    // The stereo field: the composer's pans, and the drone's slow wander in the engine.
    {
        ParamStore p;
        p.parseText( "compose.style=Melodic" );
        const Score sc = composePiece( p, 3, 10.0 );
        auto        panAt = [&]( ModuleE m, int inst, int index )
        {
            const int id = p.id( m, inst, index );
            return p.fromNormalised( id, p.toNormalised( id, knobAt( p, sc, id ) ) + sc.gestureOffset( id, 1.0 ) );
        };
        const float bass = panAt( ModuleE::ROW, 0, row::PAN ), third = panAt( ModuleE::ROW, 2, row::PAN );
        const float depth = panAt( ModuleE::DRONE, 0, lead::AUTO_PAN );
        check( std::fabs( bass ) < 0.01f && std::fabs( third ) >= 0.29f && depth > 0.3f,
               "the bass in the middle, a counter row out to the side, the drone wandering",
               fmt( "bass %.2f, row 3 %.2f, drone auto pan %.2f", bass, third, depth ) );
        Score one;
        one.clear( 120.0 );
        one.m_notes.push_back( { 0.0, 44.0, PartE::DRONE, 45, 0.8f, false, false } );
        one.m_lengthBeats = 44.0;
        Engine e;
        e.params().parseText( "drone.echo=0 drone.reverb=0 drone.pan=0 drone.auto_pan=1" );
        e.prepare( 48000.0, 256 );
        e.load( one );
        std::vector<float> L( 256 ), R( 256 );
        double             lo = 1.0, hi = 0.0, l = 0.0, r = 0.0;
        // Above 300 Hz, where the overtones wander: under 100 Hz the mix bus keeps everything mono.
        Svf hpl, hpr;
        hpl.setQ( 300.0f, 0.7071f, 48000.0f );
        hpr.copyCoefficients( hpl );
        for ( int done = 0, w = 0; done < 48000 * 21; done += 256 )
        {
            e.process( L.data(), R.data(), 256 );
            for ( int i = 0; i < 256; ++i )
            {
                float a, b, xl, xr;
                hpl.tick( L[i], a, b, xl );
                hpr.tick( R[i], a, b, xr );
                l += double( xl ) * xl;
                r += double( xr ) * xr;
            }
            if ( ++w == 187 )
            {   // about a second
                if ( done > 48000 )
                {
                    lo = std::min( lo, l / ( l + r + 1e-30 ) );
                    hi = std::max( hi, l / ( l + r + 1e-30 ) );
                }
                l = r = 0.0;
                w = 0;
            }
        }
        check( hi - lo > 0.4, "the drone's auto pan moves it across the field",
               fmt( "left share %.2f .. %.2f", lo, hi ) );
    }
    // The album: interludes without rows between the long pieces, the middle piece Phrygian, the last one Dorian.
    {
        ParamStore p;
        p.parseText( "compose.style=Melodic compose.scale=Aeolian compose.album=1" );
        const Score                            sc = composeConcert( p, 9, 70.0 );
        std::vector<std::pair<double, double>> inter;
        std::vector<double>                    pieceStarts;
        for ( size_t m = 0; m < sc.m_markers.size(); ++m )
        {
            const std::string &t = sc.m_markers[m].m_text;
            if ( t.rfind( "Zwischenspiel", 0 ) == 0 && t.find( ':' ) == std::string::npos )
            {
                double end = sc.m_lengthBeats;
                for ( size_t k = m + 1; k < sc.m_markers.size(); ++k )
                    if ( sc.m_markers[k].m_text.rfind( "Stueck", 0 ) == 0 )
                    {
                        end = sc.m_markers[k].m_beat;
                        break;
                    }
                inter.push_back( { sc.m_markers[m].m_beat, end } );
            }
            if ( t.rfind( "Stueck", 0 ) == 0 && t.find( ": Atmo" ) != std::string::npos )
                pieceStarts.push_back( sc.m_markers[m].m_beat );
        }
        int rowNotes = 0;
        for ( const NoteEvent &n : sc.m_notes )
        {
            const int r = static_cast<int>( n.m_part ) - static_cast<int>( PartE::ROW1 );
            if ( r < 0 || r >= Rows ) continue;
            for ( const auto &iv : inter ) rowNotes += n.m_beat >= iv.first && n.m_beat < iv.second ? 1 : 0;
        }
        bool phrygian = false;
        for ( double b : pieceStarts ) phrygian = phrygian || sc.scaleAt( b + 1.0, 0 ) == 2;
        const bool dorianEnd = !pieceStarts.empty() && sc.scaleAt( pieceStarts.back() + 1.0, 0 ) == 1;
        check( !inter.empty() && rowNotes == 0 && phrygian && dorianEnd,
               "an album: interludes without rows, the darkest piece in the middle, an ethereal end",
               fmt( "%zu interludes, %d row notes in them, %zu pieces, Phrygian %d, Dorian at the end %d", inter.size(),
                    rowNotes, pieceStarts.size(), phrygian ? 1 : 0, dorianEnd ? 1 : 0 ) );
    }
    // The second echo: a row sent only into it comes back after its own time (an eighth: 0.5 beats), not before.
    {
        Score one;
        one.clear( 120.0 );
        one.m_notes.push_back( { 0.0, 0.1, PartE::ROW2, 57, 0.9f, false, false } );
        one.m_lengthBeats = 8.0;
        auto render = [&]( const char *setting )
        {
            Engine e;
            e.params().parseText(
                "row2.echo=0 row2.reverb=0 delay.time=1/8 delay.feedback=0.3 delay.return=0 master.level=0" );
            e.params().parseText( setting );
            e.prepare( 48000.0, 256 );
            e.load( one );
            std::vector<float> out, L( 256 ), R( 256 );
            for ( int done = 0; done < 48000 * 2; done += 256 )
            {
                e.process( L.data(), R.data(), 256 );
                for ( int i = 0; i < 256; ++i ) out.push_back( L[i] + R[i] );
            }
            return out;
        };
        const std::vector<float> dry = render( "row2.echo2=0" ), wet = render( "row2.echo2=1" );
        auto energy = [&](double b0, double b1) {   // of the difference, between two beats at 120 BPM
            double e = 0.0;
            for (size_t i = static_cast<size_t>(b0 * 24000.0); i < static_cast<size_t>(b1 * 24000.0) && i < wet.size(); ++i)
                e += double(wet[i] - dry[i]) * (wet[i] - dry[i]);
            return e;
        };
        const double before = energy( 0.1, 0.45 ), repeat = energy( 0.5, 0.8 );
        check( repeat > 1e-3 && repeat > 100.0 * before, "the second echo returns a row after its own time",
               fmt( "difference %.2g before the eighth, %.2g after it", before, repeat ) );
    }
}

/**
 * The loudness meter (Loudness.h) against the standards' own test signals: a 997 Hz sine at full scale in one
 * channel reads -3.01 LUFS (BS.1770-4); a sine at a quarter of the rate, sampled 45 degrees off its crests,
 * has samples at -3 dBFS and a true peak at 0 dBTP; identical channels correlate at +1, inverted ones at -1.
 */
void testLoudness()
{
    section( "loudness meter" );
    const int sr = 48000;
    auto      measure = [&]( auto gen )
    {
        LoudnessMeter m;
        m.prepare( sr );
        std::vector<float> L( sr ), R( sr );
        for ( int s = 0; s < 10; ++s )
        {
            for ( int i = 0; i < sr; ++i ) gen( s * sr + i, L[static_cast<size_t>( i )], R[static_cast<size_t>( i )] );
            m.process( L.data(), R.data(), sr );
        }
        return m.report();
    };
    const LoudnessReport one = measure(
        []( int i, float &l, float &r )
        {
            l = static_cast<float>( std::sin( 2.0 * 3.14159265358979 * 997.0 * i / 48000.0 ) );
            r = 0.0f;
        } );
    check( std::fabs( one.m_integrated + 3.01 ) < 0.1 && std::fabs( one.m_shortTermMax + 3.01 ) < 0.1 &&
               one.m_range < 0.1,
           "a full-scale 997 Hz sine in one channel reads -3.01 LUFS",
           fmt( "%.2f LUFS integrated, %.2f short-term, range %.2f LU", one.m_integrated, one.m_shortTermMax,
                one.m_range ) );
    const LoudnessReport quarter =
        measure( []( int i, float &l, float &r )
                 { l = r = static_cast<float>( std::sin( 3.14159265358979 * 0.5 * i + 3.14159265358979 * 0.25 ) ); } );
    check( std::fabs( quarter.m_truePeak ) < 0.3, "the true peak between the samples: 0 dBTP from samples at -3 dBFS",
           fmt( "%.2f dBTP", quarter.m_truePeak ) );
    const LoudnessReport same =
        measure( []( int i, float &l, float &r ) { l = r = 0.3f * static_cast<float>( std::sin( 0.05 * i ) ); } );
    const LoudnessReport inverted = measure(
        []( int i, float &l, float &r )
        {
            l = 0.3f * static_cast<float>( std::sin( 0.05 * i ) );
            r = -l;
        } );
    check( same.m_correlation > 0.999 && inverted.m_correlation < -0.999 && same.m_sideUnderMid > 100.0 &&
               inverted.m_sideUnderMid < -100.0,
           "the correlation and the side against the mid",
           fmt( "%.3f and %.3f", same.m_correlation, inverted.m_correlation ) );
}

/**
 * The mix after the production guide (Engine.h): a strip's low cut, the bass mono under 100 Hz on the mix bus,
 * the mono switch; and in a piece the composer's frequency plan and its automation along the form.
 */
void testMixBus()
{
    section( "mix bus after the production guide" );
    // One low note on the bass row, hard left: A1 (55 Hz), dry.
    Score one;
    one.clear( 120.0 );
    one.m_notes.push_back( { 0.0, 6.0, PartE::ROW1, 33, 0.9f, false, false } );
    one.m_lengthBeats = 8.0;
    auto render = [&]( const char *setting, std::vector<float> &L, std::vector<float> &R )
    {
        Engine e;
        e.params().parseText( "row1.echo=0 row1.reverb=0 row1.pan=-1 master.level=0" );
        e.params().parseText( setting );
        e.prepare( 48000.0, 256 );
        e.load( one );
        L.clear();
        R.clear();
        std::vector<float> l( 256 ), r( 256 );
        for ( int done = 0; done < 48000 * 3; done += 256 )
        {
            e.process( l.data(), r.data(), 256 );
            if ( done >= 48000 )
            {
                L.insert( L.end(), l.begin(), l.end() );
                R.insert( R.end(), r.begin(), r.end() );
            }
        }
    };
    auto energy = []( const std::vector<float> &v )
    {
        double e = 0.0;
        for ( float x : v ) e += double( x ) * x;
        return e;
    };
    std::vector<float> L, R, L2, R2;
    render( "row1.low_cut=30", L, R );
    render( "row1.low_cut=300", L2, R2 );
    check( energy( L2 ) + energy( R2 ) < 0.3 * ( energy( L ) + energy( R ) ), "a strip's low cut takes the bass away",
           fmt( "%.1f dB less",
                10.0 * std::log10( ( energy( L ) + energy( R ) ) / std::max( 1e-30, energy( L2 ) + energy( R2 ) ) ) ) );
    // Hard left, yet under 100 Hz it comes out of both sides: the side is mono down there (measured under 70 Hz).
    double lr = 0.0, ll = 0.0, rr = 0.0;
    Svf    la, lb, ra, rb;
    la.setQ( 70.0f, 0.7071f, 48000.0f );
    lb.copyCoefficients( la );
    ra.copyCoefficients( la );
    rb.copyCoefficients( la );
    for ( size_t i = 0; i < L.size(); ++i )
    {
        const double l = lb.lp( la.lp( L[i] ) ), r = rb.lp( ra.lp( R[i] ) );
        if ( i < 4800 ) continue;   // the filters settle
        lr += l * r;
        ll += l * l;
        rr += r * r;
    }
    check( lr / std::sqrt( ll * rr ) > 0.8 && rr > 0.5 * ll,
           "the bass is mono under 100 Hz on the mix bus, even panned hard left",
           fmt( "correlation %.2f, right %.1f dB under left", lr / std::sqrt( ll * rr ),
                10.0 * std::log10( ll / std::max( 1e-30, rr ) ) ) );
    render( "row1.low_cut=30 master.mono=1", L2, R2 );
    bool same = true;
    for ( size_t i = 0; i < L2.size(); ++i ) same = same && L2[i] == R2[i];
    check( same, "the mono switch sums both sides", "" );

    // In a piece: the frequency plan and the automation along the form.
    ParamStore p;
    p.parseText( "compose.style=Melodic" );
    const Score sc = composePiece( p, 12, 12.0 );
    auto        valueAt = [&]( ModuleE m, int inst, int index, double beat )
    {
        const int id = p.id( m, inst, index );
        return p.fromNormalised( id, p.toNormalised( id, knobAt( p, sc, id ) ) + sc.gestureOffset( id, beat ) );
    };
    const float bassCut = valueAt( ModuleE::ROW, 0, row::LOW_CUT, 1.0 ),
                mainCut = valueAt( ModuleE::ROW, 1, row::LOW_CUT, 1.0 );
    const float counterCut = valueAt( ModuleE::ROW, 2, row::LOW_CUT, 1.0 );
    check( std::fabs( bassCut - 30.0f ) < 1.0f && std::fabs( mainCut - 90.0f ) < 2.0f &&
               std::fabs( counterCut - 120.0f ) < 3.0f,
           "the frequency plan: the bass from 30 Hz, the main sequence from 90, the counter rows from 120",
           fmt( "%.0f, %.0f, %.0f Hz", bassCut, mainCut, counterCut ) );
    double atmoEnd = -1.0, peakEnd = -1.0, leadMid = -1.0;
    for ( size_t m = 0; m + 1 < sc.m_markers.size(); ++m )
    {
        const std::string &t = sc.m_markers[m].m_text;
        if ( t.rfind( "Atmo", 0 ) == 0 ) atmoEnd = sc.m_markers[m + 1].m_beat - 1.0;
        if ( t.rfind( "Hoehepunkt", 0 ) == 0 && peakEnd < 0.0 ) peakEnd = sc.m_markers[m + 1].m_beat - 1.0;
        if ( t.rfind( "Lead", 0 ) == 0 && leadMid < 0.0 )
            leadMid = 0.5 * ( sc.m_markers[m].m_beat + sc.m_markers[m + 1].m_beat );
    }
    const float atmoLevel = valueAt( ModuleE::MASTER, 0, master::LEVEL, atmoEnd ),
                peakLevel = valueAt( ModuleE::MASTER, 0, master::LEVEL, peakEnd );
    const float atmoWidth = valueAt( ModuleE::MASTER, 0, master::WIDTH, atmoEnd ),
                peakWidth = valueAt( ModuleE::MASTER, 0, master::WIDTH, peakEnd );
    check(
        atmoLevel < peakLevel - 2.0f && atmoWidth > peakWidth,
        "along the form: the spaces quieter and wider than the peak",
        fmt( "level %.1f against %.1f dB, width %.1f against %.1f dB", atmoLevel, peakLevel, atmoWidth, peakWidth ) );
    if ( leadMid > 0.0 )
    {
        // Against the fader where the piece begins: the preset's trim is on it (23.12.2026).
        const float tape =
            valueAt( ModuleE::TAPE, 0, tape::LEVEL, leadMid ) - knobAt( p, sc, p.id( ModuleE::TAPE, 0, tape::LEVEL ) );
        check( tape < -2.5f, "the pads step back while the lead plays", fmt( "tape keys %.1f dB", tape ) );
    }
}

/**
 * The addon from the dark-ambient practice (Engine.h, Composer.cpp): the distance macro, the cascaded duck, the tape
 * keys' allpass spread, the sub solo, the export fades; in a piece the approach and the events.
 */
void testAddon()
{
    section( "the addon: distance, cascade, spread, events" );
    // Renders a score with the given settings; returns the mix and, per source, the stems' sums of squares.
    struct Out
    {
        std::vector<float> m_L, m_R;
        double             m_stem[Engine::Channels + 1] = {};
        double             m_stemLR[Engine::Channels + 1] = {};
        double             m_stemLL[Engine::Channels + 1] = {}, m_stemRR[Engine::Channels + 1] = {};
    };
    auto render = []( const Score &sc, const char *setting, double seconds )
    {
        Out    o;
        Engine e;
        e.params().parseText( "master.level=0 master.motion=0" );
        e.params().parseText( setting );
        e.prepare( 48000.0, 256 );
        e.load( sc );
        constexpr int                   Stems = Engine::Channels + 1;
        std::vector<std::vector<float>> buf( 2 * Stems, std::vector<float>( 256 ) );
        std::vector<float *>            sl( Stems ), sr( Stems );
        for ( int c = 0; c < Stems; ++c )
        {
            sl[static_cast<size_t>( c )] = buf[static_cast<size_t>( 2 * c )].data();
            sr[static_cast<size_t>( c )] = buf[static_cast<size_t>( 2 * c + 1 )].data();
        }
        e.setStems( sl.data(), sr.data() );
        std::vector<float> l( 256 ), r( 256 );
        for ( int done = 0; done < static_cast<int>( 48000 * seconds ); done += 256 )
        {
            e.process( l.data(), r.data(), 256 );
            if ( done < 48000 ) continue;
            o.m_L.insert( o.m_L.end(), l.begin(), l.end() );
            o.m_R.insert( o.m_R.end(), r.begin(), r.end() );
            for ( int c = 0; c < Stems; ++c )
                for ( int i = 0; i < 256; ++i )
                {
                    const double a = sl[static_cast<size_t>( c )][i], b = sr[static_cast<size_t>( c )][i];
                    o.m_stem[c] += a * a + b * b;
                    o.m_stemLR[c] += a * b;
                    o.m_stemLL[c] += a * a;
                    o.m_stemRR[c] += b * b;
                }
        }
        return o;
    };
    auto energy = []( const Out &o )
    {
        double e = 0.0;
        for ( size_t i = 0; i < o.m_L.size(); ++i ) e += double( o.m_L[i] ) * o.m_L[i] + double( o.m_R[i] ) * o.m_R[i];
        return e;
    };
    // The distance macro: a row at 0.6 is about 10 dB quieter and darker than at 0.
    Score one;
    one.clear( 120.0 );
    for ( double b = 0.0; b < 8.0; b += 0.5 ) one.m_notes.push_back( { b, 0.4, PartE::ROW2, 57, 0.9f, false, false } );
    one.m_lengthBeats = 8.0;
    const Out    nearRow = render( one, "row2.reverb=0 row2.echo=0 row2.distance=0", 3.0 ),
                 farRow = render( one, "row2.reverb=0 row2.echo=0 row2.distance=0.6", 3.0 );
    const double nearStem = nearRow.m_stem[1], farStem = farRow.m_stem[1];
    check( 10.0 * std::log10( nearStem / std::max( 1e-30, farStem ) ) > 8.0,
           "the distance macro: a row at 0.6 lies about 10 dB further back",
           fmt( "%.1f dB quieter in its strip", 10.0 * std::log10( nearStem / std::max( 1e-30, farStem ) ) ) );
    // The cascaded duck: the strings step back a little in their middle band while a row plays loud.
    Score pads = one;
    pads.m_notes.clear();
    for ( int k : { 57, 60, 64 } ) pads.m_notes.push_back( { 0.0, 8.0, PartE::STRINGS, k, 0.8f, false, false } );
    Score both = pads;
    for ( double b = 0.0; b < 8.0; b += 0.25 )
        both.m_notes.push_back( { b, 0.2, PartE::ROW2, 45, 1.0f, false, false } );
    const Out    alone = render( pads, "row2.level=6", 3.0 ), under = render( both, "row2.level=6", 3.0 );
    const double drop = 10.0 * std::log10( alone.m_stem[Rows + 3] / std::max( 1e-30, under.m_stem[Rows + 3] ) );
    check( drop > 0.5 && drop < 3.0, "the rows duck the pads' middle band a little (the cascade)",
           fmt( "strings %.2f dB lower", drop ) );
    // The tape keys' spread: correlation between 0.2 and 0.5, their mono sum unchanged in level.
    Score keys = pads;
    for ( NoteEvent &nte : keys.m_notes ) nte.m_part = PartE::TAPE_KEYS;
    const Out    spread = render( keys, "tape.spread=0.7", 3.0 ), flat = render( keys, "tape.spread=0", 3.0 );
    const int    t = Rows + 2;   // the tape keys' channel (Engine::channelName)
    const double corr = spread.m_stemLR[t] / std::sqrt( spread.m_stemLL[t] * spread.m_stemRR[t] );
    double       sumSpread = 0.0, sumFlat = 0.0;
    for ( size_t i = 0; i < spread.m_L.size(); ++i )
    {
        sumSpread += ( double( spread.m_L[i] ) + spread.m_R[i] ) * ( double( spread.m_L[i] ) + spread.m_R[i] );
        sumFlat += ( double( flat.m_L[i] ) + flat.m_R[i] ) * ( double( flat.m_L[i] ) + flat.m_R[i] );
    }
    check( corr > 0.2 && corr < 0.5, "the tape keys' allpass spread: wide, but not apart",
           fmt( "correlation %.2f; mono sum %.1f dB against the unspread", corr,
                10.0 * std::log10( sumSpread / std::max( 1e-30, sumFlat ) ) ) );
    // The sub solo: little left above 200 Hz.
    const Out sub = render( one, "row2.reverb=0 row2.echo=0 master.sub_solo=1", 3.0 );
    check( energy( sub ) < 0.1 * energy( nearRow ), "the sub solo leaves only the lows",
           fmt( "%.1f dB under the full mix",
                10.0 * std::log10( energy( nearRow ) / std::max( 1e-30, energy( sub ) ) ) ) );
    // The export fades: silent at both ends, whole in the middle.
    check( exportFade( 0, 2880000, 48000.0 ) == 0.0f && exportFade( 2880000, 2880000, 48000.0 ) == 0.0f &&
               exportFade( 1440000, 2880000, 48000.0 ) == 1.0f && exportFade( 48000, 2880000, 48000.0 ) > 0.4f &&
               exportFade( 48000, 2880000, 48000.0 ) < 0.6f,
           "the export fades in over 2 s and out over 10 s", "" );

    // In a piece: the bass comes in from afar, and events sound in the stages without a sequence.
    ParamStore p;
    p.parseText( "compose.style=Cosmic" );
    Score  sc;
    double entry = -1.0, atmoEnd = -1.0;
    // (A piece with an atmosphere of a minute and the bass in first: since 01.01.2027 not every one has them.)
    for ( uint64_t seed = 21; seed < 60; ++seed )
    {
        sc = composePiece( p, seed, 14.0 );
        entry = atmoEnd = -1.0;
        for ( size_t m = 0; m + 1 < sc.m_markers.size(); ++m )
        {
            if ( sc.m_markers[m].m_text.rfind( "Einsatz", 0 ) == 0 && entry < 0.0 ) entry = sc.m_markers[m].m_beat;
            if ( sc.m_markers[m].m_text.rfind( "Atmo", 0 ) == 0 ) atmoEnd = sc.m_markers[m + 1].m_beat;
        }
        bool bassFirst = false;
        for ( const RackEvent &e : sc.m_rack )
            bassFirst = bassFirst || ( e.m_row == 0 && e.m_op == RackOpE::START && std::fabs( e.m_beat - entry ) < 1e-6 );
        if ( bassFirst && atmoEnd >= 128.0 ) break;
    }
    const int dist = p.id( ModuleE::ROW, 0, row::DISTANCE );
    auto      distAt = [&]( double b )
    { return p.fromNormalised( dist, p.toNormalised( dist, knobAt( p, sc, dist ) ) + sc.gestureOffset( dist, b ) ); };
    const double later = entry + 45.0 * sc.m_tempo.bpmAt( entry ) / 60.0 + 1.0;
    check( distAt( entry + 0.01 ) > 0.6f && distAt( later ) < 0.05f, "the bass comes in from afar (the approach)",
           fmt( "distance %.2f at the entry, %.2f 45 s later", distAt( entry + 0.01 ), distAt( later ) ) );
    int events = 0;
    for ( const NoteEvent &n : sc.m_notes ) events += n.m_part == PartE::LEAD && n.m_beat < atmoEnd ? 1 : 0;
    check( events > 0, "near events in the atmosphere before the sequence", fmt( "%d lead notes", events ) );
}

/**
 * The factory presets (Presets.h): 1024 and more per synth, every name unique within its synth, every value inside its knob's
 * range, the mix and the composer's amounts left alone, and the tuning kept: the foundation's detune under 3 cents,
 * elsewhere at most 12, the drift at most 7, the vibrato at most 40 cents, the tapes' wobble inside its defaults'.
 */
void testPresets()
{
    section( "factory presets" );
    ParamStore store;
    int        total = 0, badCount = 0, dupes = 0, outside = 0, leaves = 0, detuned = 0, mixed = 0;
    for ( ModuleE m : { ModuleE::VOICE, ModuleE::LEAD, ModuleE::DRONE, ModuleE::TAPE, ModuleE::STRINGS, ModuleE::POLY,
                        ModuleE::DRUMS, ModuleE::ATMOS, ModuleE::GUITAR } )
    {
        const std::vector<SoundPreset> &list = factoryPresets( m );
        total += static_cast<int>( list.size() );
        badCount += list.size() >= 1024 && list.size() % 64 == 0 ? 0 : 1;
        std::set<std::string> names, groups;
        for ( size_t i = 0; i < list.size(); ++i )
            mixed += i % 64 == 0 ? ( groups.insert( list[i].m_group ).second ? 0 : 1 )
                                 : ( list[i].m_group == list[i - 1].m_group ? 0 : 1 );
        for ( const SoundPreset &pr : list )
        {
            dupes += names.insert( pr.m_name ).second ? 0 : 1;
            for ( const auto &e : pr.m_values )
            {
                const ParamDesc &d = store.desc( store.id( m, 0, e.first ) );
                outside += e.second < d.m_minValue || e.second > d.m_maxValue ? 1 : 0;
                leaves += presetLeaves( m, e.first ) ? 1 : 0;
                const bool voiceLike = m == ModuleE::VOICE || m == ModuleE::LEAD || m == ModuleE::DRONE;
                if ( voiceLike && e.first == voice::DETUNE && e.second > ( m == ModuleE::DRONE ? 3.0f : 12.0f ) )
                    ++detuned;
                if ( voiceLike && e.first == voice::DRIFT && e.second > 7.0f ) ++detuned;
                if ( ( m == ModuleE::LEAD || m == ModuleE::DRONE ) && e.first == lead::VIBRATO && e.second > 40.0f )
                    ++detuned;
                if ( m == ModuleE::TAPE && ( ( e.first == tape::WOW && e.second > 12.0f ) ||
                                             ( e.first == tape::FLUTTER && e.second > 4.0f ) ||
                                             ( e.first == tape::SAG && e.second > 2.5f ) ) )
                    ++detuned;
            }
        }
    }
    check( total > 14000 && badCount == 0 && dupes == 0 && mixed == 0,
           "1024 presets and more for each of the nine synths, in groups of sixty-four, every name its own",
           fmt( "%d presets, %d duplicate names, %d groups astray", total, dupes, mixed ) );
    check( outside == 0 && leaves == 0,
           "every value inside its knob's range; the mix and the composer's amounts untouched",
           fmt( "%d outside, %d on a knob a preset leaves", outside, leaves ) );
    check( detuned == 0, "the tuning kept: detune, drift, vibrato and the tapes' wobble in their bounds",
           fmt( "%d too far", detuned ) );
    // A preset sets the whole sound: applied twice from different starting points it gives the same knobs.
    ParamStore a, b;
    b.parseText( "voice3.cutoff=9000 voice3.resonance=0.9 voice3.detune=25 row3.level=-20" );
    const SoundPreset &pr = factoryPresets( ModuleE::VOICE )[300];
    applyPreset( a, ModuleE::VOICE, 2, pr );
    applyPreset( b, ModuleE::VOICE, 2, pr );
    bool same = true;
    for ( int k = 0; k < ParamStore::moduleCount( ModuleE::VOICE ); ++k )
        same = same && a.get( a.id( ModuleE::VOICE, 2, k ) ) == b.get( b.id( ModuleE::VOICE, 2, k ) );
    check( same && b.get( b.id( ModuleE::ROW, 2, row::LEVEL ) ) == -20.0f,
           "a preset sets the whole sound and leaves the mix", fmt( "%s: %s", pr.m_group.c_str(), pr.m_name.c_str() ) );
}

/** @brief A synth whose presets are levelled (PresetTrims.inl), in the order of the table. */
const ModuleE LevelledSynths[] = { ModuleE::VOICE,   ModuleE::LEAD, ModuleE::DRONE, ModuleE::TAPE,
                                   ModuleE::STRINGS, ModuleE::POLY, ModuleE::DRUMS, ModuleE::GUITAR };

/**
 * @brief The loudest 3 s of a short phrase on @p synth with the preset @p preset, in LUFS: a bass or a sequence on a row, a
 *        melody, a held tone, chords or a bar of drums, dry, 20 dB under the limiter.
 * @param[in]  synth   the synth
 * @param[in]  preset  the preset
 * @param[out] sound   receives what was played, mono (null: not kept)
 * @return the loudness, LUFS
 */
double presetLoudness( ModuleE synth, const SoundPreset &preset, std::vector<float> *sound = nullptr )
{
    Engine e;
    e.params().parseText( "master.level=-20 master.motion=0 atmos.level=-60 compose.pick_sounds=0" );
    applyPreset( e.params(), synth, 0, preset );
    for ( const char *strip : { "row1", "lead", "drone", "tape", "strings", "poly", "drums", "guitar" } )
        e.params().parseText( fmt( "%s.echo=0 %s.reverb=0 %s.blend=0 %s.early=0 %s.shimmer=0 %s.distance=0", strip,
                                   strip, strip, strip, strip, strip ) );
    Score sc;
    sc.clear( 120.0 );
    sc.m_lengthBeats = 12.0;
    auto note = [&]( double beat, double length, PartE part, int pitch, float v )
    { sc.m_notes.push_back( { beat, length, part, pitch, v, false, false } ); };
    switch ( synth )
    {
    case ModuleE::VOICE:
    {
        const bool bass = presetIsFoundation( synth, preset );
        for ( int s = 0; s < 40; ++s )
            note( 0.25 * s, 0.2, PartE::ROW1, ( bass ? 33 : 57 ) + ( s % 4 == 3 ? 12 : ( s % 4 ) * 3 ), 0.8f );
        break;
    }
    case ModuleE::LEAD:
        for ( int s = 0; s < 5; ++s ) note( 2.0 * s, 1.8, PartE::LEAD, 69 + ( s % 3 ) * 3, 0.8f );
        break;
    case ModuleE::DRONE: note( 0.0, 10.0, PartE::DRONE, 45, 0.8f ); break;
    case ModuleE::GUITAR:
    {
        // As it is played: long notes for a sound that swells or is bowed, eighths for one that dies away, else a line.
        const ParamStore &p = e.params();
        const float       swell = p.get( p.id( synth, 0, guitar::SWELL ) );
        const bool        dies = p.get( p.id( synth, 0, guitar::SUSTAIN ) ) < 3.5f;
        const bool        slow = swell > 80.0f || p.getInt( p.id( synth, 0, guitar::EXCITE ) ) != 0;
        const double      gap = slow ? 5.0 : ( dies ? 0.5 : 1.0 );
        for ( int s = 0; s * gap < 10.0; ++s )
            note( s * gap, 0.95 * gap, PartE::GUITAR, 57 + 7 * ( s % 2 ) + ( s / 2 % 3 ) * 3, 0.8f );
        break;
    }
    case ModuleE::DRUMS:
        for ( int s = 0; s < 20; ++s ) note( 0.5 * s, 0.2, PartE::DRUMS, s % 2 ? 42 : ( s % 8 == 4 ? 38 : 36 ), 0.8f );
        break;
    default:
    {
        const PartE part =
            synth == ModuleE::TAPE ? PartE::TAPE_KEYS : ( synth == ModuleE::STRINGS ? PartE::STRINGS : PartE::PAD );
        for ( int k : { 57, 64, 72 } ) note( 0.0, 10.0, part, k, 0.7f );
        break;
    }
    }
    e.prepare( 48000.0, 256 );
    e.load( sc );
    LoudnessMeter      meter;
    std::vector<float> l( 256 ), r( 256 );
    meter.prepare( 48000.0 );
    for ( int done = 0; done < 48000 * 5; done += 256 )
    {
        e.process( l.data(), r.data(), 256 );
        meter.process( l.data(), r.data(), 256 );
        for ( size_t i = 0; sound != nullptr && i < l.size(); ++i ) sound->push_back( 0.5f * ( l[i] + r[i] ) );
    }
    return meter.report().m_shortTermMax;
}

/**
 * @brief What a sound is like, as numbers (Tools/presets/variety.py compares the groups by them): the level of 84 bands of
 *        a semitone from 65 Hz against the loudest -- the phrase's notes stay the same, so its partials show --, and how
 *        far each of 24 bands of a third of an octave moves in time, both in dB.
 * @param[in] sound  the sound, mono at 48 kHz
 * @return 84 levels, then 24 deviations
 */
std::vector<double> soundFeatures( const std::vector<float> &sound )
{
    std::vector<double> out;
    auto                analyse = [&sound]( int size, int hop, int bands, double perOctave, std::vector<double> &power,
                                            std::vector<double> &moves )
    {
        std::vector<std::complex<double>> buf( static_cast<size_t>( size ) );
        std::vector<double>               mean( static_cast<size_t>( bands ), 0.0 ), square = mean, band = mean;
        power = mean;
        moves = mean;
        int frames = 0;
        for ( size_t at = 0; at + static_cast<size_t>( size ) <= sound.size();
              at += static_cast<size_t>( hop ), ++frames )
        {
            for ( int i = 0; i < size; ++i )
                buf[static_cast<size_t>( i )] = static_cast<double>( sound[at + static_cast<size_t>( i )] ) *
                                                ( 0.5 - 0.5 * std::cos( 6.283185307 * i / size ) );
            fft( buf );
            std::fill( band.begin(), band.end(), 0.0 );
            for ( int k = 1; k < size / 2; ++k )
            {
                const int b = static_cast<int>( std::floor( perOctave * std::log2( k * 48000.0 / size / 65.0 ) ) );
                if ( b >= 0 && b < bands ) band[static_cast<size_t>( b )] += std::norm( buf[static_cast<size_t>( k )] );
            }
            for ( size_t b = 0; b < band.size(); ++b )
            {
                const double db = 10.0 * std::log10( band[b] + 1e-6 );
                mean[b] += db;
                square[b] += db * db;
                power[b] += band[b];
            }
        }
        const double n = std::max( 1, frames ), top = *std::max_element( power.begin(), power.end() ) + 1e-9;
        for ( size_t b = 0; b < band.size(); ++b )
        {
            power[b] = std::max( -60.0, 10.0 * std::log10( power[b] / top + 1e-9 ) );
            moves[b] = std::sqrt( std::max( 0.0, square[b] / n - mean[b] * mean[b] / ( n * n ) ) );
        }
    };
    std::vector<double> levels, moves, unused;
    analyse( 8192, 4096, 84, 12.0, levels, unused );
    analyse( 2048, 1024, 24, 3.0, unused, moves );
    out.insert( out.end(), levels.begin(), levels.end() );
    out.insert( out.end(), moves.begin(), moves.end() );
    return out;
}

/**
 * The presets' loudness (23.12.2026; PresetTrims.inl): a sample of every synth's presets, each a few seconds through the
 * engine, lies with its trim where the synth's others do, and none is next to silent. With EPH_BANK_TRIMS=\<file\>
 * every preset is played and the table written there: the synth's median less the preset's loudness, at most 12 dB (a
 * drone at most 8 up: what is dark there is the lowest tone alone). EPH_BANK_SYNTH=\<index\> measures one synth of the
 * table and keeps the others' trims. EPH_BANK_FROM=\<index\> measures the presets from that one on and keeps the trims
 * before it (a sample of those says where the synth's level lies), EPH_BANK_STEP=\<n\> every n-th of them, and
 * EPH_BANK_FEATURES=\<file\> writes what each one sounds like (Tools/presets/variety.py).
 */
void testPresetTrims()
{
    section( "the presets' loudness" );
    const char *path = std::getenv( "EPH_BANK_TRIMS" );
    const bool  all = path != nullptr && path[0] != 0;
    struct Job
    {
        size_t              m_synth, m_preset;
        double              m_loud;
        std::vector<double> m_features;
        bool                m_keeps = false;   ///< it keeps its trim: it only tells where the level lies
    };
    std::vector<Job> jobs;
    const size_t     synths = std::size( LevelledSynths );
    auto             number = [all]( const char *name, int without )
    {
        const char *text = std::getenv( name );
        return all && text != nullptr && text[0] != 0 ? std::atoi( text ) : without;
    };
    const int    only = number( "EPH_BANK_SYNTH", -1 );
    const size_t from = static_cast<size_t>( std::max( 0, number( "EPH_BANK_FROM", 0 ) ) ),
                 step = static_cast<size_t>( std::max( 1, number( "EPH_BANK_STEP", 1 ) ) );
    const char  *featuresPath = all ? std::getenv( "EPH_BANK_FEATURES" ) : nullptr;
    const bool   limitedOnly = number( "EPH_BANK_LIMITED", 0 ) != 0;   // only the ones at their limit again
    std::set<size_t> listed;   // only the ones a file names (EPH_BANK_LIST: their numbers)
    if ( const char *list = all ? std::getenv( "EPH_BANK_LIST" ) : nullptr )
        if ( std::FILE *f = std::fopen( list, "rb" ) )
        {
            for ( unsigned n = 0; std::fscanf( f, "%u", &n ) == 1; ) listed.insert( n );
            std::fclose( f );
        }
    // How far a trim goes. The guitar's farther: its amplifier driven is that much louder than clean.
    auto mostUp = []( size_t k )
    { return LevelledSynths[k] == ModuleE::DRONE ? 8.0 : ( LevelledSynths[k] == ModuleE::GUITAR ? 18.0 : 12.0 ); };
    auto mostDown = []( size_t k ) { return LevelledSynths[k] == ModuleE::GUITAR ? 30.0 : 12.0; };
    for ( size_t k = 0; k < synths; ++k )
        if ( only < 0 || only == static_cast<int>( k ) )
        {
            if ( limitedOnly )
            {
                const std::vector<SoundPreset> &list = factoryPresets( LevelledSynths[k] );
                for ( size_t i = 0; i < list.size(); ++i )
                    if ( std::fabs( list[i].m_trimDb ) > 11.9f || i % 13 == 0 )
                        jobs.push_back( { k, i, 0.0, {}, std::fabs( list[i].m_trimDb ) <= 11.9f } );
                continue;
            }
            for ( size_t i = 0; i < from && i < factoryPresets( LevelledSynths[k] ).size(); i += 13 )
                jobs.push_back( { k, i, 0.0, {}, true } );   // (the ones before keep their trims)
            for ( size_t i = all ? from : ( 37 * k ) % 64; i < factoryPresets( LevelledSynths[k] ).size();
                  i += all ? step : 64 )
                if ( listed.empty() || listed.count( i ) != 0 ) jobs.push_back( { k, i, 0.0, {} } );
        }
    std::atomic<size_t>      next{ 0 };
    std::vector<std::thread> pool;
    auto                     work = [&]()
    {
        const DenormalGuard guard;
        for ( size_t j = next++; j < jobs.size(); j = next++ )
        {
            std::vector<float> sound;
            const bool         keep = featuresPath != nullptr;
            jobs[j].m_loud = presetLoudness( LevelledSynths[jobs[j].m_synth],
                                             factoryPresets( LevelledSynths[jobs[j].m_synth] )[jobs[j].m_preset],
                                             keep ? &sound : nullptr );
            if ( keep ) jobs[j].m_features = soundFeatures( sound );
        }
    };
    const unsigned threads = std::clamp( std::thread::hardware_concurrency(), 1u, 4u );
    for ( unsigned k = 0; k < threads; ++k ) pool.emplace_back( work );
    for ( std::thread &th : pool ) th.join();
    std::vector<std::vector<short>> table( synths );   // what is not measured keeps its trim
    for ( size_t k = 0; k < synths; ++k )
        for ( const SoundPreset &pr : factoryPresets( LevelledSynths[k] ) )
            table[k].push_back( static_cast<short>( std::lround( 10.0f * pr.m_trimDb ) ) );
    std::string info, worst;
    int         off = 0, silent = 0;
    for ( size_t k = 0; k < synths; ++k )
    {
        if ( only >= 0 && only != static_cast<int>( k ) ) continue;
        std::vector<double> raw, trimmed, before;
        for ( const Job &j : jobs )
            if ( j.m_synth == k )
            {
                raw.push_back( j.m_loud );
                trimmed.push_back( j.m_loud +
                                   static_cast<double>( factoryPresets( LevelledSynths[k] )[j.m_preset].m_trimDb ) );
                if ( j.m_keeps ) before.push_back( trimmed.back() );
            }
        auto median = []( std::vector<double> v )
        {
            std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( v.size() / 2 ), v.end() );
            return v[v.size() / 2];
        };
        const double middle = before.empty() ? median( raw ) : median( before ), level = median( trimmed );
        size_t       n = 0;
        for ( const Job &j : jobs )
        {
            if ( j.m_synth != k ) continue;
            const SoundPreset &pr = factoryPresets( LevelledSynths[k] )[j.m_preset];
            // A trim at its limit may leave a very dark or thin preset under the others, by a few dB.
            const double d = trimmed[n++] - level;
            const bool   limited = pr.m_trimDb < 0.1f - static_cast<float>( mostDown( k ) ) ||
                                   pr.m_trimDb > static_cast<float>( mostUp( k ) ) - 0.1f;
            silent += j.m_loud < middle - 20.0;
            if ( std::fabs( d ) > ( limited ? 9.0 : 2.0 ) && off++ == 0 )
                worst = fmt( "; first %s/%s %+.1f dB", pr.m_group.c_str(), pr.m_name.c_str(), d );
            if ( !j.m_keeps )
                table[k][j.m_preset] = static_cast<short>(
                    std::lround( 10.0 * std::clamp( middle - j.m_loud, -mostDown( k ), mostUp( k ) ) ) );
        }
        std::sort( raw.begin(), raw.end() );
        static const char *const Names[] = { "voice", "lead", "drone", "tape", "strings", "pad", "drums", "guitar" };
        info += fmt( " %s %.0f (%.0f..%.0f)", Names[k], middle, raw.front(), raw.back() );
    }
    if ( all )
    {
        static const char *const Names[] = {
            "voice", "lead", "drone", "tape keys", "strings", "pad", "drums", "guitar"
        };
        std::string text = "// Generated by eph_selftest --only testPresetTrims with EPH_BANK_TRIMS=<this file> "
                           "(Tests/selftest.cpp).\r\n"
                           "// Each preset's level correction in tenths of a dB, a table a synth (no more than were "
                           "measured).\r\n";
        for ( size_t k = 0; k < synths; ++k )
        {
            text += fmt( "static const short PresetTrims%zu[] = {\r\n", k );
            for ( size_t i = 0; i < table[k].size(); ++i )
                text += fmt( "%d%s%s", table[k][i], i + 1 < table[k].size() ? "," : "",
                             i % 32 == 31 || i + 1 == table[k].size() ? "\r\n" : "" );
            text += fmt( "};   ///< %s\r\n", Names[k] );
        }
        text += fmt( "/// How many synths have a table: voice, lead, drone, tape keys, strings, pad, drums, "
                     "guitar.\r\n"
                     "static const int PresetTrimSynths = %zu;\r\n"
                     "/// The tables of every synth.\r\n"
                     "static const Trims PresetTrims[PresetTrimSynths] = { ",
                     synths );
        for ( size_t k = 0; k < synths; ++k )
            text += fmt( "{ PresetTrims%zu, %zu }%s", k, table[k].size(), k + 1 < synths ? ", " : " };\r\n" );
        std::FILE *f = std::fopen( path, "wb" );
        if ( f != nullptr )
        {
            std::fwrite( text.data(), 1, text.size(), f );
            std::fclose( f );
        }
        std::FILE *g = featuresPath != nullptr ? std::fopen( featuresPath, "wb" ) : nullptr;
        for ( const Job &j : jobs )
        {
            if ( g == nullptr ) break;
            const SoundPreset &pr = factoryPresets( LevelledSynths[j.m_synth] )[j.m_preset];
            std::fprintf( g, "%zu,%zu,%s", j.m_synth, j.m_preset, pr.m_group.c_str() );
            for ( const double v : j.m_features ) std::fprintf( g, ",%.1f", v );
            std::fprintf( g, "\n" );
        }
        if ( g != nullptr ) std::fclose( g );
        check( f != nullptr, "the table of trims written", path + info );
        return;
    }
    check( silent == 0, "no preset next to silent (20 dB under its synth's middle one)",
           fmt( "%d of %d;", silent, static_cast<int>( jobs.size() ) ) + info );
    check( off == 0, "with its trim every preset lies within 2 dB of its synth's others",
           fmt( "%d of %d off", off, static_cast<int>( jobs.size() ) ) + worst );
}

/**
 * The blend room and the rest of the mix bus (Engine.h): the serial feed of the blend room into the hall, the soft
 * clipper (which leaves what lies under the ceiling alone), the limiter under 80 Hz, the punch; the user presets'
 * text.
 */
void testBlendAndBus()
{
    section( "blend room, clipper, sub limiter, punch, user presets" );
    auto render = []( const Score &sc, const char *setting, double seconds )
    {
        Engine e;
        e.params().parseText( "master.level=0 master.motion=0" );
        e.params().parseText( setting );
        e.prepare( 48000.0, 256 );
        e.load( sc );
        std::vector<float> out, l( 256 ), r( 256 );
        for ( int done = 0; done < static_cast<int>( 48000 * seconds ); done += 256 )
        {
            e.process( l.data(), r.data(), 256 );
            for ( int i = 0; i < 256; ++i ) out.push_back( 0.5f * ( l[i] + r[i] ) );
        }
        return out;
    };
    auto energy = []( const std::vector<float> &v, double s0, double s1 )
    {
        double e = 0.0;
        for ( size_t i = static_cast<size_t>( s0 * 48000.0 ); i < static_cast<size_t>( s1 * 48000.0 ) && i < v.size();
              ++i )
            e += double( v[i] ) * v[i];
        return e;
    };
    Score one;
    one.clear( 120.0 );
    one.m_notes.push_back( { 0.0, 0.25, PartE::ROW2, 57, 0.9f, false, false } );
    one.m_lengthBeats = 8.0;
    // Into the blend room only: its short tail; with the serial feed the hall's long one follows.
    const auto dry = render( one, "row2.echo=0 row2.reverb=0 row2.blend=1 blend.into_hall=0 reverb.decay=8", 5.0 );
    const auto serial = render( one, "row2.echo=0 row2.reverb=0 row2.blend=1 blend.into_hall=0.5 reverb.decay=8", 5.0 );
    check( energy( dry, 0.3, 1.0 ) > 1e-4 && energy( serial, 3.0, 4.5 ) > 4.0 * energy( dry, 3.0, 4.5 ),
           "the blend room, and its return going on into the hall",
           fmt( "tail after 3 s: %.2g with the feed, %.2g without", energy( serial, 3.0, 4.5 ),
                energy( dry, 3.0, 4.5 ) ) );
    // The soft clipper: quiet material passes bit for bit; loud peaks come out lower than without it.
    const auto quiet0 = render( one, "row2.level=-24 master.clip=0", 1.0 ),
               quiet1 = render( one, "row2.level=-24 master.clip=1", 1.0 );
    const auto loud0 = render( one, "row2.level=6 row2.echo=0 row2.reverb=0 master.clip=0 master.ceiling=-6", 1.0 );
    const auto loud1 = render( one, "row2.level=6 row2.echo=0 row2.reverb=0 master.clip=1 master.ceiling=-6", 1.0 );
    bool       same = quiet0.size() == quiet1.size();
    for ( size_t i = 0; same && i < quiet0.size(); ++i ) same = quiet0[i] == quiet1[i];
    check( same && loud0 != loud1, "the soft clipper leaves the quiet alone and rounds the peaks", "" );
    // The limiter under 80 Hz: a loud low note is held under its ceiling in the low band.
    Score low = one;
    low.m_notes[0] = { 0.0, 4.0, PartE::ROW1, 28, 1.0f, false, false };
    const auto free = render( low, "row1.level=6 row1.echo=0 row1.reverb=0 row1.low_cut=10 master.sub_ceiling=0", 2.0 );
    const auto held =
        render( low, "row1.level=6 row1.echo=0 row1.reverb=0 row1.low_cut=10 master.sub_ceiling=-18", 2.0 );
    auto lowBand = [](std::vector<float> v) {   // under 60 Hz (fourth order)
        Svf a1, a2;
        a1.setQ(60.0f, 0.7071f, 48000.0f);
        a2.copyCoefficients(a1);
        for (float& x : v) x = a2.lp(a1.lp(x));
        return v;
    };
    const auto freeLow = lowBand( free ), heldLow = lowBand( held );
    check( energy( heldLow, 0.5, 2.0 ) < 0.5 * energy( freeLow, 0.5, 2.0 ), "the band under 80 Hz limited on its own",
           fmt( "%.1f dB less under 60 Hz",
                10.0 * std::log10( energy( freeLow, 0.5, 2.0 ) / std::max( 1e-30, energy( heldLow, 0.5, 2.0 ) ) ) ) );
    // The punch lifts the attack more than the rest.
    const auto   flat = render( one, "row2.echo=0 row2.reverb=0 row2.punch=0", 1.0 ),
                 punched = render( one, "row2.echo=0 row2.reverb=0 row2.punch=1", 1.0 );
    const double attack = energy( punched, 0.0, 0.02 ) / std::max( 1e-30, energy( flat, 0.0, 0.02 ) );
    const double body = energy( punched, 0.08, 0.12 ) / std::max( 1e-30, energy( flat, 0.08, 0.12 ) );
    check( attack > 1.2 * body, "the punch lifts the attack", fmt( "attack x%.2f, body x%.2f", attack, body ) );
    // A user preset's text: the knobs as they stand, read back to the same sound.
    ParamStore a, b;
    a.parseText( "lead.cutoff=2345 lead.vibrato=17 lead.level=-3" );
    SoundPreset mine;
    const bool  read = presetFromText( ModuleE::LEAD, "Mine", presetText( a, ModuleE::LEAD, 0 ), mine );
    applyPreset( b, ModuleE::LEAD, 0, mine );
    check( read && std::fabs( b.get( b.id( ModuleE::LEAD, 0, lead::CUTOFF ) ) - 2345.0f ) < 1.0f &&
               std::fabs( b.get( b.id( ModuleE::LEAD, 0, lead::VIBRATO ) ) - 17.0f ) < 0.01f &&
               b.get( b.id( ModuleE::LEAD, 0, lead::LEVEL ) ) != -3.0f,
           "a user preset keeps the sound and leaves the mix", "" );
}

/**
 * The rooms A and D and the resonance suppressor (fx/Rooms.h, Engine.h): early reflections without a tail, the
 * shimmer's octave feeding its own tail, a resonant row pulled back where its peak sticks out.
 */
void testSendsAD()
{
    section( "early reflections, shimmer, resonance tamer" );
    auto render = []( const Score &sc, const char *setting, double seconds )
    {
        Engine e;
        e.params().parseText( "master.level=0 master.motion=0 master.clip=0" );
        e.params().parseText( setting );
        e.prepare( 48000.0, 256 );
        e.load( sc );
        std::vector<float> out, l( 256 ), r( 256 );
        for ( int done = 0; done < static_cast<int>( 48000 * seconds ); done += 256 )
        {
            e.process( l.data(), r.data(), 256 );
            for ( int i = 0; i < 256; ++i ) out.push_back( 0.5f * ( l[i] + r[i] ) );
        }
        return out;
    };
    auto energy = []( const std::vector<float> &a, const std::vector<float> *b, double s0, double s1 )
    {
        double e = 0.0;
        for ( size_t i = static_cast<size_t>( s0 * 48000.0 ); i < static_cast<size_t>( s1 * 48000.0 ) && i < a.size();
              ++i )
        {
            const double d = b != nullptr ? double( a[i] ) - ( *b )[i] : double( a[i] );
            e += d * d;
        }
        return e;
    };
    Score click;
    click.clear( 120.0 );
    click.m_notes.push_back( { 0.0, 0.05, PartE::ROW2, 57, 1.0f, false, false } );
    click.m_lengthBeats = 8.0;
    const char *dry = "row2.echo=0 row2.reverb=0 row2.amp_decay=5 voice2.amp_decay=5 voice2.decay=20";
    const auto  plain = render( click, dry, 1.5 ),
                early = render( click, ( std::string( dry ) + " row2.early=1" ).c_str(), 1.5 );
    check( energy( early, &plain, 0.0, 0.15 ) > 100.0 * energy( early, &plain, 0.4, 1.5 ) &&
               energy( early, &plain, 0.0, 0.15 ) > 1e-6,
           "early reflections: the room's first 80 ms, and no tail",
           fmt( "%.2g in the first 150 ms, %.2g after 400", energy( early, &plain, 0.0, 0.15 ),
                energy( early, &plain, 0.4, 1.5 ) ) );
    Score pad;
    pad.clear( 120.0 );
    for ( int k : { 57, 64 } ) pad.m_notes.push_back( { 0.0, 1.0, PartE::STRINGS, k, 0.9f, false, false } );
    pad.m_lengthBeats = 16.0;
    const auto still = render( pad, "strings.reverb=0 strings.echo=0 strings.shimmer=1 shimmer.amount=0", 6.0 );
    const auto shim = render( pad, "strings.reverb=0 strings.echo=0 strings.shimmer=1 shimmer.amount=0.6", 6.0 );
    check( energy( shim, nullptr, 3.0, 6.0 ) > 1.5 * energy( still, nullptr, 3.0, 6.0 ),
           "the shimmer's octave feeds its own tail",
           fmt( "tail %.2g with the octave, %.2g without", energy( shim, nullptr, 3.0, 6.0 ),
                energy( still, nullptr, 3.0, 6.0 ) ) );
    // The resonance tamer: noise with a loud 1 kHz sine (a ringing peak) and plain noise.
    auto tame = []( bool peak, double &sineIn, double &sineOut, double &noiseChange )
    {
        ResonanceTamer t;
        t.prepare( 48000.0 );
        Rng rng;
        rng.seed( 3 );
        std::vector<float> L( 48000 ), R( 48000 ), dry( 48000 );
        for ( int i = 0; i < 48000; ++i )
        {
            const float x =
                0.05f * rng.bipolar() +
                ( peak ? 0.3f * static_cast<float>( std::sin( 2.0 * 3.14159265358979 * 1000.0 * i / 48000.0 ) )
                       : 0.0f );
            L[static_cast<size_t>( i )] = R[static_cast<size_t>( i )] = dry[static_cast<size_t>( i )] = x;
        }
        for ( int i = 0; i < 48000; i += 32 ) t.process( L.data() + i, R.data() + i, 32, 1.0f );
        // The 1 kHz component in and out (correlation with the sine over the last half second), and how much changed.
        sineIn = sineOut = noiseChange = 0.0;
        double total = 0.0;
        for ( int i = 24000; i < 48000; ++i )
        {
            const double s = std::sin( 2.0 * 3.14159265358979 * 1000.0 * i / 48000.0 );
            sineIn += dry[static_cast<size_t>( i )] * s;
            sineOut += L[static_cast<size_t>( i )] * s;
            noiseChange += ( double( L[static_cast<size_t>( i )] ) - dry[static_cast<size_t>( i )] ) *
                           ( double( L[static_cast<size_t>( i )] ) - dry[static_cast<size_t>( i )] );
            total += double( dry[static_cast<size_t>( i )] ) * dry[static_cast<size_t>( i )];
        }
        noiseChange /= std::max( 1e-30, total );
    };
    double in1, out1, ch1, in2, out2, ch2;
    tame( true, in1, out1, ch1 );
    tame( false, in2, out2, ch2 );
    check( std::fabs( out1 ) < 0.7 * std::fabs( in1 ) && ch2 < 0.05,
           "the resonance tamer pulls a peak back and leaves a flat spectrum",
           fmt( "1 kHz peak %.1f dB lower; plain noise changed by %.1f %%",
                20.0 * std::log10( std::fabs( in1 ) / std::max( 1e-30, std::fabs( out1 ) ) ), 100.0 * ch2 ) );
}

/** @brief The groove (28.12.2026): its own rules, the rows that play by it, and pieces with and without it. */
void testGroove()
{
    section( "groove" );
    int   bad = 0, air = 0, n = 0;
    float even = 0.0f, odd = 0.0f;
    for ( int style = 0; style < 5; ++style )
        for ( int k = 0; k < 200; ++k )
        {
            Rng r;
            r.seed( static_cast<uint64_t>( 1000 * style + k + 1 ) );
            const Groove g = drawGroove( static_cast<StyleE>( style ), 0.7f, r );
            ++n;
            for ( int i = 0; i < GrooveSteps; ++i )
            {
                bad += g.m_level[i] < 0.0f || g.m_level[i] > g.m_level[0] ? 1 : 0;
                ( i % 2 == 0 ? even : odd ) += g.m_level[i];
            }
            bad += ( g.m_accent & 1u ) == 0 || ( g.m_accent & ~g.m_figure ) != 0 || !g.bassPlays( 0 ) ? 1 : 0;
            air += ( g.m_air & ( g.m_figure | 0x1111u ) ) != 0 ? 1 : 0;
        }
    check( bad == 0 && air == 0 && odd < 0.6f * even,
           "the downbeat the heaviest, the accents on the figure, the air beside it, the sixteenths between soft",
           fmt( "%d wrong, %d airs on the figure of %d; weight between %.2f of the eighths'", bad, air, n,
                static_cast<double>( odd / even ) ) );

    // How loud the bass and the main sequence are between the eighths against on them, and whether a bar's weights come
    // back: with the groove, and without it as before.
    const auto between = []( const char *set )
    {
        double sum[2] = {}, count[2] = {};
        for ( int style = 0; style < 5; ++style )
            for ( uint64_t seed = 1; seed <= 3; ++seed )
            {
                ParamStore p;
                p.parseText( set );
                p.set( p.id( ModuleE::COMPOSE, 0, compose::STYLE ), static_cast<float>( style ) );
                const Score sc = composePiece( p, seed, 8.0 );
                for ( const NoteEvent &e : sc.m_notes )
                {
                    if ( e.m_part != PartE::ROW1 && e.m_part != PartE::ROW2 ) continue;
                    const double x = e.m_beat * 4.0, at = std::round( x );
                    if ( std::fabs( x - at ) > 0.01 ) continue;   // (a ratchet's later triggers)
                    const int k = static_cast<int>( static_cast<long long>( at ) % 2 );
                    sum[k] += e.m_velocity;
                    count[k] += 1.0;
                }
            }
        return ( sum[1] / std::max( 1.0, count[1] ) ) / ( sum[0] / std::max( 1.0, count[0] ) );
    };
    const double with = between( "compose.groove=0.6" ), without = between( "compose.groove=0" );
    check( with < 0.88 && without > 0.93,
           "the sixteenths between the eighths are soft; without the groove as loud as before",
           fmt( "%.2f of the eighths' level, without %.2f", with, without ) );
}

/**
 * The modulation sequencer (Rack.h, ModVoice): a lane of cutoff offsets with its own length, so the timbre's accents
 * wander against the notes; a bright step sounds brighter.
 */
void testModLane()
{
    section( "modulation sequencer" );
    ParamStore p;
    p.parseText( "compose.style=Modern row2.active=1 row2.length=16 row2.division=1/16 row2.mutation=0" );
    Rack r;
    r.setup( p, 4 );
    r.generate( 1, RowRoleE::COUNTER );
    Score s;
    s.clear( 120.0 );
    r.run( s, 32.0 );
    s.sort();
    float              lo = 1e9f, hi = -1e9f;
    std::vector<float> bright;
    for ( const NoteEvent &n : s.m_notes )
        if ( n.m_part == PartE::ROW2 )
        {
            lo = std::min( lo, n.m_bright );
            hi = std::max( hi, n.m_bright );
            bright.push_back( n.m_bright );
        }
    // The lane does not follow the row's 16 steps: the brightness of a bar differs from the next one's.
    bool differs = false;
    for ( size_t i = 0; i + 16 < bright.size() && !differs; ++i ) differs = bright[i] != bright[i + 16];
    check( lo < 0.0f && hi > 0.5f && differs,
           "a lane of its own length: bright and dark steps, not in step with the row",
           fmt( "%.2f .. %.2f octaves", lo, hi ) );
    Score one;
    one.clear( 120.0 );
    one.m_notes.push_back( { 0.0, 0.5, PartE::ROW2, 57, 0.9f, false, false, 0.0f } );
    one.m_notes.push_back( { 1.0, 0.5, PartE::ROW2, 57, 0.9f, false, false, 1.5f } );
    one.m_lengthBeats = 4.0;
    Engine e;
    e.params().parseText(
        "master.level=0 master.motion=0 row2.echo=0 row2.reverb=0 voice2.cutoff=400 voice2.env_amount=0" );
    e.prepare( 48000.0, 256 );
    e.load( one );
    std::vector<float> out, l( 256 ), rr( 256 );
    for ( int done = 0; done < 48000; done += 256 )
    {
        e.process( l.data(), rr.data(), 256 );
        out.insert( out.end(), l.begin(), l.end() );
    }
    auto brightness = [&]( size_t a, size_t b )
    {
        double d = 0.0, en = 0.0;
        for ( size_t i = a + 1; i < b; ++i )
        {
            d += double( out[i] - out[i - 1] ) * ( out[i] - out[i - 1] );
            en += double( out[i] ) * out[i];
        }
        return d / std::max( 1e-30, en );
    };
    const double dark = brightness( 2400, 9600 ), light = brightness( 26400, 33600 );   // 0.05..0.2 s after each onset
    check( light > 1.5 * dark, "a bright step opens the filter for its note",
           fmt( "brightness %.4f against %.4f", light, dark ) );
}

/**
 * The night set (composeNightSet): hours of pieces in mixed styles, a rung of the ladder apart, each laid over the
 * last one's outro on the other bank of rows -- both banks sounding together at every handover -- beat-matched, the
 * drone sliding into the new key.
 */
void testNightSet()
{
    section( "night set" );
    ParamStore p;
    p.parseText( "compose.style=Cosmic compose.concert_minutes=480 compose.night_set=1" );
    const auto   t0 = std::chrono::steady_clock::now();
    const Score  s = composeConcert( p, 11, 480.0 );
    const double took = std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count();
    const double secs = s.m_tempo.secondsAt( s.m_lengthBeats );
    struct Start
    {
        double      m_beat;
        std::string m_style;
    };
    std::vector<Start> starts;
    for ( const Marker &m : s.m_markers )
    {
        const size_t a = m.m_text.find( " (" ), b = m.m_text.find( "): " );
        if ( m.m_text.rfind( "Stueck ", 0 ) != 0 || a == std::string::npos || b == std::string::npos ) continue;
        if ( std::atoi( m.m_text.c_str() + 7 ) == static_cast<int>( starts.size() ) + 1 )
            starts.push_back( { m.m_beat, m.m_text.substr( a + 2, b - a - 2 ) } );
    }
    check( std::fabs( secs - 28800.0 ) < 900.0 && starts.size() >= 25, "a night of pieces, about as long as asked",
           fmt( "%zu pieces, %.2f h, composed in %.1f s", starts.size(), secs / 3600.0, took ) );
    static const char *const ladder[5] = { "Drift", "Doom", "Cosmic", "Modern", "Melodic" };
    auto                     rung = []( const std::string &name )
    {
        for ( int k = 0; k < 5; ++k )
            if ( name == ladder[k] ) return k;
        return -9;
    };
    std::vector<std::string> kinds;
    bool                     adjacent = true, noThird = true;
    for ( size_t i = 0; i < starts.size(); ++i )
    {
        if ( std::find( kinds.begin(), kinds.end(), starts[i].m_style ) == kinds.end() )
            kinds.push_back( starts[i].m_style );
        if ( i > 0 ) adjacent = adjacent && std::abs( rung( starts[i].m_style ) - rung( starts[i - 1].m_style ) ) <= 1;
        if ( i > 1 )
            noThird = noThird &&
                      !( starts[i].m_style == starts[i - 1].m_style && starts[i].m_style == starts[i - 2].m_style );
    }
    check( kinds.size() >= 4 && adjacent && noThird,
           "mixed styles, a rung of the ladder apart, never three of one in a row", fmt( "%zu styles", kinds.size() ) );
    // Every handover: both banks of rows in one bar, no tempo change where the next piece starts, the drone sliding.
    int                    mixed = 0, matched = 0, slid = 0;
    std::vector<NoteEvent> drones;
    for ( const NoteEvent &n : s.m_notes )
        if ( n.m_part == PartE::DRONE ) drones.push_back( n );
    for ( size_t i = 1; i < starts.size(); ++i )
    {
        const double at = starts[i].m_beat;
        bool         both = false;
        for ( double bar = at; bar < at + 32.0 * BeatsPerBar && !both; bar += BeatsPerBar )
        {
            bool lo = false, hi = false;
            auto it = std::lower_bound( s.m_notes.begin(), s.m_notes.end(), bar,
                                        []( const NoteEvent &n, double v ) { return n.m_beat < v; } );
            for ( ; it != s.m_notes.end() && it->m_beat < bar + BeatsPerBar; ++it )
            {
                const NoteEvent &n = *it;
                const int        r = static_cast<int>( n.m_part ) - static_cast<int>( PartE::ROW1 );
                if ( r >= 0 && r < 4 ) lo = true;
                if ( r >= 4 && r < Rows ) hi = true;
            }
            both = lo && hi;
        }
        mixed += both;
        matched += std::fabs( s.m_tempo.bpmAt( at - 0.5 ) - s.m_tempo.bpmAt( at + 0.5 ) ) < 1e-6;
        const NoteEvent *before = nullptr;
        bool             slides = false;
        for ( const NoteEvent &n : drones )
        {
            if ( n.m_beat < at - 1e-6 )
                before = &n;
            else
            {
                slides = std::fabs( n.m_beat - at ) < 1e-6 && before != nullptr && before->m_slide &&
                         before->m_beat + before->m_length > at;
                break;
            }
        }
        slid += slides;
    }
    const int handovers = static_cast<int>( starts.size() ) - 1;
    check( mixed == handovers && matched == handovers, "every handover: the two pieces' rows together, beat-matched",
           fmt( "%d and %d of %d", mixed, matched, handovers ) );
    check( slid == handovers, "the drone slides into the next piece's key", fmt( "%d of %d", slid, handovers ) );
}

/**
 * The variation planner (the style guide's 4.3 and 6.4): inside a phase no sixteen bars pass without a planned
 * variation of a row; a break before the peak silences the rows and the drums; the decay lane lengthens a note's
 * filter envelope.
 */
void testVariations()
{
    section( "variations and breaks" );
    size_t events = 0;
    int    gaps = 0, tooLong = 0, breaks = 0, loud = 0;
    for ( const char *st : { "Melodic", "Modern", "Cosmic" } )
    {
        for ( uint64_t seed : { 3u, 4u, 5u } )
        {
            ParamStore p;
            p.parseText( std::string( "compose.style=" ) + st );
            const Score         s = composePiece( p, seed, 10.0 );
            std::vector<double> at, entries;
            for ( const RackEvent &e : s.m_rack )
            {
                if ( e.m_op == RackOpE::GATE || e.m_op == RackOpE::OCTAVE_STEP || e.m_op == RackOpE::DIRECTION ||
                     e.m_op == RackOpE::THEME || e.m_op == RackOpE::SET_LENGTH )
                    at.push_back( e.m_beat );
                if ( e.m_op == RackOpE::START && e.m_row == 0 ) entries.push_back( e.m_beat );
            }
            std::sort( at.begin(), at.end() );
            events += at.size();
            for ( size_t i = 1; i < at.size(); ++i )
            {
                if ( at[i] - at[i - 1] <= 1e-9 ) continue;
                ++gaps;
                bool newPhase = false;
                for ( double b : entries ) newPhase = newPhase || ( b > at[i - 1] && b <= at[i] );
                if ( at[i] - at[i - 1] > 16.0 * BeatsPerBar + 1e-6 && !newPhase ) ++tooLong;
            }
            // A break: the same rows stop at one beat and start again two or four bars later.
            for ( const RackEvent &e : s.m_rack )
            {
                if ( e.m_op != RackOpE::STOP || e.m_row != 0 ) continue;
                // (The bass alone may rest as well: planLayerMoves. In a break the main sequence stops with it.)
                bool together = false;
                for ( const RackEvent &o : s.m_rack )
                    together = together ||
                               ( o.m_op == RackOpE::STOP && o.m_row == 1 && std::fabs( o.m_beat - e.m_beat ) < 1e-6 );
                if ( !together ) continue;
                for ( const RackEvent &f : s.m_rack )
                {
                    if ( f.m_op != RackOpE::START || f.m_row != 0 ) continue;
                    const double len = f.m_beat - e.m_beat;
                    if ( std::fabs( len - 2 * BeatsPerBar ) > 1e-6 && std::fabs( len - 4 * BeatsPerBar ) > 1e-6 )
                        continue;
                    ++breaks;
                    for ( const NoteEvent &n : s.m_notes )
                    {
                        const int r = static_cast<int>( n.m_part ) - static_cast<int>( PartE::ROW1 );
                        if ( ( ( r >= 0 && r < Rows ) || n.m_part == PartE::DRUMS ) && n.m_beat >= e.m_beat - 1e-6 &&
                             n.m_beat < f.m_beat - 1e-6 )
                            ++loud;
                    }
                }
            }
        }
    }
    check( events > 0 && tooLong == 0, "no sixteen bars of a phase without a planned variation",
           fmt( "%zu events, %d of %d gaps too long", events, tooLong, gaps ) );
    check( breaks > 0 && loud == 0, "breaks before the peak: the rows and the drums silent",
           fmt( "%d breaks, %d notes in them", breaks, loud ) );

    // The decay lane: the same note with its decay lengthened is brighter a fifth of a second later.
    Score one;
    one.clear( 120.0 );
    one.m_notes.push_back( { 0.0, 1.0, PartE::ROW2, 45, 0.9f, false, false, 0.0f, -1.0f } );
    one.m_notes.push_back( { 2.0, 1.0, PartE::ROW2, 45, 0.9f, false, false, 0.0f, 1.5f } );
    one.m_lengthBeats = 4.0;
    Engine e;
    e.params().parseText( "master.level=0 master.motion=0 row2.echo=0 row2.reverb=0 voice2.cutoff=250 "
                          "voice2.env_amount=4 voice2.decay=100" );
    e.prepare( 48000.0, 256 );
    e.load( one );
    std::vector<float> out, l( 256 ), rr( 256 );
    for ( int done = 0; done < 96000; done += 256 )
    {
        e.process( l.data(), rr.data(), 256 );
        out.insert( out.end(), l.begin(), l.end() );
    }
    auto brightness = [&]( size_t a, size_t b )
    {
        double d = 0.0, en = 0.0;
        for ( size_t i = a + 1; i < b; ++i )
        {
            d += double( out[i] - out[i - 1] ) * ( out[i] - out[i - 1] );
            en += double( out[i] ) * out[i];
        }
        return d / std::max( 1e-30, en );
    };
    const double shortTail = brightness( 1440, 5760 ),
                 longTail = brightness( 49440, 53760 );   // 0.03..0.12 s after each onset
    check( longTail > 1.5 * shortTail, "the decay lane: a longer filter decay keeps the note open longer",
           fmt( "%.5f against %.5f", longTail, shortTail ) );
}

/**
 * The composer's sounds (compose.pick_sounds): a preset for every synth from the groups of its part, the bass not
 * too bright and the main sequence resonant; other seeds other sounds; a reroll of the sounds leaves the notes; the
 * hands move around the preset's cutoff; off, the knobs alone; in a night set the second bank's rows get theirs.
 */
void testSounds()
{
    section( "the composer's sounds" );
    ParamStore p;
    p.parseText( "compose.style=Melodic" );
    const Score a = composePiece( p, 7, 8.0 );
    auto        pickOf = []( const Score &s, ModuleE m, int inst )
    {
        for ( const SoundPick &k : s.m_sounds )
            if ( k.m_module == static_cast<int>( m ) && k.m_instance == inst ) return k.m_preset;
        return -1;
    };
    int synths = 0;
    for ( ModuleE m :
          { ModuleE::LEAD, ModuleE::DRONE, ModuleE::TAPE, ModuleE::STRINGS, ModuleE::DRUMS, ModuleE::ATMOS } )
        synths += pickOf( a, m, 0 ) >= 0;
    const int                       bass = pickOf( a, ModuleE::VOICE, 0 ), main = pickOf( a, ModuleE::VOICE, 1 );
    const std::vector<SoundPreset> &voices = factoryPresets( ModuleE::VOICE );
    const std::string               bassGroup = bass >= 0 ? voices[static_cast<size_t>( bass )].m_group : "",
                                    mainGroup = main >= 0 ? voices[static_cast<size_t>( main )].m_group : "";
    const bool bassFits = bass >= 0 && presetIsFoundation( ModuleE::VOICE, voices[static_cast<size_t>( bass )] );
    {
        // Within a piece no two rows from one group (23.12.2026).
        int    pieces = 0, twice = 0;
        double      highest = 0.0;   // of the pieces' leads and guitars, each one's mean
        std::string where;
        for ( const char *style : { "Cosmic", "Doom", "Melodic", "Modern", "Drift" } )
            for ( uint64_t seed = 1; seed <= 12; ++seed )
            {
                ParamStore q;
                q.parseText( std::string( "compose.style=" ) + style );
                // (A third phase returns to the first one's sound: the same preset on the same row counts once.)
                std::set<std::pair<int, int>> sounds;
                const Score                   made = composePiece( q, seed, 6.0 );
                for ( const PartE part : { PartE::LEAD, PartE::GUITAR } )
                {
                    double sum = 0.0, length = 0.0;
                    int    notes = 0;
                    for ( const NoteEvent &n : made.m_notes )
                        if ( n.m_part == part ) sum += n.m_length * n.m_pitch, length += n.m_length, ++notes;
                    // (Two calls of two notes before the sequence are no line with a register of its own.)
                    if ( notes < 8 || sum / length <= highest ) continue;
                    highest = sum / length;
                    where = fmt( "%s, seed %d, %s", style, static_cast<int>( seed ),
                                 part == PartE::LEAD ? "lead" : "guitar" );
                }
                for ( const SoundPick &k : made.m_sounds )
                    if ( k.m_module == static_cast<int>( ModuleE::VOICE ) )
                        sounds.insert( { k.m_instance, k.m_preset } );
                std::vector<int> groups;
                for ( const auto &s : sounds ) groups.push_back( s.second / 64 );
                std::sort( groups.begin(), groups.end() );
                ++pieces;
                twice += std::adjacent_find( groups.begin(), groups.end() ) != groups.end();
            }
        check( highest <= 68.0, "no piece's lead or guitar lies over G#4 on average",
               fmt( "at most %.1f (%s)", highest, where.c_str() ) );
        check( twice == 0, "every row of a piece from a group of its own", fmt( "%d of %d pieces", twice, pieces ) );
    }
    check( synths == 6 && bassFits && main >= 0, "a preset for every synth, the bass from a bass group",
           fmt( "%d synths; bass \"%s\" (%s), main sequence \"%s\" (%s)", synths,
                bass >= 0 ? voices[static_cast<size_t>( bass )].m_name.c_str() : "-", bassGroup.c_str(),
                main >= 0 ? voices[static_cast<size_t>( main )].m_name.c_str() : "-", mainGroup.c_str() ) );
    // Where the knobs stand at the start: the bass's cutoff at most 420 Hz, the main sequence's resonance at least 0.45.
    // The settings' offset of a knob at the start (hand 1's steps; the hands' own start after them).
    auto setting = []( const Score &s, int id )
    {
        float v = 0.0f;
        for ( const Gesture &g : s.m_gestures )
            if ( g.m_param == id && g.m_hand == 1 && g.m_beat <= 0.0 ) v = g.m_to;
        return v;
    };
    auto at0 = [&]( const Score &s, int id )
    {
        for ( const KnobSet &k : s.m_knobs )
            if ( k.m_param == id && k.m_beat <= 0.0 ) return k.m_value;   // the knob itself (26.09.2026)
        return p.fromNormalised( id, std::clamp( p.toNormalised( id, p.get( id ) ) + setting( s, id ), 0.0f, 1.0f ) );
    };
    const float cut = at0( a, p.id( ModuleE::VOICE, 0, voice::CUTOFF ) ),
                res = at0( a, p.id( ModuleE::VOICE, 1, voice::RESONANCE ) );
    // (One of the further groups, behind the first sixteen, keeps the resonance it has.)
    float own = 0.449f;
    if ( main >= 16 * 64 )
        for ( const auto &v : voices[static_cast<size_t>( main )].m_values )
            if ( v.first == voice::RESONANCE ) own = v.second - 0.001f;
    check( cut <= 421.0f && res >= own, "nudged to the part: a dark enough bass, a resonant main sequence",
           fmt( "%.0f Hz, resonance %.2f", cut, res ) );
    std::vector<int> basses;
    for ( uint64_t seed : { 1u, 2u, 3u, 4u, 5u } )
    {
        const int b = pickOf( composePiece( p, seed, 6.0 ), ModuleE::VOICE, 0 );
        if ( std::find( basses.begin(), basses.end(), b ) == basses.end() ) basses.push_back( b );
    }
    check( basses.size() >= 3, "other pieces, other sounds", fmt( "%zu basses in five pieces", basses.size() ) );
    Curation cur;
    cur.reroll( "sounds" );
    const Score b = composePiece( p, 7, 8.0, 0, &cur );
    bool        sameNotes = a.m_notes.size() == b.m_notes.size();
    for ( size_t i = 0; sameNotes && i < a.m_notes.size(); ++i )
        sameNotes = a.m_notes[i].m_beat == b.m_notes[i].m_beat && a.m_notes[i].m_pitch == b.m_notes[i].m_pitch;
    check( sameNotes && pickOf( b, ModuleE::VOICE, 0 ) != bass,
           "a reroll of the sounds draws new sounds and leaves the notes", "" );
    // The hands' first movement of the bass's cutoff begins where the preset put it (within their reach of it).
    const int   cid = p.id( ModuleE::VOICE, 0, voice::CUTOFF );
    const float base = setting( a, cid );
    float       first = 99.0f;
    for ( const Gesture &g : a.m_gestures )
        if ( g.m_param == cid && g.m_hand <= 1 && g.m_length > 0.0 )
        {
            first = g.m_from;
            break;
        }
    check( std::fabs( first - base ) <= 0.5f, "the hands move the cutoff around the preset's",
           fmt( "preset %.2f, first move from %.2f", base, first ) );
    ParamStore off;
    off.parseText( "compose.style=Melodic compose.pick_sounds=0" );
    check( composePiece( off, 7, 8.0 ).m_sounds.empty(), "off: no presets, the knobs as they are", "" );
    ParamStore night;
    night.parseText( "compose.style=Cosmic compose.night_set=1" );
    const Score n = composeConcert( night, 5, 40.0 );
    bool        high = false;
    for ( const SoundPick &k : n.m_sounds )
        high = high || ( k.m_module == static_cast<int>( ModuleE::VOICE ) && k.m_instance >= 4 );
    check( high, "a night set: the second bank's rows get their own sounds", fmt( "%zu picks", n.m_sounds.size() ) );
    // The sounds are the knobs themselves (26.09.2026): no offset of a knob the piece sets, the engine puts them on the
    // knobs as it loads the piece, and a concert's next piece puts its own on as it begins -- and back on a jump back.
    std::string why;
    for ( const KnobSet &k : a.m_knobs )
        for ( const Gesture &g : a.m_gestures )
            if ( g.m_param == k.m_param && g.m_hand == 1 && g.m_beat <= 1e-9 && g.m_shape == GestureShapeE::STEP &&
                 why.empty() )
                why = "offset on " + p.key( k.m_param );
    Engine e;
    e.params().parseText( "compose.style=Melodic" );
    e.prepare( 48000.0, 512 );
    e.load( a );
    for ( const KnobSet &k : a.m_knobs )
        if ( e.params().get( k.m_param ) != k.m_value && why.empty() )
            why = fmt( "%s is %g, not %g", p.key( k.m_param ).c_str(), e.params().get( k.m_param ), k.m_value );
    check( why.empty() && !a.m_knobs.empty(), "the sounds are set on the knobs, not as offsets",
           why.empty() ? fmt( "%zu knobs set", a.m_knobs.size() ) : why );
    // The mix as well (the user, 26.09.2026): the piece's pans, sends, low cuts on the faders, no step at its start left;
    // the counter rows out to alternating sides, the bass in the middle.
    int mixKnobs = 0, steps = 0;
    for ( const KnobSet &k : a.m_knobs ) mixKnobs += k.m_kind == 1;
    for ( int r = 0; r < Rows; ++r )
        for ( int idx : { row::PAN, row::ECHO_SEND, row::LOW_CUT, row::DISTANCE } )
            for ( const Gesture &g : a.m_gestures )
                steps +=
                    g.m_param == p.id( ModuleE::ROW, r, idx ) && g.m_beat <= 1e-9 && g.m_shape == GestureShapeE::STEP;
    const float pan0 = knobAt( p, a, p.id( ModuleE::ROW, 0, row::PAN ) ),
                pan2 = knobAt( p, a, p.id( ModuleE::ROW, 2, row::PAN ) );
    const float pan3 = knobAt( p, a, p.id( ModuleE::ROW, 3, row::PAN ) );
    check( mixKnobs > 10 && steps == 0 && pan0 == 0.0f && pan2 * pan3 < 0.0f,
           "the mix is set on the faders, the moves along the form from there",
           fmt( "%d mix knobs, %d steps left; pans %.2f, %.2f, %.2f", mixKnobs, steps, pan0, pan2, pan3 ) );
    // A concert's next piece puts its sounds on the knobs as it begins, on the sample's cell; a jump back into the first
    // piece puts the first's on again, a jump inside a piece leaves the knobs as the player has them.
    Score con;
    con.clear( 120.0 );
    con.m_lengthBeats = 32.0;
    const int cutId = p.id( ModuleE::VOICE, 0, voice::CUTOFF ), vcoId = p.id( ModuleE::VOICE, 0, voice::VCO );
    con.m_knobs = { { 0.0, cutId, 300.0f, static_cast<int>( ModuleE::VOICE ), 0 },
                    { 0.0, vcoId, 1.0f, static_cast<int>( ModuleE::VOICE ), 0 },
                    { 16.0, cutId, 900.0f, static_cast<int>( ModuleE::VOICE ), 0 },
                    { 16.0, vcoId, 3.0f, static_cast<int>( ModuleE::VOICE ), 0 } };
    Engine ce;
    ce.prepare( 48000.0, 512 );
    ce.load( con );
    std::vector<float> l( 512 ), r( 512 );
    const bool         atFirst = ce.params().get( cutId ) == 300.0f && ce.params().get( vcoId ) == 1.0f;
    ce.params().set( cutId, 450.0f );   // the player's hand in the first piece
    while ( ce.beat() < 15.9 ) ce.process( l.data(), r.data(), 512 );
    const bool atKept = ce.params().get( cutId ) == 450.0f;
    while ( ce.beat() < 16.1 ) ce.process( l.data(), r.data(), 512 );
    const bool atSecond = ce.params().get( cutId ) == 900.0f && ce.params().get( vcoId ) == 3.0f;
    ce.seek( 20.0 );
    ce.params().set( cutId, 700.0f );
    ce.seek( 24.0 );   // inside the second piece: the hand's value stays
    const bool atInside = ce.params().get( cutId ) == 700.0f;
    ce.seek( 4.0 );   // back into the first: its sounds
    const bool atBack = ce.params().get( cutId ) == 300.0f && ce.params().get( vcoId ) == 1.0f;
    check( atFirst && atKept && atSecond && atInside && atBack,
           "a concert's next piece brings its sounds on the knobs, a jump back the first's",
           fmt( "start %d, hand kept %d, next piece %d, jump inside %d, jump back %d", atFirst, atKept, atSecond,
                atInside, atBack ) );
    // The second sequence phase in another sound (23.12.2026): the main sequence only, while its row is silent, the
    // cutoff's knob where it was, a third phase back in the first sound. A jump over the change takes that sound with
    // it and leaves every other knob as the player has it.
    int         later = 0, changed = 0, sounding = 0, elsewhere = 0, moved = 0;
    const int   mainCut = p.id( ModuleE::VOICE, 1, voice::CUTOFF );
    const int   mainLevel = p.id( ModuleE::ROW, 1, row::LEVEL );
    std::string jumps;
    for ( int st = 0; st < 5; ++st )
        for ( uint64_t seed = 1; seed <= 4; ++seed )
        {
            ParamStore q;
            q.set( q.id( ModuleE::COMPOSE, 0, compose::STYLE ), static_cast<float>( st ) );
            const Score         sc = composePiece( q, seed, 12.0 );
            std::vector<double> entries;
            for ( const Marker &m : sc.m_markers )
                if ( m.m_text.rfind( "Einsatz", 0 ) == 0 ) entries.push_back( m.m_beat );
            later += entries.size() > 1;
            double at = -1.0;
            for ( const KnobSet &k : sc.m_knobs )
            {
                if ( k.m_kind != PartKnob ) continue;
                if ( at < 0.0 ) at = k.m_beat;
                elsewhere += k.m_instance != 1;
                moved += k.m_param == mainCut;
            }
            changed += at >= 0.0;
            for ( const NoteEvent &n : sc.m_notes )
                sounding += at >= 0.0 && n.m_part == PartE::ROW2 && n.m_beat < at - 1e-6 && n.m_beat + n.m_length > at;
            if ( at < 0.0 || !jumps.empty() ) continue;
            Engine je;
            je.params().copyValuesFrom( q );
            je.prepare( 48000.0, 512 );
            je.load( sc );
            const int   lead = q.id( ModuleE::LEAD, 0, lead::CUTOFF );
            const float before = je.params().get( mainLevel );
            je.params().set( lead, 1234.0f );
            je.seek( at + 1.0 );
            bool there = je.params().get( lead ) == 1234.0f && je.soundPart() == at;
            for ( const KnobSet &k : sc.m_knobs )
                there = there && ( k.m_beat != at || je.params().get( k.m_param ) == k.m_value );
            je.seek( 0.0 );
            const bool back =
                je.params().get( lead ) == 1234.0f && je.params().get( mainLevel ) == before && je.soundPart() < 0.0;
            jumps = fmt( "there %d, back %d", there, back );
        }
    check( later > 0 && changed >= ( 3 * later + 3 ) / 4 && sounding == 0 && elsewhere == 0 && moved == 0,
           "the second phase's main sequence in another sound, changed while it is silent",
           fmt( "%d of %d pieces with a second phase, %d notes over the change, %d knobs of other rows, %d cutoffs",
                changed, later, sounding, elsewhere, moved ) );
    check( jumps == "there 1, back 1", "a jump over the change takes the phase's sound and leaves the other knobs",
           jumps );
}

/** @brief The bands of hearing a pad is kept as (padHeard), from 40 Hz to 14 kHz. */

/** @brief A synth whose presets are chosen by ear (POOL_SYNTH: its place here). */
struct PooledSynth
{
    ModuleE     m_module;   ///< the synth
    const char *m_name;     ///< its table in PresetPicks.inl
    PartE       m_part;     ///< the part that plays it
    pool::PlayE m_play;     ///< the phrase
    int         m_base;     ///< its lowest note
};
/** @brief The banks whose drafts are played and measured. */
const PooledSynth PooledSynths[] = {
    { ModuleE::VOICE, "Voice", PartE::ROW1, pool::PlayE::SEQUENCE, 57 },
    { ModuleE::LEAD, "Lead", PartE::LEAD, pool::PlayE::LINE, 60 },
    { ModuleE::DRONE, "Drone", PartE::DRONE, pool::PlayE::DRONE, 36 },
    { ModuleE::TAPE, "Tape", PartE::TAPE_KEYS, pool::PlayE::CHORD, 48 },
    { ModuleE::STRINGS, "Strings", PartE::STRINGS, pool::PlayE::CHORD, 48 },
    { ModuleE::POLY, "Poly", PartE::PAD, pool::PlayE::CHORD, 48 },
    { ModuleE::DRUMS, "Drums", PartE::DRUMS, pool::PlayE::SEQUENCE, 36 },
    { ModuleE::GUITAR, "Guitar", PartE::GUITAR, pool::PlayE::LINE, 55 },
};

/**
 * @brief Plays a sound's phrase, the channel alone (Engine::setDry).
 * @param[in]  synth   which of PooledSynths
 * @param[in]  preset  the sound
 * @param[in]  knobs   knobs over it, as text
 * @param[out] l       left
 * @param[out] r       right
 */
void playPooled( const PooledSynth &synth, const SoundPreset &preset, const char *knobs, std::vector<float> &l,
                 std::vector<float> &r )
{
    const DenormalGuard guard;
    Engine              e;
    e.params().parseText( "master.level=-20 master.motion=0 atmos.level=-60 compose.pick_sounds=0" );
    applyPreset( e.params(), synth.m_module, 0, preset );
    for ( const char *strip : { "row1", "lead", "drone", "tape", "strings", "poly", "guitar" } )
        e.params().parseText( fmt( "%s.low_cut=30 %s.distance=0", strip, strip ) );
    e.params().parseText( "poly.level=0 lead.auto_pan=0 drone.auto_pan=0" );
    e.params().parseText( knobs );
    Score sc;
    sc.clear( 120.0 );
    sc.m_lengthBeats = 30.0;
    const bool              bass = synth.m_module == ModuleE::VOICE && presetIsFoundation( synth.m_module, preset );
    std::vector<pool::Note> phrase = pool::phrase( synth.m_play, synth.m_base - ( bass ? 24 : 0 ) );
    if ( synth.m_module == ModuleE::DRUMS )
    {
        // The kit: kick and snare, then the hats, then the toms, the rim and the shaker.
        phrase.clear();
        for ( int i = 0; i < 7; ++i ) phrase.push_back( { 0.5 * i, 0.2, i % 2 == 0 ? 36 : 38 } );
        for ( int i = 0; i < 12; ++i ) phrase.push_back( { 3.9 + 0.2 * i, 0.1, i % 4 == 2 ? 46 : 42 } );
        for ( int i = 0; i < 6; ++i ) phrase.push_back( { 6.9 + 0.5 * i, 0.2, i % 2 == 0 ? 45 : 48 } );
        for ( int i = 0; i < 12; ++i ) phrase.push_back( { 7.0 + 0.25 * i, 0.1, i % 3 == 0 ? 37 : 70 } );
    }
    for ( const pool::Note &n : phrase )
        sc.m_notes.push_back( { 2.0 * n.m_at, 2.0 * n.m_length, synth.m_part, n.m_pitch, 0.75f, false, false } );
    e.setDry( true );
    e.prepare( 48000.0, 256 );
    e.load( sc );
    for ( size_t done = 0; done < l.size(); done += 256 )   // (the knob check asks for less than a whole phrase)
        e.process( l.data() + done, r.data() + done, static_cast<int>( std::min<size_t>( 256, l.size() - done ) ) );
}

/**
 * @brief POOL_FILE=\<file\>: the sounds of synth POOL_SYNTH for Tools/preset_select.py (PresetPool.h). First ten plain pads
 *        that say what a clear difference is.
 * @param[in] path  where to
 */
void writePadPool( const char *path )
{
    const std::string plain =
        "poly.table=0 poly.position=0.5 poly.scan=0 poly.detune=6 poly.cutoff=2000 poly.resonance=0.1 "
        "poly.env_amount=0 poly.attack=0.05 poly.release=1 poly.chorus=0.4 poly.tone=0 poly.motion=0 "
        "poly.filter=0 poly.filter_mode=0 ";
    const char *const               other[] = { "",
                                                "poly.position=0.75",
                                                "poly.position=0.25",
                                                "poly.position=0",
                                                "poly.cutoff=1000",
                                                "poly.attack=1.5",
                                                "poly.resonance=0.6",
                                                "poly.motion=2 poly.motion_depth=0.8 poly.motion_rate=0.3",
                                                "poly.motion=8 poly.motion_depth=0.8 poly.motion_rate=0.3",
                                                "poly.spread=0 poly.chorus=0" };
    const int                       which = std::clamp( pool::number( "POOL_SYNTH", 5 ), 0, 7 );
    const PooledSynth              &synth = PooledSynths[which];
    const std::vector<SoundPreset> &bank = factoryPresets( synth.m_module );
    pool::Pool p = pool::plan( synth.m_name, synth.m_play, synth.m_base, static_cast<int>( bank.size() / 64 ),
                               static_cast<int>( std::size( other ) ) );
    if ( synth.m_module == ModuleE::DRUMS )
    {
        p.m_held = false;
        p.m_highest = 127;   // (a hat is no whistle)
    }
    if ( synth.m_module == ModuleE::GUITAR ) p.m_highest += 7;   // (a plucked string's own overtones)
    if ( pool::number( "POOL_KNOBS", 0 ) != 0 )
    {
        std::vector<pool::Knob> list;
        const ParamStore        probe;
        for ( int k = 0; k < ParamStore::moduleCount( synth.m_module ); ++k )
        {
            const ParamDesc &d = probe.desc( probe.base( synth.m_module ) + k );
            if ( !presetLeaves( synth.m_module, k ) ) list.push_back( { d.m_key, d.m_minValue, d.m_maxValue, k } );
        }
        return pool::knobs(
            synth.m_name, list,
            [&]( int base, const pool::Knob *knob, float v, std::vector<float> &l, std::vector<float> &r )
            {
                SoundPreset s =
                    presetCandidate( synth.m_module, ( base * p.m_groups / 6 + base / 6 ) % p.m_groups, 5 + base / 6 );
                if ( knob != nullptr ) s.m_values.emplace_back( knob->m_index, v );
                playPooled( synth, s, "", l, r );
            } );
    }
    pool::write( path, p,
                 [&]( const pool::Job &j, std::vector<float> &l, std::vector<float> &r )
                 {
                     if ( j.m_group < 0 )
                         playPooled( PooledSynths[5], SoundPreset{}, ( plain + other[j.m_draw] ).c_str(), l, r );
                     else if ( p.m_draws < 0 )
                         playPooled( synth, presetCandidate( synth.m_module, j.m_group, -1 - j.m_draw ),
                                     which == 5 ? "poly.tone=0 poly.motion=0" : "", l, r );
                     else if ( p.m_draws > 0 )
                         playPooled( synth, presetCandidate( synth.m_module, j.m_group, j.m_draw ), "", l, r );
                     else
                         playPooled( synth, bank[static_cast<size_t>( 64 * j.m_group + j.m_draw )], "", l, r );
                 } );
}

/**
 * A change of the pads' motion while they sound (02.01.2027): every pair, at every place between two control points,
 * stays finite and bounded. Until then the new motion ran on the old one's numbers up to the next control point -- a
 * delay in samples as an all-pass coefficient --, and the pad was not a number from there on (found in Phosphene).
 */
void testMotionChange()
{
    section( "PadLayer: the motion changes while the pad sounds" );
    int         bad = 0, pairs = 0;
    std::string first;
    for ( int from = 0; from < PadMotionCount; ++from )
        for ( int to = 0; to < PadMotionCount; ++to )
            for ( const int at : { 16, 48, 4801, 4815 } )
            {
                PadLayer p;
                p.prepare( 48000.0, 7 );
                PadLayerSettings s;
                s.m_motion = from;
                s.m_depth = s.m_tint = 1.0f;
                p.set( s );
                std::vector<float> l( 9600 ), r( l.size() );
                for ( size_t i = 0; i < l.size(); ++i )
                    l[i] = r[i] = 0.5f * static_cast<float>( std::sin( 2.0 * 3.14159265358979 * 220.0 * static_cast<double>( i ) / 48000.0 ) );
                p.process( l.data(), r.data(), at );
                s.m_motion = to;
                p.set( s );
                p.process( l.data() + at, r.data() + at, static_cast<int>( l.size() ) - at );
                bool ok = true;
                for ( size_t i = 0; i < l.size(); ++i ) ok = ok && std::fabs( l[i] ) < 8.0f && std::fabs( r[i] ) < 8.0f;
                ++pairs;
                if ( !ok && bad++ == 0 )
                    first = fmt( "; first %s to %s after %d samples", PadMotionNames[from], PadMotionNames[to], at );
            }
    check( bad == 0, "from every motion to every other the pad stays finite and bounded",
           fmt( "%d of %d changes bad", bad, pairs ) + first );
}

/**
 * The pads' second body and their motion (PadLayer.h): every spectrum in tune although it is wide, none far over its key,
 * all equally loud; every motion keeps the pitch and the level; the same sound however the blocks are cut.
 */
void testPadLayer()
{
    section( "the pads' second body and motion" );
    if ( const char *path = std::getenv( "POOL_FILE" ) ) return writePadPool( path );
    constexpr int N = 1 << 17;
    const Fft     fft( N );
    const double  bin = 48000.0 / N;
    const auto    start = std::chrono::steady_clock::now();
    {
        PadLayer p;
        p.prepare( 48000.0, 1 );
    }
    const double built = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - start ).count();
    // A key held for a second, then N samples; what goes in beside the tone: nothing or a saw of three keys.
    double spent = 0.0, sounded = 0.0;
    auto   render = [&]( const PadLayerSettings &s, const std::vector<int> &keys, bool saw, int block, int samples )
    {
        PadLayer p;
        p.prepare( 48000.0, 7 );
        p.set( s );
        for ( size_t k = 0; k < keys.size(); ++k ) p.noteOn( keys[k], 0.8f, static_cast<int>( k ) );
        std::vector<float> l( static_cast<size_t>( samples ) ), r;
        double             ph[3] = { 0.1, 0.5, 0.8 };
        for ( float &v : l )
            for ( size_t k = 0; saw && k < keys.size() && k < 3; ++k )
            {
                v += 0.05f * static_cast<float>( 2.0 * ph[k] - 1.0 );
                ph[k] = std::fmod( ph[k] + midiToHz( keys[k] ) / 48000.0, 1.0 );
            }
        r = l;
        const auto at = std::chrono::steady_clock::now();
        for ( int d = 0; d < samples; d += block )
            p.process( l.data() + d, r.data() + d, std::min( block, samples - d ) );
        spent += std::chrono::duration<double>( std::chrono::steady_clock::now() - at ).count();
        sounded += samples / 48000.0;
        return std::make_pair( l, r );
    };
    struct Heard
    {
        double m_db, m_cents, m_middle, m_width;
    };
    // The level, how far the energy around the harmonics of @p key lies off them, where half of it lies, the sides' unlikeness.
    auto listen = [&]( const std::pair<std::vector<float>, std::vector<float>> &s, int key )
    {
        std::vector<std::complex<double>> a( N );
        const size_t                      from = s.first.size() - N;
        double                            power = 0.0, side = 0.0;
        for ( int i = 0; i < N; ++i )
        {
            const double l = s.first[from + static_cast<size_t>( i )], r = s.second[from + static_cast<size_t>( i )];
            a[static_cast<size_t>( i )] = l * ( 0.5 - 0.5 * std::cos( 6.283185307179586 * i / N ) );
            power += 0.5 * ( l * l + r * r );
            side += 0.25 * ( l - r ) * ( l - r );
        }
        fft.transform( a, false );
        const double f0 = midiToHz( key );
        double       weight = 0.0, off = 0.0, all = 0.0, half = 0.0, middle = 0.0;
        for ( int b = 1; b < N / 2; ++b ) all += std::norm( a[static_cast<size_t>( b )] );
        for ( int b = 1; b < N / 2 && middle == 0.0; ++b )
            if ( ( half += std::norm( a[static_cast<size_t>( b )] ) ) >= 0.5 * all ) middle = b * bin;
        for ( int n = 1; n <= 8; ++n )
            for ( int b = static_cast<int>( n * f0 * 0.965 / bin ); b <= static_cast<int>( n * f0 * 1.036 / bin ); ++b )
            {
                const double p = std::norm( a[static_cast<size_t>( b )] );
                weight += p;
                off += p * 1200.0 * std::log2( b * bin / ( n * f0 ) );
            }
        return Heard{ 10.0 * std::log10( power / N + 1e-20 ), off / std::max( weight, 1e-20 ), middle / f0,
                      std::sqrt( side / std::max( power, 1e-20 ) ) };
    };
    PadLayerSettings s;
    s.m_mix = 1.0f;
    s.m_attackS = 0.05f;
    s.m_walk = 0.0f;
    s.m_cutoffHz = 12000.0f;
    double      low = 1e9, high = -1e9, cents = 0.0, middle = 0.0, narrow = 1.0, wide = 0.0;
    std::string worst, highest, list;
    for ( int t = 1; t < PadToneCount; ++t )
        for ( int bright = 0; bright < 2; ++bright )
        {
            s.m_tone = t;
            s.m_colour = static_cast<float>( bright );
            const Heard h = listen( render( s, { 57 }, false, 256, 48000 + N ), 57 );
            low = std::min( low, h.m_db );
            high = std::max( high, h.m_db );
            narrow = std::min( narrow, h.m_width );
            wide = std::max( wide, h.m_width );
            if ( std::fabs( h.m_cents ) > std::fabs( cents ) )
            {
                cents = h.m_cents;
                worst = PadToneNames[t];
            }
            if ( h.m_middle > middle )
            {
                middle = h.m_middle;
                highest = PadToneNames[t];
            }
            list += fmt( " %s %.1f/%.1f/%.1f", PadToneNames[t], h.m_db, h.m_cents, h.m_middle );
        }
    check( std::fabs( cents ) < 3.0, "every spectrum in tune, however wide",
           fmt( "at most %.1f cents off (%s); built in %.0f ms", cents, worst.c_str(), built ) );
    check( middle <= 4.1, "none sounds far over its key",
           fmt( "half the energy under %.1f times the key (%s)", middle, highest.c_str() ) );
    check( high - low < 5.0, "all about equally loud", fmt( "%.1f .. %.1f dB;", low, high ) + list );
    check( narrow > 0.1 && wide > 0.6, "a choir fills the stage, an organ stands in one place",
           fmt( "%.2f .. %.2f", narrow, wide ) );
    // The motions over a saw chord.
    PadLayerSettings m;
    m.m_depth = 1.0f;
    m.m_rateHz = 0.5f;
    const Heard dry = listen( render( m, { 45 }, true, 256, 48000 + N ), 45 );
    double      level = 0.0, bent = 0.0;
    std::string moves;
    for ( int t = 1; t < PadMotionCount; ++t )
    {
        m.m_motion = t;
        const Heard h = listen( render( m, { 45 }, true, 256, 48000 + N ), 45 );
        level = std::max( level, std::fabs( h.m_db - dry.m_db ) );
        bent = std::max( bent, std::fabs( h.m_cents - dry.m_cents ) );
        moves += fmt( " %s %+.1f dB %+.1f ct", PadMotionNames[t], h.m_db - dry.m_db, h.m_cents - dry.m_cents );
    }
    check( level < 4.0 && bent < 3.0, "every motion keeps level and pitch", moves );
    // However the blocks are cut.
    s.m_tone = 2;
    s.m_walk = 1.0f;
    s.m_air = s.m_low = s.m_dust = 0.5f;
    s.m_motion = 1;
    bool same = true;
    for ( int t = 1; t < PadMotionCount && same; ++t )
    {
        s.m_motion = t;
        const auto a = render( s, { 50, 57, 65 }, true, 256, 24000 ), b = render( s, { 50, 57, 65 }, true, 97, 24000 );
        same = a == b;
    }
    check( same, "the same sound however the blocks are cut",
           fmt( "%.2f %% of a core for one key", 100.0 * spent / sounded ) );
}

/**
 * The wavetables and the pad synth (Wavetable.h, Poly.h): every table built; a high note reads a poorer level; the
 * synth sounds, scans its table, fades after the key and does not care how the blocks are cut; 1024 presets and more with
 * names of their own; the composer's pads never make a third plane.
 */
void testPoly()
{
    section( "wavetables and the pad synth" );
    int built = 0, frames = 0;
    for ( int i = 0; i < WavetableCount; ++i )
    {
        built += !wavetable( i ).empty();
        frames += wavetable( i ).m_frames;
    }
    const int hi = cycleLevelFor( 4000.0, 48000.0, -1 ), lo = cycleLevelFor( 100.0, 48000.0, -1 );
    check( built == WavetableCount && CycleTable::levelHarmonics( hi ) * 4000 < 24000 && lo == 0,
           "every table built; a high note reads a level below Nyquist",
           fmt( "%d tables, %d frames; level %d at 4 kHz", built, frames, hi ) );

    auto render = []( const PolySettings &ps, int block, int samples, int releaseAt )
    {
        PolySynth p;
        p.prepare( 48000.0, 7 );
        p.set( ps );
        p.noteOn( 57, 0.8f, 1 );
        p.noteOn( 64, 0.8f, 2 );
        p.noteOn( 69, 0.8f, 3 );
        std::vector<float> out;
        std::vector<float> l( static_cast<size_t>( block ) ), r( static_cast<size_t>( block ) );
        for ( int done = 0; done < samples; done += block )
        {
            if ( done >= releaseAt && done - block < releaseAt )
            {
                p.noteOff( 1 );
                p.noteOff( 2 );
                p.noteOff( 3 );
            }
            const int n = std::min( block, samples - done );
            p.set( ps );
            p.process( l.data(), r.data(), n );
            for ( int i = 0; i < n; ++i )
            {
                out.push_back( l[static_cast<size_t>( i )] );
                out.push_back( r[static_cast<size_t>( i )] );
            }
        }
        return out;
    };
    PolySettings ps;
    ps.m_attackS = 0.1f;
    ps.m_releaseS = 0.3f;
    const auto a = render( ps, 256, 48000 * 3, 48000 ), b = render( ps, 97, 48000 * 3, 48000 );
    double     loud = 0.0, tail = 0.0;
    for ( size_t i = 48000; i < 96000; ++i ) loud += double( a[i] ) * a[i];
    for ( size_t i = a.size() - 9600; i < a.size(); ++i ) tail += double( a[i] ) * a[i];
    check( loud > 1.0 && tail < 1e-6 * loud, "a chord sounds and fades after the keys",
           fmt( "energy %.1f, tail %.2g", loud, tail ) );
    // Bit for bit whatever the blocks (the note-offs fall on different samples: compare the first second only).
    bool same = true;
    for ( size_t i = 0; i < 2 * 47000 && same; ++i ) same = a[i] == b[i];
    check( same, "the same sound however the blocks are cut", "" );
    // The scan moves the timbre: the brightness of successive tenths of a second varies with it, hardly without.
    auto spread = []( const std::vector<float> &v )
    {
        double lo2 = 1e30, hi2 = 0.0;
        for ( size_t w = 1; w + 1 < 10; ++w )
        {
            double d = 0.0, e = 0.0;
            for ( size_t i = w * 9600 + 2; i < ( w + 1 ) * 9600; i += 2 )
            {
                d += double( v[i] - v[i - 2] ) * ( v[i] - v[i - 2] );
                e += double( v[i] ) * v[i];
            }
            lo2 = std::min( lo2, d / e );
            hi2 = std::max( hi2, d / e );
        }
        return hi2 / lo2;
    };
    PolySettings still = ps, moving = ps;
    still.m_scan = 0.0f;
    moving.m_scan = 1.0f;
    moving.m_scanHz = 1.0f;
    still.m_table = moving.m_table = 3;   // Formant: the peak climbs
    still.m_cutoffHz = moving.m_cutoffHz = 12000.0f;
    still.m_chorus = moving.m_chorus = 0.0f;
    still.m_driftCents = moving.m_driftCents = 0.0f;
    const double sStill = spread( render( still, 256, 48000, 96000 ) ),
                 sMove = spread( render( moving, 256, 48000, 96000 ) );
    check( sMove > 1.3 * sStill, "the scan walks through the table",
           fmt( "brightness varies %.2fx against %.2fx", sMove, sStill ) );

    const std::vector<SoundPreset> &list = factoryPresets( ModuleE::POLY );
    std::vector<std::string>        names;
    for ( const SoundPreset &pr : list ) names.push_back( pr.m_name );
    std::sort( names.begin(), names.end() );
    check( list.size() >= 1024 && std::unique( names.begin(), names.end() ) == names.end(),
           "1024 pad presets and more, every name its own", fmt( "%zu", list.size() ) );

    int pieces = 0, third = 0;
    for ( const char *st : { "Cosmic", "Doom", "Melodic", "Modern", "Drift" } )
    {
        for ( uint64_t seed : { 1u, 2u, 3u } )
        {
            ParamStore q;
            q.parseText( std::string( "compose.style=" ) + st );
            const Score sc = composePiece( q, seed, 8.0 );
            bool        any = false;
            for ( const NoteEvent &n : sc.m_notes )
            {
                if ( n.m_part != PartE::PAD ) continue;
                any = true;
                bool tape = false, strings = false;
                for ( const NoteEvent &m : sc.m_notes )
                {
                    if ( m.m_beat >= n.m_beat + n.m_length || m.m_beat + m.m_length <= n.m_beat ) continue;
                    tape = tape || m.m_part == PartE::TAPE_KEYS;
                    strings = strings || m.m_part == PartE::STRINGS;
                }
                third += tape && strings;
            }
            pieces += any;
        }
    }
    check( pieces >= 5 && third == 0, "the composer's pads: in many pieces, never a third plane",
           fmt( "%d of 15 pieces, %d notes over two planes", pieces, third ) );
}

/**
 * The rows' wavetables (voice.table): a row reads its table, and the note's modulation step moves its place in it --
 * the formant table's peak climbs with a bright step; the composer gives some counter rows a table.
 */
void testRowTables()
{
    section( "the rows' wavetables" );
    auto render = []( const char *setting, float bright0, float bright1 )
    {
        Score one;
        one.clear( 120.0 );
        one.m_notes.push_back( { 0.0, 1.0, PartE::ROW2, 57, 0.9f, false, false, bright0 } );
        one.m_notes.push_back( { 2.0, 1.0, PartE::ROW2, 57, 0.9f, false, false, bright1 } );
        one.m_lengthBeats = 4.0;
        Engine e;
        e.params().parseText(
            std::string(
                "master.level=0 master.motion=0 row2.echo=0 row2.reverb=0 voice2.cutoff=16000 voice2.env_amount=0 " ) +
            setting );
        e.prepare( 48000.0, 256 );
        e.load( one );
        std::vector<float> out, l( 256 ), r( 256 );
        for ( int done = 0; done < 96000; done += 256 )
        {
            e.process( l.data(), r.data(), 256 );
            out.insert( out.end(), l.begin(), l.end() );
        }
        return out;
    };
    auto brightness = []( const std::vector<float> &v, size_t a, size_t b )
    {
        double d = 0.0, en = 0.0;
        for ( size_t i = a + 1; i < b; ++i )
        {
            d += double( v[i] - v[i - 1] ) * ( v[i] - v[i - 1] );
            en += double( v[i] ) * v[i];
        }
        return d / std::max( 1e-30, en );
    };
    const auto analog = render( "", 0.0f, 0.0f ),
               formant = render( "voice2.table=Formant voice2.table_pos=0 voice2.table_mod=1", 0.0f, 1.5f );
    double     diff = 0.0;
    for ( size_t i = 2400; i < 12000; ++i ) diff += std::fabs( double( analog[i] ) - formant[i] );
    const double low = brightness( formant, 2400, 12000 ), high = brightness( formant, 50400, 60000 );
    check( diff > 1.0 && high > 2.0 * low, "a row reads its table; a bright step moves further into it",
           fmt( "brightness %.4f, then %.4f", low, high ) );
    int rows = 0;
    for ( uint64_t seed : { 1u, 2u, 3u, 4u, 5u, 6u } )
    {
        ParamStore q;
        q.parseText( "compose.style=Modern" );
        const Score sc = composePiece( q, seed, 6.0 );
        for ( const KnobSet &k : sc.m_knobs )
            for ( int r = 0; r < Rows; ++r )
                if ( k.m_param == q.id( ModuleE::VOICE, r, voice::TABLE ) && k.m_value > 0.0f ) ++rows;
    }
    check( rows > 0, "the composer gives counter rows a wavetable", fmt( "%d rows in six Modern pieces", rows ) );
}

/**
 * The timbre drift (the style guide's 4.3): every counter row that plays has a knob of its timbre wandering in long
 * glides, the pad synth its place in the table; the bass has none.
 */
void testTimbreDrift()
{
    section( "timbre drift" );
    int rows = 0, drifting = 0, bass = 0, pads = 0, padDrift = 0;
    for ( uint64_t seed : { 1u, 2u, 3u, 4u } )
    {
        ParamStore q;
        q.parseText( "compose.style=Melodic" );
        const Score sc = composePiece( q, seed, 8.0 );
        for ( int r = 0; r < Rows; ++r )
        {
            bool plays = false;
            for ( const NoteEvent &n : sc.m_notes )
                if ( n.m_part == rowPart( r ) )
                {
                    plays = true;
                    break;
                }
            bool long3 = false;
            for ( const Gesture &g : sc.m_gestures )
                if ( g.m_hand == 3 && g.m_length >= 100.0 &&
                     ( g.m_param == q.id( ModuleE::VOICE, r, voice::WAVE ) ||
                       g.m_param == q.id( ModuleE::VOICE, r, voice::PULSE_WIDTH ) ||
                       g.m_param == q.id( ModuleE::VOICE, r, voice::TABLE_POS ) ) )
                    long3 = true;
            if ( r == 0 )
            {
                bass += long3;
                continue;
            }
            rows += plays;
            drifting += plays && long3;
        }
        bool hasPad = false, posDrift = false;
        for ( const NoteEvent &n : sc.m_notes ) hasPad = hasPad || n.m_part == PartE::PAD;
        for ( const Gesture &g : sc.m_gestures )
            posDrift = posDrift || ( g.m_param == q.id( ModuleE::POLY, 0, poly::POSITION ) && g.m_hand == 3 &&
                                     g.m_length >= 100.0 );
        pads += hasPad;
        padDrift += hasPad && posDrift;
    }
    check( rows > 0 && drifting == rows && bass == 0, "every counter row's timbre wanders, the bass's not",
           fmt( "%d of %d rows", drifting, rows ) );
    check( pads == padDrift, "the pad synth wanders through its table",
           fmt( "%d of %d pieces with pads", padDrift, pads ) );
}

/**
 * The filter models (Filters.h): in the small-signal range each follows its circuit's linear transfer function; each
 * that should oscillates at its cutoff at full resonance; none runs away at full resonance and a loud input.
 */
void testFilters()
{
    section( "filter models" );
    const double fs = 96000.0, fc = 1000.0;
    const float  g = static_cast<float>( std::tan( 3.14159265358979 * fc / fs ) );
    enum
    {
        MOOG,
        PROPHET,
        JUNO,
        SEM,
        XPANDER,
        DIODE,
        KORG,
        POLIVOKS,
        WASP
    };
    auto run = [&]( int model, float res, std::function<float( int )> input, int n, float drive = 1.0f )
    {
        float              v[4] = {}, st[4] = {};
        std::vector<float> out( static_cast<size_t>( n ) );
        for ( int i = 0; i < n; ++i )
        {
            const float x = input( i ) * drive;
            float       y = 0.0f;
            switch ( model )
            {
            case MOOG: y = ladderMoog<float>( v, st, x, g, FilterVoicing::feedback( FilterModelE::MOOG, res ) ); break;
            case PROPHET:
                y = otaCascade<float>( v, st, x, g, FilterVoicing::feedback( FilterModelE::PROPHET, res ),
                                       FilterVoicing::otaDrive( FilterModelE::PROPHET ),
                                       FilterVoicing::otaRes( FilterModelE::PROPHET ) );
                break;
            case JUNO:
                y = otaCascade<float>( v, st, x, g, FilterVoicing::feedback( FilterModelE::JUNO, res ),
                                       FilterVoicing::otaDrive( FilterModelE::JUNO ),
                                       FilterVoicing::otaRes( FilterModelE::JUNO ) );
                break;
            case SEM:
                y = svfNonlinear<float>( v, st, x, g, FilterVoicing::feedback( FilterModelE::SEM, res ), 1.5f, 0.0f,
                                         0.0f );
                break;
            case XPANDER:
                y = otaCascade<float>( v, st, x, g, FilterVoicing::feedback( FilterModelE::XPANDER, res ),
                                       FilterVoicing::otaDrive( FilterModelE::XPANDER ),
                                       FilterVoicing::otaRes( FilterModelE::XPANDER ), 2 );
                break;
            case DIODE:
                y = diodeLadder<float>( v, st, x, g * 0.70710678f,
                                        FilterVoicing::feedback( FilterModelE::DIODE, res ) );
                break;
            case KORG: y = korg35<float>( v, st, x, g, FilterVoicing::feedback( FilterModelE::KORG35, res ) ); break;
            case POLIVOKS:
                y = svfNonlinear<float>( v, st, x, g, FilterVoicing::feedback( FilterModelE::POLIVOKS, res ), 0.35f,
                                         0.0f, 0.0f );
                break;
            default:
                y = svfNonlinear<float>( v, st, x, g, FilterVoicing::feedback( FilterModelE::WASP, res ), 0.6f, 0.35f,
                                         0.0f );
                break;
            }
            out[static_cast<size_t>( i )] = y;
        }
        return out;
    };
    // The gain at f of a small sine, after the transient.
    auto gainAt = [&]( int model, double f )
    {
        const double w = 2.0 * 3.14159265358979 * f / fs;
        const int    n = 96000;
        const auto   y = run( model, 0.0f, [&]( int i ) { return static_cast<float>( 0.01 * std::sin( w * i ) ); }, n );
        double       re = 0.0, im = 0.0;
        for ( int i = n / 2; i < n; ++i )
        {
            re += y[static_cast<size_t>( i )] * std::cos( w * i );
            im += y[static_cast<size_t>( i )] * std::sin( w * i );
        }
        return 2.0 * std::sqrt( re * re + im * im ) / ( n / 2 ) / 0.01;
    };
    // The analog prototypes at the prewarped frequency (the bilinear transform is exact at fc).
    auto analog = [&]( int model, double f )
    {
        const double               wa = std::tan( 3.14159265358979 * f / fs ) / std::tan( 3.14159265358979 * fc / fs );
        const std::complex<double> sj( 0.0, wa );
        switch ( model )
        {
        case SEM: return 1.0 / std::abs( sj * sj + 1.414 * sj + 1.0 );
        case DIODE:
        {
            const std::complex<double> pz = sj * 1.41421356 + 2.0;
            return 1.0 / std::abs( pz * pz * pz * pz * 0.5 - 2.0 * pz * pz + 1.0 );
        }
        case KORG: return 1.0 / std::abs( sj * sj + 3.0 * sj + 1.0 );
        default: return 1.0 / std::pow( std::abs( sj + 1.0 ), 4.0 );
        }
    };
    const char *names[] = { "Moog", "Prophet", "Juno", "SEM", "", "Diode", "Korg35" };
    double      worst = 0.0;
    std::string where;
    for ( int m : { MOOG, PROPHET, JUNO, SEM, DIODE, KORG } )
    {
        for ( double f : { 250.0, 1000.0, 3000.0 } )
        {
            const double e = std::fabs( 20.0 * std::log10( gainAt( m, f ) / analog( m, f ) ) );
            if ( e > worst )
            {
                worst = e;
                where = std::string( names[m] ) + " at " + std::to_string( static_cast<int>( f ) ) + " Hz";
            }
        }
    }
    check( worst < 0.5, "small signals follow each circuit's linear response",
           fmt( "worst %.2f dB (%s)", worst, where.c_str() ) );
    // Self-oscillation: kicked once, at full resonance, each ladder, cascade, diode ladder and Sallen-Key rings on at fc.
    int         ringing = 0;
    std::string freqs;
    for ( int m : { MOOG, PROPHET, DIODE, KORG } )
    {
        const auto y = run( m, 1.02f, []( int i ) { return i == 0 ? 1.0f : 0.0f; }, 96000 );
        double     e = 0.0;
        int        crossings = 0;
        for ( size_t i = 48000; i < y.size(); ++i )
        {
            e += double( y[i] ) * y[i];
            crossings += ( y[i - 1] < 0.0f ) != ( y[i] < 0.0f );
        }
        const double rms = std::sqrt( e / 48000.0 ), f = crossings / 2.0 / 0.5;
        ringing += rms > 0.01 && std::fabs( f - fc ) < 0.08 * fc;
        freqs += fmt( " %s %.0f Hz", names[m], f );
    }
    check( ringing == 4, "at full resonance each oscillates at its cutoff", freqs );
    // Loud and at full resonance: bounded.
    bool        bounded = true;
    std::string peaks;
    for ( int m = MOOG; m <= WASP; ++m )
    {
        const auto y = run( m, 1.0f, []( int i ) { return std::sin( 0.05f * i ) > 0.0f ? 1.0f : -1.0f; }, 48000, 4.0f );
        float      peak = 0.0f;
        bool       finite = true;
        for ( float x : y )
        {
            finite = finite && std::isfinite( x );
            peak = std::max( peak, std::fabs( x ) );
        }
        bounded = bounded && finite && peak < 12.0f;
        peaks += fmt( " %.1f", finite ? static_cast<double>( peak ) : -1.0 );
    }
    check( bounded, "full resonance and a loud square: every model stays finite and bounded", "peaks" + peaks );
    {
        // Wide open none runs away (23.12.2026): a square wave of 0.8 at the voices' highest cutoff and swept from there.
        constexpr double Sr2 = 96000.0;
        float            loudest = 0.0f;
        std::string      peaks;
        for ( int m = 0; m < static_cast<int>( FilterModelE::COMB ); ++m )
        {
            const auto model = static_cast<FilterModelE>( m );
            float      peak = 0.0f;
            for ( const float res : { 0.35f, 0.6f, 0.9f } )
                for ( const double semis : { 0.0, 12.0, 24.0 } )
                {
                    FilterLane  lane;
                    const float k = FilterVoicing::feedback( model, res );
                    for ( int i = 0; i < 48000; ++i )
                    {
                        const double t = i / Sr2;
                        const double fc = 0.42 * Sr2 * std::pow( 2.0, -1.5 * std::fabs( std::sin( 25.0 * t ) ) );
                        const float  x =
                            std::fmod( 220.0 * std::pow( 2.0, semis / 12.0 ) * t, 1.0 ) < 0.5 ? 0.8f : -0.8f;
                        const float y = lane.tick(
                            model, x, static_cast<float>( std::tan( 3.14159265358979 * fc / Sr2 ) ), k, 0.0f );
                        peak = std::max( peak, std::isfinite( y ) ? std::fabs( y ) : 1e9f );
                    }
                }
            loudest = std::max( loudest, peak );
            peaks += fmt( " %d:%.1f", m, static_cast<double>( peak ) );
        }
        check( loudest < 4.0f, "no filter model runs away at the highest cutoff", "peak" + peaks );
    }
}

/**
 * Every filter model through a row's voice (voice.filter): each sounds, stays finite, and is a sound of its own.
 */
void testFilterVoices()
{
    section( "filter models in the voices" );
    std::vector<double> bright;
    bool                ok = true;
    std::string         info;
    for ( int m = 0; m < FilterModels; ++m )
    {
        Score one;
        one.clear( 120.0 );
        one.m_notes.push_back( { 0.0, 1.5, PartE::ROW2, 45, 0.9f, true, false } );
        one.m_lengthBeats = 2.0;
        Engine e;
        e.params().parseText( fmt( "master.level=0 master.motion=0 row2.echo=0 row2.reverb=0 voice2.cutoff=700 "
                                   "voice2.resonance=0.6 voice2.filter=%d voice2.filter_mode=0.3",
                                   m ) );
        e.prepare( 48000.0, 256 );
        e.load( one );
        std::vector<float> out, l( 256 ), r( 256 );
        for ( int done = 0; done < 48000; done += 256 )
        {
            e.process( l.data(), r.data(), 256 );
            out.insert( out.end(), l.begin(), l.end() );
        }
        double en = 0.0, d = 0.0;
        for ( size_t i = 4801; i < out.size(); ++i )
        {
            en += double( out[i] ) * out[i];
            d += double( out[i] - out[i - 1] ) * ( out[i] - out[i - 1] );
        }
        const double rms = std::sqrt( en / double( out.size() - 4801 ) );
        ok = ok && std::isfinite( rms ) && rms > 1e-3;
        bright.push_back( d / std::max( 1e-30, en ) );
        info += fmt( " %d:%.3f", m, rms );
    }
    int distinct = 0;
    for ( size_t a = 0; a < bright.size(); ++a )
    {
        bool own = true;
        for ( size_t b = 0; b < a; ++b ) own = own && std::fabs( bright[a] / bright[b] - 1.0 ) > 0.03;
        distinct += own;
    }
    check( ok, "every model sounds and stays finite in a voice", "rms" + info );
    check( distinct >= 8, "and each is a sound of its own", fmt( "%d of %d distinct", distinct, FilterModels ) );
    // Wide open none runs away (23.12.2026): the cutoff at its top, the envelope and the filter FM over it, resonance in.
    // Heard 40 dB down, under the limiter, which would hide it.
    double      loudest = 0.0;
    std::string peaks;
    for ( int m = 0; m < FilterModels; ++m )
    {
        double peak = 0.0;
        for ( const float res : { 0.35f, 0.6f, 0.9f } )
        {
            Score one;
            one.clear( 120.0 );
            for ( int k = 0; k < 4; ++k )
                one.m_notes.push_back( { 0.5 * k, 0.4, PartE::ROW2, 56 + 12 * ( k % 2 ), 0.9f, true, false } );
            one.m_lengthBeats = 2.0;
            Engine e;
            e.params().parseText( fmt( "master.level=-40 master.motion=0 row2.echo=0 row2.reverb=0 voice2.cutoff=16000 "
                                       "voice2.env_amount=4 voice2.decay=1500 voice2.keytrack=1 voice2.filter_fm=0.3 "
                                       "voice2.resonance=%.2f voice2.filter=%d voice2.filter_mode=0.45",
                                       static_cast<double>( res ), m ) );
            e.prepare( 48000.0, 256 );
            e.load( one );
            std::vector<float> l( 256 ), r( 256 );
            for ( int done = 0; done < 48000; done += 256 )
            {
                e.process( l.data(), r.data(), 256 );
                for ( const float v : l )
                    peak = std::max( peak, std::isfinite( v ) ? 100.0 * std::fabs( static_cast<double>( v ) ) : 1e9 );
            }
        }
        loudest = std::max( loudest, peak );
        peaks += fmt( " %d:%.2f", m, peak );
    }
    check( loudest < 3.0, "wide open, no filter model runs away", "peak" + peaks );
    // The presets carry the filters of their instruments: the voices' use every model, the pad synth's several.
    auto modelsIn = []( ModuleE m, int index )
    {
        std::vector<int> seen;
        for ( const SoundPreset &pr : factoryPresets( m ) )
            for ( const auto &v : pr.m_values )
                if ( v.first == index &&
                     std::find( seen.begin(), seen.end(), static_cast<int>( v.second ) ) == seen.end() )
                    seen.push_back( static_cast<int>( v.second ) );
        return seen.size();
    };
    // No high pass of the Xpander starts where a low pass would stand open (23.12.2026: Glass Pad was next to silent).
    float highest = 0.0f;
    auto  highPasses = [&]( ModuleE m, int filter, int mode, int cutoff )
    {
        for ( const SoundPreset &pr : factoryPresets( m ) )
        {
            float model = 0.0f, at = 0.0f, hz = 0.0f;
            for ( const auto &v : pr.m_values )
            {
                if ( v.first == filter ) model = v.second;
                if ( v.first == mode ) at = v.second;
                if ( v.first == cutoff ) hz = v.second;
            }
            if ( static_cast<int>( model ) == static_cast<int>( FilterModelE::XPANDER ) &&
                 filterPassesHighs( static_cast<int>( model ), at ) )
                highest = std::max( highest, hz );
        }
    };
    highPasses( ModuleE::VOICE, voice::FILTER, voice::FILTER_MODE, voice::CUTOFF );
    highPasses( ModuleE::LEAD, lead::FILTER, lead::FILTER_MODE, lead::CUTOFF );
    highPasses( ModuleE::POLY, poly::FILTER, poly::FILTER_MODE, poly::CUTOFF );
    check( highest > 100.0f && highest < 1500.0f, "the presets' high passes leave the fundamental's neighbours",
           fmt( "the highest at %.0f Hz", static_cast<double>( highest ) ) );
    const size_t voiceModels = modelsIn( ModuleE::VOICE, voice::FILTER ),
                 polyModels = modelsIn( ModuleE::POLY, poly::FILTER );
    check( voiceModels == static_cast<size_t>( FilterModels ) && polyModels >= 6,
           "the presets carry the filters of their instruments",
           fmt( "%zu models in the voices' presets, %zu in the pad synth's", voiceModels, polyModels ) );
}

/**
 * The voices' modulation (26.09.2026, Modulation.h): a synced LFO reads its phase off the beat, a fading one comes in
 * over its time, a square LFO on the level opens and shuts a held note, the filter's sustain holds it brighter, and all
 * of it is the same for any host block size.
 */
void testModulation()
{
    section( "envelopes, LFOs and the modulation matrix" );
    {
        // A one-bar saw, not retriggered, on the blend (span 1): -1 on the downbeat, 0 at beat 2, 0.5 at beat 3.
        Modulator m;
        m.prepare( 48000.0, 1 );
        ModSettings ms;
        ms.m_lfo[0].m_shape = static_cast<int>( LfoShapeE::SAW_UP );
        ms.m_lfo[0].m_sync = 3;
        ms.m_slot[0] = { static_cast<int>( ModSourceE::LFO1 ), static_cast<int>( ModDestE::WAVE ), 1.0f };
        m.set( ms );
        float     ext[ModSources] = {}, out[ModDests] = {};
        const int wave = static_cast<int>( ModDestE::WAVE );
        m.evaluate( 0, 4.0, ext, out );
        const float a = out[wave];
        m.evaluate( 48000, 6.0, ext, out );
        const float b = out[wave];
        m.evaluate( 72000, 7.0, ext, out );
        const float c = out[wave];
        check( std::fabs( a - lfoSoftSaw( 0.0f ) ) < 1e-5f && std::fabs( b - lfoSoftSaw( 0.5f ) ) < 1e-5f &&
                   std::fabs( c - lfoSoftSaw( 0.75f ) ) < 1e-5f,   // the saw with its soft way back (29.11.2026)
               "a synced LFO reads its phase off the beat",
               fmt( "%.4f %.4f %.4f", static_cast<double>( a ), static_cast<double>( b ), static_cast<double>( c ) ) );
        // A free square of 2 Hz, retriggered, fading in over a second: half its swing half a second after the note.
        ms = ModSettings{};
        ms.m_lfo[1] = { 2.0f, static_cast<int>( LfoShapeE::SQUARE ), 0, 1, 1.0f };
        ms.m_slot[0] = { static_cast<int>( ModSourceE::LFO2 ), static_cast<int>( ModDestE::LEVEL ), 1.0f };
        m.set( ms );
        m.evaluate( 1000, 0.0, ext, out );
        m.noteOn( 1000, 0.0 );
        m.evaluate( 1000 + 6000, 0.0, ext, out );   // 1/8 s: the first half cycle, +1, faded to 1/8
        const float f1 = out[static_cast<int>( ModDestE::LEVEL )];
        m.evaluate( 1000 + 24000 + 6000, 0.0, ext, out );   // 5/8 s: the second cycle's first half, faded to 5/8
        const float f2 = out[static_cast<int>( ModDestE::LEVEL )];
        check( std::fabs( f1 - 0.125f ) < 1e-3f && std::fabs( f2 - 0.625f ) < 1e-3f,
               "a retriggered LFO starts with the note and fades in",
               fmt( "%.4f %.4f", static_cast<double>( f1 ), static_cast<double>( f2 ) ) );
    }
    // A held note through the engine, 2 s.
    auto render = []( const char *text, int block, double seconds, bool two = false )
    {
        Score one;
        one.clear( 120.0 );
        one.m_notes.push_back( { 0.0, 4.0, PartE::ROW2, 45, 0.9f, false, false } );
        if ( two )
            for ( int k = 0; k < 8; ++k )
                one.m_notes.push_back( { 0.5 * k, 0.3, PartE::ROW3, 57 + k, 0.7f, k == 3, false } );
        one.m_lengthBeats = 5.0;
        Engine e;
        e.params().parseText(
            std::string(
                "master.level=0 master.motion=0 row2.echo=0 row2.reverb=0 voice2.cutoff=500 voice2.env_amount=3 " ) +
            text );
        e.prepare( 48000.0, block );
        e.load( one );
        std::vector<float> out, l( static_cast<size_t>( block ) ), r( static_cast<size_t>( block ) );
        const int          total = static_cast<int>( 48000.0 * seconds );
        for ( int done = 0; done < total; done += block )
        {
            const int n = std::min( block, total - done );
            e.process( l.data(), r.data(), n );
            out.insert( out.end(), l.begin(), l.begin() + n );
        }
        return out;
    };
    auto rms = []( const std::vector<float> &v, double from, double to )
    {
        double       e = 0.0;
        const size_t a = static_cast<size_t>( from * 48000.0 ), b = static_cast<size_t>( to * 48000.0 );
        for ( size_t i = a; i < b; ++i ) e += static_cast<double>( v[i] ) * v[i];
        return std::sqrt( e / static_cast<double>( b - a ) );
    };
    {
        // A square of 4 Hz on the level, amount -1: shut on its first half cycle, doubled on its second.
        const std::vector<float> v = render( "voice2.lfo1_rate=4 voice2.lfo1_shape=4 voice2.lfo1_retrig=1 "
                                             "voice2.mod1_src=1 voice2.mod1_dst=9 voice2.mod1_amt=-1",
                                             256, 1.2 );
        double                   shut = 0.0, open = 0.0;
        for ( int k = 0; k < 4; ++k )
        {
            shut += rms( v, 0.25 * k + 0.02, 0.25 * k + 0.105 );
            open += rms( v, 0.25 * k + 0.145, 0.25 * k + 0.23 );
        }
        check( open > 0.01 && shut < 0.02 * open, "a square LFO on the level opens and shuts a held note",
               fmt( "rms %.5f shut, %.4f open", shut / 4.0, open / 4.0 ) );
    }
    {
        // The filter envelope's sustain (release unlinked) holds the held note brighter than its decay to nothing.
        auto bright = [&]( const char *text )
        {
            const std::vector<float> v = render( text, 256, 1.8 );
            double                   en = 0.0, d = 0.0;
            for ( size_t i = 48000; i < 86400; ++i )
            {
                en += double( v[i] ) * v[i];
                d += double( v[i] - v[i - 1] ) * ( v[i] - v[i - 1] );
            }
            return d / std::max( 1e-30, en );
        };
        const double off = bright( "voice2.filt_link=0" ), on = bright( "voice2.filt_link=0 voice2.filt_sustain=0.7" );
        check( on > 2.0 * off, "the filter envelope's sustain holds the note open",
               fmt( "brightness %.5f without, %.5f with", off, on ) );
    }
    {
        // Every source and destination at once on two voices, one of them on a wavetable: blocks of 37 equal blocks of 512.
        const char *busy =
            "voice2.lfo1_rate=3.3 voice2.lfo1_shape=5 voice2.mod1_src=1 voice2.mod1_dst=5 voice2.mod1_amt=0.4 "
            "voice2.lfo2_sync=6 voice2.lfo2_shape=6 voice2.mod2_src=2 voice2.mod2_dst=1 voice2.mod2_amt=0.3 "
            "voice2.mod3_src=5 voice2.mod3_dst=6 voice2.mod3_amt=0.5 voice2.mod_attack=80 voice2.mod_sustain=0.4 "
            "voice2.lfo3_rate=0.7 voice2.lfo3_retrig=1 voice2.lfo3_fade=0.5 voice2.lfo3_shape=1 voice2.mod4_src=3 "
            "voice2.mod4_dst=10 voice2.mod4_amt=0.7 "
            "voice2.mod5_src=4 voice2.mod5_dst=2 voice2.mod5_amt=0.5 voice2.lfo4_shape=2 voice2.lfo4_rate=6 "
            "voice2.mod6_src=4 voice2.mod6_dst=3 voice2.mod6_amt=0.6 "
            "voice2.filter=3 voice2.mod7_src=6 voice2.mod7_dst=7 voice2.mod7_amt=0.8 voice2.mod8_src=7 "
            "voice2.mod8_dst=8 voice2.mod8_amt=0.5 "
            "voice2.filt_link=0 voice2.filt_sustain=0.3 voice2.filt_release=90 voice2.amp_sustain=0.6 "
            "voice2.amp_decay2=200 voice2.env_velocity=0.5 "
            "voice3.table=3 voice3.lfo1_rate=1.3 voice3.lfo1_shape=1 voice3.mod1_src=1 voice3.mod1_dst=4 "
            "voice3.mod1_amt=0.8 "
            "voice3.lfo2_sync=5 voice3.lfo2_retrig=1 voice3.mod2_src=2 voice3.mod2_dst=9 voice3.mod2_amt=-0.5";
        const std::vector<float> a = render( busy, 512, 2.5, true ), b = render( busy, 37, 2.5, true );
        size_t                   first = 0;
        while ( first < a.size() && first < b.size() && std::memcmp( &a[first], &b[first], sizeof( float ) ) == 0 )
            ++first;
        check( a.size() == b.size() && first == a.size() && rms( a, 0.1, 2.0 ) > 1e-3,
               "modulated voices are the same for any block size",
               first < a.size() ? fmt( "first difference at sample %zu", first )
                                : fmt( "rms %.4f", rms( a, 0.1, 2.0 ) ) );
    }
}

/**
 * The other synths' envelopes and modulation (26.09.2026): the pad synth's keys each with their own matrix (a square LFO
 * on the pan swings a chord from side to side), the tape keys' and the strings' sustain levels, and the same output for
 * any host block size with every destination moving.
 */
void testSynthModulation()
{
    section( "envelopes and modulation of the pad synth, the tape keys, the strings" );
    auto render = []( PartE part, const char *text, int block, double seconds )
    {
        Score one;
        one.clear( 120.0 );
        for ( int p : { 57, 64, 69 } ) one.m_notes.push_back( { 0.0, 5.0, part, p, 0.8f, false, false } );
        one.m_lengthBeats = 6.0;
        Engine e;
        e.params().parseText(
            std::string( "master.level=0 master.motion=0 poly.echo=0 poly.reverb=0 poly.chorus=0 poly.attack=0.01 "
                         "poly.blend=0 poly.early=0 tape.echo=0 tape.reverb=0 tape.blend=0 tape.early=0 "
                         "strings.echo=0 strings.reverb=0 strings.blend=0 strings.early=0 strings.attack=0.01 " ) +
            text );
        e.prepare( 48000.0, block );
        e.load( one );
        std::vector<float> L, R, l( static_cast<size_t>( block ) ), r( static_cast<size_t>( block ) );
        const int          total = static_cast<int>( 48000.0 * seconds );
        for ( int done = 0; done < total; done += block )
        {
            const int n = std::min( block, total - done );
            e.process( l.data(), r.data(), n );
            L.insert( L.end(), l.begin(), l.begin() + n );
            R.insert( R.end(), r.begin(), r.begin() + n );
        }
        L.insert( L.end(), R.begin(), R.end() );
        return L;
    };
    auto rms = []( const std::vector<float> &v, size_t offset, double from, double to )
    {
        double       e = 0.0;
        const size_t a = offset + static_cast<size_t>( from * 48000.0 ),
                     b = offset + static_cast<size_t>( to * 48000.0 );
        for ( size_t i = a; i < b; ++i ) e += static_cast<double>( v[i] ) * v[i];
        return std::sqrt( e / static_cast<double>( b - a ) );
    };
    {
        // A square of 2 Hz on the pan, restarted by the keys: the chord right in the first quarter second, left in the next.
        const double             seconds = 1.2;
        const std::vector<float> v = render(
            PartE::PAD,
            "poly.lfo1_rate=2 poly.lfo1_shape=4 poly.lfo1_retrig=1 poly.mod1_src=1 poly.mod1_dst=10 poly.mod1_amt=1 "
            "poly.tone=0 poly.motion=0",   // (the second body stands where it stands)
            256, seconds );
        const size_t half = v.size() / 2;
        const double rFirst = rms( v, half, 0.05, 0.22 ), lFirst = rms( v, 0, 0.05, 0.22 ),
                     rSecond = rms( v, half, 0.3, 0.47 ), lSecond = rms( v, 0, 0.3, 0.47 );
        check( rFirst > 3.0 * lFirst && lSecond > 3.0 * rSecond,
               "a square LFO on the pad's pan swings its keys from side to side",
               fmt( "L/R %.4f/%.4f, then %.4f/%.4f", lFirst, rFirst, lSecond, rSecond ) );
    }
    {
        // The sustain levels: a held chord settles a good way below the same chord without one.
        auto settle = [&]( PartE part, const char *text )
        {
            const std::vector<float> v = render( part, text, 256, 2.0 );
            return rms( v, 0, 1.5, 1.9 );
        };
        const double tape = settle( PartE::TAPE_KEYS, "tape.amp_sustain=0.2 tape.amp_decay=150" ),
                     tapeFull = settle( PartE::TAPE_KEYS, "" );
        const double str = settle( PartE::STRINGS, "strings.amp_sustain=0.2 strings.amp_decay=0.2" ),
                     strFull = settle( PartE::STRINGS, "" );
        const double pad = settle( PartE::PAD, "poly.amp_sustain=0.2 poly.amp_decay=0.2" ),
                     padFull = settle( PartE::PAD, "" );
        check( tape < 0.45 * tapeFull && str < 0.45 * strFull && pad < 0.45 * padFull,
               "the tape keys, the strings and the pad settle on their sustain levels",
               fmt( "held rms with sustain 0.2 against without: tape %.4f/%.4f, strings %.4f/%.4f, pad %.4f/%.4f", tape,
                    tapeFull, str, strFull, pad, padFull ) );
    }
    {
        // Every destination moving on all three: blocks of 37 equal blocks of 512.
        const char *busy[3] = {
            "poly.lfo1_rate=1.7 poly.lfo1_shape=6 poly.mod1_src=1 poly.mod1_dst=4 poly.mod1_amt=0.6 poly.lfo2_sync=7 "
            "poly.mod2_src=2 poly.mod2_dst=1 poly.mod2_amt=0.2 "
            "poly.mod3_src=5 poly.mod3_dst=5 poly.mod3_amt=0.5 poly.mod4_src=6 poly.mod4_dst=6 poly.mod4_amt=0.4 "
            "poly.mod5_src=7 poly.mod5_dst=7 poly.mod5_amt=0.5 "
            "poly.lfo3_retrig=1 poly.lfo3_fade=0.4 poly.lfo3_rate=3 poly.mod6_src=3 poly.mod6_dst=9 poly.mod6_amt=-0.5 "
            "poly.mod7_src=4 poly.mod7_dst=10 poly.mod7_amt=0.8 "
            "poly.filt_link=0 poly.env_velocity=0.5 poly.amp_sustain=0.6",
            "tape.lfo1_rate=4.5 tape.mod1_src=1 tape.mod1_dst=1 tape.mod1_amt=0.1 tape.lfo2_shape=5 tape.lfo2_rate=2 "
            "tape.mod2_src=2 tape.mod2_dst=2 tape.mod2_amt=0.5 "
            "tape.mod3_src=1 tape.mod3_dst=3 tape.mod3_amt=0.4 tape.mod4_src=2 tape.mod4_dst=4 tape.mod4_amt=0.7 "
            "tape.amp_attack=300 tape.amp_sustain=0.5 tape.amp_release=200",
            "strings.lfo1_rate=5.5 strings.lfo1_fade=0.5 strings.lfo1_retrig=1 strings.mod1_src=1 strings.mod1_dst=1 "
            "strings.mod1_amt=0.1 strings.lfo2_sync=6 "
            "strings.mod2_src=2 strings.mod2_dst=2 strings.mod2_amt=0.5 strings.mod3_src=1 strings.mod3_dst=3 "
            "strings.mod3_amt=0.3 strings.mod4_src=2 strings.mod4_dst=4 "
            "strings.mod4_amt=0.6 strings.amp_sustain=0.5",
        };
        const PartE parts[3] = { PartE::PAD, PartE::TAPE_KEYS, PartE::STRINGS };
        std::string info;
        bool        same = true;
        for ( int i = 0; i < 3; ++i )
        {
            const std::vector<float> a = render( parts[i], busy[i], 512, 2.2 ),
                                     b = render( parts[i], busy[i], 37, 2.2 );
            same = same && a.size() == b.size() && std::memcmp( a.data(), b.data(), a.size() * sizeof( float ) ) == 0 &&
                   rms( a, 0, 0.2, 2.0 ) > 1e-3;
            info += fmt( " %.4f", rms( a, 0, 0.2, 2.0 ) );
        }
        check( same, "the three synths' modulation is the same for any block size", "rms" + info );
    }
    {
        // The presets use the modulation generously (the user, 26.09.2026: "ordentlich Gebrauch"): nearly all carry some,
        // many two or three, on many targets -- and the foundation (the bass groups, the drone) never moves its pitch.
        struct Use
        {
            double m_share = 0.0, m_slots = 0.0;
            int    m_targets = 0;
            bool   m_pitchOnGround = false;
        };
        auto use = []( ModuleE m, int firstSlot, int slots )
        {
            Use              u;
            std::vector<int> targets;
            int              with = 0, total = 0;
            ParamStore       store;
            for ( const SoundPreset &pr : factoryPresets( m ) )
            {
                int n = 0;
                for ( int k = 0; k < slots; ++k )
                {
                    float src = 0.0f, dst = 0.0f;
                    for ( const auto &v : pr.m_values )
                    {
                        if ( v.first == firstSlot + 3 * k ) src = v.second;
                        if ( v.first == firstSlot + 3 * k + 1 ) dst = v.second;
                    }
                    if ( src == 0.0f || dst == 0.0f ) continue;
                    ++n;
                    if ( std::find( targets.begin(), targets.end(), static_cast<int>( dst ) ) == targets.end() )
                        targets.push_back( static_cast<int>( dst ) );
                    if ( presetIsFoundation( m, pr ) && static_cast<int>( dst ) == 1 ) u.m_pitchOnGround = true;
                }
                with += n > 0;
                total += n;
            }
            const double count = static_cast<double>( factoryPresets( m ).size() );
            u.m_share = with / count;
            u.m_slots = total / count;
            u.m_targets = static_cast<int>( targets.size() );
            return u;
        };
        const Use v = use( ModuleE::VOICE, voice::MOD1_SRC, 8 ), l = use( ModuleE::LEAD, lead::MOD1_SRC, 8 ),
                  d = use( ModuleE::DRONE, lead::MOD1_SRC, 8 );
        const Use pd = use( ModuleE::POLY, poly::MOD1_SRC, 8 ), t = use( ModuleE::TAPE, tape::MOD1_SRC, 4 ),
                  st = use( ModuleE::STRINGS, strings::MOD1_SRC, 4 );
        bool ok = v.m_targets >= 9 && pd.m_targets >= 6 && !v.m_pitchOnGround && !d.m_pitchOnGround && v.m_slots > 1.3;
        for ( const Use *u : { &v, &l, &d, &pd } ) ok = ok && u->m_share > 0.75;
        for ( const Use *u : { &t, &st } ) ok = ok && u->m_share > 0.6;
        check( ok, "the presets use the modulation generously, on many targets, and leave the foundation's pitch",
               fmt( "in %.0f%% of the voices' presets (%.1f slots, %d targets), %.0f%% lead, %.0f%% drone, %.0f%% pad "
                    "(%d targets), %.0f%% tape, %.0f%% strings",
                    100 * v.m_share, v.m_slots, v.m_targets, 100 * l.m_share, 100 * d.m_share, 100 * pd.m_share,
                    pd.m_targets, 100 * t.m_share, 100 * st.m_share ) );
    }
}

/**
 * The classic VCOs (26.09.2026, Vco.h): the ideal model is the voices' own PolyBLEP saw; a hard-synced oscillator keeps
 * its aliasing far below a naive restart's; and voices on the models, synced and cross-modulated, are the same for any
 * block size.
 */
void testVcos()
{
    section( "classic VCOs, hard sync and cross mod" );
    {
        // The ideal model against the lanes' saw, on a step whose phases are exact in float and double.
        VcoOsc      o;
        float       ph = 0.0f, maxDiff = 0.0f;
        const float dt = 3.0f / 256.0f;
        for ( int n = 0; n < 4000; ++n )
        {
            const float a = laneVco<float>( ph, dt, 1.0f / dt, 0.0f, 0.5f, false );
            const float b = o.step( dt, vcoProfile( 0 ), 0.0f, 0.5f, -1.0, nullptr );
            if ( n > 0 )
                maxDiff = std::max( maxDiff, std::fabs( a - b ) );   // the lanes take phase 0 as just after a wrap
        }
        check( maxDiff < 1e-5f, "the ideal model is the voices' own saw",
               fmt( "max difference %.2g", static_cast<double>( maxDiff ) ) );
    }
    {
        // Hard sync, 1234.5 Hz at 96 kHz, VCO 2 at 2.37 times it: the energy between the master's harmonics under 20 kHz
        // (the aliases the decimator leaves), band-limited against the naive restart.
        constexpr int      N = 1 << 16;
        const double       fs = 96000.0, f0 = 1234.5, dt1 = f0 / fs, dt2 = 2.37 * dt1;
        std::vector<float> a( N ), b( N );
        VcoOsc             m, sl;
        double             pm = 0.0, ps = 0.0;
        for ( int n = 0; n < N; ++n )
        {
            double wrap = -1.0;
            m.step( dt1, vcoProfile( 0 ), 0.0f, 0.5f, -1.0, &wrap );
            a[static_cast<size_t>( n )] = sl.step( dt2, vcoProfile( 0 ), 0.0f, 0.5f, wrap, nullptr );
            b[static_cast<size_t>( n )] = static_cast<float>( 2.0 * ps - 1.0 );
            pm += dt1;
            ps += dt2;
            if ( pm >= 1.0 )
            {
                pm -= 1.0;
                ps = pm * dt2 / dt1;
            }
            if ( ps >= 1.0 ) ps -= 1.0;
        }
        auto aliasDb = [&]( const std::vector<float> &x )
        {
            std::vector<float> re( N ), im( N, 0.0f );
            for ( int n = 0; n < N; ++n )
            {
                const double w = 2.0 * 3.14159265358979 * n / N;
                const double win =
                    0.35875 - 0.48829 * std::cos( w ) + 0.14128 * std::cos( 2 * w ) - 0.01168 * std::cos( 3 * w );
                re[static_cast<size_t>( n )] = static_cast<float>( x[static_cast<size_t>( n )] * win );
            }
            CycleFft fft( N );
            fft.transform( re.data(), im.data(), false );
            double harm = 0.0, alias = 0.0;
            for ( int k = 20; k < static_cast<int>( 20000.0 / fs * N ); ++k )
            {   // the audible band: the decimator takes the rest
                const double h = k * fs / N / f0;
                const double off = std::fabs( h - std::round( h ) ) * f0 * N / fs;   // bins from the nearest harmonic
                const double e = static_cast<double>( re[static_cast<size_t>( k )] ) * re[static_cast<size_t>( k )] +
                                 static_cast<double>( im[static_cast<size_t>( k )] ) * im[static_cast<size_t>( k )];
                ( off <= 6.0 ? harm : alias ) += e;
            }
            return 10.0 * std::log10( alias / harm );
        };
        const double band = aliasDb( a ), naive = aliasDb( b );
        check( band < -35.0 && band < naive - 12.0, "hard sync keeps its aliases far down",
               fmt( "%.1f dB between the harmonics, %.1f dB naive", band, naive ) );
    }
    {
        // Cross mod leaves VCO 2 on its note (23.12.2026): its cycles counted over eight seconds, every model, three
        // blends, two widths, two depths.
        double worst = 0.0, without = 0.0;
        for ( int model = 0; model < VcoModels; ++model )
            for ( const float wave : { 0.0f, 0.5f, 1.0f } )
                for ( const float pw : { 0.5f, 0.2f } )
                    for ( const double depth : { 0.45, 0.9 } )
                    {
                        const double fs = 96000.0, d1 = 220.0 / fs, d2 = 220.3 / fs;
                        const double mean = crossModMean( vcoProfile( model ), depth, wave, pw );
                        VcoOsc       one;
                        double       turns = 0.0;
                        for ( int n = 0; n < 768000; ++n )
                        {
                            const double y = one.step( d1, vcoProfile( model ), wave, pw, -1.0, nullptr );
                            turns += d2 / mean * std::exp2( depth * y );
                        }
                        const double cents = 1200.0 * std::log2( turns / ( 768000.0 * d2 ) );
                        worst = std::max( worst, std::fabs( cents ) );
                        without = std::max( without, cents + 1200.0 * std::log2( mean ) );
                    }
        check( worst < 2.0, "cross mod leaves VCO 2 on its note",
               fmt( "at most %.2f cents beside it, %.0f without the correction", worst, without ) );
    }
    {
        // Voices on the models, one synced with its filter envelope sweeping VCO 2 (the Prophet's Poly-Mod), one
        // cross-modulated with the pulse in: blocks of 37 equal blocks of 512.
        auto render = []( int block )
        {
            Score one;
            one.clear( 120.0 );
            one.m_notes.push_back( { 0.0, 3.0, PartE::ROW2, 45, 0.9f, false, false } );
            for ( int k = 0; k < 8; ++k )
                one.m_notes.push_back( { 0.5 * k, 0.3, PartE::ROW3, 57 + k, 0.7f, k == 3, false } );
            one.m_lengthBeats = 5.0;
            Engine e;
            e.params().parseText(
                "master.level=0 master.motion=0 row2.echo=0 row2.reverb=0 row3.echo=0 row3.reverb=0 "
                "voice2.vco=3 voice2.sync=1 voice2.osc2_pitch=7 voice2.mod1_src=6 voice2.mod1_dst=11 "
                "voice2.mod1_amt=0.4 "
                "voice3.vco=1 voice3.cross_mod=0.3 voice3.wave=0.5 voice3.pw=0.3 voice3.lfo1_rate=3 voice3.mod1_src=1 "
                "voice3.mod1_dst=2 voice3.mod1_amt=0.3" );
            e.prepare( 48000.0, block );
            e.load( one );
            std::vector<float> out, l( static_cast<size_t>( block ) ), r( static_cast<size_t>( block ) );
            for ( int done = 0; done < 48000 * 2; done += block )
            {
                const int n = std::min( block, 48000 * 2 - done );
                e.process( l.data(), r.data(), n );
                out.insert( out.end(), l.begin(), l.begin() + n );
            }
            return out;
        };
        const std::vector<float> x = render( 512 ), y = render( 37 );
        double                   e = 0.0;
        for ( float v : x ) e += static_cast<double>( v ) * v;
        check( x.size() == y.size() && std::memcmp( x.data(), y.data(), x.size() * sizeof( float ) ) == 0 && e > 1.0,
               "voices on the VCO models are the same for any block size", fmt( "energy %.1f", e ) );
    }
    {
        // The presets carry the models of their instruments: the voices' every model, sync sweeps on the leads, the
        // pad synth's analog groups on the models' waves.
        std::vector<int> models;
        for ( const SoundPreset &pr : factoryPresets( ModuleE::VOICE ) )
            for ( const auto &v : pr.m_values )
                if ( v.first == voice::VCO &&
                     std::find( models.begin(), models.end(), static_cast<int>( v.second ) ) == models.end() )
                    models.push_back( static_cast<int>( v.second ) );
        int synced = 0, waves = 0;
        for ( const SoundPreset &pr : factoryPresets( ModuleE::LEAD ) )
            for ( const auto &v : pr.m_values ) synced += v.first == lead::SYNC && v.second > 0.5f;
        for ( const SoundPreset &pr : factoryPresets( ModuleE::POLY ) )
            for ( const auto &v : pr.m_values )
                waves +=
                    v.first == poly::TABLE && v.second >= static_cast<float>( FormulaTableCount + SampledTableCount );
        check( models.size() == static_cast<size_t>( VcoModels ) && synced > 20 && waves > 20,
               "the presets carry the VCOs of their instruments",
               fmt( "%zu models in the voices' presets, %d synced leads, %d pads on the models' waves", models.size(),
                    synced, waves ) );
    }
}

/**
 * The loudness per piece (26.09.2026, Leveler.h): a jump finds the notes sounding on across it again; the leveler
 * brings a piece's loudest part to its style's target, within a dB, the same every time, and the engine plays the
 * correction from the piece's start.
 */
void testLeveler()
{
    section( "every piece as loud as its style means" );
    {
        // A drone held from the start: a jump into its middle hears it at once.
        Score held;
        held.clear( 120.0 );
        held.m_notes.push_back( { 0.0, 64.0, PartE::DRONE, 45, 0.9f, false, false } );
        held.m_lengthBeats = 64.0;
        Engine e;
        e.params().parseText( "master.motion=0" );
        e.prepare( 48000.0, 512 );
        e.load( held );
        e.seek( 32.0 );
        std::vector<float> l( 512 ), r( 512 );
        double             en = 0.0;
        for ( int b = 0; b < 94; ++b )
        {
            e.process( l.data(), r.data(), 512 );
            if ( b >= 20 )
                for ( float x : l ) en += static_cast<double>( x ) * x;
        }
        check( en > 1e-3, "a jump finds the notes that sound on across it", fmt( "energy %.4f after the jump", en ) );
    }
    ParamStore p;
    p.parseText( "compose.style=Melodic" );
    Score                           a = composePiece( p, 21, 4.0 ), b = a;
    const std::vector<LevelReading> ra = levelScore( a, p ), rb = levelScore( b, p );
    bool                            ok = ra.size() == 1 && rb.size() == 1, same = ok;
    std::string                     info;
    for ( size_t i = 0; ok && i < ra.size(); ++i )
    {
        ok = ok && std::fabs( ra[i].m_after - ra[i].m_target ) < 1.0f && std::fabs( ra[i].m_trim ) <= 4.0f;
        same = same && ra[i].m_trim == rb[i].m_trim;
        info += fmt( "loudest part %.1f LUFS, target %.1f, correction %+.1f dB, then %.1f",
                     static_cast<double>( ra[i].m_measured ), static_cast<double>( ra[i].m_target ),
                     static_cast<double>( ra[i].m_trim ), static_cast<double>( ra[i].m_after ) );
    }
    check( ok && same && a.m_levels[0].m_trimDb == ra[0].m_trim,
           "the loudest part comes to its style's target, the same every time", info );
    // The engine plays the correction: the same piece with and without, the same place, apart by the correction. And
    // one that comes late (the plugin measures while the piece plays) glides in: at first the level as it was.
    auto loud = []( const Score &sc, const ParamStore &q, const std::vector<float> *late, double *first )
    {
        Engine e;
        e.params().copyValuesFrom( q );
        e.prepare( 48000.0, 512 );
        e.load( sc );
        e.seek( sc.m_levels[0].m_peakBeat );
        if ( late != nullptr ) e.setLevelTrims( *late );
        std::vector<float> l( 512 ), r( 512 );
        LoudnessMeter      m;
        m.prepare( 48000.0 );
        double en = 0.0;
        for ( int k = 0; k < 900; ++k )
        {
            e.process( l.data(), r.data(), 512 );
            if ( k < 10 )
                for ( float x : l ) en += static_cast<double>( x ) * x;
            if ( k >= 300 ) m.process( l.data(), r.data(), 512 );
        }
        *first = 10.0 * std::log10( en + 1e-30 );
        return m.report().m_integrated;
    };
    Score plain = a;
    plain.m_levels[0].m_trimDb = 0.0f;
    const std::vector<float> found = { a.m_levels[0].m_trimDb };
    double                   firstWith = 0.0, firstWithout = 0.0, firstLate = 0.0;
    const double with = loud( a, p, nullptr, &firstWith ), without = loud( plain, p, nullptr, &firstWithout ),
                 late = loud( plain, p, &found, &firstLate );
    check( std::fabs( ( with - without ) - a.m_levels[0].m_trimDb ) < 1.0,
           "the engine plays the correction from the piece's start",
           fmt( "%.1f LUFS with it, %.1f without, the correction %+.1f dB", with, without,
                static_cast<double>( a.m_levels[0].m_trimDb ) ) );
    check( std::fabs( firstLate - firstWithout ) < 0.5 && std::fabs( late - with ) < 0.5,
           "a correction that comes late glides in from the level that played",
           fmt( "first 0.1 s %+.2f dB from the level before (with it at once %+.2f), then %.1f LUFS against %.1f",
                firstLate - firstWithout, firstWith - firstWithout, late, with ) );
}

/**
 * The offline render is the oracle only if a host's block size cannot change a sample: the study
 * rendered with blocks of 1, 37 and 512 must agree bit for bit (Engine.h).
 */
void testBlockSizes()
{
    section( "bit-identical output for any block size" );
    auto render = []( int block )
    {
        Engine e;
        e.prepare( 48000.0, block );
        e.load( buildStudy( e.params(), 5, 1.2 ) );
        std::vector<float> out;
        const int          total = 48000 * 20;
        std::vector<float> L( static_cast<size_t>( block ) ), R( static_cast<size_t>( block ) );
        for ( int done = 0; done < total; done += block )
        {
            const int n = std::min( block, total - done );
            e.process( L.data(), R.data(), n );
            out.insert( out.end(), L.begin(), L.begin() + n );
            out.insert( out.end(), R.begin(), R.begin() + n );
        }
        return out;
    };
    // Interleaving differs with the block size, so compare per channel: deinterleave by blocks.
    auto channels = []( const std::vector<float> &v, int block )
    {
        std::vector<float> l, r;
        const size_t       total = v.size() / 2;
        size_t             pos = 0;
        for ( size_t done = 0; done < total; done += static_cast<size_t>( block ) )
        {
            const size_t n = std::min( static_cast<size_t>( block ), total - done );
            l.insert( l.end(), v.begin() + static_cast<std::ptrdiff_t>( pos ),
                      v.begin() + static_cast<std::ptrdiff_t>( pos + n ) );
            r.insert( r.end(), v.begin() + static_cast<std::ptrdiff_t>( pos + n ),
                      v.begin() + static_cast<std::ptrdiff_t>( pos + 2 * n ) );
            pos += 2 * n;
        }
        l.insert( l.end(), r.begin(), r.end() );
        return l;
    };
    const std::vector<float> a = channels( render( 512 ), 512 );
    double                   energy = 0.0;
    for ( float x : a ) energy += static_cast<double>( x ) * x;
    check( energy > 1.0, "the study makes sound", fmt( "energy %.1f", energy ) );
    for ( int block : { 1, 37 } )
    {
        const std::vector<float> b = channels( render( block ), block );
        size_t                   first = 0;
        while ( first < a.size() && first < b.size() && std::memcmp( &a[first], &b[first], sizeof( float ) ) == 0 )
            ++first;
        check( a.size() == b.size() && first == a.size(), fmt( "blocks of %d equal blocks of 512", block ).c_str(),
               first < a.size()
                   ? fmt( "first difference at sample %zu of %zu (%.9g against %.9g)", first % ( a.size() / 2 ),
                          a.size() / 2, static_cast<double>( a[first] ), static_cast<double>( b[first] ) )
                   : std::string() );
    }
}

/**
 * The tape echo (PLAN 5.8): with the head standing still, the repeats of an impulse come at the delay,
 * each quieter than the one before and darker, because the loop's low pass takes the top off every pass.
 */
void testEcho()
{
    section( "tape echo repeats" );
    TapeEcho     e;
    const double sr = 48000.0;
    e.prepare( sr, 1.0, 1 );
    EchoSettings s;
    s.m_delaySeconds = 0.25;
    s.m_feedback = 0.6f;
    s.m_toneHz = 3000.0f;
    s.m_wowMs = 0.0f;
    s.m_flutterMs = 0.0f;
    s.m_driveDb = 0.0f;
    s.m_pingPong = false;
    e.set( s );
    const int          n = static_cast<int>( sr * 1.2 );
    std::vector<float> in( static_cast<size_t>( n ), 0.0f ), outL( static_cast<size_t>( n ), 0.0f ),
        outR( static_cast<size_t>( n ), 0.0f );
    in[0] = 1.0f;
    for ( int i = 0; i < n; i += 32 )
    {
        const int m = std::min( 32, n - i );
        e.process( in.data() + i, in.data() + i, outL.data() + i, outR.data() + i, m );
    }
    const int   d = 12000;
    double      prevE = 1e9, prevB = 1e9;
    bool        ok = true;
    std::string detail;
    for ( int k = 1; k <= 4; ++k )
    {
        // Energy and brightness (share of the first difference) in a window around repeat k.
        double en = 0.0, diff = 0.0;
        int    peakAt = 0;
        float  peak = 0.0f;
        for ( int i = k * d - 300; i < k * d + 300; ++i )
        {
            const float x = outL[static_cast<size_t>( i )];
            en += static_cast<double>( x ) * x;
            const float dx = x - outL[static_cast<size_t>( i - 1 )];
            diff += static_cast<double>( dx ) * dx;
            if ( std::fabs( x ) > peak )
            {
                peak = std::fabs( x );
                peakAt = i;
            }
        }
        const double bright = diff / std::max( en, 1e-30 );
        // The loop's filters add a few samples of group delay per pass, as a real loop's do.
        ok = ok && std::abs( peakAt - k * d ) <= 5 * k && en < prevE && bright < prevB;
        detail += fmt( "#%d at %+d, %.1f dB, brightness %.4f; ", k, peakAt - k * d, 10.0 * std::log10( en ), bright );
        prevE = en;
        prevB = bright;
    }
    check( ok, "repeats on time (within the loop's group delay), each quieter and darker", detail );
}

/** The drift (ModVoice.h): the Ornstein-Uhlenbeck spread must be what the knob says, in cents. */
void testDrift()
{
    section( "oscillator drift spread" );
    OuProcess ou;
    Rng       rng;
    rng.seed( 9 );
    const double dt = 32.0 / 48000.0, tau = 14.0, sigma = 3.0;
    double       sum = 0.0, sumSq = 0.0;
    const int    steps = static_cast<int>( 3600.0 / dt );   // an hour of drift
    for ( int i = 0; i < steps; ++i )
    {
        const double x = ou.step( dt, tau, sigma, rng );
        sum += x;
        sumSq += x * x;
    }
    const double mean = sum / steps, sd = std::sqrt( sumSq / steps - mean * mean );
    check( std::fabs( sd - sigma ) < 0.15 * sigma, "stationary spread equals the knob", fmt( "%.2f cents for 3", sd ) );
}

/** @brief A section of the tests, as main() can run it alone. */
struct TestSection
{
    const char           *m_name;   ///< its name, as the command line names it
    std::function<void()> m_fn;     ///< the section
};

/** The keyboard (01.10.2026, Engine::queueLive): with the composer off no generated note sounds (the atmosphere's wind is
 *  a knob, not a note, and stays; the silent run turns it down, 23.12.2026); a played key sounds on
 *  the voice the keyboard plays, from its sample; without live play the keys and the switch do nothing. */
void testKeyboard()
{
    section( "keyboard (live)" );
    ParamStore  p;
    const Score score = composePiece( p, 21, 8.0 );
    auto        run = [&]( bool live, const char *knobs, bool key )
    {
        auto e = std::make_unique<Engine>();
        e->params().parseText( knobs );
        e->setLive( live );
        e->prepare( 48000.0, 256 );
        e->load( score );
        e->seek( 96.0 );
        std::vector<float> L( 256 ), R( 256 );
        double             sum = 0.0;
        for ( int b = 0; b < 48000 * 4 / 256; ++b )
        {
            if ( key && b == 100 )
                e->queueLive( 17, 60, 110, 0, true );   // middle C on the lead, 17 samples into the block
            if ( key && b == 300 ) e->queueLive( 3, 60, 0, 0, false );
            e->process( L.data(), R.data(), 256 );
            if ( b >= 100 )
                for ( int i = 0; i < 256; ++i )
                    sum += static_cast<double>( L[static_cast<size_t>( i )] ) * L[static_cast<size_t>( i )] +
                           static_cast<double>( R[static_cast<size_t>( i )] ) * R[static_cast<size_t>( i )];
        }
        return sum;
    };
    const double composed = run( true, "", false );
    const double silent = run( true, "perform.composer=0 atmos.level=-60", false );
    const double played = run( true, "perform.composer=0 perform.keyboard_part=1", true );
    const double offline = run( false, "perform.composer=0 perform.keyboard_part=1", true );
    const double plainOffline = run( false, "", false );
    check( silent < 1e-3 * composed, "the composer off: no generated note sounds (the rooms' tails die away)",
           fmt( "%.3g of %.3g", silent, composed ) );
    check( played > 10.0 * std::max( silent, 1e-9 ), "a played key sounds on the lead",
           fmt( "energy %.3g, silence %.3g", played, silent ) );
    check( offline == plainOffline,
           "without live play the keyboard and the composer switch do nothing (renders, exports)",
           fmt( "%.6g against %.6g", offline, plainOffline ) );
}

/** The family jam (02.10.2026, the plugin's Jam.h): a follower's engine plays its notes the jam's transposition away,
 *  note for note (on top of its own Transpose), the drums as written; in the leader's break the drums are out. */
void testJam()
{
    section( "family jam (a follower's engine)" );
    // A piece with drums (they come by chance), from a little before their first hit.
    Score  score;
    double from = -1.0;
    for ( uint64_t seed = 1; seed <= 16 && from < 0.0; ++seed )
    {
        ParamStore p;
        p.parseText( "compose.style=Melodic" );
        score = composePiece( p, seed, 14.0 );
        for ( const NoteEvent &n : score.m_notes )
            if ( n.m_part == PartE::DRUMS )
            {
                from = std::max( 0.0, n.m_beat - 2.0 );
                break;
            }
    }
    struct Got
    {
        std::vector<std::pair<int, int>> m_pitched;   ///< (part, pitch) of every note-on but the drums', in order
        std::vector<int>                 m_drums;     ///< the drums' note-on pitches, in order
    };
    auto run = [&]( int transpose, bool rhythmOut )
    {
        auto e = std::make_unique<Engine>();
        e->setLive( true );
        e->prepare( 48000.0, 256 );
        e->load( score );
        e->setJam( transpose, 1.0f, rhythmOut );
        e->seek( from );
        auto tap = std::make_unique<NoteTap>();
        e->setNoteTap( tap.get() );
        std::vector<float> L( 256 ), R( 256 );
        Got                g;
        for ( int b = 0; b < 48000 * 8 / 256; ++b )
        {
            tap->clear();
            e->process( L.data(), R.data(), 256 );
            for ( int i = 0; i < tap->m_count; ++i )
            {
                const NoteTap::Note &nt = tap->m_notes[i];
                if ( nt.m_velocity == 0 ) continue;
                if ( nt.m_part == static_cast<uint8_t>( PartE::DRUMS ) )
                    g.m_drums.push_back( nt.m_pitch );
                else
                    g.m_pitched.emplace_back( nt.m_part, nt.m_pitch );
            }
        }
        return g;
    };
    const Got plain = run( 0, false ), up = run( 3, false ), brk = run( 0, true );
    bool      shifted = !plain.m_pitched.empty() && up.m_pitched.size() == plain.m_pitched.size();
    for ( size_t i = 0; shifted && i < plain.m_pitched.size(); ++i )
        shifted = up.m_pitched[i].first == plain.m_pitched[i].first &&
                  up.m_pitched[i].second == std::min( 127, plain.m_pitched[i].second + 3 );
    check( shifted, "the notes play the jam's transposition, note for note",
           fmt( "%d notes", static_cast<int>( plain.m_pitched.size() ) ) );
    check( up.m_drums == plain.m_drums && !plain.m_drums.empty(), "the drums play as written",
           fmt( "%d hits", static_cast<int>( plain.m_drums.size() ) ) );
    check( brk.m_drums.empty() && brk.m_pitched.size() == plain.m_pitched.size(),
           "in the leader's break the drums are out, the rest plays",
           fmt( "%d hits as written, %d in the break", static_cast<int>( plain.m_drums.size() ),
                static_cast<int>( brk.m_drums.size() ) ) );
}

/** MIDI out (02.10.2026, NoteTap.h): in live play the engine writes the composer notes it plays into the tap, each on its
 *  sample inside the block and transposed as heard; every off goes out with its on's pitch; with the composer off nothing
 *  is written. */
void testNoteTap()
{
    section( "MIDI out (note tap)" );
    ParamStore  p;
    const Score score = composePiece( p, 21, 8.0 );
    struct Count
    {
        int  m_ons = 0, m_offs = 0, m_unpaired = 0;
        int  m_first[NumParts];
        bool m_inBlock = true;
    };
    auto run = [&]( const char *knobs )
    {
        auto e = std::make_unique<Engine>();
        e->params().parseText( knobs );
        e->setLive( true );
        e->prepare( 48000.0, 256 );
        e->load( score );
        e->seek( 96.0 );
        auto tap = std::make_unique<NoteTap>();
        e->setNoteTap( tap.get() );
        std::vector<float> L( 256 ), R( 256 );
        Count              c;
        std::fill( std::begin( c.m_first ), std::end( c.m_first ), -1 );
        int sounding[NumParts][128] = {};
        for ( int b = 0; b < 48000 * 8 / 256; ++b )
        {
            tap->clear();
            const int64_t s0 = e->samplePosition();
            e->process( L.data(), R.data(), 256 );
            for ( int i = 0; i < tap->m_count; ++i )
            {
                const NoteTap::Note &nt = tap->m_notes[i];
                if ( nt.m_sample < s0 - 48000 || nt.m_sample >= s0 + 256 )
                    c.m_inBlock = false;   // a seek's chased notes: the past
                if ( nt.m_velocity == 0 )
                {
                    ++c.m_offs;
                    if ( sounding[nt.m_part][nt.m_pitch] > 0 )
                        --sounding[nt.m_part][nt.m_pitch];
                    else
                        ++c.m_unpaired;
                    continue;
                }
                ++c.m_ons;
                ++sounding[nt.m_part][nt.m_pitch];
                if ( c.m_first[nt.m_part] < 0 ) c.m_first[nt.m_part] = nt.m_pitch;
            }
        }
        return c;
    };
    const Count plain = run( "" );
    const Count up = run( "perform.transpose=5" );
    const Count off = run( "perform.composer=0" );
    check( plain.m_ons > 8 && plain.m_offs > 0, "the composer's notes are tapped, ons and offs",
           fmt( "%d ons, %d offs", plain.m_ons, plain.m_offs ) );
    check( plain.m_inBlock, "every tapped note lies in the block it was played in (or before it, chased by the seek)" );
    check( plain.m_unpaired == 0 && up.m_unpaired == 0, "every off has its on's pitch",
           fmt( "%d and %d unpaired", plain.m_unpaired, up.m_unpaired ) );
    int parts = 0, shifted = 0;
    for ( int k = 0; k < NumParts; ++k )
    {
        if ( k == static_cast<int>( PartE::DRUMS ) || plain.m_first[k] < 0 || up.m_first[k] < 0 ) continue;
        ++parts;
        if ( up.m_first[k] == plain.m_first[k] + 5 ) ++shifted;
    }
    check( parts > 0 && shifted == parts, "the notes go out transposed as they are heard (the drums are not)",
           fmt( "%d of %d parts five semitones up", shifted, parts ) );
    check( off.m_ons == 0, "the composer off: nothing tapped", fmt( "%d notes", off.m_ons ) );
}

/** The keyboard's split (02.10.2026): a key that names its target plays that voice, whatever Keyboard Plays says --
 *  with Keyboard Plays off a plain key goes nowhere, a key naming the lead sounds. */
void testKeySplit()
{
    section( "keyboard split (a key names its voice)" );
    ParamStore  p;
    const Score score = composePiece( p, 21, 8.0 );
    auto        run = [&]( int target )
    {
        auto e = std::make_unique<Engine>();
        e->params().parseText( "perform.composer=0" );
        e->setLive( true );
        e->prepare( 48000.0, 256 );
        e->load( score );
        e->seek( 96.0 );
        std::vector<float> L( 256 ), R( 256 );
        double             held = 0.0;
        for ( int b = 0; b < 48000 * 3 / 256; ++b )
        {
            if ( b == 50 ) e->queueLive( 5, 60, 110, 0, true, target );
            if ( b == 200 ) e->queueLive( 5, 60, 0, 0, false, target );
            e->process( L.data(), R.data(), 256 );
            if ( b >= 60 && b < 200 )
                for ( int i = 0; i < 256; ++i )
                    held += static_cast<double>( L[static_cast<size_t>( i )] ) * L[static_cast<size_t>( i )];
        }
        return held;
    };
    const double plain = run( -1 );
    const double named = run( perform::keys::LEAD );
    // The atmosphere is no note: it goes on with the composer off, so "silent" is "nothing above it".
    check( named > 10.0 * std::max( plain, 1e-9 ),
           "a key naming its voice plays it; with Keyboard Plays off a plain key goes nowhere",
           fmt( "%.3g against %.3g", named, plain ) );
}

/** The factory's concerts (FactorySets.h, 17.10.2026): 512, every name unique, every one a set that reads and is a
 *  concert, in its style or a night set; every sixteenth composed -- about as long as it says. */
void testFactorySets()
{
    section( "the factory's concerts" );
    std::set<std::string> names;
    int                   unread = 0, unknown = 0, own = 0;
    std::string           firstError;
    for ( int i = 0; i < numFactorySets(); ++i )
    {
        const FactorySet &f = factorySet( i );
        names.insert( f.m_name );
        auto        p = std::make_unique<ParamStore>();
        SetFile     sf;
        std::string error;
        if ( !loadSetText( f.m_text, sf, *p, &error ) || sf.m_concert <= 0.0 )
        {
            if ( unread++ == 0 ) firstError = std::string( f.m_name ) + ": " + error;
            continue;
        }
        const bool night = std::string( f.m_section ) == "Night sets";
        bool       style = night && p->getBool( p->id( ModuleE::COMPOSE, 0, compose::NIGHT_SET ) );
        for ( int k = 0; k < static_cast<int>( StyleE::COUNT ); ++k )
            style = style || ( std::string( StyleNames[k] ) == f.m_section &&
                               p->getInt( p->id( ModuleE::COMPOSE, 0, compose::STYLE ) ) == k &&
                               !p->getBool( p->id( ModuleE::COMPOSE, 0, compose::NIGHT_SET ) ) );
        if ( !style ) ++unknown;
        own += p->getBool( p->id( ModuleE::CUSTOM, 0, custom::USE ) ) ? 1 : 0;
    }
    check( numFactorySets() == 512 && static_cast<int>( names.size() ) == numFactorySets() && unread == 0 &&
               unknown == 0 && own == 200,
           "512 factory concerts, every name its own, every one a concert in its style or a night set, 200 with a style "
           "of their own",
           fmt( "%d concerts, %zu names, %d unread, %d not what their section says, %d with their own style %s",
                numFactorySets(), names.size(), unread, unknown, own, firstError.c_str() ) );
    int         composed = 0, offLength = 0;
    std::string worst;
    double      worstRatio = 1.0;
    for ( int i = 0; i < numFactorySets(); i += 16 )
    {
        const FactorySet &f = factorySet( i );
        auto              p = std::make_unique<ParamStore>();
        SetFile           sf;
        if ( !loadSetText( f.m_text, sf, *p ) ) continue;
        if ( sf.m_minutes > 0.0 )
            p->set( p->id( ModuleE::COMPOSE, 0, compose::PIECE_MINUTES ), static_cast<float>( sf.m_minutes ) );
        const Score score = composeConcert( *p, sf.m_seed, sf.m_concert, &sf.m_curation );
        if ( score.m_lengthBeats <= 0.0 ) continue;
        ++composed;
        const double minutes = score.m_tempo.secondsAt( score.m_lengthBeats ) / 60.0;
        const double ratio = minutes / sf.m_concert;
        if ( ratio < 0.85 || ratio > 1.3 ) ++offLength;
        if ( std::fabs( ratio - 1.0 ) > std::fabs( worstRatio - 1.0 ) )
        {
            worstRatio = ratio;
            worst = fmt( "%s: %.0f of %.0f min", f.m_name, minutes, sf.m_concert );
        }
    }
    check( composed == 32 && offLength == 0, "every sixteenth factory concert composed, as long as it says",
           fmt( "%d composed, %d off their length (the farthest %s)", composed, offLength, worst.c_str() ) );
}

/**
 * The tunings of the sounds no note asks for (03.12.2026, harmony_check): the kick ends on the root in the octave
 * nearest its knob, and the shimmer's octave is the octave -- a 440 Hz sine comes out at 880 Hz, not as the two lines
 * at 858.7 and 905.0 Hz the two-tap shifter made of it.
 */
void testTunings()
{
    section( "tunings: the kick on the root, the shimmer's octave" );
    const float a = DrumKit::kickOnRoot( 44.3f, 9 ), c = DrumKit::kickOnRoot( 50.0f, 0 ),
                off = DrumKit::kickOnRoot( 44.3f, -1 );
    check( std::fabs( a - 55.0f ) < 0.01f && std::fabs( c - 65.406f ) < 0.01f && off == 44.3f,
           "the kick ends on the root nearest its knob (A for 44.3 Hz, C for 50 Hz; the knob without a root)",
           fmt( "%.2f, %.2f, %.2f Hz", a, c, off ) );
    SpectralShifter sh;
    sh.prepare( 2.0 );
    std::vector<float> x( 96000 ), y( 96000 );
    for ( size_t i = 0; i < x.size(); ++i )
        x[i] =
            static_cast<float>( 0.5 * std::sin( 2.0 * 3.14159265358979 * 440.0 * static_cast<double>( i ) / 48000.0 ) );
    for ( size_t i = 0; i < x.size(); i += 64 ) sh.process( x.data() + i, y.data() + i, 64 );
    // The amplitude of y's component at f over its last second.
    auto at = [&]( double f )
    {
        double s = 0.0, co = 0.0;
        for ( size_t i = 48000; i < y.size(); ++i )
        {
            const double ph = 2.0 * 3.14159265358979 * f * static_cast<double>( i ) / 48000.0;
            s += y[i] * std::sin( ph );
            co += y[i] * std::cos( ph );
        }
        return 2.0 * std::sqrt( s * s + co * co ) / 48000.0;
    };
    const double oct = at( 880.0 ), lo = at( 858.7 ), hi = at( 905.0 );
    check( oct > 0.4 && lo < 0.02 * oct && hi < 0.02 * oct,
           "the shimmer's shifter: 440 Hz comes out at 880 Hz, nothing beside it",
           fmt( "880 Hz %.3f, 858.7 Hz %.4f, 905 Hz %.4f (of 0.5 in)", oct, lo, hi ) );
}

/** @brief Every section, in the order they run. */
const TestSection Sections[] = {
    { "testTempoMap", testTempoMap },
    { "testGestures", testGestures },
    { "testKeyboard", testKeyboard },
    { "testNoteTap", testNoteTap },
    { "testJam", testJam },
    { "testKeySplit", testKeySplit },
    { "testParams", testParams },
    { "testMidiTempo", testMidiTempo },
    { "testRack", testRack },
    { "testTransposer", testTransposer },
    { "testHands", testHands },
    { "testLead", testLead },
    { "testTapeKeys", testTapeKeys },
    { "testChords", testChords },
    { "testForm", testForm },
    { "testConjunctions", testConjunctions },
    { "testMorph", testMorph },
    { "testComposer", testComposer },
    { "testCuration", testCuration },
    { "testPerform", testPerform },
    { "testCues", testCues },
    { "testSounding", testSounding },
    { "testGuitar", testGuitar },
    { "testBow", testBow },
    { "testRooms", testRooms },
    { "testStrings", testStrings },
    { "testHarmony", testHarmony },
    { "testSequencing", testSequencing },
    { "testFrictionAndTheme", testFrictionAndTheme },
    { "testFormAndSpace", testFormAndSpace },
    { "testLayerMoves", testLayerMoves },
    { "testComposeAgain", testComposeAgain },
    { "testGuideExtras", testGuideExtras },
    { "testLoudness", testLoudness },
    { "testMixBus", testMixBus },
    { "testAddon", testAddon },
    { "testPresets", testPresets },
    { "testPresetTrims", testPresetTrims },
    { "testBlendAndBus", testBlendAndBus },
    { "testSendsAD", testSendsAD },
    { "testTunings", testTunings },
    { "testGroove", testGroove },
    { "testModLane", testModLane },
    { "testNightSet", testNightSet },
    { "testVariations", testVariations },
    { "testSounds", testSounds },
    { "testPadLayer", testPadLayer },
    { "testMotionChange", testMotionChange },
    { "testPoly", testPoly },
    { "testRowTables", testRowTables },
    { "testTimbreDrift", testTimbreDrift },
    { "testFilters", testFilters },
    { "testFilterVoices", testFilterVoices },
    { "testModulation", testModulation },
    { "testSynthModulation", testSynthModulation },
    { "testVcos", testVcos },
    { "testLeveler", testLeveler },
    { "testBlockSizes", testBlockSizes },
    { "testEcho", testEcho },
    { "testDrift", testDrift },
    { "testFactorySets", testFactorySets },
};

}   // namespace

/**
 * @brief Runs every section, or those the command line names; the exit code is the number of failures.
 * @param[in]     argc  the number of arguments
 * @param[in,out] argv  the arguments: sections to run
 * @return the number of failures
 */
int main( int argc, char **argv )
{
    std::string only;
    for ( int i = 1; i < argc; ++i )
    {
        if ( std::strcmp( argv[i], "--list" ) == 0 )
        {
            for ( const TestSection &s : Sections ) std::printf( "%s\n", s.m_name );
            return 0;
        }
        if ( std::strcmp( argv[i], "--only" ) == 0 && i + 1 < argc ) only = std::string( "," ) + argv[++i] + ",";
    }
    for ( const TestSection &s : Sections )
        if ( only.empty() || only.find( std::string( "," ) + s.m_name + "," ) != std::string::npos ) s.m_fn();
    return finish();
}
