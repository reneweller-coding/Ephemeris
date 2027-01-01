/**
 * @file Composer.cpp
 * @brief A piece and a concert.
 * @author Rene Weller
 */
#include "eph/compose/Composer.h"
#include "../PresetGroups.h"
#include "eph/compose/Form.h"
#include "eph/compose/GestureEngine.h"
#include "eph/compose/Guitar.h"
#include "eph/compose/Harmony.h"
#include "eph/compose/Lead.h"
#include "eph/compose/Pads.h"
#include "eph/Rack.h"
#include "eph/compose/Style.h"
#include "eph/Presets.h"
#include "eph/synth/Filters.h"
#include "eph/synth/Wavetable.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <string>

namespace eph
{

namespace
{

/** @brief The streams of a piece: one per step of PLAN 6, so changing one leaves the others. */
enum StreamE : uint64_t
{
    S_FORM = 1,
    S_TEMPO,
    S_ROWS,
    S_RACK,
    S_LAYERS,
    S_LEAD,
    S_PADS,
    S_HANDS,
    S_SOUNDS
};

/**
 * @brief The offset in a knob's normalised range that takes it from its default to @p value.
 * @param[in] p      the parameters
 * @param[in] id     the knob
 * @param[in] value  the value wanted
 * @return the offset in the normalised range
 */
float offsetTo( const ParamStore &p, int id, float value )
{
    return p.toNormalised( id, value ) - p.toNormalised( id, p.get( id ) );
}

/**
 * @brief What a piece's drums play in every bar (24.12.2026): a mask holds a bar's sixteen steps, bit 0 its first. Until now
 *        "Melodic" had one pattern for all pieces, and "Modern" threw its hats anew every bar, so that no bar was ever heard
 *        twice.
 */
struct DrumLoop
{
    unsigned m_kick = 0;     ///< the kick
    unsigned m_snare = 0;    ///< the snare
    unsigned m_ghost = 0;    ///< soft snares (Melodic) or the rim (Modern)
    unsigned m_hat = 0;      ///< the closed hat
    unsigned m_open = 0;     ///< the open hat
    unsigned m_shaker = 0;   ///< the shaker (0: none)
    unsigned m_turn = 0;     ///< the hat's steps that change in the last bar of every four
    unsigned m_push = 0;     ///< the kick's steps from the phase's groove, in every bar
    unsigned m_answer = 0;   ///< and those of every second bar
    int      m_fill = 0;     ///< which way the toms go
    unsigned m_tom = 0;      ///< the low tom, in the slow beat of Doom
    int      m_every = 8;    ///< the bars from fill to fill (0: none)
    float    m_weight = 1.0f;   ///< the strokes' weight against the eighties' kit's
};

/**
 * @brief The drums of a piece.
 * @param[in] style   the style
 * @param[in] seed    the seed
 * @param[in] groove  the phase's groove, which the kick's pushes come from (28.12.2026)
 * @return the loop
 */
DrumLoop drawDrumLoop( StyleE style, uint64_t seed, const Groove &groove )
{
    Rng r;
    r.seed( seed );
    DrumLoop   d;
    const auto one = [&r]( std::initializer_list<unsigned> of )
    { return of.begin()[r.below( static_cast<int>( of.size() ) )]; };
    // A cell of a beat, half a bar or a bar, each step with the chance of its place in the beat, said until the bar is full.
    const auto cell = [&r]( const float ( &chance )[4] )
    {
        const float u = r.uniform();
        const int   n = u < 0.35f ? 4 : ( u < 0.75f ? 8 : 16 );
        unsigned    m = 0;
        for ( int i = 0; i < n; ++i )
            if ( r.uniform() < chance[i % 4] )
                for ( int k = i; k < 16; k += n ) m |= 1u << k;
        return m;
    };
    if ( style == StyleE::MELODIC )
    {
        // The eighties kit: the kick on one and three with a push, the snare on two and four, eighths or sixteenths.
        d.m_kick = 0x0101u | one( { 0u, 0u, 0x0080u, 0x0400u, 0x0440u, 0x8000u, 0x0040u } );
        d.m_snare = 0x1010u;
        d.m_ghost = r.uniform() < 0.4f ? one( { 0x0080u, 0x8000u, 0x0200u } ) : 0u;
        d.m_hat = one( { 0x5555u, 0x5555u, 0xFFFFu, 0xDDDDu, 0x7777u, 0x5D5Du, 0xD5D5u } );
        d.m_open = one( { 0u, 0x4000u, 0x4040u, 0x4444u } );
    }
    else if ( style == StyleE::COSMIC || style == StyleE::DRIFT || style == StyleE::DOOM )
    {
        // 29.12.2026 (nobody had heard percussion in them): the seventies' drums. Until then these styles had none but
        // a soft kick under the bass, 9 dB below it in its own band, or a tom every second bar.
        d.m_every = 0;
        if ( style == StyleE::COSMIC && r.uniform() < 0.4f )
        {
            // A drummer behind the sequencer, as on Moondawn: kick, backbeat, eighths, a fill now and then.
            d.m_kick = 0x0101u;
            d.m_snare = 0x1010u;
            d.m_hat = one( { 0x5555u, 0x5555u, 0xFFFFu, 0xDDDDu } );
            d.m_open = one( { 0u, 0u, 0x4000u } );
            d.m_every = 16;
            d.m_weight = 1.15f;   // (at 0.95 the snare lay 13 dB under the tapes and the rows)
        }
        else if ( style == StyleE::COSMIC )
        {
            // The rhythm box of Oxygene: kick, a rim on two and four, ticking hats and a shaker.
            d.m_kick = 0x0101u;
            d.m_ghost = 0x1010u | one( { 0u, 0x0080u, 0x8000u } );
            d.m_hat = one( { 0x5555u, 0x4444u, 0xDDDDu } );
            d.m_shaker = one( { 0xEEEEu, 0xAAAAu, 0u } );
            d.m_weight = 0.95f;
        }
        else if ( style == StyleE::DRIFT )
        {
            d.m_kick = 0x0001u;
            d.m_ghost = one( { 0x0100u, 0x0400u, 0x1000u } );
            d.m_shaker = one( { 0x4444u, 0x5555u } );
            d.m_weight = 0.8f;
        }
        else
        {
            d.m_kick = 0x0001u;
            d.m_tom = 0x0100u | one( { 0u, 0x4000u, 0x0400u } );
            d.m_hat = one( { 0u, 0x1010u } );
        }
        d.m_turn = 0u;
    }
    else
    {
        // The sparse one, in half time: the snare on three, the hats a loop with holes, a rim beside the beat.
        static const float Hat[4] = { 0.5f, 0.45f, 0.75f, 0.5f }, Rim[4] = { 0.05f, 0.12f, 0.3f, 0.2f };
        d.m_kick = 0x0001u | one( { 0u, 0x0400u, 0x0040u, 0x0440u, 0x0080u, 0x4000u } );
        d.m_snare = 0x0100u;
        for ( int tries = 0; tries < 16 && ( d.m_hat & 0xFF00u ) == 0; ++tries ) d.m_hat = cell( Hat );
        d.m_ghost = cell( Rim ) & ~0x0101u;
        d.m_open = r.uniform() < 0.3f ? 0x4000u : 0u;
        d.m_every = 16;
    }
    const bool kit = style == StyleE::MELODIC || style == StyleE::MODERN;
    if ( kit )
    {
        d.m_shaker = r.uniform() < 0.4f ? ( style == StyleE::MELODIC ? one( { 0xFFFFu, 0xEEEEu, 0xDDDDu } )
                                                                     : one( { 0x5555u, 0x4444u, 0xEEEEu } ) )
                                        : 0u;
        d.m_turn = 1u << ( 9 + r.below( 7 ) );
    }
    d.m_fill = r.below( 3 );
    if ( groove.m_depth > 0.0f )
    {
        // The kick leans on the steps of the groove beside the beats, one in every bar and another in every second: bass,
        // sequence and kick push together. (Its own pushes, drawn without the rows, go.)
        d.m_kick &= style == StyleE::MELODIC || style == StyleE::COSMIC ? 0x0101u : 0x0001u;
        std::vector<unsigned> beside;
        for ( int k = 3; k < GrooveSteps; ++k )
            if ( k % 4 != 0 && ( ( ( groove.m_figure | groove.m_pickups ) >> k ) & 1u ) != 0 )
                beside.push_back( 1u << k );
        const auto some = [&]( float chance )
        {
            return beside.empty() || r.uniform() >= chance
                       ? 0u
                       : beside[static_cast<size_t>( r.below( static_cast<int>( beside.size() ) ) )];
        };
        d.m_push = some( kit ? 0.8f : ( style == StyleE::COSMIC ? 0.5f : 0.0f ) );
        d.m_answer = some( kit ? 0.8f : ( style == StyleE::COSMIC ? 0.5f : 0.0f ) );
    }
    return d;
}

/**
 * @brief Drums for a span, by style (PLAN 5.7): an eighties kit in "Melodic", a sparse one in "Modern", a rhythm box or
 *        a seventies' drummer in "Cosmic", kick and toms in "Doom", a shaker over a slow kick in "Drift"
 *        (drawDrumLoop). General MIDI numbers; toms are tuned by the engine.
 * @param[in,out] s      the score written to
 * @param[in]     style  the style
 * @param[in]     from   the span's first beat
 * @param[in]     to     the span's end in beats
 * @param[in]     loop   what the piece's drums play in every bar
 * @param[in]     groove  the phase's groove: how heavy the hat's and the shaker's strokes are
 */
void writeDrums( Score &s, StyleE style, double from, double to, const DrumLoop &loop, const Groove &groove )
{
    auto hit = [&]( double beat, int note, float vel )
    {
        if ( beat >= from && beat < to )
            s.m_notes.push_back(
                { beat, 0.1, PartE::DRUMS, note, std::min( 1.0f, loop.m_weight * vel ), false, false } );
    };
    int bar = 0;
    for ( double b = std::ceil( from / BeatsPerBar ) * BeatsPerBar; b < to; b += BeatsPerBar, ++bar )
    {
        if ( style == StyleE::DOOM && bar % 2 == 0 ) hit( b, 45, 0.8f );
        const bool     full = style == StyleE::MELODIC || ( style == StyleE::COSMIC && loop.m_snare != 0 );
        const bool     fill = loop.m_every > 0 && bar % loop.m_every == loop.m_every - 1;
        const unsigned hat = bar % 4 == 3 ? loop.m_hat ^ loop.m_turn : loop.m_hat;
        for ( int k = 0; k < 16; ++k )
        {
            const double at = b + 0.25 * k;
            const auto   on = [k]( unsigned mask ) { return ( ( mask >> k ) & 1u ) != 0; };
            const bool   toms = fill && k >= 12;   // the toms have the last beat of a fill to themselves
            const float  weight = 1.0f + groove.m_depth * ( 0.62f + 0.6f * groove.m_level[k] - 1.0f );
            if ( on( loop.m_kick | loop.m_push | ( bar % 2 == 1 ? loop.m_answer : 0u ) ) )
                hit( at, 36, k == 0 ? 0.95f : ( on( loop.m_kick ) && k == 8 ? 0.9f : 0.62f ) );
            if ( toms ) continue;
            if ( on( loop.m_tom ) ) hit( at, 45, k == 8 ? 0.7f : 0.5f );
            if ( on( loop.m_snare ) ) hit( at, 38, 0.84f );
            if ( on( loop.m_ghost ) && !on( loop.m_snare ) ) hit( at, full ? 38 : 37, full ? 0.35f : 0.55f );
            const bool open = on( loop.m_open );
            if ( open ) hit( at, 46, 0.6f );
            if ( on( hat ) && !open )
                hit( at, 42,
                     weight * ( full ? ( k % 4 == 2 ? 0.75f : ( k % 2 == 0 ? 0.5f : 0.4f ) )
                                     : ( k % 4 == 2 ? 0.58f : 0.4f ) ) );
            if ( on( loop.m_shaker ) ) hit( at, 70, weight * ( k % 4 == 2 ? 0.36f : 0.3f ) );
        }
        if ( !fill ) continue;
        // High to low, low to high, or high, a hole and twice the low one.
        static const int   Toms[3][4] = { { 48, 48, 45, 45 }, { 45, 45, 48, 48 }, { 48, 0, 45, 45 } };
        static const float Loud[4] = { 0.8f, 0.7f, 0.8f, 0.75f };
        for ( int k = 0; k < 4; ++k )
            if ( Toms[loop.m_fill][k] != 0 && ( full || k % 2 == 0 ) )
                hit( b + 3.0 + 0.25 * k, Toms[loop.m_fill][k], Loud[k] );
    }
}

/**
 * @brief The pulse (25.09.2026, hypnosis): a soft kick under the sequence where the kit does not play -- four to the
 *        floor in Melodic and Modern, a heartbeat in Cosmic, a slow beat in Drift, a low tom every bar in Doom.
 * @param[in,out] s      the score written to
 * @param[in]     style  the style
 * @param[in]     from   the span's first beat
 * @param[in]     to     the span's end in beats
 * @param[in,out] rng    the random stream
 * @param[in]     groove  the phase's groove: in Melodic, Modern and Cosmic a soft hat ticks along with it from the
 *        middle on
 */
void writePulse( Score &s, StyleE style, double from, double to, Rng &rng, const Groove &groove )
{
    auto hit = [&]( double beat, int note, float vel )
    {
        if ( beat >= from && beat < to )
            s.m_notes.push_back( { beat, 0.1, PartE::DRUMS, note, vel + 0.05f * rng.uniform(), false, false } );
    };
    Rng ticks = rng;   // (a stream of its own, so the kicks stay as they were)
    ticks.seed( mixSeed( static_cast<uint64_t>( ticks.below( 1 << 20 ) ), 0x7469636Bu ) );
    const bool hat =
        groove.m_depth > 0.0f && ( style == StyleE::MELODIC || style == StyleE::MODERN || style == StyleE::COSMIC ) &&
        ticks.uniform() < 0.65f;
    const bool   sixteenths = ticks.uniform() < 0.5f;
    const double hatFrom = from + std::max( 8.0 * BeatsPerBar, 0.4 * ( to - from ) );
    for ( double b = std::ceil( from / BeatsPerBar ) * BeatsPerBar; b < to; b += BeatsPerBar )
    {
        if ( hat && b >= hatFrom )
            for ( int k = 0; k < GrooveSteps; ++k )
                if ( k % 4 == 2 || ( sixteenths && k % 4 != 0 && ( ( groove.m_air >> k ) & 1u ) == 0 ) )
                    hit( b + 0.25 * k, 42, k % 4 == 2 ? 0.42f : 0.14f + 0.2f * groove.m_level[k] );
        switch ( style )
        {
        case StyleE::MELODIC:
        case StyleE::MODERN:
            for ( int q = 0; q < 4; ++q ) hit( b + q, 36, q == 0 ? 0.68f : 0.58f );
            break;
        // (Louder by 4 to 5 dB since 29.12.2026: it lay 5 to 11 dB under the bass in its own band.)
        case StyleE::COSMIC:
            hit( b, 36, 0.95f );
            hit( b + 0.5, 36, 0.62f );
            hit( b + 2.0, 36, 0.88f );
            hit( b + 2.5, 36, 0.58f );
            break;
        case StyleE::DRIFT:
            hit( b, 36, 0.72f );
            hit( b + 2.0, 36, 0.64f );
            break;
        case StyleE::DOOM: hit( b, 45, 0.6f ); break;
        default: break;
        }
    }
}

}   // namespace

const char *const UnitNames[9] = { "form", "tempo", "rows", "rack", "layers", "lead", "pads", "hands", "sounds" };

namespace
{

/** @brief What the steps of a piece share: the settings, the profile, the form, the score being written. */
struct Piece
{
    /**
     * @brief The piece's settings, profile, score and form; the rest is filled in by the steps.
     * @param[in,out] params   the piece's copy of the parameters
     * @param[in]     profile  the style profile
     * @param[in]     st       the style
     * @param[in,out] score    the score written to
     * @param[in]     f        the form
     */
    Piece( ParamStore &params, const StyleProfile &profile, StyleE st, Score &score, const PieceForm &f )
        : m_p( params ), m_prof( profile ), m_style( st ), m_s( score ), m_form( f )
    {
    }
    ParamStore         &m_p;                           ///< the piece's own copy of the parameters
    const StyleProfile &m_prof;                        ///< the style profile
    StyleE              m_style;                       ///< its style
    Score              &m_s;                           ///< the score being written
    const PieceForm    &m_form;                        ///< the form (step 1)
    int                 m_key = 0;                     ///< pitch class of the key
    int                 m_phases = 0;                  ///< sequence phases
    int                 m_scale = 0;                   ///< compose.scale order
    int                 m_counters = 0;                ///< counter rows (rows 2 ..)
    std::vector<Groove> m_grooves;                     ///< the phases' grooves (Groove.h)
    std::vector<double> m_rowFrom;                     ///< first beat each row plays, -1 if never (for the hands)
    double              m_firstLead = -1.0;            ///< first beat of a lead section, -1 if none
    bool                m_bleepsOn = false;            ///< the layers' draw for the atmosphere's bleeps
    bool                m_grainsOn = false;            ///< the layers' last draw: the granular cloud
    double              m_stringsFrom = -1.0;          ///< first beat of the string machine, -1 if the piece has none
    GuitarPartE         m_guitar = GuitarPartE::NONE;   ///< what the guitar does (Guitar.h)
    double              m_polyFrom = -1.0;             ///< first beat of the pad synth, -1 if the piece has none
    std::vector<std::pair<double, int>>    m_chords;   ///< the chord track: degrees of the mode over time (Harmony.h)
    std::vector<std::pair<double, int>>    m_ground;   ///< the bass's own: another only under a bed that stands still
    bool                                   m_still = false;   ///< the bed holds the tonic, only the bass moves
    bool                                   m_stillLate = false;   ///< ... and that from the peak on, not before
    bool                                   m_pedal = false;   ///< the bass holds the tonic, the chords move over it
    /** @brief A row that comes from afar or goes there (row.distance). */
    struct Travel
    {
        int    m_row;            ///< the row
        double m_beat;           ///< from where
        double m_end;            ///< to where
        bool   m_away;           ///< true: it recedes
    };
    std::vector<Travel>                    m_travels;  ///< the rows' ways in and out (writeRack)
    ChordBook                              m_book;     ///< the chords' kinds, one for each degree of each mode
    std::vector<std::pair<double, int>>    m_kinds;    ///< the chords' kinds over time (planChordKinds)
    LeadTheme                              m_theme;    ///< the piece's tune (Lead.h)
    LeadPlan                               m_lead;     ///< and the chords it is played over (writeEvents)
    std::vector<std::pair<double, int>>    m_keys = { { 0.0, 0 } };   ///< the phases' keys over time, for the drone
    std::vector<std::pair<double, double>> m_doubled;   ///< spans where row 2 plays sixteenths (the pulse doubled)
    std::vector<std::pair<double, double>>
                                       m_breaks;   ///< spans where the rows stop before a peak (the style guide's 6.4)
    std::function<uint64_t( StreamE )> m_seedOf;   ///< the seed of a stream, rerolls counted
    /**
     * @brief A fresh generator on stream @p k.
     * @param[in] k  the stream
     * @return a generator seeded for it
     */
    Rng stream( StreamE k ) const
    {
        Rng r;
        r.seed( m_seedOf( k ) );
        return r;
    }
};

/**
 * @brief The tempo map (a new tempo starts with the bridge before its phase) and the markers.
 * @param[in,out] c  the piece
 */
void writeMarkers( Piece &c )
{
    for ( const Section &sec : c.m_form.m_sections )
    {
        if ( sec.m_type == SectionTypeE::BRIDGE )
            c.m_s.m_tempo.add( sec.m_beat, c.m_form.m_phaseBpm[static_cast<size_t>( sec.m_phase )], false );
        std::string name = sectionName( sec.m_type );
        if ( c.m_phases > 1 && sec.m_type != SectionTypeE::ATMO && sec.m_type != SectionTypeE::CODA )
            name += " " + std::to_string( sec.m_phase + 1 );
        c.m_s.m_markers.push_back( { sec.m_beat, name } );
    }
}

/**
 * @brief Step 2a, the rows: a bass row, the profile's counter rows, a transposer on row 8.
 * @param[in,out] c  the piece
 */
void setUpRows( Piece &c )
{
    ParamStore      &p = c.m_p;
    Rng              cfg = c.stream( S_ROWS );
    const int        counters = c.m_counters = std::clamp( c.m_prof.m_peakRows - 1, 0, Rows - 2 );
    std::vector<int> lengths = c.m_prof.m_counterLengths;
    for ( size_t i = lengths.size(); i > 1; --i )
        std::swap( lengths[i - 1], lengths[static_cast<size_t>( cfg.below( static_cast<int>( i ) ) )] );
    // Now and then every row as long as the bar (25.12.2026): the sequences of Jarre's and the melodic school's pieces
    // loop in eight, sixteen or thirty-two steps, and not every piece lives from rows that drift apart. Its own draw.
    Rng even;
    even.seed( mixSeed( c.m_seedOf( S_ROWS ), 0x6576656Eu ) );
    if ( even.uniform() < c.m_prof.m_evenChance ) lengths = { 16, 8 };
    // The grooves (28.12.2026), one per phase; a later phase keeps the first one's half the time. With a groove the main
    // sequence is as long as the bar in most pieces, as in the recordings; the counter rows keep their odd lengths.
    const float depth = p.get( p.id( ModuleE::COMPOSE, 0, compose::GROOVE ) );
    Rng         groove;
    groove.seed( mixSeed( c.m_seedOf( S_ROWS ), 0x67726F6Fu ) );
    for ( int ph = 0; ph < std::max( 1, c.m_phases ); ++ph )
    {
        const Groove g = drawGroove( c.m_style, depth, groove );
        const bool   stay = groove.uniform() < 0.5f;
        c.m_grooves.push_back( ph > 0 && stay ? c.m_grooves.front() : g );
    }
    static const float InBar[] = { 0.65f, 0.6f, 0.8f, 0.6f, 0.55f };   // Cosmic, Doom, Melodic, Modern, Drift
    const bool         locked = groove.uniform() < InBar[std::clamp( static_cast<int>( c.m_style ), 0, 4 )];
    const int          loop = groove.uniform() < 0.7f ? 16 : 8;
    if ( depth > 0.0f && locked && !lengths.empty() ) lengths.front() = loop;
    const bool eighths = depth > 0.0f && std::any_of( c.m_grooves.begin(), c.m_grooves.end(), []( const Groove &g )
                                                      { return g.m_bass == BassFeelE::EIGHTHS; } );
    auto rowSet = [&]( int r, int index, float v ) { p.set( p.id( ModuleE::ROW, r, index ), v ); };
    for ( int r = 0; r < Rows; ++r ) rowSet( r, row::ACTIVE, 0.0f );
    // The bass ostinato: eight or sixteen steps (the style guide's 4.2), its gate long (4.4).
    rowSet( 0, row::LENGTH, cfg.uniform() < 0.5f && !eighths ? 8.0f : 16.0f );
    rowSet( 0, row::DIVISION, static_cast<float>( RowDivisionE::SIXTEENTH ) );
    rowSet( 0, row::GATE, 60.0f + 15.0f * cfg.uniform() );
    // The bass and the main sequence change at half the style's rate: the ground holds (hypnosis, 25.09.2026).
    rowSet( 0, row::OCTAVE, -1 );
    rowSet( 0, row::MUTATION, 0.5f * c.m_prof.m_mutation );
    rowSet( 0, row::MODE, 0 );
    for ( int k = 0; k < counters; ++k )
    {
        const int r = k + 1;
        rowSet( r, row::LENGTH, static_cast<float>( lengths[static_cast<size_t>( k ) % lengths.size()] ) );
        rowSet( r, row::DIVISION, static_cast<float>( k % 2 == 0 ? RowDivisionE::SIXTEENTH : RowDivisionE::EIGHTH ) );
        rowSet( r, row::OCTAVE, 0.0f );   // (27.12.2026: the second counter row lay an octave higher)
        rowSet( r, row::MUTATION, k == 0 ? 0.5f * c.m_prof.m_mutation : c.m_prof.m_mutation );
        rowSet( r, row::GATE, 40.0f + 15.0f * cfg.uniform() );
        rowSet( r, row::MODE, 0 );
    }
    const int tr = Rows - 1;
    rowSet( tr, row::MODE, static_cast<float>( RowModeE::TRANSPOSER ) );
    rowSet( tr, row::DIVISION, static_cast<float>( c.m_prof.m_transposerDivision ) );
    rowSet( tr, row::LENGTH, static_cast<float>( c.m_prof.m_transposerLength ) );
    rowSet( tr, row::MUTATION, 0.0f );   // the chain of transpositions stays as drawn (Harmony.h)
}

/**
 * @brief The cycle of row @p r in beats, as set up.
 * @param[in] p  the parameters
 * @param[in] r  the row
 * @return its cycle in beats
 */
double cycleBeats( const ParamStore &p, int r )
{
    return std::clamp( static_cast<int>( p.get( p.id( ModuleE::ROW, r, row::LENGTH ) ) ), 1, MaxSteps ) *
           rowDivisionBeats(
               static_cast<RowDivisionE>( static_cast<int>( p.get( p.id( ModuleE::ROW, r, row::DIVISION ) ) ) ) );
}

/** @brief The moves a player makes on the rows' mute switches while a section stands (planLayerMoves). */
enum class LayerMoveE
{
    REST,       ///< a counter row falls silent and comes back
    TURNS,      ///< two counter rows take turns
    BASS_OUT,   ///< the bass leaves the sequence alone for a moment
    ALONE,      ///< the main sequence plays on by itself
    MAIN_OUT,   ///< the main sequence rests, the others go on
    LIFT,       ///< the main sequence an octave up
    COUNT
};

/**
 * @brief The layer moves of a phase (25.12.2026). Where the same rows would play on for longer than the style lets them
 *        (StyleProfile::m_stillBars), one falls silent for four or eight bars and comes back, two counter rows take turns,
 *        the bass leaves the sequence alone, or the main sequence goes on by itself or an octave up. The recordings of
 *        the reference change what sounds every 25 to 60 seconds, and their longest calm stretch lasts 70 to 215
 *        (docs/research); the rows of a long section stood still for up to 160 bars here. At the peak only a counter row
 *        moves, or the main sequence's octave: it stays the fullest part. A row that comes back does so whole or with
 *        rests that fill up.
 * @param[in]     c        the piece
 * @param[in,out] ev       the phase's rack events; the moves come behind them
 * @param[in]     ph       the phase
 * @param[in]     from     where its rows may begin to move: the first build
 * @param[in]     to       where they stop: the breakdown, or the phase's end
 * @param[in]     running  whether a row plays at a beat, by @p ev as it stands
 */
void planLayerMoves( const Piece &c, std::vector<RackEvent> &ev, int ph, double from, double to,
                     const std::function<bool( int, double )> &running )
{
    constexpr double Eight = 8.0 * BeatsPerBar, Four = 4.0 * BeatsPerBar;
    Rng              r;
    r.seed( mixSeed( c.m_seedOf( S_RACK ), 0x6D6F7665u + static_cast<uint64_t>( ph ) ) );
    const double still = c.m_prof.m_stillBars * ( 0.85f + 0.3f * r.uniform() ) * BeatsPerBar;
    if ( still < 2.0 * Eight ) return;
    // Where the phase changes by itself: a row in or out, the lead's section, the peak.
    std::vector<double> at = { from, to };
    for ( const RackEvent &e : ev )
        if ( e.m_row >= 0 && e.m_row <= c.m_counters && ( e.m_op == RackOpE::START || e.m_op == RackOpE::STOP ) &&
             e.m_beat > from + 1e-6 && e.m_beat < to - 1e-6 )
            at.push_back( e.m_beat );
    for ( const Section &sec : c.m_form.m_sections )
        if ( sec.m_phase == ph && ( sec.m_type == SectionTypeE::LEAD || sec.m_type == SectionTypeE::PEAK ) &&
             sec.m_beat > from + 1e-6 && sec.m_beat < to - 1e-6 )
            at.push_back( sec.m_beat );
    std::sort( at.begin(), at.end() );
    int  last = -1;   // the row that moved last
    auto rest = [&]( int row, double b0, double b1 )
    {
        ev.push_back( { b0, row, RackOpE::STOP, 0 } );
        ev.push_back( { b1, row, RackOpE::START, 0 } );
        if ( row > 0 && r.uniform() < 0.35f )
        {
            ev.push_back( { b1, row, RackOpE::THIN, 4 } );
            for ( int f = 1; f <= 4; ++f ) ev.push_back( { b1 + f * BeatsPerBar, row, RackOpE::FILL, 1 } );
        }
        last = row;
    };
    for ( size_t i = 0; i + 1 < at.size(); ++i )
    {
        const double a = at[i], b = at[i + 1];
        const int    moves = static_cast<int>( ( b - a ) / still );
        for ( int k = 0; k < moves; ++k )
        {
            // On the stretch's eight-bar grid, sixteen bars in at the earliest (a row that comes in fills up until then),
            // back eight bars before its end.
            const double t =
                std::max( a + 2.0 * Eight, a + std::round( ( k + 1 ) * ( b - a ) / ( moves + 1 ) / Eight ) * Eight );
            double hold = r.uniform() < 0.6f ? Eight : Four;
            if ( t + hold > b - Eight + 1e-6 ) hold = Four;
            if ( t + hold > b - Eight + 1e-6 ) continue;
            SectionTypeE section = SectionTypeE::BUILD;
            for ( const Section &sec : c.m_form.m_sections )
                if ( sec.m_phase == ph && t >= sec.m_beat - 1e-6 && t < sec.m_beat + sec.m_length - 1e-6 )
                    section = sec.m_type;
            const bool       build = section == SectionTypeE::BUILD, peak = section == SectionTypeE::PEAK;
            const bool       bass = running( 0, t ), main = c.m_counters > 0 && running( 1, t );
            std::vector<int> others;
            for ( int row = 2; row <= c.m_counters; ++row )
                if ( running( row, t ) ) others.push_back( row );
            const size_t sounding = others.size() + ( bass ? 1 : 0 ) + ( main ? 1 : 0 );
            const bool   solo = c.m_form.find( SectionTypeE::LEAD, ph ) != nullptr;   // (it plays at the peak as well)
            const bool   turn = others.size() >= 2 && t + 2.0 * hold <= b - Eight + 1e-6;
            float        w[static_cast<size_t>( LayerMoveE::COUNT )] = {};
            w[static_cast<size_t>( LayerMoveE::REST )] = others.empty() ? 0.0f : 3.0f;
            w[static_cast<size_t>( LayerMoveE::TURNS )] = turn ? 2.0f : 0.0f;
            w[static_cast<size_t>( LayerMoveE::BASS_OUT )] = !bass || !main || peak ? 0.0f : ( build ? 1.5f : 0.6f );
            w[static_cast<size_t>( LayerMoveE::ALONE )] = main && build && sounding >= 3 ? 1.0f : 0.0f;
            w[static_cast<size_t>( LayerMoveE::MAIN_OUT )] = main && !peak && sounding >= 2 ? 1.0f : 0.0f;
            w[static_cast<size_t>( LayerMoveE::LIFT )] = main && ( build || ( peak && !solo ) ) ? 0.8f : 0.0f;
            if ( last == 0 ) w[static_cast<size_t>( LayerMoveE::BASS_OUT )] *= 0.3f;
            if ( last == 1 ) w[static_cast<size_t>( LayerMoveE::MAIN_OUT )] *= 0.3f;
            float x = r.uniform() * std::accumulate( std::begin( w ), std::end( w ), 0.0f );
            int   move = 0;
            while ( move + 1 < static_cast<int>( LayerMoveE::COUNT ) && ( x -= w[move] ) >= 0.0f ) ++move;
            if ( w[move] <= 0.0f ) continue;
            // (The other counter row than the last time, where there are two.)
            const size_t first =
                others.empty() ? 0 : static_cast<size_t>( r.below( static_cast<int>( others.size() ) ) );
            const size_t second = others.empty() ? 0 : ( first + 1 ) % others.size();
            switch ( static_cast<LayerMoveE>( move ) )
            {
            case LayerMoveE::REST: rest( others[others[first] == last ? second : first], t, t + hold ); break;
            case LayerMoveE::TURNS:
                rest( others[first], t, t + hold );
                rest( others[second], t + hold, t + 2.0 * hold );
                break;
            case LayerMoveE::BASS_OUT: rest( 0, t, t + ( r.uniform() < 0.3f ? hold : Four ) ); break;
            case LayerMoveE::ALONE:
                if ( bass ) rest( 0, t, t + hold );
                for ( const int row : others ) rest( row, t, t + hold );
                break;
            case LayerMoveE::MAIN_OUT: rest( 1, t, t + ( others.empty() ? Four : hold ) ); break;
            default:
                ev.push_back( { t, 1, RackOpE::TRANSPOSE, 12 } );
                ev.push_back( { t + hold, 1, RackOpE::TRANSPOSE, 0 } );
                last = 1;
                break;
            }
        }
    }
}

/**
 * @brief Step 2b, the rack: new patterns in every phase; rows in through the builds, all at the peak, the
 *        counters out in the breakdown, everything out at the bridge or the coda (the bass a third into the coda).
 *        The harmony (Harmony.h, the style guide's 3.x): the chord track, which the bass and every other row follow,
 *        from the first build to the breakdown, drawn anew at the peak in the peak's mode; the transposer only on the
 *        plateau (the lead's section) and at the peak; a parallel change of mode at the peak (Aeolian to Dorian) or in
 *        the breakdown (to Phrygian).
 * @param[in,out] c  the piece
 */
void writeRack( Piece &c )
{
    ParamStore      &p = c.m_p;
    Score           &s = c.m_s;
    const PieceForm &form = c.m_form;
    const int        counters = c.m_counters;
    const int        tr = Rows - 1;
    Rack             rack;
    rack.setup( p, c.m_seedOf( S_RACK ) );
    // The chords' kinds before the first note (29.12.2026): the rows play on the same chords as the pads and the lead.
    c.m_book = drawChordBook( mixSeed( c.m_seedOf( S_PADS ), 0x6b696e64u ), c.m_style );
    rack.setChords( c.m_book );
    // The bed that stands still (29.12.2026, a trial the user agreed to): in some pieces the sequences, the
    // pads and the lead hold the tonic, and only the bass wanders under them, so the same tones become the seventh of one
    // chord and the ninth of the next. The bass takes the degrees the tonic can stand over (underTonic). Its own stream.
    {
        Rng bed;
        bed.seed( mixSeed( c.m_seedOf( S_RACK ), 0x626564u ) );   // "bed"
        c.m_still = bed.uniform() < 0.25f;
        if ( c.m_still ) s.m_rack.push_back( { 0.0, 0, RackOpE::BED, 1 } );
        // (01.01.2027: in half of those the bass stands still as well until the peak, and sets out there: the climax a
        // reviewer hears in a piece of Quaeschning and Schnauss is the bass beginning to move under sequences that stay.)
        c.m_stillLate = c.m_still && bed.uniform() < 0.5f;
        // The other way round, the pedal point (01.01.2027): the bass keeps its figure on the tonic and the chords move
        // over it, as Quaeschning describes it: first the chords, then sixteen steps on one root that do not follow them.
        static const float Pedal[] = { 0.35f, 0.35f, 0.3f, 0.4f, 0.35f };   // Cosmic, Doom, Melodic, Modern, Drift
        c.m_pedal = !c.m_still && bed.uniform() < Pedal[std::clamp( static_cast<int>( c.m_style ), 0, 4 )];
        if ( c.m_pedal ) s.m_rack.push_back( { 0.0, 0, RackOpE::BED, 2 } );
    }
    std::vector<double> &rowFrom = c.m_rowFrom;
    rowFrom.assign( Rows, -1.0 );
    c.m_scale = p.getInt( p.id( ModuleE::COMPOSE, 0, compose::SCALE ) );
    // The harmony's own stream, on the rows' unit: a reroll of the rows draws a new harmony as well.
    Rng harm;
    harm.seed( mixSeed( c.m_seedOf( S_ROWS ), 0x68u ) );
    // Chances of the parallel changes of mode (3.2): brighter at the peak, darker in the breakdown.
    static const float Brighten[] = { 0.35f, 0.0f, 0.5f, 0.3f, 0.2f }, Darken[] = { 0.1f, 0.4f, 0.0f, 0.1f, 0.0f };
    const int          si = std::clamp( static_cast<int>( c.m_style ), 0, 4 );
    // A mode of its own for a later phase, as the parts of a suite have (the style guide's 6.5): another of the
    // minor modes, by the guide's weights (Aeolian 40, Dorian 25, Phrygian 15). It starts at the bridge before
    // the phase, so the phase's rows are drawn in it.
    static const float PhaseMode[] = { 0.4f, 0.5f, 0.35f, 0.3f, 0.3f };
    std::vector<int>   phaseScale( static_cast<size_t>( std::max( 1, c.m_phases ) ), c.m_scale );
    for ( int ph = 1; ph < c.m_phases; ++ph )
    {
        if ( c.m_scale > 2 || harm.uniform() >= PhaseMode[si] ) continue;
        const float w[3] = { c.m_scale == 0 ? 0.0f : 0.40f, c.m_scale == 1 ? 0.0f : 0.25f,
                             c.m_scale == 2 ? 0.0f : 0.15f };
        float       u = harm.uniform() * ( w[0] + w[1] + w[2] );
        int         m = 0;
        while ( m < 2 && ( u -= w[m] ) > 0.0f ) ++m;
        phaseScale[static_cast<size_t>( ph )] = m;
    }
    for ( int ph = 0; ph < c.m_phases; ++ph )
    {
        const Section *entry = form.find( SectionTypeE::ENTRY, ph );
        if ( entry == nullptr ) continue;
        // Everything before this phase is played with the old patterns.
        s.sort();
        rack.run( s, entry->m_beat );
        rack.setGroove( c.m_grooves[static_cast<size_t>( ph )] );
        rack.generate( 0, RowRoleE::BASS );
        for ( int k = 0; k < counters; ++k ) rack.generate( k + 1, k % 2 == 0 ? RowRoleE::COUNTER : RowRoleE::WALK );
        rack.generate( tr, RowRoleE::TRANSPOSER );
        std::vector<RackEvent> ev;
        if ( form.m_phaseKey[static_cast<size_t>( ph )] != 0 || ph > 0 )
        {
            ev.push_back( { entry->m_beat, -1, RackOpE::KEY, form.m_phaseKey[static_cast<size_t>( ph )] } );
            c.m_keys.push_back( { entry->m_beat, form.m_phaseKey[static_cast<size_t>( ph )] } );
        }
        // The order the rows come in (01.01.2027): the bass first and the sequences over it, or the main sequence alone
        // and the bass under it with the first build.
        const double spb = form.m_phaseBpm[static_cast<size_t>( ph )] / 60.0;   // beats in a second
        const bool   mainFirst = counters > 0 && form.m_mainFirst[static_cast<size_t>( ph )];
        const int    opening = mainFirst ? 1 : 0;
        std::vector<int> order = { mainFirst ? 0 : 1 };
        for ( int r = 2; r <= counters; ++r ) order.push_back( r );
        if ( counters == 0 ) order.clear();
        ev.push_back( { entry->m_beat, opening, RackOpE::START, 0 } );
        if ( rowFrom[static_cast<size_t>( opening )] < 0.0 ) rowFrom[static_cast<size_t>( opening )] = entry->m_beat;
        // It comes from afar, the main sequence slower than the bass: it is heard behind the pads first.
        c.m_travels.push_back( { opening, entry->m_beat,
                                 entry->m_beat + std::min( entry->m_length, ( mainFirst ? 75.0 : 45.0 ) * spb ), false } );
        const Section *glow = form.afterglow();
        if ( ph != c.m_phases - 1 ) glow = nullptr;
        size_t started = 0;
        for ( const Section &sec : form.m_sections )
        {
            if ( sec.m_phase != ph ) continue;
            if ( &sec == form.plateau( ph ) )
            {
                ev.push_back( { sec.m_beat, tr, RackOpE::START, 0 } );
            }
            else if ( sec.m_type == SectionTypeE::BUILD )
            {
                if ( started < order.size() )
                {
                    const int r = order[started++];
                    ev.push_back( { sec.m_beat, r, RackOpE::START, 0 } );
                    if ( r > 0 )
                    {
                        // It comes in with rests and fills up, a step every two bars (the style guide's 6.4).
                        ev.push_back( { sec.m_beat, r, RackOpE::THIN, 6 } );
                        for ( int f = 1; f <= 6; ++f )
                            ev.push_back( { sec.m_beat + 8.0 * f, r, RackOpE::FILL, 1 } );
                    }
                    if ( r < 2 )
                        c.m_travels.push_back(
                            { r, sec.m_beat, sec.m_beat + std::min( sec.m_length, 40.0 * spb ), false } );
                    if ( rowFrom[static_cast<size_t>( r )] < 0.0 ) rowFrom[static_cast<size_t>( r )] = sec.m_beat;
                }
            }
            else if ( sec.m_type == SectionTypeE::PEAK )
            {
                if ( form.plateau( ph ) == nullptr ) ev.push_back( { sec.m_beat, tr, RackOpE::START, 0 } );
                for ( ; started < order.size(); ++started )
                {
                    const int r = order[started];
                    ev.push_back( { sec.m_beat, r, RackOpE::START, 0 } );
                    if ( rowFrom[static_cast<size_t>( r )] < 0.0 ) rowFrom[static_cast<size_t>( r )] = sec.m_beat;
                }
            }
            else if ( &sec == glow )
            {
                // The afterglow (01.01.2027): one row after the other leaves, the last ones lose their steps and recede;
                // the main sequence stays longest in most pieces, else the bass.
                Rng out;
                out.seed( mixSeed( c.m_seedOf( S_RACK ), 0x676c6f77u ) );   // "glow"
                const double bars = sec.m_length / BeatsPerBar;
                const auto   at = [&]( double share )
                { return sec.m_beat + std::round( share * bars / 4.0 ) * 4.0 * BeatsPerBar; };
                for ( int r = counters; r >= 2; --r )
                    ev.push_back( { at( 0.35 * ( counters - r ) / std::max( 1, counters - 1 ) ), r, RackOpE::STOP, 0 } );
                ev.push_back( { sec.m_beat, tr, RackOpE::STOP, 0 } );
                const int    last = counters > 0 && out.uniform() < 0.6f ? 1 : 0, before = 1 - last;
                // (With two rows in all the first of them goes at once.)
                const double u = out.uniform();
                const double first = counters > 1 ? at( 0.4 + 0.15 * u ) : sec.m_beat,
                             gone = ( counters > 1 ? 0.85 : 0.55 ) + 0.15 * out.uniform(), end = at( gone );
                if ( counters > 0 )
                {
                    if ( counters > 1 ) c.m_travels.push_back( { before, at( 0.15 ), first, true } );
                    ev.push_back( { first, before, RackOpE::STOP, 0 } );
                }
                c.m_travels.push_back( { last, at( 0.3 ), end, true } );
                for ( int k = 1; k <= 5; ++k )
                    ev.push_back( { at( 0.25 + ( gone - 0.3 ) * k / 5.0 ), last, RackOpE::THIN, 1 } );
                ev.push_back( { end, last, RackOpE::STOP, 0 } );
            }
            else if ( sec.m_type == SectionTypeE::BREAKDOWN )
            {
                for ( int k = 0; k < counters; ++k ) ev.push_back( { sec.m_beat, k + 1, RackOpE::STOP, 0 } );
                ev.push_back( { sec.m_beat, tr, RackOpE::STOP, 0 } );
            }
        }
        // The end of the phase: the next bridge, or the coda.
        const Section *bridge = form.find( SectionTypeE::BRIDGE, ph + 1 );
        const Section *coda = form.find( SectionTypeE::CODA, ph );
        const double end = bridge != nullptr ? bridge->m_beat : ( coda != nullptr ? coda->m_beat : form.m_lengthBeats );
        // The harmony of the phase.
        const Section *build0 = form.find( SectionTypeE::BUILD, ph );
        const Section *peak = form.find( SectionTypeE::PEAK, ph );
        const Section *breakdown = form.find( SectionTypeE::BREAKDOWN, ph );
        const double   chordsEnd = breakdown != nullptr ? breakdown->m_beat : end;
        const int      base = phaseScale[static_cast<size_t>( ph )];
        const int      next = ph + 1 < c.m_phases ? phaseScale[static_cast<size_t>( ph + 1 )] : base;
        int            peakScale = base;
        if ( peak != nullptr && base == 0 && harm.uniform() < Brighten[si] )
        {
            peakScale = 1;
            ev.push_back( { peak->m_beat, -1, RackOpE::SCALE, 1 } );
            ev.push_back( { chordsEnd, -1, RackOpE::SCALE, base } );
        }
        bool darkened = false;
        if ( breakdown != nullptr && ( base == 0 || base == 1 ) && harm.uniform() < Darken[si] )
        {
            ev.push_back( { breakdown->m_beat, -1, RackOpE::SCALE, 2 } );
            darkened = true;
        }
        // At the phase's end: back from the breakdown's darkening, or on into the next phase's mode.
        if ( darkened || next != base ) ev.push_back( { end, -1, RackOpE::SCALE, next } );
        // The sequencing of the phase (the style guide's 4.3): ratchets on the plateau and at the peak, the pulse of
        // an eighths row doubled at the peak, the bass losing steps in the breakdown. Their own draws, after the harmony's.
        static const float Ratchets[] = { 0.6f, 0.3f, 0.8f, 0.7f, 0.2f }, Double[] = { 0.5f, 0.3f, 0.6f, 0.5f, 0.0f };
        const Section     *plateau = form.plateau( ph );
        const int          lead = counters > 0 ? 1 : 0;   // the main sequence: the first counter row, else the bass
        if ( harm.uniform() < Ratchets[si] )
        {
            if ( plateau != nullptr ) ev.push_back( { plateau->m_beat, lead, RackOpE::RATCHET, 1 } );
            if ( peak != nullptr )
            {
                ev.push_back( { peak->m_beat, lead, RackOpE::RATCHET, 2 } );
                ev.push_back( { peak->m_beat, 0, RackOpE::RATCHET, 1 } );
            }
            ev.push_back( { chordsEnd, lead, RackOpE::RATCHET, 0 } );
            ev.push_back( { chordsEnd, 0, RackOpE::RATCHET, 0 } );
        }
        if ( peak != nullptr && counters >= 2 && harm.uniform() < Double[si] )
        {
            // Row 2 runs in eighths (setUpRows): sixteenths from the peak to the breakdown.
            ev.push_back( { peak->m_beat, 2, RackOpE::DIVISION, static_cast<int>( RowDivisionE::SIXTEENTH ) } );
            ev.push_back( { chordsEnd, 2, RackOpE::DIVISION, static_cast<int>( RowDivisionE::EIGHTH ) } );
            c.m_doubled.push_back( { peak->m_beat, chordsEnd } );
        }
        if ( breakdown != nullptr && glow == nullptr )
            for ( double b = breakdown->m_beat + 2 * BeatsPerBar; b < breakdown->m_beat + breakdown->m_length;
                  b += 4 * BeatsPerBar )
                ev.push_back( { b, 0, RackOpE::THIN, 1 } );
        // Whether row r plays at beat b in this phase, by the events written so far.
        auto running = [&]( int r, double b )
        {
            double on = -1.0;
            for ( const RackEvent &e : ev )
                if ( e.m_row == r && e.m_op == RackOpE::START && e.m_beat <= b ) on = std::max( on, e.m_beat );
            if ( on < 0.0 ) return false;
            for ( const RackEvent &e : ev )
                if ( e.m_row == r && e.m_op == RackOpE::STOP && e.m_beat > on && e.m_beat <= b ) return false;
            return true;
        };
        // The conversation (29.12.2026): the two upper rows take turns of two bars, each into its own echo, up to the
        // peak, where they play together; where the second one waits for the peak the first leaves its two bars to the
        // lead and the tapes. In transcribed pieces of Jarre's and Vangelis' time two parts take turns in 8 % of the
        // passages and every ninth piece has a sequence that leaves whole bars free again and again; here it was 2 % and
        // none. Its own stream.
        if ( counters >= 2 )
        {
            static const float Talk[] = { 0.3f, 0.15f, 0.35f, 0.3f, 0.15f };   // Cosmic, Doom, Melodic, Modern, Drift
            Rng                turn;
            turn.seed( mixSeed( c.m_seedOf( S_ROWS ), 0x7475726Eu + static_cast<uint64_t>( ph ) ) );   // "turn"
            const auto startOf = [&ev]( int r )
            {
                for ( const RackEvent &e : ev )
                    if ( e.m_row == r && e.m_op == RackOpE::START ) return e.m_beat;
                return -1.0;
            };
            const double to = peak != nullptr ? peak->m_beat : chordsEnd;
            const double second = startOf( 2 ), third = counters >= 3 ? startOf( 3 ) : -1.0;
            const bool   both = third >= 0.0 && third <= to - 8.0 * BeatsPerBar;
            // (Alone it comes in with rests and fills up first.)
            const double at = both ? third : second + 12.0 * BeatsPerBar;
            if ( turn.uniform() < Talk[si] && second >= 0.0 && at <= to - 8.0 * BeatsPerBar )
                for ( int r = 2; r <= ( both ? 3 : 2 ); ++r )
                {
                    ev.push_back( { at, r, RackOpE::TURN, r - 1 } );
                    ev.push_back( { to, r, RackOpE::TURN, 0 } );
                }
        }
        // The layer moves of the long sections, before the variations: those leave a silent row alone.
        if ( build0 != nullptr ) planLayerMoves( c, ev, ph, build0->m_beat, chordsEnd, running );
        // The variations (the style guide's 4.3: no sequence runs more than sixteen bars unchanged): every 8 to 16
        // bars one planned event -- a step gated, a step an octave off, the row a step or two shorter for four or
        // eight bars (skip), its direction turned for as long, or the row back to its theme -- on the main sequence
        // mostly, now and then on another counter row or the bass. Their own stream on the rack's unit.
        {
            Rng var;
            var.seed( mixSeed( c.m_seedOf( S_RACK ), 0x766172u + static_cast<uint64_t>( ph ) ) );
            int          changes[Rows] = {};
            const double from = ( build0 != nullptr ? build0->m_beat : entry->m_beat ) + 4.0 * BeatsPerBar;
            for ( double t = from; t < chordsEnd - 4.0 * BeatsPerBar; )
            {
                const float u = var.uniform();
                int         target = u < 0.6f ? lead : ( u < 0.9f && counters > 1 ? 2 + var.below( counters - 1 ) : 0 );
                if ( !running( target, t ) ) target = running( lead, t ) ? lead : 0;
                if ( running( target, t ) )
                {
                    const int len = std::clamp( static_cast<int>( p.get( p.id( ModuleE::ROW, target, row::LENGTH ) ) ),
                                                1, MaxSteps );
                    const double hold = ( var.uniform() < 0.5f ? 4.0 : 8.0 ) * BeatsPerBar;
                    const bool   bass = target == 0, room = t + hold < chordsEnd - 1e-9;
                    const float  w[5] = { 3.0f, 2.0f, bass || !room || len < 4 ? 0.0f : 1.5f,
                                          bass || !room ? 0.0f : 1.0f, changes[target] >= 2 ? 1.5f : 0.0f };
                    float        x = var.uniform() * ( w[0] + w[1] + w[2] + w[3] + w[4] );
                    int          k = 0;
                    while ( k < 4 && ( x -= w[k] ) > 0.0f ) ++k;
                    if ( w[k] <= 0.0f ) k = 0;
                    switch ( k )
                    {
                    case 0:
                        ev.push_back( { t, target, RackOpE::GATE, 1 } );
                        ++changes[target];
                        break;
                    case 1:
                        ev.push_back( { t, target, RackOpE::OCTAVE_STEP, 1 } );
                        ++changes[target];
                        break;
                    case 2:
                        ev.push_back( { t, target, RackOpE::SET_LENGTH, len - 1 - ( len >= 8 ? var.below( 2 ) : 0 ) } );
                        ev.push_back( { t + hold, target, RackOpE::SET_LENGTH, len } );
                        break;
                    case 3:
                        ev.push_back( { t, target, RackOpE::DIRECTION,
                                        static_cast<int>( var.uniform() < 0.5f ? RowDirectionE::BACKWARD
                                                                               : RowDirectionE::PENDULUM ) } );
                        ev.push_back(
                            { t + hold, target, RackOpE::DIRECTION, static_cast<int>( RowDirectionE::FORWARD ) } );
                        break;
                    default:
                        ev.push_back( { t, target, RackOpE::THEME, 0 } );
                        changes[target] = 0;
                        break;
                    }
                }
                static const double Gap[4] = { 8.0, 8.0, 12.0, 16.0 };
                t += Gap[var.below( 4 )] * BeatsPerBar;
            }
        }
        // A break before the peak (the style guide's 6.4): the rows stop for two or four bars -- the echoes' tails,
        // the pads and the lead go on, the drums stop too -- and all come back together on the peak's downbeat.
        if ( peak != nullptr )
        {
            static const float Break[] = { 0.4f, 0.3f, 0.6f, 0.6f, 0.2f };   // Cosmic, Doom, Melodic, Modern, Drift
            Rng                br;
            br.seed( mixSeed( c.m_seedOf( S_RACK ), 0x62726bu + static_cast<uint64_t>( ph ) ) );
            if ( br.uniform() < Break[si] )
            {
                const double b0 = peak->m_beat - ( br.uniform() < 0.6f ? 2.0 : 4.0 ) * BeatsPerBar;
                if ( b0 >= ( build0 != nullptr ? build0->m_beat : entry->m_beat ) + 8.0 * BeatsPerBar )
                {
                    bool any = false;
                    for ( int r = 0; r <= counters; ++r )
                    {
                        if ( !running( r, b0 - 1e-6 ) ) continue;
                        ev.push_back( { b0, r, RackOpE::STOP, 0 } );
                        ev.push_back( { peak->m_beat, r, RackOpE::START, 0 } );
                        any = true;
                    }
                    if ( any ) c.m_breaks.push_back( { b0, peak->m_beat } );
                }
            }
        }
        auto chordsOn = [&]( const std::vector<std::pair<double, int>> &track, int scale )
        {
            for ( const auto &ch : track )
            {
                // The bass's own chord: the tonic's under a pedal point, one the tonic can stand over under a bed that
                // stands still. (The row's op names the chord the others go with, Rack::fitted.)
                const bool pedal = c.m_pedal && overTonic( scale, ch.second, c.m_book.of( scale, ch.second ) );
                const int  degree = c.m_still ? underTonic( scale, ch.second, c.m_book.of( scale, 0 ) )
                                              : ( pedal ? 0 : ch.second );
                ev.push_back( { ch.first, 0, RackOpE::CHORD, bassDegree( scale, pedal ? ch.second : degree ) } );
                c.m_ground.push_back( { ch.first, degree } );
                if ( !c.m_still ) c.m_chords.push_back( ch );
            }
        };
        auto chordSpan = [&]( double b0, double b1, int scale )
        {
            std::vector<std::pair<double, int>> track;
            if ( b1 > b0 ) track = drawChordTrack( c.m_style, scale, b0, b1, harm );
            chordsOn( track, scale );
            return track;
        };
        if ( build0 != nullptr )
        {
            const double to = peak != nullptr ? std::min( peak->m_beat, chordsEnd ) : chordsEnd;
            auto         track = drawChordTrack( c.m_style, base, build0->m_beat, to, harm );
            if ( c.m_stillLate && peak != nullptr ) track.assign( 1, { build0->m_beat, 0 } );
            // Said once more from @p from on, quick ones at half their pace.
            const auto saidAgain = [&]( double from, double until )
            {
                const double by = track.size() > 1 && track[1].first - track[0].first < 8.0 * BeatsPerBar - 1e-6 ? 2.0 : 1.0;
                std::vector<std::pair<double, int>> out;
                for ( const auto &ch : track )
                {
                    const double b = from + by * ( ch.first - track[0].first );
                    if ( b < until - 4.0 * BeatsPerBar ) out.push_back( { b, ch.second } );
                }
                return out;
            };
            // First the chords, then the sequence on one root under them, as Quaeschning makes a piece (01.01.2027): in an
            // atmosphere of some length the builds' chords go by already, and the sequence enters on the tonic.
            const Section &atmo = form.m_sections.front();
            if ( ph == 0 && atmo.m_type == SectionTypeE::ATMO && atmo.m_length >= 20.0 * BeatsPerBar &&
                 c.m_prof.m_introBars == 0 && !c.m_still && track.size() > 1 )
            {
                const double from = atmo.m_beat + std::round( 0.25 * atmo.m_length / BeatsPerBar / 4.0 ) * 4.0 * BeatsPerBar;
                chordsOn( saidAgain( from, entry->m_beat ), base );
                ev.push_back( { entry->m_beat, 0, RackOpE::CHORD, 0 } );
                c.m_ground.push_back( { entry->m_beat, 0 } );
                c.m_chords.push_back( { entry->m_beat, 0 } );
            }
            chordsOn( track, base );
            if ( peak != nullptr ) chordSpan( peak->m_beat, chordsEnd, peakScale );
            ev.push_back( { chordsEnd, 0, RackOpE::CHORD, 0 } );
            c.m_ground.push_back( { chordsEnd, 0 } );
            c.m_chords.push_back( { chordsEnd, 0 } );
            if ( glow != nullptr && !darkened && track.size() > 1 )
            {
                // In the afterglow the builds' chords go by once more: what the piece began with is what it ends with.
                chordsOn( saidAgain( chordsEnd, end ), base );
                ev.push_back( { end, 0, RackOpE::CHORD, 0 } );
                c.m_ground.push_back( { end, 0 } );
                c.m_chords.push_back( { end, 0 } );
            }
        }
        // A DJ outro (a night set's piece): the rows play on, whole, for the next piece to come in over them -- the
        // counter rows until its bass comes in, the main sequence and the bass to the end.
        const bool   outro = bridge == nullptr && c.m_prof.m_djOutro;
        const double codaBars = coda != nullptr ? std::floor( coda->m_length / BeatsPerBar ) : 0.0;
        const double handover =
            end + ( c.m_prof.m_bassHandover > 0 ? std::min<double>( c.m_prof.m_bassHandover, codaBars )
                                                : std::floor( codaBars / 2.0 ) ) *
                      BeatsPerBar;
        for ( int k = 0; k < counters; ++k )
            ev.push_back( { outro ? ( k == 0 ? form.m_lengthBeats : handover ) : end, k + 1, RackOpE::STOP, 0 } );
        ev.push_back( { end, tr, RackOpE::STOP, 0 } );
        // In the coda the bass row plays on for a third of it, then leaves the atmosphere alone.
        const double bassEnd =
            outro             ? form.m_lengthBeats
            : glow != nullptr ? end
            : bridge != nullptr
                ? end
                : end + std::floor( ( coda != nullptr ? coda->m_length : 0.0 ) / 3.0 / BeatsPerBar ) * BeatsPerBar;
        ev.push_back( { bassEnd, 0, RackOpE::STOP, 0 } );
        // In the coda the bass loses a step every two bars before it stops (the style guide's 4.7).
        if ( bridge == nullptr && !outro )
            for ( double b = end + 2 * BeatsPerBar; b < bassEnd; b += 2 * BeatsPerBar )
                ev.push_back( { b, 0, RackOpE::THIN, 1 } );
        s.m_rack.insert( s.m_rack.end(), ev.begin(), ev.end() );
    }
    s.sort();
    rack.run( s, form.m_lengthBeats );
    s.m_rootShifts = rack.shifts();
    s.m_scaleShifts = rack.scales();
    s.m_chordShifts = rack.chords();
    if ( c.m_pedal )
    {
        // Under a pedal point the bass's own chords, which the kick and the toms go with: the tonic, mostly.
        s.m_chordShifts.assign( 1, { 0.0, 0 } );
        for ( const auto &g : c.m_ground )
        {
            const int degree = bassDegree( rootShiftAt( s.m_scaleShifts, g.first ), g.second );
            if ( s.m_chordShifts.back().second != degree ) s.m_chordShifts.push_back( { g.first, degree } );
        }
    }
    else if ( const Section *entry = form.find( SectionTypeE::ENTRY, 0 ); entry != nullptr && entry->m_beat > 0.0 )
    {
        // The rack tells its chords from its first row on; before it the atmosphere has its own (01.01.2027), which the
        // drone goes with and the grains ring on.
        std::vector<std::pair<double, int>> own = { { 0.0, 0 } };
        for ( const auto &g : c.m_ground )
            if ( g.first < entry->m_beat - 1e-6 )
                own.push_back( { g.first, bassDegree( rootShiftAt( s.m_scaleShifts, g.first ), g.second ) } );
        if ( own.size() > 1 )
        {
            own.push_back( { entry->m_beat, rootShiftAt( s.m_chordShifts, entry->m_beat ) } );
            for ( const auto &e : s.m_chordShifts )
                if ( e.first > entry->m_beat + 1e-6 ) own.push_back( e );
            s.m_chordShifts = own;
        }
    }
    // The rows' shapes for a display, as the rack read them (Rack::setup).
    for ( int r = 0; r < Rows; ++r )
    {
        const int length = std::clamp( static_cast<int>( p.get( p.id( ModuleE::ROW, r, row::LENGTH ) ) ), 1, MaxSteps );
        const double div = rowDivisionBeats(
            static_cast<RowDivisionE>( static_cast<int>( p.get( p.id( ModuleE::ROW, r, row::DIVISION ) ) ) ) );
        const bool transposer =
            static_cast<int>( p.get( p.id( ModuleE::ROW, r, row::MODE ) ) ) == static_cast<int>( RowModeE::TRANSPOSER );
        s.m_rowShapes.push_back( { 0.0, r, length, div, transposer } );
    }
    // Row 2's doubled pulse, for the displays.
    const int length2 = std::clamp( static_cast<int>( p.get( p.id( ModuleE::ROW, 2, row::LENGTH ) ) ), 1, MaxSteps );
    for ( const auto &d : c.m_doubled )
    {
        s.m_rowShapes.push_back( { d.first, 2, length2, rowDivisionBeats( RowDivisionE::SIXTEENTH ), false } );
        s.m_rowShapes.push_back( { d.second, 2, length2, rowDivisionBeats( RowDivisionE::EIGHTH ), false } );
    }
}

/**
 * @brief A plane's span with rests in it (25.12.2026): where it would stand longer than the style lets the same layers
 *        play, it falls silent for eight or sixteen bars and comes back, and what lay under it is heard.
 * @param[in]     b0     the span's start, in beats
 * @param[in]     b1     its end
 * @param[in]     still  how long a layer may stand, in bars
 * @param[in,out] r      the random stream
 * @return the spans it plays
 */
std::vector<std::pair<double, double>> breathing( double b0, double b1, float still, Rng &r )
{
    constexpr double                       Eight = 8.0 * BeatsPerBar;
    std::vector<std::pair<double, double>> out;
    double                                 at = b0;
    for ( ;; )
    {
        const double plays = std::max( 2.0f, std::round( still * ( 0.7f + 0.5f * r.uniform() ) / 8.0f ) ) * Eight;
        const double rests = ( r.uniform() < 0.6f ? 1.0 : 2.0 ) * Eight;
        if ( still <= 0.0f || at + plays + rests > b1 - 2.0 * Eight )
        {
            out.push_back( { at, b1 } );
            return out;
        }
        out.push_back( { at, at + plays } );
        at += plays + rests;
    }
}

/**
 * @brief Step 3, what follows the rack's roots: the drone throughout, the tape keys from the second build
 *        to the end of the peak and in the bridges, the string machine at the peak and in the breakdown,
 *        the lead in its section and at the peak, the drums from the second build -- each with the
 *        profile's chance.
 * @param[in,out] c  the piece
 */
void writeLayers( Piece &c )
{
    Score              &s = c.m_s;
    const PieceForm    &form = c.m_form;
    const StyleProfile &prof = c.m_prof;
    Rng                 layers = c.stream( S_LAYERS );
    const bool          tapeOn = layers.uniform() < prof.m_tapeChance;
    const bool          stringsOn = layers.uniform() < prof.m_stringsChance;
    c.m_bleepsOn = layers.uniform() < prof.m_bleepChance;
    const bool drumsOn = layers.uniform() < prof.m_drumsChance;   // drawn last, so the draws above stay as they were
    const Section *coda = form.find( SectionTypeE::CODA, c.m_phases - 1 );
    c.m_kinds = planChordKinds( c.m_scale, s.m_rootShifts, c.m_chords, s.m_scaleShifts, c.m_book );
    s.m_kindShifts = c.m_kinds;
    s.m_harmonyShifts = { { 0.0, 0 } };
    s.m_harmonyShifts.insert( s.m_harmonyShifts.end(), c.m_chords.begin(), c.m_chords.end() );
    // The drone goes with the bass, over whose degrees it finds plain triads under a bed that stands still.
    auto under = planChordKinds( c.m_scale, s.m_rootShifts, c.m_ground, s.m_scaleShifts, c.m_book );
    for ( auto &k : under )
        if ( c.m_still ? rootShiftAt( c.m_ground, k.first ) != 0
                       : rootShiftAt( c.m_ground, k.first ) != rootShiftAt( s.m_harmonyShifts, k.first ) )
            k.second = static_cast<int>( ChordKindE::TRIAD );
    c.m_keys = droneRoots( c.m_keys, s.m_rootShifts, c.m_ground, s.m_scaleShifts, under, c.m_scale, &s.m_harmonyShifts,
                           &c.m_kinds );
    writeDrone( s, c.m_key, 0.0, coda != nullptr ? coda->m_beat + coda->m_length * 0.8 : form.m_lengthBeats,
                &c.m_keys );

    Rng     pads = c.stream( S_PADS );
    PadPlan pp;
    pp.m_keyRoot = c.m_key;
    pp.m_scale = c.m_scale;
    pp.m_shifts = s.m_rootShifts;
    pp.m_chords = c.m_chords;
    pp.m_scales = s.m_scaleShifts;
    pp.m_drone = c.m_keys;   // the chords mind the drone (Pads.h)
    pp.m_kinds = c.m_kinds;
    PadPlan sp = pp;
    sp.m_part = PartE::STRINGS;
    sp.m_low = StringsLow;
    sp.m_high = StringsHigh;
    sp.m_restrikeSeconds = 1e6;
    sp.m_choir = false;
    Rng      leadRng = c.stream( S_LEAD );
    LeadPlan lp;
    lp.m_keyRoot = c.m_key;
    lp.m_scale = c.m_scale;
    lp.m_shifts = s.m_rootShifts;
    lp.m_scales = s.m_scaleShifts;
    lp.m_chords = c.m_chords;
    lp.m_kinds = c.m_kinds;
    c.m_theme = drawTheme( c.m_scale, prof.m_leadIntensity, leadRng );
    lp.m_theme = &c.m_theme;
    c.m_lead = lp;
    // In a long atmosphere the tape keys come before the sequence does, and stay while it enters (01.01.2027): pads, then a
    // choir or a Mellotron, then the sequence is the order the reviews of the school tell.
    if ( const Section &atmo = form.m_sections.front();
         tapeOn && atmo.m_type == SectionTypeE::ATMO && atmo.m_length >= 32.0 * BeatsPerBar && prof.m_introBars == 0 )
    {
        const Section *entry = form.find( SectionTypeE::ENTRY, 0 );
        writeChords( s, pp, atmo.m_beat + std::round( 0.55 * atmo.m_length / BeatsPerBar / 4.0 ) * 4.0 * BeatsPerBar,
                     entry != nullptr ? entry->m_beat + entry->m_length : atmo.m_beat + atmo.m_length, pads );
    }
    for ( int ph = 0; ph < c.m_phases; ++ph )
    {
        const Section *peak = form.find( SectionTypeE::PEAK, ph );
        const Section *breakdown = form.find( SectionTypeE::BREAKDOWN, ph );
        const Section *lead = form.find( SectionTypeE::LEAD, ph );
        // The tape keys from the second build (or the only one) to the end of the peak.
        const Section *b1 = nullptr;
        for ( const Section &sec : form.m_sections )
            if ( sec.m_phase == ph && sec.m_type == SectionTypeE::BUILD && ( b1 == nullptr || sec.m_index == 1 ) )
                b1 = &sec;
        // (With rests on the way to the peak; there they stay to its end.)
        if ( tapeOn && b1 != nullptr && peak != nullptr )
        {
            Rng rests;
            rests.seed( mixSeed( c.m_seedOf( S_PADS ), 0x72657374u + static_cast<uint64_t>( ph ) ) );
            std::vector<std::pair<double, double>> spans =
                breathing( b1->m_beat, peak->m_beat, prof.m_stillBars, rests );
            spans.back().second = peak->m_beat + peak->m_length;
            for ( const auto &span : spans ) writeChords( s, pp, span.first, span.second, pads );
        }
        if ( stringsOn && peak != nullptr )
        {
            writeChords( s, sp, peak->m_beat,
                         breakdown != nullptr ? breakdown->m_beat + breakdown->m_length : peak->m_beat + peak->m_length,
                         pads );
            if ( c.m_stringsFrom < 0.0 ) c.m_stringsFrom = peak->m_beat;
        }
        // (In the afterglow the tape keys where the piece has no strings.)
        else if ( tapeOn && breakdown != nullptr && breakdown == form.afterglow() )
            writeChords( s, pp, breakdown->m_beat, breakdown->m_beat + breakdown->m_length, pads );
        if ( lead != nullptr )
        {
            // One solo with an arc over its section and the peak (29.12.2026). Before it, once every row stands, the
            // last build has a hint of the tune, or the solo sets out there already, calm; a breakdown remembers it.
            Rng arc;
            arc.seed( mixSeed( c.m_seedOf( S_LEAD ), 0x617263u + static_cast<uint64_t>( ph ) ) );
            const float    early = arc.uniform();
            const Section *build = nullptr;
            for ( const Section &sec : form.m_sections )
                if ( sec.m_phase == ph && sec.m_type == SectionTypeE::BUILD && sec.m_beat < lead->m_beat ) build = &sec;
            if ( form.plateau( ph ) == nullptr ) build = nullptr;   // (an early lead comes unannounced)
            lp.m_intensity = prof.m_leadIntensity;
            lp.m_lift = false;
            double first = lead->m_beat;
            if ( build != nullptr && build->m_length >= 16.0 * BeatsPerBar && early < 0.8f )
            {
                constexpr double Four = 4.0 * BeatsPerBar;
                const double     mid = build->m_beat + std::round( 0.5 * build->m_length / Four ) * Four;
                lp.m_arcFrom = 0.0f;
                lp.m_arcTo = 0.15f;
                if ( early < 0.35f )
                    writeLead( s, lp, mid, lead->m_beat, arc );
                else
                    writeStatement( s, lp, mid, lead->m_beat - 2.0 * BeatsPerBar, arc );
                first = mid;
            }
            lp.m_arcFrom = 0.15f;
            lp.m_arcTo = 0.6f;
            writeLead( s, lp, lead->m_beat, lead->m_beat + lead->m_length, leadRng );
            if ( c.m_firstLead < 0.0 ) c.m_firstLead = first;
            if ( peak != nullptr )
            {
                lp.m_intensity = std::min( 1.0f, prof.m_leadIntensity + 0.25f );
                lp.m_lift = true;
                lp.m_arcFrom = 0.6f;
                lp.m_arcTo = 1.0f;
                writeLead( s, lp, peak->m_beat, peak->m_beat + peak->m_length, leadRng );
            }
            if ( breakdown != nullptr && arc.uniform() < 0.5f )
            {
                const double third = std::floor( breakdown->m_length / 3.0 / BeatsPerBar ) * BeatsPerBar;
                writeStatement( s, lp, breakdown->m_beat + third, breakdown->m_beat + breakdown->m_length, arc );
            }
        }
        const Section *bridge = form.find( SectionTypeE::BRIDGE, ph + 1 );
        if ( tapeOn && bridge != nullptr )
            writeChords( s, pp, bridge->m_beat, bridge->m_beat + bridge->m_length, pads );
        // The drums come late: from the second build (where there is only one, or in the styles that seldom have them,
        // from the lead's section) to the end of the peak, and never before a quarter of the piece or after 90 % (the
        // style guide's 5.3: the kick not before the sequence, gone before the end). 29.12.2026: it was 30 %, and in a
        // phase with one build, every third, the drums had the peak alone.
        double kitFrom = -1.0;
        if ( drumsOn && peak != nullptr )
        {
            const Section *second = nullptr;
            for ( const Section &sec : form.m_sections )
                if ( sec.m_phase == ph && sec.m_type == SectionTypeE::BUILD && sec.m_index == 1 ) second = &sec;
            const bool seldom = c.m_style != StyleE::MELODIC && c.m_style != StyleE::MODERN;
            if ( lead != nullptr && ( second == nullptr || seldom ) ) second = lead;
            const double d0 = std::max( second != nullptr ? second->m_beat : peak->m_beat,
                                        std::ceil( 0.25 * form.m_lengthBeats / BeatsPerBar ) * BeatsPerBar );
            const double d1 = std::min( peak->m_beat + peak->m_length,
                                        std::floor( 0.9 * form.m_lengthBeats / BeatsPerBar ) * BeatsPerBar );
            if ( d1 - d0 >= 8 * BeatsPerBar )
            {
                writeDrums( s, c.m_style, d0, d1,
                            drawDrumLoop( c.m_style, mixSeed( c.m_seedOf( S_LAYERS ), 0x4C4F4F50ull ),   // "LOOP"
                                          c.m_grooves[static_cast<size_t>( ph )] ),
                            c.m_grooves[static_cast<size_t>( ph )] );
                kitFrom = d0;
            }
        }
        // The pulse under the sequence, to the kit or the breakdown; its own stream, so the layers' draws stay as they
        // were. 29.12.2026: in Cosmic, Melodic and Modern from four bars after the second row on, the heartbeat that says
        // where the bar begins under rows of unequal lengths -- in 178 transcribed pieces of Jarre's and Vangelis' time the
        // drums come in after 3 % of the piece (three quarters of them before 10), here Cosmic's came after 38. The dark
        // styles keep it late: from the second build (or the first), not before a fifth of the piece.
        {
            static const float Pulse[] = { 0.75f, 0.35f, 0.8f, 0.7f, 0.3f };   // Cosmic, Doom, Melodic, Modern, Drift
            Rng                pr;
            pr.seed( mixSeed( c.m_seedOf( S_LAYERS ), 0x7075u + static_cast<uint64_t>( ph ) ) );
            const Section *from = nullptr;
            const bool     early =
                c.m_style == StyleE::COSMIC || c.m_style == StyleE::MELODIC || c.m_style == StyleE::MODERN;
            for ( const Section &sec : form.m_sections )
                if ( sec.m_phase == ph && sec.m_type == SectionTypeE::BUILD &&
                     ( from == nullptr || ( sec.m_index == 1 && !early ) ) )
                    from = &sec;
            // (01.01.2027: a style without drums -- Drums at 0 on the Style page, an album's quiet piece -- has no pulse
            // either.)
            if ( from != nullptr && peak != nullptr && prof.m_drumsChance > 0.0f &&
                 pr.uniform() < Pulse[std::clamp( static_cast<int>( c.m_style ), 0, 4 )] )
            {
                double p0 = std::max( from->m_beat, std::ceil( 0.2 * form.m_lengthBeats / BeatsPerBar ) * BeatsPerBar );
                if ( early )
                {
                    const double bed = c.m_rowFrom.size() > 1 && c.m_rowFrom[1] >= 0.0
                                           ? std::max( c.m_rowFrom[0], c.m_rowFrom[1] )
                                           : from->m_beat;
                    p0 = ph == 0 ? std::ceil( bed / BeatsPerBar + 4.0 ) * BeatsPerBar : from->m_beat;
                }
                const double p1 = kitFrom >= 0.0
                                      ? kitFrom
                                      : ( breakdown != nullptr ? breakdown->m_beat : peak->m_beat + peak->m_length );
                if ( p1 - p0 >= 8 * BeatsPerBar )
                    writePulse( s, c.m_style, p0,
                                std::min( p1, std::floor( 0.9 * form.m_lengthBeats / BeatsPerBar ) * BeatsPerBar ), pr,
                                c.m_grooves[static_cast<size_t>( ph )] );
            }
        }
    }
    // The end on the open fifth (the style guide's 3.3, Phaedra's close): the strings, or else the tape keys,
    // hold the centre and its fifth over the fading drone of the coda.
    if ( coda != nullptr && ( stringsOn || tapeOn ) )
    {
        PadPlan fifth = stringsOn ? sp : pp;
        fifth.m_openFifth = true;
        writeChords( s, fifth, coda->m_beat + coda->m_length * 0.15, coda->m_beat + coda->m_length * 0.85, pads );
    }
    // The granular cloud: the layers' last draw, so every draw above stays as it was.
    c.m_grainsOn = layers.uniform() < prof.m_grainChance;
    // The pad synth (25.09.2026, the style guide's 7.1: the polysynth plane of Stürtzer's, Quaeschning's and Redshift's
    // pads): in the atmosphere under the drone, from the first build to where the tape keys come in (or the peak), in
    // the breakdowns and the bridges -- wherever fewer than two other planes play (the production guide: never more
    // than two pads at once), over the strings where they play (27.12.2026). Its chance by style; its own streams, so
    // every draw above stays as it was.
    {
        static const float Poly[] = { 0.6f, 0.45f, 0.55f, 0.7f, 0.8f };   // Cosmic, Doom, Melodic, Modern, Drift
        const int          si = std::clamp( static_cast<int>( c.m_style ), 0, 4 );
        Rng                on;
        on.seed( mixSeed( c.m_seedOf( S_LAYERS ), 0x706f6c79u ) );
        if ( on.uniform() < Poly[si] )
        {
            Rng voicing;
            voicing.seed( mixSeed( c.m_seedOf( S_PADS ), 0x706f6c79u ) );
            PadPlan pl = pp;
            pl.m_part = PartE::PAD;
            pl.m_restrikeSeconds = 1e6;
            pl.m_choir = false;
            auto span = [&]( double b0, double b1 )
            {
                if ( b1 - b0 < 8.0 * BeatsPerBar ) return;
                bool tape = false, strings = false;
                for ( const NoteEvent &n : s.m_notes )
                {
                    if ( n.m_beat >= b1 || n.m_beat + n.m_length <= b0 ) continue;
                    tape = tape || n.m_part == PartE::TAPE_KEYS;
                    strings = strings || n.m_part == PartE::STRINGS;
                }
                if ( tape && strings ) return;
                pl.m_low = 48;
                pl.m_high = 70;
                for ( const auto &part : breathing( b0, b1, prof.m_stillBars, on ) )
                    writeChords( s, pl, part.first, part.second, voicing );
                if ( c.m_polyFrom < 0.0 ) c.m_polyFrom = b0;
            };
            const Section &atmo = form.m_sections.front();
            if ( atmo.m_type == SectionTypeE::ATMO )
                span( atmo.m_beat + std::floor( 0.25 * atmo.m_length / BeatsPerBar ) * BeatsPerBar,
                      atmo.m_beat + atmo.m_length );
            for ( int ph = 0; ph < c.m_phases; ++ph )
            {
                const Section *build0 = form.find( SectionTypeE::BUILD, ph );
                const Section *peak = form.find( SectionTypeE::PEAK, ph );
                const Section *breakdown = form.find( SectionTypeE::BREAKDOWN, ph );
                const Section *bridge = form.find( SectionTypeE::BRIDGE, ph + 1 );
                if ( build0 != nullptr )
                {
                    const Section *b1 = nullptr;
                    for ( const Section &sec : form.m_sections )
                        if ( sec.m_phase == ph && sec.m_type == SectionTypeE::BUILD && sec.m_index == 1 ) b1 = &sec;
                    const double end = tapeOn && b1 != nullptr
                                           ? b1->m_beat
                                           : ( peak != nullptr ? peak->m_beat : build0->m_beat + build0->m_length );
                    span( build0->m_beat, end );
                }
                if ( breakdown != nullptr ) span( breakdown->m_beat, breakdown->m_beat + breakdown->m_length );
                if ( bridge != nullptr ) span( bridge->m_beat, bridge->m_beat + bridge->m_length );
            }
            // The plane the piece began with closes it where neither the strings nor the tape keys do (01.01.2027).
            if ( coda != nullptr && !stringsOn && !tapeOn )
            {
                PadPlan fifth = pl;
                fifth.m_low = 48;
                fifth.m_high = 70;
                fifth.m_openFifth = true;
                writeChords( s, fifth, coda->m_beat + coda->m_length * 0.1, coda->m_beat + coda->m_length * 0.85, voicing );
            }
        }
    }
    // The breaks are silent for the drums as well.
    for ( const auto &b : c.m_breaks )
        s.m_notes.erase(
            std::remove_if(
                s.m_notes.begin(), s.m_notes.end(), [&]( const NoteEvent &n )
                { return n.m_part == PartE::DRUMS && n.m_beat >= b.first - 1e-9 && n.m_beat < b.second - 1e-9; } ),
            s.m_notes.end() );
}

/**
 * @brief Step 4, the atmosphere: wind and sweeps where no rows play, bleeps in the builds.
 * @param[in,out] c  the piece
 */
void writeAtmosphere( Piece &c )
{
    Score    &s = c.m_s;
    const int wind = c.m_p.id( ModuleE::ATMOS, 0, atmos::WIND ), sweeps = c.m_p.id( ModuleE::ATMOS, 0, atmos::SWEEPS );
    const int bleeps = c.m_p.id( ModuleE::ATMOS, 0, atmos::BLEEPS );
    const int grains = c.m_p.id( ModuleE::ATMOS, 0, atmos::GRAINS );
    using GT = GestureShapeE;
    float windAt = 0.0f;
    auto  windTo = [&]( double b0, double b1, float v )
    {
        if ( b1 <= b0 ) return;
        s.m_gestures.push_back( { wind, b0, b1 - b0, windAt, v, GT::MINIMUM_JERK, 1 } );
        windAt = v;
    };
    // The granular cloud where the piece has it: up in the spaces without rows, away when they come in.
    float grainsAt = 0.0f;
    auto  grainsTo = [&]( double b0, double b1, float v )
    {
        if ( !c.m_grainsOn || b1 <= b0 || v == grainsAt ) return;
        s.m_gestures.push_back(
            { grains, b0, b1 - b0, grainsAt, v, GT::MINIMUM_JERK, 3 } );   // the composer's own hand
        grainsAt = v;
    };
    for ( const Section &sec : c.m_form.m_sections )
    {
        switch ( sec.m_type )
        {
        case SectionTypeE::ATMO:
            grainsTo( sec.m_beat + sec.m_length * 0.2, sec.m_beat + sec.m_length * 0.8, 0.7f );
            windTo( sec.m_beat, sec.m_beat + sec.m_length * 0.7, 0.6f );
            s.m_gestures.push_back( { sweeps, sec.m_beat, 0.0, 0.0f, 0.3f, GT::STEP, 1 } );
            break;
        case SectionTypeE::ENTRY:
            grainsTo( sec.m_beat, sec.m_beat + sec.m_length * 0.5, 0.0f );
            windTo( sec.m_beat, sec.m_beat + sec.m_length, 0.3f );
            s.m_gestures.push_back( { sweeps, sec.m_beat, 0.0, 0.3f, 0.0f, GT::STEP, 1 } );
            break;
        case SectionTypeE::BUILD:
            if ( sec.m_index == 0 ) windTo( sec.m_beat, sec.m_beat + sec.m_length, 0.12f );
            if ( sec.m_index == 0 && c.m_bleepsOn )
                s.m_gestures.push_back( { bleeps, sec.m_beat, 0.0, 0.0f, 0.2f, GT::STEP, 1 } );
            break;
        case SectionTypeE::PEAK:
            if ( c.m_bleepsOn ) s.m_gestures.push_back( { bleeps, sec.m_beat, 0.0, 0.2f, 0.0f, GT::STEP, 1 } );
            break;
        case SectionTypeE::BREAKDOWN:
            // In the afterglow the sounds of the beginning come back behind the rows that leave.
            if ( &sec != c.m_form.afterglow() ) break;
            grainsTo( sec.m_beat + sec.m_length * 0.3, sec.m_beat + sec.m_length, 0.5f );
            windTo( sec.m_beat + sec.m_length * 0.4, sec.m_beat + sec.m_length, 0.4f );
            break;
        case SectionTypeE::BRIDGE:
            grainsTo( sec.m_beat, sec.m_beat + sec.m_length * 0.5, 0.6f );
            windTo( sec.m_beat, sec.m_beat + sec.m_length * 0.6, 0.5f );
            s.m_gestures.push_back( { sweeps, sec.m_beat, 0.0, 0.0f, 0.3f, GT::STEP, 1 } );
            break;
        case SectionTypeE::CODA:
            grainsTo( sec.m_beat + sec.m_length * 0.1, sec.m_beat + sec.m_length * 0.6, 0.7f );
            windTo( sec.m_beat, sec.m_beat + sec.m_length * 0.6, 0.6f );
            s.m_gestures.push_back( { sweeps, sec.m_beat, 0.0, 0.0f, 0.3f, GT::STEP, 1 } );
            break;
        default: break;
        }
    }
}

/**
 * @brief Sets knob @p id of synth @p m / @p instance for the piece (compose.pick_sounds, 26.09.2026): on the piece's copy of
 *        the parameters, so every move written after it moves from there, and in the score's knob settings, which the
 *        engine puts on the knobs where the piece begins. A step of the same knob at the piece's start goes: the knob
 *        now is that value.
 * @param[in,out] c         the piece
 * @param[in]     m         the synth
 * @param[in]     instance  its instance
 * @param[in]     id        the knob
 * @param[in]     v         the value
 */
void setKnob( Piece &c, ModuleE m, int instance, int id, float v )
{
    const ParamDesc &d = c.m_p.desc( id );
    v = std::clamp( v, d.m_minValue, d.m_maxValue );
    c.m_p.set( id, v );
    auto &g = c.m_s.m_gestures;
    g.erase( std::remove_if( g.begin(), g.end(), [id]( const Gesture &x )
                             { return x.m_param == id && x.m_beat <= 1e-9 && x.m_shape == GestureShapeE::STEP; } ),
             g.end() );
    for ( KnobSet &k : c.m_s.m_knobs )
        if ( k.m_param == id && k.m_beat <= 1e-9 )
        {
            k.m_value = v;
            return;
        }
    c.m_s.m_knobs.push_back( { 0.0, id, v, static_cast<int>( m ), instance } );
}

/**
 * @brief The piece's mix on the faders themselves (26.09.2026): every setting of a source's strip the piece makes at its
 *        start -- level, pan, the sends, the low cut, the distance, the punch, the spread, the auto pan -- becomes the
 *        knob's value (a KnobSet), and every later move of that knob along the form is rebased onto it, so what plays
 *        stays as it was while the mixer shows the piece's settings and a hand turns them from there.
 * @param[in,out] c  the piece
 */
void settleMix( Piece &c )
{
    static const char *const Mix[] = { "level",   "pan",     "echo",     "echo2", "reverb", "blend",   "early",
                                       "shimmer", "low_cut", "distance", "punch", "spread", "auto_pan" };
    ParamStore              &p = c.m_p;
    auto                    &gestures = c.m_s.m_gestures;
    for ( ModuleE m : { ModuleE::ROW, ModuleE::LEAD, ModuleE::DRONE, ModuleE::TAPE, ModuleE::STRINGS, ModuleE::POLY,
                        ModuleE::DRUMS, ModuleE::ATMOS, ModuleE::GUITAR } )
    {
        const int instances = m == ModuleE::ROW ? Rows : 1;
        for ( int inst = 0; inst < instances; ++inst )
        {
            for ( int k = 0; k < ParamStore::moduleCount( m ); ++k )
            {
                const int         id = p.id( m, inst, k );
                const std::string key = p.desc( id ).m_key;
                if ( std::find_if( std::begin( Mix ), std::end( Mix ), [&]( const char *x ) { return key == x; } ) ==
                     std::end( Mix ) )
                    continue;
                // The setting at the start: the last step at beat 0 (in the order the engine reads them).
                const Gesture *at0 = nullptr;
                for ( const Gesture &g : gestures )
                    if ( g.m_param == id && g.m_beat <= 1e-9 &&
                         ( g.m_shape == GestureShapeE::STEP || g.m_length <= 0.0 ) )
                        at0 = &g;
                if ( at0 == nullptr ) continue;
                const float knob = p.toNormalised( id, p.get( id ) );
                const float value = p.fromNormalised( id, std::clamp( knob + at0->m_to, 0.0f, 1.0f ) );
                const float shift = p.toNormalised( id, value ) - knob;
                gestures.erase( std::remove_if( gestures.begin(), gestures.end(),
                                                [id]( const Gesture &g )
                                                {
                                                    return g.m_param == id && g.m_beat <= 1e-9 &&
                                                           ( g.m_shape == GestureShapeE::STEP || g.m_length <= 0.0 );
                                                } ),
                                gestures.end() );
                for ( Gesture &g : gestures )
                    if ( g.m_param == id )
                    {
                        g.m_from -= shift;
                        g.m_to -= shift;
                    }
                p.set( id, value );
                c.m_s.m_knobs.push_back( { 0.0, id, value, static_cast<int>( m ), inst, 1 } );
            }
        }
    }
}

using ValuesT = std::vector<std::pair<int, float>>;   ///< a sound: its knobs, by index in the synth, and their values

/**
 * @brief Every knob a preset sets, the ones it does not name at their defaults.
 * @param[in] p       the parameters
 * @param[in] m       the synth
 * @param[in] inst    its instance
 * @param[in] preset  the preset
 * @return the knobs' values
 */
ValuesT presetValues( const ParamStore &p, ModuleE m, int inst, const SoundPreset &preset )
{
    ValuesT values;
    for ( int k = 0; k < ParamStore::moduleCount( m ); ++k )
    {
        if ( presetLeaves( m, k ) ) continue;
        float v = p.desc( p.id( m, inst, k ) ).m_defValue;
        for ( const auto &e : preset.m_values )
            if ( e.first == k ) v = e.second;
        values.push_back( { k, v } );
    }
    return values;
}

/**
 * @brief One knob of a sound changed.
 * @param[in,out] v  the sound
 * @param[in]     k  the knob
 * @param[in]     f  its new value from its old one
 */
void change( ValuesT &v, int k, const std::function<float( float )> &f )
{
    for ( auto &e : v )
        if ( e.first == k ) e.second = f( e.second );
}

/**
 * @brief Whether a row's sound cuts the lows (its filter opens downwards).
 * @param[in] v  the sound
 * @return true for a high or a band pass
 */
bool passesHighs( const ValuesT &v )
{
    float model = 0.0f, mode = 0.0f;
    for ( const auto &e : v )
    {
        if ( e.first == voice::FILTER ) model = e.second;
        if ( e.first == voice::FILTER_MODE ) mode = e.second;
    }
    return filterPassesHighs( static_cast<int>( model ), mode );
}

/**
 * @brief A deeper filter envelope, but not on a high pass: there it cuts the onset away (23.12.2026).
 * @param[in,out] v      the sound
 * @param[in]     least  the envelope's amount at least, octaves
 */
void deepen( ValuesT &v, float least )
{
    if ( !passesHighs( v ) ) change( v, voice::ENV_AMOUNT, [least]( float x ) { return std::max( x, least ); } );
}

/**
 * @brief The further group a preset is from (PresetsMore.cpp), which says itself what it is for.
 * @param[in] m       the synth
 * @param[in] preset  the preset's index
 * @return its group, null for one of the synth's first sixteen
 */
const bank::MoreGroup *moreGroupOf( ModuleE m, int preset )
{
    const std::vector<bank::MoreGroup> &more = bank::moreGroups( m );
    const int                           first = static_cast<int>( factoryPresets( m ).size() / 64 - more.size() );
    return preset / 64 >= first ? &more[static_cast<size_t>( preset / 64 - first )] : nullptr;
}

/**
 * @brief A draw among weighted choices.
 * @param[in]     weights  their weights, one at least above 0
 * @param[in,out] r        the random stream (one number)
 * @return the index drawn
 */
size_t drawWeighted( const std::vector<float> &weights, Rng &r )
{
    float at = r.uniform() * std::accumulate( weights.begin(), weights.end(), 0.0f );
    for ( size_t i = 0; i < weights.size(); ++i )
        if ( ( at -= weights[i] ) < 0.0f && weights[i] > 0.0f ) return i;
    size_t last = weights.size() - 1;
    while ( last > 0 && weights[last] <= 0.0f ) --last;
    return last;
}

/**
 * @brief Whether a group of the voice's presets suits the main sequence: squelchy, resonant, plucked (the further groups
 *        say it themselves, PresetsMore.cpp).
 * @param[in] group  the group's name
 * @return true if it does
 */
bool isMainSequence( const std::string &group )
{
    for ( const bank::MoreGroup &g : bank::moreGroups( ModuleE::VOICE ) )
        if ( group == g.m_name ) return g.m_part == bank::RowPartE::MAIN;
    static const char *const Groups[] = { "Squelch Arp",   "Resonant Sweep", "Pluck Sequence",
                                          "Tape Sequence", "Staccato Pulse", "Accent Ratchet",
                                          "Bright Stab",   "Hollow Pulse",   "Cosmic Drip" };
    return std::find_if( std::begin( Groups ), std::end( Groups ), [&]( const char *g ) { return group == g; } ) !=
           std::end( Groups );
}

/**
 * @brief A sound made ready for the main sequence: resonance, a deep envelope, accents, a short decay.
 * @param[in,out] v  the sound
 */
void nudgeMainSequence( ValuesT &v )
{
    change( v, voice::RESONANCE, []( float x ) { return std::max( x, 0.45f ); } );
    deepen( v, 3.0f );
    change( v, voice::ACCENT, []( float x ) { return std::max( x, 0.6f ); } );
    change( v, voice::DECAY, []( float x ) { return std::clamp( x, 120.0f, 320.0f ); } );
}

/**
 * @brief The second sequence phase in another sound (23.12.2026): the main sequence takes a preset of another group where
 *        the phase's bass comes in -- the row is silent then, its build brings it back -- and a third phase returns to the
 *        first one's. The cutoff's knob stays where it is and the resonance does not rise: every filter run of the piece
 *        was laid from there. The new preset is as bright as the first, passes the same side of its filter, and comes
 *        with its own loudness trim (Engine::played).
 * @param[in,out] c  the piece, its mix on the faders (settleMix)
 */
void writePhaseSounds( Piece &c )
{
    constexpr int MainRow = 1;
    if ( c.m_phases < 2 || c.m_counters < 1 ) return;
    ParamStore                     &p = c.m_p;
    const std::vector<SoundPreset> &list = factoryPresets( ModuleE::VOICE );
    std::vector<int>                taken;
    int                             first = -1;
    for ( const SoundPick &s : c.m_s.m_sounds )
    {
        if ( s.m_module != static_cast<int>( ModuleE::VOICE ) ) continue;
        taken.push_back( s.m_preset / 64 );
        if ( s.m_instance == MainRow ) first = s.m_preset;
    }
    if ( first < 0 ) return;
    auto       knob = [&]( int k ) { return p.id( ModuleE::VOICE, MainRow, k ); };
    const bool highs = filterPassesHighs( p.getInt( knob( voice::FILTER ) ), p.get( knob( voice::FILTER_MODE ) ) );
    std::vector<int>   fits;
    std::vector<float> weights;
    for ( int i = 0; i < static_cast<int>( list.size() ); ++i )
    {
        const SoundPreset     &preset = list[static_cast<size_t>( i )];
        const bank::MoreGroup *extra = moreGroupOf( ModuleE::VOICE, i );
        const float            weight = extra ? extra->m_fit[std::clamp( static_cast<int>( c.m_style ), 0, 4 )] : 1.0f;
        if ( i % 64 / 8 != first % 64 / 8 || weight <= 0.0f || !isMainSequence( preset.m_group ) ||
             std::find( taken.begin(), taken.end(), i / 64 ) != taken.end() )
            continue;
        if ( passesHighs( presetValues( p, ModuleE::VOICE, MainRow, preset ) ) != highs ) continue;
        fits.push_back( i );
        weights.push_back( weight );
    }
    if ( fits.empty() ) return;
    Rng r;
    r.seed( mixSeed( c.m_seedOf( S_SOUNDS ), 0x7068u ) );
    const int second = fits[drawWeighted( weights, r )];
    ValuesT   values = presetValues( p, ModuleE::VOICE, MainRow, list[static_cast<size_t>( second )] );
    if ( moreGroupOf( ModuleE::VOICE, second ) == nullptr ) nudgeMainSequence( values );
    const float cutoff = p.get( knob( voice::CUTOFF ) ), resonance = p.get( knob( voice::RESONANCE ) );
    change( values, voice::CUTOFF, [cutoff]( float ) { return cutoff; } );
    change( values, voice::RESONANCE, [resonance]( float x ) { return std::min( x, resonance ); } );
    // The knobs that differ; what holds at the start is on them already (a jump back needs it).
    struct Change
    {
        int   m_id;
        float m_first, m_second;
    };
    std::vector<Change> changes;
    for ( const auto &[k, v] : values )
        if ( v != p.get( knob( k ) ) ) changes.push_back( { knob( k ), p.get( knob( k ) ), v } );
    for ( int ph = 1; ph < c.m_phases; ++ph )
    {
        const Section *entry = c.m_form.find( SectionTypeE::ENTRY, ph );
        if ( entry == nullptr ) continue;
        const bool other = ph % 2 == 1;
        for ( const Change &k : changes )
            c.m_s.m_knobs.push_back( { entry->m_beat, k.m_id, other ? k.m_second : k.m_first,
                                       static_cast<int>( ModuleE::VOICE ), MainRow, PartKnob } );
        c.m_s.m_sounds.push_back(
            { entry->m_beat, static_cast<int>( ModuleE::VOICE ), MainRow, other ? second : first } );
    }
}

/**
 * @brief The piece's sounds (compose.pick_sounds, 25.09.2026): a factory preset for every synth, from the groups that
 *        fit its part -- the bass row a bass, the main sequence a squelchy, resonant or plucked one, the other counter
 *        rows glass, hollow or plucked, the lead and the kit the style's, the tape keys a group of the style's tape
 *        set -- on a row of the dark-to-bright grid near the style's darkness. Set on the knobs themselves as the piece
 *        begins (setKnob, 26.09.2026: a program change, no longer an offset), nudged where the part needs it (a bass not
 *        too bright, a main sequence with resonance and a deep envelope), and noted in the score for the pages. The
 *        further groups (PresetsMore.cpp) say themselves how well they fit the style and which row they are for, and keep
 *        the sound they have. Its own stream: "reroll sounds" draws them again.
 * @param[in,out] c  the piece
 */
void writeSounds( Piece &c )
{
    ParamStore &p = c.m_p;
    Rng         r = c.stream( S_SOUNDS );
    const float centre = std::clamp( 3.5f + 12.0f * c.m_prof.m_darkness, 1.0f, 6.0f );
    const int   style = std::clamp( static_cast<int>( c.m_style ), 0, 4 );
    // The rows whose sound is one of the further groups': it brings its oscillators and envelopes, and keeps them.
    std::vector<int> own;
    auto pick = [&]( ModuleE m, int inst, std::initializer_list<const char *> groups,
                     const std::function<bool( const SoundPreset & )> &fits,
                     const std::function<void( ValuesT & )> &nudge, bank::RowPartE part = bank::RowPartE::NONE )
    {
        const std::vector<SoundPreset> &list = factoryPresets( m );
        std::vector<int>                starts;
        std::vector<float>              weights;
        for ( size_t g = 0; g * 64 < list.size(); ++g )
        {
            const SoundPreset     &first = list[g * 64];
            const int              start = static_cast<int>( g * 64 );
            const bank::MoreGroup *extra = moreGroupOf( m, start );
            float                  weight = groups.size() == 0 ? 1.0f : 0.0f;
            for ( const char *n : groups )
                if ( first.m_group == n ) weight = 1.0f;
            if ( extra ) weight = extra->m_part == part ? extra->m_fit[style] : 0.0f;
            if ( weight <= 0.0f || ( fits && !fits( first ) ) ) continue;
            starts.push_back( start );
            weights.push_back( weight );
        }
        if ( starts.empty() ) return;
        // No two rows from one group (23.12.2026: two sequences with nearly one sound do not stand apart).
        std::vector<float> fresh = weights;
        for ( size_t i = 0; i < starts.size(); ++i )
            for ( const SoundPick &s : c.m_s.m_sounds )
                if ( s.m_module == static_cast<int>( m ) && s.m_preset / 64 == starts[i] / 64 ) fresh[i] = 0.0f;
        if ( std::any_of( fresh.begin(), fresh.end(), []( float w ) { return w > 0.0f; } ) ) weights = fresh;
        const int bright =
            std::clamp( static_cast<int>( std::lround( centre + 5.0f * ( r.uniform() - 0.5f ) ) ), 0, 7 );
        const size_t drawn = static_cast<size_t>( drawWeighted( weights, r ) );
        const int    noun = r.below( 8 );
        const int          index = starts[drawn] + 8 * bright + noun;
        const SoundPreset &preset = list[static_cast<size_t>( index )];
        ValuesT            values = presetValues( p, m, inst, preset );
        const bool         extra = moreGroupOf( m, index ) != nullptr;
        if ( extra && m == ModuleE::VOICE ) own.push_back( inst );
        if ( nudge && ( !extra || part == bank::RowPartE::BASS ) ) nudge( values );
        for ( const auto &[k, v] : values ) setKnob( c, m, inst, p.id( m, inst, k ), v );
        c.m_s.m_sounds.push_back( { 0.0, static_cast<int>( m ), inst, index } );
    };
    // The rows: the bass round and not too bright, the main sequence squelchy (resonance, a deep envelope, accents,
    // a short decay), the other counter rows with an envelope that speaks.
    pick(
        ModuleE::VOICE, 0, { "Ladder Bass", "Deep Ostinato", "Dark Throb", "Warm Unison" }, nullptr,
        [&]( ValuesT &v )
        {
            change( v, voice::CUTOFF, []( float x ) { return std::min( x, 420.0f ); } );
            change( v, voice::RESONANCE, []( float x ) { return std::min( x, 0.45f ); } );
        },
        bank::RowPartE::BASS );
    for ( int k = 0; k < c.m_counters; ++k )
    {
        if ( k == 0 )
        {
            pick(
                ModuleE::VOICE, 1, {}, []( const SoundPreset &first ) { return isMainSequence( first.m_group ); },
                nudgeMainSequence, bank::RowPartE::MAIN );
        }
        else
        {
            pick(
                ModuleE::VOICE, k + 1,
                { "Glass Arp", "Hollow Pulse", "Pluck Sequence", "Cosmic Drip", "Bright Stab", "Legato Glide",
                  "Tape Sequence", "Squelch Arp", "Staccato Pulse", "Soft Pad Voice" },
                nullptr, [&]( ValuesT &v ) { deepen( v, 2.0f ); }, bank::RowPartE::COUNTER );
        }
    }
    // The lead and the kit by style (Cosmic, Doom, Melodic, Modern, Drift).
    switch ( c.m_style )
    {
    case StyleE::COSMIC:
        pick( ModuleE::LEAD, 0,
              { "Solo Saw", "Cosmic Siren", "Theremin", "Portamento", "Glass Whistle", "Twin Oscillator",
                "Singing Pulse", "Ethereal Sine", "Hollow Oboe" },
              nullptr, nullptr );
        break;
    case StyleE::DOOM:
        pick( ModuleE::LEAD, 0,
              { "Dusty Solo", "Warm Mono", "Hollow Oboe", "Theremin", "Soft Horn", "Ethereal Sine", "Portamento",
                "Brass Lead" },
              nullptr, nullptr );
        break;
    case StyleE::MELODIC:
        pick( ModuleE::LEAD, 0,
              { "Singing Pulse", "Solo Saw", "Flute Lead", "Brass Lead", "Bell Lead", "Portamento", "Warm Mono",
                "Soft Horn", "Twin Oscillator" },
              nullptr, nullptr );
        break;
    case StyleE::MODERN:
        pick( ModuleE::LEAD, 0,
              { "Screaming Filter", "Twin Oscillator", "Glass Whistle", "Singing Pulse", "Bell Lead", "Solo Saw",
                "Cosmic Siren", "Portamento" },
              nullptr, nullptr );
        break;
    default:
        pick( ModuleE::LEAD, 0,
              { "Ethereal Sine", "Soft Horn", "Flute Lead", "Bell Lead", "Hollow Oboe", "Glass Whistle", "Theremin",
                "Warm Mono" },
              nullptr, nullptr );
        break;
    }
    pick( ModuleE::DRONE, 0, {}, nullptr, nullptr );
    // The tape keys: a group of the style's tape set (the choir, the strings, the flute), as the settings choose it.
    const int set = static_cast<int>( c.m_prof.m_tape );
    pick(
        ModuleE::TAPE, 0, {},
        [set]( const SoundPreset &s )
        {
            for ( const auto &e : s.m_values )
                if ( e.first == tape::SET ) return static_cast<int>( std::lround( e.second ) ) == set;
            return false;
        },
        nullptr );
    pick( ModuleE::STRINGS, 0, {}, nullptr, nullptr );
    switch ( c.m_style )
    {
    case StyleE::MELODIC:
    case StyleE::MODERN:
        pick( ModuleE::DRUMS, 0,
              { "Tight Kit", "Punchy Kit", "Dry Machine", "Bright Machine", "Click Kit", "Snappy Kit" }, nullptr,
              nullptr );
        break;
    case StyleE::DOOM:
        pick( ModuleE::DRUMS, 0, { "Boom Kit", "Dark Machine", "Tribal Kit", "Metal Kit" }, nullptr, nullptr );
        break;
    default:
        // (The dry machine for the sub kit since 29.12.2026: there are hats and a rim to be heard now.)
        pick( ModuleE::DRUMS, 0, { "Deep Kit", "Warm Analog", "Round Kit", "Soft Kit", "Dry Machine" }, nullptr,
              nullptr );
        break;
    }
    pick( ModuleE::ATMOS, 0, {}, nullptr, nullptr );
    // Wavetables on the counter rows after the main sequence (the style guide's 7.1: the counter sequence "thinner,
    // PWM, sync or wavetable" -- Stürtzer's and Quaeschning's Waldorfs, Redshift's PPG), the place in the table moved
    // from note to note by the row's modulation lane; in Modern now and then the main sequence as well. By style,
    // from draws of their own after all the others. A row on one of the further groups keeps the sound it has.
    {
        static const float       Table[] = { 0.4f, 0.2f, 0.3f, 0.6f, 0.3f };   // Cosmic, Doom, Melodic, Modern, Drift
        static const char *const Choice[] = { "PPG 00", "PPG 03",   "PPG 06",      "PPG 07", "PPG 12",  "PPG 17",
                                              "PPG 22", "PPG 25",   "PPG Upper",   "Sync",   "Formant", "Glass",
                                              "Vocal",  "FM Synth", "Overtones 1", "Morph 1" };
        Rng                      wt;
        wt.seed( mixSeed( c.m_seedOf( S_SOUNDS ), 0x7774u ) );
        auto table = [&]( int r )
        {
            const char *name = Choice[wt.below( static_cast<int>( sizeof( Choice ) / sizeof( Choice[0] ) ) )];
            int         index = 0;
            for ( int i = 0; i < WavetableCount; ++i )
                if ( std::string( WavetableNames[i] ) == name ) index = i;
            const float position = 0.1f + 0.6f * wt.uniform(), amount = 0.3f + 0.5f * wt.uniform();
            if ( std::find( own.begin(), own.end(), r ) != own.end() ) return;
            setKnob( c, ModuleE::VOICE, r, p.id( ModuleE::VOICE, r, voice::TABLE ), static_cast<float>( index + 1 ) );
            setKnob( c, ModuleE::VOICE, r, p.id( ModuleE::VOICE, r, voice::TABLE_POS ), position );
            setKnob( c, ModuleE::VOICE, r, p.id( ModuleE::VOICE, r, voice::TABLE_MOD ), amount );
        };
        for ( int k = 1; k < c.m_counters; ++k )
            if ( wt.uniform() < Table[style] ) table( k + 1 );
        if ( c.m_counters > 0 && c.m_style == StyleE::MODERN && wt.uniform() < 0.25f ) table( 1 );
    }
    // The pad synth by style: analog and PPG planes in Cosmic, dark tubes and drones in Doom, the analog pad, Juno
    // strings and Oberheim brass in Melodic, the PPG and sync sweeps in Modern, air and overtones in Drift.
    switch ( c.m_style )
    {
    case StyleE::COSMIC:
        pick( ModuleE::POLY, 0,
              { "Analog Pad", "PPG Choir", "Formant Pad", "Sync Sweep", "Glass Pad", "Overtone Pad", "Juno Strings",
                "Morph Pad", "Oberheim Brass" },
              nullptr, nullptr );
        break;
    case StyleE::DOOM:
        pick( ModuleE::POLY, 0,
              { "Dark Drone Pad", "Tube Pad", "Bowed Pad", "Analog Pad", "Vocal Pad", "Formant Pad", "Single Cycle Pad",
                "Overtone Pad" },
              nullptr, nullptr );
        break;
    case StyleE::MELODIC:
        pick( ModuleE::POLY, 0,
              { "Analog Pad", "Juno Strings", "Oberheim Brass", "Vocal Pad", "PPG Choir", "Glass Pad", "Tube Pad",
                "Single Cycle Pad" },
              nullptr, nullptr );
        break;
    case StyleE::MODERN:
        pick( ModuleE::POLY, 0,
              { "PPG Choir", "PPG Upper", "Sync Sweep", "Morph Pad", "Glass Pad", "Formant Pad", "Analog Pad",
                "Overtone Pad", "Vocal Pad" },
              nullptr, nullptr );
        break;
    default:
        pick( ModuleE::POLY, 0,
              { "Sampled Air", "Overtone Pad", "Morph Pad", "Glass Pad", "Bowed Pad", "Single Cycle Pad", "Analog Pad",
                "PPG Upper", "Vocal Pad" },
              nullptr, nullptr );
        break;
    }
    // The guitar last, where the piece has one, so the sounds above are the ones they were: a group for its part.
    if ( c.m_guitar != GuitarPartE::NONE )
        pick( ModuleE::GUITAR, 0, {}, nullptr, nullptr,
              c.m_guitar == GuitarPartE::LINE    ? bank::RowPartE::LINE
              : c.m_guitar == GuitarPartE::PULSE ? bank::RowPartE::PULSE
                                                 : bank::RowPartE::SWELL );
}

/// The guitar's fader by its part, dB, over sounds that are all as loud as each other (PresetTrims.inl): beside the lead.
constexpr float GuitarLineDb = -8.0f;
constexpr float GuitarPulseDb = -11.0f;   ///< ... beside the counter rows
constexpr float GuitarSwellDb = -14.0f;   ///< ... beside the pads

/**
 * @brief Step 5, the settings of the piece as steps at its start: tape set, hall, loudness.
 * @param[in,out] c  the piece
 */
void writeSettings( Piece &c )
{
    ParamStore &p = c.m_p;
    using GT = GestureShapeE;
    const int tapeSet = p.id( ModuleE::TAPE, 0, tape::SET );
    c.m_s.m_gestures.push_back(
        { tapeSet, 0.0, 0.0, 0.0f, offsetTo( p, tapeSet, static_cast<float>( c.m_prof.m_tape ) ), GT::STEP, 1 } );
    const int hall = p.id( ModuleE::REVERB, 0, reverb::DECAY );
    c.m_s.m_gestures.push_back( { hall, 0.0, 0.0, 0.0f, offsetTo( p, hall, c.m_prof.m_hallSeconds ), GT::STEP, 1 } );
    const int level = p.id( ModuleE::MASTER, 0, master::LEVEL );
    c.m_s.m_gestures.push_back(
        { level, 0.0, 0.0, 0.0f, offsetTo( p, level, p.get( level ) + c.m_prof.m_levelDb ), GT::STEP, 1 } );
    // The rooms of the style guide's 7.3: the bass dry, the pads and strings in the hall without echo.
    for ( int id : { p.id( ModuleE::ROW, 0, row::ECHO_SEND ), p.id( ModuleE::STRINGS, 0, strings::ECHO_SEND ),
                     p.id( ModuleE::TAPE, 0, tape::ECHO_SEND ) } )
        c.m_s.m_gestures.push_back( { id, 0.0, 0.0, 0.0f, offsetTo( p, id, 0.0f ), GT::STEP, 1 } );
    const int bassHall = p.id( ModuleE::ROW, 0, row::REVERB_SEND );
    c.m_s.m_gestures.push_back(
        { bassHall, 0.0, 0.0, 0.0f, offsetTo( p, bassHall, std::min( p.get( bassHall ), 0.1f ) ), GT::STEP, 1 } );
    // The stereo field (7.3): the bass in the middle, the main sequence near it, the other counter rows 30 to 50 % out
    // to alternating sides, the lead a little off the middle, the drone wandering slowly across. Drawn on the rows' unit.
    Rng pans;
    pans.seed( mixSeed( c.m_seedOf( S_ROWS ), 0x70u ) );
    auto setTo = [&]( int id, float v )
    { c.m_s.m_gestures.push_back( { id, 0.0, 0.0, 0.0f, offsetTo( p, id, v ), GT::STEP, 1 } ); };
    setTo( p.id( ModuleE::ROW, 0, row::PAN ), 0.0f );
    const float side = pans.uniform() < 0.5f ? -1.0f : 1.0f;
    for ( int k = 0; k < c.m_counters; ++k )
    {
        const float amount = k == 0 ? 0.1f * pans.uniform() : 0.3f + 0.2f * pans.uniform();
        setTo( p.id( ModuleE::ROW, k + 1, row::PAN ), ( k % 2 == 0 ? side : -side ) * amount );
    }
    setTo( p.id( ModuleE::LEAD, 0, lead::PAN ), -side * ( 0.1f + 0.1f * pans.uniform() ) );
    setTo( p.id( ModuleE::DRONE, 0, lead::PAN ), 0.0f );   // (its auto pan, drone.auto_pan, lets it wander)
    // The guitar by its part: the line across from the lead in echo and hall, the pulse out to one side in the tape
    // echo's dotted eighths, the swell a little back in the hall and the shimmer.
    if ( c.m_guitar != GuitarPartE::NONE )
    {
        const bool line = c.m_guitar == GuitarPartE::LINE, pulse = c.m_guitar == GuitarPartE::PULSE;
        auto       id = [&]( int k ) { return p.id( ModuleE::GUITAR, 0, k ); };
        setTo( id( guitar::LEVEL ), line ? GuitarLineDb : ( pulse ? GuitarPulseDb : GuitarSwellDb ) );
        setTo( id( guitar::PAN ), side * ( line ? 0.15f : ( pulse ? 0.4f : 0.25f ) ) );
        setTo( id( guitar::ECHO_SEND ), line ? 0.35f : ( pulse ? 0.5f : 0.15f ) );
        setTo( id( guitar::REVERB_SEND ), line ? 0.35f : ( pulse ? 0.2f : 0.55f ) );
        setTo( id( guitar::SHIMMER_SEND ), line || pulse ? 0.0f : 0.15f );
        setTo( id( guitar::DISTANCE ), line || pulse ? 0.0f : 0.1f );
    }
    // Each layer its own delay (4.4, 4.5): the main sequence on the tape echo's dotted eighths, the other counter
    // rows on the second echo in eighths or quarter triplets, with less of the first.
    const int   e2time = p.id( ModuleE::ECHO2, 0, echo2::TIME );
    const float e2 = static_cast<float>( pans.uniform() < 0.6f ? EchoTimeE::EIGHTH : EchoTimeE::QUARTER_T );
    c.m_s.m_gestures.push_back( { e2time, 0.0, 0.0, 0.0f, offsetTo( p, e2time, e2 ), GT::STEP, 1 } );
    for ( int k = 1; k < c.m_counters; ++k )
    {
        setTo( p.id( ModuleE::ROW, k + 1, row::ECHO2_SEND ), 0.35f );
        setTo( p.id( ModuleE::ROW, k + 1, row::ECHO_SEND ), 0.1f );
    }
    // The frequency architecture of the production guide (4.1, 4.2): the bass row alone down to 30 Hz, the main
    // sequence from 90 Hz, the other counter rows from 120 Hz (the drone, the lead, the pads have their own defaults).
    setTo( p.id( ModuleE::ROW, 0, row::LOW_CUT ), 30.0f );
    for ( int k = 0; k < c.m_counters; ++k )
        setTo( p.id( ModuleE::ROW, k + 1, row::LOW_CUT ), k == 0 ? 90.0f : 120.0f );
    // The hall's pre-delay a 64th at the piece's tempo (5.3: 32 ms at 118 BPM), which keeps the dry sounds in front.
    const int preDelay = p.id( ModuleE::REVERB, 0, reverb::PRE_DELAY );
    setTo( preDelay, static_cast<float>( 60000.0 / ( c.m_form.m_phaseBpm.front() * 16.0 ) ) );

    // Along the form, by the composer's own hand (3), apart from the player's two: a slow glide at the start of each
    // section towards the section's value (at most eight bars).
    auto alongForm = [&]( int id, float start, const std::function<float( SectionTypeE )> &value )
    {
        float at = offsetTo( p, id, start );
        for ( const Section &sec : c.m_form.m_sections )
        {
            const float to = offsetTo( p, id, value( sec.m_type ) );
            if ( to == at ) continue;
            c.m_s.m_gestures.push_back(
                { id, sec.m_beat, std::min( sec.m_length, 8.0 * BeatsPerBar ), at, to, GT::MINIMUM_JERK, 3 } );
            at = to;
        }
    };
    // The hall grows in the spaces and shrinks at the peak by 40 % (the style guide's 7.3, the production guide's 5.6).
    alongForm( hall, c.m_prof.m_hallSeconds,
               [&]( SectionTypeE t )
               {
                   switch ( t )
                   {
                   case SectionTypeE::ATMO:
                   case SectionTypeE::BRIDGE: return c.m_prof.m_hallSeconds * 1.3f;
                   case SectionTypeE::CODA: return c.m_prof.m_hallSeconds * 1.4f;
                   case SectionTypeE::PEAK: return c.m_prof.m_hallSeconds * 0.6f;
                   case SectionTypeE::BREAKDOWN: return c.m_prof.m_hallSeconds * 1.1f;
                   default: return c.m_prof.m_hallSeconds;
                   }
               } );
    // Automation instead of compression (7.2): the level follows the form, quieter spaces, the peak the loudest.
    const float base = p.get( level ) + c.m_prof.m_levelDb;
    alongForm( level, base,
               [&]( SectionTypeE t )
               {
                   switch ( t )
                   {
                   case SectionTypeE::ATMO:
                   case SectionTypeE::BRIDGE:
                   case SectionTypeE::CODA: return base - 3.0f;
                   case SectionTypeE::ENTRY:
                   case SectionTypeE::BREAKDOWN: return base - 1.5f;
                   case SectionTypeE::BUILD: return base - 1.0f;
                   case SectionTypeE::LEAD: return base - 0.5f;
                   default: return base;
                   }
               } );
    // The width over the form (6.6): the widest in the spaces, narrow where the dry bass comes in, growing again.
    const int   width = p.id( ModuleE::MASTER, 0, master::WIDTH );
    const float w0 = p.get( width );
    alongForm( width, w0,
               [&]( SectionTypeE t )
               {
                   switch ( t )
                   {
                   case SectionTypeE::ATMO:
                   case SectionTypeE::BRIDGE:
                   case SectionTypeE::CODA: return w0 + 2.0f;
                   case SectionTypeE::ENTRY: return w0 - 1.5f;
                   case SectionTypeE::BUILD: return w0 - 0.5f;
                   case SectionTypeE::PEAK: return w0 + 0.5f;
                   case SectionTypeE::BREAKDOWN: return w0 + 1.0f;
                   default: return w0;
                   }
               } );
    // The approach (the addon's 2): the bass comes in from afar over 45 s at each entry and recedes in the breakdown
    // over up to two minutes, and in the coda before it stops -- level, highs and hall together (row.distance).
    const int   dist = p.id( ModuleE::ROW, 0, row::DISTANCE );
    const float far = offsetTo( p, dist, 0.7f ), near = offsetTo( p, dist, 0.0f );
    // (01.01.2027: the main sequence too, and both on their way out through the afterglow: writeRack says when.)
    for ( const Piece::Travel &t : c.m_travels )
    {
        const int id = p.id( ModuleE::ROW, t.m_row, row::DISTANCE );
        if ( t.m_end <= t.m_beat ) continue;
        c.m_s.m_gestures.push_back( { id, t.m_beat, t.m_end - t.m_beat, offsetTo( p, id, t.m_away ? 0.0f : 0.7f ),
                                      offsetTo( p, id, t.m_away ? 0.7f : 0.0f ), GT::MINIMUM_JERK, 3 } );
    }
    const Section *glow = c.m_form.afterglow();
    for ( int ph = 0; ph < c.m_phases; ++ph )
    {
        const double   bpm = c.m_form.m_phaseBpm[static_cast<size_t>( ph )];
        const Section *bd = c.m_form.find( SectionTypeE::BREAKDOWN, ph );
        if ( bd != nullptr && bd != glow )
            c.m_s.m_gestures.push_back(
                { dist, bd->m_beat, std::min( bd->m_length, 120.0 * bpm / 60.0 ), near, far, GT::MINIMUM_JERK, 3 } );
    }
    if ( const Section *coda = c.m_form.find( SectionTypeE::CODA, c.m_phases - 1 ) )
    {
        const double third = std::floor( coda->m_length / 3.0 / BeatsPerBar ) * BeatsPerBar;
        if ( c.m_prof.m_djOutro )
        {
            // The handover of a night set: where the next piece's bass comes in, this one's gives up its lows over
            // two bars, as a DJ swaps the bass on the EQ, and recedes to the end; where the next main sequence comes
            // in, this one's recedes.
            const double bars = std::floor( coda->m_length / BeatsPerBar );
            const double hb =
                coda->m_beat + ( c.m_prof.m_bassHandover > 0 ? std::min<double>( c.m_prof.m_bassHandover, bars )
                                                             : std::floor( bars / 2.0 ) ) *
                                   BeatsPerBar;
            const double hm =
                std::max( hb, coda->m_beat + std::min<double>( c.m_prof.m_mainHandover, bars ) * BeatsPerBar );
            const int cut = p.id( ModuleE::ROW, 0, row::LOW_CUT );
            if ( c.m_form.m_lengthBeats > hb )
            {
                c.m_s.m_gestures.push_back( { cut, hb, 2.0 * BeatsPerBar, offsetTo( p, cut, 30.0f ),
                                              offsetTo( p, cut, 250.0f ), GT::MINIMUM_JERK, 3 } );
                c.m_s.m_gestures.push_back( { dist, hb, c.m_form.m_lengthBeats - hb, near, far, GT::MINIMUM_JERK, 3 } );
            }
            if ( c.m_counters > 0 && c.m_form.m_lengthBeats > hm )
            {
                const int d1 = p.id( ModuleE::ROW, 1, row::DISTANCE );
                c.m_s.m_gestures.push_back( { d1, hm, c.m_form.m_lengthBeats - hm, offsetTo( p, d1, 0.0f ),
                                              offsetTo( p, d1, 0.6f ), GT::MINIMUM_JERK, 3 } );
            }
        }
        else if ( third > 0.0 && glow == nullptr )
        {
            c.m_s.m_gestures.push_back( { dist, coda->m_beat, third, near, far, GT::MINIMUM_JERK, 3 } );
        }
    }
    // In a break the echo's repeats carry on longer (its feedback up, back over a bar at the peak).
    const int feedback = p.id( ModuleE::ECHO, 0, echo::FEEDBACK );
    for ( const auto &b : c.m_breaks )
    {
        c.m_s.m_gestures.push_back( { feedback, b.first, b.second - b.first, 0.0f, 0.2f, GT::EASE_OUT, 3 } );
        c.m_s.m_gestures.push_back( { feedback, b.second, BeatsPerBar, 0.2f, 0.0f, GT::MINIMUM_JERK, 3 } );
    }
    // The delay switched now and then (the style guide's 4.3: one to three times a piece): the tape echo on the
    // main sequence from its dotted eighths to eighths or quarter triplets for a section, and back. Its own stream.
    {
        Rng dl;
        dl.seed( mixSeed( c.m_seedOf( S_RACK ), 0x646c79u ) );
        const int echoTime = p.id( ModuleE::ECHO, 0, echo::TIME );
        int       left = 1 + dl.below( 3 );
        for ( const Section &sec : c.m_form.m_sections )
        {
            if ( left == 0 ) break;
            if ( !( sec.m_type == SectionTypeE::LEAD || sec.m_type == SectionTypeE::PEAK ||
                    ( sec.m_type == SectionTypeE::BUILD && sec.m_index > 0 ) ) )
                continue;
            if ( dl.uniform() >= 0.45f ) continue;
            const float to = static_cast<float>( dl.uniform() < 0.5f ? EchoTimeE::EIGHTH : EchoTimeE::QUARTER_T );
            if ( static_cast<int>( to ) == p.getInt( echoTime ) ) continue;
            const float off = offsetTo( p, echoTime, to );
            c.m_s.m_gestures.push_back( { echoTime, sec.m_beat, 0.0, 0.0f, off, GT::STEP, 3 } );
            c.m_s.m_gestures.push_back( { echoTime, sec.m_beat + sec.m_length, 0.0, off, 0.0f, GT::STEP, 3 } );
            --left;
        }
    }
    // The rooms per layer (the addon's 4, the production guide's 5.2): the second layer -- the counter rows, the lead,
    // the drums -- in the blend room with a little hall, the main sequence near it with less, the bass dry; the pads,
    // the drone and the atmosphere stay in the hall. A direct sound gets one room fully, never both.
    for ( int k = 0; k < c.m_counters; ++k )
    {
        setTo( p.id( ModuleE::ROW, k + 1, row::BLEND_SEND ), k == 0 ? 0.15f : 0.3f );
        setTo( p.id( ModuleE::ROW, k + 1, row::REVERB_SEND ), 0.1f );
    }
    setTo( p.id( ModuleE::LEAD, 0, lead::BLEND_SEND ), 0.35f );
    setTo( p.id( ModuleE::LEAD, 0, lead::REVERB_SEND ), 0.25f );
    setTo( p.id( ModuleE::DRUMS, 0, drums::BLEND_SEND ), 0.25f );
    setTo( p.id( ModuleE::DRUMS, 0, drums::REVERB_SEND ), 0.05f );
    // Send A, the early reflections: distance and glue without a tail -- the second layer, a little of the main sequence.
    for ( int k = 0; k < c.m_counters; ++k )
        setTo( p.id( ModuleE::ROW, k + 1, row::EARLY_SEND ), k == 0 ? 0.1f : 0.25f );
    setTo( p.id( ModuleE::LEAD, 0, lead::EARLY_SEND ), 0.2f );
    setTo( p.id( ModuleE::DRUMS, 0, drums::EARLY_SEND ), 0.3f );
    // Send D, the effect hall: the drone, the atmosphere and the tape keys in the spaces and the transitions (the
    // atmosphere, the bridges, the coda), nothing while the machine runs.
    auto spaces = []( SectionTypeE t )
    { return t == SectionTypeE::ATMO || t == SectionTypeE::BRIDGE || t == SectionTypeE::CODA; };
    const std::pair<int, float> shimmerSends[3] = { { p.id( ModuleE::DRONE, 0, lead::SHIMMER_SEND ), 0.2f },
                                                    { p.id( ModuleE::ATMOS, 0, atmos::SHIMMER_SEND ), 0.35f },
                                                    { p.id( ModuleE::TAPE, 0, tape::SHIMMER_SEND ), 0.15f } };
    for ( const auto &[id, amount] : shimmerSends )
    {
        const float at = p.get( id ), wet = amount;
        alongForm( id, at, [&, at, wet]( SectionTypeE t ) { return spaces( t ) ? std::min( 1.0f, at + wet ) : at; } );
    }
    // The sound of the sequences (25.09.2026, hypnosis): the main sequence squelchy -- more resonance, a deep and short
    // filter envelope, strong accents -- the bass round, the counter rows between; and their filter sweeps, slow sines
    // of their own period (the main sequence the widest), the Berlin School's long openings and closings.
    // With the composer's sounds on (compose.pick_sounds) every synth gets a factory preset of its part instead,
    // nudged to the same ends (writeSounds).
    const bool pick = p.getBool( p.id( ModuleE::COMPOSE, 0, compose::PICK_SOUNDS ) );
    auto       voiceTo = [&]( int r, int index, float v )
    {
        if ( !pick ) setTo( p.id( ModuleE::VOICE, r, index ), v );
    };
    if ( pick ) writeSounds( c );
    voiceTo( 0, voice::RESONANCE, 0.3f );
    voiceTo( 0, voice::ENV_AMOUNT, 2.5f );
    voiceTo( 0, voice::DECAY, 260.0f );
    voiceTo( 0, voice::CUTOFF, 320.0f );
    voiceTo( 0, voice::ACCENT, 0.6f );
    setTo( p.id( ModuleE::ROW, 0, row::SWEEP ), 0.3f );
    for ( int k = 0; k < c.m_counters; ++k )
    {
        const int r = k + 1;
        voiceTo( r, voice::RESONANCE, k == 0 ? 0.52f : 0.42f );
        voiceTo( r, voice::ENV_AMOUNT, k == 0 ? 3.6f : 3.0f );
        voiceTo( r, voice::DECAY, k == 0 ? 190.0f : 150.0f );
        voiceTo( r, voice::CUTOFF, k == 0 ? 450.0f : 700.0f );
        voiceTo( r, voice::ACCENT, k == 0 ? 0.75f : 0.55f );
        setTo( p.id( ModuleE::ROW, r, row::SWEEP ), k == 0 ? 0.9f : 0.6f );
    }
    // The main sequence's attacks lifted, so it stays in front (the production guide's 7.5).
    if ( c.m_counters > 0 ) setTo( p.id( ModuleE::ROW, 1, row::PUNCH ), 0.5f );
    // The serial feed into the hall down to 5 % at the peak, where energy would pile up in the far room (the addon's 4).
    const int   into = p.id( ModuleE::BLEND, 0, blend::INTO_HALL );
    const float into0 = p.get( into );
    alongForm( into, into0, [&]( SectionTypeE t ) { return t == SectionTypeE::PEAK ? 0.05f : into0; } );
    // The foundation in pure intervals (the addon's 3): the bass row's two oscillators without detune.
    if ( pick )
        setKnob( c, ModuleE::VOICE, 0, p.id( ModuleE::VOICE, 0, voice::DETUNE ), 0.0f );
    else
        setTo( p.id( ModuleE::VOICE, 0, voice::DETUNE ), 0.0f );
    // The pads step back 3 dB while the lead plays (7.2): its section and the peak after it.
    for ( int ph = 0; ph < c.m_phases; ++ph )
    {
        const Section *lead = c.m_form.find( SectionTypeE::LEAD, ph );
        if ( lead == nullptr ) continue;
        const Section *peak = c.m_form.find( SectionTypeE::PEAK, ph );
        // (An early lead's section and the peak are two spans, 01.01.2027: between them the pads have the room.)
        std::vector<std::pair<double, double>> spans = { { lead->m_beat, lead->m_beat + lead->m_length } };
        if ( peak != nullptr && c.m_form.plateau( ph ) == lead )
            spans.front().second = peak->m_beat + peak->m_length;
        else if ( peak != nullptr )
            spans.push_back( { peak->m_beat, peak->m_beat + peak->m_length } );
        for ( int id : { p.id( ModuleE::TAPE, 0, tape::LEVEL ), p.id( ModuleE::STRINGS, 0, strings::LEVEL ),
                         p.id( ModuleE::POLY, 0, poly::LEVEL ) } )
        {
            const float at = offsetTo( p, id, p.get( id ) ), down = offsetTo( p, id, p.get( id ) - 3.0f );
            for ( const auto &[from, to] : spans )
            {
                c.m_s.m_gestures.push_back( { id, from, 2.0 * BeatsPerBar, at, down, GT::MINIMUM_JERK, 3 } );
                c.m_s.m_gestures.push_back( { id, std::max( from + 2.0 * BeatsPerBar, to - 2.0 * BeatsPerBar ),
                                              2.0 * BeatsPerBar, down, at, GT::MINIMUM_JERK, 3 } );
            }
        }
    }
    // Timbre drift (the style guide's 4.3, "wave mix, PWM, sync, detune changed slowly -- all the time"; 0zk's one
    // slow modulation per layer): on every counter row one knob of its timbre wanders over the piece -- the place in
    // its wavetable, else the wave mix, or the pulse width where the pulse is heard -- and the pad synth's place in its
    // table; glides of one to three minutes around where the settings put the knob, by the composer's own hand. The
    // bass stays as it is, the ground. Their own stream on the sounds' unit.
    {
        Rng dr;
        dr.seed( mixSeed( c.m_seedOf( S_SOUNDS ), 0x6472u ) );
        auto value = [&]( int id )
        {
            return p.fromNormalised(
                id, std::clamp( p.toNormalised( id, p.get( id ) ) + c.m_s.gestureOffset( id, 0.0 ), 0.0f, 1.0f ) );
        };
        auto wander = [&]( int id, double from, float range )
        {
            if ( from < 0.0 ) return;
            const float base = c.m_s.gestureOffset( id, 0.0 );
            float       at = base;
            for ( double t = from; t < c.m_form.m_lengthBeats - 8.0 * BeatsPerBar; )
            {
                const double len = std::min( ( 60.0 + 120.0 * dr.uniform() ) * c.m_s.m_tempo.bpmAt( t ) / 60.0,
                                             c.m_form.m_lengthBeats - t );
                const float  to = std::clamp( base + range * ( 2.0f * dr.uniform() - 1.0f ), -1.0f, 1.0f );
                c.m_s.m_gestures.push_back( { id, t, len, at, to, GT::MINIMUM_JERK, 3 } );
                at = to;
                t += len;
            }
        };
        for ( int k = 0; k < c.m_counters; ++k )
        {
            const int  r = k + 1;
            const bool table = value( p.id( ModuleE::VOICE, r, voice::TABLE ) ) >= 0.5f;
            const bool pulse = value( p.id( ModuleE::VOICE, r, voice::WAVE ) ) >= 0.2f;
            const int  id =
                table ? p.id( ModuleE::VOICE, r, voice::TABLE_POS )
                      : p.id( ModuleE::VOICE, r, pulse && dr.uniform() < 0.5f ? voice::PULSE_WIDTH : voice::WAVE );
            wander( id, c.m_rowFrom[static_cast<size_t>( r )], table ? 0.3f : 0.25f );
        }
        wander( p.id( ModuleE::POLY, 0, poly::POSITION ), c.m_polyFrom, 0.25f );
    }
}

/**
 * @brief The events of the addon's 7: in the stages without a sequence -- the atmosphere, the bridges, the coda --
 *        now and then a near event, a lead fragment of one to three notes (the first of the piece's theme, so the tune
 *        is hinted at before it comes and remembered after), 20 to 90 s apart. It sets the ear's sense of depth anew; once the sequence runs, it is the
 *        reference. Their own stream, on the lead's unit.
 * @param[in,out] c  the piece
 */
void writeEvents( Piece &c )
{
    Rng ev;
    ev.seed( mixSeed( c.m_seedOf( S_LEAD ), 0x65u ) );
    for ( const Section &sec : c.m_form.m_sections )
    {
        if ( sec.m_type != SectionTypeE::ATMO && sec.m_type != SectionTypeE::BRIDGE &&
             sec.m_type != SectionTypeE::CODA )
            continue;
        const double bpm = c.m_s.m_tempo.bpmAt( sec.m_beat ), secs = bpm / 60.0;
        const double to = sec.m_beat + ( sec.m_type == SectionTypeE::CODA ? 0.7 : 0.9 ) * sec.m_length;
        for ( double t = sec.m_beat + 0.1 * sec.m_length + ( 20.0 + 30.0 * ev.uniform() ) * secs; t < to - 4.0;
              t += ( 20.0 + 70.0 * ev.uniform() ) * secs )
        {
            const int root = pitchClass( c.m_key + c.m_s.rootAt( t ) );
            const int scale = c.m_s.scaleAt( t, c.m_scale );
            const int notes = 1 + ev.below( 3 );
            double    b = std::floor( t );
            int       before = -1;
            for ( int k = 0; k < notes && b < to; ++k )
            {
                int pitch = themePitch( c.m_theme, static_cast<size_t>( k ), scale, 48 + root );
                while ( pitch < LeadLow ) pitch += 12;
                while ( pitch > LeadHigh - 2 ) pitch -= 12;
                // Notes this long rest on the chord (29.12.2026).
                pitch = before = leadChordTone( c.m_lead, b, pitch, before );
                const double len = 1.5 + 1.5 * ev.uniform();
                c.m_s.m_notes.push_back( { b, len, PartE::LEAD, pitch, 0.6f + 0.12f * ev.uniform(), false, false } );
                b += len + 0.5;
            }
        }
    }
}

/**
 * @brief The lowest cutoff knob of row @p r at which its low pass stays over the notes' fundamentals (29.12.2026).
 *
 * The knob is the cutoff at C4: with half key tracking the filter of a bass note stands almost an octave under it, and it
 * passed the fundamental in every note. A low pass falling through a note turns its phase back while it sounds: the
 * fundamentals of the bass rows were 10 to 50 cents flat by that, each by another amount (a fast envelope leaves some of it). One and a half times the
 * fundamental of the row's upper notes (E2 the bass, A3 the others), less what the envelope holds open.
 * @param[in] p  the knobs, the sounds' values on them
 * @param[in] r  the row
 * @return the knob's value, Hz
 */
float clearOfFundamental( const ParamStore &p, int r )
{
    const float over = r == 0 ? 20.0f / 12.0f : 3.0f / 12.0f, hz = r == 0 ? 82.4f : 220.0f;   // (octaves under C4)
    auto        value = [&]( int k ) { return p.get( p.id( ModuleE::VOICE, r, k ) ); };
    const float held = std::max( 0.0f, value( voice::ENV_AMOUNT ) * value( voice::FILT_SUSTAIN ) );
    return 1.5f * hz * std::exp2( value( voice::KEY_TRACK ) * over - held );
}

/**
 * @brief Step 6, the hands on the knobs of what plays, following the form's energy.
 * @param[in,out] c  the piece
 */
void writeHands( Piece &c )
{
    ParamStore                &p = c.m_p;
    const StyleProfile        &prof = c.m_prof;
    const std::vector<double> &rowFrom = c.m_rowFrom;
    // The style's darkness once (23.12.2026): where the composer picked the sounds it chose dark ones already, and taking
    // it off their cutoffs again left Doom's lead at 149 Hz under notes of 440.
    const float dark = p.getBool( p.id( ModuleE::COMPOSE, 0, compose::PICK_SOUNDS ) ) ? 0.0f : prof.m_darkness;
    // The rows' low passes stay over their notes' fundamentals, the picked sounds' own cutoffs as well (29.12.2026).
    const bool picked = p.getBool( p.id( ModuleE::COMPOSE, 0, compose::PICK_SOUNDS ) );
    auto       lowPass = [&]( int r )
    {
        return !filterPassesHighs( p.getInt( p.id( ModuleE::VOICE, r, voice::FILTER ) ),
                                   p.get( p.id( ModuleE::VOICE, r, voice::FILTER_MODE ) ) );
    };
    for ( int r = 0; picked && r <= c.m_counters; ++r )
    {
        const int id = p.id( ModuleE::VOICE, r, voice::CUTOFF );
        if ( lowPass( r ) && p.get( id ) < clearOfFundamental( p, r ) )
            setKnob( c, ModuleE::VOICE, r, id, clearOfFundamental( p, r ) );
    }
    // No filter comes to rest under its part's fundamental: the lowest offset of a cutoff, by module (or the preset's own
    // cutoff where that lies lower: its envelope opens it).
    auto lowest = [&]( ModuleE m, int inst, int index )
    {
        const int   id = p.id( m, inst, index );
        const float hz = m == ModuleE::LEAD    ? 600.0f
                         : m == ModuleE::DRONE ? 90.0f
                         : lowPass( inst )     ? clearOfFundamental( p, inst )
                                               : ( inst == 0 ? 75.0f : 140.0f );
        return std::min( c.m_s.gestureOffset( id, 0.0 ), p.toNormalised( id, hz ) - p.toNormalised( id, p.get( id ) ) );
    };
    // A hand moves a knob around where the settings left it (a preset's cutoff, the main sequence's), not around the
    // bare knob: its range and centres are offsets from there.
    auto knob =
        [&]( ModuleE m, int inst, int index, float low, float high, float rest, float peak, float weight, double from )
    {
        HandKnob k;
        k.m_param = p.id( m, inst, index );
        const float base = c.m_s.gestureOffset( k.m_param, 0.0 );
        k.m_low = base + low;
        k.m_high = base + high;
        k.m_atRest = base + rest + dark;
        k.m_atPeak = base + peak + dark;
        if ( ( m == ModuleE::VOICE && index == voice::CUTOFF ) || ( m == ModuleE::LEAD && index == lead::CUTOFF ) ||
             ( m == ModuleE::DRONE && index == drone::CUTOFF ) )
            k.m_low = std::max( k.m_low, lowest( m, inst, index ) );
        k.m_weight = weight;
        k.m_from = std::max( 0.0, from );
        return k;
    };
    std::vector<HandKnob> knobs;
    knobs.push_back( knob( ModuleE::VOICE, 0, voice::CUTOFF, -0.35f, 0.35f, -0.22f, 0.22f,
                           c.m_counters > 0 ? 1.8f : 3.0f, rowFrom[0] ) );
    knobs.push_back( knob( ModuleE::VOICE, 0, voice::DECAY, -0.10f, 0.30f, 0.0f, 0.18f, 1.0f, rowFrom[0] ) );
    knobs.push_back( knob( ModuleE::VOICE, 0, voice::RESONANCE, -0.10f, 0.30f, 0.0f, 0.2f, 1.0f, rowFrom[0] ) );
    // The main sequence is the one the player turns most (23.12.2026: the hands were on the bass row twice as often, and
    // on no other row's resonance or decay).
    for ( int k = 0; k < c.m_counters; ++k )
    {
        const double from = rowFrom[static_cast<size_t>( k + 1 )];
        if ( from < 0.0 ) continue;
        knobs.push_back(
            knob( ModuleE::VOICE, k + 1, voice::CUTOFF, -0.40f, 0.30f, -0.28f, 0.15f, k == 0 ? 3.0f : 1.5f, from ) );
        if ( k > 0 ) continue;
        knobs.push_back( knob( ModuleE::VOICE, 1, voice::RESONANCE, -0.10f, 0.22f, 0.0f, 0.12f, 1.0f, from ) );
        knobs.push_back( knob( ModuleE::VOICE, 1, voice::DECAY, -0.10f, 0.28f, 0.0f, 0.15f, 1.0f, from ) );
    }
    if ( c.m_firstLead >= 0.0 )
        knobs.push_back( knob( ModuleE::LEAD, 0, lead::CUTOFF, -0.30f, 0.30f, -0.10f, 0.20f, 1.0f, c.m_firstLead ) );
    knobs.push_back( knob( ModuleE::DRONE, 0, drone::CUTOFF, -0.20f, 0.30f, -0.10f, 0.15f, 0.8f, 0.0 ) );
    knobs.push_back( knob( ModuleE::ATMOS, 0, atmos::WIND_TONE, -0.30f, 0.30f, 0.0f, 0.10f, 0.5f, 0.0 ) );
    // The string machine's registration, a slow hand through its mixes (StringMachine.h), where it plays.
    if ( c.m_stringsFrom >= 0.0 )
        knobs.push_back(
            knob( ModuleE::STRINGS, 0, strings::REGISTRATION, 0.0f, 0.45f, 0.05f, 0.3f, 0.6f, c.m_stringsFrom ) );
    // The echo's feedback, thrown and caught: its home high where the energy is low and low at the peak (the style
    // guide's 6.3, U-shaped over the piece).
    HandKnob throwKnob = knob( ModuleE::ECHO, 0, echo::FEEDBACK, -0.15f, 0.4f, 0.0f, 0.05f, 0.6f, rowFrom[0] );
    throwKnob.m_atRest = 0.12f;
    throwKnob.m_atPeak = -0.08f;
    throwKnob.m_throws = true;
    throwKnob.m_scatter = 0.15f;
    knobs.push_back( throwKnob );
    Rng              hands = c.stream( S_HANDS );
    const PieceForm &form = c.m_form;
    // Where the settings left the knobs of the runs below, before a hand touches them.
    const int          rows = c.m_counters + 1, phaser = p.id( ModuleE::STRINGS, 0, strings::PHASER );
    const float        phaserAt = c.m_s.gestureOffset( phaser, 0.0 );
    std::vector<float> floorAt;
    std::vector<float> cutoffAt, resonanceAt, opens;   // opens: 1, on a high pass -1 (turned down it fills out)
    for ( int r = 0; r < rows; ++r )
    {
        cutoffAt.push_back( c.m_s.gestureOffset( p.id( ModuleE::VOICE, r, voice::CUTOFF ), 0.0 ) + dark );
        floorAt.push_back( lowest( ModuleE::VOICE, r, voice::CUTOFF ) );
        resonanceAt.push_back( c.m_s.gestureOffset( p.id( ModuleE::VOICE, r, voice::RESONANCE ), 0.0 ) );
        opens.push_back( filterPassesHighs( p.getInt( p.id( ModuleE::VOICE, r, voice::FILTER ) ),
                                            p.get( p.id( ModuleE::VOICE, r, voice::FILTER_MODE ) ) )
                             ? -1.0f
                             : 1.0f );
    }
    playHands(
        c.m_s, knobs, prof.m_hands, [&]( double b ) { return form.energy( b ); }, 0.0, form.m_lengthBeats, hands );

    // The long runs (23.12.2026), over what the hands did: into every peak the main sequence's filter opens over 16 to 64
    // bars, three octaves and more, the resonance rising over the last third; it stands open for eight bars and closes
    // in the breakdown. The next row follows eight bars later. The form carries them, not chance: until now no filter
    // movement knew where the peak was.
    const int main = c.m_counters > 0 ? 1 : 0;
    for ( const Section &sec : form.m_sections )
    {
        if ( sec.m_type == SectionTypeE::PEAK )
        {
            for ( int r = main; r < std::min( rows, main + 2 ); ++r )
            {
                const double from = rowFrom[static_cast<size_t>( r )], late = r == main ? 0.0 : 32.0;
                const double top = sec.m_beat + std::min( late, 0.5 * sec.m_length );
                if ( from < 0.0 || top - from < 64.0 ) continue;
                const double length = std::min( 256.0, top - from ), dip = std::min( 16.0, 0.125 * length );
                const float  base = cutoffAt[static_cast<size_t>( r )],
                             reach = ( r == main ? 1.0f : 0.7f ) * opens[static_cast<size_t>( r )];
                const double hold = std::min( 32.0, 0.5 * ( sec.m_beat + sec.m_length - top ) );
                // Where the floor cuts the closed end short the open end goes higher: a run keeps its three octaves.
                const float closed = std::max( base - 0.28f * reach, floorAt[static_cast<size_t>( r )] );
                const float open = reach > 0.0f ? std::max( base + 0.13f * reach, closed + 0.38f * reach )
                                                : std::max( base + 0.13f * reach, floorAt[static_cast<size_t>( r )] );
                playRun( c.m_s, p.id( ModuleE::VOICE, r, voice::CUTOFF ), top - length,
                         { { dip, closed }, { length - dip, open }, { hold, open - 0.03f * reach } } );
                if ( r != main ) continue;
                const int   res = p.id( ModuleE::VOICE, r, voice::RESONANCE );
                const float at = resonanceAt[static_cast<size_t>( r )], knobAt = p.toNormalised( res, p.get( res ) );
                const float up = std::clamp( 0.85f - ( knobAt + at ), 0.0f, 0.16f );
                playRun( c.m_s, res, top - length / 3.0,
                         { { length / 3.0, at + up }, { std::max( 4.0, hold ), at, GestureShapeE::EASE_OUT } } );
            }
        }
        else if ( sec.m_type == SectionTypeE::BREAKDOWN )
        {
            const double from = rowFrom[static_cast<size_t>( main )];
            if ( from >= 0.0 && from < sec.m_beat )
                playRun( c.m_s, p.id( ModuleE::VOICE, main, voice::CUTOFF ), sec.m_beat,
                         { { std::min( 128.0, sec.m_length ), std::max( cutoffAt[static_cast<size_t>( main )] -
                                                                            0.26f * opens[static_cast<size_t>( main )],
                                                                        floorAt[static_cast<size_t>( main )] ) } } );
        }
        else if ( ( sec.m_type == SectionTypeE::BRIDGE || sec.m_type == SectionTypeE::CODA ) &&
                  c.m_stringsFrom >= 0.0 && c.m_stringsFrom < sec.m_beat + sec.m_length )
        {
            // The strings through the phaser, in and out again.
            const float at = p.toNormalised( phaser, p.get( phaser ) ) + phaserAt;
            const float up = phaserAt + std::max( 0.0f, 0.55f - at );
            playRun( c.m_s, phaser, sec.m_beat, { { 0.5 * sec.m_length, up }, { 0.5 * sec.m_length, phaserAt } } );
        }
    }
}

}   // namespace

Score composePiece( const ParamStore &params, uint64_t seed, double minutes, int keyShift, const Curation *curation,
                    const std::string &unit, const StyleProfile *profile )
{
    // (minutes at 0: as long as the style's pieces are, drawn below.)
    ParamStore p;
    p.copyValuesFrom( params );
    const StyleE style = static_cast<StyleE>( p.getInt( p.id( ModuleE::COMPOSE, 0, compose::STYLE ) ) );
    // The profile: the one handed in (a concert's), else the user's own style where it is on, else compose.style's.
    StyleProfile own;
    if ( profile == nullptr && customStyleOn( p ) )
    {
        own = customProfile( p, styleProfile( style ) );
        profile = &own;
    }
    const StyleProfile &prof = profile != nullptr ? *profile : styleProfile( style );
    // A unit's stream moves by its reroll counter; every other stream stays where it was.
    auto seedOf = [seed, curation, unit]( StreamE k )
    {
        const int n = curation != nullptr ? curation->count( unit + UnitNames[k - 1] ) : 0;
        return mixSeed( seed, static_cast<uint64_t>( k ) + 131u * static_cast<uint64_t>( n ) );
    };
    auto stream = [&]( StreamE k )
    {
        Rng r;
        r.seed( seedOf( k ) );
        return r;
    };

    // Step 1: key, tempo, form.
    const int keyId = p.id( ModuleE::COMPOSE, 0, compose::KEY );
    const int key = pitchClass( p.getInt( keyId ) + keyShift );
    p.set( keyId, static_cast<float>( key ) );
    double bpm = p.get( p.id( ModuleE::COMPOSE, 0, compose::BPM ) );
    if ( p.getBool( p.id( ModuleE::COMPOSE, 0, compose::STYLE_TEMPO ) ) )
    {
        Rng t = stream( S_TEMPO );
        bpm = std::round( prof.m_bpmLow + ( prof.m_bpmHigh - prof.m_bpmLow ) * t.uniform() );
    }
    if ( minutes <= 0.0 )
    {
        Rng length;
        length.seed( mixSeed( seedOf( S_FORM ), 0x6c656eu ) );   // "len"
        minutes = prof.m_minutesLow + ( prof.m_minutesHigh - prof.m_minutesLow ) * length.uniform();
    }
    Rng       formRng = stream( S_FORM );
    PieceForm form = drawForm( prof, minutes, bpm, formRng );

    Score s;
    s.clear( form.m_phaseBpm[0] );
    s.m_seed = seed;
    s.m_keyRoot = key;
    s.m_lengthBeats = form.m_lengthBeats;
    Piece c{ p, prof, style, s, form };
    c.m_key = key;
    c.m_phases = static_cast<int>( form.m_phaseBpm.size() );
    c.m_seedOf = seedOf;
    setUpRows( c );   // step 2a
    // The builds end where the row they bring in meets the bass row again (Form.h).
    std::vector<double> cycles;
    for ( int k = 0; k < c.m_counters; ++k ) cycles.push_back( cycleBeats( p, k + 1 ) );
    snapToConjunctions( form, cycleBeats( p, 0 ), cycles );
    writeMarkers( c );
    writeRack( c );         // step 2b
    writeLayers( c );       // step 3
    writeAtmosphere( c );   // step 4
    writeEvents( c );       // (the addon's events in the stages without a sequence)
    easeFrictions( s, key, c.m_scale );
    // The guitar (25.12.2026): notes that are right already change hands. Its own stream on the layers' unit.
    c.m_guitar = writeGuitar( s, form, style, p.getInt( p.id( ModuleE::COMPOSE, 0, compose::GUITAR ) ), c.m_counters,
                              mixSeed( seedOf( S_LAYERS ), 0x67756974u ) );
    writeSettings( c );      // step 5
    if ( c.m_guitar != GuitarPartE::NONE )
        fingerGuitar( s, static_cast<TuningE>( p.getInt( p.id( ModuleE::GUITAR, 0, guitar::TUNING ) ) ) );
    writeHands( c );         // step 6
    settleMix( c );          // the mix's settings onto the faders
    writePhaseSounds( c );   // the second phase's main sequence in another sound
    // Where the piece's loudness is measured (Leveler.h): its peak, else its section of the most energy.
    {
        double peak = -1.0;
        float  most = -1.0f;
        for ( const Section &sec : form.m_sections )
        {
            if ( sec.m_type == SectionTypeE::PEAK )
            {
                peak = sec.m_beat;
                break;
            }
            if ( std::max( sec.m_e0, sec.m_e1 ) > most )
            {
                most = std::max( sec.m_e0, sec.m_e1 );
                peak = sec.m_beat;
            }
        }
        s.m_levels.push_back( { 0.0, std::max( 0.0, peak ), prof.m_peakLufs, 0.0f } );
    }
    s.sort();
    return s;
}

Score composeInterlude( const ParamStore &params, uint64_t seed, double minutes, int keyShift,
                        const StyleProfile &profile )
{
    ParamStore p;
    p.copyValuesFrom( params );
    const StyleE style = static_cast<StyleE>( p.getInt( p.id( ModuleE::COMPOSE, 0, compose::STYLE ) ) );
    const int    keyId = p.id( ModuleE::COMPOSE, 0, compose::KEY );
    const int    key = pitchClass( p.getInt( keyId ) + keyShift );
    p.set( keyId, static_cast<float>( key ) );
    const int    scale = p.getInt( p.id( ModuleE::COMPOSE, 0, compose::SCALE ) );
    StyleProfile prof = profile;
    prof.m_hallSeconds *= 1.4f;
    const double bpm = prof.m_bpmLow;
    // The form: the atmosphere, then a coda of a fifth of it; whole bars.
    const double bars = std::max( 8.0, std::round( minutes * bpm / BeatsPerBar ) );
    const double codaBars = std::max( 4.0, std::round( bars * 0.2 ) );
    PieceForm    form;
    form.m_sections.push_back( { SectionTypeE::ATMO, 0, 0, 0.0, ( bars - codaBars ) * BeatsPerBar, 0.1f, 0.25f } );
    form.m_sections.push_back(
        { SectionTypeE::CODA, 0, 0, ( bars - codaBars ) * BeatsPerBar, codaBars * BeatsPerBar, 0.2f, 0.0f } );
    form.m_phaseBpm = { bpm };
    form.m_phaseKey = { 0 };
    form.m_lengthBeats = bars * BeatsPerBar;

    Score s;
    s.clear( bpm );
    s.m_seed = seed;
    s.m_keyRoot = key;
    s.m_lengthBeats = form.m_lengthBeats;
    Piece c{ p, prof, style, s, form };
    c.m_key = key;
    c.m_phases = 1;
    c.m_scale = scale;
    c.m_rowFrom.assign( Rows, -1.0 );
    c.m_seedOf = [seed]( StreamE k ) { return mixSeed( seed, static_cast<uint64_t>( k ) ); };
    writeMarkers( c );
    s.m_markers.front().m_text = "Zwischenspiel";
    s.m_rootShifts = { { 0.0, 0 } };
    s.m_scaleShifts = { { 0.0, scale } };
    s.m_chordShifts = { { 0.0, 0 } };
    const Section &atmo = form.m_sections[0];
    const Section &coda = form.m_sections[1];
    // Slow chords, a chord every 16 to 32 bars (Drift's rhythm), on the string machine or the tape keys' choir.
    Rng     pads = c.stream( S_PADS );
    PadPlan pp;
    pp.m_keyRoot = key;
    pp.m_scale = scale;
    pp.m_shifts = s.m_rootShifts;
    pp.m_scales = s.m_scaleShifts;
    pp.m_drone = c.m_keys;   // the chords mind the drone (Pads.h)
    if ( pads.uniform() < 0.5f )
    {
        pp.m_part = PartE::STRINGS;
        pp.m_low = StringsLow;
        pp.m_high = StringsHigh;
        pp.m_restrikeSeconds = 1e6;
        pp.m_choir = false;
    }
    const double from = 4.0 * BeatsPerBar;
    // (Chords that move: an interlude has nothing else. 01.01.2027, since Drift's pieces stand on one more often.)
    ChordClassE cls = ChordClassE::STATIC;
    for ( int tries = 0; tries < 6 && cls == ChordClassE::STATIC; ++tries )
        pp.m_chords = drawChordTrack( StyleE::DRIFT, scale, from, atmo.m_beat + atmo.m_length, pads, &cls );
    pp.m_chords.push_back( { atmo.m_beat + atmo.m_length, 0 } );
    // One chord for all here as well (29.12.2026): the pads, the drone, the bleeps and the fragments of the tune.
    c.m_book = drawChordBook( mixSeed( c.m_seedOf( S_PADS ), 0x6b696e64u ), StyleE::DRIFT );
    s.m_chordShifts.insert( s.m_chordShifts.end(), pp.m_chords.begin(), pp.m_chords.end() );
    pp.m_kinds = s.m_kindShifts = planChordKinds( scale, s.m_rootShifts, pp.m_chords, s.m_scaleShifts, c.m_book );
    pp.m_drone = c.m_keys = droneRoots( c.m_keys, s.m_rootShifts, pp.m_chords, s.m_scaleShifts, pp.m_kinds, scale );
    writeDrone( s, key, 0.0, coda.m_beat + coda.m_length * 0.9, &c.m_keys );
    writeChords( s, pp, from, atmo.m_beat + atmo.m_length, pads );
    if ( pp.m_part == PartE::STRINGS ) c.m_stringsFrom = from;
    PadPlan fifth = pp;
    fifth.m_openFifth = true;
    writeChords( s, fifth, coda.m_beat, coda.m_beat + coda.m_length * 0.85, pads );
    c.m_grainsOn = true;
    writeAtmosphere( c );
    c.m_theme = drawTheme( scale, 0.3f, pads );
    c.m_lead.m_keyRoot = key;
    c.m_lead.m_scale = scale;
    c.m_lead.m_shifts = s.m_rootShifts;
    c.m_lead.m_chords = pp.m_chords;
    c.m_lead.m_kinds = pp.m_kinds;
    writeEvents( c );
    easeFrictions( s, key, scale );
    writeSettings( c );
    writeHands( c );
    settleMix( c );
    s.sort();
    return s;
}

namespace
{

/**
 * @brief The parameters' registry (every store has the same ids), for what does not depend on the values.
 * @return a store with every parameter at its default
 */
const ParamStore &registry()
{
    static const ParamStore reg;
    return reg;
}

/**
 * @brief The rows' parameters (the modules with an instance per row, Row and Voice): the row of each id, and the id
 *        of the same parameter four rows away -- a night set's pieces take turns on rows 1-4 and 5-8.
 */
struct RowParams
{
    std::vector<int>  m_row;        ///< the row of a parameter id, -1 for every other parameter
    std::vector<int>  m_other;      ///< the id of the same parameter on the row four away (itself for the others)
    std::vector<char> m_discrete;   ///< Int, Choice, Toggle: a knob that jumps, never glides
    std::vector<char> m_master;     ///< the master bus's knobs
    RowParams()
    {
        const ParamStore &p = registry();
        const size_t      n = static_cast<size_t>( p.count() );
        m_row.assign( n, -1 );
        m_other.resize( n );
        m_discrete.assign( n, 0 );
        m_master.assign( n, 0 );
        for ( int i = 0; i < ParamStore::moduleCount( ModuleE::MASTER ); ++i )
            m_master[static_cast<size_t>( p.id( ModuleE::MASTER, 0, i ) )] = 1;
        for ( int id = 0; id < p.count(); ++id )
        {
            m_other[static_cast<size_t>( id )] = id;
            const CurveE cv = p.desc( id ).m_curve;
            m_discrete[static_cast<size_t>( id )] = cv == CurveE::INT || cv == CurveE::CHOICE || cv == CurveE::TOGGLE;
        }
        for ( ModuleE m : { ModuleE::ROW, ModuleE::VOICE } )
            for ( int r = 0; r < Rows; ++r )
                for ( int i = 0; i < ParamStore::moduleCount( m ); ++i )
                {
                    const size_t id = static_cast<size_t>( p.id( m, r, i ) );
                    m_row[id] = r;
                    m_other[id] = p.id( m, ( r + Rows / 2 ) % Rows, i );
                }
    }
};

/**
 * @brief The rows' parameter ids, looked up once.
 * @return the rows' parameter ids
 */
const RowParams &rowParams()
{
    static const RowParams rp;
    return rp;
}

/**
 * @brief Swaps the knobs of rows 1-4 and 5-8: a piece composed on rows 1-4 is then set against the knobs it will play
 *        on.
 * @param[in,out] p  the parameters
 */
void swapBanks( ParamStore &p )
{
    for ( ModuleE m : { ModuleE::ROW, ModuleE::VOICE } )
        for ( int r = 0; r < Rows / 2; ++r )
            for ( int i = 0; i < ParamStore::moduleCount( m ); ++i )
            {
                const int   a = p.id( m, r, i ), b = p.id( m, r + Rows / 2, i );
                const float va = p.get( a );
                p.set( a, p.get( b ) );
                p.set( b, va );
            }
}

/**
 * @brief Moves a piece from rows 1-4 to rows 5-8 (its transposer from row 8 to row 4): notes, knobs, rack, shapes.
 * @param[in,out] s  the piece's score
 */
void toOtherBank( Score &s )
{
    const RowParams &rp = rowParams();
    for ( NoteEvent &n : s.m_notes )
    {
        const int r = static_cast<int>( n.m_part ) - static_cast<int>( PartE::ROW1 );
        if ( r >= 0 && r < Rows ) n.m_part = rowPart( ( r + Rows / 2 ) % Rows );
    }
    for ( Gesture &g : s.m_gestures )
        if ( g.m_param >= 0 && g.m_param < static_cast<int>( rp.m_other.size() ) )
            g.m_param = rp.m_other[static_cast<size_t>( g.m_param )];
    for ( RackEvent &e : s.m_rack )
        if ( e.m_row >= 0 ) e.m_row = ( e.m_row + Rows / 2 ) % Rows;
    for ( RowShape &r : s.m_rowShapes ) r.m_row = ( r.m_row + Rows / 2 ) % Rows;
    for ( SoundPick &k : s.m_sounds )
        if ( k.m_module == static_cast<int>( ModuleE::VOICE ) ) k.m_instance = ( k.m_instance + Rows / 2 ) % Rows;
    for ( KnobSet &k : s.m_knobs )
    {
        if ( k.m_param >= 0 && k.m_param < static_cast<int>( rp.m_other.size() ) )
            k.m_param = rp.m_other[static_cast<size_t>( k.m_param )];
        if ( k.m_module == static_cast<int>( ModuleE::VOICE ) ) k.m_instance = ( k.m_instance + Rows / 2 ) % Rows;
    }
}

/**
 * @brief Lays @p src into @p dst, @p overlap beats before dst's end (0: at its end); src's roots moved by
 *        @p rootOffset semitones.
 *
 * A knob src never sets but dst moved goes back to where src expects it -- the knob itself -- where src begins (a
 * piece of a concert used to keep the last one's granular cloud, say). With an overlap (a night set: two tracks in a
 * DJ's mix) src plays over dst's outro on the other bank of rows (@p srcBank, 0 or 1; -1: no banks); dst's other
 * layers end where src begins, its drone held half a beat into src's first note and sliding into it; the knobs src
 * owns (all but those of dst's rows) are src's from there on, its first settings gliding over up to eight bars from
 * where dst left them; the tempo stays dst's to dst's end, then ramps to src's (16 bars for every 4 BPM). The master
 * bus (its level and width along the form) stays dst's through the overlap as well, and glides at dst's end to where
 * src has it by then: a DJ's mix keeps its level while one track goes and the other comes.
 * @param[in,out] dst         the score laid into
 * @param[in]     src         the score laid in
 * @param[in]     overlap     the beats before dst's end at which src begins, 0 for its end
 * @param[in]     rootOffset  semitones src's roots are moved by
 * @param[in]     srcBank     the bank of rows src plays on
 */
void mixInto( Score &dst, const Score &src, double overlap, int rootOffset, int srcBank )
{
    using GT = GestureShapeE;
    constexpr double Eps = 1e-9;
    const RowParams &rp = rowParams();
    const int        n = registry().count();
    const double     end = dst.m_lengthBeats, at = std::max( 0.0, end - overlap );
    const bool       mixing = overlap > 0.0;
    auto             owned = [&]( int id )
    {
        const int r = rp.m_row[static_cast<size_t>( id )];
        return srcBank < 0 || r < 0 || r / ( Rows / 2 ) == srcBank;
    };
    auto valid = [n]( int id ) { return id >= 0 && id < n; };
    bool drone = false;
    if ( mixing )
    {
        // dst's layers other than the rows end where src begins: what starts later goes, what sounds on is cut two
        // beats in; the drone holds on half a beat and slides into src's first note.
        std::vector<NoteEvent> kept;
        kept.reserve( dst.m_notes.size() );
        size_t last = 0;
        for ( const NoteEvent &note : dst.m_notes )
        {
            const int r = static_cast<int>( note.m_part ) - static_cast<int>( PartE::ROW1 );
            if ( r >= 0 && r < Rows )
            {
                kept.push_back( note );
                continue;
            }
            if ( note.m_beat >= at - Eps ) continue;
            kept.push_back( note );
            NoteEvent &k = kept.back();
            if ( k.m_part == PartE::DRONE )
            {
                if ( k.m_beat + k.m_length > at - 0.5 )
                {
                    k.m_length = at + 0.5 - k.m_beat;
                    last = kept.size();
                    drone = true;
                }
            }
            else if ( k.m_beat + k.m_length > at + 2.0 )
            {
                k.m_length = at + 2.0 - k.m_beat;
            }
        }
        if ( drone ) kept[last - 1].m_slide = true;
        dst.m_notes.swap( kept );
        // dst's moves of src's knobs from there on go; the roots and the scale are src's.
        dst.m_gestures.erase(
            std::remove_if( dst.m_gestures.begin(), dst.m_gestures.end(), [&]( const Gesture &g )
                            { return g.m_beat >= at - Eps && valid( g.m_param ) && owned( g.m_param ); } ),
            dst.m_gestures.end() );
        auto cut = [&]( std::vector<std::pair<double, int>> &v )
        {
            v.erase( std::remove_if( v.begin(), v.end(),
                                     [&]( const std::pair<double, int> &e ) { return e.first >= at - Eps; } ),
                     v.end() );
        };
        cut( dst.m_rootShifts );
        cut( dst.m_scaleShifts );
        cut( dst.m_chordShifts );
        cut( dst.m_harmonyShifts );
        cut( dst.m_kindShifts );
    }
    // Where dst leaves each of src's knobs: its latest move (in the order the engine reads them).
    std::vector<int> lastOf( static_cast<size_t>( n ), -1 );
    for ( size_t i = 0; i < dst.m_gestures.size(); ++i )
    {
        const Gesture &g = dst.m_gestures[i];
        if ( valid( g.m_param ) && g.m_beat <= at + Eps && owned( g.m_param ) )
            lastOf[static_cast<size_t>( g.m_param )] = static_cast<int>( i );
    }
    auto leftAt = [&]( int id )
    {
        const int i = lastOf[static_cast<size_t>( id )];
        return i < 0 ? 0.0f : gestureValue( dst.m_gestures[static_cast<size_t>( i )], at );
    };
    // src's settings at its start (the last move at beat 0 on each knob) and its next move on each knob.
    std::vector<int>    atZero( static_cast<size_t>( n ), -1 );
    std::vector<double> next( static_cast<size_t>( n ), 1e300 );
    for ( size_t i = 0; i < src.m_gestures.size(); ++i )
    {
        const Gesture &g = src.m_gestures[i];
        if ( !valid( g.m_param ) ) continue;
        if ( g.m_beat <= Eps )
            atZero[static_cast<size_t>( g.m_param )] = static_cast<int>( i );
        else
            next[static_cast<size_t>( g.m_param )] = std::min( next[static_cast<size_t>( g.m_param )], g.m_beat );
    }
    const double         glideBeats = 8.0 * BeatsPerBar;
    std::vector<Gesture> added;
    added.reserve( src.m_gestures.size() + 64 );
    // The master bus in a mix: dst's to its end, then a glide to where src has it at that point.
    auto held = [&]( int id ) { return mixing && rp.m_master[static_cast<size_t>( id )] != 0; };
    if ( mixing )
    {
        for ( int i = 0; i < ParamStore::moduleCount( ModuleE::MASTER ); ++i )
        {
            const int id = registry().id( ModuleE::MASTER, 0, i );
            bool      seen = lastOf[static_cast<size_t>( id )] >= 0;
            double    after = 1e300;
            for ( const Gesture &g : src.m_gestures )
            {
                if ( g.m_param != id ) continue;
                if ( g.m_beat < overlap - Eps )
                    seen = true;
                else
                    after = std::min( after, g.m_beat - overlap );
            }
            if ( !seen ) continue;
            const float from = leftAt( id ), to = src.gestureOffset( id, overlap );
            if ( from == to ) continue;
            const bool glide = !rp.m_discrete[static_cast<size_t>( id )];
            added.push_back( { id, end, glide ? std::min( glideBeats, after ) : 0.0, from, to,
                               glide ? GT::MINIMUM_JERK : GT::STEP, 3 } );
        }
    }
    // The knobs dst moved and src does not set: back to the knob itself.
    for ( int id = 0; id < n; ++id )
    {
        const int i = lastOf[static_cast<size_t>( id )];
        if ( i < 0 || atZero[static_cast<size_t>( id )] >= 0 || held( id ) ) continue;
        const Gesture &g = dst.m_gestures[static_cast<size_t>( i )];
        const float    v = gestureValue( g, at );
        const bool     moving = g.m_shape != GT::STEP && g.m_beat + g.m_length > at + Eps;
        if ( v == 0.0f && !moving ) continue;
        const bool glide = mixing && !rp.m_discrete[static_cast<size_t>( id )];
        added.push_back( { id, at, glide ? std::min( glideBeats, next[static_cast<size_t>( id )] ) : 0.0, v, 0.0f,
                           glide ? GT::MINIMUM_JERK : GT::STEP, 3 } );
    }
    for ( size_t i = 0; i < src.m_gestures.size(); ++i )
    {
        Gesture g = src.m_gestures[i];
        if ( valid( g.m_param ) && held( g.m_param ) && g.m_beat < overlap - Eps )
            continue;   // (the master bus, above)
        if ( mixing && valid( g.m_param ) && atZero[static_cast<size_t>( g.m_param )] == static_cast<int>( i ) )
        {
            // src's setting of the knob starts from where dst left it, and glides there over up to eight bars.
            g.m_from = leftAt( g.m_param );
            if ( ( g.m_shape == GT::STEP || g.m_length <= 0.0 ) && !rp.m_discrete[static_cast<size_t>( g.m_param )] &&
                 g.m_from != g.m_to )
            {
                g.m_shape = GT::MINIMUM_JERK;
                g.m_length = std::min( glideBeats, next[static_cast<size_t>( g.m_param )] );
            }
        }
        g.m_beat += at;
        added.push_back( g );
    }
    if ( drone )
    {
        // The drone's slide into the new key, slow: its glide opened a beat before and closed four bars after.
        const int glide = registry().id( ModuleE::DRONE, 0, lead::GLIDE );
        added.push_back( { glide, at - 1.0, 0.0, 0.0f, 1.0f, GT::STEP, 3 } );
        added.push_back( { glide, at + 4.0 * BeatsPerBar, 0.0, 1.0f, 0.0f, GT::STEP, 3 } );
    }
    dst.m_gestures.insert( dst.m_gestures.end(), added.begin(), added.end() );
    // The tempo: without an overlap src's own from its start; with one dst's to its end, then a ramp to src's, 16
    // bars for every 4 BPM (16 to 64 bars): the drift of a set, not a jump.
    if ( !mixing )
    {
        for ( const TempoPoint &tp : src.m_tempo.points() )
            dst.m_tempo.add( at + tp.m_beat, tp.m_bpm, tp.m_rampToNext );
    }
    else
    {
        const double from = dst.m_tempo.bpmAt( end ), to = src.m_tempo.bpmAt( 0.0 );
        const double rampEnd =
            end + std::clamp( std::ceil( std::abs( from - to ) / 4.0 ) * 16.0, 16.0, 64.0 ) * BeatsPerBar;
        if ( std::abs( from - to ) > 1e-6 )
        {
            dst.m_tempo.add( end, from, true );
            dst.m_tempo.add( rampEnd, to, false );
        }
        for ( const TempoPoint &tp : src.m_tempo.points() )
            if ( at + tp.m_beat > rampEnd + Eps ) dst.m_tempo.add( at + tp.m_beat, tp.m_bpm, tp.m_rampToNext );
    }
    for ( NoteEvent note : src.m_notes )
    {
        note.m_beat += at;
        dst.m_notes.push_back( note );
    }
    for ( RackEvent e : src.m_rack )
    {
        e.m_beat += at;
        dst.m_rack.push_back( e );
    }
    for ( Marker m : src.m_markers )
    {
        m.m_beat += at;
        dst.m_markers.push_back( m );
    }
    for ( const auto &r : src.m_rootShifts ) dst.m_rootShifts.push_back( { at + r.first, r.second + rootOffset } );
    for ( const auto &r : src.m_scaleShifts ) dst.m_scaleShifts.push_back( { at + r.first, r.second } );
    for ( const auto &r : src.m_chordShifts ) dst.m_chordShifts.push_back( { at + r.first, r.second } );
    for ( const auto &r : src.m_harmonyShifts.empty() ? src.m_chordShifts : src.m_harmonyShifts )
        dst.m_harmonyShifts.push_back( { at + r.first, r.second } );
    for ( const auto &r : src.m_kindShifts ) dst.m_kindShifts.push_back( { at + r.first, r.second } );
    for ( RowShape r : src.m_rowShapes )
    {
        // src's transposer lies in dst's bank: a display shows it there from dst's end.
        r.m_from = mixing && r.m_transposer ? std::max( r.m_from + at, end ) : r.m_from + at;
        dst.m_rowShapes.push_back( r );
    }
    std::stable_sort( dst.m_rowShapes.begin(), dst.m_rowShapes.end(),
                      []( const RowShape &a, const RowShape &b ) { return a.m_from < b.m_from; } );
    for ( SoundPick k : src.m_sounds )
    {
        k.m_beat += at;
        dst.m_sounds.push_back( k );
    }
    for ( KnobSet k : src.m_knobs )
    {
        k.m_beat += at;
        dst.m_knobs.push_back( k );
    }
    for ( LevelMark m : src.m_levels )
    {
        m.m_beat += at;
        m.m_peakBeat += at;
        dst.m_levels.push_back( m );
    }
    dst.m_lengthBeats = at + src.m_lengthBeats;
    dst.sort();
}

}   // namespace

void appendScore( Score &dst, const Score &src, int rootOffset )
{
    mixInto( dst, src, 0.0, rootOffset, -1 );
}

Score composeConcert( const ParamStore &p, uint64_t seed, double minutes, const Curation *curation )
{
    if ( p.getBool( p.id( ModuleE::COMPOSE, 0, compose::NIGHT_SET ) ) )
        return composeNightSet( p, seed, minutes, curation );
    const int    styleId = p.id( ModuleE::COMPOSE, 0, compose::STYLE );
    const StyleE from = static_cast<StyleE>( p.getInt( styleId ) );
    const int    morph = p.getInt( p.id( ModuleE::COMPOSE, 0, compose::MORPH_TO ) ) - 1;
    const bool morphing = morph >= 0 && morph < static_cast<int>( StyleE::COUNT ) && morph != static_cast<int>( from );
    // Journey (22.10.2026, a mix of the styles rather than one of them): the concert walks the night set's ladder from
    // the calmest to the most driving along its own arc -- Drift at its ends, Melodic where it is densest (60 %),
    // morphed between neighbours.
    const bool  journey = morph == static_cast<int>( StyleE::COUNT );
    const float arc = p.get( p.id( ModuleE::COMPOSE, 0, compose::CONCERT_ARC ) );
    const bool  shaped = morphing || journey || arc > 0.0f;
    ParamStore  q;   // the concert's own copy: a morphing concert changes compose.style from piece to piece
    q.copyValuesFrom( p );
    // The user's own style, where it is on, is where the concert starts (and what it morphs from).
    const StyleProfile start = customStyleOn( p ) ? customProfile( p, styleProfile( from ) ) : styleProfile( from );
    StyleProfile       prof = start;
    Rng                r;
    r.seed(
        mixSeed( seed, 99u + 131u * static_cast<uint64_t>( curation != nullptr ? curation->count( "concert" ) : 0 ) ) );
    Score  out;
    double elapsed = 0.0;
    int    shift = 0;
    // The album (the style guide's 6.5): its draws come only where it is on, so a concert without it stays as it was.
    const bool album = p.getBool( p.id( ModuleE::COMPOSE, 0, compose::ALBUM ) );
    const int  scaleId = p.id( ModuleE::COMPOSE, 0, compose::SCALE );
    const int  baseScale = p.getInt( scaleId );
    bool       middleDone = false;
    int        interludes = 0;
    // A piece of its own has a mode of its own, often (01.01.2027: a concert stayed in the first one's for hours). Drawn
    // from its style's, out of the three minor ones the chords are at home in; its own draws.
    Rng modes;
    modes.seed( mixSeed( seed, 0x6d6f6465u ) );   // "mode"
    for ( int i = 0; elapsed < minutes * 60.0 - 90.0 && i < 128; ++i )
    {
        if ( shaped )
        {
            // The profile at the share of the concert already played: between the two styles (the nearer one's
            // drums), then along the arc of tension.
            const float t = static_cast<float>( elapsed / ( minutes * 60.0 ) );
            prof = morphing ? morphProfile( start, styleProfile( static_cast<StyleE>( morph ) ), t ) : start;
            if ( morphing ) q.set( styleId, static_cast<float>( t < 0.5f ? static_cast<int>( from ) : morph ) );
            if ( journey )
            {
                static const StyleE Ladder[5] = { StyleE::DRIFT, StyleE::DOOM, StyleE::COSMIC, StyleE::MODERN,
                                                  StyleE::MELODIC };
                const float         x = std::clamp( 4.0f * concertArc( t ), 0.0f, 4.0f );
                const int           i = std::min( 3, static_cast<int>( x ) );
                prof = morphProfile( styleProfile( Ladder[i] ), styleProfile( Ladder[i + 1] ),
                                     x - static_cast<float>( i ) );
                q.set( styleId, static_cast<float>(
                                    static_cast<int>( Ladder[x - static_cast<float>( i ) < 0.5f ? i : i + 1] ) ) );
            }
            prof = arcProfile( prof, concertArc( t ) - 0.5f, arc );
        }
        const double left = minutes - elapsed / 60.0;
        double       m = prof.m_minutesLow + ( prof.m_minutesHigh - prof.m_minutesLow ) * r.uniform();
        if ( left - m < prof.m_minutesLow * 0.6 ) m = left;   // no short piece at the end: the last takes the rest
        m = std::max( 4.0, m );
        const bool   last = m >= left - 1e-9;
        StyleProfile own = prof;
        const bool   another = modes.uniform() < 0.5f;
        const int    mode = drawKeyAndScale( static_cast<StyleE>( q.getInt( styleId ) ), modes ).second;
        if ( baseScale <= 2 ) q.set( scaleId, static_cast<float>( i > 0 && another && mode <= 2 ? mode : baseScale ) );
        if ( album )
        {
            // The darkest piece where the concert's middle falls, an ethereal one at its end.
            const double total = minutes * 60.0;
            if ( !middleDone && !last && elapsed + m * 60.0 >= 0.5 * total )
            {
                middleDone = true;
                if ( baseScale <= 1 ) q.set( scaleId, 2.0f );
                own.m_darkness -= 0.12f;
                own.m_peakRows = std::min( Rows - 1, own.m_peakRows + 1 );
            }
            else if ( last && i > 0 )
            {
                if ( baseScale == 0 || baseScale == 2 ) q.set( scaleId, 1.0f );
                own.m_hallSeconds *= 1.3f;
                own.m_peakRows = std::max( 1, own.m_peakRows - 1 );
                own.m_drumsChance = 0.0f;
                own.m_leadIntensity *= 0.7f;
                own.m_darkness += 0.05f;
            }
        }
        Score piece =
            composePiece( q, mixSeed( seed, 1000 + static_cast<uint64_t>( i ) ), m, shift, curation,
                          "piece" + std::to_string( i + 1 ) + ".", album ? &own : ( shaped ? &prof : nullptr ) );
        for ( Marker &mk : piece.m_markers ) mk.m_text = "Stueck " + std::to_string( i + 1 ) + ": " + mk.m_text;
        if ( i == 0 )
        {
            out = piece;
            out.m_rootShifts.clear();
            out.m_scaleShifts.clear();
            out.m_chordShifts.clear();
            out.m_harmonyShifts.clear();
            out.m_kindShifts.clear();
            out.m_lengthBeats = 0.0;
            out.m_notes.clear();
            out.m_gestures.clear();
            out.m_rack.clear();
            out.m_markers.clear();
            out.m_rowShapes.clear();
            out.m_sounds.clear();
            out.m_knobs.clear();
            out.m_levels.clear();
        }
        const double before = out.m_tempo.secondsAt( out.m_lengthBeats );
        appendScore( out, piece, shift );
        elapsed += out.m_tempo.secondsAt( out.m_lengthBeats ) - before;
        // An interlude of three to five minutes between two long pieces, in the key of the one before.
        if ( album && !last )
        {
            const double im = 3.0 + 2.0 * r.uniform();
            if ( minutes * 60.0 - elapsed - im * 60.0 > prof.m_minutesLow * 60.0 * 0.8 )
            {
                q.set( scaleId, static_cast<float>( baseScale ) );
                Score inter =
                    composeInterlude( q, mixSeed( seed, 5000 + static_cast<uint64_t>( i ) ), im, shift, prof );
                ++interludes;
                for ( Marker &mk : inter.m_markers )
                    mk.m_text = "Zwischenspiel " + std::to_string( interludes ) +
                                ( mk.m_text == "Zwischenspiel" ? std::string() : ": " + mk.m_text );
                const double b0 = out.m_tempo.secondsAt( out.m_lengthBeats );
                appendScore( out, inter, shift );
                elapsed += out.m_tempo.secondsAt( out.m_lengthBeats ) - b0;
            }
        }
        // The next key: a fourth, a fifth, the relative, a tone.
        const int moves[5] = { 5, -5, 3, -2, 2 };
        shift += moves[r.below( 5 )];
        shift = pitchClass( shift + 6 ) - 6;
    }
    return out;
}

Score composeNightSet( const ParamStore &p, uint64_t seed, double minutes, const Curation *curation )
{
    const int styleId = p.id( ModuleE::COMPOSE, 0, compose::STYLE );
    const int bpmId = p.id( ModuleE::COMPOSE, 0, compose::BPM );
    const int tempoId = p.id( ModuleE::COMPOSE, 0, compose::STYLE_TEMPO );
    // The styles from the calmest to the most driving (tempo, pulse, density): the ladder the night climbs and
    // descends, a rung at a time, so that two neighbours are near in tempo and in energy.
    static const StyleE Ladder[5] = { StyleE::DRIFT, StyleE::DOOM, StyleE::COSMIC, StyleE::MODERN, StyleE::MELODIC };
    const StyleE        first = static_cast<StyleE>( std::clamp( p.getInt( styleId ), 0, 4 ) );
    int                 rung = 0;
    for ( int k = 0; k < 5; ++k )
        if ( Ladder[k] == first ) rung = k;
    Rng r;
    r.seed( mixSeed( seed,
                     0x4e5u + 131u * static_cast<uint64_t>( curation != nullptr ? curation->count( "night" ) : 0 ) ) );
    const double total = std::max( 30.0, minutes ) * 60.0;
    // The waves of the style guide's 6.3: the energy rises and falls over 80 to 120 minutes, on the night's own arc.
    const double period = ( 80.0 + 40.0 * static_cast<double>( r.uniform() ) ) * 60.0;
    Score        out;
    int          shift = 0, overlapIn = 0, introIn = 0, entryIn = 0, run = 1;
    double       elapsed = 0.0, endBpm = 120.0;
    for ( int i = 0; i < 160 && elapsed < total - 60.0; ++i )
    {
        const float t = static_cast<float>( elapsed / total );
        if ( i > 0 )
        {
            const double wave = 0.5 - 0.5 * std::cos( 6.283185307179586 * elapsed / period );
            const double target = 4.0 * ( 0.55 * static_cast<double>( concertArc( t ) ) + 0.45 * wave ) +
                                  static_cast<double>( r.uniform() ) - 0.5;
            const int    want = std::clamp( static_cast<int>( std::lround( target ) ), 0, 4 );
            int          step = std::clamp( want - rung, -1, 1 );
            // Never a third piece of one style in a row.
            if ( step == 0 && run >= 2 ) step = rung == 0 ? 1 : ( rung == 4 ? -1 : ( r.uniform() < 0.5f ? 1 : -1 ) );
            run = step == 0 ? run + 1 : 1;
            rung += step;
        }
        // The length: eight to fifteen minutes; no short piece at the end, the last one takes the rest.
        const double inSeconds = overlapIn * BeatsPerBar * 60.0 / endBpm;
        const double left = ( total - elapsed + inSeconds ) / 60.0;
        double       m = 8.0 + 7.0 * static_cast<double>( r.uniform() );
        if ( left - m < 6.0 ) m = left;
        m = std::max( 6.0, m );
        const bool last = m >= left - 1e-9;
        // The mix into the next piece: its intro of 8, 12 or 16 bars, its bass alone for 8, then its main sequence
        // filling up for 16 more over this one's outro -- 32 to 40 bars together.
        const int    introNext = 8 + 4 * r.below( 3 ), entryNext = 8;
        const int    overlapOut = last ? 0 : introNext + entryNext + 16;
        const StyleE style = Ladder[rung];
        StyleProfile prof = arcProfile( styleProfile( style ), concertArc( t ) - 0.5f, 0.5f );
        prof.m_peakRows = std::min( prof.m_peakRows, Rows / 2 );   // one bank of rows: the neighbour plays on the other
        // The DJ's gain: Doom and Drift, measured 2.3 dB under the others, half of that nearer to them.
        if ( style == StyleE::DOOM || style == StyleE::DRIFT ) prof.m_levelDb += 1.2f;
        prof.m_introBars = introIn;   // over the last one's outro
        prof.m_entryBars = introIn > 0 ? entryIn : 0;
        prof.m_codaBars = overlapOut;
        prof.m_djOutro = overlapOut > 0;
        prof.m_bassHandover = introNext;
        prof.m_mainHandover = introNext + entryNext;
        ParamStore q;
        q.copyValuesFrom( p );
        q.set( styleId, static_cast<float>( style ) );
        if ( i > 0 )
        {
            // The tempo the last piece ended in, a little faster or slower, within the style's range: the mix is
            // beat-matched, and a style of another range ramps there after the handover.
            q.set( tempoId, 0.0f );
            q.set( bpmId,
                   static_cast<float>( std::clamp(
                       std::round( endBpm - 2.0 + 6.0 * static_cast<double>( r.uniform() ) ),
                       static_cast<double>( prof.m_bpmLow ) - 6.0, static_cast<double>( prof.m_bpmHigh ) + 6.0 ) ) );
        }
        const int bank = i % 2;
        if ( bank == 1 ) swapBanks( q );
        Score piece = composePiece( q, mixSeed( seed, 1000 + static_cast<uint64_t>( i ) ), m, shift, curation,
                                    "piece" + std::to_string( i + 1 ) + ".", &prof );
        if ( bank == 1 ) toOtherBank( piece );
        for ( Marker &mk : piece.m_markers )
            mk.m_text = "Stueck " + std::to_string( i + 1 ) + " (" + prof.m_name + "): " + mk.m_text;
        if ( i == 0 )
        {
            out = piece;
            out.m_rootShifts.clear();
            out.m_scaleShifts.clear();
            out.m_chordShifts.clear();
            out.m_harmonyShifts.clear();
            out.m_kindShifts.clear();
            out.m_lengthBeats = 0.0;
            out.m_notes.clear();
            out.m_gestures.clear();
            out.m_rack.clear();
            out.m_markers.clear();
            out.m_rowShapes.clear();
            out.m_sounds.clear();
            out.m_knobs.clear();
            out.m_levels.clear();
        }
        mixInto( out, piece, overlapIn * BeatsPerBar, shift, bank );
        elapsed = out.m_tempo.secondsAt( out.m_lengthBeats );
        endBpm = out.m_tempo.bpmAt( out.m_lengthBeats );
        overlapIn = overlapOut;
        introIn = introNext;
        entryIn = entryNext;
        if ( last ) break;
        // The next key, as a DJ mixes harmonically: a fourth or a fifth, now and then a minor third.
        const int moves[6] = { 5, -5, 5, -5, 3, -3 };
        shift = pitchClass( shift + moves[r.below( 6 )] + 6 ) - 6;
    }
    return out;
}

}   // namespace eph
