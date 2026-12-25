/**
 * @file Shifter.h
 * @brief A pitch shifter in the spectrum, for the shimmer's loop (03.12.2026).
 *
 * The shimmer (Rooms.h) shifted an octave up with two read heads running at twice the speed, crossfaded every 43 ms.
 * Such a shifter does not make the octave: a head that jumps back by a window every window puts out only the lines
 * f + 2k / window around 2 f -- for 440 Hz in 858.7 and 905.0 Hz, 42 cents under and 48 cents over A5, and nothing
 * on A5 itself; for 110 Hz 139 cents under and 219 over. harmony_check heard them as foreign, detuned tones in the
 * rooms wherever the drone, the tape keys and the atmosphere went into the shimmer (the spaces: intro, bridges, coda),
 * and the loop shifted its own lines again on every pass. Noctuary found the same in its shimmer and moved it into the
 * spectrum (its Shifter.h, 2026); this is that shifter, one channel, on Ephemeris' CycleFft (Wavetable.h).
 *
 * After Laroche and Dolson ("New phase-vocoder techniques for pitch-shifting, harmonizing and other exotic effects",
 * IEEE WASPAA 1999): every spectral peak is moved to its shifted frequency together with the bins around it, its phase
 * advanced from one frame to the next at the shifted frequency, and the bins of its region turned with it (identity
 * phase locking). A steady partial comes out as a steady partial at exactly the ratio -- no crossfade, no lines
 * beside it -- and so does its hundredth pass through the loop.
 *
 * N samples late, which a loop that rings for seconds does not notice. Buffers are allocated in prepare() only.
 * @author Rene Weller
 */
#pragma once
#include "eph/synth/Wavetable.h"
#include <vector>

namespace eph
{

/** @brief The phase-vocoder shifter: one channel, an N-point frame every Hop samples, Hann in and out. */
class SpectralShifter
{
public:
    static constexpr int N = 4096;     ///< frame length in samples (85 ms at 48 kHz), and the latency
    static constexpr int Hop = 1024;   ///< hop in samples: a quarter frame, so four frames overlap
    /**
     * @brief Allocates the rings, spectra and window and clears the state.
     * @param[in] ratio  the frequency ratio, e.g. 2 for the octave up
     */
    void prepare( double ratio );
    /** @brief Silences the rings and spectra and restarts the hop counter. */
    void reset();
    /**
     * @brief Shifts a block, N samples late: every sample goes into the input ring and comes out of the overlap-add
     *        ring; every Hop samples one frame is analysed and resynthesised (frame()). An output sample never depends
     *        on the input sample of the same index, so a loop may feed back what came out a block before.
     * @param[in]  in   the input
     * @param[out] out  receives the shifted signal (may alias @p in)
     * @param[in]  n    how many samples
     */
    void process( const float *in, float *out, int n );

private:
    /**
     * @brief One frame: window, transform, move every peak's region to its shifted bin with the phase that continues
     *        its own frequency there, transform back, overlap-add. Peaks are local maxima over two bins either side,
     *        no more than 70 dB under the loudest; a peak's region runs to the trough before the next peak.
     */
    void frame();
    CycleFft           m_fft{ N };     ///< the N-point transform
    std::vector<float> m_window;       ///< the Hann window, N samples, for analysis and synthesis alike
    std::vector<float> m_in;           ///< the input ring (N)
    std::vector<float> m_out;          ///< the overlap-add ring (2 N)
    std::vector<float> m_re;           ///< the frame being worked on: real parts (N)
    std::vector<float> m_im;           ///< ... imaginary parts (N)
    std::vector<float> m_power;        ///< |X|^2 of the analysis, N / 2 + 1
    std::vector<float> m_prevRe;       ///< the previous frame's analysis spectrum: real parts
    std::vector<float> m_prevIm;       ///< ... imaginary parts
    std::vector<float> m_accRe;        ///< this frame's shifted spectrum: real parts
    std::vector<float> m_accIm;        ///< ... imaginary parts
    std::vector<float> m_prevOutRe;    ///< the previous frame's shifted spectrum: real parts
    std::vector<float> m_prevOutIm;    ///< ... imaginary parts
    std::vector<int>   m_peaks;        ///< scratch: the bins of this frame's peaks, N / 2 entries
    double             m_ratio = 2.0;  ///< the frequency ratio
    int                m_inPos = 0;    ///< write position in the input ring
    int                m_outPos = 0;   ///< read position in the overlap-add ring
    int                m_hop = 0;      ///< samples since the last frame; a frame is due at Hop
};

}   // namespace eph
