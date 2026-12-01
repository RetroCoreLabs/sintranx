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


## S7 - A program stopped by a monitor call is reported as ended normally

Measured 2026-12-01, test `run_nd100_program` (`src/tests/test_run.c`), kept failing on
purpose. A :BPUN that calls MON 145B (no handler in ndmonlib) stops with the notice
"MON 145B: no ND-100 calling form", but `sx_run_program` returns 0, as for a program that
left with MON 0B. Cause, in nd100x `dbb5604`: `Nd100MonGlue` has only `stop_text`, and MON 0B
fills it too ("Program exit (MON 0B LEAVE)"), so the text cannot tell the two apart; and with
the host's own MON handler, `nd100_run_execute` reads its own unused glue and returns ENDED.
nd500x's glue has `program_ended` for this. Asked of nd100x (nd-lang): the same field, used by
the run library, and a request field for the host's glue. Not worked around by matching the
notice text.

## S8 - ND-500 programs cannot run yet: nd500_run calls ndmonlib from the CPU's thread

Read 2026-12-01 in nd500x `0146694` `src/mon/nd500_run.c`. Besides the monitor-call handler,
`nd500_run_execute` calls ndmonlib itself from the thread that runs the CPU: it serves the
session (a process-wide setting), sets the command text, the domain and the console, opens the
scratch file, polls for ESCAPE every 16384 instructions, and reads a waiting program's input
line. sintranx keeps every ndmonlib call on its kernel thread, because all terminals share the
SINTRAN state; these calls would race with another terminal's. Asked of nd500x (nd-lang): every
such call goes through the host's monitor thread, proven by a test that runs the monitor work
on a second thread. :DOM files answer "not in sintranx yet" until then.
