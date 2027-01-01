/**
 * @file GuitarSpace.h
 * @brief The guitar's time effects (20.10.2026): the reverse delay and the spectral freeze.
 *
 * **The reverse delay** plays what was just played backwards, a window at a time. Two read heads run backwards from the
 * write point, half a window apart: a head reading back while the line is written forward moves away at twice the
 * rate, so a window of T plays the T before its start reversed, its delay growing from nothing to 2T. Each head fades
 * in and out with a sine window; the two read different stretches, uncorrelated, so their powers add -- sin^2 + cos^2,
 * one throughout (the two-head granulation of a delay line, Zölzer, ed., DAFX, 2nd ed. 2011, as the reverse modes of
 * the pedals have it). **One phase drives both heads**: while one fades in the other fades out, and where they change
 * places -- one silent, the other at its top -- the silent one starts again at the write point and a new length is
 * taken. The head that sounds reads on without a jump, and the two can not drift onto each other (01.01.2027: each had
 * counted a window of its own and latched a new length at its own start, so a changing tempo laid them together; they
 * then read the same samples, twice as strong, and above a feedback of a half the loop grew without bound).
 *
 * The reversed signal, darkened, can go back into the line: echoes of reversed echoes. **The loop never gains more than
 * its feedback**: what two heads read can still be alike -- a held note whose period fits the window -- and sin + cos
 * reaches 1.41. So the way back weighs the heads with sin^2 and cos^2, which add to one whatever they read; no sample
 * of it is larger than the largest in the line, and the low pass and the interpolation-free reading add nothing. Every
 * feedback below one is stable, in any tempo. (Echoes of different stretches come back 1.25 dB weaker for it.)
 *
 * **The spectral freeze** holds the sound of a moment for as long as wanted -- the phase vocoder stretched to
 * infinity. At the moment the level rises from nothing it analyses the last six frames (4096 samples at 48 kHz, a
 * quarter apart, Hann): their magnitudes averaged (no transient is frozen into the pad), each bin's own frequency from
 * the phase advance of the last two (Flanagan and Golden 1966; Dolson, CMJ 10(4), 1986). The peaks are found, and
 * every bin belongs to the peak of its region with the phase it had relative to it -- identity phase locking (Laroche
 * and Dolson, IEEE TSAP 7(3), 1999), which keeps each partial's shape across its bins and so its level and its
 * clarity: without it a frozen chord turns to phasey smear. Then every quarter frame each peak's phase advances by its
 * frequency, the grain is resynthesised, windowed again and added. A small random walk of each partial's phase keeps
 * the held sound alive and, different on the two sides, makes it wide (the randomised phases of the freeze in Charles,
 * CMJ 32(3), 2008, here kept small). The left and right grains are one complex inverse transform.
 * @note Copied from Nacreous `Core/include/cine/fx/GuitarSpace.h` at 3f5f341 (21.10.2026); namespace skybreak, prefix BRK_.
 * @note Shared by the generators; its home is in Skybreak: change it there, then run Tools/family/sync_shared.py.
 * @author Rene Weller
 */
#pragma once
#include "eph/Dsp.h"
#include "eph/Fft.h"
#include <complex>
#include <cstdint>
#include <vector>

namespace eph
{

/** @brief The reverse delay (see the file comment). Mono. */
class ReverseDelay
{
public:
    /**
     * @brief Takes the rate and sizes the line (2 s windows at most).
     * @param[in] sampleRate  the rate
     */
    void prepare( double sampleRate );
    /** @brief Silence; the next sample begins a window of the length set by then. */
    void reset();
    /**
     * @brief The settings.
     * @param[in] seconds   the window: each plays the stretch before it backwards, 0.05 .. 2 s; taken at the next half
     * @param[in] feedback  the reversed signal back into the line, 0 .. 0.95: the most a round of the loop can gain
     */
    void set( double seconds, double feedback );
    /**
     * @brief One sample.
     * @param[in] x  the input
     * @return the reversed signal alone
     */
    float process( float x );

private:
    /**
     * @brief What a head reads: a window played backwards moves away from the write point two samples a sample.
     * @param[in] age  the head's samples since it started at the write point
     * @return the sample
     */
    double read( int age ) const { return m_line[static_cast<size_t>( ( m_write - 1 - 2 * age ) & m_mask )]; }

    double             m_sr = 48000.0;     ///< the rate
    std::vector<float> m_line;             ///< the line
    int                m_mask = 0;         ///< its size less one
    int                m_write = 0;        ///< where it writes
    int                m_target = 12000;   ///< half the window set, samples
    int                m_half = 0;         ///< the half window running: one head fades in, the other out; 0 not begun
    int                m_before = 0;       ///< the half window before it, in which the head fading out faded in
    int                m_at = 0;           ///< the samples into it, both heads' phase
    double             m_feedback = 0.0;   ///< the feedback
    double             m_tone = 0.0;       ///< the loop's low pass, its state
    double             m_kTone = 0.3;      ///< ... its coefficient (4 kHz)
};

/** @brief The spectral freeze (see the file comment). Mono in, stereo out. */
class SpectralFreeze
{
public:
    /**
     * @brief Takes the rate (the frame scaled with it) and the seed of the phases' walk.
     * @param[in] sampleRate  the rate
     * @param[in] seed        the seed
     */
    void prepare( double sampleRate, uint64_t seed );
    /** @brief Silence, nothing held. */
    void reset();
    /**
     * @brief The held layer's level; rising from nothing it takes the moment.
     * @param[in] level  0 .. 1
     */
    void setLevel( float level );
    /**
     * @brief One sample: the input remembered, the held layer out.
     * @param[in]  x  the input
     * @param[out] l  the held layer's left
     * @param[out] r  its right
     */
    void process( float x, float &l, float &r );
    /**
     * @brief Whether a layer is held (or fading).
     * @return true then
     */
    bool holding() const { return m_holding; }

private:
    /** @brief Analyses the last frames: magnitudes, frequencies, peaks, the locked phases. */
    void capture();
    /** @brief The next grain, added to the output. */
    void synthesise();

    int                               m_n = 4096;          ///< the frame
    int                               m_hop = 1024;        ///< a quarter frame
    Fft                               m_fft{ 4096 };       ///< the transform
    std::vector<double>               m_win;               ///< Hann
    std::vector<float>                m_in;                ///< the input's last frames
    int                               m_inAt = 0;          ///< where the input writes (the oldest)
    std::vector<double>               m_mag;               ///< the held magnitudes
    std::vector<double>               m_rel;               ///< each bin's phase relative to its peak
    std::vector<int>                  m_peakOf;            ///< each bin's peak's index (-1 none)
    std::vector<int>                  m_peaks;             ///< the peaks' bins
    std::vector<double>               m_omega;             ///< the peaks' frequencies, radians a sample
    std::vector<double>               m_phiL;              ///< the peaks' phases, left
    std::vector<double>               m_phiR;              ///< ... right
    std::vector<std::complex<double>> m_buf;               ///< the transform's buffer
    std::vector<float>                m_outL;              ///< the overlap-add, left
    std::vector<float>                m_outR;              ///< ... right
    int                               m_outAt = 0;         ///< where it reads
    int                               m_countdown = 0;     ///< samples to the next grain
    float                             m_target = 0.0f;     ///< the level set
    float                             m_gain = 0.0f;       ///< the level now
    float                             m_kGain = 0.001f;    ///< its smoothing
    bool                              m_holding = false;   ///< a layer is held
    Rng                               m_rng;               ///< the phases' walk
};

}   // namespace eph
