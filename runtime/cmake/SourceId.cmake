# The id online play knows a build by: git's ids of the folders that make the game, so games built from
# the same source match, whatever system each was built on. Build-MKW100.ps1 works it out in the same
# way and passes it as MKW100_SOURCE_ID; this is for every build without that script (Mac, Linux, cmake
# by hand). Empty for a checkout with changes in those folders (line endings aside) or without git: such
# a build only plays online with a copy of itself. Keep the folders and the order as in Build-MKW100.ps1
# (scripts/mkw100/test_source_id.py compares the two).
set(MKW100_SOURCE_ID_PATHS Build-MKW100.ps1 aurora-main patches projects runtime translator)

function(mkw100_source_id repo result)
    set(${result} "" PARENT_SCOPE)
    find_program(MKW100_GIT_PROGRAM NAMES git)
    mark_as_advanced(MKW100_GIT_PROGRAM)
    if(NOT MKW100_GIT_PROGRAM)
        return()
    endif()
    # The checkout's own git only: a copy of the files inside some other repository has no id.
    execute_process(COMMAND "${MKW100_GIT_PROGRAM}" -C "${repo}" rev-parse --show-prefix
        OUTPUT_VARIABLE prefix RESULT_VARIABLE failed ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(failed OR prefix)
        return()
    endif()
    # Worked out again after every commit, pull or switch, not only when a CMake file changes.
    execute_process(COMMAND "${MKW100_GIT_PROGRAM}" -C "${repo}" rev-parse --git-path logs/HEAD
        OUTPUT_VARIABLE moves ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    get_filename_component(moves "${moves}" ABSOLUTE BASE_DIR "${repo}")
    if(NOT CMAKE_SCRIPT_MODE_FILE AND EXISTS "${moves}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${moves}")
    endif()
    execute_process(COMMAND "${MKW100_GIT_PROGRAM}" -C "${repo}" diff --quiet --ignore-cr-at-eol --ignore-submodules=dirty HEAD -- ${MKW100_SOURCE_ID_PATHS}
        RESULT_VARIABLE changed OUTPUT_QUIET ERROR_QUIET)
    execute_process(COMMAND "${MKW100_GIT_PROGRAM}" -C "${repo}" ls-tree HEAD -- ${MKW100_SOURCE_ID_PATHS}
        OUTPUT_VARIABLE trees RESULT_VARIABLE failed ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(failed OR changed OR NOT trees)
        return()
    endif()
    string(REPLACE "\r" "" trees "${trees}")
    string(SHA256 sum "${trees}")
    string(SUBSTRING "${sum}" 0 16 sum)
    set(${result} "${sum}" PARENT_SCOPE)
endfunction()

# cmake -DREPO=<checkout> -P SourceId.cmake: prints the id (for the test, and to look one up).
if(CMAKE_SCRIPT_MODE_FILE AND DEFINED REPO)
    mkw100_source_id("${REPO}" id)
    message(STATUS "MKW100_SOURCE_ID=${id}")
endif()
