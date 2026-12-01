# sintranx defects and unmeasured behaviour

Each entry names what is not yet as real SINTRAN III does it, and how it gets settled. Lane 2
is real SINTRAN III running on nd100x.

## S1 - The command list is not SINTRAN III's own

`src/shell/commands.txt` (184 names) is copied from the index of `docs/SINTRAN-Commands.md` in
the nd100x repository. Its commit (b07f250, 2025-06-03) does not say where the list came from,
and it is incomplete: it has no EXIT, although the SINTRAN III Reference Manual
(ND-60.128.5) describes EXIT. A missing name changes what an abbreviation finds and when the
answer is AMBIGUOUS.

Settled by: running `HELP,,,` on lane 2 as SYSTEM and as a normal user, saving the output in
`docs/measurements/`, and replacing `commands.txt` with it.

## S3 - A full command name that also starts another command

`sx_command_lookup` takes an exact full name even when it is also the start of a longer name;
the Users Guide does not say. Settled by: finding such a pair in the `HELP,,,` list (S1) and
typing the short one on lane 2.

## S4 - Answers that are sintranx's own text

"`<name>: not in sintranx yet`" for a command not built, and "`<word>: no such command;
running programs is not in sintranx yet`" for a name that is no command. Real SINTRAN III
would run a program of that name (`@RECOVER` rules, Reference Manual), or answer with its own
error text. Settled by: building the commands and the program runs; the no-such-file text is
measured on lane 2.

## S5 - The sanitizer build of the app reports 112 bytes leaked inside the OpenGL driver

Measured 2026-12-01 in WSL (WSLg): `sintranx` built with `SX_SANITIZE=ON`, run for 3 seconds.
LeakSanitizer reports two 56-byte blocks. With `ASAN_OPTIONS=fast_unwind_on_malloc=0` the
stack is `main` -> `draw` -> `SDL_RenderPresent` -> SDL's `GL_RunCommandQueue` -> the OpenGL
driver (no symbols). No sintranx or ndmonlib frame is on it. The unit tests, which CI runs
under the sanitizers, open no window and report no leak. Open: whether SDL or the driver
should free it; to be checked on a machine with another OpenGL driver.

## S6 - A terminal read that waits for a key would hold the kernel thread

Found 2026-12-01 while wiring the run libraries (not built yet). ndmonlib answers a terminal
read inside the monitor call: when no key is waiting it calls the console's `wait_for_input` /
`wait_for_new_input` (`mon_console_wait_for_input`, ndmonlib `src/support/mon_file_table.c`)
and blocks until one comes. sintranx runs every monitor call on its one kernel thread
(`kernel.h`), so one program waiting for a key would stop every other user's and program's
calls. SINTRAN III does not do this: a program waiting for terminal input is set aside and
the monitor serves the others. The fix belongs in the design of the kernel thread and
ndmonlib together (a call that must wait gives the kernel thread back and is resumed when its
key comes); it is not to be papered over by running waits on the caller's thread. Until it is
fixed, only one program at a time may run (nd100x has one CPU per process in any case).

