/**
 * @file Guitar.cpp
 * @brief The guitar's parts and its fingering (Guitar.h).
 * @author Rene Weller
 */
#include "eph/compose/Guitar.h"
#include "eph/Dsp.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace eph
{

namespace
{

constexpr int Styles = 5;   ///< Cosmic, Doom, Melodic, Modern, Drift

/// How likely a piece has a guitar, by style: at home in the Melodic and Cosmic schools, a guest in the Doom.
constexpr float Chance[Styles] = { 0.35f, 0.15f, 0.4f, 0.3f, 0.25f };
/// How its parts share out, by style: line, pulse, swell.
constexpr float Share[Styles][3] = {
    { 0.45f, 0.3f, 0.25f }, { 0.3f, 0.0f, 0.7f }, { 0.6f, 0.25f, 0.15f }, { 0.35f, 0.5f, 0.15f }, { 0.0f, 0.25f, 0.75f }
};
constexpr int    Lowest = 40;          ///< the open low string, standard tuning
constexpr int    Highest = 86;         ///< the 22nd fret of the high string
constexpr double Close = 0.05;         ///< beats within which notes begin together
constexpr double SwellLeast = 4.0;     ///< the shortest chord a swell has time for, beats
constexpr double BarsForPulse = 8.0;   ///< the shortest stretch the pulse takes over

/** @brief A stretch of the piece in beats. */
using SpanT = std::pair<double, double>;

/**
 * @brief Whether a note begins inside a stretch.
 * @param[in] n  the note
 * @param[in] s  the stretch
 * @return true when it does
 */
bool inside( const NoteEvent &n, const SpanT &s )
{
    return n.m_beat >= s.first - 1e-9 && n.m_beat < s.second - 1e-9;
}

/**
 * @brief The lead's sections taken over: all of them, or every other one.
 * @param[in,out] score  the score
 * @param[in]     form   the form
 * @param[in,out] rng    the guitar's stream
 * @return the notes it got
 */
int takeLine( Score &score, const PieceForm &form, Rng &rng )
{
    std::vector<SpanT> sections;
    for ( const Section &sec : form.m_sections )
    {
        if ( sec.m_type != SectionTypeE::LEAD && sec.m_type != SectionTypeE::PEAK ) continue;
        const SpanT span{ sec.m_beat, sec.m_beat + sec.m_length };
        if ( std::any_of( score.m_notes.begin(), score.m_notes.end(),
                          [&]( const NoteEvent &n ) { return n.m_part == PartE::LEAD && inside( n, span ); } ) )
            sections.push_back( span );
    }
    const bool   all = sections.size() < 2 || rng.uniform() < 0.4f;
    const size_t first = rng.uniform() < 0.5f ? 0 : 1;
    int          count = 0;
    for ( size_t i = 0; i < sections.size(); ++i )
    {
        if ( !all && i % 2 != first ) continue;
        std::vector<NoteEvent *> line;
        for ( NoteEvent &n : score.m_notes )
            if ( n.m_part == PartE::LEAD && inside( n, sections[i] ) ) line.push_back( &n );
        std::sort( line.begin(), line.end(),
                   []( const NoteEvent *a, const NoteEvent *b ) { return a->m_beat < b->m_beat; } );
        const NoteEvent *last = nullptr;
        for ( NoteEvent *n : line )
        {
            n->m_part = PartE::GUITAR;
            n->m_artic = 0;
            // The lead's glide from below: the string slides on to the note, not picked again.
            const bool glide = last != nullptr && last->m_slide && n->m_beat - last->m_beat < 0.5;
            const bool step = last != nullptr && n->m_pitch - last->m_pitch > 0 && n->m_pitch - last->m_pitch <= 2;
            if ( glide )
                n->m_artic |= artic::SLIDE;
            else if ( step && n->m_length >= 1.0 && rng.uniform() < 0.3f )
                n->m_artic |= artic::BEND;
            if ( n->m_length >= 0.9 ) n->m_artic |= artic::VIBRATO;
            last = n;
            ++count;
        }
    }
    return count;
}

/**
 * @brief A counter row taken over for a build or the peak, muted, the accents open.
 * @param[in,out] score     the score
 * @param[in]     form      the form
 * @param[in]     counters  how many counter rows play
 * @param[in,out] rng       the guitar's stream
 * @return the notes it got
 */
int takePulse( Score &score, const PieceForm &form, int counters, Rng &rng )
{
    // The stretches: for every phase its last build or its peak, now and then both.
    std::vector<SpanT> spans;
    for ( int ph = 0; ph < static_cast<int>( form.m_phaseBpm.size() ); ++ph )
    {
        const Section *build = nullptr, *peak = form.find( SectionTypeE::PEAK, ph );
        for ( const Section &sec : form.m_sections )
            if ( sec.m_phase == ph && sec.m_type == SectionTypeE::BUILD ) build = &sec;
        const float draw = rng.uniform();
        for ( const Section *sec : { draw < 0.7f ? build : nullptr, draw >= 0.4f ? peak : nullptr } )
            if ( sec != nullptr && sec->m_length >= BarsForPulse * BeatsPerBar )
                spans.push_back( { sec->m_beat, sec->m_beat + sec->m_length } );
    }
    // The rows after the main sequence first; the main sequence itself only where there is no other.
    std::vector<int> rows;
    for ( int k = 2; k <= counters; ++k ) rows.push_back( k );
    for ( size_t i = rows.size(); i > 1; --i )
        std::swap( rows[i - 1], rows[static_cast<size_t>( rng.below( static_cast<int>( i ) ) )] );
    if ( counters >= 1 ) rows.push_back( 1 );
    for ( int row : rows )
    {
        std::vector<NoteEvent *> notes;
        std::vector<int>         pitches;
        for ( NoteEvent &n : score.m_notes )
            for ( const SpanT &span : spans )
                if ( n.m_part == rowPart( row ) && n.m_velocity > 0.0f && inside( n, span ) )
                {
                    notes.push_back( &n );
                    pitches.push_back( n.m_pitch );
                    break;
                }
        if ( notes.size() < 32 ) continue;
        std::sort( pitches.begin(), pitches.end() );
        // By octaves to where a hand plays such a figure, the middle of it around A3.
        const int middle = pitches[pitches.size() / 2];
        const int shift = 12 * static_cast<int>( std::lround( ( 57 - middle ) / 12.0 ) );
        if ( pitches.front() + shift < Lowest || pitches.back() + shift > Highest ) continue;
        std::sort( notes.begin(), notes.end(),
                   []( const NoteEvent *a, const NoteEvent *b ) { return a->m_beat < b->m_beat; } );
        for ( size_t i = 0; i < notes.size(); ++i )
        {
            NoteEvent   &n = *notes[i];
            const double next = i + 1 < notes.size() ? notes[i + 1]->m_beat - n.m_beat : 1.0;
            n.m_part = PartE::GUITAR;
            n.m_pitch += shift;
            n.m_bright = n.m_decay = 0.0f;
            n.m_slide = false;
            n.m_artic = n.m_accent ? uint8_t{ 0 } : artic::PALM;
            // An open accent rings on to the next note, a muted one is as short as the row had it; a hand is no clock.
            if ( n.m_accent && next > 0.0 && next <= 2.0 ) n.m_length = std::max( n.m_length, 0.95 * next );
            n.m_velocity = std::clamp( ( n.m_accent ? 0.92f : 0.68f ) + 0.06f * rng.bipolar(), 0.05f, 1.0f );
            n.m_accent = false;
            n.m_beat = std::max( 0.0, n.m_beat + 0.006 * static_cast<double>( rng.gaussian() ) );
        }
        return static_cast<int>( notes.size() );
    }
    return 0;
}

/**
 * @brief The highest note of the pads' chords where no sequence runs, between D3 and G4 (27.12.2026: in every second
 *        piece it lay an octave over them, G5 held for ten seconds).
 * @param[in,out] score  the score
 * @param[in]     form   the form
 * @param[in,out] rng    the guitar's stream
 * @return the notes it got
 */
int addSwells( Score &score, const PieceForm &form, Rng &rng )
{
    rng.uniform();   // (once the octave above; the draw keeps the seeds' other choices)
    std::vector<NoteEvent> added;
    for ( const Section &sec : form.m_sections )
    {
        if ( sec.m_type != SectionTypeE::ATMO && sec.m_type != SectionTypeE::BREAKDOWN &&
             sec.m_type != SectionTypeE::BRIDGE && sec.m_type != SectionTypeE::CODA )
            continue;
        // The plane that has the most chords here.
        const SpanT            span{ sec.m_beat, sec.m_beat + sec.m_length };
        std::vector<NoteEvent> best;
        for ( PartE part : { PartE::PAD, PartE::STRINGS, PartE::TAPE_KEYS } )
        {
            std::vector<NoteEvent> tops;
            for ( const NoteEvent &n : score.m_notes )
            {
                if ( n.m_part != part || !inside( n, span ) || n.m_length < SwellLeast ) continue;
                auto same = std::find_if( tops.begin(), tops.end(), [&]( const NoteEvent &t )
                                          { return std::fabs( t.m_beat - n.m_beat ) < Close; } );
                if ( same == tops.end() )
                    tops.push_back( n );
                else if ( n.m_pitch > same->m_pitch )
                    *same = n;
            }
            if ( tops.size() > best.size() ) best = tops;
        }
        std::sort( best.begin(), best.end(),
                   []( const NoteEvent &a, const NoteEvent &b ) { return a.m_beat < b.m_beat; } );
        for ( const NoteEvent &top : best )
        {
            // It leaves a chord out now and then, as a player listens.
            if ( rng.uniform() < 0.25f ) continue;
            NoteEvent n;
            n.m_part = PartE::GUITAR;
            n.m_pitch = top.m_pitch;
            while ( n.m_pitch > 67 ) n.m_pitch -= 12;
            while ( n.m_pitch < 50 ) n.m_pitch += 12;
            const double late = 0.5 * rng.uniform();
            n.m_beat = top.m_beat + late;
            n.m_length = std::max( 2.0, std::min( top.m_length, 32.0 ) - late - 0.25 );
            n.m_velocity = 0.62f + 0.16f * rng.uniform();
            n.m_artic = artic::VIBRATO;
            added.push_back( n );
        }
    }
    if ( added.size() < 4 ) return 0;
    score.m_notes.insert( score.m_notes.end(), added.begin(), added.end() );
    return static_cast<int>( added.size() );
}

}   // namespace

GuitarPartE writeGuitar( Score &score, const PieceForm &form, StyleE style, int use, int counters, uint64_t seed )
{
    Rng rng;
    rng.seed( seed );
    const int   si = std::clamp( static_cast<int>( style ), 0, Styles - 1 );
    const float draw = rng.uniform();
    float       part = rng.uniform();
    if ( use == 1 || ( use != 2 && draw >= Chance[si] ) ) return GuitarPartE::NONE;
    int first = 0;
    while ( first < 2 && part >= Share[si][first] ) part -= Share[si][first++];
    // The part drawn; where the piece has nothing for it, the next one.
    for ( int k = 0; k < 3; ++k )
    {
        const auto p = static_cast<GuitarPartE>( 1 + ( first + k ) % 3 );
        const int  got = p == GuitarPartE::LINE    ? takeLine( score, form, rng )
                         : p == GuitarPartE::PULSE ? takePulse( score, form, counters, rng )
                                                   : addSwells( score, form, rng );
        if ( got > 0 ) return p;
    }
    return GuitarPartE::NONE;
}

void fingerGuitar( Score &score, TuningE tuning )
{
    std::vector<NoteEvent *> notes;
    for ( NoteEvent &n : score.m_notes )
        if ( n.m_part == PartE::GUITAR ) notes.push_back( &n );
    std::sort( notes.begin(), notes.end(),
               []( const NoteEvent *a, const NoteEvent *b ) { return a->m_beat < b->m_beat; } );
    double hand = 7.0;   // the fret the first finger is at
    int    last = 0;     // the string of the note before
    for ( NoteEvent *n : notes )
    {
        // Under a low string of the tuning or over its last fret: an octave towards the neck's middle.
        while ( n->m_pitch < openString( tuning, 0 ) ) n->m_pitch += 12;
        while ( n->m_pitch > openString( tuning, 5 ) + 22 ) n->m_pitch -= 12;
        int    best = 0;
        double cost = 1e9;
        for ( int s = 1; s <= 6; ++s )
        {
            const int fret = n->m_pitch - openString( tuning, s - 1 );
            if ( fret < 0 || fret > 22 ) continue;
            const double reach = fret < hand ? hand - fret : std::max( 0.0, fret - hand - 3.0 );
            double       c = reach + 0.6 * std::max( 0, fret - 15 ) + ( fret == 0 ? 0.5 : 0.0 );
            if ( ( n->m_artic & artic::SLIDE ) != 0 && s != last ) c += 100.0;
            if ( c < cost )
            {
                cost = c;
                best = s;
            }
        }
        if ( best == 0 ) continue;
        if ( ( n->m_artic & artic::SLIDE ) != 0 && best != last ) n->m_artic &= static_cast<uint8_t>( ~artic::SLIDE );
        n->m_string = static_cast<uint8_t>( best );
        const int fret = n->m_pitch - openString( tuning, best - 1 );
        if ( fret > 0 && ( fret < hand || fret > hand + 3 ) ) hand = fret < hand ? fret : fret - 3;
        last = best;
    }
}

}   // namespace eph
