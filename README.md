# <img src="src/assets/sintranx.svg" alt="" width="40" height="40" align="top"> sintranx

[![build](https://github.com/RetroCoreLabs/sintranx/actions/workflows/build.yml/badge.svg)](https://github.com/RetroCoreLabs/sintranx/actions/workflows/build.yml)
[![release](https://img.shields.io/github/v/release/RetroCoreLabs/sintranx)](https://github.com/RetroCoreLabs/sintranx/releases)
[![licence](https://img.shields.io/github/license/RetroCoreLabs/sintranx)](LICENSE)
[![downloads](https://img.shields.io/github/downloads/RetroCoreLabs/sintranx/total)](https://github.com/RetroCoreLabs/sintranx/releases)

**sintranx is a program that behaves like a whole SINTRAN III computer, with several users and programs at once, so old Norsk Data programs run on a modern PC without emulating the hardware around them.**

[What it does](#what-you-can-use-it-for) · [Quick start](#quick-start) · [Building](#building-from-source) · [About SINTRAN III](#about-sintran-iii) · [Documentation site](https://retrocorelabs.github.io/sintranx/)

<!-- A 5-15 second recording of the console window running a command. Under 10 MB.
![The sintranx console window listing the files of a SINTRAN directory and running a program.](src/docs/images/readme/demo.gif)
-->

## Why it exists

The nd100x and nd500x emulators can already run a single ND program in "shell mode": they emulate the CPU, and they answer the program's calls to the operating system (the MON calls) themselves instead of booting a real SINTRAN III. That gives one user and one program per emulator.

sintranx takes that one step further. It is built like an operating system whose system calls are SINTRAN III's MON calls: several users log in at the same time, each runs their own programs, and users, programs and files are protected from each other the way SINTRAN III protects them. How that protection works is described in [src/docs/os-design.md](src/docs/os-design.md).

## What you can use it for

Planned for the first phase; see [Status](#status) for what works today.

- **Run ND-100 and ND-500 programs** from one SINTRAN command line in a desktop window: :PROG and :BPUN files run on the ND-100 emulator (nd100x), :DOM files on the ND-500 emulator (nd500x), chosen by file type.
- **Use the SINTRAN file commands** (LIST-FILES, DELETE-FILE) on a host folder mapped as a SINTRAN directory.
- **Later:** several windows and users at once, logins over TCP, RT programs as services.

![sintranx with three consoles, the N500 window of WINDOW.DOM, the drawing demo and the task manager open at once; the task manager lists QED-1644L.PROG as an ND-100 program and WINDOW.DOM as an ND-500 program.](src/docs/images/sintranx-overview.png)

More pictures, one per feature: the [Screenshots page](https://retrocorelabs.github.io/sintranx/screenshots/) of the documentation site, or the folders [src/docs/guide/images](src/docs/guide/images) and [src/docs/images](src/docs/images).

## How it is built

![sintranx: desktop, shell, programs on emulated CPUs, the kernel thread, ndmonlib and the SINTRAN root](src/docs/images/sintranx-system.png)

Every monitor call from every program goes through one kernel thread:

![How one monitor call travels from a program thread through the kernel thread to ndmonlib and back](src/docs/images/sintranx-monitor-call.png)

![What lives where in the SINTRAN root folder](src/docs/images/sintranx-disk.png)

Planned, not built yet:

![Planned: virtual ND machines (SINTRAN and NDIX) and one debugger](src/docs/images/sintranx-planned.png)

## Status

Version 0.1.0 (the CMake project version; no tagged release yet).

- A desktop under WSLg: 80 x 25 terminal windows inside one main window, which can be moved, overlap, be minimised to the taskbar, maximised (the font grows, a double click on the title bar sets the default size) and closed, and a taskbar at the bottom with a Start button (its menu opens a console or the task manager) and one button per window. The task manager lists what runs: the terminals, the kernel thread that all MON calls are queued to, and the SINTRAN core (ndmonlib) with its root folder. Each terminal runs its own sintranx shell on its own thread: an `@` prompt, a modern command line (history with arrow up and down, backspace, Delete, arrow left and right, Home and End, TAB completion of command names), and command names found with SINTRAN III's abbreviation rule. The SINTRAN core (ndmonlib) carries out the commands of its command table (65 rows in `src/support/mon_command_line.c` of the pinned ndmonlib, counted 2026-12-12: file, user, friend, terminal, RT, batch and MODE commands among them); every other command name answers that it is not in sintranx yet. A name that is no command runs the program of that name from the user's folder, then `SYSTEM`: a :PROG or :BPUN file runs on the ND-100 (nd100x), with its MON calls answered by the SINTRAN core on the kernel thread and its terminal in the window; up to 16 ND-100 programs at once. :DOM files run on the ND-500 (nd500x) the same way, also up to 16. The debug build's ctest run on 2026-12-12 (working tree with other uncommitted changes in it) had 107 entries (labels: 36 unit, 37 memcheck, 22 run, 7 lane2, 1 real): 95 passed, 9 did not run (they need Norsk Data files or a second machine that are not in the repository), and 3 failed: `unit_layout`, `memcheck_unit_layout` and `memcheck_unit_run`. The sanitizer build was not run in that check. What is not yet measured against real SINTRAN III is listed in [src/docs/BUGS.md](src/docs/BUGS.md).
- **Log in over ssh:** `--ssh` starts an ssh server inside the program, on 127.0.0.1:2222 unless told otherwise: [src/docs/ssh-server.md](src/docs/ssh-server.md).
- **Log in, lock, log out:** the desktop starts at a log-in page. Passwords are in the root's `USERS.JSON` (ndmonlib's `docs/users-json.md`); a user without one logs in with the password field empty, and "Change password" in the start menu sets one. Lock keeps the programs running and lets another user log in beside them; Logout asks the programs to close, then ends them. Shutdown ends all of sintranx in order; it is for the users of the group ADMIN: SYSTEM alone, unless the file `(SYSTEM)GROUPS:SXGR` names others (`ADMIN=SYSTEM,NAME`). `--user NAME --password TEXT` logs in without the page.
- **Scriptable from outside:** an MCP server inside the program, on 127.0.0.1:5800 (MCP over HTTP at `/mcp`), lets scripts and tests list the terminals, type into them, wait for text on the screen and read it. `src/tools/sintranx_mcp.py` is a small Python client for it.

## Prerequisites

| # | Requirement | Needed for | How to check |
|---|---|---|---|
| P1 | Linux or WSL with a C compiler (gcc) | building | `gcc --version` |
| P2 | CMake 3.16 or newer, and Ninja or make | building | `cmake --version` |
| P3 | X11 or Wayland development headers (the list SDL3 needs on Linux) | the window | SDL3's configure step names what is missing |
| P4 | python3 | the tests that drive the real program, and the docs checker (CMake stops without it) | `python3 --version` |
| P5 | valgrind | the memory checks (`make valgrind`, `src/build.sh valgrind`) | `valgrind --version` |

SDL3 itself is a git submodule and is built with the program; it does not have to be installed.

The WebAssembly engine for .snx programs, libwasmvm, is a git submodule too (`src/external/libwasmvm`).
Its repository is github.com/RetroCoreLabs/libwasmvm (public). libssh and Mbed TLS, for the ssh
server, are submodules too and are built with the program.

## Quick start

```bash
git clone --recurse-submodules https://github.com/RetroCoreLabs/sintranx.git
cd sintranx
cmake -S src -B build -G Ninja
cmake --build build
make run                # on build/root, with the users SYSTEM and GUEST, no passwords
```

## Download

Each release on the GitHub release page has one program file per host, with everything built in:
`sintranx-windows-x64.exe` (Windows 10 or 11), `sintranx-linux-x64` and `sintranx-macos-arm64`
(Apple silicon). Besides the program it needs a SINTRAN root folder with a `USERS.JSON` in it, made
as [src/docs/release-notes.md](src/docs/release-notes.md) shows; start it with `--root <folder>`.
The ND programs it runs (:PROG, :BPUN, :DOM) are Norsk Data files and are not in the release. The
Windows build has no ssh server (src/docs/BUGS.md S88).

## Building from source

Everything except the GitHub files lives under `src/`, so CMake is pointed at `src`:

The `Makefile` in the repository root is the front door; every target runs CMake. `make help`
lists them all:

```bash
make                    # debug build in build/
make test               # every ctest entry: unit suites, a real run, valgrind
make sanitize           # build-san/ with the address and undefined-behaviour sanitizers
make check              # everything CI checks
make run ROOT=<folder>  # start sintranx with that SINTRAN root folder
```

The same builds without make:

```bash
src/build.sh            # debug build in build/
src/build.sh test       # build, then every ctest entry: unit suites, a real run, valgrind
src/build.sh sanitize   # build-san/ with the address and undefined-behaviour sanitizers, tests
src/build.sh all        # test, then sanitize: what CI runs
build/sintranx --root <folder>                     # the SINTRAN root folder; starts at the log-in page
build/sintranx --root <folder> --user GUEST        # logged in as a user without a password
build/sintranx --open "Window demo"                # also run a start menu row at start
build/sintranx_unit_tests --suite kernel           # one suite
build/sintranx_unit_tests editor                   # tests whose name contains "editor"
```

The ctest entries have labels: `unit` (one entry per suite), `run` (the program started with
SDL's dummy video driver, no display needed, ending by itself after 2 seconds) and `memcheck`
(the unit tests and that run under valgrind; any memory error, or memory definitely or
indirectly lost, fails), and `real` (SINTRAN III's own command processor code run on nd100x;
it needs Norsk Data files that are not in the repository, and without them ctest reports it as
not run, never as passed), and `lane2` (the @ prompt compared byte for byte with real SINTRAN III's
recorded answers; red while a difference listed in `src/docs/BUGS.md` is open, so CI runs it in
its own daily workflow, `SINTRAN parity`, not on every push). Run one label with `ctest --test-dir build -L memcheck </dev/null`.
The host is chosen in `src/cmake/platform.cmake`; only Linux is built so far.

### Building against another ndmonlib

The CMake setting `SX_NDMONLIB_DIR` names the ndmonlib folder the whole build uses; the default
is the pinned submodule `src/external/ndmonlib`. It is the one ndmonlib in the build: nd100x and
nd500x find the `mon` target sintranx made from it and do not add their own copy. This builds and
tests sintranx against an ndmonlib commit without moving the pin, in a build folder of your own
(never `build/`, which keeps the pinned ndmonlib):

```bash
# a) one commit, exported with its submodules (cJSON, libxmsg); git archive leaves them out
SHA=abc1234; D=/tmp/me/ndmonlib-$SHA; R=~/repos/ndmonlib
mkdir -p $D && git -C $R archive $SHA | tar -x -C $D
git -C $R ls-tree -r $SHA | awk '$2=="commit"{print $3, $4}' | while read s p; do
    mkdir -p $D/$p && git -C $R/$p archive $s | tar -x -C $D/$p; done
make test NDMONLIB=$D BUILD_DIR=/tmp/me/build

# b) the working tree of an ndmonlib checkout, as it is (uncommitted changes included)
make test NDMONLIB=~/repos/ndmonlib BUILD_DIR=/tmp/me/build

# without make (PATH without the Windows folders, as the Makefile does)
PATH=$(echo "$PATH" | tr ':' '\n' | grep -v '^/mnt/' | paste -sd:) \
    cmake -S src -B /tmp/me/build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DSX_NDMONLIB_DIR=$D
```

CMake prints `-- ndmonlib: <folder>` when it sets up, and stops when the folder holds no
ndmonlib. The export is a set of source files for one build, not a checkout: delete it with the
build folder when done.

## Console windows: keys and mouse

- **ALT keys.** ALT with one of 24 PC keys sends a TDV 2200 key (Alt+H HJELP, Alt+S SLUTT, ...).
  Each user can give these keys another TDV key, or none, in the start menu row
  "Keyboard keys". The choice is kept in the user's own file `(USER)KEYBOARD:SXCF`, beside
  `LANGUAGE=`, and only the keys that differ from the standard table are written, as
  `alt.H = G54`.
- **Key list.** The start menu row "Key list" lists every TDV 2200 key, its key-top label in the
  user's keyboard language, and the PC keys that send it.
- **Copy and paste.** Drag with the left mouse button to mark text (shown inverted); it goes to
  the clipboard when the button comes up, and Ctrl+Shift+C copies it again. The middle mouse
  button or Ctrl+Shift+V pastes, as if the text were typed: each line end goes in as RETURN, so
  pasted lines run one after another at the @ prompt. Ctrl+C and Ctrl+V alone still send
  their control bytes to the program.

## Current limitations

- **Not every SINTRAN command yet:** the 65 of ndmonlib's command table - see Status.
- **Linux and WSL only so far.** Windows, macOS and a browser (WASM) build are planned; none has been tried.
- **No drawn keyboard yet.** TDV 2200 keys are sent from PC keys (see "Console windows: keys and mouse").

## About SINTRAN III

SINTRAN III was the operating system of Norsk Data's computers, from the NORD-10 in the 1970s through the ND-100 and the ND-500/ND-5000 family into the 1990s. It was a multi-user, real-time system used in Norwegian industry, research, hospitals and universities. Programs asked it for services through MON calls, numbered system calls that sintranx answers the same way. The Norsk Data manuals are collected at [ndwiki](https://www.ndwiki.org/).

## Documentation

- [src/docs/guide/README.md](src/docs/guide/README.md) - the user guide, with pictures: log in, the command line, running ND-100, ND-500 and .snx programs, the desktop tools, users and services, scripting over MCP.
- [src/docs/ssh-server.md](src/docs/ssh-server.md) - log in to sintranx over ssh: how to start and reach it, what is refused.
- [src/docs/os-design.md](src/docs/os-design.md) - sintranx as an operating system: how programs, users and files are kept apart.
- [src/docs/emulator-run-program-request.md](src/docs/emulator-run-program-request.md) - the change in nd100x and nd500x the shell waits for.

## Contributing

See [.github/CONTRIBUTING.md](.github/CONTRIBUTING.md). Security problems go through
[.github/SECURITY.md](.github/SECURITY.md), never a public issue.

## Licence

GNU General Public License version 2, the same as nd100x, which sintranx is built on. See [LICENSE](LICENSE).
