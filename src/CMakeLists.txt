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

# Which host this is, its own dependencies, and whether valgrind is there (cmake/platform.cmake).
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/platform.cmake)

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
# SDL's headers are someone else's code: included as system headers (-isystem), so the house
# warnings are not applied to them. SDL_main_impl.h defines WinMain in app/main.c on Windows,
# with no prototype before it (-Wmissing-prototypes stopped the Windows -Werror build).
# add_subdirectory(... SYSTEM) needs CMake 3.25; this property works from 3.16.
# The include folders are on SDL3_Headers, which SDL3-static links.
get_target_property(SX_SDL_INCLUDES SDL3_Headers INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(SDL3_Headers PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
                                              "${SX_SDL_INCLUDES}")

# ndmonlib: the SINTRAN III monitor calls and the state they keep (src/external/ndmonlib,
# changed only in its own repository). One copy in the program: the one SINTRAN core
# (src/docs/os-design.md). Its tests and tools are skipped when it is a subdirectory.
# The XMSG link to another system over TCP (net/xlink.h, PLAN.md Phase 2): ndmonlib's network side
# (mon_xmsg_net) on libxmsg, and libxmsg's xmsg::tcp for the line. A browser build has no sockets.
if(NOT PLATFORM_WASM)
    set(NDMONLIB_WITH_LIBXMSG ON CACHE BOOL "" FORCE)
    set(XMSG_WITH_TCP ON CACHE BOOL "" FORCE)
endif()
# SX_NDMONLIB_DIR: the ndmonlib folder the whole build uses. The default is the pinned submodule.
# Another folder (an export of one ndmonlib commit, git archive <sha> | tar -x, or the working
# tree of an ndmonlib checkout) builds sintranx against that commit without moving the pin.
# It is the only ndmonlib in the build: nd100x and nd500x see the mon target made here and use it
# instead of their own external/ndmonlib.
set(SX_NDMONLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/ndmonlib" CACHE PATH
    "The ndmonlib source folder for the whole build (default: the pinned submodule)")
get_filename_component(SX_NDMONLIB_DIR "${SX_NDMONLIB_DIR}" ABSOLUTE)
if(NOT EXISTS "${SX_NDMONLIB_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "SX_NDMONLIB_DIR: no ndmonlib in ${SX_NDMONLIB_DIR} (no CMakeLists.txt)")
endif()
message(STATUS "ndmonlib: ${SX_NDMONLIB_DIR}")
add_subdirectory(${SX_NDMONLIB_DIR} ${CMAKE_CURRENT_BINARY_DIR}/external/ndmonlib EXCLUDE_FROM_ALL)

# nd100x: the ND-100 CPU and machine with its run-one-program libraries nd100_mon and
# nd100_run, and inside it nd500x with nd500_mon and nd500_run (docs/RUN-PROGRAM-LIBRARY.md
# in both). As a subproject nd100x builds libraries only (ND100X_LIBRARIES_ONLY) and uses the
# mon target above, so the program holds one ndmonlib. Its debugger is not wanted here.
# ND100X_CPU_LOCAL: a CPU for each ND-100 program instead of one in the process.
set(DEBUGGER_ENABLED OFF CACHE BOOL "" FORCE)
set(ND100X_CPU_LOCAL ON CACHE BOOL "" FORCE)
# SX_ND100X_DIR: the nd100x folder the build uses. The default is the pinned submodule. Another
# folder (an export of one nd100x commit, or the working tree of an nd100x checkout) builds
# sintranx against that nd100x without moving the pin, as SX_NDMONLIB_DIR does for ndmonlib.
set(SX_ND100X_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/nd100x" CACHE PATH
    "The nd100x source folder for the build (default: the pinned submodule)")
get_filename_component(SX_ND100X_DIR "${SX_ND100X_DIR}" ABSOLUTE)
if(NOT EXISTS "${SX_ND100X_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "SX_ND100X_DIR: no nd100x in ${SX_ND100X_DIR} (no CMakeLists.txt)")
endif()
message(STATUS "nd100x: ${SX_ND100X_DIR}")
add_subdirectory(${SX_ND100X_DIR} ${CMAKE_CURRENT_BINARY_DIR}/external/nd100x EXCLUDE_FROM_ALL)

# The ssh server (src/net, src/docs/ssh-server.md). A browser build has no listening sockets.
option(SX_SSH "Build the ssh server (libssh and Mbed TLS from their submodules)" ON)
if(SX_SSH AND NOT PLATFORM_WASM)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/ssh.cmake)
endif()

# The TDV 2200 and VT100 terminals and their keyboards: the C library of RetroTermWeb (only its
# src/c folder; its tests, rt_dump and the SDL examples are built only when src/c is the project).
# 80 columns: the consoles have no 132-column mode (owner, 2026-12-03).
set(RT_MAX_COLS 80 CACHE STRING "" FORCE)
set(RT_DUMP OFF CACHE BOOL "" FORCE)
add_subdirectory(external/RetroTermWeb/src/c EXCLUDE_FROM_ALL)

# The screen of a console window: an RtTerm. It uses only SDL's mutex and condition, never
# video, so the unit tests run without a display.
add_library(sxconsole STATIC app/console.c)
target_include_directories(sxconsole PUBLIC app)
target_link_libraries(sxconsole PUBLIC SDL3::SDL3-static retroterm PRIVATE house_warnings)

# The command names: made at build time from ndmonlib's measured list (metadata/sintran_commands.txt).
set(SX_COMMANDS_C ${CMAKE_CURRENT_BINARY_DIR}/commands_table.c)
add_custom_command(OUTPUT ${SX_COMMANDS_C}
    COMMAND ${CMAKE_COMMAND} -DIN=${SX_NDMONLIB_DIR}/metadata/sintran_commands.txt
            -DOUT=${SX_COMMANDS_C} -P ${CMAKE_CURRENT_SOURCE_DIR}/shell/gen_commands_table.cmake
    DEPENDS ${SX_NDMONLIB_DIR}/metadata/sintran_commands.txt shell/gen_commands_table.cmake
    COMMENT "Command names from ndmonlib sintran_commands.txt")

# The @ prompt's names and their lookup: ndmonlib's command list (above) and sintranx's own
# commands (shell/own_commands.h), with the short-form rule (shell/command_lookup.h). No other
# library is needed, so the runner, the shell and the help all use it.
add_library(sxlookup STATIC shell/command_lookup.c shell/own_commands.c ${SX_COMMANDS_C})
target_include_directories(sxlookup PUBLIC shell)
target_link_libraries(sxlookup PRIVATE house_warnings)

# The subsystems' interface and registry (subsys/subsys.h).
add_library(sxsubsys STATIC subsys/subsys.c subsys/program.c)
target_include_directories(sxsubsys PUBLIC subsys)
target_link_libraries(sxsubsys PUBLIC sxkernel sxproc SDL3::SDL3-static PRIVATE house_warnings)

# The ND-100: the only library that uses nd100x (subsys/nd100/nd100.h).
add_library(sxnd100 STATIC subsys/nd100/nd100.c subsys/nd100/nd100_window.c)
target_include_directories(sxnd100 PUBLIC subsys/nd100)
target_link_libraries(sxnd100 PUBLIC sxsubsys PRIVATE sxcore nd100_run mon house_warnings)

# The ND-500: the only library that uses nd500x (subsys/nd500/nd500.h).
add_library(sxnd500 STATIC subsys/nd500/nd500.c subsys/nd500/nd500_domain.c subsys/nd500/nd500_window.c)
target_include_directories(sxnd500 PUBLIC subsys/nd500)
target_link_libraries(sxnd500 PUBLIC sxsubsys PRIVATE nd500_run mon house_warnings)

# The .snx subsystem: WebAssembly modules on libwasmvm (submodule external/libwasmvm, the
# libraries only: the engine, target wasmvm, and its .snx add-on, target wasmvm_snx;
# subsys/snx/snx.h).
add_subdirectory(external/libwasmvm/src ${CMAKE_BINARY_DIR}/libwasmvm EXCLUDE_FROM_ALL)
add_library(sxsnx STATIC subsys/snx/snx.c)
target_include_directories(sxsnx PUBLIC subsys/snx)
target_link_libraries(sxsnx PUBLIC sxsubsys PRIVATE wasmvm wasmvm_snx mon house_warnings)

# The native subsystem (subsys/native/native_programs.h); the programs are given to it.
add_library(sxnativesub STATIC subsys/native/native_programs.c)
target_include_directories(sxnativesub PUBLIC subsys/native)
target_link_libraries(sxnativesub PUBLIC sxsubsys PRIVATE house_warnings)

# The sintranx shell: line editing, command lookup, the command loop.
# Running programs: the program lookup, the terminal sessions, nd100x's run library with its
# MON calls queued to the kernel thread (run/run.h).
add_library(sxrun STATIC run/run.c run/mon175.c session/password.c)
target_include_directories(sxrun PUBLIC run)
target_link_libraries(sxrun PUBLIC sxconsole sxkernel sxproc sxsubsys sxlookup PRIVATE sxnd100 sxnd500 sxsnx sxnativesub mon house_warnings)

# TADADM: CONNECT-TO from another machine (or this one) logs in on a TAD (tad/tad.h; ndmonlib
# src/tadadm, its BUGS.md M80).
target_sources(sxrun PRIVATE tad/tad.c)
target_include_directories(sxrun PUBLIC tad)
target_link_libraries(sxrun PRIVATE mon_tadadm)

# The group ADMIN and the files of SYSTEM that say what sintranx does (session/admin.h).
target_sources(sxrun PRIVATE session/admin.c session/system_file.c session/keyboard_setting.c session/desktop_setting.c)
target_include_directories(sxrun PUBLIC session)

# The password hash is made slow on purpose (600000 rounds). In an unoptimised build one check
# takes seconds, so this one file is always optimised.
set_source_files_properties(${SX_NDMONLIB_DIR}/src/support/mon_auth_hash.c
                            TARGET_DIRECTORY mon PROPERTIES COMPILE_OPTIONS "-O2")

# The SINTRAN help (help/sx_help.h): the commands and their descriptions, read at run time from
# ndmonlib's test/commands/commands.json in the ndmonlib of this build (lane 2, the manual
# ND-60.128.5 and nd100x's help file; no copy in this repository), or from the file the
# environment variable SX_HELP_FILE names.
add_library(sxhelp STATIC help/sx_help.c)
target_include_directories(sxhelp PUBLIC help)
target_compile_definitions(sxhelp PRIVATE
    SX_HELP_FILE_DEFAULT="${SX_NDMONLIB_DIR}/test/commands/commands.json")
target_link_libraries(sxhelp PUBLIC sxlookup PRIVATE sxrun mon cjson_objects SDL3::SDL3-static house_warnings)

# The MCP server (mcp/mcp.h): TCP port 5800 on 127.0.0.1, MCP over HTTP; cJSON from ndmonlib's
# submodule (target cjson_objects), the one copy in the program.
# The door native programs have into the kernel (native/native.h).
add_library(sxnative STATIC native/native.c native/nativetext.c native/textform.c)
target_include_directories(sxnative PUBLIC native)
target_link_libraries(sxnative PUBLIC sxrun PRIVATE mon house_warnings)

# Screen elements for native programs (ui/ui.h) and the file browser (apps/files.h).
add_library(sxui STATIC ui/ui.c)
target_include_directories(sxui PUBLIC ui)
target_link_libraries(sxui PUBLIC sxdesktop SDL3::SDL3-static PRIVATE house_warnings)
# Tektronix 4010/4014 graphics for the terminal window (tek/, src/docs/plan-tektronix.md).
add_library(sxtek STATIC tek/tek_gin.c)
target_include_directories(sxtek PUBLIC tek)
target_link_libraries(sxtek PRIVATE house_warnings)

# The drawing core (draw/raster.h).
add_library(sxdraw STATIC draw/raster.c)
target_include_directories(sxdraw PUBLIC draw)
target_link_libraries(sxdraw PRIVATE house_warnings)

# MON 175B, the window call (win/wincall.h).
add_library(sxwin STATIC win/wincall.c win/textedit.c win/rowlist.c win/cliptext.c win/drawing.c win/picture.c win/menubar.c)
target_include_directories(sxwin PUBLIC win)
target_link_libraries(sxwin PUBLIC sxui sxdraw PRIVATE house_warnings)
# The graphics library, native build (gfx/gfx.h); its ND builds are in gfx/nd.
add_library(sxgfx STATIC gfx/gfx_block.c gfx/gfx_draw.c)
target_include_directories(sxgfx PUBLIC gfx)
target_link_libraries(sxgfx PUBLIC sxwin PRIVATE house_warnings)
# The process record: what a running program holds (proc/proc.h).
add_library(sxproc STATIC proc/proc.c)
target_include_directories(sxproc PUBLIC proc)
target_link_libraries(sxproc PUBLIC sxwin sxsystem SDL3::SDL3-static PRIVATE house_warnings)
add_library(sxapps STATIC apps/files.c apps/windemo.c apps/drawdemo.c apps/wincalls.c apps/editdialogs.c apps/editor.c apps/notice.c apps/services_tool.c apps/users_tool.c apps/keys_tool.c apps/vm_tool.c apps/help_tool.c apps/control_panel.c apps/control_icons.c apps/terminals_tool.c apps/inspector.c apps/network_tool.c apps/time_tool.c apps/desktop_tool.c apps/about_tool.c apps/drives_tool.c)
target_include_directories(sxapps PUBLIC apps)
target_link_libraries(sxapps PUBLIC sxnativesub sxproc sxwin sxgfx sxui sxnative sxrun sxconsole sxservices sxvm sxhelp sxsysinfo sxdiscs PRIVATE mon house_warnings)

# The log-in page (login/page.h).
add_library(sxlogin STATIC login/page.c login/logout.c)
target_include_directories(sxlogin PUBLIC login)
target_link_libraries(sxlogin PUBLIC sxui sxdesktop sxwin sxproc sxsubsys SDL3::SDL3-static PRIVATE house_warnings)

# The virtual machine definitions and the VM manager's actions (vm/vm_file.h, vm/vm_manager.h).
add_library(sxvm STATIC vm/vm_file.c vm/vm_manager.c)
target_include_directories(sxvm PUBLIC vm)
target_link_libraries(sxvm PRIVATE cjson_objects house_warnings)

add_library(sxmcp STATIC mcp/mcp.c mcp/mcp_steps.c)
target_include_directories(sxmcp PUBLIC mcp)
target_link_libraries(sxmcp PUBLIC sxconsole sxsystem sxrun PRIVATE sxhelp sxsysinfo cjson_objects house_warnings)

add_library(sxshell STATIC shell/line_editor.c shell/shell.c shell/batch.c)
target_include_directories(sxshell PUBLIC shell)
target_link_libraries(sxshell PUBLIC sxconsole sxrun sxlookup sxhelp mon PRIVATE cjson_objects house_warnings)

# Terminals over the network: the ssh server, or only the answer that it is not built in.
if(TARGET sx_libssh)
    add_library(sxnet STATIC net/line.c net/ssh.c net/ssh_begin.c net/ssh_guard.c net/ssh_key.c
        net/ssh_setting.c net/xterm_keys.c)
    target_link_libraries(sxnet PRIVATE sx_libssh mon)
else()
    add_library(sxnet STATIC net/ssh_none.c)
endif()
target_include_directories(sxnet PUBLIC net)
target_link_libraries(sxnet PUBLIC sxrun sxsession sxsystem sxservices sxservicefile PRIVATE sxshell house_warnings)

# The desktop's window manager: where windows are, front-to-back order, hit testing. No SDL.
# The host layer (host/sx_host.h, host/sx_net.h): folders, absolute paths and TCP sockets, the
# same call on Linux, macOS and Windows (Winsock there). SX_PLATFORM_LIBS: cmake/platform.cmake.
add_library(sxhost STATIC host/sx_net.c host/sx_files.c host/sx_md5.c)
target_include_directories(sxhost PUBLIC host)
target_link_libraries(sxhost PUBLIC SDL3::SDL3-static ${SX_PLATFORM_LIBS} PRIVATE house_warnings)
# norskdata-ndfs (src/external/norskdata-ndfs): the C library that reads and writes NDFS disc images,
# for the disc drives below. Only its library is built here, from its own source folder: its
# CMakeLists.txt also adds its full test suite (ten minutes) and ndtool, which sintranx does not run.
# SX_NDFS_DIR: the norskdata-ndfs folder used, the pinned submodule by default; another checkout tests
# sintranx against it without moving the pin, as SX_NDMONLIB_DIR does for ndmonlib.
set(SX_NDFS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/norskdata-ndfs" CACHE PATH
    "norskdata-ndfs source folder (default: the pinned submodule)")
get_filename_component(SX_NDFS_DIR "${SX_NDFS_DIR}" ABSOLUTE)
if(NOT EXISTS "${SX_NDFS_DIR}/ndfs-c/include/ndfs/filesystem.h")
    message(FATAL_ERROR "SX_NDFS_DIR: no norskdata-ndfs in ${SX_NDFS_DIR} (no ndfs-c/include/ndfs/filesystem.h)")
endif()
message(STATUS "norskdata-ndfs: ${SX_NDFS_DIR}")
file(GLOB SX_NDFS_SOURCES CONFIGURE_DEPENDS ${SX_NDFS_DIR}/ndfs-c/src/*.c)
add_library(sx_ndfs STATIC ${SX_NDFS_SOURCES})
target_include_directories(sx_ndfs
    PUBLIC  ${SX_NDFS_DIR}/ndfs-c/include
    PRIVATE ${SX_NDFS_DIR}/ndfs-c/src)
# The stdio backend (ndfs_open_file): an image opened in place on the host.
target_compile_definitions(sx_ndfs PUBLIC NDFS_WITH_STDIO_BACKEND)
set_target_properties(sx_ndfs PROPERTIES C_STANDARD 99 C_EXTENSIONS OFF)
# The disc drives (host/sx_discs.h): images mounted in drive units, and the host file entry ndmonlib
# reads and writes files through (nd-lang docs/entered-directories-2026-12-18.md).
add_library(sxdiscs STATIC host/sx_discs.c)
target_include_directories(sxdiscs PUBLIC host)
target_link_libraries(sxdiscs PUBLIC mon sx_ndfs PRIVATE cjson_objects house_warnings)
# The log-in sessions (session/session.h).
add_library(sxsession STATIC session/session.c session/reaper.c)
target_include_directories(sxsession PUBLIC session)
target_link_libraries(sxsession PUBLIC SDL3::SDL3-static PRIVATE house_warnings)

add_library(sxservices STATIC services/services.c)
# The service records (services/service_file.h): JSON files in SINTRANX/services, cJSON.
add_library(sxservicefile STATIC services/service_file.c services/initial_commands.c)
target_include_directories(sxservicefile PUBLIC services)
target_link_libraries(sxservicefile PUBLIC sxservices sxrun sxconsole mon PRIVATE cjson_objects house_warnings)
target_include_directories(sxservices PUBLIC services)
target_link_libraries(sxservices PUBLIC sxsystem SDL3::SDL3-static PRIVATE house_warnings)

add_library(sxsystem STATIC system/tasks.c)
target_include_directories(sxsystem PUBLIC system)
target_link_libraries(sxsystem PUBLIC sxsession SDL3::SDL3-static PRIVATE house_warnings)

# What this sintranx is (system/build_info.h): tools/build_info.cmake writes sx_build_info.c at
# every build (the target sx_build_info has no outputs CMake could call up to date), so the
# version and the build time on the task bar and in About are always this build's.
set(SX_BUILD_INFO_C ${CMAKE_CURRENT_BINARY_DIR}/sx_build_info.c)
add_custom_target(sx_build_info
    COMMAND ${CMAKE_COMMAND} -DREPO=${CMAKE_CURRENT_SOURCE_DIR}/.. -DOUT=${SX_BUILD_INFO_C}
            "-DTYPE=${CMAKE_BUILD_TYPE}"
            "-DCOMPILER=${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}"
            "-DHOST=${CMAKE_HOST_SYSTEM_NAME} ${CMAKE_HOST_SYSTEM_VERSION} ${CMAKE_HOST_SYSTEM_PROCESSOR}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_info.cmake
    BYPRODUCTS ${SX_BUILD_INFO_C}
    COMMENT "sintranx build info"
    VERBATIM)
# The About text (system/sysinfo.h) with the build info.
add_library(sxsysinfo STATIC system/sysinfo.c ${SX_BUILD_INFO_C})
add_dependencies(sxsysinfo sx_build_info)
target_include_directories(sxsysinfo PUBLIC system)
target_link_libraries(sxsysinfo PUBLIC sxsystem sxhost SDL3::SDL3-static PRIVATE house_warnings)

add_library(sxkernel STATIC kernel/kernel.c)
target_include_directories(sxkernel PUBLIC kernel)
target_link_libraries(sxkernel PUBLIC SDL3::SDL3-static PRIVATE house_warnings)

add_library(sxcore STATIC core/core.c)
target_include_directories(sxcore PUBLIC core)
# sxnd500: the ND-500 domain host core.c gives ndmonlib with the other host services (subsys/nd500/nd500_domain.h).
target_link_libraries(sxcore PUBLIC sxkernel PRIVATE mon sxdiscs sxnd500 cjson_objects house_warnings)

add_library(sxdesktop STATIC desktop/wm.c)
target_include_directories(sxdesktop PUBLIC desktop)
target_link_libraries(sxdesktop PRIVATE house_warnings)

# The mouse pointer sintranx draws itself where the system one does not show (app/pointer.h).
add_library(sxpointer STATIC app/pointer.c)
target_include_directories(sxpointer PUBLIC app)
target_link_libraries(sxpointer PUBLIC SDL3::SDL3-static PRIVATE house_warnings)

add_executable(sintranx app/main.c)
target_link_libraries(sintranx PRIVATE sxdiscs sxnet sxproc sxwin sxapps sxui sxnative sxmcp sxcore sxkernel sxsystem sxdesktop sxshell sxconsole
                      SDL3::SDL3-static ${SX_PLATFORM_LIBS} house_warnings)
target_link_libraries(sintranx PRIVATE sxlogin sxservices sxservicefile sxpointer sxvm sxsysinfo)
if(TARGET mon_xmsg_net AND TARGET xmsg::tcp)
    add_library(sxxlink STATIC net/xlink.c)
    target_include_directories(sxxlink PUBLIC net)
    target_link_libraries(sxxlink PUBLIC sxkernel PRIVATE mon mon_xmsg_net xmsg::tcp cjson_objects
                          SDL3::SDL3-static house_warnings)
    target_link_libraries(sintranx PRIVATE sxxlink)
    target_compile_definitions(sintranx PRIVATE SX_HAVE_XLINK)
    # The COSMOS file-access client (ndmonlib mon_fa_client.h): LIST-FILES and COPY-FILE with a
    # name on the system at the other end of the link.
    if(TARGET mon_fa_client)
        target_link_libraries(sxxlink PRIVATE mon_fa_client)
        target_compile_definitions(sxxlink PRIVATE SX_HAVE_FA_CLIENT)
    endif()
endif()
# The COSMOS file server *FA-SERVER (cosmos/fa.h): ndmonlib's mon_fa_service, built when ndmonlib is
# built with libxmsg (NDMONLIB_WITH_LIBXMSG); a service, off until SYSTEM starts it.
if(TARGET mon_fa_service)
    add_library(sxfa STATIC cosmos/fa.c)
    target_include_directories(sxfa PUBLIC cosmos)
    target_link_libraries(sxfa PUBLIC sxkernel sxservices sxservicefile PRIVATE mon mon_fa_service
                          SDL3::SDL3-static house_warnings)
    target_link_libraries(sintranx PRIVATE sxfa)
    target_compile_definitions(sintranx PRIVATE SX_HAVE_FA)
endif()

# The graphics measurements (docs/analysis-graphics-architecture.md section 6): a tool, run by
# hand, not a test - its numbers depend on the machine.
add_executable(gfx_measure tools/gfx_measure.c)
target_include_directories(gfx_measure PRIVATE kernel)
target_link_libraries(gfx_measure PRIVATE sxwin sxkernel house_warnings)

enable_testing()
add_executable(sintranx_unit_tests tests/test_main.c tests/test_console.c tests/test_shell.c tests/test_wm.c tests/test_tasks.c tests/test_kernel.c tests/test_core.c tests/test_run.c tests/test_mcp.c tests/test_native.c tests/test_files.c tests/test_wincall.c tests/test_proc.c tests/test_tek.c tests/test_editor.c tests/test_subsys.c tests/test_session.c tests/test_page.c tests/test_logout.c tests/test_password.c tests/test_services.c tests/test_tad.c)
target_link_libraries(sintranx_unit_tests PRIVATE mon mon_tadadm sxservices sxservicefile sxlogin sxsubsys sxtek sxproc sxwin sxapps sxui sxcore sxkernel sxsystem sxdesktop sxshell sxnative sxrun sxnd100 sxmcp sxconsole house_warnings)

if(TARGET sx_libssh)
    target_sources(sintranx_unit_tests PRIVATE tests/test_ssh.c)
    target_compile_definitions(sintranx_unit_tests PRIVATE SX_HAVE_SSH)
    target_link_libraries(sintranx_unit_tests PRIVATE sxnet)
endif()

# One ctest entry per suite (the runner's --suite), as nd100x registers one per test program,
# so a failure names its suite. Label "unit".
set(SX_SUITES console shell wm tasks kernel core run mcp native files wincall proc tek editor subsys session page logout password services tad)
if(TARGET sx_libssh)
    list(APPEND SX_SUITES ssh)
endif()
# The file server's captured read and write (tests/test_fa.c), libxmsg's vectors.
if(TARGET sxfa)
    target_sources(sintranx_unit_tests PRIVATE tests/test_fa.c)
    target_include_directories(sintranx_unit_tests PRIVATE
        ${SX_NDMONLIB_DIR}/external/libxmsg/extras/tests)
    target_compile_definitions(sintranx_unit_tests PRIVATE SX_HAVE_FA)
    target_link_libraries(sintranx_unit_tests PRIVATE sxfa mon_fa_service)
    list(APPEND SX_SUITES fa)
endif()
# The "link" setting of XMSG.json, the ND Ethernet "hub" mode included (tests/test_xlink.c).
if(TARGET sxxlink)
    target_sources(sintranx_unit_tests PRIVATE tests/test_xlink.c)
    target_compile_definitions(sintranx_unit_tests PRIVATE SX_HAVE_XLINK)
    target_link_libraries(sintranx_unit_tests PRIVATE sxxlink)
    list(APPEND SX_SUITES xlink)
endif()
# Test data (tests/data/README.md), handed to the tests by environment.
set(SX_TEST_ENV "SX_TEST_SRC=${CMAKE_CURRENT_SOURCE_DIR}"
    "SX_TEST_DOM=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/TRAP2.DOM"
    "SX_TEST_WINDOW_DOM=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/WINDOW.DOM")

list(APPEND SX_SUITES gfx draw admin svcadmin usertool termtool inspect keystool layout pointer snx vm help host about discs)
target_sources(sintranx_unit_tests PRIVATE tests/test_gfx.c tests/test_draw.c tests/test_admin.c tests/test_svcadmin.c tests/test_usertool.c tests/test_termtool.c tests/test_inspect.c tests/test_keystool.c tests/test_layout.c tests/test_pointer.c tests/test_snx.c tests/test_vm.c tests/test_help.c tests/test_host.c tests/test_about.c tests/test_discs.c tests/test_drivetool.c)
# test_help.c reads commands.json itself to compare each description with the manual page in it:
# cJSON.h only (its objects come in through sxhelp once).
target_include_directories(sintranx_unit_tests PRIVATE
    $<TARGET_PROPERTY:cjson_objects,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(sintranx_unit_tests PRIVATE sxgfx sxpointer sxvm sxhelp sxlookup sxsysinfo sxdiscs)

foreach(suite IN LISTS SX_SUITES)
    add_test(NAME unit_${suite} COMMAND sintranx_unit_tests --suite ${suite})
    # TIMEOUT: a hung suite fails in minutes instead of running into the CI job's limit (unit_ssh hung
    # 6 hours in CI after 082f139, BUGS S73). Under valgrind (label memcheck) the suites have their own.
    set_tests_properties(unit_${suite} PROPERTIES LABELS unit ENVIRONMENT "${SX_TEST_ENV}" TIMEOUT 300)
endforeach()

# SINTRAN III's real command processor code (carved segments 003-S3CP and 041-S3IMED) run on
# nd100x (subsys/nd100/tests/test_s3cp_real.c). The segments are Norsk Data files, never in the repository:
# SX_S3CP_BIN and SX_S3IMED_BIN name them, else they are taken from the test-data folder (SX_TESTDATA or
# ~/sintranx-testdata, BUGS S118); without them the test FAILS and names the file and the folder. Labels "real"
# and "ndfiles" (every test that needs Norsk Data files; CI, which has none, leaves that label out).
# The test lives under subsys/nd100/: only that folder may include nd100x headers (test_subsys).
add_executable(s3cp_real_tests subsys/nd100/tests/test_s3cp_real.c)
# cpu, machine and devices call each other (static libraries): machine is named again after them.
target_link_libraries(s3cp_real_tests PRIVATE nd100_run cpu machine devices machine house_warnings)
add_test(NAME real_s3cp_comab COMMAND s3cp_real_tests)
set_tests_properties(real_s3cp_comab PROPERTIES LABELS "real;ndfiles" TIMEOUT 120)

# A real run of the program: start it with SDL's dummy video driver (no display needed), with
# a SINTRAN root, and let it end by itself after 2 seconds. Label "run". In a sanitizer build
# this is the run the sanitizers check; with valgrind below it is checked again under memcheck.
# Each run gets a root of its own, made and removed by tests/run-temp-root.sh (SYSTEM with no
# password in its USERS.JSON, so --user SYSTEM opens a terminal); never a shared folder and never
# the make-run root (BUGS S31).
set(SX_TEMP_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/tests/run-temp-root.sh)
set(SX_RUN_ENV SDL_VIDEO_DRIVER=dummy SDL_RENDER_DRIVER=software)
add_test(NAME run_app COMMAND ${SX_TEMP_ROOT} $<TARGET_FILE:sintranx> --user SYSTEM
                              --exit-after 2000 --mcp-port 0)
set_tests_properties(run_app PROPERTIES LABELS run ENVIRONMENT "${SX_RUN_ENV}" TIMEOUT 60 RUN_SERIAL TRUE)
# --help lists the options, --start-service and its shorthand --ssh among them, and ends at once.
add_test(NAME help_app COMMAND sintranx --help)
set_tests_properties(help_app PROPERTIES LABELS run ENVIRONMENT "${SX_RUN_ENV}" TIMEOUT 20
                     PASS_REGULAR_EXPRESSION "--start-service=NAME.*--ssh ")
# --pointer own: the real program says it draws its own pointer (app/pointer.h); a word that is
# not a mode is refused before anything starts.
add_test(NAME pointer_own_app COMMAND ${SX_TEMP_ROOT} $<TARGET_FILE:sintranx> --user SYSTEM
                                      --exit-after 1500 --mcp-port 0 --pointer own)
set_tests_properties(pointer_own_app PROPERTIES LABELS run ENVIRONMENT "${SX_RUN_ENV}" TIMEOUT 60
                     RUN_SERIAL TRUE PASS_REGULAR_EXPRESSION "pointer: own \\(video driver dummy\\)")
add_test(NAME pointer_refused_app COMMAND sintranx --pointer sometimes)
set_tests_properties(pointer_refused_app PROPERTIES LABELS run TIMEOUT 20 WILL_FAIL TRUE)
# --start-service of a service that is not there is refused by name; sintranx goes on.
add_test(NAME start_service_app COMMAND ${SX_TEMP_ROOT} $<TARGET_FILE:sintranx> --user SYSTEM
                                        --exit-after 1500 --mcp-port 0 --start-service=nope)
set_tests_properties(start_service_app PROPERTIES LABELS run ENVIRONMENT "${SX_RUN_ENV}" TIMEOUT 60
                     RUN_SERIAL TRUE
                     PASS_REGULAR_EXPRESSION "--start-service=NOPE: refused: no service NOPE")
# SINTRANX_ROOT names the root when --root is not given; --root wins; with neither, or
# an empty variable, sintranx stops and says that one of the two must be given.
add_test(NAME root_env_app COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_root_env.sh
                                   $<TARGET_FILE:sintranx>)
set_tests_properties(root_env_app PROPERTIES LABELS run ENVIRONMENT "${SX_RUN_ENV}" TIMEOUT 120
                     RUN_SERIAL TRUE)

# The real program driven through its MCP server (tests/test_mcp_app.py), on a free port
# (--mcp-port 0), so a sintranx on 5800 is never touched.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME mcp_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp_app.py
                                  $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(mcp_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE
                                             ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The disc drives through the real program (tests/test_mcp_app.py disc_tool, host/sx_discs.h).
    add_test(NAME disc_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp_app.py
                                   $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools discs)
    set_tests_properties(disc_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE
                                              ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # Enter counts through the real program: the start sets them to 0, a log-in adds 1, its log-out takes 1
    # off (tests/test_mcp_app.py enter_counts, BUGS S124).
    add_test(NAME enter_count_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp_app.py
                                          $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools enter_counts)
    set_tests_properties(enter_count_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE
                                                     ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # Terminal 1, the console window (tests/test_mcp_app.py console_window), apart from mcp_app.
    add_test(NAME console_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp_app.py
                                      $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools console)
    set_tests_properties(console_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE
                                                 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # SIGTERM while a monitor call never returns (tests/test_mcp_app.py teardown_signal, BUGS S23), apart
    # from mcp_app: in mcp_app it took that entry past 120 s under the sanitizers (CI run 48822357012).
    add_test(NAME teardown_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp_app.py
                                       $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools teardown)
    set_tests_properties(teardown_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE
                                                  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The desktop's own tests (tests/test_mcp_app.py ui_tests): menus, windows, the tools, clicked
    # through the window tools as a person uses them; apart from mcp_app for its time limit.
    add_test(NAME ui_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp_app.py
                                 $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools ui)
    set_tests_properties(ui_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE
                                            ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # Its second half and the shutdown tests, apart for the time limit under the sanitizers (BUGS
    # S102: real work, measured per test case).
    add_test(NAME ui2_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp_app.py
                                  $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools ui2)
    set_tests_properties(ui2_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE
                                             ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    add_test(NAME shutdown_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp_app.py
                                       $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools shutdown)
    set_tests_properties(shutdown_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE
                                                  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # Every SINTRAN III command of ndmonlib's data file (test/commands/commands.json in the ndmonlib this
    # build uses) typed at the console through MCP (tests/test_commands_console.py). NOT RUN when that
    # ndmonlib has no data file.
    # ESCAPE at the @ prompt of the real program (nd-lang docs/measurements/lane-c-round10-2026-12-14.md section 2)
    add_test(NAME escape_prompt_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_escape_prompt_app.py
                                            $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(escape_prompt_app PROPERTIES LABELS run TIMEOUT 300 RUN_SERIAL TRUE)
    add_test(NAME commands_console COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_commands_console.py
                                           $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools
                                           ${SX_NDMONLIB_DIR}/test/commands/commands.json)
    set_tests_properties(commands_console PROPERTIES LABELS run TIMEOUT 600 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                                                     ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The real CONNECT-TO on this machine through MCP (tests/test_connect_to_app.py, PLAN.md Phase 1):
    # ESCAPE, log-in on TAD 768, WHO-IS-ON, LOGOUT and back. It needs COS-CONN-TO-E02:PROG, a Norsk
    # Data file not in this repository, named in SX_COS_CONN_TO_PROG; without it the test FAILS and names the file (BUGS S118).
    add_test(NAME connect_to_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_connect_to_app.py
                                         $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(connect_to_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 300 RUN_SERIAL TRUE
                                                   ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The same with no LOCAL character after LOGOUT: the TAD's idle minute runs out and the six lines
    # lane 2 printed follow (PLAN G9, CT8). Same Norsk Data program; without it the test FAILS and names the file (BUGS S118).
    add_test(NAME connect_timeout_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_connect_to_app.py
                                              $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools timeout)
    set_tests_properties(connect_timeout_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 300 RUN_SERIAL TRUE
                                                        ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The same program's C-T: commands and the local character (tests/test_connect_to_commands_app.py): HELP,,,,
    # LIST-LOCAL-CHARACTER, LIST-TIMEOUT-VALUES, EXIT, the connect lines, one local character (stays) and two
    # (disconnects), with the texts lane 2 printed (nd-lang docs/measurements/cosmos-user-commands-lane2-2026-12-09.md).
    # Same Norsk Data program as connect_to_app; without it the test FAILS and names the file (BUGS S118).
    add_test(NAME connect_to_commands_app COMMAND ${Python3_EXECUTABLE}
                  ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_connect_to_commands_app.py
                  $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(connect_to_commands_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 300 RUN_SERIAL TRUE ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The lines a user types in a first session (tests/test_owner_session_app.py, nd-lang
    # docs/measurements/owner-style-test-2026-12-13.md): every XMSG-COMMAND version with LIST-SYSTEMS and
    # LIST-PORTS, CONNECT-TO, the common @ commands. Needs the Norsk Data programs in SX_ND_SYSTEM_DIR;
    # without them the test FAILS (BUGS S118). Cases that fail today are XFAIL with their BUGS entry; an XPASS fails the test.
    add_test(NAME owner_session_app COMMAND ${Python3_EXECUTABLE}
                  ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_owner_session_app.py
                  $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(owner_session_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 600 RUN_SERIAL TRUE ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # Two sintranx linked over TCP on 127.0.0.1 (net/xlink.h, tests/test_link_app.py, PLAN.md Phase 2):
    # the real CONNECT-TO from each to the other. Same Norsk Data program as connect_to_app; without
    # it the test FAILS and names the file (BUGS S118). BUGS.md S62 (fixed 2026-12-08).
    if(TARGET sxxlink)
        add_test(NAME link_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_link_app.py
                                       $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
        set_tests_properties(link_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 400 RUN_SERIAL TRUE
                                                 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
        # LIST-FILES with a name on the other sintranx, which runs the COSMOS file server (tests/
        # test_fa_link_app.py; ndmonlib mon_fa_client.h, BUGS.md M91). Needs no Norsk Data file.
        add_test(NAME fa_link_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_fa_link_app.py
                                          $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
        set_tests_properties(fa_link_app PROPERTIES LABELS run TIMEOUT 300 RUN_SERIAL TRUE
                                                    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
        # The line between two sintranx cut and given back by the test's own relay (tests/
        # test_link_cut_app.py, PLAN.md G2; nd-lang xmsg-link-drop-lane2-2026-12-12.md). Same Norsk Data
        # program as connect_to_app; without it the test FAILS and names the file (BUGS S118).
        add_test(NAME link_cut_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_link_cut_app.py
                                           $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
        set_tests_properties(link_cut_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 400 RUN_SERIAL TRUE
                                                     ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
        # sintranx linked with a real SINTRAN III on nd100x (tests/test_link_real_app.py, PLAN.md Phase 2): the
        # real CONNECT-TO from each into the other. Needs Norsk Data files not in this repository
        # (SX_COS_CONN_TO_PROG, SX_ND100X, SX_ND100_PACK, ndtool on PATH); without them the test FAILS and names the files (BUGS S118).
        add_test(NAME link_real_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_link_real_app.py
                                            $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
        set_tests_properties(link_real_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 900 RUN_SERIAL TRUE
                                                      ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
        # The ndchat chat over that link (tests/test_chat_app.py, PLAN.md Phase 2): CHATSV, CHAT-MON's
        # START-TRUNK and CHAT on two sintranx, a typed line crossing both ways. Needs the chat DOMs built
        # from ndchat (SX_CHAT_DOMS) and the Norsk Data VTM tables (SX_ND_SYSTEM); without them the test FAILS and names the files (BUGS S118).
        add_test(NAME chat_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_chat_app.py
                                       $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
        set_tests_properties(chat_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 400 RUN_SERIAL TRUE
                                                 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    endif()
    # LED-NEW:DOM draws its screen in a terminal window (tests/test_led_app.py; BUGS S15, PLAN O7), on a
    # free port. Needs LED-NEW.DOM (SX_LED_DOM) and the VTM table (SX_ND_SYSTEM); without them the test FAILS and names the files (BUGS S118).
    add_test(NAME led_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_led_app.py
                                  $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(led_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 180
                                            ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The VM manager in the real program through MCP (tests/test_vm_app.py), on a free port.
    add_test(NAME vm_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_vm_app.py
                                 $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(vm_app PROPERTIES LABELS run TIMEOUT 120
                                           ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The .snx programs of snx-apps/ (XMSG-SYSTEMS:SNX) built with wasi-sdk and run in the real program
    # through MCP (tests/test_snx_apps_app.py), on a free port. Without WASI_SDK in the environment NOT RUN.
    add_test(NAME snx_apps_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_snx_apps_app.py
                                       $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tools
                                       ${CMAKE_CURRENT_SOURCE_DIR}/snx-apps)
    set_tests_properties(snx_apps_app PROPERTIES LABELS "run;ndfiles" TIMEOUT 120 SKIP_RETURN_CODE 77
                                                 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The command-line comparison with lane 2 (tools/bak_compare.py, tests/bak-corpus): the tool's
    # own parts, then each corpus typed at a headless sintranx and compared byte for byte with the
    # console bytes and files lane 2 gave. No allowed differences: every difference fails the
    # entry, and each is a named entry in docs/BUGS.md. A corpus with no lane-2 expected folder
    # exits 77, reported as not run.
    add_test(NAME bak_compare_tool COMMAND ${Python3_EXECUTABLE}
                                           ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_bak_compare.py
                                           ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(bak_compare_tool PROPERTIES TIMEOUT 30 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The users and object blocks a filled root gets (tools/root_users.py, used by fill-run-root.sh;
    # BUGS S114).
    add_test(NAME root_users_tool COMMAND ${Python3_EXECUTABLE}
                                          ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_root_users.py
                                          ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(root_users_tool PROPERTIES TIMEOUT 30 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    # The parts of the Python MCP client (tools/sintranx_mcp.py) that need no running sintranx.
    add_test(NAME sintranx_mcp_client COMMAND ${Python3_EXECUTABLE}
                                              ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sintranx_mcp_client.py
                                              ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_tests_properties(sintranx_mcp_client PROPERTIES TIMEOUT 30 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    foreach(corpus first second third fourth fifth sixth seventh)
        add_test(NAME bak_${corpus} COMMAND ${Python3_EXECUTABLE}
                 ${CMAKE_CURRENT_SOURCE_DIR}/tools/bak_compare.py test $<TARGET_FILE:sintranx>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/bak-corpus/${corpus}.corpus
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/bak-corpus/${corpus}.expected)
        set_tests_properties(bak_${corpus} PROPERTIES LABELS lane2 TIMEOUT 300 RUN_SERIAL TRUE
                             SKIP_RETURN_CODE 77 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    endforeach()
    if(TARGET sx_libssh)
        add_test(NAME ssh_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ssh_app.py
                                      $<TARGET_FILE:sintranx> ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/TRAP2.DOM)
        set_tests_properties(ssh_app PROPERTIES LABELS run TIMEOUT 120 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                                                 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    endif()
    # sintranx used as its owner uses it, at the console (tests/test_console_sweep.py): every
    # program of a real SINTRAN root typed at @, every SINTRAN command, everyday use (files,
    # type-ahead, ESC, two terminals) and the root's MODE files. The programs are Norsk Data files
    # not in this repository: -DSX_CONSOLE_ROOT=<a SINTRAN root> registers the entries, each run
    # on a private copy of that root. Label "console_sweep"; CI does not set SX_CONSOLE_ROOT, so CI never
    # runs them. An entry that finds a fault stays red until the fault (sintranx BUGS) is fixed.
    set(SX_CONSOLE_ROOT "" CACHE PATH "A SINTRAN root with real ND programs for the console tests")
    if(SX_CONSOLE_ROOT)
        foreach(part programs commands everyday mode desktop)
            add_test(NAME console_${part} COMMAND ${Python3_EXECUTABLE}
                     ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_console_sweep.py $<TARGET_FILE:sintranx>
                     ${CMAKE_CURRENT_SOURCE_DIR}/tools ${SX_CONSOLE_ROOT} ${part} --jobs 6)
            set_tests_properties(console_${part} PROPERTIES LABELS console_sweep TIMEOUT 7200 RUN_SERIAL TRUE
                                 ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
        endforeach()
    endif()
else()
    message(FATAL_ERROR "python3 is needed for the test mcp_app")
endif()

# valgrind memcheck over the unit tests and the real run (not in a sanitizer build; see
# cmake/platform.cmake). Any memory error, and any leak that is definitely or indirectly
# lost, fails the test. Label "memcheck".
if(SX_VALGRIND)
    set(SX_MEMCHECK ${SX_VALGRIND} --tool=memcheck --error-exitcode=99 --leak-check=full
        --errors-for-leak-kinds=definite,indirect --show-leak-kinds=definite,indirect
        --track-origins=yes)
    # One entry per suite, as for the plain runs, so a slow suite uses up no other's time.
    foreach(suite IN LISTS SX_SUITES)
        add_test(NAME memcheck_unit_${suite}
                 COMMAND ${SX_MEMCHECK} $<TARGET_FILE:sintranx_unit_tests> --suite ${suite})
        set_tests_properties(memcheck_unit_${suite} PROPERTIES LABELS memcheck TIMEOUT 900
                                                               ENVIRONMENT "${SX_TEST_ENV}")
    endforeach()
    add_test(NAME memcheck_run_app
             COMMAND ${SX_TEMP_ROOT} ${SX_MEMCHECK} $<TARGET_FILE:sintranx>
                     --user SYSTEM --exit-after 20000 --mcp-port 0)
    set_tests_properties(memcheck_run_app PROPERTIES LABELS memcheck
                         ENVIRONMENT "${SX_RUN_ENV}" TIMEOUT 300 RUN_SERIAL TRUE)
endif()

# The make-run root (`make run`, the Makefile's ROOT: build/root in the repository) belongs to
# the owner: no test may use it or change it (BUGS S31). Two guards:
#  - every test runs with SX_FORBIDDEN_ROOT naming it; sx_core_start refuses that root and
#    sintranx ends at once with exit code 2 (core/core.h sx_core_root_forbidden);
#  - root_hash_before records the root's bytes before any other test, root_hash_after checks
#    them after all of them (a ctest fixture, so a run of one label or one test gets both too).
set(SX_MAKE_RUN_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../build/root CACHE PATH
    "The folder make run uses as SINTRAN root; tests refuse it and check it is unchanged")
get_filename_component(SX_MAKE_RUN_ROOT_ABS ${SX_MAKE_RUN_ROOT} ABSOLUTE)
# The refusal itself, through the real program: a run pointed at the forbidden root says so and
# ends (any other outcome, or no message, fails).
add_test(NAME forbidden_root_app COMMAND ${SX_TEMP_ROOT} --forbid $<TARGET_FILE:sintranx>
                                         --user SYSTEM --exit-after 2000 --mcp-port 0)
set_tests_properties(forbidden_root_app PROPERTIES LABELS run ENVIRONMENT "${SX_RUN_ENV}"
                     TIMEOUT 60
                     PASS_REGULAR_EXPRESSION "refused root .*: it is the make-run root and this is a test run")
get_property(sx_all_tests DIRECTORY PROPERTY TESTS)
set(SX_ROOT_STATE ${CMAKE_CURRENT_BINARY_DIR}/Testing/make-run-root.state)
add_test(NAME root_hash_before COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/root-hash.sh save
                                       ${SX_MAKE_RUN_ROOT_ABS} ${SX_ROOT_STATE})
add_test(NAME root_hash_after COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/root-hash.sh check
                                      ${SX_MAKE_RUN_ROOT_ABS} ${SX_ROOT_STATE})
set_tests_properties(root_hash_before PROPERTIES FIXTURES_SETUP sx_make_run_root)
set_tests_properties(root_hash_after PROPERTIES FIXTURES_CLEANUP sx_make_run_root)
foreach(t IN LISTS sx_all_tests)
    if(NOT t STREQUAL "forbidden_root_app")
        set_property(TEST ${t} APPEND PROPERTY ENVIRONMENT
                     "SX_FORBIDDEN_ROOT=${SX_MAKE_RUN_ROOT_ABS}")
    endif()
    set_property(TEST ${t} APPEND PROPERTY FIXTURES_REQUIRED sx_make_run_root)
endforeach()
# Every test without a time limit of its own gets one, so a hang fails in minutes and names the test
# instead of running into the CI job's 6-hour limit (BUGS S73). This adds a limit and removes nothing.
get_property(sx_every_test DIRECTORY PROPERTY TESTS)
foreach(t IN LISTS sx_every_test)
    get_test_property(${t} TIMEOUT sx_t_limit)
    if(NOT sx_t_limit)
        set_tests_properties(${t} PROPERTIES TIMEOUT 600)
    endif()
endforeach()

# Every target that uses the host layer (host/), once all of them are defined.
foreach(t sxcore sxrun sxvm sxsubsys sxnd100 sxshell sxservicefile sxmcp sxnet sxwin sxsnx sintranx_unit_tests)
    target_link_libraries(${t} PRIVATE sxhost)
endforeach()
