# What sintranx needs from nd100x: the shell as a library

Owner decision, 2026-12-01: the nd-lang session makes this change in nd100x. sintranx waits
for it before the console window runs SINTRAN commands.

## Why

The console window must run the same SINTRAN command line as `nd100x --shell`, not a second
copy of it (nd-lang `docs/plan-modern-sintran.md`, section 6 step 3). Today that code cannot be
used from another program:

- it is compiled into the `nd100x` executable only (`src/frontend/nd100x/CMakeLists.txt`,
  `add_executable(nd100x ...)`); the static libraries nd100x builds (`cpu`, `machine`,
  `devices`, `ndlib`, `debugger`) do not hold it;
- `nd100x_shell.c` reads its command lines with `fgets`/readline on standard input and writes
  with `printf`/`fprintf` (43 lines, counted at nd100x 859a1b5, the commit sintranx's submodule points at);
- the shell, the program starter and the run loop that takes over after `RUN-PROGRAM`
  (`SHELL_RESULT_RUN`) are tied to `nd100x.c`'s `main`.

What a running program prints and reads already goes through ndmonlib's `ConsoleIO`
(`mon_file_table_set_console`), so that side needs no change.

## What is asked

1. **A library target** (for example `nd100x_shell`) holding the shell, its MON glue and the
   run loop that runs a program after `RUN-PROGRAM`, so the `nd100x` executable and sintranx
   both link it.
2. **A terminal interface for the shell's own text**: write text, read one line (with the
   echo and erase SINTRAN gives), and "no more input". The default is the host terminal, so
   `nd100x --shell` behaves exactly as today.
3. **One call that runs a shell session to its end** on a given terminal and a given
   `ConsoleIO`: commands, programs started by them, back to the prompt, until EXIT or end of
   input. sintranx calls it on its own worker thread.
4. nd100x's own tests stay green, and `nd100x --shell` output is byte-equal before and after
   for the existing shell tests (`tests/test_shell.c` at 859a1b5; the local nd100x checkout at 321b336 also has `tests/test_ndmon_shell.c`).

## Not asked now

Several shells in one process at the same time. That needs the per-session state of nd-lang
`docs/plan-sintran-state.md` (steps 1 and 2) and is phase 1 step 8, later.

## How sintranx uses it

The window's key buffer and text grid (`src/app/console.c`) become the shell's terminal and
the program's `ConsoleIO`. The shell session runs on a worker thread; the SDL thread only
draws and takes keys.
