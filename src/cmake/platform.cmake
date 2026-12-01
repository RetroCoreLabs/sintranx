# platform.cmake - which host sintranx is built for, and what that host needs.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# The same shape as nd100x's root CMakeLists.txt: exactly ONE platform variable is set, and
# every other file tests that variable, never WIN32 / APPLE / CMAKE_SYSTEM_NAME again
# (house C standard 12.1: one test per platform).
#
#   PLATFORM_LINUX    Linux, including WSL (the main development host today)
#   PLATFORM_WINDOWS  Windows with MinGW (w64devkit), as nd-lang and nd100x build it
#   PLATFORM_MACOS    macOS
#   PLATFORM_WASM     Emscripten (later)
#
# Only Linux is built and tested today. The other hosts are recognised so that their own
# dependencies go here when they are brought up; until then their configure stops with a
# plain message instead of failing later in a way nobody understands.

set(PLATFORM_LINUX OFF)
set(PLATFORM_WINDOWS OFF)
set(PLATFORM_MACOS OFF)
set(PLATFORM_WASM OFF)

if(WIN32)
    set(PLATFORM_WINDOWS ON)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    set(PLATFORM_WASM ON)
elseif(APPLE)
    set(PLATFORM_MACOS ON)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(PLATFORM_LINUX ON)
else()
    message(FATAL_ERROR "sintranx: no build for host '${CMAKE_SYSTEM_NAME}'")
endif()

option(SX_ALLOW_UNTESTED_HOST
       "Configure on a host where sintranx has not been built yet (Windows, macOS, WASM)" OFF)

if(PLATFORM_LINUX)
    message(STATUS "sintranx: building for Linux")
    # SDL3 is built from its submodule; on Linux it needs the X11/Wayland development
    # packages (the list is in .github/workflows/build.yml). XTEST is switched off in the
    # root CMakeLists.txt because sintranx never sends fake input.
    set(SX_PLATFORM_LIBS m)
elseif(PLATFORM_WINDOWS)
    # MinGW (w64devkit) + Ninja, as nd100x's build.bat. Not built yet: what SDL3 and ndmonlib
    # need there is to be measured when the Windows build is brought up.
    set(SX_PLATFORM_LIBS)
elseif(PLATFORM_MACOS)
    set(SX_PLATFORM_LIBS)
elseif(PLATFORM_WASM)
    set(SX_PLATFORM_LIBS)
endif()

if(NOT PLATFORM_LINUX AND NOT SX_ALLOW_UNTESTED_HOST)
    message(FATAL_ERROR
        "sintranx has only been built on Linux so far.\n"
        "  Configure with -DSX_ALLOW_UNTESTED_HOST=ON to try this host anyway.")
endif()

# The memory checkers. valgrind is only used where it exists (Linux); the sanitizers come from
# the compiler and are switched on with SX_SANITIZE in the root CMakeLists.txt. Running both on
# one build does not work (valgrind cannot run a program built with AddressSanitizer), so the
# valgrind tests are only added to a build without SX_SANITIZE.
set(SX_VALGRIND "")
if(PLATFORM_LINUX AND NOT SX_SANITIZE)
    find_program(SX_VALGRIND_EXE valgrind)
    if(SX_VALGRIND_EXE)
        set(SX_VALGRIND "${SX_VALGRIND_EXE}")
    endif()
endif()
