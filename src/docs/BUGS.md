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
