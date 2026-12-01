cmake_minimum_required(VERSION 3.16)

# sintranx: one program that behaves like one SINTRAN III system.
# Every source lives under src/ (house layout); run cmake with -S src.
project(sintranx VERSION 0.1.0 DESCRIPTION "SINTRAN III on a host OS" LANGUAGES C CXX)

# House C standard (c-coding-standard skill): gnu11 pinned, never the compiler default.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # clang-tidy reads it

option(HOUSE_WERROR "Treat warnings as errors (set in CI only)" OFF)
option(SX_SANITIZE "Build with the address and undefined-behaviour sanitizers" OFF)

# Tier A warnings: must stay clean in sintranx's own code. Not applied to the submodules.
add_library(house_warnings INTERFACE)
target_compile_options(house_warnings INTERFACE
    -Wall -Wextra -Wformat=2 -Wimplicit-fallthrough
    -Wstrict-prototypes -Wmissing-prototypes -Wold-style-definition
    -Wshadow -Wpointer-arith -Wundef -Wvla -Wwrite-strings
    -Werror=implicit-function-declaration
    -Werror=incompatible-pointer-types
    -Werror=int-conversion
    -Werror=format-security)
if(HOUSE_WERROR)
    target_compile_options(house_warnings INTERFACE -Werror)
endif()

# sintranx is one host process for every user (src/docs/os-design.md), so a memory fault in
# our own code can reach another user's state. The sanitizer build is how CI catches those.
if(SX_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
endif()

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

# ndmonlib: the SINTRAN III monitor calls and the state they keep (src/external/ndmonlib,
# changed only in its own repository). One copy in the program: the one SINTRAN core
# (src/docs/os-design.md). Its tests and tools are skipped when it is a subdirectory.
add_subdirectory(external/ndmonlib EXCLUDE_FROM_ALL)

# The text grid of a console window. It uses only SDL's mutex and condition, never video, so
# the unit tests run without a display.
add_library(sxconsole STATIC app/console.c)
target_include_directories(sxconsole PUBLIC app)
target_link_libraries(sxconsole PUBLIC SDL3::SDL3-static PRIVATE house_warnings)

# The command names: made from the data file src/shell/commands.txt at build time.
set(SX_COMMANDS_C ${CMAKE_CURRENT_BINARY_DIR}/commands_table.c)
add_custom_command(OUTPUT ${SX_COMMANDS_C}
    COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/shell/commands.txt
            -DOUT=${SX_COMMANDS_C} -P ${CMAKE_CURRENT_SOURCE_DIR}/shell/gen_commands_table.cmake
    DEPENDS shell/commands.txt shell/gen_commands_table.cmake
    COMMENT "Command names from commands.txt")

# The sintranx shell: line editing, command lookup, the command loop.
add_library(sxshell STATIC shell/line_editor.c shell/command_lookup.c shell/shell.c ${SX_COMMANDS_C})
target_include_directories(sxshell PUBLIC shell)
target_link_libraries(sxshell PUBLIC sxconsole PRIVATE house_warnings)

# The desktop's window manager: where windows are, front-to-back order, hit testing. No SDL.
add_library(sxsystem STATIC system/tasks.c)
target_include_directories(sxsystem PUBLIC system)
target_link_libraries(sxsystem PUBLIC SDL3::SDL3-static PRIVATE house_warnings)

add_library(sxkernel STATIC kernel/kernel.c)
target_include_directories(sxkernel PUBLIC kernel)
target_link_libraries(sxkernel PUBLIC SDL3::SDL3-static PRIVATE house_warnings)

add_library(sxcore STATIC core/core.c)
target_include_directories(sxcore PUBLIC core)
target_link_libraries(sxcore PUBLIC sxkernel PRIVATE mon house_warnings)

add_library(sxdesktop STATIC desktop/wm.c)
target_include_directories(sxdesktop PUBLIC desktop)
target_link_libraries(sxdesktop PRIVATE house_warnings)

add_executable(sintranx app/main.c)
target_link_libraries(sintranx PRIVATE sxcore sxkernel sxsystem sxdesktop sxshell sxconsole SDL3::SDL3-static house_warnings)

enable_testing()
add_executable(sintranx_unit_tests tests/test_main.c tests/test_console.c tests/test_shell.c tests/test_wm.c tests/test_tasks.c tests/test_kernel.c tests/test_core.c)
target_link_libraries(sintranx_unit_tests PRIVATE mon sxcore sxkernel sxsystem sxdesktop sxshell sxconsole house_warnings)
add_test(NAME unit COMMAND sintranx_unit_tests)
