cmake_minimum_required(VERSION 3.16)

# sintranx: one program that behaves like one SINTRAN III system.
# Every source lives under src/ (house layout); run cmake with -S src.
project(sintranx VERSION 0.1.0 DESCRIPTION "SINTRAN III on a host OS" LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# SDL3 is a git submodule (src/external/SDL, tag release-3.4.22), built here as a
# static library, so nothing has to be installed on the machine.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
# XTEST is the X11 extension for sending fake input events; sintranx never sends any, and the
# WSL Ubuntu 22.04 machine has no libxtst-dev, so SDL would refuse to configure without this.
set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)
add_subdirectory(external/SDL EXCLUDE_FROM_ALL)

# The text grid of a console window: no SDL in it, so the unit tests run without a display.
add_library(sxconsole STATIC app/console.c)
target_include_directories(sxconsole PUBLIC app)
target_link_libraries(sxconsole PUBLIC SDL3::SDL3-static)

add_executable(sintranx app/main.c)
target_link_libraries(sintranx PRIVATE sxconsole SDL3::SDL3-static)

enable_testing()
add_executable(sintranx_unit_tests tests/test_main.c tests/test_console.c)
target_link_libraries(sintranx_unit_tests PRIVATE sxconsole)
add_test(NAME unit COMMAND sintranx_unit_tests)
