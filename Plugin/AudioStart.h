/**
 * @file AudioStart.h
 * @brief What the standalone plays through as long as nobody has chosen: 48 kHz, and on Windows through ASIO.
 *
 * JUCE opens Windows' own output at whatever rate it finds. Here (30.12.2026), in this order:
 *  1. What was chosen in the audio dialog stays. If it is one of Voicemeeter's ASIO outputs and Voicemeeter does not run,
 *     it is put aside for this session and is there again the next time.
 *  2. Voicemeeter's ASIO output (`Voicemeeter Virtual ASIO`), if Voicemeeter runs.
 *  3. The ASIO driver of the device Windows plays through: its name says so ("Speakers (Focusrite USB Audio)" and
 *     "Focusrite USB ASIO"). Never just any driver: many stay installed when their device is long gone, and then the
 *     program is silent, or the driver opens a message of its own.
 *  4. Windows' output.
 * A driver is opened once to see whether it answers before JUCE is told to take it; JUCE itself would go on to the next
 * ASIO driver in its list. macOS and Linux keep their device and get the 48 kHz. In a plugin all of this does nothing.
 *
 * `EPH_AUDIO_REPORT=<file>` writes every four seconds what is open, the load and the blocks that came too late into that
 * file, also in a muted run.
 * @author Rene Weller
 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace frame
{

/**
 * @brief Sets what the standalone opens; to be called from the processor's constructor, before JUCE opens a device.
 * @param[in] automated  a test's or a picture's run: it gets a copy of the settings, so that it leaves nothing in them,
 *                       and plays (muted) through Windows' output, so that it takes no driver from anybody
 */
void audioStart( bool automated );

/**
 * @brief The ASIO driver to start with.
 * @param[in] drivers      the installed drivers' names
 * @param[in] sound        the name of the device the system plays through
 * @param[in] voicemeeter  whether Voicemeeter runs
 * @return one of @p drivers, or nothing
 */
juce::String asioDriver( const juce::StringArray &drivers, const juce::String &sound, bool voicemeeter );

/**
 * @brief Whether a device was chosen in the audio dialog and can be had. A choice of one of Voicemeeter's ASIO outputs is
 *        put aside in the settings while Voicemeeter does not run, and back when it does.
 * @param[in,out] settings     the standalone's settings
 * @param[in]     voicemeeter  whether Voicemeeter runs
 * @return true if the choice stands and is in the settings for JUCE to open
 */
bool keepsChoice( juce::PropertySet &settings, bool voicemeeter );

}   // namespace frame
