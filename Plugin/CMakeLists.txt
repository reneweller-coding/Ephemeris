# Ephemeris as a VST3 and a standalone (Phase 5). After Phosphene's Plugin/CMakeLists.txt at 9a2f615.
juce_add_plugin(Ephemeris
    COMPANY_NAME                "Rene Weller"
    BUNDLE_ID                   "com.reneweller.ephemeris"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE    # the composer's notes as they play (02.10.2026; PluginProcessor::emitMidi)
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    PLUGIN_MANUFACTURER_CODE    Rnwl
    PLUGIN_CODE                 Ephm
    FORMATS                     ${FAMILY_PLUGIN_FORMATS}   # VST3, Standalone; AU on macOS, LV2 on Linux (Family.cmake)
    LV2URI                      "https://github.com/reneweller-coding/Ephemeris"
    NEEDS_CURL                  TRUE
    VST3_CATEGORIES             Instrument Synth
    VERSION                     ${PROJECT_VERSION}
    PRODUCT_NAME                "Ephemeris"
    ICON_BIG                    "${CMAKE_SOURCE_DIR}/Deploy/ephemeris.png")
target_sources(Ephemeris PRIVATE PluginProcessor.cpp PluginEditor.cpp EditorMixer.cpp EditorOrrery.cpp EditorPerform.cpp EditorGestures.cpp EditorStyle.cpp EditorTheme.cpp UpdateCheck.cpp Frame.cpp LinkClock.cpp AudioStart.cpp Jam.cpp)
# The frame's pieces (01.10.2026): the picture behind the panel and the manual's prose for the help (F1).
juce_add_binary_data(EphemerisData
    HEADER_NAME EphemerisData.h
    NAMESPACE EphemerisData
    SOURCES Resources/backdrop.jpg ${CMAKE_SOURCE_DIR}/Tools/manual/chapters.txt)
target_compile_definitions(Ephemeris PUBLIC
    JUCE_WEB_BROWSER=0
    # The update check fetches GitHub over https, which JUCE does on Linux only through libcurl (02.10.2026): there
    # NEEDS_CURL sets JUCE_USE_CURL itself, and the library is loaded when the check runs, so a machine without it
    # only goes without the check. Windows and macOS have their own https and keep curl out.
    $<$<NOT:$<PLATFORM_ID:Linux>>:JUCE_USE_CURL=0>
    JUCE_LOAD_CURL_SYMBOLS_LAZILY=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    _CRT_SECURE_NO_WARNINGS)
# ASIO in the standalone's audio dialog (Windows, 15.10.2026, as Empyrean): the Steinberg ASIO SDK under its GPLv3 option
# (since 29.10.2025), which goes with this program's AGPLv3. The SDK Steinberg publishes, where it lies beside the
# repositories (_Sources/ASIO-SDK/ASIOSDK, from https://www.steinberg.net/asiosdk); else the same headers JUCE carries.
if(WIN32)
    set(FAMILY_ASIO_SDK "${CMAKE_SOURCE_DIR}/../_Sources/ASIO-SDK/ASIOSDK/common" CACHE PATH "the ASIO SDK's common folder")
    target_compile_definitions(Ephemeris PUBLIC JUCE_ASIO=1)
    if(EXISTS "${FAMILY_ASIO_SDK}/iasiodrv.h")
        target_compile_definitions(Ephemeris PUBLIC JUCE_ASIO_USE_EXTERNAL_SDK=1)
        target_include_directories(Ephemeris PUBLIC "${FAMILY_ASIO_SDK}")
        message(STATUS "Ephemeris: ASIO from ${FAMILY_ASIO_SDK}")
    else()
        message(STATUS "Ephemeris: ASIO from JUCE's copy of the SDK's headers")
    endif()
endif()
target_link_libraries(Ephemeris
    PRIVATE
        EphemerisCore
        EphemerisData
        juce::juce_audio_utils
        juce::juce_osc
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# Into bin/<preset> after every build (cmake/Family.cmake, 01.10.2026): the standalone and the VST3 bundle.
family_bin(Ephemeris_Standalone)
family_bin(Ephemeris_VST3 VST3)

family_link(Ephemeris)   # Ableton Link in the standalone (cmake/Family.cmake, 02.10.2026)
