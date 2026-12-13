# platform.cmake - which host sintranx is built for, and what that host needs.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# The same shape as nd100x's root CMakeLists.txt: exactly ONE platform variable is set, and
# every other file tests that variable, never WIN32 / APPLE / CMAKE_SYSTEM_NAME again
# (house C standard 12.1: one test per platform).
#
#   PLATFORM_LINUX    Linux, including WSL (the main development host)
#   PLATFORM_WINDOWS  Windows x64 with MinGW-w64 GCC (MSYS2 MINGW64), as nd100x, nd500x and
#                     libxmsg make their Windows releases (.github/workflows/build.yml)
#   PLATFORM_MACOS    macOS (Apple clang)
#   PLATFORM_WASM     Emscripten (later)
#
# Linux, Windows and macOS are built and tested in CI. WASM is recognised but not built yet: its
# configure stops with a plain message instead of failing later in a way nobody understands.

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
       "Configure on a host where sintranx has not been built yet (WASM)" OFF)

if(PLATFORM_LINUX)
    message(STATUS "sintranx: building for Linux")
    # SDL3 is built from its submodule; on Linux it needs the X11/Wayland development
    # packages (the list is in .github/workflows/build.yml). XTEST is switched off in the
    # root CMakeLists.txt because sintranx never sends fake input.
    set(SX_PLATFORM_LIBS m)
elseif(PLATFORM_WINDOWS)
    message(STATUS "sintranx: building for Windows")
    # MinGW-w64 GCC. ws2_32: Winsock (host/sx_net.c). _WIN32_WINNT 0x0601 (Windows 7 and later)
    # makes the MinGW headers declare WSAPoll and WSAPOLLFD, which sx_net.c, nd100x and nd500x use.
    set(SX_PLATFORM_LIBS ws2_32)
    add_compile_definitions(_WIN32_WINNT=0x0601)
    # printf, snprintf, vsnprintf ... are MinGW's own C99 ones, not msvcrt.dll's, which knows no
    # %zu, %lld or %hhu. Set here, before every add_subdirectory, so it reaches every target,
    # the externals' included. host/sx_host.h SX_PRINTF_FUNC checks formats against this printf.
    add_compile_definitions(__USE_MINGW_ANSI_STDIO=1)
    # MinGW's <time.h> declares the POSIX localtime_r and gmtime_r (over its localtime_s and
    # gmtime_s) only when _POSIX_THREAD_SAFE_FUNCTIONS is defined; the code calls the POSIX names
    # on every host (run.c, subsys/nd100/nd100.c, apps/time_tool.c).
    add_compile_definitions(_POSIX_THREAD_SAFE_FUNCTIONS=200112L)
    # One sintranx.exe with nothing beside it: libgcc and winpthread are linked in, not loaded from
    # libgcc_s_seh-1.dll and libwinpthread-1.dll (SDL3 is static already, SDL_STATIC in
    # CMakeLists.txt).
    add_link_options(-static)
    # The ssh server is not built on Windows: its host key check (net/ssh_key.c) refuses a key
    # file that another user may read, by the POSIX owner and mode bits, which Windows files do
    # not have. Without it net/ssh_none.c answers --ssh with "built without the ssh server".
    # BUGS.md S90.
    set(SX_SSH OFF CACHE BOOL "Build the ssh server (libssh and Mbed TLS from their submodules)")
elseif(PLATFORM_MACOS)
    message(STATUS "sintranx: building for macOS")
    # SDL3's static target brings the Apple frameworks it needs (Cocoa, Metal, ...).
    set(SX_PLATFORM_LIBS)
elseif(PLATFORM_WASM)
    set(SX_PLATFORM_LIBS)
endif()

if(PLATFORM_WASM AND NOT SX_ALLOW_UNTESTED_HOST)
    message(FATAL_ERROR
        "sintranx has not been built for WebAssembly yet.\n"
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
