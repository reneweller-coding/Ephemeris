/**
 * @file AudioStart.cpp
 * @brief The standalone's audio device as long as nobody has chosen one (30.12.2026): AudioStart.h.
 * @author Rene Weller
 *
 * @par Compile Flags:
 *   @arg @c JucePlugin_Build_Standalone - JUCE's: the standalone is built, and its holder can be reached
 */
#include "AudioStart.h"
#if JucePlugin_Build_Standalone
  #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif
#if JUCE_WINDOWS
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
#endif

namespace frame
{
namespace
{
constexpr const char *SetupKey = "audioSetup";        ///< JUCE's: the device chosen in the dialog
constexpr const char *AsideKey = "audioSetupAside";   ///< the same, put aside while Voicemeeter does not run
}   // namespace

bool keepsChoice( juce::PropertySet &settings, bool voicemeeter )
{
    auto chosen = settings.getXmlValue( SetupKey );
    if ( chosen == nullptr ) chosen = settings.getXmlValue( AsideKey );
    settings.removeValue( SetupKey );
    settings.removeValue( AsideKey );
    if ( chosen == nullptr ) return false;
    const bool away = !voicemeeter && chosen->getStringAttribute( "deviceType" ) == "ASIO" &&
                      chosen->getStringAttribute( "audioOutputDeviceName" ).containsIgnoreCase( "voicemeeter" );
    settings.setValue( away ? AsideKey : SetupKey, chosen.get() );
    return !away;
}

juce::String asioDriver( const juce::StringArray &drivers, const juce::String &sound, bool voicemeeter )
{
    if ( voicemeeter && drivers.contains( "Voicemeeter Virtual ASIO" ) ) return "Voicemeeter Virtual ASIO";
    // The driver with the most words in common with the device, the first of them its maker's. (Realtek's own ASIO driver
    // is left out: it comes with the board's sound, unasked, and is known for not playing.)
    const auto words = []( const juce::String &name )
    {
        juce::StringArray w;
        w.addTokens( name.toLowerCase(), " ()[]-_,", {} );
        w.removeEmptyStrings();
        for ( const char *common : { "asio", "audio", "driver", "device", "virtual", "the", "generic" } )
            w.removeString( common );
        return w;
    };
    const juce::StringArray device = words( sound );
    juce::String            best;
    int                     most = 0;
    for ( const juce::String &driver : drivers )
    {
        const juce::StringArray w = words( driver );
        if ( w.isEmpty() || w[0].length() < 4 || w[0] == "realtek" || w[0] == "voicemeeter" || !device.contains( w[0] ) )
            continue;
        int common = 0;
        for ( const juce::String &word : w ) common += device.contains( word ) ? 1 : 0;
        if ( common > most )
        {
            most = common;
            best = driver;
        }
    }
    return best;
}

#if JucePlugin_Build_Standalone
namespace
{

constexpr double      StartRate = 48000.0;            ///< the rate to start with, Hz
constexpr int         StartBuffer = 512;              ///< the least buffer to start with, samples

/**
 * @brief Whether Voicemeeter runs: its drivers are installed for good, but open only beside it.
 * @return true if its window is there (the class name is the one its remote API gives for every edition)
 */
bool voicemeeterRuns()
{
  #if JUCE_WINDOWS
    return FindWindowA( "VBCABLE0Voicemeeter0MainWindow0", nullptr ) != nullptr;
  #else
    return false;
  #endif
}

/**
 * @brief Opens a driver once and lets it go, to see whether it answers.
 * @param[in] type    the ASIO drivers
 * @param[in] driver  the driver's name
 * @return the buffer to play with, samples: the one the driver would have, but not under StartBuffer (left to itself JUCE
 *         takes the smallest there is); 0 if the driver does not open or has no pair of outputs
 */
int bufferOf( juce::AudioIODeviceType &type, const juce::String &driver )
{
    const std::unique_ptr<juce::AudioIODevice> d( type.createDevice( driver, driver ) );
    if ( d == nullptr || d->getLastError().isNotEmpty() || d->getOutputChannelNames().size() < 2 ) return 0;
    return juce::jmax( StartBuffer, d->getDefaultBufferSize() );
}

/**
 * @brief Writes what is open into a file, in one line, and again every four seconds: the device, how much of the time a
 *        block has goes into computing it, and how many blocks came too late.
 * @param[in] file  the file's path
 */
void report( const juce::String &file )
{
    auto *holder = juce::StandalonePluginHolder::getInstance();
    if ( holder == nullptr ) return;
    juce::AudioDeviceManager &m = holder->deviceManager;
    juce::String              s = "none";
    if ( auto *d = m.getCurrentAudioDevice() )
        s = m.getCurrentAudioDeviceType() + " | " + d->getName() + " | " +
            juce::String( juce::roundToInt( d->getCurrentSampleRate() ) ) + " Hz | " +
            juce::String( d->getCurrentBufferSizeSamples() ) + " samples | " + ( d->isPlaying() ? "playing" : "stopped" ) + " | load " +
            juce::String( juce::roundToInt( 100.0 * m.getCpuUsage() ) ) + " % | late " + juce::String( m.getXRunCount() );
    juce::File( file ).replaceWithText( s + "\n" );
    juce::Timer::callAfterDelay( 4000, [file] { report( file ); } );
}

}   // namespace
#endif

void audioStart( bool automated )
{
#if JucePlugin_Build_Standalone
    auto *holder = juce::StandalonePluginHolder::getInstance();
    if ( holder == nullptr || holder->settings == nullptr ) return;
    const juce::String file = juce::SystemStats::getEnvironmentVariable( "EPH_AUDIO_REPORT", {} );
    if ( file.isNotEmpty() ) juce::Timer::callAfterDelay( 4000, [file] { report( file ); } );
    if ( automated )
    {
        auto own = std::make_unique<juce::PropertySet>( *holder->settings );
        own->removeValue( SetupKey );
        holder->settings.setOwned( own.release() );
        if ( file.isEmpty() ) return;
    }
    juce::PropertySet &settings = *holder->settings;
    const bool         voicemeeter = voicemeeterRuns();
    if ( keepsChoice( settings, voicemeeter ) ) return;
    holder->options = std::make_unique<juce::AudioDeviceManager::AudioDeviceSetup>();
    holder->options->sampleRate = StartRate;
    holder->options->bufferSize = StartBuffer;
  #if JUCE_WINDOWS
    juce::AudioIODeviceType *asio = nullptr;
    juce::String             sound;
    for ( auto *type : holder->deviceManager.getAvailableDeviceTypes() )
    {
        if ( type->getTypeName() == "ASIO" ) asio = type;
        if ( type->getTypeName() == "Windows Audio" )
            sound = type->getDeviceNames( false )[type->getDefaultDeviceIndex( false )];
    }
    if ( asio == nullptr ) return;
    const juce::String driver = asioDriver( asio->getDeviceNames( false ), sound, voicemeeter );
    const int          buffer = driver.isNotEmpty() ? bufferOf( *asio, driver ) : 0;
    if ( buffer == 0 ) return;
    juce::XmlElement setup( "DEVICESETUP" );
    setup.setAttribute( "deviceType", "ASIO" );
    setup.setAttribute( "audioDeviceName", driver );
    setup.setAttribute( "audioDeviceRate", StartRate );
    setup.setAttribute( "audioDeviceBufferSize", buffer );
    settings.setValue( SetupKey, &setup );
  #endif
#else
    juce::ignoreUnused( automated );
#endif
}

}   // namespace frame
