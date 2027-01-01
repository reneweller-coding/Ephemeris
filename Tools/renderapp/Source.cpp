/**
 * @file Source.cpp
 * @brief Ephemeris Sets: the render app's source for Ephemeris -- its five styles, each composed into a piece or a
 *        concert with the dice of the moment, and the sets the player saved (.ephset files in Documents/Ephemeris, its
 *        subfolders too), each played back exactly: its seed, its lengths, its rerolls, its knobs.
 *
 * A rendering is what eph_render writes for the same seed and knobs: composed (composePiece, or composeConcert),
 * levelled (levelScore), the engine prepared at 48 kHz with blocks of 512 and loaded (the composer's sounds onto the
 * knobs, unless a saved set holds them), twenty seconds after the end for the rooms, faded in over two seconds and out
 * over the last ten (exportFade). The lengths in the table are the composed ones; the levelling renders the loudest
 * part of every piece first.
 * @author Rene Weller
 */
#include "RenderKit.h"
#include "eph/Cue.h"
#include "eph/Engine.h"
#include "eph/FactorySets.h"
#include "eph/Leveler.h"
#include "eph/Loudness.h"
#include "eph/Params.h"
#include "eph/SetFile.h"
#include "eph/compose/Composer.h"
#include "eph/compose/Style.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>

