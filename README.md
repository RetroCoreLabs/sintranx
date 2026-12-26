# <img src="src/assets/sintranx.svg" alt="" width="40" height="40" align="top"> sintranx

[![build](https://github.com/RetroCoreLabs/sintranx/actions/workflows/build.yml/badge.svg)](https://github.com/RetroCoreLabs/sintranx/actions/workflows/build.yml)
[![release](https://img.shields.io/github/v/release/RetroCoreLabs/sintranx)](https://github.com/RetroCoreLabs/sintranx/releases)
[![licence](https://img.shields.io/github/license/RetroCoreLabs/sintranx)](LICENSE)
[![downloads](https://img.shields.io/github/downloads/RetroCoreLabs/sintranx/total)](https://github.com/RetroCoreLabs/sintranx/releases)

**sintranx is a program that behaves like a whole SINTRAN III computer, with several users and programs at once, so old Norsk Data programs run on a modern PC without emulating the hardware around them.**

[What it does](#what-you-can-use-it-for) · [Quick start](#quick-start) · [Building](#building-from-source) · [About SINTRAN III](#about-sintran-iii) · [Documentation site](https://retrocorelabs.github.io/sintranx/)

The sintranx desktop with ND-100 and ND-500 programs running side by side. On the left, two users chat:

![The sintranx desktop: six consoles (the ND-500 chat program for two users, its server, the QED and LED editors, and WINDOW.DOM), the window WINDOW.DOM opened, the file browser, the drawing demo and the task manager, which lists each program as ND-100, ND-500 or native.](src/docs/images/sintranx-overview.png)

<!-- A 5-15 second recording of the console window running a command. Under 10 MB.
![The sintranx console window listing the files of a SINTRAN directory and running a program.](src/docs/images/readme/demo.gif)
-->

## Why it exists

The nd100x and nd500x emulators can already run a single ND program in "shell mode": they emulate the CPU, and they answer the program's calls to the operating system (the MON calls) themselves instead of booting a real SINTRAN III. That gives one user and one program per emulator.

sintranx takes that one step further. It is built like an operating system whose system calls are SINTRAN III's MON calls: several users log in at the same time, each runs their own programs, and users, programs and files are protected from each other the way SINTRAN III protects them. How that protection works is described in [src/docs/os-design.md](src/docs/os-design.md).

## What you can use it for

- **Run ND-100 and ND-500 programs** from one SINTRAN command line in a desktop window: :PROG and :BPUN files run on the ND-100 emulator (nd100x), :DOM files on the ND-500 emulator (nd500x), chosen by file type.
- **Run WebAssembly programs** (.snx) that use SINTRAN's calls, from the same command line.
- **Use the SINTRAN commands** (LIST-FILES, COPY-FILE, MODE and more) on a host folder that acts as a SINTRAN disc.
- **Work as several users at once:** each user has their own windows and programs, on the desktop or over ssh.

What works today, and what does not, is under [Status](#status) and [Current limitations](#current-limitations).

More pictures, one per feature: the [Screenshots page](https://retrocorelabs.github.io/sintranx/screenshots/) of the documentation site, or the folders [src/docs/guide/images](src/docs/guide/images) and [src/docs/images](src/docs/images).

## How it is built

The whole system, from the desktop down to the files on the host:

![sintranx: desktop, shell, programs on emulated CPUs, the kernel thread, ndmonlib and the SINTRAN root](src/docs/images/sintranx-system.png)

Every monitor call from every program goes through one kernel thread:

![How one monitor call travels from a program thread through the kernel thread to ndmonlib and back](src/docs/images/sintranx-monitor-call.png)

What is in the SINTRAN root folder. The picture is behind the program on two points: disc images can
be mounted today (start menu, Disc drives), and the service records are in `SINTRANX/services/`:

![What lives where in the SINTRAN root folder](src/docs/images/sintranx-disk.png)

Planned: virtual ND machines can be defined today, but they cannot run yet.

![Planned: virtual ND machines (SINTRAN and NDIX) and one debugger](src/docs/images/sintranx-planned.png)

## Status

Version 0.1.0 (the CMake project version). There is no release yet.

- **Tested:** the CI run of 2026-12-26 passed on Linux with 105 of 105 tests, and 64 of 64 with the address and undefined-behaviour sanitizers. The unit tests passed on Windows and macOS. CI leaves out the tests that need Norsk Data files and the comparison with the real SINTRAN III.
- **Desktop:** terminal windows of 80 x 25 characters inside one main window. They can be moved, overlap, be minimised to the taskbar, maximised (the text grows; a double click on the title bar sets the first size again) and closed. The taskbar has a Start button and one button per window. The start menu opens consoles and the desktop tools, among them a file browser, a text editor and the task manager: [src/docs/guide/04-desktop-tools.md](src/docs/guide/04-desktop-tools.md).
- **Command line:** each terminal has its own `@` prompt with history (arrow up and down), line editing and TAB completion of command names. Command names can be shortened by SINTRAN III's rule. File, user, friend, directory, terminal, RT, batch and MODE commands are among those that work; the table is in `src/external/ndmonlib/src/support/mon_command_line.c`. Any other SINTRAN command answers that it is not in sintranx yet.
- **Programs:** a name that is not a command runs the program of that name from the user's folder, then from `SYSTEM`. Up to 16 ND-100 programs and up to 16 ND-500 programs run at the same time.
- **Compared with the real SINTRAN III:** known faults, and what has not been measured yet, are in [src/docs/BUGS.md](src/docs/BUGS.md). What programs and commands stop on is in [src/docs/not-implemented-stops.md](src/docs/not-implemented-stops.md).
- **Log in over ssh:** `--ssh` starts an ssh server inside the program, on 127.0.0.1 port 22 unless told otherwise. On Linux a port below 1024 needs extra rights, so use for example `--ssh --ssh-port 2222`: [src/docs/ssh-server.md](src/docs/ssh-server.md).
- **Log in, lock, log out:** the desktop starts at a log-in page. Passwords are in the root's `USERS.JSON` (ndmonlib's `docs/users-json.md`); a user without one logs in with the password field empty, and "Change password" in the start menu sets one. Lock keeps the programs running and lets another user log in beside them; Logout asks the programs to close, then ends them. Shutdown ends all of sintranx in order; it is for the users of the group ADMIN: SYSTEM alone, unless the file `(SYSTEM)GROUPS:SXGR` names others (`ADMIN=SYSTEM,NAME`). `--user NAME --password TEXT` logs in without the page.
- **Scriptable from outside:** an MCP server inside the program, on 127.0.0.1:5800 (MCP over HTTP at `/mcp`), lets scripts and tests list the terminals, type into them, wait for text on the screen and read it. `src/tools/sintranx_mcp.py` is a small Python client for it.

## Prerequisites

| # | Requirement | Needed for | How to check |
|---|---|---|---|
| P1 | Linux or WSL with a C compiler (gcc) | building | `gcc --version` |
| P2 | CMake 3.16 or newer, and Ninja | building | `cmake --version`, `ninja --version` |
| P3 | the development packages for X11, Wayland, OpenGL, curl, ncurses and cJSON | the window and the emulators | `make prereq` installs them; the list is `PREREQ_PACKAGES` in the [Makefile](Makefile) |
| P4 | python3 | the tests that drive the real program, and the docs checker (CMake stops without it) | `python3 --version` |
| P5 | valgrind | the memory checks (`make valgrind`, `src/build.sh valgrind`) | `valgrind --version` |

On Debian and Ubuntu, `make prereq` installs everything in this table that is missing. It asks for
the sudo password.

SDL3, libssh, Mbed TLS (both for the ssh server) and libwasmvm (runs the .snx programs) are git
submodules. They are built with sintranx and do not have to be installed.

## Quick start

On Debian, Ubuntu, or either of them under WSL:

```bash
git clone --recurse-submodules https://github.com/RetroCoreLabs/sintranx.git
cd sintranx
make prereq             # installs the missing packages; asks for the sudo password
make run                # builds sintranx and starts it
```

Log in as `SYSTEM` with the password field empty. The first `make run` makes the users SYSTEM and
GUEST, without passwords, and puts one small ND-500 test program in place: type `TRAP2` at the `@`
prompt to run it.

Cloned without `--recurse-submodules`? Run `make submodules` first.

### Choose where the files live

sintranx keeps users, programs and files in one folder on the host, the SINTRAN root folder. Name
your own in the environment variable `SINTRANX_ROOT`, for example in `~/.bashrc`:

```bash
export SINTRANX_ROOT=~/sintranx-root
```

| Started with | Root folder |
|---|---|
| `sintranx --root <folder>` | that folder, also when `SINTRANX_ROOT` is set |
| `sintranx`, `SINTRANX_ROOT` set | the folder it names |
| `sintranx`, neither | none: sintranx stops and says that one of the two must be given |
| `make run ROOT=<folder>` | that folder, also when `SINTRANX_ROOT` is set |
| `make run` | the folder `SINTRANX_ROOT` names, else `build/root` |

`make run` makes the folder and its user list `USERS.JSON` when they are missing. sintranx itself does
not, and without `USERS.JSON` nobody can log in. **`make clean` deletes `build/`, and `build/root` with
it**, so set `SINTRANX_ROOT` before you put files there that you want to keep.

### Add Norsk Data programs

The real compilers, editors and tools are Norsk Data files and are not in this repository. Copy your
own into the root folder's `SYSTEM` folder, where every user finds them: `NAME:PROG` is the file
`NAME.PROG`, and `:BPUN` and `:DOM` files are named the same way. `make run` can also copy them from
the folders you name in `src/local.mk`; [src/local.mk.example](src/local.mk.example) shows how.

## Download

There is no release yet; build from source as above. A release will have one program file per host,
with everything built in: `sintranx-linux-x64`, `sintranx-windows-x64.exe` (Windows 10 or 11, without
the ssh server) and `sintranx-macos-arm64` (Apple silicon).
[src/docs/release-notes.md](src/docs/release-notes.md) says what the program needs beside it.

## Building from source

The `Makefile` in the repository root is the front door. It runs CMake on the sources, which are all
under `src/`. `make help` lists every target:

```bash
make                    # debug build in build/
make release            # release build in build-release/
make test-unit          # only the unit tests
make test               # every test: unit tests, real runs of the program, valgrind
make sanitize           # build in build-san/ with the address and undefined-behaviour sanitizers
make check              # make test, the sanitizer build's tests, and the documentation checker
```

The same builds without make:

```bash
src/build.sh            # debug build in build/
src/build.sh release    # release build in build-release/
src/build.sh test       # debug build, then every test
src/build.sh sanitize   # build in build-san/ with the sanitizers, then its tests
src/build.sh all        # test, then sanitize
```

Starting the program by hand (`--help` lists every option):

```bash
build/sintranx --root <folder>                       # starts at the log-in page
build/sintranx --root <folder> --user GUEST          # logged in as a user without a password
build/sintranx --root <folder> --user GUEST --open "Window demo"   # also opens a start menu row
```

### Tests

Some tests need Norsk Data files that are not in this repository. Without them those tests **fail**
and name the missing file, so `make test` and `make check` cannot pass on a fresh clone.
[src/local.mk.example](src/local.mk.example) lists the files. This runs what CI runs on Linux:

```bash
make
ctest --test-dir build --output-on-failure -LE "lane2|ndfiles" </dev/null
```

| Label | What it is |
|---|---|
| `unit` | the unit tests, one entry per suite |
| `run` | the real program, started without a display |
| `memcheck` | the unit tests and one real run under valgrind; a memory error or lost memory fails |
| `ndfiles` | every test that needs Norsk Data files |
| `real` | SINTRAN III's own command processor code, run on nd100x (also `ndfiles`) |
| `lane2` | the `@` prompt compared byte for byte with recorded answers of the real SINTRAN III; a known difference in [src/docs/BUGS.md](src/docs/BUGS.md) keeps it red, and CI leaves it out |

`-L <label>` runs one label, `-LE <label>` leaves one out. Always give ctest `</dev/null`, so that a
program waiting for input cannot hang the run. One suite or one test by hand:

```bash
build/sintranx_unit_tests --suite kernel             # one suite
build/sintranx_unit_tests editor                     # tests whose name contains "editor"
```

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

- **ALT keys.** ALT with one of 24 PC keys sends a TDV 2200 key (Alt+H HJELP, Alt+X SLUTT, ...).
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

- **Not every SINTRAN command and monitor call yet.** What is missing is listed in [src/docs/not-implemented-stops.md](src/docs/not-implemented-stops.md).
- **Linux and WSL are the hosts it is used on.** CI also builds it for Windows and macOS and runs the unit tests there, but not the program itself. The Windows build has no ssh server. A build for the browser (WebAssembly) is planned.
- **Virtual machines cannot run yet.** They can be defined in the start menu's Virtual machines window; Start says that the engine is not built.
- **No drawn keyboard yet.** TDV 2200 keys are sent from PC keys (see "Console windows: keys and mouse").

## About SINTRAN III

SINTRAN III was the operating system of Norsk Data's computers, from the NORD-10 in the 1970s through the ND-100 and the ND-500/ND-5000 family into the 1990s. It was a multi-user, real-time system used in Norwegian industry, research, hospitals and universities. Programs asked it for services through MON calls, numbered system calls that sintranx answers the same way. The Norsk Data manuals are collected at [ndwiki](https://www.ndwiki.org/).

## Documentation

- [src/docs/guide/README.md](src/docs/guide/README.md) - the user guide, with pictures: log in, the command line, running ND-100, ND-500 and .snx programs, the desktop tools, users and services, scripting over MCP.
- [src/docs/ssh-server.md](src/docs/ssh-server.md) - log in to sintranx over ssh: how to start and reach it, what is refused.
- [src/docs/os-design.md](src/docs/os-design.md) - sintranx as an operating system: how programs, users and files are kept apart.
- [src/docs/emulator-run-program-request.md](src/docs/emulator-run-program-request.md) - what sintranx asked of nd100x and nd500x, so that it can run a program as a library call.

## Contributing

See [.github/CONTRIBUTING.md](.github/CONTRIBUTING.md). Security problems go through
[.github/SECURITY.md](.github/SECURITY.md), never a public issue.

## Licence

GNU General Public License version 2, the same as nd100x, which sintranx is built on. See [LICENSE](LICENSE).
