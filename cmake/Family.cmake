# The layout every instrument of the family shares (01.10.2026); the same file in each repository.
#
#   build/<preset>/   the build trees, one per preset of CMakePresets.json (msvc, icx, release; quest by its script)
#   bin/<preset>/     what can be started, flat: the standalone, the VST3, the renderer and the files they read
#   dist/             what is handed out: setup, portable zip, Quest APK, checksums (Deploy/build_release.ps1)
#   work/             local data, renders and logs; never in git
#
# family_bin(<target> [VST3] [FILES <file>...]) copies a target's product into FAMILY_BIN_DIR after every build of it --
# a VST3 as its whole bundle --, and the FILES beside it. With a Visual Studio tree, Release goes to bin/<preset> and any
# other configuration beside it (bin/<preset>-Debug). A copy that fails -- the program is running -- warns and does not
# fail the build. FAMILY_BIN_DIR is set by the presets; empty (a release tree) copies nothing.
#
# family_doccheck() adds the test `doccheck` where Doxygen is installed (01.10.2026): every class, function, variable,
# typedef and macro of the sources -- Core, Plugin, the Quest app, the tools, the tests; private members, static functions
# and anonymous namespaces included -- has its documentation, or the test fails and names what lacks it. Since
# 15.10.2026 as the CGVR guideline's template asks: every parameter with its direction ([in], [out], [in,out]) and every
# return value described, and no documentation error.
#
# The same file runs as a script (cmake -P) for the copy itself and for the documentation check.

