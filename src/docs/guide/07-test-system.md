# 7. A test system with the ND programs

[Guide index](README.md)

A test sintranx with the Norsk Data programs, laid out as a real SINTRAN disc: the programs sit in
the users a real installation puts them in (SYSTEM, NOTIS, GAMES, UTILITY, COSMOS-BASIC, ...), one
version of each. The programs are Norsk Data's and are never put in this repository.

## Where it is

| What | Where (WSL) |
|------|-------------|
| the program | this repository's own build: `build/sintranx`, made by `make` |
| the SINTRAN root | `~/sintranx-test/root`: `USERS.JSON`, one folder per user, `SEGMENTS.JSON`, `MON-LOG/` |
| start script | `~/sintranx.sh`, which runs `~/sintranx-test/start.sh` |
| backups of the root | `~/sintranx-test/root-backup-*`, one made before every change to the root |

## Build, start, stop

    cd ~/repos/sintranx
    make            # build/sintranx, debug build
    make test       # optional: every unit suite, the real program, valgrind
    ~/sintranx.sh   # start it

`~/sintranx.sh` starts `build/sintranx` on the root, logged in as SYSTEM, with the MCP server on
127.0.0.1:5850 and a monitor-call log for every program (`root/MON-LOG`). The window opens on the
Windows desktop through WSLg. If port 5850 is in use it says so and does not start a second copy.
Stop it by closing the window. A new `make` is picked up at the next start; there is no copy to update.

## How to test a program

1. Start it, and type the program's name at the `@` prompt: `QED-1644L`, `NAME:BPUN`, `NAME:DOM`.
   A name is looked up in your own folder first, then in SYSTEM's.
2. Read what it prints. If it stops, the last line is `[STOP]` with the monitor call and why, and a
   :DUMP file is written into the user's folder.
3. The calls the program made are in `root/MON-LOG`, one file per run.
4. To decide whether a result is right, the same program is run on a real SINTRAN III on nd100x
   ("lane 2", nd-lang `tools/image/lane2-*.sh`) and the two are compared. sintranx is right when it does
   what real SINTRAN does, not when it prints something plausible.
5. Scripted: `src/tools/sintranx_mcp.py`, `Sintranx(port=5850).run("NAME")` returns when the shell is
   back at `@`, with the screen.

NOTIS programs need their reentrant segments, which come only from NOTIS's own load files run as
SYSTEM (for example `MODE (NOTIS)DUMP-DRAW-B-100:MODE,,,`). The steps are in nd-lang
`docs/measurements/core-round36-2026-12-14.md` section 3.

## What works (14 December 2026)

253 programs are tried one by one, in five phases. Counts from the last full run, on sintranx 5f24513
(the newer build a41523f has not been run through them yet):

| Phase | programs | start and work | stop on a missing file | print nothing | stop at a part not built | stop with a SINTRAN error |
|---|---|---|---|---|---|---|
| 1 SYSTEM tools | 51 | 26 | 1 | 10 | 0 | 14 |
| 2 compilers | 16 | 7 | 0 | 3 | 2 | 4 |
| 3 NOTIS | 44 | 13 | 0 | 23 | 0 | 8 |
| 4 games | 4 | 4 | 0 | 0 | 0 | 0 |
| 5 the rest | 138 | 44 | 20 | 53 | 17 | 4 |

- "Print nothing" and "SINTRAN error" are often what real SINTRAN does too: 11 of the 13 programs that
  stop with ERROR 24 stop at the same address on real SINTRAN (an instruction a background program may
  not run), and the NOTIS programs that print nothing print nothing there as well.
- "Stop at a part not built" names the monitor call or command each time; nothing is answered with a
  made-up value.

The list per program, the open questions and what each part waits for: nd-lang
`docs/measurements/test-system-layout-2026-12-13.md` (the plan page; its tables are kept up to date
with every run).

## Known differences from real SINTRAN

| Program | Difference |
|---|---|
| programs looping in monitor call 323B | ESCAPE stops them at once here; real SINTRAN mostly ignores it, because the call is slow there and switches ESCAPE off while it runs |
| WP-PRINT | prints `SPRINT not started.` as real SINTRAN, then stops with a protect violation at 164000B where real SINTRAN goes back to `@` |
| WP-MAIN-N09 | prints an extra NO SUCH SEGMENT NAME |
| ND-500-MON-J, NFS-PLACE-*, SYSTEM-CONFIG | stop at monitor call 60B (the ND-500 link), not built |
| TEST-REAL | its FORTRAN library segment is on no disc image found |