namespace
{

constexpr double Rate = 48000.0;      ///< the files' rate
constexpr int    EngineBlock = 512;   ///< the engine's block (eph_render's)
constexpr double Tail = 20.0;         ///< s after the end, for the rooms (eph_render's)
constexpr int    Singers = 6;         ///< the tape choir's singers per key (eph_render's)
/** @brief The panel's "What": a piece, or a concert of so many minutes. */
const double ConcertMinutes[] = { 0.0, 30.0, 60.0, 90.0, 120.0, 180.0 };
/** @brief The panel's piece lengths, minutes (compose.piece_minutes); 0: as long as the style's pieces are. */
const double PieceMinutes[] = { 0.0, 10.0, 16.0, 20.0, 25.0, 30.0, 40.0 };

/** @brief A saved set as the table shows it. */
struct Saved
{
    juce::File    m_file;            ///< the .ephset
    std::string   m_style;           ///< its style
    double        m_concert = 0.0;   ///< its concert length, minutes (0: a piece)
    std::uint64_t m_seed = 1;        ///< its seed
};

/** @brief What a row is: a style, or a saved set. */
struct Row
{
    int   m_style = -1;     ///< the style (StyleE), -1 for a set
    bool  m_mix = false;    ///< a concert through all five styles (compose.morph_to Journey, 22.10.2026)
    int   m_factory = -1;   ///< the factory concert (eph/FactorySets.h), -1 for none
    Saved m_saved;          ///< the saved set
};

/** @brief The knobs and the rest a composition needs. */
struct Setup
{
    std::uint64_t m_seed = 1;             ///< the seed
    double        m_minutes = 0.0;        ///< a piece's length (0: the style's)
    double        m_concert = 0.0;        ///< a concert's length (0: a piece)
    eph::Curation m_curation;             ///< the rerolls
    bool          m_soundsKept = false;   ///< the knobs hold the composer's sounds (a saved set)
};

/**
 * @brief The knobs of a row: a style with the panel's lengths, or a set's own (the factory's, or a saved one).
 * @param[in,out] p     the knobs (fresh)
 * @param[in]     row   the row
 * @param[in]     r     the request
 * @param[in]     seed  the dice for a style (renderkit::seedFor)
 * @param[out]    out   receives the seed, the lengths, the rerolls
 * @param[out]    why   receives why a saved set cannot be read
 * @return false when it cannot be set up
 */
bool knobsOf( eph::ParamStore &p, const Row &row, const renderkit::Request &r, std::uint64_t seed, Setup &out,
              juce::String &why )
{
    using namespace eph;
    if ( row.m_style >= 0 )
    {
        p.set( p.id( ModuleE::COMPOSE, 0, compose::STYLE ), static_cast<float>( row.m_style ) );
        out.m_seed = seed;
        out.m_minutes = PieceMinutes[std::clamp( r.option( "piece", 0 ), 0, 6 )];
        out.m_concert = ConcertMinutes[std::clamp( r.option( "what" ), 0, 5 )];
        if ( row.m_mix )
        {
            // A mix of the styles is a concert (an hour where the panel says a piece) that walks all five along its arc.
            if ( out.m_concert <= 0.0 ) out.m_concert = 60.0;
            p.set( p.id( ModuleE::COMPOSE, 0, compose::MORPH_TO ), 6.0f );
        }
        return true;
    }
    SetFile     sf;
    std::string error;
    const bool  read = row.m_factory >= 0 ? loadSetText( factorySet( row.m_factory ).m_text, sf, p, &error )
                                          : loadSet( row.m_saved.m_file.getFullPathName().toRawUTF8(), sf, p, &error );
    if ( !read )
    {
        why = error;
        return false;
    }
    out.m_seed = sf.m_seed;
    out.m_minutes = sf.m_minutes > 0.0 ? sf.m_minutes : p.get( p.id( ModuleE::COMPOSE, 0, compose::PIECE_MINUTES ) );
    out.m_concert = sf.m_concert > 0.0 ? sf.m_concert : p.get( p.id( ModuleE::COMPOSE, 0, compose::CONCERT_MINUTES ) );
    out.m_curation = sf.m_curation;
    out.m_soundsKept = sf.m_soundsInParams;
    return true;
}

/**
 * @brief Composes what the setup asks for, as eph_render does: a concert when its length is above 0, else a piece.
 * @param[in] p  the knobs
 * @param[in] s  the setup
 * @return the score
 */
eph::Score compose( const eph::ParamStore &p, const Setup &s )
{
    return s.m_concert > 0.0 ? eph::composeConcert( p, s.m_seed, s.m_concert, &s.m_curation )
                             : eph::composePiece( p, s.m_seed, s.m_minutes, 0, &s.m_curation );
}

/**
 * @brief A score's time line (renderkit::CueSheet): its phases as Kaleidoscope's sections (the atmosphere an intro,
 *        the entry and the bridge a groove, the build, the lead and the peak drops -- the peak lands as one --, the
 *        breakdown a break, the coda an outro), the roots the transposer moves to, a bar every four beats; the chapters
 *        a concert's pieces (a night set's with their style), or a piece's phases.
 * @param[out] sheet    receives it
 * @param[in]  score    the score
 * @param[in]  concert  pieces, not one
 */
void buildTimeline( renderkit::CueSheet &sheet, const eph::Score &score, bool concert )
{
    struct Kind
    {
        const char *m_phase, *m_kind, *m_title;
        double      m_energy;
        bool        m_drop;
    };
    static const Kind Kinds[] = {
        { "ATMOSPHERE", "Intro", "Atmosphere", 0.2, false },
        { "ENTRY", "Groove", "Entry", 0.45, false },
        { "BUILD", "Build", "Build", 0.6, false },
        { "LEAD", "Drop", "Lead", 0.75, false },
        { "PEAK", "Drop", "Peak", 0.95, true },
        { "BREAKDOWN", "Break", "Breakdown", 0.35, false },
        { "BRIDGE", "Groove", "Bridge", 0.5, false },
        { "CODA", "Outro", "Coda", 0.3, false },
    };
    const eph::TempoMap &tm = score.m_tempo;
    for ( const eph::CueMark &m : eph::cueMarksOf( score ) )
    {
        const double at = tm.secondsAt( m.m_beat );
        if ( m.m_kind == eph::CueKindE::KEY && m.m_text[0] != 0 )
            sheet.key( at, m.m_text );
        else if ( m.m_kind == eph::CueKindE::PHASE )
            for ( const Kind &k : Kinds )
                if ( juce::String( m.m_text ).equalsIgnoreCase( k.m_phase ) )
                {
                    sheet.section( at, k.m_kind, k.m_energy, k.m_drop );
                    if ( !concert ) sheet.chapter( at, k.m_title );
                }
    }
    if ( concert )
    {   // a piece's markers begin "Stueck 2: ..." (a night set's "Stueck 2 (Cosmic): ..."): a chapter at its first
        int last = 0;
        for ( const eph::Marker &mk : score.m_markers )
        {
            const juce::String text( mk.m_text );
            if ( !text.startsWith( "Stueck " ) ) continue;
            const int n = text.substring( 7 ).getIntValue();
            if ( n == last ) continue;
            last = n;
            const juce::String style =
                text.fromFirstOccurrenceOf( "(", false, false ).upToFirstOccurrenceOf( ")", false, false );
            sheet.chapter( tm.secondsAt( mk.m_beat ),
                           "Piece " + juce::String( n ) + ( style.isNotEmpty() ? ", " + style : "" ) );
        }
    }
    sheet.grid( [&tm]( double b ) { return tm.secondsAt( b ); }, score.m_lengthBeats );
}

/** @brief A piece or a concert being rendered: the engine offline, levelled first, faded at both ends. */
class EphemerisRendering : public renderkit::Rendering
{
public:
    /**
     * @brief Composes, levels and loads.
     * @param[in]  row   the row
     * @param[in]  r     the request
     * @param[in]  seed  the dice for a style (renderkit::seedFor)
     * @param[out] why   receives why it cannot be rendered
     */
    EphemerisRendering( const Row &row, const renderkit::Request &r, std::uint64_t seed, juce::String &why )
    {
        using namespace eph;
        m_engine = std::make_unique<Engine>();
        m_engine->setTapeSingers( Singers );
        ParamStore &p = m_engine->params();
        Setup       s;
        if ( !knobsOf( p, row, r, seed, s, why ) )
        {
            m_engine.reset();
            return;
        }
        Score score = compose( p, s );
        buildTimeline( m_sheet, score, s.m_concert > 0.0 );
        levelScore( score, p );   // every piece as loud as its style means (Leveler.h), as the plugin does
        m_engine->prepare( Rate, EngineBlock );
        m_engine->load( score, !s.m_soundsKept );
        m_seconds = m_engine->lengthSeconds() + Tail;
        m_frames = static_cast<std::int64_t>( std::llround( m_seconds * Rate ) );
        for ( const Marker &m : score.m_markers )
            m_marks.push_back( { score.m_tempo.secondsAt( m.m_beat ), juce::String( m.m_text ) } );
    }
    /** @brief Whether it could be set up. @return true when it renders */
    bool ok() const { return m_engine != nullptr; }
    double seconds() const override { return m_seconds; }
    void render( float *left, float *right, int frames ) override
    {
        for ( int done = 0; done < frames; )
        {   // in the engine's own blocks, as eph_render renders
            const int n = std::min( EngineBlock, frames - done );
            m_engine->process( left + done, right + done, n );
            done += n;
        }
        for ( int i = 0; i < frames; ++i )
        {   // eph_render's export fade: in over two seconds, out over the last ten
            const float g = eph::exportFade( m_done + i, m_frames, Rate );
            left[i] *= g;
            right[i] *= g;
        }
        m_done += frames;
        const std::lock_guard<std::mutex> hold( m_lock );
        m_time = static_cast<double>( m_done ) / Rate;
    }
    juce::String now() const override
    {
        const std::lock_guard<std::mutex> hold( m_lock );
        juce::String                      s;
        for ( const auto &[at, what] : m_marks )
            if ( at <= m_time ) s = what;
        return s;
    }

