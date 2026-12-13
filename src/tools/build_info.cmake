# build_info.cmake - writes the build's identity as C (system/build_info.h), on every build.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Run by the target sx_build_info (src/CMakeLists.txt) with cmake -P, so it runs at each build,
# not only when CMake is configured. Given with -D:
#   REPO      the repository's top folder (git runs there)
#   OUT       the C file to write
#   TYPE      CMAKE_BUILD_TYPE
#   COMPILER  compiler id and version
#   HOST      host system name, version and processor at configure time
# The version is `git describe --tags --always --dirty`: the latest tag, or the commit id when
# there is no tag, with -dirty when the tree has changes. The submodules come from
# `git submodule status --recursive`: every submodule in the tree, nested ones too (nd100x
# carries nd500x, ndmonlib carries libxmsg), each with the commit it is at and its describe.

function(c_text out in)
    string(REPLACE "\\" "\\\\" t "${in}")
    string(REPLACE "\"" "\\\"" t "${t}")
    set(${out} "${t}" PARENT_SCOPE)
endfunction()

find_package(Git QUIET)
set(version "unknown")
set(commit "unknown")
set(status "")
if(GIT_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty
                    WORKING_DIRECTORY ${REPO} OUTPUT_VARIABLE version
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
                    WORKING_DIRECTORY ${REPO} OUTPUT_VARIABLE commit
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND ${GIT_EXECUTABLE} submodule status --recursive
                    WORKING_DIRECTORY ${REPO} OUTPUT_VARIABLE status
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
if(version STREQUAL "")
    set(version "unknown")
endif()
if(commit STREQUAL "")
    set(commit "unknown")
endif()
set(dirty 0)
if(version MATCHES "-dirty$")
    set(dirty 1)
endif()
string(TIMESTAMP built "%Y-%m-%d %H:%M:%S")

# One line a submodule: a state character (space, + another commit than the pin, - not checked
# out, U conflict), the commit, the path, then (describe) when git has one.
set(rows "")
set(count 0)
if(NOT status STREQUAL "")
    string(REPLACE "\n" ";" lines "${status}")
    foreach(line IN LISTS lines)
        if(line MATCHES "^(.)([0-9a-f]+) ([^ ]+)( \\((.*)\\))?$")
            set(state "${CMAKE_MATCH_1}")
            set(sha "${CMAKE_MATCH_2}")
            c_text(path "${CMAKE_MATCH_3}")
            c_text(desc "${CMAKE_MATCH_5}")
            set(note "")
            if(state STREQUAL "+")
                set(note "not the pinned commit")
            elseif(state STREQUAL "-")
                set(note "not checked out")
            elseif(state STREQUAL "U")
                set(note "merge conflict")
            endif()
            string(APPEND rows "    {\"${path}\", \"${sha}\", \"${desc}\", \"${note}\"},\n")
            math(EXPR count "${count} + 1")
        endif()
    endforeach()
endif()
if(count EQUAL 0)
    set(rows "    {\"\", \"\", \"\", \"\"}, /* none found */\n")
endif()

c_text(version_c "${version}")
c_text(type_c "${TYPE}")
c_text(compiler_c "${COMPILER}")
c_text(host_c "${HOST}")
file(WRITE "${OUT}.new"
"/* Written by tools/build_info.cmake at each build; not kept in git. */
#include \"build_info.h\"

const char sx_build_version[] = \"${version_c}\";
const char sx_build_commit[] = \"${commit}\";
const int sx_build_dirty = ${dirty};
const char sx_build_time[] = \"${built}\";
const char sx_build_type[] = \"${type_c}\";
const char sx_build_compiler[] = \"${compiler_c}\";
const char sx_build_host[] = \"${host_c}\";
const SxBuildModule sx_build_modules[] = {
${rows}};
const size_t sx_build_module_count = ${count};
")
file(RENAME "${OUT}.new" "${OUT}")
