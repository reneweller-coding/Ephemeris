/**
 * @file Describe.h
 * @brief What a composed set is like, in numbers (01.01.2027): which voices play how much of it, how busy they are and how
 *        high, its tempi, its tones and its course. Tools/sets/make_sets.py picks the second half of the factory's sets by
 *        it, so that they lie far from the first half and from each other.
 *
 * Header only and without the instrument's types, so that each render tool feeds it its own notes.
 * @author Rene Weller
 */
#pragma once
#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

/** @brief Collects a set's notes and writes their description as the members of a JSON object. */
class SetDescriber
{
public:
    /**
     * @brief Starts a description.
     * @param[in] parts  how many parts there are
     * @param[in] bars   the set's length in bars of four beats
     * @param[in] key    the set's first key, 0 = C: the tones are counted from it
     */
    SetDescriber( int parts, int bars, int key )
        : m_bars( std::max( 1, bars ) ), m_key( key ),
          m_sounds( static_cast<size_t>( parts ), std::vector<bool>( static_cast<size_t>( std::max( 1, bars ) ) ) ),
          m_onsets( static_cast<size_t>( parts ) ), m_pitch( static_cast<size_t>( parts ) )
    {
    }

    /**
     * @brief Takes a note.
     * @param[in] beat     its onset
     * @param[in] length   its length in beats
     * @param[in] part     its part
     * @param[in] pitch    its MIDI note
     * @param[in] pitched  whether the note is a tone (the drums' are not)
     */
    void note( double beat, double length, int part, int pitch, bool pitched )
    {
        if ( part < 0 || part >= static_cast<int>( m_onsets.size() ) || beat < 0.0 ) return;
        const size_t p = static_cast<size_t>( part );
        const int    from = static_cast<int>( beat / 4.0 ), to = static_cast<int>( ( beat + std::max( 0.0, length ) - 0.01 ) / 4.0 );
        for ( int b = from; b <= std::max( from, to ) && b < m_bars; ++b ) m_sounds[p][static_cast<size_t>( b )] = true;
        m_onsets[p] += 1.0;
        m_pitch[p] += pitch;
        m_course[std::min( 7, 8 * from / m_bars )] += 1.0;
        if ( pitched ) m_tones[( ( pitch - m_key ) % 12 + 12 ) % 12] += std::min( 4.0, length );
    }

    /**
     * @brief The description.
     * @param[in] seconds  the set's length
     * @param[in] bpmAt    the tempo at a beat
     * @return `"secs":..,"bpm":[mean,low,high],"cov":[..],"rate":[..],"pit":[..],"pcs":[..],"arc":[..]`: the length, the
     *         tempi, each part's share of the bars, its notes a bar where it plays, its mean pitch, the tones' shares from
     *         the first key, and the notes' shares in the eighths of the set
     */
    std::string json( double seconds, const std::function<double( double )> &bpmAt ) const
    {
        double low = 1.0e9, high = 0.0, sum = 0.0;
        for ( int b = 0; b < m_bars; ++b )
        {
            const double t = bpmAt( b * 4.0 );
            low = std::min( low, t );
            high = std::max( high, t );
            sum += t;
        }
        std::vector<double> cov, rate, pit;
        for ( size_t p = 0; p < m_onsets.size(); ++p )
        {
            const double bars = static_cast<double>( std::count( m_sounds[p].begin(), m_sounds[p].end(), true ) );
            cov.push_back( bars / m_bars );
            rate.push_back( bars > 0.0 ? m_onsets[p] / bars : 0.0 );
            pit.push_back( m_onsets[p] > 0.0 ? m_pitch[p] / m_onsets[p] : 0.0 );
        }
        return "\"secs\":" + number( seconds ) + ",\"bpm\":" + list( { sum / m_bars, low, high } ) +
               ",\"cov\":" + list( cov ) + ",\"rate\":" + list( rate ) + ",\"pit\":" + list( pit ) +
               ",\"pcs\":" + list( shares( m_tones, 12 ) ) + ",\"arc\":" + list( shares( m_course, 8 ) );
    }

    /**
     * @brief Numbers as a JSON list.
     * @param[in] v  the numbers
     * @return the list
     */
    static std::string list( const std::vector<double> &v )
    {
        std::string s = "[";
        for ( size_t i = 0; i < v.size(); ++i ) s += ( i > 0 ? "," : "" ) + number( v[i] );
        return s + "]";
    }

private:
    /** @param[in] v  a number. @return it with four digits behind the point. */
    static std::string number( double v )
    {
        char t[32];
        std::snprintf( t, sizeof( t ), "%.4f", v );
        return t;
    }

    /** @param[in] v  counts. @param[in] n  how many. @return their shares of the sum. */
    static std::vector<double> shares( const double *v, int n )
    {
        double sum = 0.0;
        for ( int i = 0; i < n; ++i ) sum += v[i];
        std::vector<double> s;
        for ( int i = 0; i < n; ++i ) s.push_back( sum > 0.0 ? v[i] / sum : 0.0 );
        return s;
    }

    int                            m_bars;            ///< the set's length in bars
    int                            m_key;             ///< the first key
    std::vector<std::vector<bool>> m_sounds;          ///< per part: the bars it sounds in
    std::vector<double>            m_onsets;          ///< per part: its notes
    std::vector<double>            m_pitch;           ///< per part: their pitches' sum
    double                         m_tones[12] = {};  ///< the tones' beats, from the first key
    double                         m_course[8] = {};  ///< the notes in the eighths of the set
};