    void timeline( renderkit::CueSheet &sheet ) const override { sheet = m_sheet; }
    void listen() override { m_engine->setListening( true ); }
    int sounding( eph::ScoreNote *notes, int most, eph::ScoreLayer *layers ) override
    {
        return m_engine->sounding( notes, most, layers );
    }

private:
    renderkit::CueSheet                          m_sheet;           ///< its time line, as composed
    std::unique_ptr<eph::Engine>                 m_engine;          ///< the instrument offline
    double                                       m_seconds = 0.0;   ///< the length
    std::int64_t                                 m_frames = 0;      ///< the length in samples
    std::int64_t                                 m_done = 0;        ///< samples rendered
    std::vector<std::pair<double, juce::String>> m_marks;           ///< s -> the marker that begins there
    mutable std::mutex                           m_lock;            ///< guards m_time
    double                                       m_time = 0.0;      ///< s rendered
};

/** @brief Ephemeris' styles and saved sets for the render app. */
class EphemerisSource : public renderkit::Source
{
public:
    juce::String product() const override { return "Ephemeris"; }
    juce::String title() const override { return "Ephemeris Sets"; }
    juce::String subtitle() const override { return "Render pieces and concerts into files, faster than real time"; }
    juce::String noun() const override { return "set"; }
    renderkit::Palette palette() const override
    {
        renderkit::Palette c;
        c.m_back = juce::Colour( 0xff0b0e14 );
        c.m_panel = juce::Colour( 0xff1a2029 );
        c.m_row = juce::Colour( 0xff141920 );
        c.m_raised = juce::Colour( 0xff222a36 );
        c.m_edge = juce::Colour( 0xff2c3544 );
        c.m_chosen = juce::Colour( 0xff3d3424 );
        c.m_text = juce::Colour( 0xffe8dfcc );
        c.m_dim = juce::Colour( 0xff8e949f );
        c.m_accent = juce::Colour( 0xffe8a948 );
        return c;
    }
    std::vector<renderkit::Column> columns() const override
    {
        return { { "Kind", 90, false }, { "Style", 110, false }, { "Tempo", 110, true } };
    }
    std::vector<renderkit::Item> list() override
    {
        using namespace eph;
        std::vector<renderkit::Item> out;
        auto                         add = [&out, this]( renderkit::Item &&item, Row &&row )
        {
            const std::lock_guard<std::mutex> hold( m_lock );
            item.m_index = static_cast<int>( m_store.size() );
            m_store.push_back( std::make_shared<const Row>( std::move( row ) ) );
            out.push_back( std::move( item ) );
        };
        for ( int s = 0; s < static_cast<int>( StyleE::COUNT ); ++s )
        {
            const StyleProfile &prof = styleProfile( static_cast<StyleE>( s ) );
            renderkit::Item     item;
            item.m_name = StyleNames[s];
            item.m_kind = "Style";
            item.m_cells.add( "Style" );
            item.m_cells.add( StyleNames[s] );
            item.m_cells.add( juce::String( prof.m_bpmLow, 0 ) + " .. " + juce::String( prof.m_bpmHigh, 0 ) + " BPM" );
            item.m_keys = { std::nan( "" ), std::nan( "" ), static_cast<double>( prof.m_bpmLow ) };
            Row row;
            row.m_style = s;
            add( std::move( item ), std::move( row ) );
        }
        {
            // A mix of the styles (22.10.2026): a concert from Drift up to Melodic where it is densest, and back.
            renderkit::Item item;
            item.m_name = "All five styles";
            item.m_kind = "Mix";
            item.m_cells.add( "Mix" );
            item.m_cells.add( "Drift .. Melodic" );
            item.m_cells.add( "92 .. 132 BPM" );
            item.m_keys = { std::nan( "" ), std::nan( "" ), 92.0 };
            item.m_detail = "mix all styles journey concert";
            Row row;
            row.m_style = static_cast<int>( StyleE::DRIFT );
            row.m_mix = true;
            add( std::move( item ), std::move( row ) );
        }
        // the factory's concerts (eph/FactorySets.h): played as they are, the dice their own
        for ( int i = 0; i < numFactorySets(); ++i )
        {
            const FactorySet &f = factorySet( i );
            renderkit::Item   item;
            item.m_name = f.m_name;
            item.m_kind = "Factory set";
            item.m_dice = false;
            item.m_cells.add( f.m_group );
            item.m_cells.add( f.m_section );
            item.m_cells.add( {} );
            item.m_keys = { std::nan( "" ), std::nan( "" ), std::nan( "" ) };
            item.m_detail = juce::String( f.m_note ) + " " + f.m_group + " " + f.m_section;
            Row row;
            row.m_factory = i;
            add( std::move( item ), std::move( row ) );
        }
        const juce::File docs =
            juce::File::getSpecialLocation( juce::File::userDocumentsDirectory ).getChildFile( "Ephemeris" );
        juce::Array<juce::File> files = docs.findChildFiles( juce::File::findFiles, true, "*.ephset" );
        files.sort();
        for ( const juce::File &f : files )
        {
            ParamStore  p;
            SetFile     sf;
            std::string error;
            if ( !loadSet( f.getFullPathName().toRawUTF8(), sf, p, &error ) ) continue;
            Row row;
            row.m_saved.m_file = f;
            row.m_saved.m_style = StyleNames[std::clamp( p.getInt( p.id( ModuleE::COMPOSE, 0, compose::STYLE ) ), 0,
                                                         static_cast<int>( StyleE::COUNT ) - 1 )];
            row.m_saved.m_concert =
                sf.m_concert > 0.0 ? sf.m_concert : p.get( p.id( ModuleE::COMPOSE, 0, compose::CONCERT_MINUTES ) );
            row.m_saved.m_seed = sf.m_seed;
            renderkit::Item item;
            item.m_name = f.getFileNameWithoutExtension();
            item.m_kind = "Yours";
            item.m_dice = false;
            item.m_cells.add( row.m_saved.m_concert > 0.0 ? "Your concert" : "Your piece" );
            item.m_cells.add( juce::String( row.m_saved.m_style ) );
            item.m_cells.add( {} );
            item.m_keys = { std::nan( "" ), std::nan( "" ), std::nan( "" ) };
            item.m_detail = f.getRelativePathFrom( docs );
            add( std::move( item ), std::move( row ) );
        }
        return out;
    }
    std::vector<renderkit::Option> options() const override
    {
        return { { "what",
                   "What",
                   "A single piece, or a concert: pieces one after another, the style wandering where the knobs say.",
                   { "A piece", "Concert, 30 min", "Concert, 1 hour", "Concert, 90 min", "Concert, 2 hours",
                     "Concert, 3 hours" },
                   0,
                   true },
                 { "piece",
                   "Piece",
                   "A single piece's length (compose.piece_minutes); a concert's pieces take their own.",
                   { "By style", "10 min", "16 min", "20 min", "25 min", "30 min", "40 min" },
                   0,
                   true } };
    }
    bool applies( const renderkit::Item &item, const juce::String &key ) const override
    {
        const std::shared_ptr<const Row> rw = row( item );
        return rw->m_style >= 0 && !( rw->m_mix && key == "piece" );   // a saved set brings its own; a mix is a concert
    }
    double length( const renderkit::Item &item, const renderkit::Request &r ) override
    {
        if ( const int f = row( item )->m_factory; f >= 0 && eph::factorySet( f ).m_seconds > 0.0 )
            return eph::factorySet( f ).m_seconds;   // measured when the bank was made (Tools/sets/make_sets.py)
        eph::ParamStore p;
        Setup           s;
        juce::String    why;
        if ( !knobsOf( p, *row( item ), r, renderkit::seedFor( item, r ), s, why ) ) return 0.0;
        const eph::Score score = compose( p, s );
        return score.m_tempo.secondsAt( score.m_lengthBeats ) + Tail;
    }
    juce::String describe( const renderkit::Item &item, const renderkit::Request &r ) override
    {
        const std::shared_ptr<const Row> rw = row( item );
        if ( rw->m_factory >= 0 )
        {
            const eph::FactorySet &f = eph::factorySet( rw->m_factory );
            return juce::String( "A concert of the factory: " ) + f.m_group + ", " + f.m_section + "\n" + f.m_note;
        }
        if ( rw->m_style < 0 )
        {
            const Saved &s = rw->m_saved;
            return juce::String( "Your " ) +
                   ( s.m_concert > 0.0 ? "concert of " + juce::String( s.m_concert, 0 ) + " min"
                                       : juce::String( "piece" ) ) +
                   ", " + juce::String( s.m_style ) + "\nseed " + juce::String( static_cast<juce::int64>( s.m_seed ) ) +
                   ", played as you saved it";
        }
        if ( rw->m_mix )
        {
            const int what = std::clamp( r.option( "what" ), 0, 5 );
            return juce::String( "A mix of all five styles: a concert of " ) +
                   juce::String( what > 0 ? ConcertMinutes[what] : 60.0, 0 ) +
                   " minutes along its arc, from Drift over Doom, Cosmic and Modern up to Melodic where it is "
                   "densest, and back (Morph To Journey)";
        }
        const eph::StyleProfile &prof = eph::styleProfile( static_cast<eph::StyleE>( rw->m_style ) );
        const int                what = std::clamp( r.option( "what" ), 0, 5 );
        juce::String s = juce::String( eph::StyleNames[rw->m_style] ) + ", " + juce::String( prof.m_bpmLow, 0 ) +
                         " .. " + juce::String( prof.m_bpmHigh, 0 ) + " BPM\n";
        const double minutes = PieceMinutes[std::clamp( r.option( "piece", 0 ), 0, 6 )];
        if ( what == 0 )
            s << "A piece of "
              << ( minutes > 0.0 ? "about " + juce::String( minutes, 0 )
                                 : juce::String( prof.m_minutesLow, 0 ) + " to " + juce::String( prof.m_minutesHigh, 0 ) )
              << " minutes, twenty seconds of its rooms after it";
        else
            s << "A concert of " << juce::String( ConcertMinutes[what], 0 ) << " minutes, from "
              << eph::StyleNames[rw->m_style];
        return s;
    }
    std::unique_ptr<renderkit::Rendering> open( const renderkit::Item &item, const renderkit::Request &r,
                                                juce::String &why ) override
    {
        auto rendering = std::make_unique<EphemerisRendering>( *row( item ), r, renderkit::seedFor( item, r ), why );
        if ( !rendering->ok() ) return nullptr;
        return rendering;
    }
    juce::String testItem() const override { return "Cosmic"; }

private:
    /**
     * @brief A row's style or saved set.
     * @param[in] item  the row
     * @return it (shared: a rendering may outlive a Refresh)
     */
    std::shared_ptr<const Row> row( const renderkit::Item &item ) const
    {
        const std::lock_guard<std::mutex> hold( m_lock );
        return m_store[static_cast<size_t>( item.m_index )];
    }
    mutable std::mutex                      m_lock;    ///< guards m_store
    std::vector<std::shared_ptr<const Row>> m_store;   ///< every row listed (only ever added to)
};

}   // namespace

std::unique_ptr<renderkit::Source> renderkit::makeSource()
{
    return std::make_unique<EphemerisSource>();
}
