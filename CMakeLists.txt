# Ephemeris -- a generator for long Berlin-school pieces and concerts (docs/PLAN.md).
#
# Layout:
#   Core/         framework-free engine (static library EphemerisCore)
#   Tools/render  eph_render: offline render, MIDI export
#   Tests/        eph_selftest and the vector-path variants of eph_vectest
#   Plugin/       JUCE VST3 + Standalone (Phase 5)
#   Quest/        native OpenXR app (Phase 6)
#
# Built after Phosphene's root CMakeLists.txt at 9a2f615; the rules below are its rules.
cmake_minimum_required(VERSION 3.22)
project(Ephemeris VERSION 1.7.1 LANGUAGES C CXX)

# The family's layout (01.10.2026): build/<preset>, bin/<preset>, dist/, work/ -- cmake/Family.cmake,
# CMakePresets.json and build.ps1, the same in every repository of the family.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/Family.cmake)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# One source of truth for the version: this project() line (a lesson of Noctuary 1.1.0).
add_compile_definitions(EPH_VERSION="${PROJECT_VERSION}")

option(EPH_BUILD_TOOLS "Build eph_render and the tests" ON)
# The plugin is a desktop artefact (JUCE cannot cross-compile its helper for Android).
if(ANDROID)
    option(EPH_BUILD_PLUGIN "Build the JUCE plugin (VST3 + Standalone)" OFF)
else()
    option(EPH_BUILD_PLUGIN "Build the JUCE plugin (VST3 + Standalone)" ON)
endif()
set(EPH_JUCE_TAG "9.0.1" CACHE STRING "JUCE git tag to fetch when no local checkout is found")
option(EPH_AVX2 "Build the x86-64 core with AVX2 + FMA" ON)
option(EPH_STATIC_RUNTIME "Link the MSVC runtime statically (for distribution)" OFF)

if(MSVC)
    add_compile_options(/MP)
endif()
if(EPH_STATIC_RUNTIME AND MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# No fast-math and no floating-point contraction: the offline render is the determinism oracle and the
# lane paths (Vec.h) are tested bit for bit against the scalar path. Clang contracts a*b+c by default;
# Intel's icx does even under /fp:precise (measured in Phosphene, 23.09.2026).
if(NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "IntelLLVM")
    add_compile_options(/fp:precise /Qfma- /clang:-Wno-overriding-option)
endif()
# GCC 11's SLP vectoriser at -O3 turns the four-stage cascades of Filters.h into three (02.10.2026, the first Linux
# build: selftest.testFilters 10 dB off at 3 kHz, a three-pole response; -O0 to -O2 and GCC 12 are right). Ubuntu
# 22.04's own compiler is GCC 11, so a build from the sources there goes without it.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 12)
    add_compile_options(-fno-tree-slp-vectorize)
endif()
if(ANDROID)
    set(EPH_AVX2 OFF CACHE BOOL "" FORCE)
endif()

add_subdirectory(Core)
if(EPH_BUILD_TOOLS)
    enable_testing()
    family_doccheck()   # every entity documented (cmake/Family.cmake, 01.10.2026)
    # What the generators share (25.12.2026): the files Tools/family/sync_shared.py copies from their one home. A second.
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME shared_in_sync COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/Tools/family/sync_shared.py"
                 --check)
    endif()
    add_subdirectory(Tools/pieces)
    add_subdirectory(Tools/render)
    family_soundcheck(eph_render)   # the sound regression check (Tools/soundcheck.py, 02.10.2026)
    family_harmonycheck(eph_render)   # how much of the scores grates (Tools/harmonycheck.py, 23.12.2026)
    family_melodycheck(eph_render)
    family_varietycheck(eph_render)
    family_formcheck(eph_render)   # what comes back in the scores and what is new (Tools/formcheck.py, 25.12.2026)
    add_subdirectory(Tests)
endif()

# The plugin (Phase 5). JUCE from ThirdParty/JUCE, else from the sibling Phosphene's checkout, else
# fetched. Nothing under Core/ includes JUCE.
if(EPH_BUILD_PLUGIN)
    family_juce(${EPH_JUCE_TAG})   # ThirdParty/JUCE, the sibling Phosphene's, or fetched (cmake/Family.cmake)
    add_subdirectory(Plugin)
    # Ephemeris Sets: pieces and concerts rendered into WAV, FLAC, Ogg Vorbis or MP3, faster than real time
    # (16.10.2026), on the family's render app (Tools/renderapp/RenderKit.h).
    add_subdirectory(Tools/renderapp)
    # The built VST3 loaded the way a DAW loads it (Tests/vst3test.cpp). Here and not in Tests/, because the
    # plugin's target exists only from this point on.
    if(EPH_BUILD_TOOLS AND TARGET Ephemeris_VST3)
        add_executable(eph_vst3test Tests/vst3test.cpp Plugin/AudioStart.cpp)
        target_include_directories(eph_vst3test PRIVATE Plugin)
        target_link_libraries(eph_vst3test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
        # A VST3 tells its controller about a restored state through the message queue: the test runs it by hand.
        target_compile_definitions(eph_vst3test PRIVATE JUCE_STANDALONE_APPLICATION=1 JUCE_PLUGINHOST_VST3=1
                                   JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
                                   JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0)
        add_dependencies(eph_vst3test Ephemeris_VST3)
        if(MSVC)
            target_compile_options(eph_vst3test PRIVATE /W4 /permissive- /utf-8)
            target_link_options(eph_vst3test PRIVATE "LINKER:/STACK:16777216")
        elseif(APPLE)
            target_link_options(eph_vst3test PRIVATE "LINKER:-stack_size,0x1000000")
        endif()
        add_test(NAME vst3test COMMAND eph_vst3test "$<TARGET_FILE:Ephemeris_VST3>")
        # It checks that the plugin sounds (offline, nothing reaches a speaker), so it must not be muted.
        set_tests_properties(vst3test PROPERTIES LABELS "audio;slow" PROCESSORS 3 ENVIRONMENT_MODIFICATION "EPH_MUTE=unset:")
        # Tracktion's pluginval (v1.0.4, unpacked into ThirdParty/pluginval, not in the repository) at its highest
        # strictness, where it is there. Muted: it plays the plugin through its own tests only.
        set(EPH_PLUGINVAL "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/pluginval/pluginval.exe")
        if(EXISTS "${EPH_PLUGINVAL}")
            add_test(NAME pluginval COMMAND "${EPH_PLUGINVAL}" --strictness-level 10 --timeout-ms 900000
                     --validate "$<TARGET_FILE_DIR:Ephemeris_VST3>/../..")
            set_tests_properties(pluginval PROPERTIES LABELS "audio;slow" PROCESSORS 3 ENVIRONMENT "EPH_MUTE=1")
        endif()
    endif()
endif()