if(CMAKE_SCRIPT_MODE_FILE AND DOCCHECK)
    # cmake -DDOCCHECK=1 -DDOXYGEN=<doxygen> -DROOT=<source dir> -DOUT=<work dir> -DNAME=<project> -P Family.cmake
    set(inputs "")
    set(globs "")
    foreach(d Core/include Core/src Plugin Quest/src Tools Tests)
        if(IS_DIRECTORY "${ROOT}/${d}")
            string(APPEND inputs " \"${ROOT}/${d}\"")
            list(APPEND globs "${ROOT}/${d}/*.h" "${ROOT}/${d}/*.cpp" "${ROOT}/${d}/*.cu" "${ROOT}/${d}/*.cuh")
        endif()
    endforeach()
    file(MAKE_DIRECTORY "${OUT}")
    set(log "${OUT}/undocumented.txt")
    file(REMOVE "${log}")
    file(WRITE "${OUT}/Doxyfile" "PROJECT_NAME = \"${NAME}\"
OUTPUT_DIRECTORY = \"${OUT}\"
INPUT = ${inputs}
FILE_PATTERNS = *.h *.cpp *.cu *.cuh
EXTENSION_MAPPING = cu=C++ cuh=C++
MACRO_EXPANSION = YES
EXPAND_ONLY_PREDEF = YES
PREDEFINED = __global__= __device__= __host__= __forceinline__= __shared__= __constant__= \"__launch_bounds__(x)=\"
RECURSIVE = YES
EXCLUDE = \"${ROOT}/Tests/neonshim\" \"${ROOT}/Tests/neonbench\"
EXCLUDE_PATTERNS = */ThirdParty/* */build/* */JuceLibraryCode/* */.venv/* */venv/* */site-packages/* */node_modules/* */__pycache__/*
EXTRACT_ALL = NO
EXTRACT_PRIVATE = YES
EXTRACT_STATIC = YES
EXTRACT_LOCAL_CLASSES = YES
EXTRACT_ANON_NSPACES = YES
EXTRACT_LOCAL_METHODS = YES
DISTRIBUTE_GROUP_DOC = YES
WARN_IF_UNDOCUMENTED = YES
WARN_IF_DOC_ERROR = YES
WARN_NO_PARAMDOC = YES
WARN_IF_INCOMPLETE_DOC = YES
WARN_LOGFILE = \"${log}\"
ALIASES += \"sideeffects=@par Side effects:^^\"
GENERATE_HTML = NO
GENERATE_LATEX = NO
QUIET = YES
HAVE_DOT = NO
")
    execute_process(COMMAND "${DOXYGEN}" "${OUT}/Doxyfile" WORKING_DIRECTORY "${ROOT}" RESULT_VARIABLE r OUTPUT_QUIET ERROR_QUIET)
    if(NOT r EQUAL 0)
        message(FATAL_ERROR "doxygen failed (${r})")
    endif()
    # 15.10.2026, the CGVR template: every parameter and return value described, no documentation error (a @param of a
    # name the function does not have, a @copydoc without a target, a placeholder taken for HTML) ...
    set(missing "")
    if(EXISTS "${log}")
        file(STRINGS "${log}" lines REGEX "warning:")
        set(missing ${lines})
    endif()
    # ... and every @param with its direction: [in], [out] or [in,out]
    file(GLOB_RECURSE sources ${globs})
    foreach(f ${sources})
        if(f MATCHES "/(ThirdParty|third_party|build|neonshim|neonbench|[.]venv|venv|site-packages|node_modules)/")
            continue()
        endif()
        file(STRINGS "${f}" plain REGEX "[@\\\\]param[ \t]")
        foreach(l ${plain})
            list(APPEND missing "${f}: @param without a direction: ${l}")
        endforeach()
    endforeach()
    list(LENGTH missing n)
    if(n GREATER 0)
        list(SUBLIST missing 0 40 shown)
        string(REPLACE ";" "\n" shown "${shown}")
        message(FATAL_ERROR "${n} documentation gaps (Doxygen's in ${log}):\n${shown}")
    endif()
    message(STATUS "doccheck: everything documented")
    return()
endif()

if(CMAKE_SCRIPT_MODE_FILE)
    # cmake -DFROM=<file or folder> -DTO=<file or folder> -P Family.cmake
    if(IS_DIRECTORY "${FROM}")
        execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${FROM}" "${TO}" RESULT_VARIABLE r)
    else()
        get_filename_component(dir "${TO}" DIRECTORY)
        file(MAKE_DIRECTORY "${dir}")
        execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${FROM}" "${TO}" RESULT_VARIABLE r)
    endif()
    if(NOT r EQUAL 0)
        message(WARNING "bin: could not copy ${FROM} to ${TO} (is it running?) -- the build tree has the new one")
    endif()
    return()
endif()

# The plugin formats (02.10.2026): VST3 and the standalone everywhere; on macOS also an Audio Unit (Logic, GarageBand,
# MainStage), on Linux also LV2 (Ardour, Carla, Qtractor, ...). juce_add_plugin(... FORMATS ${FAMILY_PLUGIN_FORMATS}).
set(FAMILY_PLUGIN_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND FAMILY_PLUGIN_FORMATS AU)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND FAMILY_PLUGIN_FORMATS LV2)
endif()

set(FAMILY_BIN_DIR "" CACHE PATH "Where the startable programs are copied after each build (bin/<preset>); empty: nowhere")
set(FAMILY_LAYOUT_FILE "${CMAKE_CURRENT_LIST_FILE}" CACHE INTERNAL "")

function(family_bin target)
    if(NOT FAMILY_BIN_DIR OR NOT TARGET ${target})
        return()
    endif()
    cmake_parse_arguments(A "VST3" "" "FILES" ${ARGN})
    get_property(multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(multi)
        set(dir "${FAMILY_BIN_DIR}$<$<NOT:$<CONFIG:Release>>:-$<CONFIG>>")
    else()
        set(dir "${FAMILY_BIN_DIR}")
    endif()
    if(A_VST3)
        # JUCE's VST3 is a folder (<name>.vst3/Contents/x86_64-win/<name>.vst3): the bundle is two levels up.
        set(from "$<TARGET_FILE_DIR:${target}>/../..")
    else()
        set(from "$<TARGET_FILE:${target}>")
    endif()
    set(cmds COMMAND "${CMAKE_COMMAND}" "-DFROM=${from}" "-DTO=${dir}/$<TARGET_FILE_NAME:${target}>" -P "${FAMILY_LAYOUT_FILE}")
    foreach(f IN LISTS A_FILES)
        get_filename_component(name "${f}" NAME)
        list(APPEND cmds COMMAND "${CMAKE_COMMAND}" "-DFROM=${f}" "-DTO=${dir}/${name}" -P "${FAMILY_LAYOUT_FILE}")
    endforeach()
    add_custom_command(TARGET ${target} POST_BUILD ${cmds} VERBATIM)
endfunction()

# family_doccheck(): the test `doccheck` (see the top of this file), where Doxygen is found; call it where enable_testing()
# is in effect.
function(family_doccheck)
    find_program(FAMILY_DOXYGEN doxygen PATHS "C:/Program Files/doxygen/bin")
    if(NOT FAMILY_DOXYGEN)
        message(STATUS "doccheck: no doxygen, no test")
        return()
    endif()
    add_test(NAME doccheck COMMAND "${CMAKE_COMMAND}" -DDOCCHECK=1 "-DDOXYGEN=${FAMILY_DOXYGEN}" "-DROOT=${CMAKE_SOURCE_DIR}"
                                   "-DOUT=${CMAKE_BINARY_DIR}/doccheck" "-DNAME=${PROJECT_NAME}" -P "${FAMILY_LAYOUT_FILE}")
    set_tests_properties(doccheck PROPERTIES LABELS "docs")
endfunction()

# family_soundcheck(<render target>): the sound regression check (Tools/soundcheck.py, 02.10.2026) as the ctest
# "soundcheck", labelled sound and slow: fixed seeds rendered with <render target> and measured against
# Tests/golden/soundcheck.json. Python with numpy and scipy; without them the test reports itself skipped (77).
function(family_soundcheck target)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_Interpreter_FOUND OR NOT TARGET ${target} OR NOT EXISTS "${CMAKE_SOURCE_DIR}/Tools/soundcheck.py")
        message(STATUS "soundcheck: no python or no ${target}, no test")
        return()
    endif()
    add_test(NAME soundcheck COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/Tools/soundcheck.py"
                                     --exe "$<TARGET_FILE:${target}>" --work "${CMAKE_BINARY_DIR}/soundcheck")
    set_tests_properties(soundcheck PROPERTIES LABELS "sound;slow" SKIP_RETURN_CODE 77 TIMEOUT 3600)
endfunction()

# family_harmonycheck(<render target>): the harmony check (Tools/harmonycheck.py, 23.12.2026) as the ctest
# "harmonycheck", labelled sound and slow: the scores of many seeds composed with <render target>, no audio, and the time
# measured in which their notes grate. Python with numpy; without it the test reports itself skipped (77).
function(family_harmonycheck target)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_Interpreter_FOUND OR NOT TARGET ${target} OR NOT EXISTS "${CMAKE_SOURCE_DIR}/Tools/harmonycheck.py")
        message(STATUS "harmonycheck: no python or no ${target}, no test")
        return()
    endif()
    add_test(NAME harmonycheck COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/Tools/harmonycheck.py"
                                       --exe "$<TARGET_FILE:${target}>" --work "${CMAKE_BINARY_DIR}/harmonycheck")
    set_tests_properties(harmonycheck PROPERTIES LABELS "sound;slow" SKIP_RETURN_CODE 77 TIMEOUT 1800)
endfunction()

# family_melodycheck(<render target>): the melody check (Tools/melodycheck.py, 24.12.2026) as the ctest "melodycheck",
# labelled sound and slow: how much of a phrase comes back, its range, its leaps and steps, over many seeds, beside what
# transcriptions of real pieces measure. No audio. Python with numpy; without it the test reports itself skipped (77).
function(family_melodycheck target)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_Interpreter_FOUND OR NOT TARGET ${target} OR NOT EXISTS "${CMAKE_SOURCE_DIR}/Tools/melodycheck.py")
        message(STATUS "melodycheck: no python or no ${target}, no test")
        return()
    endif()
    add_test(NAME melodycheck COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/Tools/melodycheck.py"
                                      --exe "$<TARGET_FILE:${target}>" --work "${CMAKE_BINARY_DIR}/melodycheck")
    set_tests_properties(melodycheck PROPERTIES LABELS "sound;slow" SKIP_RETURN_CODE 77 TIMEOUT 1800)
endfunction()

# family_varietycheck(<render target>): the variety check (Tools/varietycheck.py, 24.12.2026) as the ctest "varietycheck",
# labelled sound and slow: how many different rhythms every voice has between the seeds, so that no voice comes to play the
# same bar in every piece. No audio. Python with numpy; without it the test reports itself skipped (77).
function(family_varietycheck target)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_Interpreter_FOUND OR NOT TARGET ${target} OR NOT EXISTS "${CMAKE_SOURCE_DIR}/Tools/varietycheck.py")
        message(STATUS "varietycheck: no python or no ${target}, no test")
        return()
    endif()
    add_test(NAME varietycheck COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/Tools/varietycheck.py"
                                       --exe "$<TARGET_FILE:${target}>" --work "${CMAKE_BINARY_DIR}/varietycheck")
    set_tests_properties(varietycheck PROPERTIES LABELS "sound;slow" SKIP_RETURN_CODE 77 TIMEOUT 1800)
endfunction()

# family_formcheck(<render target>): the form check (Tools/formcheck.py, 25.12.2026) as the ctest "formcheck", labelled sound
# and slow: what comes back in the scores and what is new, how the harmony opens and how long nothing changes, against bounds
# around what transcriptions of real pieces measure. No audio. Python with numpy; without it the test is skipped (77).
function(family_formcheck target)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_Interpreter_FOUND OR NOT TARGET ${target} OR NOT EXISTS "${CMAKE_SOURCE_DIR}/Tools/formcheck.py")
        message(STATUS "formcheck: no python or no ${target}, no test")
        return()
    endif()
    add_test(NAME formcheck COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/Tools/formcheck.py"
                                    --exe "$<TARGET_FILE:${target}>" --work "${CMAKE_BINARY_DIR}/formcheck")
    set_tests_properties(formcheck PROPERTIES LABELS "sound;slow" SKIP_RETURN_CODE 77 TIMEOUT 1800)
endfunction()

# family_link(<target>): Ableton Link (GPL-2.0-or-later) for the standalone's tempo, bar phase and start/stop with
# other apps (02.10.2026, Plugin/LinkClock.h): this repository's ThirdParty/link, else the sibling Phosphene's, else
# fetched from GitHub (Link-4.1 with its asio). Link's own CMakeLists (examples, tests) is never added: only its config.
function(family_link target)
    set(_dir "")
    foreach(d "${CMAKE_SOURCE_DIR}/ThirdParty/link" "${CMAKE_SOURCE_DIR}/../PsytranceGenerator/ThirdParty/link")
        if(NOT _dir AND EXISTS "${d}/AbletonLinkConfig.cmake")
            set(_dir "${d}")
        endif()
    endforeach()
    if(NOT _dir)
        include(FetchContent)
        FetchContent_Declare(ableton_link
            GIT_REPOSITORY https://github.com/Ableton/link.git
            GIT_TAG        Link-4.1
            GIT_SHALLOW    TRUE
            GIT_SUBMODULES modules/asio-standalone
            SOURCE_SUBDIR  family-no-cmake)   # a folder that does not exist: fetched, not added
        FetchContent_MakeAvailable(ableton_link)
        set(_dir "${ableton_link_SOURCE_DIR}")
    endif()
    include("${_dir}/AbletonLinkConfig.cmake")
    target_link_libraries(${target} PRIVATE Ableton::Link)
    target_compile_definitions(${target} PRIVATE FAMILY_HAS_LINK=1)
endfunction()

# family_juce(<tag>): JUCE for the plugin -- this repository's ThirdParty/JUCE, else the sibling Phosphene's checkout,
# else fetched from GitHub at <tag>. Nothing under Core/ ever includes JUCE.
macro(family_juce tag)
    include(FetchContent)
    set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
    set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    foreach(_family_juce_dir "${CMAKE_SOURCE_DIR}/ThirdParty/JUCE" "${CMAKE_SOURCE_DIR}/../PsytranceGenerator/ThirdParty/JUCE")
        if(NOT FETCHCONTENT_SOURCE_DIR_JUCE AND EXISTS "${_family_juce_dir}/CMakeLists.txt")
            set(FETCHCONTENT_SOURCE_DIR_JUCE "${_family_juce_dir}" CACHE PATH "" FORCE)
        endif()
    endforeach()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${tag}
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endmacro()
