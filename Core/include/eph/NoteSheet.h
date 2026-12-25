/**
 * @file NoteSheet.h
 * @brief What sounded in a rendering, as the lines of `track.notes.tsv` (25.12.2026): KaleidoscopeEnhanced reads them
 *        beside `track.cues.tsv`. The seconds, the address and the arguments, tab-separated; the addresses are always
 *        `/phos/note` and `/phos/layer` in a file, whatever the instrument (docs/score-notes.md in its repository).
 * @author Rene Weller
 */
#pragma once
#include "eph/ScoreNotes.h"
#include <cmath>
#include <string>

namespace eph
{

/** @brief Collects the lines while a rendering runs. */
class NoteSheet final : private ScoreNotes::Sink
{
public:
    NoteSheet() = default;
    NoteSheet( const NoteSheet & ) = delete;
    NoteSheet &operator=( const NoteSheet & ) = delete;

    /**
     * @brief What sounded in the block just rendered.
     * @param[in] seconds  where in the file
     * @param[in] notes    the notes
     * @param[in] count    how many
     * @param[in] layers   the parts of the sound, ScoreLayers of them
     */
    void sounding( double seconds, const ScoreNote *notes, int count, const ScoreLayer *layers )
    {
        m_now = seconds;
        m_score.step( seconds, notes, count, layers );
    }
    /**
     * @brief The rendering is over: every note ends.
     * @param[in] seconds  the file's length
     */
    void silence( double seconds )
    {
        m_now = seconds;
        m_score.end();
    }
    /** @brief How many notes have begun. @return the count */
    size_t notes() const { return m_begun; }
    /**
     * @brief The file.
     * @param[in] title  the comment on its first line
     * @return its text, empty when nothing sounded
     */
    std::string text( const std::string &title ) const
    {
        if ( m_lines.empty() ) return {};
        return "# " + title + ": the notes and layers that sound (seconds, address, arguments)\n" + m_lines;
    }
    /**
     * @brief The file that belongs to a cue file: `track.notes.tsv` for `track.cues.tsv`.
     * @param[in] cues  the cue file's path
     * @return the notes', or "" when the cue file is not named so
     */
    static std::string besides( const std::string &cues )
    {
        const std::string ending = ".cues.tsv";
        if ( cues.size() <= ending.size() || cues.compare( cues.size() - ending.size(), ending.size(), ending ) != 0 )
            return {};
        return cues.substr( 0, cues.size() - ending.size() ) + ".notes.tsv";
    }

private:
    /** @brief A number with three decimals, with a point in every locale. @param[in] x  it @return its text */
    static std::string fixed( double x )
    {
        const long long thousandths = std::llround( std::fabs( x ) * 1000.0 );
        std::string     s = std::to_string( thousandths % 1000 );
        s.insert( 0, 3 - s.size(), '0' );
        return ( x < 0.0 && thousandths > 0 ? "-" : "" ) + std::to_string( thousandths / 1000 ) + "." + s;
    }
    void note( int id, float pitch, float velocity, const char *voice ) override
    {
        if ( velocity > 0.0f && id >= m_next )   // the numbers count up: a new one is a new note
        {
            m_next = id + 1;
            ++m_begun;
        }
        m_lines += fixed( m_now ) + "\t/phos/note\t" + std::to_string( id ) + "\t" + fixed( pitch ) + "\t" +
                   fixed( velocity ) + "\t" + voice + "\n";
    }
    void layer( int number, float level, float brightness, const char *name ) override
    {
        m_lines += fixed( m_now ) + "\t/phos/layer\t" + std::to_string( number ) + "\t" + fixed( level ) + "\t" +
                   fixed( brightness ) + "\t" + name + "\n";
    }

    ScoreNotes  m_score{ *this, false };   ///< which notes and layers to write
    std::string m_lines;                   ///< their lines
    double      m_now = 0.0;               ///< the block they are of, s
    int         m_next = 0;                ///< the number the next new note has at least
    size_t      m_begun = 0;               ///< notes begun
};

}   // namespace eph
