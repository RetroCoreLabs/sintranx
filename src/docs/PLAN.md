# sintranx master plan

Next, one line per lane (take the first todo of your lane whose "Needs" are done):

- Lane CI: A2 - check the CI runs after every push.
- Lane TERM (ndmonlib terminal and line editor): C3 - wire the measured EDIT parts into the @ prompt, lower case kept (S65).
- Lane CMD (ndmonlib command line and MODE): E1 - finish the S3CP carve list and the lane-2 comparison corpus.
- Lane XMSG (ndmonlib XMSG kernel): F1 - XMSG library steps 1-2 (SINTRAN details behind a table of host functions).
- Lane MON (ndmonlib monitor calls from the not-implemented list): H1 - 205B from an ND-100 program (DEBUGGER), the mechanism not found yet.
- Lane SX (sintranx shell, sessions, desktop): B2 - a user-style sweep of the test sintranx.
- Lane MEAS (lane-2 measurements, nd-lang docs, no code): G11 - what sets frame flag 10h (92h/96h); the rest measured 2026-12-10.
- Lane EMU (nd100x, nd500x): P1 - nd100x console text that sometimes never reaches SINTRAN.
- Lane TERMWEB (RetroTermWeb): O9 - the TDV 1200 port from RetroTerm C#, after VT100.
- Lane WIRE (libxmsg, by request to its owner session): G1 - a message to a closed port must not end the link.

## How to use this plan

- This is the one living plan for sintranx and the libraries and emulators it is built from. Every todo
  stays in its phase, in its numbered place, with a status mark at the start of its line:
  `[X]` done, `[_]` started (partly done), `[ ]` not started. Example: `- [X] **B3** ...`.
- A finished todo is marked `[X]` and gets one short line `Done: ...` saying where the work is (commits,
  measurement page); it is not deleted. Whoever finishes it marks it in the same commit as the work (in
  sintranx), or in the first sintranx commit after the work (when the work was in another repository; name
  that commit). A started todo is marked `[_]` and its text says what is done and what is left.
- New work becomes a new numbered todo marked `[ ]`, in the phase it belongs to, with the next free number
  of that phase, its repository, its Needs, its Lane and a "from:" note naming where it came from. Numbers
  are never reused. When a todo is split or rewritten, the old one is marked `[X]` only for the part really
  finished, and its Done line names the todo that carries the rest.
- A todo's status change also changes its node in the Implementation tree at the end of this file.
- Every todo names its source in "from:". A todo with no source is not allowed (rule: no guess without
  validation). Where a source says something is not known, the todo says so and its first step is to
  measure it.
- Words used below, once:
  - **lane 2** = real SINTRAN III VSX/500 L running on the nd100x emulator from a copy of a real disk pack.
    It is the reference: sintranx copies what lane 2 does. No real ND hardware is used.
  - **stops by name** = the code refuses a case it does not know yet and prints which case; it never makes
    up an answer.
  - **pin** = the commit of a submodule (ndmonlib, nd100x, nd500x, libxmsg, RetroTermWeb) that a parent
    repository builds with.
  - **S3CP** = SINTRAN's command processor segment, carved from the L07 image (no source exists).
  - **BUGS S nn** = sintranx `src/docs/BUGS.md`; **ndmonlib M nn** = ndmonlib `docs/BUGS.md`;
    **nd-lang** files are in the nd-lang repository `docs/`.
- Detail lists that stay where they are, and that this plan points into:
  nd-lang `docs/plan-sintran-commands.md` (one section per command), nd-lang `docs/not-implemented-stops.md`
  (programs stopped, ranked), nd-lang `docs/cosmos-coverage.md` (COSMOS user functions),
  nd-lang `docs/plan-xmsg-library.md` (XMSG library steps), and the plan-*.md files beside this one.
  A change to how a SINTRAN III command behaves also updates its section in nd-lang
  `docs/plan-sintran-commands.md` in the same commit.

## The order, in short

| Phase | Goal | Carried from the 2026-12-09 phases |
|---|---|---|
| A | CI green, shared rules in place | - |
| B | A test sintranx for the owner | phase 1 |
| C | Terminal input and the line editor, shared in ndmonlib | phase 8 (S26, S65) |
| D | Sessions per terminal, batch, ESCAPE | phase 8 (S41) |
| E | Command parsing at 100% and every SINTRAN command | phase 8 (S3, S4, S35, S37); phase 3 items 1, 2, 5, 6 |
| F | XMSG kernel pieces | phase 2 (M79), phase 7 |
| G | CONNECT-TO and the COSMOS file server against real SINTRAN | phase 2 |
| H | Monitor calls that stop real programs | phase 8 (M67-M80, M84, M87) |
| I | Directories, disc images and the file apps | phase 3 |
| J | The Control Panel | phase 4 |
| K | Printing over XMSG/COSMOS | phase 5 |
| L | Links further out | phase 6 |
| M | TADADM, chat and the other XMSG services | phase 7 |
| N | RT programs and segments | phase 8 (RT programs, S50, S58, S59) |
| O | Desktop, form controls, terminal emulation, Inspector | phase 8 (desktop) |
| P | Emulator work (nd100x, nd500x) sintranx depends on | - |
| Q | Later: ND-500 monitor, virtual machines, monitors, sound, .snx, Technostation | "Later" |

## Phase A - CI green and shared rules

Goal: every repository builds green in CI, so the phases below start from a working base.
Needs: nothing.

- [X] **A1** Fix the Release -O3 -Werror format-truncation warning in `src/support/mon_command.c` line 1304
  (COPY-FILE copies the destination name into a fixed buffer with snprintf). Compile with the CI flags
  before the push, then move the pins in sintranx. Repo: ndmonlib, then sintranx (pin). Needs: -.
  Lane: CI. from: owner's list 2026-12-10; line read in ndmonlib at 91c9ccc.
  Done: ndmonlib e8c23c8 (COPY-FILE copies the name without snprintf); its release-werror CI job green at e7a4706, which sintranx pins (sintranx b18e7a6).
- [ ] **A2** After each push in any lane, check the CI runs (`gh run list`) of that repository and of every
  repository whose pin moved; a red run is fixed before other work in that lane. Repo: all. Needs: -.
  Lane: every lane. from: memory "CI after every push", "CI is Release -O3 -Werror".
- [ ] **A3** S5: the sanitizer build of the app reports 112 bytes leaked inside the OpenGL driver; find
  whether SDL or the driver owns them. Repo: sintranx. Needs: -. Lane: SX. from: BUGS S5.
  Done 2026-12-11: with the software renderer the sanitizer app reports no leak (BUGS S5), so it is on the
  OpenGL path. Left: SDL or the driver (another OpenGL driver, or SDL's GL renderer read).
- [ ] **A4** S16 and S30: a run ended with signal 9 (cause not known) and memcheck_unit_logout failed once in
  a parallel ctest run; a run that shows the cause. Repo: sintranx. Needs: -. Lane: SX. from: BUGS S16, S30.
- [ ] **A5** ndmonlib M49: test_file_table left its folder behind. Repo: ndmonlib. Needs: -. Lane: CI.
  from: ndmonlib M49.
- [ ] **A6** No lane-2 comparison in GitHub CI while the product is being built; lane-2 tests stay ctest label
  `lane2`, run by hand. Keep it so in every new workflow. Repo: sintranx, ndmonlib. Needs: -. Lane: CI.
  from: memory "No parity CI while developing".

## Phase B - A test sintranx for the owner

Goal: the owner starts his own sintranx and uses it as he would a SINTRAN machine.
Needs: A1.

- [X] **B1** One sintranx built from master in its own folder, with its own SINTRAN root and MCP port, that the
  owner starts himself: every ND-100 and ND-500 program of the ND archive in the root
  (`src/tools/fill-run-root.sh`), plus the COSMOS programs (CONNECT-TO = COS-CONN-TO-E02.PROG, the file
  server and file-transfer programs); a short user-guide page saying which program is where and how to
  start it. Always name the program file, the root folder and the port when reporting. Repo: sintranx.
  Needs: A1. Lane: SX. from: PLAN 2026-12-09 phase 1; memory "sintranx plan phases 2026-12-09".
  Done: `~/sintranx-b1` (exe `bin/sintranx`, root `root`, MCP port 5860), user guide chapter 9 (sintranx 84f5147).
- [_] **B2** A user-style sweep of the test sintranx after each round: type everyday commands (abbreviations,
  remote names), run every program in the root, long listings, ESCAPE, two terminals; write what a user
  sees into nd-lang `docs/measurements/`, and every new stop into nd-lang `docs/not-implemented-stops.md`.
  Run it with `src/tests/test_console_sweep.py <sintranx> src/tools <root> <part>` (parts programs,
  commands, everyday, mode, desktop; the commands part runs on its own since 2026-12-10).
  Last round 2026-12-10 (nd-lang `docs/measurements/sintranx-b2-sweep-2026-12-10.md`): 798 programs
  (340 stopped, 207 wait for input, 131 no output after 20 s, 114 ended), 252 commands (184 not in
  sintranx yet, 10 not done, 58 answer or ask), everyday 17 of 17, desktop 16 of 16, MODE jobs 14 of 14
  with faults; 9 new stop rows. Repo: sintranx, nd-lang (docs). Needs: -. Lane: SX. from: memory
  "Test like the owner uses it"; nd-lang not-implemented-stops.md "How it was measured".
  Round 2026-12-11 (sintranx ee80675, nd-lang 5cd4b15b `docs/measurements/sintranx-b2-sweep-2026-12-11.md`):
  798 programs (326 stopped, 215 wait for input, 130 no output after 20 s, 121 ended, 6 commands); commands,
  everyday, desktop and MODE as on 2026-12-10. New: a host path on the screen (BUGS S76, the :BPUN text fixed
  in 9244174) and 332B on a terminal other than 1 (C7). not-implemented-stops.md not changed in this round
  (another session has uncommitted work in that file).
  Round 2026-12-12 (sintranx 4ca9446 with pins nd100x c04df70 / ndmonlib ffe563f, 6 jobs; the binary was
  rebuilt with the J5 keys line part-way through the programs part): 798 programs (298 stopped, 235
  wait for input, 127 no output after 20 s, 132 ended (76 with an error text), 6 commands); the 332B
  stop of the last round is gone; commands 506 checks (322 not in sintranx yet, 83 AMBIGUOUS COMMAND,
  77 ask, 23 answer, LOGOUT closes the terminal); everyday 17 of 17, desktop 17 of 17, MODE 14 of 14
  with faults. The stops not filed before are BUGS S85, each with its lane; none is in sintranx's
  own folders, so nothing was fixed here.
  S85 254B row (7 programs) built in ndmonlib 5460fb9: nobody on terminal 1 gives A 1, D 0, P+1, as measured
  on lane 2 (nd-lang `docs/measurements/moncall-254b-no-user-on-1-lane2-2026-12-13.md`); pins moved in nd500x
  84a96ab and nd100x 8664157, the sintranx pin not moved.
  Round 2026-12-19 (sintranx 8c8a038, 6 jobs, a copy of the B1 root filled by fill-run-root.sh, which now gives
  SYSTEM the 4 object blocks its 834 files need, BUGS S114; nd-lang `docs/measurements/sintranx-b2-sweep-2026-12-19.md`):
  everyday 17 of 17, desktop 17 of 17, MODE 14 of 14 with faults; commands 506 (282 not in sintranx yet, 31 not
  done, 83 AMBIGUOUS COMMAND, 84 ask, 26 answer); programs 798 (152 stopped, of them 116 ERROR 24; 284 wait for
  input, 127 no output after 20 s, 180 ended, 52 loader texts). New stop rows 24-33 in not-implemented-stops.md.
- [X] **B3** The 83 stand-alone :BPUN programs not yet checked: run each on lane 2 and in sintranx, compare,
  and put each difference into nd-lang `docs/not-implemented-stops.md` or a BUGS entry. Repo: sintranx,
  nd-lang (docs). Needs: -. Lane: MEAS. from: owner's list 2026-12-10.
  Done: all 86 stand-alone :BPUN programs compared with lane 2 (nd-lang 796c9262, `docs/measurements/bpun-standalone-b3-2026-12-10.md`); differences in BUGS S75 (sintranx ac2de56).
- [_] **B4** The four products, installed as on the test root and run on lane 2 with terminal type 103:
  BG-UI0-EN-C04 misses lane 2's line `Cannot find the BG-PRINTERS file on your user or on user SYSTEM`;
  WP-PRINT-N09 stops at 200B XROUT XSCRS where lane 2 prints `SPRINT not started.` (the XSCRS part is F3);
  NOTIS-ID-B06N prints an extra `UE-ERMSG-SW-C:ERR filen saknas ...` line before the information page;
  DRAW0-B04 now matches. Find each cause and make the screens equal. Repo: ndmonlib. Needs: F3 (for
  WP-PRINT-N09). Lane: MON. from: nd-lang `docs/measurements/reentrant-subsystem-start-2026-12-09.md`
  section 9 (on nd-lang origin).
  Run again 2026-12-11 on a copy of the test root (owner's permission; sintranx 9244174, pins nd100x aa6fca7 /
  ndmonlib 30d355f, headless, terminal 36, full MON logs): BG-UI0-EN-C04 prints both lane-2 lines, in that
  order: 50B of `(NOTIS)BG-148-EN-C:NDPF` gives 047B and MON 162B (call 107) writes `No such user name in main
  directory`; 50B of `BG-PRINTERS:SYMB` gives 056B and 162B (call 170) writes `Cannot find the BG-PRINTERS
  file on your user or on user SYSTEM` on row 3; the program's own next output (call 171, ESC [1J) clears it,
  so it is not on the final screen, which is why the earlier run, reading the screen, missed it. NOTIS-ID-B06N:
  no `UE-ERMSG-SW-C` line any more; before the information page it writes `SW`, two ESC N bytes and `EN` with
  22B (calls 58-60), which its ESC [2J clears; the final screen is the information page, as on lane 2. Lane
  2's bytes before its clear were not kept, so those bytes are not compared. DRAW0-B04: `NO SUCH USER NAME IN
  MAIN DIRECTORY`, as lane 2. Left: WP-PRINT-N09, still the stop at 200B XROUT XSCRS without parameter 2
  and parameter 3 = 1 (F3, ndmonlib).
- [X] **B5** S75: the lines around an ND-100 fault's ERROR line as lane 2's (one empty line before, two after,
  no dump line), and no host path in nd100x's load refusals. Repo: sintranx, nd100x. Needs: -. Lane: SX.
  from: BUGS S75, nd-lang `docs/measurements/bpun-standalone-b3-2026-12-10.md` section 4.
  Done: sintranx (test run/shell_privileged_bpun), nd100x 3d30037 (test run_end); the report part
  went to B6, the dump's place to B7, nd500x's paths to P10 (BUGS S75).
- [X] **B6** The error-device report (`ERROR * 15B:44B * <date time> * BAK01.<address>B`,
  `SINTRAN III Runtime System`, `Privileged instruction`) for a program that faults on terminal 1:
  measure its exact bytes on lane 2 (B3 did not keep them), then print it on sintranx's terminal-1 console
  window. Measured 2026-12-11: nothing is printed, anywhere, for a program on terminal 39 (BUGS S75).
  Repo: sintranx, nd-lang (docs). Needs: -. Lane: MEAS. from: BUGS S75.
  Done: measured (nd-lang docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md: after the next
  @, no @ after it); printed by the shell on terminal 1 for ERROR 24 PRIVILEGED INSTRUCTION
  (sx_session_error_report; test run/shell_privileged_bpun_console). Other faults' reports went to B9.
- [X] **B8** No `-- dump NAME:DUMP --` (or `-- no dump: ...`) line on the user's screen after an ND-500
  fault or an ND-100 or ND-500 monitor-call stop: the dump's name goes to the host log only (owner
  2026-12-11: dump files go to a dump folder, users see nothing, as on SINTRAN III; ndmonlib moves the files
  in B7). Repo: sintranx. Needs: -. Lane: SX. from: owner 2026-12-11.
  Done: nd100.c and nd500.c tell_end log the dump with SDL_Log; test run/nd500_fault checks no dump line.
- [_] **B9** The error-device report of the other faults on terminal 1 (ILLEGAL INSTRUCTION, protection
  violation, ND-500 faults): measure each on lane 2 as B6 did, then print it. Today none is printed for them.
  Repo: sintranx, nd-lang (docs). Needs: -. Lane: MEAS. from: B6.
  Done 2026-12-11: ILLEGAL INSTRUCTION measured (nd-lang 660dbf26,
  docs/measurements/error-device-report-faults-lane2-2026-12-11.md: 15B:42B, Illegal instruction) and printed
  (sx_session_error_report; test run/shell_illegal_bpun_console). Outside segment bounds measured (15B:16B and a
  Page number line); printed since 2026-12-18 for an RT program on the console (sintranx d244a98, test
  run/rt_outside_segment), not yet for a background program on a terminal. Left: protect violation and page fault
  of an ND-100 program (no probe made one), ND-500 faults (not measured).
  2026-12-11 round 2: no new probe made; the 64K of a :PROG is all readable and writable on lane 2 (above), so
  a fault needs a page the program does not own with those rights (a two-bank program, or a reentrant
  segment's page) - not tried.
  Tried 2026-12-11 on lane 2 (lane2-nd100.sh, private pack copy, two probes assembled by FMAC-1408D): a
  store into the program's own first code word (`SAA 0`, `STA START`) and a load from 170000B through a
  pointer (`LDA I PTR`) both ran on and printed their second letter (`CD`, `DE`): no fault, no report. A
  protect violation or page fault of an ND-100 :PROG still has no probe; ND-500 faults still not measured.
  Round 4, 2026-12-11 (lane2-nd100.sh, private pack copy): a store of 1 into 170000B through a pointer (probe
  PFA, a page above the loaded program, not read before) printed `CD` and ended; storing MON 0 at 160000B and
  jumping there (probe PFB, an instruction fetch above the program) printed `C` and ended at the MON 0. No fault
  and no report on terminal 1 either way: every page of a one-bank :PROG is there for read, write and fetch.
  Not tried: a write to a page without write permission in a segment that is not reentrant (no way to make
  one from a :PROG found). The terminal-1 report of a protect violation or page fault is not built (nothing
  measured to copy).
- [X] **B7** Where a fault's dump file goes: owner 2026-12-11, a dump folder beside the SINTRAN root,
  outside every user's area. Repo: ndmonlib. Needs: -. Lane: MON. from: BUGS S75.
  Done: ndmonlib 590a44b and 10835c3 (`<root>-DUMPS/<USER>/NAME-nnn.DUMP`, no side file, folders 0700, files
  0600; test test_dump; `docs/dump-files.md`), nd500x f30086d, nd100x 52bd67d. In sintranx with the pins at
  nd100x aa6fca7 / ndmonlib 30d355f: tests run/nd100_fault, nd500_fault, shell_*_bpun* check the dump in
  `<root>-DUMPS/SYSTEM/` and not in the user's area (failed first: 5 tests), and remove that folder; BUGS S75 closed.

## Phase C - Terminal input and the line editor, shared in ndmonlib

Goal: one SINTRAN terminal driver and one line editor, in ndmonlib, used by the @ prompt and by programs.
Needs: A1. Others build on it: D, E, H (device-0 reads), O (terminal emulation).

- [X] **C1** The SINTRAN line editor is in ndmonlib since ndmonlib cb476ec (`src/support/mon_line_edit.c`,
  MONED uses it). Left: sintranx's @ prompt calls it with the PC keys on top, on the terminal's one old
  line, and sintranx's own copy (`src/shell/line_editor.c`) is removed. SINTRAN wins on a shared key
  unless a setting says otherwise. Repo: sintranx (pin, then the shell). Needs: A1. Lane: TERM.
  from: memory "Line editor in ndmonlib", "Line editor: both, SINTRAN first"; ndmonlib cb476ec.
  Done: the @ prompt edits through ndmonlib `mon_line_edit.c` (ndmonlib cb476ec, sintranx 082f139); sintranx keeps only the PC keys.
- [X] **C2** ndmonlib M112, what is left after cb476ec: ESCAPE while MONED reads (lane 2: the program ended,
  @) and a line at index 150B (lane 2: TOO LONG STRING) still stop by name. Repo: ndmonlib. Needs: C1. Lane: TERM. from: ndmonlib M112.
  Done: ndmonlib 7abc1d5 (M112); nd-lang `docs/measurements/moned-long-line-escape-lane2-2026-12-10.md`.
- [_] **C3** S65: what is left of SINTRAN's EDIT at the @ prompt. Measured on lane 2 and built in ndmonlib 135021d
  (BUGS M114; nd-lang measurements/at-prompt-edit-lane2-2026-12-10.md): the 105th byte (as in MONED, CTRL-A and
  CTRL-Q after a cut), the display form (bits 13 and 14 of the terminal type word, `mon_edit_display_type`;
  SET-TERMINAL-TYPE 166147B, not the model number 103), no driver echo after CTRL-O, -P, -V, -X, -Z. Done
  2026-12-11: the sintranx @ prompt sets `cut_long`, stops by name on `not_measured` and takes `display` from its
  terminal's type word (pin 135021d; `shell/line_editor.c`, `shell/shell.c`; BUGS S65). Left: lower case kept
  (what sets terminal word -22 bit 7: TERMINAL-MODE YES/NO and type 166147B did not). Repo: sintranx, ndmonlib. Needs: C1. Lane: TERM. from: BUGS S65.
- [X] **C4** nd-lang BUGS P44: a line sent in one piece while a program reads device 0 keeps only 72 bytes
  in sintranx (72 is ndmonlib's terminal input buffer); lane 2 echoed all 110 characters at COS-CONN-TO-E02's
  `C-T:` (MONED reads each byte as it comes). Copy lane 2. Repo: ndmonlib. Needs: C1. Lane: TERM.
  from: nd-lang BUGS.md P44 (nd-lang 5ffe949a); `docs/measurements/moned-keys-lane2-2026-12-09.md`
  section 4.
  Done: ndmonlib 7542a84 (nd-lang BUGS P44): a line sent in one piece while MONED reads reaches it whole.
- [X] **C5** S26: a typed letter becomes a capital when it is read, not when it is typed (52B bit 0); keys
  reach the console queue on the window thread, where no ndmonlib call may be made. Convert at typing
  time as SINTRAN does (ndmonlib ConsoleIO converts_when_typed). Repo: ndmonlib, sintranx.
  Needs: C1. Lane: TERM. from: BUGS S26.
  ndmonlib half done 2026-12-11 (ndmonlib 03488e0; pins nd500x 662e5dd, nd100x 8832e51): ConsoleIO.capitals_changed
  (ctx, on, escape) is called on the kernel thread each time the own terminal's 52B bit 0 or escape character
  is set; mon_capital_when_typed(byte, on, escape, even_parity) turns a byte with no ndmonlib state, safe on
  the window thread; mon_console_capitals_now gives the values once when the hook is put in. Left in
  sintranx: keep an atomic copy from the hook, turn typed keys with it, set converts_when_typed = true
  (run.c sets false today).
  Done 2026-12-11 (pins ndmonlib 03488e0, nd100x 8832e51): run.c keeps the hook's values in an atomic copy
  (io_capitals_changed, set once at session start with mon_console_capitals_now) and turns each typed byte with
  mon_capital_when_typed as it enters the console's queue (new sx_console_set_key_turn: typed, pasted, the
  terminal's answers); converts_when_typed = true. Test run/capital_when_typed: a key typed before the mode is
  kept as typed, while it is on as a capital (141B-175B, not the escape character), after it as typed; failed
  first (b kept as b). BUGS S26 fixed. No lane-2 measurement named beyond GTOX (already the source).
- [ ] **C6** ndmonlib M35, M36, M96, M92, M88, M6, M4, M5: the two wake-ups of 1B, the two echo parts left,
  the stop-on-a-full-page cases, 511B DVIO's BRKMAX, 14B ClearOutBuffer beyond T 1 on a plain console,
  13B on other terminals, 21B at the end of the buffer, 503B's own break rule. Each measured on lane 2
  first. Repo: ndmonlib. Needs: C1. Lane: TERM. from: ndmonlib M35, M36, M96, M92, M88, M6, M4, M5.
- [_] **C7** ndmonlib M87, the part left: 227B SetEscLocalChars with an escape character other than 33B (and
  what 230B and the ESCAPE key do after it), measured on lane 2 first. The terminals other than 1 are built
  (ndmonlib 13a33bb, nd-lang measurements/escape-local-other-terminal-lane2-2026-12-10.md); UTBILDNING,
  ERFAR-S, STOP-OSEBERG, BACKUP-H02, BACKUP-H06 and CONNECT-TO are to be run again once the ndmonlib pin
  is past 13a33bb. Repo: ndmonlib. Needs: none (each session already carries its own terminal number,
  MonSession.terminal_no). Lane: TERM. from: ndmonlib M87; owner's list 2026-12-10.
  Run again 2026-12-11 (sintranx headless on a copy of the B1 root, pins nd100x aa6fca7 / ndmonlib 30d355f,
  terminal 36, MON log): none calls 227B any more. UTBILDNING, ERFAR-S and STOP-OSEBERG now stop at the next
  call, `332B TerminalLineInfo` with T 1 (the own terminal) and A 1 on terminal 36: ndmonlib stops every
  terminal other than 1 by name (`mon_332B_TerminalLineInfo.c`). Needed in ndmonlib: 332B functions 0-3 on a
  terminal other than 1, measured on lane 2 (probe TLINA run on a telnet terminal). BACKUP-H02 and BACKUP-H06
  print `NO SUCH FILE NAME` and then call 62B GetBytesInFile on file 44B (error 132B, NO FILE OPEN WITH THIS
  NUMBER) and 143B in a loop that does not end (141840 calls in 30 s); what they do on lane 2 is not measured.
  CONNECT-TO not run again here.
  332B done 2026-12-11: functions 0-3 measured on lane 2 on a telnet terminal (probe TLINA from LANE2 on
  terminal 39, nd-lang measurements/terminal-line-info-telnet-2026-12-11.md): the same answers as on
  terminal 1; built in ndmonlib 9d4d7f9 (pins nd100x/nd500x at 62bed0d). Left in C7: 227B with another
  escape character; UTBILDNING, ERFAR-S, STOP-OSEBERG to be run again.
  227B with escape 34B measured 2026-12-11 on lane 2, terminal 1 (lane2-nd100.sh, private pack copy; probe
  ELOCC: T 1, A 34B, MON 227; MON 230; three MON 1 reads; A 33B, MON 227; MON 230; keys typed ESC, 34B, X,
  each after 3 quiet seconds). Console bytes: after 227B A 34B T 1 (which return it took was not told apart); 230B A 34B T 1; ESC echoed and
  read by MON 1 as 33B (skip return); 34B echoed and read as 234B (the even-parity bit set); X read as 330B;
  after 227B with 33B, 230B gives 33B. So with escape 34B neither 33B nor 34B broke the program off: both
  were ordinary input. To build in ndmonlib (M87) from these bytes; UTBILDNING, ERFAR-S, STOP-OSEBERG still
  to be run again.
- [_] **C8** ndmonlib M66: 336B on the ND-100 carries out only functions 301B and 303B; also function 100B
  (array length 20) and 2B (array length 2) stop OWS-MAIN-A01 and TCPIP-MONITOR. Repo: ndmonlib.
  Needs: C1. Lane: TERM. from: ndmonlib M66; not-implemented-stops.md row 18.
  Part done 2026-12-11: 303B and 301B for devices 2200B-2207B, 2226B-2231B, 2236B, 2237B measured on lane 2
  (nd-lang probe MONNA, docs/measurements/moncall-336b-nd100-2026-12-05.md): 2206B and 2207B are devices of
  the pack (1 0 0), the rest 174B. Built in ndmonlib 81130da (NDInsight f3a4b919, nd500x 4c06e15, nd100x
  e08512a). Run again with nd100x --shell on fresh copies of ~/sintranx-test/root: S3-CONFIG,
  S3-CONFIGURATION, S3-CONFIG-C00 and S3-CONFIG-D00 pass 336B, draw their menus and answer keys (S, RETURN);
  no new monitor call stopped them. The sintranx pin was not moved.
  Part done 2026-12-11 (second step): functions 100B and 2B measured on lane 2 (nd-lang probe MONNB, same
  measurement page): the skip return keeps A; 100B of 106B gives 2, 1 1 1 1 1 1; 2B device 0 mode 0 keeps
  the array. Built in ndmonlib 86bec90 (NDInsight 62b2eaad, nd500x bbd5b65, nd100x 765bd02). In nd100x
  --shell on a fresh copy of ~/sintranx-test/root both now pass 336B: TCPIP-MONITOR prints its banner and
  stops at 200B by name (XMSG not started in the host); OWS-MAIN-A01 prints NO SUCH SEGMENT NAME and ends
  with MON 0: the answer is 322B GetSegmentNo for OWSUTIL' (P+1, A 177777B), a segment the shell's root does
  not have (nd100x --mon-log=FILE, new 2026-12-11 in nd100x 3960362; ndmonlib BUGS M63). Left: 100B of
  101B, 102B, 107B (wait for C9), 2B mode 1 and devices other than 0. Still open, not followed: S3-CONFIG-C00
  run on the same root just after S3-CONFIG and S3-CONFIGURATION ended at once with MON 0 and printed
  nothing; on a fresh root it draws its screen. A piped shell session cannot reach it (ESCAPE does not get
  through a pipe); it needs a telnet-driven run. Not yet checked on lane 2.
- [_] **C9** Per terminal, the terminal words SINTRAN keeps (type, the display bits, lower-case bits) kept in
  ndmonlib's terminal record so C3 and O-phase terminal types can use them. Repo: ndmonlib.
  Needs: C3. Lane: TERM. from: BUGS S65 ("ndmonlib does not keep that word").
  Done (ndmonlib 4c67588): the logical-device database, one record per terminal with the type (CTTYP) and
  the 52B mode, start values from DEVICES.JSON in the SINTRAN root; a log-in clears only mode bit 4B (lane 2
  TML). Left (ndmonlib BUGS M125): sintranx to ship DEVICES.JSON with terminal_type 93; DFLAG, BRECH and the
  other driver words into the record; GTPB; CHANGE-DATA. Carved since (ndmonlib 63e52f7, NDInsight a1b5d14c):
  52B MTERM and 306B GTMOD read from the bytes; 52B never writes mode bit 10B, gives A 2 for devices
  100B-177B and A 201B for a mode outside 0-17B (ND-100 form built; the ND-500 form still writes 10B).
  2026-12-12 (MON round 11), the linker loop reported with terminal type 0 (503B and 313B on device 1) tried
  in sintranx: not reproduced, claim closed. sintranx build of 12:19 (ndmonlib e446e5f, nd100x 9c2edba),
  headless, own root copy, MON log on. (1) Console terminal (Log in on console, terminal 1), type 147B as
  sintranx gave it: LINKER-B01:DOM starts, runs LINKER:INIT, takes OPEN-DOMAIN, LIST-DOMAINS, EXIT.
  (2) Console with SET-TERMINAL-TYPE 1,0 first (GET-TERMINAL-TYPE 1 printed 0): the linker prints
  "Terminal type 000 is unknown." and the list, asks "What is your terminal type?", reads it with 3B, 4B
  and 1B per byte, then 336B, 17B, the banner and NDL(ADV): - the same calls as lane 2 in nd-lang
  linker-terminal-type-0-2026-12-12.md; no 313B, 503B only on the INIT file. (3) A desktop terminal
  window (logical device 44B): the linker stops by name at its 10th call, 336B function 12B with
  [44B, 0] ("other than [1, 0] on the console was not measured"); a stop, not a loop. Left: 336B
  function 12B on a terminal other than the console is not measured on lane 2, so LINKER-B01 does not
  run in a desktop window (ndmonlib BUGS M127).
  2026-12-13 (CORE round 12): checked in sintranx with the pins nd100x 0c64765 (nd500x 9c9e1d0 inside), ndmonlib bdb4943 (the one nd100x carries): headless,
  own root copy (of ~/sintranx-b1/root), MCP port 0, ndmonlib log level 4. In a desktop terminal window
  (terminal 2) LINKER-B01 gives 336B function 12B with [44, 0] and ndmonlib answers 356B ("own line 7-bit");
  the linker goes on, runs LINKER:INIT and SET-ADVANCED-MODE and shows `NDL(ADV): `; EXIT gives the @. The
  same on the console (336B [1, 0], 356B). So the claim in nd500x ae0183e / nd100x 6594016 holds now.
  2026-12-12 (MON round 11): DFLAG and BRECH moved into the record (ndmonlib c74b5f7): 71B/72B, 323B,
  DISABLE/ENABLE-ESCAPE-FUNCTION of another terminal and the driver's break/echo bits work on the terminal's
  word; the log-out clears 5IESC (CPRLOGOUT, RP-P2-1.NPL 072177B). 111B days 29-31 built from MNTH1 of the
  K05 carve (ndmonlib a3ca4b3, nd500x d5e2f42, nd100x 8d7d827). Left: CHANGE-DATAFIELD (measured, not built),
  DFLAG's start value, TINFO/CESCP, the 111B ND-100 form (M125, M126). The sintranx pin was not moved.

## Phase D - Sessions per terminal, batch and ESCAPE

Goal: each terminal and each batch process is its own SINTRAN session, as on lane 2.
Needs: C1 for D4-D6; the rest needs A1.

- [X] **D1** Measure the batch job heading's second line (the system's name text) on lane 2 and build it;
  today it is missing. Repo: ndmonlib, nd-lang (measurement). Needs: A1. Lane: MEAS, then CMD.
  from: BUGS S41 item 1 ("the job heading's second line is missing"); owner's list 2026-12-10.
  Done: measured in nd-lang 3000f05f (`docs/measurements/batch-jobs-2026-12-09.md` section 7); the build is D13.
- [ ] **D13** The system title (the batch heading's second line, missing today), as measured on lane 2 (nd-lang
  measurements/batch-jobs-2026-12-09.md section 7, nd-lang 3000f05f). SINTRAN keeps ONE title text, stored as
  typed, `$` and the closing `'` included, at most 120 characters with the `'` (lane-2 pack:
  `$--- RETROCORE EMULATED L ---$'` at S3CP 040552B, USTXT in the L07 symbols, and in the S3SCP save copy).
  On output each `$` is CR LF, the `'` and what follows are not written, and no line break is added before or
  after. The batch heading is exactly `\f\r\n SINTRAN III - VSX/500 L` + title + `\r\n --- SINTRAN III BATCH
  PROCESSOR ---\r\n\r\n USER ...` (measured for `$--- RETROCORE EMULATED L ---$'`, `D1 TITLE ONE'` ->
  `... VSX/500 LD1 TITLE ONE\r\n --- SINTRAN ...`, and `$LINE A$LINE B$'` -> `... VSX/500 L\r\nLINE A\r\nLINE
  B\r\n\r\n --- SINTRAN ...`). Today ndmonlib keeps `MonSystem.system_name` (64 characters, one line, an extra
  CR LF added) in `mon_batch.c` heading() and `mon_login.c`, and nothing in sintranx sets it. Build: keep the title
  in the stored form and write it by the rule above in the batch heading; sintranx sets it from its configuration
  (no source names a default for sintranx; the lane-2 pack's own is the text above).
  The log-in banner and LIST-TITLE use the same text (manual ND-60.128.5 DEFINE-TITLE;
  LIST-TITLE seen on the lane-2 console, the log-in after DEFINE-TITLE not measured: measure before changing
  mon_login.c). DEFINE-TITLE itself (SINTRAN-SERVICE-PROGRAM) is a separate command. Repo: ndmonlib, sintranx.
  Needs: -. Lane: CMD. from: BUGS S41 item 1; nd-lang batch-jobs-2026-12-09.md section 7.
- [ ] **D2** Batch forms not measured (nd-lang not-implemented-stops.md row C8): APPEND-BATCH with an input
  file that does not exist, TERMINAL as output, an output file that does not exist, a name without type
  or in quotes, another user than SYSTEM, a ninth job; LIST-BATCH-QUEUE with exactly one job;
  DELETE-BATCH-QUEUE-ENTRY of a listed entry; @ENTER with a password, project or time; one ESC alone in a
  job; a later job after an aborted one; the trailer without a CPU time rate or with ND-500 time.
  Repo: ndmonlib. Needs: -. Lane: CMD. from: not-implemented-stops.md C8; BUGS S41.
- [X] **D3** What real SINTRAN does when an initial command fails (sintranx goes on with the next line, its
  own choice): measure on lane 2 and copy. ENTER-DIRECTORY at boot waits for I1. Repo: sintranx,
  ndmonlib. Needs: A1. Lane: MEAS, then SX. from: BUGS S41 item 1; PLAN 2026-12-09 phase 8 (S41).
  Done: measured in nd-lang 178e1c33 (`docs/measurements/initial-command-fails-lane2-2026-12-10.md`); the copy is D14.
- [X] **D4** Per-user settings kept across a restart of sintranx (what a user set stays set at the next log-in
  after a restart). Which settings, and where SINTRAN itself keeps them, is not written in any source
  read: first list them from ndmonlib's user record and USERS.JSON. Repo: sintranx, ndmonlib. Needs: A1.
  Lane: SX. from: owner's list 2026-12-10.
  Done 2026-12-11: the list and the lane-2 measurement are in ndmonlib docs/users-json.md "What lasts past a
  new start" (friends, file access, default file access, page quota last; SET-INITIAL-FRIEND-ACCESS and another
  terminal's type do not). sintranx starts the core once a process, so a restart is a new process: test
  run/settings_after_restart runs two rounds in two child processes on one root (CREATE-FRIEND with RWA lasts;
  a friend made again after the restart gets READ). It passed at once - ndmonlib already keeps these; it did
  not fail first. Seen on the way: a stop and start of the core in ONE process keeps
  MonSystem.initial_friend_access (mon_system is set up once a process, mon_shutdown does not reset it);
  sintranx never does that, reported for ndmonlib.
- [_] **D5** Terminal memory, what is left after sintranx 83b9b53 (row C9 built): GOTO-USER's default before
  anything of the session wrote it, and a :BPUN that ends inside its block or before its checksum, both
  still stop by name in ndmonlib. Measure on lane 2, build. Repo: ndmonlib. Needs: A1. Lane: CMD.
  from: not-implemented-stops.md row C9; sintranx commit 83b9b53.
- [ ] **D6** STOP-TERMINAL by SYSTEM of a terminal with a user on it (lane 2 logs that user out with
  ` *** ABORTED BY SYSTEM ***`) and of its own terminal (the `...WAIT` and ESCOFF question); not measured:
  a terminal at ENTER, a negative number, an empty answer. Needs sintranx to end another terminal's
  session. Repo: ndmonlib, sintranx. Needs: A1. Lane: CMD. from: not-implemented-stops.md C7.
- [ ] **D7** ESCAPE into a user escape handler (300B) of an ND-100 program: the open parts of ndmonlib M84;
  M83 (the delayed ESCAPE after 302B ELON); M82 (the end of a program: terminal strategies, user break).
  Repo: ndmonlib. Needs: C1. Lane: TERM. from: ndmonlib M84, M83, M82; owner's list 2026-12-10.
- [X] **D8** The ESCAPE wake of a 104B wait is done (BUGS S74). Left: sintranx's stop flag (a program stopped
  from outside, not by ESCAPE) is still looked at every 20 ms during a 104B wait, because setting the flag
  does not wake the console wait. Setting the stop flag must wake the wait. Repo: sintranx (the console
  wait), ndmonlib if the wait hook needs it. Needs: -. Lane: SX. from: report of the agent that made
  sintranx baa6e35 (S74), relayed 2026-12-10; the 20 ms look was not read in the code for this plan.
  Read 2026-12-11 (ndmonlib 30d355f, sintranx ee80675): the sintranx half is there already: sx_program_stop
  (program.c) sets the flag and calls `where.wake` = program_wake (run.c), which calls sx_console_wake, and
  sx_console_wait_keys_until returns 0 at once on a wake. The 20 ms look is ndmonlib's: mon_wait_time_or_typed
  (mon_clock.c) gives the console wait at most 20 ms at a time, its comment saying the host sets the flag
  without waking the console, and mon_wait_time (no console) sleeps 20 ms at a time. Needed in ndmonlib: wait
  the whole time left in one console wait (the host wakes it on a stop), and a host wake hook for
  mon_wait_time. Nothing left to do in sintranx until then.
  ndmonlib half done 2026-12-11 (ndmonlib 0c71a82; pins nd500x 2e61ab4, nd100x 8e94d24): mon_wait_time_or_typed
  gives the console wait the whole time left in one call; mon_wait_time is one wait on a condition, ended
  early only by `mon_wait_wake()` or `mon_wait_stop(flag, value)` (mon_wait.h). A flag set with no wake is now
  seen only at the end of the wait. Left in sintranx, when its ndmonlib pin passes 0c71a82: program_wake
  (run.c) also calls mon_wait_wake(), or sx_program_stop sets the flag with mon_wait_stop; the other direct
  stores of the stop flag (subsys/nd100/nd100.c, run/run.c) likewise.
  Done 2026-12-11 (pins ndmonlib 03488e0, nd100x 8832e51): program_wake (run.c) calls mon_wait_wake() after
  waking the console, and the stop of each subsystem whose programs make ndmonlib waits (ND-100, ND-100 RT,
  ND-500, .snx: new stop_run) does too, so every sx_program_stop wakes a mon_wait_time. The two other direct
  stores need no wake: nd100.c poll_break runs on the program's own thread between slices (not in a wait),
  run.c program_known before the program runs. Tests run/nd100_stop_in_hold (104B, 60 s) and
  run/nd100_stop_in_timeout (267B, 60 s): stopped from outside, each ends in under 2 s. Neither failed before
  the change: in a terminal session 104B waits in the console (woken by sx_console_wake) and 267B of a
  background program waits in 20 ms slices (restart flag, mon_267B_TimeOut.c). The case the wake is for, a
  whole-time mon_wait_time (267B of an RT program, no restart flag), has no test: making one needs an RT
  program (BRF) that calls 267B, which tests/data does not have.
- [ ] **D9** ndmonlib M94: DISABLE- and ENABLE-ESCAPE-FUNCTION, the rest that stops by name; and 321B
  function 8 (lane 2 gave 174B; the worker passes only when the word at 144075B is 2, no store of 2 found
  in S3CP). Repo: ndmonlib. Needs: A1. Lane: CMD. from: ndmonlib M94; not-implemented-stops.md row 8.
- [ ] **D10** ndmonlib M55, M53, M81, M60: sessions, log-in and user calls not built or not measured; device
  reservations given back at a program's end (parts open); 44B and the enter count (five cases);
  GIVE-/TAKE-USER-SPACE and DELETE-USER cases not measured. Repo: ndmonlib. Needs: A1. Lane: CMD.
  from: ndmonlib M55, M53, M81, M60.
- [X] **D11** S23: a monitor call that never returns holds up Shutdown, quit and SIGTERM; the kernel thread
  must not be held. Repo: sintranx. Needs: A1. Lane: SX. from: BUGS S23.
  Done 2026-12-11: quit and SIGTERM get the shutdown's 10 s limit for the teardown, then the process ends as
  it is with exit code 1 (`teardown_watch`, main.c); test `teardown_app` (SIGTERM with the kernel thread held)
  failed first (the process never ended), passes now. The held call itself stays held (BUGS S23).
- [ ] **D12** Terminal output of a sintranx service: do exactly what real SINTRAN does (measured on lane 2)
  and copy each such line to the service's log, marked as a sintranx addition. Repo: sintranx.
  Needs: A1. Lane: SX. from: memory "Owner answers 2026-12-05 evening".
- [X] **D14** Initial commands that fail, as lane 2 does (nd-lang
  `docs/measurements/initial-command-fails-lane2-2026-12-10.md`): SINTRAN goes on with the next line after
  each failure measured (an unknown name, `RT XYZ`, `ENTER-DIRECTORY NOPACK DISC-75MB-1 0`), so sintranx's
  going on stays. What to change: each line's own text goes to the console before the boot banner, with no
  echo, no line number and no "initial command N not carried out" text, and without the last CR LF the form
  typed at `@` has before the prompt. Measured bytes: `XYZZY-NONE` gives `"XYZZY-NONE"` CR LF
  `NO SUCH FILE NAME` CR LF; `RT XYZ` gives CR LF `ILLEGAL PARAMETER` CR LF; the failing ENTER-DIRECTORY gives
  CR LF `UNIT OCCUPIED` CR LF; `SET-ERROR-DEVICE 1` gives nothing; `BATCH` gives CR LF
  `BATCH NUMBER =      1` CR LF.
  Not measured: the first line failing; a failing line that asks a question; a failing
  APPEND-BATCH. ENTER-DIRECTORY itself waits for I1. Repo: sintranx, ndmonlib. Needs: -. Lane: SX.
  from: that measurement (nd-lang 178e1c33); BUGS S41 item 1.
  Done: sintranx 3f5fd35: the texts on terminal 1, which is the console window, its screen kept from boot; what is not measured or built is D15.
- [_] **D15** Terminal 1 (the console) where it is not measured or not built. Built 2026-12-10 (owner: a console
  window that is terminal 1; any user, as on a real machine): terminal 1's screen kept from boot, the first
  window takes terminal 1 while it is free, start menu row Console, the initial commands' texts on it as lane 2
  prints them (nd-lang `docs/measurements/initial-command-fails-lane2-2026-12-10.md`). Left: (1) the boot
  banner after the texts (lane 2: CR LF, ` 09.34.06     16 DECEMBER   1988`, CR LF, ` SINTRAN III - VSX/500 L`,
  CR LF; one sample, the date line's layout not measured) is not printed (ndmonlib a25bede has
  mon_login_print_header(session), the date line and the version line as the log-in header prints them; nd500x
  b1cb29b, nd100x 9aa6256; the sintranx pin is not moved); (2) on lane 2 terminal 1 waits for
  ESCAPE and a log-in after boot, sintranx logs the desktop's user in when the window opens and the session
  ends when it closes; what terminal 1 shows and does with nobody logged in is not measured; (3) the texts of
  an initial command sintranx does not carry out (ENTER-DIRECTORY, a program, a question) and of the first
  line failing, a failing line that asks a question, a failing APPEND-BATCH: not measured. Repo: sintranx,
  nd-lang (MEAS). Needs: -. Lane: SX. from: owner decision 2026-12-10, the D14 measurement.
  Measured 2026-12-11 (nd-lang docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md section 3):
  (1) the header is printed during the boot, after BATCH NUMBER and the XROUT line and before the
  configuration lines and SINTRAN III RUNNING, not after the texts; after the last boot report nothing more
  comes; (2) with nobody logged in terminal 1 prints nothing until ESCAPE, which gives CR LF, the date line,
  the version line, the system name line, CR LF and `ENTER `. Not built: (a) the boot header and
  configuration lines need a function in ndmonlib (it holds the log-in header, mon_login.h; sintranx keeps
  no second copy; needed from ndmonlib, not yet asked for: a function that prints the date line and
  the version line on a console, used by mon_login_begin and by sintranx at boot); (b) is built in D16
  (owner decision 2026-12-11 replaces the 2026-12-10 one). Left: (a), and item (3) above.
- [X] **D16** The console window as the owner decided on 2026-12-11 (replaces "opening terminal 1 logs the
  desktop user in"): start menu, System tools, Console, for any desktop user; by default a scrolling log of
  terminal 1 (the boot texts, the error-device reports such as B6's, what programs with no terminal of their
  own write), typing does nothing; "Log in on console" (its Terminal menu, MCP tool console_login) makes it
  terminal 1 with SINTRAN's sequence: silent until ESCAPE, then ndmonlib's mon_login_begin (CR LF, date
  line, version line, system name line, CR LF, `ENTER `), any SINTRAN user; after LOGOUT it waits for
  ESCAPE again. A lock or desktop user switch logs the console session out and closes the window (the
  simpler of the two choices; the screen is kept). Terminal windows never take terminal 1. The start menu
  has no sub-menus: "System tools" is a heading row with no action, Console under it. Repo: sintranx.
  Needs: -. Lane: SX. from: owner decision 2026-12-11, D15 item (b).
  Done: run.c sx_session_console_login, main.c console window and console_logout, MCP console_login; tests
  run/console_login, console_app (test_mcp_app.py console_window).

- [X] **D17** BACKSPACE deletes, everywhere (owner, 2026-12-13: "ctrl-H IS VT100 backspace").
  Done: 010 (and 177) delete left of the cursor at the @ prompt and in the answers to a command's
  questions (shell.c read_answer, line_editor.c); in every line a program reads through SINTRAN's
  editor (ndmonlib f7fc3d7 backspace_deletes, set for every session in run.c). SINTRAN's own 010 is
  CTRL-H, the copy of the rest of the old line: the L-VSX-500 carve 041-S3IMED table 026016 word
  026026 gives 026237, and lane 2 copied the rest with BS (nd-lang tad-del-keys-2026-12-07.md
  section 6); no other key has that meaning (CTRL-D copies the rest and ends the line), so it is not
  reached from a PC keyboard now. A running program gets 010 from Backspace in a VT100 window and
  177 (DEL, the real TDV 2200's E14) in a TDV 2200 window; both delete. Tests: shell
  editor_backspace_default, shell_echo_once; ndmonlib line_edit backspace_deletes (failed first);
  run terminal_logout_relogin.
- [X] **D18** LOGOUT in a terminal window ends the user on that terminal only. Done: lane 2 prints
  LOGOUT, the time line, --EXIT--, then nothing until ESCAPE; the window stays, keys are dropped until
  ESCAPE, then the log-in (ENTER) on the same session and terminal number
  (run.c sx_session_terminal_relogin, main.c shell_thread); no desktop log-out. Test run
  terminal_logout_relogin.
- [X] **D19** EXIT at @ as SINTRAN III: lane 2 gave "EXIT", CR LF, NO SUCH FILE NAME. Done: the shell's
  own EXIT is gone; the word is looked up as a program name (ndmonlib 035cc91 test). Test run
  terminal_logout_relogin (hung with the old EXIT, passes now).
- [X] **D20** A name over 16 characters at @ (LIST-REMOTE-NAMES): lane 2 gave "NAME", CR LF, TOO LONG
  PARAMETER for 17, 21 and 25 characters. Done: ndmonlib 035cc91 (test command_files failed first);
  sintranx test run terminal_logout_relogin.
- [_] **D21** TERMINAL-STATUS at @ (BUGS S94). ndmonlib does not have it: lane 2 measured the heading,
  the own line, ILLEGAL PARAMETER and the interval (nd-lang round19-lane2-2026-12-13.md section 2,
  "Not built"); the columns of a busy terminal are not measured. To be built in ndmonlib's command
  line, then wired here.
- [_] **D22** S92 unit_tad (7BDAT with no 7RFI out): the race idea is not tested yet; needs a hook that
  forces the order in ndmonlib's TAD driver.

## Phase E - Command parsing at 100% and every SINTRAN command

Goal: the @ prompt parses exactly as S3CP, and each of the 252 commands matches lane 2.
Needs: C1 (the line editor), A1.

- [_] **E1** The S3CP carve list and the comparison corpus. Done (NDInsight `re/command-processor/`): main
  loop, name compare, ILLEGAL COMMAND, 341B/342B, MODE, the parser; program start with B-174 and the
  loader entries 013631B-013641B; APPEND-BATCH in outline (the queue is a byte ring in the batch
  record) and where the batch log-in sits (NDInsight bb4c12ad). Corpus done in sintranx
  `src/tests/bak-corpus/` (first..seventh) and nd-lang `tests/bak-corpus/` (mode1, start1, batch1;
  batch1 recorded twice, only time-of-day bytes move, named in its header; nd-lang 4f8109a8). Still
  open, carve: APPEND-BATCH's S3FS and resident calls, the batch log-in's entry and who reads the
  queue, LIST-/DELETE-/CLEAR-BATCH-QUEUE, the loader helpers 004735B, 002063B, 004116B, 014220B.
  Still open, harness (sintranx blocked, not touched): a ctest entry for the nd-lang corpora, a way to
  treat batch1's time bytes, ESCAPE and wait lines in the format. Repo: NDInsight, sintranx, nd-lang.
  Needs: A1. Lane: CMD. from: PLAN 2026-12-09 "SINTRAN command parsing at 100%"; memory "bak 100%
  decision", "Port S3CP, no hand rules".
- [_] **E2** The command table as data, lookup and dispatcher ported from S3CP, with the class word: closes
  S3 (a full name that also starts a longer one), S4 (sintranx's own answer texts), S35 (capitals),
  S37 (PROTECTED COMMAND before carrying out). Repo: ndmonlib, sintranx. Needs: E1. Lane: CMD.
  from: BUGS S3, S4, S35, S37; plan-bak.md.
  First step done 2026-12-11: ndmonlib 69359ff (nd500x 4c8b3fa, nd100x cb96952). tools/gen_s3cp_cmdtable.py
  writes 3COMT from the L07 carve of 003-S3CP (all 256 records, the 13 parameter lists), with --check (ctest,
  and CI against NDInsight main); the hand lists sintran_commands[], command_marks and s3fs_commands[] are
  gone; HELP's names and marks still equal lane 2's list. Lane 2 as LANE2 (nd-lang
  docs/measurements/s3cp-command-table-lane2-2026-12-11.md): COLD, STOP-SYS, RESTART-S give AMBIGUOUS
  COMMAND (both records of a doubled command count), the whole names PROTECTED COMMAND; the @ prompt now
  walks all records and takes the class from the found record's word 3. Left: dispatch on word 1 beyond the
  file system test (the 16 one-call commands with their parameter lists, the S3CP routines) and 70B's lookup,
  which still uses each name once (the doubled names through 70B were not measured).
  70B measured 2026-12-11 (nd-lang probes MONNC, MONND, docs/measurements/moncall-70b-lookup-lane2-2026-12-11.md;
  ndmonlib BUGS M120, 671f6c9): through 70B a leading space runs nothing, '(' ends the name (CC(X) is CC and
  prints nothing), extra name parts make a program name, TERMINAL-MODE-MODE gives TOO LONG PARAMETER. ndmonlib
  differs on CC(X) and TERMINAL-MODE-MODE; the move of 70B onto s3cp_sinco_word and s3cp_comab is not done.
  Done 2026-12-11: 70B from an ND-100 program reads the name with SINCO/COMAB in 3COMT (ndmonlib 5fb0a89,
  NDInsight 2b31e716, nd500x 649a4b7, nd100x 411b5a8): CC(X) is CC, a leading space runs nothing. Left (M120):
  TERMINAL-MODE-MODE still stops by name (cause of TOO LONG PARAMETER not measured).
  The doubled records (COLD, STOP-SYS, RESTART-S) through 70B are still not measured.
- [ ] **E3** ndmonlib M99 and M100: the open parts of the @ prompt's parsing and of MODE ported from S3CP;
  M57 (the command list: not built or not measured); M61 (open parts of class and capitals).
  Repo: ndmonlib. Needs: E1. Lane: CMD. from: ndmonlib M99, M100, M57, M61.
- [X] **E4** Bare name runs :DOM too, after the real :PROG/:BPUN lookup (the owner's extension, labelled so in
  code and docs; :PROG wins). Check it is in place and tested; if not, build it. Repo: sintranx.
  Needs: E2. Lane: SX. from: memory "@ prompt runs :DOM".
  Done 2026-12-11: in place (core.c sx_core_start: mon_file_set_program_bpun/dom, labelled as the owner's
  decision; guide chapter 3), but no test typed a bare name: test run/shell_bare_name_dom types `trap2` (only
  TRAP2:DOM there: runs on nd500x, its three lines) and `okprog` (OKPROG:BPUN and OKPROG:DOM: the :BPUN
  runs). :PROG before :BPUN is ndmonlib's order (mon_command_program), not typed in this test.
- [_] **E5** TAB completion of programs in the directory (commands complete already), and a running program's
  terminal reads and writes behave as SINTRAN's terminal driver, not the shell's. Repo: sintranx.
  Needs: C1. Lane: SX. from: PLAN 2026-12-09 "Shell".
  Done 2026-12-11: TAB (PC key setting) on the first word offers, after the commands, every NAME.PROG of the
  logged-in user's folder and then SYSTEM's, a name in both once, no other type - where a bare name is looked
  for (shell.c sx_shell_program_names; test shell/program_names). Left: the running program's terminal part.
  Scope of the rest, 2026-12-11 round 4: the terminal driver of a running program is ndmonlib's
  (`mon_terminal_input.c` mon_tin_arrive, after MP-P2-TERM-DRIV 054633B..055157B): type-ahead kept in order,
  the 72-byte limit, echo when read, NUL dropped on output (H20). Measured differences left: an ESCAPE during
  a loop of 323B calls (BUGS S79: SINTRAN disables ESCAPE inside 323B; ndmonlib b29d215 now does the same,
  BUGS M121; when SINTRAN looks at a typed ESCAPE is not read, needs a carve), and ESCAPE to a running
  ND-500 program (` *** N500 USER BREAK AT: ...`, H20 (2); needs nd500x to give the kind of end and P). Both
  outside sintranx; nothing left to build here until they come.
- [_] **E6** SET-LOCAL-MODE: measure on lane 2 and build; it stops the most real programs that give it with
  70B (ADA-INST-DD-A00, INSTALL-ADA-A00). Then the other 70B commands of not-implemented-stops.md row 6:
  TERMINAL-MODE 2, COPY-FILE, PRLS, HOLD, ENABLE-TERMINATION-HANDLING, LOGOUT, DATCL, TERMINAL-STATUS,
  RELEASE-DIRECTORY, a name that would start a program, an empty or long name. Repo: ndmonlib.
  Done (ndmonlib 0b60516, 6aff29f; nd-lang docs/measurements/round19-lane2-2026-12-13.md): SET-LOCAL-MODE,
  ENABLE- and DISABLE-TERMINATION-HANDLING and RELEASE-DIRECTORY of the main directory at the @ prompt;
  ENABLE-TERMINATION-HANDLING B,,U through 70B; COPY-FILE (DIRECTORY:USER) names. Left: SET-LOCAL-MODE through
  70B (not measured), LIST-FILES through 70B with no output file (it asks OUTPUT FILE: at the terminal; the 70B
  door cannot read a line yet), SET-TEMPORARY-FILE of a file that is there through 70B, TERMINAL-STATUS, the rest.
  Needs: E2. Lane: CMD. from: plan-sintran-commands.md "Next"; not-implemented-stops.md row 6, row 20.
- [_] **E7** The partly-done commands, each to "Done: matches real SINTRAN III" by its section in nd-lang
  `docs/plan-sintran-commands.md`: GOTO-USER, LOAD-BINARY, PLACE-BINARY, LOGOUT, DATCL, MODE, HELP, CC,
  WHO-IS-ON, TIME-USED, HOLD, TERMINAL-MODE, ENTER, SET-TERMINAL-TYPE, GET-TERMINAL-TYPE,
  DISABLE-/ENABLE-ESCAPE-FUNCTION, GET-ERROR-DEVICE, SET-ERROR-DEVICE, LIST-INITIAL-COMMANDS,
  STOP-TERMINAL. Repo: ndmonlib. Needs: E2. Lane: CMD. from: plan-sintran-commands.md summary.
- [_] **E8** File and user commands, partly done: CREATE-USER, DELETE-USER, GIVE-USER-SPACE, TAKE-USER-SPACE,
  LIST-USERS, CHANGE-PASSWORD, CLEAR-PASSWORD, CREATE-FRIEND, DELETE-FRIEND, SET-FRIEND-ACCESS,
  LIST-FRIENDS, SET-INITIAL-FRIEND-ACCESS, CREATE-FILE, DELETE-FILE, RENAME-FILE, SET-FILE-ACCESS,
  LIST-FILES, CONNECT-FILE, CLOSE-FILE, LIST-OPEN-FILES, COPY-FILE; with ndmonlib M102, M109, M97, M46,
  M16, M23. Repo: ndmonlib. Needs: E2. Lane: CMD. from: plan-sintran-commands.md; ndmonlib M102, M109,
  M97, M46, M16, M23.
- [ ] **E9** File and user commands not built: RENAME-USER, DUMP-USER-ENTRY, CHANGE-USER-ENTRY,
  CREATE-NEW-VERSION, ALLOCATE-FILE, ALLOCATE-NEW-VERSION, EXPAND-FILE, SET-TERMINAL-FILE,
  SET-PERIPHERAL-FILE, DUMP-OBJECT-ENTRY, CHANGE-OBJECT-ENTRY, USER-STATISTICS, FILE-STATISTICS, OPEN-FILE,
  SET-BLOCK-SIZE, SET-PERMANENT-OPEN, SET-BYTE-POINTER, SET-BLOCK-POINTER, RESERVE-FILE, RELEASE-FILE,
  WHERE-IS-FILE, SCRATCH-OPEN, SET-DEFAULT-FILE-ACCESS, DELETE-USERS-FILES, SET-TEMPORARY-FILE,
  RESERVE-/RELEASE-OPEN-FILE-ENTRIES, GIVE-/TAKE-OBJECT-BLOCKS, SET-INITIAL-FILE-ACCESS,
  LIST-ALL-OPEN-FILES, FILE-SYSTEM-ERROR-MESSAGES. Each: measure on lane 2, build, test, compare.
  Repo: ndmonlib. Needs: E2. Lane: CMD. from: plan-sintran-commands.md summary.
- [ ] **E10** Program, terminal and system commands not built: RECOVER, CONTINUE, DUMP, LOOK-AT, STATUS, COPY,
  MEMORY, STOP-SYSTEM, TERMINAL-STATUS, DMAC, INIT-/START-/STOP-ACCOUNTING, DEVICE-FUNCTION,
  INITIAL-COMMAND, NEXT-INITIAL-COMMAND, RESTART-SYSTEM, COLD-START, RFILE, WFILE, WAIT-FOR-OPERATOR,
  RESTART-USER, the histogram and program-log commands (DEFINE-, START-, STOP-, PRINT-HISTOGRAM,
  DEFINE-SYSTEM-HISTOGRAM, RT-PROGRAM-LOG, START-/STOP-PROGRAM-LOG), EXECUTE-IOX, LIST-DEVICE,
  SET-MEMORY-CONTENTS, INITIALIZE-BACKGROUND-PROGRAMS, CLEAR-DEVICE, LIST-DEVICE-FUNCTIONS, MAIL,
  LIST-TITLE, DEFINE-ESCAPE-CHARACTER, OPCOM, the termination-handling commands (DEFINE-, LIST-, ENABLE-,
  DISABLE-TERMINATION-HANDLING, NEXT-TERMINATION-COMMAND), SET-USER-PARAMETERS, the default-subsystem
  commands (DEFINE-, LIST-, DEFAULT-SUBSYSTEM-ENABLE/-DISABLE), DEFINE-LOCAL-CHARACTER, MEMORY-LIMITS,
  PLACE-PROGRAM, ALTON, ALTOFF, RESERVE-/RELEASE-DEVICE-UNIT, COPY-DEVICE, UE-AUTOMATIC-LOGIN,
  AUTOMATIC-ND5000-ERROR-MESSAGES, the mass-storage commands (LIST-, DEFINE-, DELETE-MASS-STORAGE-UNIT,
  SET-MASS-STORAGE-SIZE), DUMP-PAGE, CHANGE-PAGE, DUMP-BIT-FILE, CHANGE-BIT-FILE. Commands that need what
  sintranx lacks parse and ask exactly as SINTRAN, then refuse plainly, each refusal listed and tested.
  Repo: ndmonlib. Needs: E2. Lane: CMD. from: plan-sintran-commands.md summary; memory "bak 100% decision".
- [_] **E11** Batch and remote-queue commands not built: APPEND-BATCH (as a section; the job runner is built),
  ABORT-JOB, LIST-BATCH-QUEUE, DELETE-BATCH-QUEUE-ENTRY, CLEAR-BATCH-QUEUE, APPEND-REMOTE,
  LIST-REMOTE-QUEUE, DELETE-REMOTE-QUEUE-ENTRY; partly done: BATCH, ABORT-BATCH, LIST-BATCH-PROCESS.
  Repo: ndmonlib. Needs: D2. Lane: CMD. from: plan-sintran-commands.md summary.
  Round 10 XMSG (2026-12-12), measured only (nd-lang 5de398ef, d47e7917,
  docs/measurements/append-remote-batch-lane2-2026-12-12.md): APPEND-REMOTE-BATCH between two lane-2
  SINTRANs is a COSMOS File Transfer command; the job ran on B only after B's XFTRAD had its remote batch
  device (LOOK S XFTRAD 61465/1241, as COS-XFTRA-E02:MODE does); without it B answered status 25h `No
  remote batch service available here`; @LOGOUT inside the job gave ILLEGAL COMMAND and the job aborted.
  Nothing built yet.
- [_] **E12** Operator commands partly done (ndmonlib M98): OPERATOR, SET-AVAILABLE, SET-UNAVAILABLE, SCHEDULE;
  SET-PERIPHERAL-FILE and SINTRAN-SERVICE-PROGRAM open. Repo: ndmonlib. Needs: E2. Lane: CMD.
  from: ndmonlib M98; plan-sintran-commands.md.
- [_] **E13** The manual-differences list (nd-lang `docs/sintran-commands-manual-differences.md`, in nd-lang at
  a7ac3219): each command measured for the first time adds a row where lane 2 and the manual differ; each
  row is validated on lane 2 and sintranx fixed to match; rows where the manual is wrong stay as notes.
  The OCR places where a subscript became a digit (CHANGE-DIRECTORY-ENTRY rule 8 and more) were not swept.
  Repo: nd-lang (docs), ndmonlib. Needs: E7. Lane: MEAS. from: that file sections (a)-(c) and "How this
  list was made"; memory "Manual differences are work".
- [ ] **E14** ndmonlib M9 (70B CallCommand: only CREATE-FILE), M12 (the calling blocks against the handlers),
  M8 (two parts of made-up answers in calls the compiler and linker use). Repo: ndmonlib. Needs: E6.
  Lane: CMD. from: ndmonlib M9, M12, M8.

## Phase F - XMSG kernel pieces

Goal: XMSG complete on one machine, written so the kernel can be lifted into libxmsg.
Needs: A1. Others build on it: G, K, L, M.

- [ ] **F1** XMSG library steps 0-2 in ndmonlib: no new SINTRAN reach-ins in `mon_xmsg.c`, `mon_xrout.c`,
  `mon_xmsg_net.c`; put the reach-ins behind a table of host functions the door fills; split the header
  so the three kernel files build with no ndmonlib header. Test: the kernel runs with a fake host table.
  Repo: ndmonlib. Needs: A1. Lane: XMSG. from: nd-lang plan-xmsg-library.md sections 4, 8 (Q2 decided).
- [ ] **F2** ndmonlib M59: every 200B function and case not measured in the kernel core, measured on lane 2
  with a failing test first; and the not-built functions that stop programs: XFSND (COS-XFTRA-D00,
  -E02), XFDMM (FTP-SERVER-B05, TELNET-CLIEN-B05), XFGET (IDB-XREF), XFCLS of port 0. Repo: ndmonlib.
  Needs: A1. Lane: XMSG. from: ndmonlib M59; not-implemented-stops.md row 7; memory "XMSG complete first".
  Round 10 XMSG (2026-12-12/13), XROUT in ndmonlib: XSGNI with no parameter answers the own system row when
  the own system has a name (8f0bc23, BUGS S82; nd-lang xsgni-own-name-lane2-2026-12-12.md); the XROUT
  dispatch carved from L07 077-S3XROU, a code 1-15 is code + 77B (a3d639e); XSDLO with parameter 1 = 0
  answers 0 (395f225). Left (ndmonlib BUGS M124): which rows XSGNI's list holds, routines 020246, 021216,
  017663, 021111, 021150 and row bit 2.
  Round 11 (2026-12-13, ndmonlib 345ee20; NDInsight 96da0e39, XSGNI page section 5): those routines carved.
  A row's key (words 3-4) is written once; XSDRN without parameter 2 takes a name away: with no parameter
  at all ndmonlib answers status 6 (XRMMP), with an unknown name status 2 (XRUNN); a defined name still
  stops by name (BUGS M124). Not pinned in sintranx.
  Round 12 (2026-12-13, ndmonlib d758338; NDInsight 2694e1ff; nd-lang
  docs/measurements/xsdrn-take-away-lane2-2026-12-13.md): XSDRN is privileged. Lane 2 answered XRPRV 10
  to a program without XFPRV (XROUT's XFM2P of its port gave T 1) and took the name away after XFPRV
  (T 2). Built: XFPRV keeps the task privileged, XFM2P answers T 2 for its ports, XSDRN answers XRPRV to a
  local sender that is not privileged and takes a defined name away when there is no link, route or
  friend system; with any of those, and from another system, it still stops by name. Remote name keys
  are kept in the row, so taking one away renumbers nothing. Not pinned in sintranx.
- [ ] **F3** XROUT XSCRS as a client without parameter 2 (parameter 3 = 1): stops WP-PRINT-N09 (lane 2, installed, prints
  `SPRINT not started.`), VISI-SERVER-A04/-A05 and OEC-MAIN-A00 (*VISSERVER).
  Repo: ndmonlib. Needs: F2. Lane: XMSG. from: not-implemented-stops.md row 7; nd-lang
  `docs/measurements/reentrant-subsystem-start-2026-12-09.md` section 8; owner's list 2026-12-10.
- [ ] **F4** ndmonlib M85, M86, M69, M70, M89, M68: XFSND to magic number -1 (two answers), XFWRI after a whole
  XFREA (open parts), the 12-byte message read as 0 bytes through 513B (G513C), XROUT after a named port
  closed while its letter was held, 267B TimeOut with an XMSG message for an RT program and No Wait, 267B
  No Wait after the early end. Repo: ndmonlib. Needs: F2. Lane: XMSG. from: ndmonlib M85, M86, M69, M70,
  M89, M68.
- [ ] **F5** The XMSG tool's case of a name for the own system number: LIST-SYSTEMS after a name for the own
  number is accepted on lane 2 (nd-lang measurement xmsg-command-lane2-2026-12-09.md sections 8 and 9);
  make sintranx/ndmonlib give the same. Repo: ndmonlib. Needs: F2. Lane: XMSG. from: owner's list
  2026-12-10; nd-lang commit 25dfd8b5.
- [ ] **F6** XMSG systems and routes set by a start-up file that runs the real XMSG-COMMAND :PROG (an invented
  format only if running the real program is proven impossible); every LIST-SYSTEMS/CONNECT-TO test uses
  a configured root. XMSG-COMMAND refusals and REMOVE-SYSTEM as measured (XRDDF, XRISY). Repo: sintranx,
  ndmonlib. Needs: F2. Lane: XMSG. from: memory "XMSG systems configured"; nd-lang commit 25dfd8b5.
- [ ] **F7** ndmonlib plan-xmsg.md step 10: the XMSG-COMMAND and SINTRAN-SERVICE-PROGRAM functions the
  operator programs need. Repo: ndmonlib. Needs: F6. Lane: XMSG. from: ndmonlib docs/plan-xmsg.md
  section 12.
- [ ] **F8** XMSG library steps 3-5 (move the kernel into a new folder in libxmsg, ndmonlib links it, sintranx
  moves its pins), only after the chat runs end to end on sintranx (M3) and the owner's go. Repo: libxmsg
  (by request to its owner session), ndmonlib, sintranx. Needs: F1, M3. Lane: WIRE, then XMSG.
  from: nd-lang plan-xmsg-library.md sections 4, 6, 8.
- [ ] **F9** XMSG library steps 6-7 and open questions: nd-lang's host message server moves onto the kernel
  layer (Q3 decided); Q4 (TADADM and COSMOS servers stay in ndmonlib or move) and Q5 (nd500x's NDIX
  stand-in) and Q6 (RetroCore Ethernet card, parked) go to the owner. Repo: nd-lang, nd500x. Needs: F8.
  Lane: XMSG. from: nd-lang plan-xmsg-library.md section 8.
- [ ] **F10** A MON call that waits gives the kernel thread back and is resumed when its key or message comes
  (the XFWTF wait through the central thread, ndmonlib plan-xmsg step 4); check it is complete for XMSG
  waits. Repo: sintranx, ndmonlib. Needs: F2. Lane: XMSG. from: PLAN 2026-12-09 "Kernel";
  ndmonlib plan-xmsg.md step 4.
- [X] **F11** A remote LIST-FILES or COPY-FILE held the kernel thread until the other system answered (up to
  10 minutes), so every other terminal and program waited (nd-lang docs/analysis-cosmos-xmsg-placement.md,
  owner's Option 3 step 1). The COSMOS client becomes a job the kernel steps after each call; the terminal
  waits on its own thread; the hooks (link, time, wake, link still up) go through ndmonlib's
  MonFaClientHost; shell mode stops a remote name with a plain text. Repo: ndmonlib, sintranx. Needs: -.
  Lane: XMSG. from: owner 2026-12-11; ndmonlib BUGS M119; BUGS S77.
  Done: ndmonlib 73e3517, 62bed0d (test_fa_client quiet_server); nd500x de22c09, nd100x 6f19573; sintranx
  net/xlink.c, run.c sx_session_line_remote_wait, kernel news; test fa_link_app (SXA frozen, a second
  terminal answered while a remote LIST-FILES waits).

## Phase G - CONNECT-TO and the COSMOS file server against real SINTRAN

Goal: sintranx and a real SINTRAN on nd100x talk CONNECT-TO and COSMOS file access both ways, before
RetroServer. Partner: a private copy of the D100 machine (sintranx port block 20300), never the owner's own.
Needs: F2, F6.

- [X] **G1** A message to a closed port ends the whole link; real SINTRAN answers XEIMA. Needs a libxmsg change
  (requested from its owner session 2026-12-09). Repo: libxmsg, ndmonlib. Needs: -. Lane: WIRE.
  from: PLAN 2026-12-09 phase 2; ndmonlib M79 item 6.
  Done: libxmsg 0755090 (data for a closed port gets a 14-byte XEIMA error frame, no ACK) is in the libxmsg
  pin 6c47e5a that sintranx's ndmonlib pin 7893e63 carries; ndmonlib turns reject_closed_ports on
  (mon_xmsg_net.c on_port_open), test xmsg_net test_closed_port (the D100 FD poll to a dead TAD port: refused,
  the link goes on). Retested 2026-12-11 as unit tests only; not rerun against a D100 copy.
- [_] **G2** Link faults from the RetroServer run: a dropped TCP connection ends the listener for good; both
  sides answer the idle link poll forever. Repo: libxmsg, sintranx (wiring). Needs: G1. Lane: WIRE.
  from: PLAN 2026-12-09 phase 2; nd-lang measurements/retroserver-sintranx-2026-12-08.md.
  Round 5 (2026-12-11): needs ndmonlib/libxmsg first. In the ndmonlib pin 5fb0a89, mon_xmsg_net.h has
  mon_xmsg_net_link_add and _link_ready and nothing for a line that is lost or comes back, and what SINTRAN does
  when its line drops is not measured; so net/xlink.c poll_call still stops by name on a closed TCP line. To do:
  measure the drop on lane 2, an ndmonlib entry for it, then the sintranx wiring (listen again).
  Round 6 (2026-12-12): measured, idle link only (nd-lang c14e1411, docs/measurements/
  xmsg-link-drop-idle-lane2-2026-12-12.md): an idle lane-2 link sends no frame at all, and a 258 s TCP cut
  and return gave no frame and no console line on either system. Next: a message sent during the cut, and
  one after the line is back (script tools/image/lane2-drop.sh), before the ndmonlib entry is built.
  Round 7 (2026-12-12): not measured yet. Two runs of lane2-drop.sh MSG=1 sent no message: the script's
  LIST-SYSTEMS left the console at X-C: (fixed in nd-lang d8547480: RETURN to both questions), and the
  pack has no CONNECT-TO (`NO SUCH FILE NAME`): the script must put COS-CONN-TO-E02:PROG on both packs and
  run TADADM, as lane2-two-tadadm.sh does. Then the measurement, then the ndmonlib entry.
  Round 10 (2026-12-12): not reached in the CORE lane's 150 minutes (S79 and the G14 plan took them). Still to
  do: our SABM time against lane 2's ~1 s, and what prints `** XROUT: Link restarted, LUN 1360B **`.
  Round 8 (2026-12-12): measured and the ndmonlib entry built. nd-lang a5e0cdb5,
  docs/measurements/xmsg-link-drop-lane2-2026-12-12.md: during the cut CONNECT-TO gave "UNSUCCESSFUL
  CONNECT: Remote system LANEB not available"; when the line came back both systems sent SABM by
  themselves (1.0 s and 1.1 s after the TCP connection), no START-LINK, "XROUT: Link restarted" on both
  consoles; a CONNECT-TO after the return went through. ndmonlib d415938: mon_xmsg_net_link_lost(n, lu)
  and mon_xmsg_net_link_back(n, lu, now_ms) (test test_xmsg_net test_line_cut_and_back); pinned in
  nd500x 8adf001, nd100x 9c2edba (ndmonlib e446e5f). Left: the sintranx wiring in net/xlink.c (on a closed
  TCP line call link_lost instead of stopping, listen or connect again, call link_back when it is up),
  and the sintranx ndmonlib pin.
  Round 9 (2026-12-12): wired. Pins ndmonlib e446e5f, nd100x 9c2edba. net/xlink.c: a TCP line that closes
  after the link started calls mon_xmsg_net_link_lost (no stop); the listening side accepts again and the
  dialling side dials again every 500 ms; the new connection calls mon_xmsg_net_link_back. New test
  tests/test_link_cut_app.py (ctest link_cut_app, two sintranx through the test's own relay): during the
  cut CONNECT-TO at C-T: prints CR LF CR LF `UNSUCCESSFUL CONNECT:`, `Remote system SXB not available`,
  `C-T:`; after the return a CONNECT-TO from the other side goes through. It failed first (the link
  stopped: `a lost line is not measured`). link_app, fa_link_app, connect_to_app pass. Left: the
  `** XROUT: Link restarted, LUN 1360B **` console line (what makes it is not known from the run); the SABM
  about 1 s after the TCP connection (link_back's moment against lane 2's is not compared); the
  RetroServer faults this todo started from (the idle link poll) not run again.
  Round 12 (2026-12-13), read, not changed: (1) the console line is XROUT's own text. The XROUT programs on
  the B1 root hold it next to its pair: `* XROUT: Link stopped, LUN '` / `** XROUT: Link restarted, LUN '`
  (XMSG-XROUT-K, -L03, XMSG-XROU-NX/CX-J00 and -L03, XMSG-XR-S-NX/CX-J00 .BPUN; the L03 ones end ` **`).
  Which XROUT path prints it is not read (needs the disassembly). Nothing in ndmonlib or libxmsg prints it.
  (2) our SABM: net/xlink.c calls mon_xmsg_net_link_back as soon as the new TCP connection is there, and
  that calls xmsg_node_link_start, which queues SABM (lapb_connect) and sends it at once (node_pump). So
  sintranx sends SABM about 0 s after the connection, lane 2 1.0 s and 1.1 s. What makes SINTRAN wait 1 s
  is not read; not changed, so no wait is made up.
  Round 10 XMSG (2026-12-12/13, ndmonlib): a letter on the line when it is cut goes back to its sender with
  XERNA (-25) 25 s after it was sent and is not sent again (ndmonlib 1b35c19, b643dd7; nd-lang
  docs/measurements/xmsg-link-cut-with-letter-lane2-2026-12-12.md). A line back before that letter is
  returned: SINTRAN sends the same bytes again 19.9 s after the first send and prints no error (boot R);
  ndmonlib f509595 keeps that a stop by name, as libxmsg drops its resend queue at the cut. Two letters at
  the cut (nd-lang 60a39bc5, boot S): both resent every 19.9 s, same order, same bytes; waits for the
  libxmsg resend list. Reachability (nd-lang 8ba93e4a, xmsg-innak-lane2-2026-12-12.md): 20 requests 19h in
  six boots all got 13h, no INNAK seen, nothing built.
  Round 11 XMSG (2026-12-13, ndmonlib 5648d75), the resend timer on a line that stays up: a letter without
  its acknowledgement is sent again 19.9 s after its last copy, the same bytes at the same Flags1, first send
  plus 3 resends; 19.9 s after the last it goes back to its port as XMTRE with XERNA, nothing on the wire,
  and the next letter to that system begins with a 19h again. The other side's 19h while a letter waits
  gives it back at once the same way. The letters of a cut line given back go on the same timer (boots R
  and S). Still stops by name: a give-up while other letters wait, a cut-back letter to its last resend or
  meeting a 19h, a forwarded letter, the line back 19.9 s or more after a letter (nd-lang
  docs/measurements/xmsg-repeat-resend-2026-12-07.md sections 3 and 4). Not pinned in sintranx.
  Round 12 XMSG (2026-12-13, ndmonlib 7e7eaa5, 2e0fead; nd-lang
  docs/measurements/xsdrn-take-away-lane2-2026-12-13.md sections 5 and 6): two letters resent together are
  both given back XERNA at their end and on the other side's 19h; a letter of a cut line given back ends
  the same way after its last resend and on a 19h. Built. Still stops by name: a give-up while another
  letter is on an earlier copy, a forwarded letter. Not pinned in sintranx.
  Round 13 XMSG (2026-12-13, ndmonlib 3ffe40f; nd-lang xsdrn-take-away-lane2-2026-12-13.md section 7,
  runs E2 and F2): the line back after a cut letter's resend time, before its 25 s return, gives the
  letter back XERNA as the line returns, never resent; the 25 s return measured at 24.87-24.97 s. Built.
  More than one such letter stops by name. Not pinned in sintranx.
  Round 13 (2026-12-13), core lane, not finished. In XMSG-XROUT-L03.BPUN (NDInsight XMSG
  DOC/COSMOS-RE/ENNS0-Startup-RE-2026-07-23/xmsg-L-binaries; one block, load address 0, 116007B words
  from byte 435), the two texts are at word 13166B (`Link stopped`) and 13205B (`Link restarted`). One word
  holds each address: 13447B and 13430B. The words around them do not decode as ND-100 code (nd100-dis);
  how this BPUN is laid out (where its code starts, whether it is relocated when RT-LOADER puts it on
  segment 34) is not established, so the path that prints the text is not found. The 1.0-1.1 s before
  SINTRAN's SABM is not read either: the only SABM names found are XSABM=77 in the L07 XMSG symbol list
  and "MAX. NUMBER OF SABM'S" in PH-P2-CONFG-TAB.NPL 036455B. Nothing built; no wait made up.
  Round 14 (2026-12-13), core lane, the BPUN decoded, the 1 s not found. The file: a text bootstrap
  (`160616/` and its words, then `160616!`), the binary block after the `!` (byte 430): address 0, count
  116007B words, checksum 000540B (equal to the sum of the words), action 0. Round 13's "not code" came
  from nd100-dis reading the words little-endian; byte-swapped first, they decode. The path: the routine
  at 13231B (enters with COPY SL DA) prints the line: 13304B LDA (13430B) = 13205B (the text, which starts
  with BEL), JPL I (13431B) = 13710B, then the LUN through (13432B) = 21513B and the tail (13433B) =
  13225B; 13376B loads 13447B = 13166B for `Link stopped` on its other branch. It is called from 4753B
  (JPL I through 5016B = 13231B) inside a loop from 4725B over the link table (X from (,B -166) word
  42), which calls it for an entry whose word 1 has bit 15 set and word 2 is 0. Who calls the loop at
  4725B, and so where the 1.0-1.1 s before SABM comes from, is not read; nothing built, no wait made up.
  Tools used: scratch Python decoders, nd100-dis on a byte-swapped copy.
  Round 15 (2026-12-13), core lane, the caller found, the 1 s not. XMSG-XROUT-L03.BPUN read big-endian from
  the byte after the `!` (address 0, 116007B words, checksum 540B equal to the sum): 4725B is a routine
  (COPY 0 DA; a second entry at 4727B with A = 1; return word 4724B). One word holds 4725B: 4703B, in an
  address table 4677B..4720B. 4574B `JPL I (4703B)` calls it, in XROUT's loop 4534B..4575B: 4543B..4566B
  go over the link table (from (,B -166) word 42, 76B words a step, to the end in word 43); for an entry with
  word 1 bit 15 set they clear bit 2 of word 1, put 5 in word 2 and call (4701B) = 137273B (outside this
  program: another segment, not read); if one was found, 4571B..4573B `LDA (4702B)` = 4471B, `MON 104`
  (HOLD) with the list 4471B: (4666B) = 10B units of type (4667B) = 1, so 8/50 s = 160 ms; then 4574B calls
  the 4725B loop, which prints `Link restarted` for an entry whose word 2 is back at 0. So 160 ms is one turn
  of the loop; how many turns make the 1.0-1.1 s, and who sends SABM (137273B?), is not read. Not built:
  the 1 s seen on lane 2 has no mechanism found yet, and lane 2 is itself an emulator, so a fixed wait would
  copy an answer, not SINTRAN's way. Tools: scratch Python, nd100-dis on a byte-swapped copy (deleted).
- [ ] **G3** COSMOS file server and client against real SINTRAN on nd100x, HDLC then Ethernet, both
  directions. Repo: sintranx, ndmonlib. Needs: G1. Lane: XMSG. from: PLAN 2026-12-09 phase 2; memory
  "Real SINTRAN partner before RetroServer".
- [_] **G4** The built-in file server (service FASERV): the cases it stops by name (S64: such a stop stops the
  whole server and the Services tool still says running; ndmonlib M90); then switch to the real
  FSART/COS-FA-SERV as the other choice. Repo: ndmonlib, sintranx. Needs: G3. Lane: XMSG.
  from: BUGS S64; ndmonlib M90; memory "TADADM + COSMOS server goals".
  Done: the sintranx half of S64. services.h sx_services_ended (a running service that ended by itself:
  stopped, the text kept, "ended: text" in the list, start again works); cosmos/fa.c calls it when
  mon_fa_service_run stops the server by name. Tests unit services service_ended, unit fa
  fa_stop_by_name_shows_stopped (failed without the fa.c call). Left: the cases themselves are ndmonlib's
  (mon_fa_service.c: a message of another type on the named or a session port, a session message from
  another port, XROUT's XSNAM status; cases inside one conversation already end that conversation only),
  each to be measured on real SINTRAN first; and the switch to the real FSART/COS-FA-SERV.
- [ ] **G5** The COSMOS client: COPY-FILE/LIST-FILES naming a remote system (ndmonlib M91: FILE-STATISTICS and
  the rest stop by name), remote names in the other file commands (cosmos-coverage item 2, RF6-RF15,
  RF17-RF19, not-implemented-stops C6), RF20 (a remote name in a MON call from a program), password,
  FLOPPY-USER and project password in names (item 6, RF2), `.NAME` default system (RF3). Repo: ndmonlib.
  Needs: G3. Lane: XMSG. from: ndmonlib M91; nd-lang cosmos-coverage.md items 2, 6; not-implemented C6.
  Round 5 (2026-12-11): no sintranx part; all in ndmonlib (mon_fa_client).
- [ ] **G6** The FILE-TRANSFER program (ND's own, or ours on libxmsg's file client) and COSMOS spooling
  (FT1-FT13, SP1-SP5): nothing on the C side yet; try the ND programs (TRANSFER-FILE, COS-SPOOL-SERVIC)
  under sintranx first. Repo: sintranx, ndmonlib. Needs: G3. Lane: XMSG. from: cosmos-coverage.md item 7;
  PLAN 2026-12-09 phase 2.
- [_] **G7** The CR LF after a command typed at `C-T:` (SINTRAN's own line reader reads the line while the
  program waits in 1B): ndmonlib c6f205f built MONED for device 0 from the lane-2 trace; check whether it
  closes this item and delete it in cosmos-coverage.md if so, else find the call. Repo: ndmonlib. Needs: C1. Lane: TERM. from: cosmos-coverage.md
  "Next" and item 1.
- [X] **G8** What SINTRAN prints with the file-access segments loaded (unknown system, wrong password, no
  access; RF2, RF22): needs a pack with COSMOS file access loaded, or the two-machine lane-2 set-up.
  Repo: nd-lang (measurement). Needs: -. Lane: MEAS. from: cosmos-coverage.md item 5.
  Done: measured on a private D100 copy in nd-lang 3c3cc670 (`docs/measurements/cosmos-file-access-errors-d100-copy-2026-12-10.md`); the build is G13.
- [ ] **G13** The COSMOS client's error texts, as measured on a private D100 copy (SINTRAN K) in nd-lang
  docs/measurements/cosmos-file-access-errors-d100-copy-2026-12-10.md: an unknown system prints CR LF CR LF
  `UNKNOWN REMOTE SYSTEM NAME` CR LF then `@`; a wrong password `WRONG PASSWORD`; an unknown remote user
  `NO SUCH USER NAME IN MAIN DIRECTORY`; no access: CR LF CR LF, the remote file name in double quotes, CR LF,
  `NOT READ ACCESS`. Not measured on lane 2 (L): its segment 22 is empty and a booted SMD0.IMG copy said
  `FILE-ACCESS REENTRANT SEGMENTS NOT LOADED` even after its COS-FAU mode file (what is checked: not known).
  Repo: ndmonlib (fa client texts), sintranx (tests). Needs: G5. Lane: XMSG. from: that measurement, nd-lang
  3c3cc670.
  Round 5 (2026-12-11): the texts are ndmonlib's fa client; sintranx tests follow once they are built.
  Round 6 (2026-12-12): unknown system done for LIST-FILES (ndmonlib fdf018d): net/xlink.c fa_reach answers
  -2 for a name not in XROUT's remote table (sx_xlink_remote_known); test fa_link_app `li-fi nosuch(sys).`
  ends with UNKNOWN REMOTE SYSTEM NAME and @. Left: wrong password, unknown remote user, no access
  (ndmonlib), COPY-FILE to an unknown system (stops by name in ndmonlib, not measured).
  Round 6 (2026-12-12): ndmonlib fdf018d built the unknown system: MonFaClientHost.reach answers -2 for a
  name not in the routing table, and LIST-FILES prints CR LF CR LF UNKNOWN REMOTE SYSTEM NAME CR LF
  (test_fa_client unknown_system). Left: net/xlink.c's reach to answer -2 for such a name (today -1, a
  stop by name); WRONG PASSWORD, NO SUCH USER NAME IN MAIN DIRECTORY and the quoted name + NOT READ
  ACCESS: which SINTRAN error number the remote server sends for each is not in the measurement, so
  they still stop by name until a capture of those replies is read.
- [_] **G9** Not tested although the ND program does it under sintranx: CT8 timeouts and texts, CT14, CT15,
  CT16, CT18, CT2 by number and with no name. Repo: sintranx (tests). Needs: G3. Lane: SX.
  from: cosmos-coverage.md item 9.
  Round 5 (2026-12-11): CT8 test written (tests/test_connect_to_app.py with "timeout": the six lines lane 2
  printed after the idle minute), not added to ctest: COS-CONN-TO-E02 now stops at once on this build,
  also in the existing connect_to_app (BUGS S80), so neither the old nor the new test can pass. Next: S80.
  Round 7 (2026-12-12): S80 built in ndmonlib: 306B on a terminal other than 1 as measured on lane 2 (nd-lang
  probe GTMOB: T 1 is the own terminal, another terminal gives its mode; ndmonlib b29d215, BUGS M122; nd500x
  ef7dc63, nd100x 6e7846b). The sintranx pin was not moved.
  Then 260B and 313B on such a terminal, the same answers as terminal 1 on lane 2 (probes USCNA, IBSTA; ndmonlib
  72a59e7, BUGS M123). The OPERATOR command through 70B is the last terminal-1-only stop.
  Done (round 6, pins nd100x fa20d13 / ndmonlib 8b5d706): CT8 in ctest as connect_timeout_app (passes: the
  six lines after the idle minute); connect_to_app and connect_to_commands_app pass again (S80 fixed); all three
  run in `make test` where src/local.mk names SX_COS_CONN_TO_PROG. Left: CT14, CT15, CT16, CT18, CT2.
  Round 7 (2026-12-12): not started - no lane-2 measurement of these exists to test against. Searched nd-lang
  docs/measurements (cosmos-user-commands, cosmos-ct-echo-xfm2p, connect-to-*): only CT9's HELP text is
  measured; the SYSTEM MALFUNCTION text in cosmos-ct-echo-xfm2p section 2 was sintranx's own, which lane 2 does
  not print. Next: lane MEAS runs COS-CONN-TO-E02 on lane 2 for SERVICE-PROGRAM, CHANGE-LOCAL-CHARACTER (CT14),
  SCRIPT (CT15), a second CONNECT-TO while connected and from a batch job (CT16), a malfunction (CT18), and
  CONNECT-TO by system number and with no name (CT2); then the tests here.
  Done 2026-12-12 (round 8), against nd-lang docs/measurements/connect-to-g9-lane2-2026-12-12.md, in
  tests/test_connect_to_commands_app.py (passes for these): CT2 `COS-CONN-TO-E02 100` gives `UNSUCCESSFUL
  CONNECT:` / `Unknown remote system name 100` and C-T:; CONNECT-TO with an empty SYSTEM NAME: connects to
  the own system (`(REMOTE AND LOCAL SYSTEMS ARE THE SAME)`). CT14 SERVICE-PROGRAM: `CT-SERV: `, HELP asks
  `COMMAND: ` and prints CHANGE-LOCAL-CHARACTER's line, CHANGE-LOCAL-CHARACTER 0 prints nothing, EXIT back to
  C-T:. CT15 SCRIPT at CT-SERV: is `Illegal command`. CT17 with no link: LANEB 200 named with the real
  XMSG-COMMAND and no link started gives `UNSUCCESSFUL CONNECT:` / `Remote system LANEB not available`, as lane
  2 (nd-lang xmsg-command-lane2-2026-12-09.md section 5; ndmonlib answers XRNRO). The same text during a CUT
  of a running link is NOT VALIDATED (one lane2-drop.sh run, not written up; the page
  xmsg-link-drop-idle-lane2-2026-12-12.md says a message during a cut is not measured) - left open.
  Left: CT16 fails in the test: inside the connection sintranx prints `programs on a TAD are not built`
  instead of `TERMINAL ACCESS DENIED:` (BUGS S84; src/tad); CT16 from a batch job and CT18 not measured.
  Round 9 (2026-12-12): CT16's text is in COS-CONN-TO-E02:PROG's own data, so it comes from the program
  running on the TAD; programs on a TAD are not built (the four parts needed are in BUGS S84). The test
  still fails on CT16.
- [ ] **G10** TADADM's FD poll: 57.00-57.07 s here, 57.10-57.20 s on lane 2 (S63); the poll FD to a partner on
  this system is not built (which TADs the walk takes, 110006B, not read; ndmonlib M79). Repo: ndmonlib,
  sintranx. Needs: F2. Lane: XMSG. from: BUGS S63; PLAN 2026-12-09 phase 2.
- [_] **G11** XMSG to another system, measured (nd-lang `docs/measurements/xmsg-role-frame-flags-lane2-2026-12-10.md`):
  build in ndmonlib (lane XMSG): role = 40h while the sender's XFPRV is in force (A -1 sets, A 0 clears) + 10h
  for T bit 13 without XFROU + 04h XFSEC + 80h XFSEC without XFWTF (+08h XFBNC, 20h XFFWD as before); frame
  flags 04h (86h) when the message sent is one this system received, 82h for an XFGET buffer; TADADM's FCh
  (sent by the TADADM command while a TAD is logged in) from a 72-byte XFGET (XMCSM 0048h), role 14h -
  CONNECT-TO writes its 67-byte 28h record into that FCh itself, which is the -21 sintranx met with 6 bytes;
  a received message from another system has the sender's XMCSM as its buffer (6 bytes: 6 written, 8 refused
  with -21). Still to MEASURE (lane MEAS): frame flag 10h (92h/96h; GUESS, NOT VALIDATED: kept from the
  received message when sent back with A -1 D -1); XFPRV with XFBNC/XFFWD.
  Repo: ndmonlib (build), nd-lang (measurement). Needs: -. Lane: XMSG (build), MEAS (rest).
  from: PLAN 2026-12-09 phase 2; ndmonlib M79.
- [ ] **G12** For RetroIO (sent to its session, not edited here): FA rename, expand, create-new-version,
  set-temporary (RF8-RF10, RF12); FileEntryDisconnect and DeviceFunction refused; no TAD idle timeout;
  no FLOPPY-USER fallback; no XFTRA/XFTRAD/COSPO server. Repo: RetroIO (request). Needs: -. Lane: -.
  from: cosmos-coverage.md item 8.
- [X] **G14** Programs run on a TAD (inside a CONNECT-TO connection): the runner runs a program in the TAD's
  own session with the link's console and the TAD's number, on a thread of its own per TAD; ndmonlib's TAD
  console gets the input waits; ESCAPE from the other system reaches the program. Closes BUGS S84 (CT16:
  COS-CONN-TO-E02's own `TERMINAL ACCESS DENIED:` text). Repo: sintranx (src/tad, src/run), ndmonlib
  (src/tadadm). Needs: -. Lane: SX. from: BUGS S84 round 9; G9.
  Steps (round 10, 2026-12-12; each step gets its own test):
  1. [X] ndmonlib: the TAD console (src/tadadm/mon_tad_driver.c, `l->console`) gets wait_for_input and
     wait_for_input_until, woken when the partner's bytes come in on the link. Lane XMSG; asked 2026-12-12,
     assigned 2026-12-12 by the coordinator to the XMSG lane, after its current push.
     Done: ndmonlib ffe563f (XMSG lane), pinned in sintranx d664969.
  2. [X] sintranx src/run: a runner call that runs a program in a session the runner did not make (the TAD's
     MonSession, its console the link's ConsoleIO, the TAD's terminal number), next to sx_session_create.
     Done: sx_session_create_tad (run.h). SxSession.mon is now a pointer (&own, or the TAD's); the three
     places that found an SxSession from a MonSession by its offset now go through own_session (the
     session's own console), so a TAD's session on ndmonlib's list is never taken for an SxSession: its
     terminal-output bytes are dropped, sx_session_note_p keeps no P for it and the slicer reports it as
     IO-WAIT (what a TAD's program does is not followed by the slicer: open).
  3. [X] sintranx src/tad: one program thread per TAD, so a running program never holds tad.c's own thread
     (the line of every other TAD goes on); the "programs on a TAD are not built" refusal in tad.c goes.
     Done: MON_COMMAND_NO_SUCH keeps the line; tad.c's own thread starts prog_thread for that TAD, which
     runs sx_session_program and sx_run_program, prints what the shell prints after a run (program_said),
     then the prompt. A partner line while the program runs is left to the program (ndmonlib's TAD
     console). DISCONNECTED and sx_tad_destroy stop and join the thread. Test unit_tad
     tad_connect_to_session: TADHI.BPUN typed on the TAD prints OK and the prompt follows (failed first
     with the refusal back in).
  4. [X] ESCAPE from the other system (MON_TAD_EV_ESCAPE_PROGRAM) stops the program on that TAD.
     Done: handle() calls sx_session_abort on the TAD's runner session; prog_thread prints CR LF and the
     prompt, as nd-lang docs/measurements/tad-driver-wire-2026-12-07.md section 4 measured (no user-break
     text). Test: TADLOOP.BPUN (JMP *) on the TAD, 7ESCA: 7ESRS, 7RESE, 7RECO, then R@ (failed first
     without the abort). ndmonlib 8612bb5 (XMSG lane) ends a TAD console read at the ESCAPE: not pinned
     in this round. Found on the way, not solved: a program that writes in a loop on a TAD sent no letter
     in 20 s (ndmonlib's TAD console sends text at a flush or a read only; what SINTRAN sends for a
     running program's text is not measured).
     Round 11 (2026-12-13, ndmonlib 922392f), measured on lane 2 (nd-lang
     docs/measurements/tad-output-loop-lane2-2026-12-13.md): SINTRAN sends a running program's text in a
     letter when it is full at 7FBSI, 264 bytes, or when its 7BDAT is full at FFh (261 bytes), 1.6-1.9 s
     apart; at an ESCAPE the text not sent yet goes with 7RESE at the end of its letter, after the 7ESRS.
     Built in ndmonlib's TAD driver (test tad_driver). Not pinned in sintranx.
  5. [X] The check: tests/test_connect_to_commands_app.py CT16 passes when the real COS-CONN-TO-E02 runs on the
     TAD and prints its own `TERMINAL ACCESS DENIED:` text.
     Done: ctest connect_to_commands_app passes with SX_COS_CONN_TO_PROG set (CT16 included), and
     connect_to_app, link_app, fa_link_app, link_cut_app pass; ctest unit_* 38 of 38.
  Order: 1 and 2 can go in parallel; 3 needs 2; a program that reads its terminal needs 1; 5 needs 2 and 3.
  Round 12 (2026-12-13), the two leftovers of step 2 fixed: (a) while a program runs on a TAD, the TAD's
  console is the runner session's io over the link's console (src/run tad_hook_call; put back at the
  program's end and, before ndmonlib closes the link, at the disconnect: sx_session_tad_release), so the
  slicer finds the session (any_session): a running ND-100 program is READY on the CPU with its P, a read of
  its terminal is IO-WAIT, the @ prompt IO-WAIT. (b) bytes another terminal writes to a TAD's terminal
  (sx_runner_terminal_output) go to the TAD's console instead of being dropped; they leave with the TAD's
  next letter, as a running program's own text does (when SINTRAN sends them is not measured). unit_tad:
  the slicer check on TADLOOP and the QZ7 check both failed with the fix disabled, pass with it; memcheck
  passes.
  Round 13 (2026-12-13), BUGS S86 fixed: the link could end between the hook of a program's session
  (tad_hook_call, kernel thread) and the TAD's record of it (u->prog_s, set afterwards on the host's
  thread), so the disconnect found no session to release and the session kept the closed link. Now
  sx_session_create_tad takes the record and sets it inside the hook's kernel call. A second fault behind
  it: the program's end then asked TADADM for a prompt on a TAD with no session, and TADADM stopped by
  name; prog_end_call now gives nothing once the connection has ended (TadUser.gone, set at
  DISCONNECTED). Test unit tad_link_end_at_program_start: the disconnect is sent from a test hook
  (sx_tad_set_prog_start_hook) at that moment, no sleep; it failed before both fixes ("the session still
  holds the link", then "a prompt on a TAD with no session") and passes with them.

## Phase H - Monitor calls that stop real programs

Goal: every "stops by name" in nd-lang `docs/not-implemented-stops.md` built from a lane-2 measurement,
ranked by programs stopped. Each row deleted there when built.
Needs: A1. Rows that need terminals, XMSG or RT name it.

- [_] **H1** MON 205B from an ND-100 program (DEBUGGER): measured on lane 2 (P+1 for one word list, OUTSIDE
  SEGMENT BOUNDS page 100 for A 0 and A 1), but what decides between them was not found; read the resident
  parameter routine at 374B (commoncode 000374B-000417B, TRR PCR) behind DEBUG 105075B, then build. 331B is
  built for a background program of SYSTEM (ndmonlib cd3e596); an RT program and other users stop by name.
  Both in ndmonlib M113; nd-lang docs/measurements/moncall-331b-205b-nd100-2026-12-10.md. Also from row 20:
  274B with a directory part (DOC-IN-S5-C05 stops at 237B on a name with a directory part).
  Repo: ndmonlib. Needs: A1. Lane: MON. from: not-implemented-stops.md "Next", row 20; owner's list 2026-12-10;
  ndmonlib M113.
- [X] **H2** 220B DirectOpen by SYSTEM or RT on another user's file (11 programs). Repo: ndmonlib. Needs: A1.
  Lane: MON. from: not-implemented-stops.md row 4.
  Done: ndmonlib 2d17aec, 7a90165; nd-lang 3a2855e (measurements moncall-220b-*).
- [_] **H3** MON 60B and 347B with no ND-100 form (8 + 5 programs); 60B is the ND-500 link (see Q1); 347B has
  no contract in the manual, the NPL sources or the carve (ndmonlib M104). Left: those two, and running the 9
  programs of 217B, 67B, 325B and 315B again once sintranx's ndmonlib pin is past cec4400.
  Repo: ndmonlib (YAML calling.nd100 in both copies). Needs: A1. Lane: MON.
  from: not-implemented-stops.md rows 5, 9, 17; ndmonlib M104, M115, M116.
  Done: the ND-100 forms of 217B, 67B and 325B (probe MONLA; ndmonlib 293b162, 7e2210d, 0c08413; NDInsight
  f3fa46d, 12af728, 1bc82d4; nd-lang 4aa3cc0, a8d4b43; M115) and of 315B (probes MONLB, MONLC; ndmonlib
  cec4400, NDInsight 08d0213, nd-lang 16f9c68; M116); unmeasured cases stop by name.
- [_] **H4** 343B function 2B index 22B (a live count; 5 S3-CONFIG programs) and ndmonlib M67 (343B on the
  ND-100 only reads subindex 0 by SYSTEM); S48 follow-up so S3-CONFIG gets back on the screenshots page.
  Left: function 5 of 20B and 21B (free RT programs and segments), writes that change the save area, the
  elements of 36B, 37B and 41B, and running the 5 programs again once sintranx's ndmonlib pin is past 7893e63.
  Repo: ndmonlib. Needs: A1. Lane: MON. from: not-implemented-stops.md row 10; ndmonlib M67; BUGS S48.
  Done: 22B (TERCNT) in ndmonlib b72d92b; functions 0, 3 (above the maximum), 6 (subindex 0) and 7, other
  users, and subindexes with the descriptor entries in ndmonlib 7893e63 (probes MONMA, MONMB, MONMD; NDInsight
  315458d; nd-lang 9cd7f28, docs/measurements/moncall-151b-122b-343b-nd100-2026-12-11.md).
  Run again 2026-12-11 in a test sintranx from master (pin 7893e63): S3-CONFIG, S3-CONFIGURATION,
  S3-CONFIG-C00, S3-CONFIG-D00 now stop at 343B function 6B, index 42B, subindex 1B (H18); S3CFG-COPY is not
  in the B1 root (NO SUCH FILE NAME).
- [X] **H5** MON 151B: the work part `mon_work_151B` (7 programs, X25 and BACKUP-SERV). Repo: ndmonlib.
  Needs: A1. Lane: MON. from: not-implemented-stops.md row 11.
  Done: built as measured with probe MONMC in ndmonlib 7893e63 (M117; NDInsight 315458d; nd-lang 9cd7f28);
  lane 2's own RT programs (DUMMY, DMASRV) are not programs of this system and give 177777B.
- [_] **H6** 122B ReserveResource from an ND-100 program: this device, part or wait flag (5 programs);
  ndmonlib M2 above the measured device lists. Repo: ndmonlib. Needs: A1. Lane: MON.
  from: not-implemented-stops.md row 12; ndmonlib M2.
  Left: wait flag 0 on other devices; why the ND-100 program got 177777B where the ND-500 sweep reserved.
  Done: 377B and 310B input part, wait flag 0, give 177777B as measured (probe MONMC; ndmonlib 7893e63);
  SERVER-ADM now ends with ERROR 24 PRIVILEGED INSTRUCTION, SINTRAN's own answer.
  Run again 2026-12-11 in a test sintranx from master (pin 7893e63): BACKUP-SERV-I02 and -I05 end by
  themselves (`(050011) Illegal execution mode`, then `Stopping`), PICDISP-07 ends with no output; SERVER-ADM
  and P-BACKUP-SERV-I print `WARNING; NO SUCH PAGE IN DATA BANK, PROGRAM STARTS AS 1-BANK` and then make no
  monitor call for 90 s (H19), with the B1 binary of 2026-12-10 too. No ERROR 24 was seen from SERVER-ADM
  in the app. H5's programs: X25-PTEST-C00, X25-LTEST-C00 and X25-COMMAND-C00 end with their own texts (no
  test processes, X25SUPV not present, `Program aborted`), X25-CLEAR-C00 with no output, XMSG-FIDO-L03
  with `Get_Dummy_RTD, position: 0, error # -1` and `XMFIDO:  ABORTS, cannot initialize.`, BACKUP-SERV-H01
  and -H04 with `DMA-SERVER RT names not found`; none stops. Whether lane 2 prints the same was not
  compared.
  Run again 2026-12-11 after H19 mended the B1 root's damaged files: SERVER-ADM stops at 122B from P=000423
  with A=000327 D=000045 T=000200 (`this device, part or wait flag was not measured`) - the part left here.
- [X] **H18** 343B function 6B, index 42B, subindex 1B from an ND-100 program (S3-CONFIG, S3-CONFIGURATION,
  S3-CONFIG-C00, S3-CONFIG-D00; at P=043426, 027371, 040343): stops with "the special function was not
  measured". Measure on lane 2, build in ndmonlib, run the four again. Repo: ndmonlib. Needs: A1. Lane: MON.
  from: H4 rerun 2026-12-11.
  Part done 2026-12-11: measured on lane 2 (nd-lang probes MONMT, MONMU,
  docs/measurements/moncall-343b-f6-hdlc-nd100-2026-12-11.md): as SYSTEM the skip return with the logical
  device number (1360B for subindex 1; 1360B-1372B for 1-6, 700B-712B for 7-14B), A D T X as loaded, 15B
  3201B; user RT 25B for 1-15B. Built in ndmonlib 3a4d584 (NDInsight 6de4f7cf, nd500x b6391e1, nd100x
  ad0a1ad). Left: run the four programs again; the sintranx pin was not moved.
  Done 2026-12-11: run again with nd100x --shell on a copy of the B1 root, the four stopped next at 343B function
  2 of 42B subindex 14B, then at function 6 of 47B subindex 1; both measured on lane 2 (nd-lang probes MONMV,
  MONMW, same measurement file) and built in ndmonlib 8ce02eb and eaf736b (NDInsight 8ceb119b, 30f7ce50; nd500x
  3fa856e, nd100x aa62fb0). Now all four draw their first screen and stop at 336B function 303B with device
  2206B (C8, ndmonlib M66). The sintranx pin was not moved.
- [X] **H19** SERVER-ADM and P-BACKUP-SERV-I: after the 1-BANK warning no monitor call comes (90 s, MON-LOG
  empty, the ND-100 program's task still running). Find where the program runs (P, the loop) and what
  lane 2 does with the same file. Repo: sintranx, nd100x. Needs: -. Lane: SX. from: H6 rerun 2026-12-11.
  Done 2026-12-11: the B1 root's files were damaged, not sintranx. 36 of the 39 programs in
  ~/sintranx-test/damaged-originals-2026-12-09/SYSTEM were byte-equal (sha1) to the B1 root's copies; the good
  copies from ~/sintranx-test/root/SYSTEM were put in their place and checked by sha1 (36 of 36). Not touched:
  ISAM-SERVICE-K02 (already the good copy), ISAM-INTER-K01 and PERFORM-G00 (the B1 copy is neither the damaged
  nor the good one). In sintranx master (633de99) headless on a copy of the mended root: SERVER-ADM stops at
  once at `122B ReserveResource ... not measured`, P=000423 A=000327 (H6); P-BACKUP-SERV-I ends by itself with
  DMA-SERVER `(050011) Illegal execution mode` and `(050103) Stopping`. The other 34, each in a fresh app,
  10 s: most print their banner and wait for input; FILE-MAN-NO, JEC, NOTIS-CALC-B00, NOTIS-TF-NO-MM06,
  P-BACKUP-25I end with their own texts (a missing file); S3-CONFIG-E01 ends after the 1-BANK warning with no
  more output; SIMPLE-MAIN prints `NO SUCH SEGMENT NAME` over other text (`NO SUCH SEGMENT NAMEgram`);
  FM-SIN-EN-C01 and TRUE-TRMH-OE-A00 print the 1-BANK warning and nothing more, FILE-EXTRACT and WP-CMD-N05
  nothing at all, within 10 s (waiting or stuck not told apart); QED was not run (the test driver failed).
  None of these was compared with lane 2.
- [_] **H20** The H19 sweep against lane 2: what differs. Repo: sintranx, nd100x, ndmonlib. Needs: -. Lane: SX.
  from: H19.
  Done 2026-12-11: the eight programs run on lane 2 (lane2-commands.sh, the B1 root's files put on user LANE2 of
  a private pack copy, one run each, ESCAPE after 30 s) and in sintranx (headless, a copy of the B1 root):
  SIMPLE-MAIN prints `This is the main program`, CR, `NO SUCH SEGMENT NAME` on lane 2 too (322B GetSegmentNo
  for T2 gives 177777B; the CR with no LF is the program's), so `NO SUCH SEGMENT NAMEgram` is right.
  S3-CONFIG-E01 (1-BANK warning, an empty line, @), P-BACKUP-SERV-I (DMA-SERVER (050011) Illegal execution
  mode, (050103) Stopping) and QED (`QED 4.3`, `*`) print the same on both. FM-SIN-EN-C01 (1-BANK warning),
  TRUE-TRMH-OE-A00 (1-BANK warning), FILE-EXTRACT and WP-CMD-N05 print nothing more in 30 s on lane 2 either.
  One difference was sintranx's own: ESCAPE to a program that ran outside a monitor call printed `aborted`;
  lane 2 prints `USER BREAK AT` and the address (TRUE-TRMH-OE-A00 406B, FILE-EXTRACT 2376B; probe UBRK, a JMP
  to itself at 4B: `USER BREAK AT       4B`). Fixed for ND-100 programs: nd100.c tell_end prints the user
  break with P after the run (test run/nd100_user_break_running failed first with `aborted`).
  Round 3, 2026-12-11 (lane 2 with nd100x ND100X_GUEST_MON_TRACE: every monitor call of a level-1 program and
  SINTRAN's answer): (1) the loops are the programs' own, not a difference. TRUE-TRMH-OE-A00 repeats 34B, 312B
  (A 322B, answer A 041424B, skip) and 33B from 3144B/3157B/3276B on lane 2 too (200153 rounds in 20 s);
  FM-SIN-EN-C01 and WP-CMD-N05 repeat 34B, 33B, 27B (A 3, answer A 0, P+1) and 323B (A 3, P+1) from
  13B/15B/46B/304B (WP-CMD-N05 7964 rounds); the same calls and answers as sintranx's monitor-call log (which
  does not list 33B and 34B). The break address only says where the loop was caught: lane 2 broke
  TRUE-TRMH-OE-A00 at 721B this time, 406B before. One difference stays: ESCAPE does not stop FM-SIN-EN-C01 or
  WP-CMD-N05 on lane 2, sintranx breaks them (BUGS S79). (3) NUL: lane 2, SIMPLE-MAIN gave MON 2B with A 0
  before each of the 20 letters of `NO SUCH SEGMENT NAME` (skip return each) and the console card got the 20
  letters and no byte 0 (ND100X_INPUT_TRACE). sintranx now drops a NUL a program writes (run.c io_write_char;
  test run/nd100_nul_not_written failed first: 1 NUL). (2) ND-500 ESCAPE measured, not built: a PLANC-500
  probe LOOPY (`DO WHILE g = 0 ... ENDDO`, real PLANC-500 G and LINKER-B01 on lane 2), `ND LOOPY`, ESCAPE:
  CR LF, ` *** N500 USER BREAK AT:  1        27B ***`, CR LF, `@`. With the measured texts of nd-lang
  domain-load-object-entry-2026-12-09.md and log-in-out-2026-12-02.md (`... MONITOR CALL AT:  1    145070B`,
  `  1      4106B`) the address is right-aligned in 10 characters; the segment field was only ever seen as
  `  1`. Not built: nd500x's run result says ABORTED for ESCAPE while running, ESCAPE in an input wait and a
  stop alike, and gives no P - sintranx cannot tell which text to print (needs nd500x: the kind of end and
  P in Nd500RunResult). Left: (2), BUGS S79; FILE-EXTRACT not compared.
  Round 7 (2026-12-12), ESCAPE while an ND-500 program waits for terminal input, measured on lane 2
  (nd-lang lane2-commands.sh, lane 1's oracle-out/IN01/IN01.DOM put on user LANE2, `ND IN01`, ESCAPE after 8 s,
  LANE2_MON_LOG): CR LF, ` *** N500 USER BREAK WHEN EXECUTING MONITOR CALL AT:  1      4346B ***`, CR LF, @
  (raw console bytes). The monitor-call log shows the program in MON 1B with resume 080008E6H = 4346B: the
  address printed is where the call returns to, not the call itself; same layout as the running case
  (segment after two spaces, address right-aligned in 10). In sintranx the run of KEY.DOM (tests/data, MON 1B at
  08000021H, next instruction 08000031H) ends with ESCAPE at its `?` as ND500_RUN_MON_STOP, abort NONE, text
  "[STOP] MON halt: User break (ESCAPE)", and Nd500RunResult.p = 08000031H - the resume address, the one
  wanted. Not built: sintranx cannot tell this halt from any other MON stop without matching the text.
  ndmonlib sets MonContext.user_break for it; nd100x copies it into its glue (nd100x_ndmon.c, glue->user_break,
  ND100_RUN_USER_BREAK) but nd500x's glue (nd500_mon_glue.c, Nd500MonGlue) does not. Needs nd500x: copy
  ctx.user_break into Nd500MonGlue and report it in Nd500RunResult (an end or abort kind of its own); then
  sintranx tell_end prints the text above with p, and test run/nd500_user_break_input (KEY.DOM, ESCAPE at
  `?`, expects `...AT:  1        61B ***`; written and seen failing with the MON halt text, taken out again
  until nd500x has the flag) goes in. Lane: EMU (nd500x), then SX.
  2026-12-11: nd500x 626ca17 (nd100x f3d8c47) gives both: Nd500RunResult.abort says which kind of
  ABORTED it was (ND500_RUN_ABORT_ESCAPE while running, _ESCAPE_INPUT in a terminal read, _STOP_FLAG,
  _DEBUGGER, _CALL_WAIT), and p, p_segment (P >> 27), p_address (P & 07777777777B) give P at the end
  (test run_many_escape).
  Done 2026-12-12 (round 6): pins nd100x 6e7846b, ndmonlib 3388208. nd500.c tell_end prints, for
  ND500_RUN_ABORT_ESCAPE, CR LF, ` *** N500 USER BREAK AT:  <segment><address right-aligned in 10>B ***`,
  CR LF, then @ (test run nd500_user_break_running, KEY.DOM's endless loop; failed first with `aborted`).
  Left: ESCAPE in a terminal read (`... WHEN EXECUTING MONITOR CALL AT:` measured; which address p is
  against it not checked, still `aborted`); a segment other than 1 never seen; BUGS S79; FILE-EXTRACT not
  compared.
  2026-12-12 (round 7): nd500x 7f154c4 gives the in-call case its own kind: ESCAPE while a program waits in a
  monitor call that ndmonlib ends as a user break (MonContext.user_break: 1B, 310B, 503B, 104B) ends the run
  as ND500_RUN_ABORTED with abort ND500_RUN_ABORT_ESCAPE_CALL (no longer ND500_RUN_MON_STOP), and p is the
  call's return address (test run_many_escape_call: MON 1B at 08000000H, p 08000010H; failed first with
  MON_STOP, abort NONE). Until sintranx tell_end handles it, such a run prints `aborted`, not the MON halt
  text. Left for SX: tell_end prints ` *** N500 USER BREAK WHEN EXECUTING MONITOR CALL AT:  <segment><address
  right-aligned in 10>B ***` for it, and test run/nd500_user_break_input goes in; the nd100x pin with nd500x
  fc272c3 (which holds 7f154c4) is moved by the MON-calls lane.
  Done 2026-12-12 (round 8, pins nd100x 164325c / ndmonlib 63e52f7 from sintranx 5060c62): nd500.c tell_end
  prints, for ND500_RUN_ABORT_ESCAPE_CALL, CR LF, ` *** N500 USER BREAK WHEN EXECUTING MONITOR CALL AT:
  <segment><return address right-aligned in 10>B ***`, CR LF (test run/nd500_user_break_input: KEY.DOM,
  ESCAPE at its `?`, the exact text with `  1        61B`; passes). Left: a segment other than 1 never seen;
  BUGS S79; FILE-EXTRACT not compared.
  Round 9 (2026-12-12): S79 not built. The fact still missing (what SINTRAN does with an ESCAPE typed while
  323B has escape disabled) and the two lane-2 runs that give it are written in BUGS S79.
  Round 10 (2026-12-12): measured (nd-lang 868c315c, docs/measurements/escape-during-323b-loop-lane2-2026-12-12.md):
  of 11 ESCAPEs typed during a loop of 323B, 2 broke it (USER BREAK AT 6B / 7B) and the others stayed in
  the input buffer as an ordinary byte, which a later MON 1B read as 33B. SINTRAN decides break-or-byte when
  the ESCAPE is typed; ndmonlib (mon_1B_InByte.c) decides it when the byte is read. Not built: the change is
  ndmonlib's console input (mark each typed ESCAPE from the terminal's 5IESC at that moment), MON-calls lane;
  assigned 2026-12-12 to the MON-calls lane, first item of its round. sintranx itself needs no change for it: its host 323B holds the bit for no
  measurable time, so its ESCAPEs fall between calls, the case that breaks on lane 2 too.
- [X] **H7** 323B SegmentOverlay, what still stops (a subsystem's first 323B with another segment; the same
  segment over other areas with a page in both); ndmonlib M45 (only SegmentNo 0 from an ND-100 program).
  The four programs that part from lane 2 after it are B4. Repo: ndmonlib. Needs: N1. Lane: MON.
  from: not-implemented-stops.md row 13; ndmonlib M45.
  Done: both cases measured on lane 2 (nd-lang probes MONSZ, MONSQ, as subsystems and as files; nd-lang
  docs/measurements/reentrant-subsystem-other-segment-2026-12-11.md) and built in ndmonlib a08a073 (NDInsight
  516c1dbf, nd500x be34de6, nd100x 0f68f8c). The sintranx pin was not moved.
- [_] **H8** 215B GetObjectEntry of a :LINK file (FILE-MANAGER) and ndmonlib M108 (other callers and open
  files). Repo: ndmonlib. Needs: H13. Lane: MON. from: not-implemented-stops.md row 15; ndmonlib M108.
  Looked at 2026-12-11, not measured: the lane-2 pack ND5000.IMG has no :LINK file (ndtool -t), no host
  folder in WSL holds a SINTRAN NAME.LINK, and which program or command reads a :LINK file is not known.
  ndmonlib's "loads of a :LINK file are not counted" stop stays (mon_file_table.c).
- [ ] **H13** Find a :LINK file and what reads it (manuals, the carve: the old-format ND-500 domain
  loader, CONVERT-DOMAIN), and put one on a private pack copy, so H8 can be measured.
  Repo: nd-lang (docs). Needs: -. Lane: MEAS. from: H8.
  Found 2026-12-11 (ndtool -t over the disc images on this machine): :LINK files on D: images, e.g.
  BIGDISK0-L-CONVDOM*.IMG (DOMAIN-USER)WP-DUMMY-ENCRYPT:LINK and ID-SETLNG-5-B03:LINK (the CONVERT-DOMAIN
  images), cobolj02.img COBOL-500-J02:LINK, ND-disk-00093.img FORTRAN-500-K02:LINK, ND/110.2 HD00 many
  (N500-USER-TEST)*:LINK. What reads them is still to be found.
- [X] **H9** 50B OpenFile with the name read from the terminal: input ended, a control byte other than RETURN
  and ctrl-A (DITAP, ADVENTURE-RAW). Repo: ndmonlib. Needs: C1. Lane: TERM.
  from: not-implemented-stops.md row 16.
  Done: measured on lane 2 (nd-lang probe MONQZ, docs/measurements/file-name-from-terminal-control-bytes-2026-12-11.md):
  a control byte in the name gives 021B at P+1 after RETURN, ctrl-A on the empty line does nothing; ndmonlib
  1e22447, nd500x 1e6ceb1, nd100x 8de6795. "Input ended" stays a stop: a SINTRAN terminal has no end. Not checked:
  DITAP and ADVENTURE-RAW in sintranx (its pins not moved; another agent works there).
- [X] **H10** 104B SuspendProgram: unit type 0 from an ND-100 program, a negative count, a unit type above 4
  (PICDISP-02, FTPRT-D02). Repo: ndmonlib. Needs: A1. Lane: MON. from: not-implemented-stops.md row 19.
  Done: measured on lane 2 (nd-lang probe MONQW, docs/measurements/moncall-104b-units-nd100-2026-12-11.md): a
  negative count comes back at once; unit 0, 5 or -1 ends the program with "ERROR 12 AT <n>; ILLEGAL TIME
  PARAMETER"; ndmonlib ca384c4, nd500x 35f75b0, nd100x 0bcb8df. The error-device report goes with B9. ND-500
  cases still stop by name. Not checked: PICDISP-02 and FTPRT-D02 in sintranx (its pins not moved).
- [_] **H11** 244B GetDirEntry for directory index 1 (OEA-AREAS-A00, OEV-VERIF-A00), 221B CreateFile with a
  start address and a page count (IN-COS-BAS-F03), 65B for error 127252B (SIBINTER-F00), 260B UserControl
  of another device than 1 from a background program (UE-RUN-C02). Repo: ndmonlib. Needs: A1. Lane: MON.
  from: not-implemented-stops.md rows 8, 21, 22, 23; ndmonlib M105.
  Progress: 65B 127252B measured on lane 2 (nd-lang docs/measurements/moncall-65b-127252b-nd100-2026-12-11.md):
  empty text, the program ends; not built until the QERMS worker shows the rule for all numbers above 377B.
  Done in part 2026-12-11 (nd-lang docs/measurements/moncall-64b-65b-codes-above-377b-2026-12-11.md and
  moncall-244b-260b-221b-nd100-2026-12-11.md; probes MONRF, MONRG, MONRH, MONRI, MONRJ, USCNB, USCNC): 64B/65B
  print the 1463 codes above 377B measured (127252B among them), ndmonlib 8dc10bb (NDInsight 87be0971, nd500x
  136639d, nd100x 374397f); 244B directory 1-55B zeros, 56B-77777B 174B, negative 021B, and 260B any device
  240B, ndmonlib c2a667c (NDInsight a9432919, nd500x c3074d9, nd100x 86c75f2). Left: 64B/65B codes not
  measured still stop (SINTRAN itself stopped the sweep at 1101B with OUTSIDE SEGMENT BOUNDS; ndmonlib M47);
  221B with a start page answers by the pack's free pages (072B/100B/made): on a PC folder root it is now
  refused by name on both CPUs, the text naming the reason (an ND disc image is needed), as the owner
  decided; ndmonlib 0a0dbc2 (NDInsight 116eca14, nd500x c6b401a, nd100x 9c958fd). The image part is I8.
  The sintranx pin was not moved.
- [_] **H12** 321B function 7 after a program that ended by a stop (21 programs): goes away as the rows above
  are built; check after each round. Repo: ndmonlib. Needs: H1-H11. Lane: MON.
  Done (ndmonlib 0b60516, M42): after ILLEGAL MONITOR CALL, 104B ERROR 12 and 134B, as lane 2. Left: after a
  stop by name (no SINTRAN III end to copy), 400B, faults; the last error lane 2 gives back after a restart.
  from: not-implemented-stops.md row 1; ndmonlib M42.
- [_] **H13** The loader refusals L1-L5 (33 :BPUN with no start of their own, 29 that could not load, 17 with no
  start address, 15 "could not load Bank 2", 10 :PROG): run each on lane 2 first; some may be SINTRAN's own
  answer. S13 (FMAC-1920C off a disc image: the header needs one byte more than the file records) is one of
  them. Repo: sintranx, nd100x. Needs: -. Lane: EMU. from: not-implemented-stops.md "Loader refusals";
  BUGS S13. Part done: a :PROG whose header asks for a Bank 2 the file does not hold (MAC:PROG, FTN:PROG
  of the owner's test root) starts as a 1-bank program with SINTRAN's warning 310B printed on the terminal,
  read from SINTRAN's resident code, not run on lane 2 (nd100x 438067e, sintranx subsys/nd100 nd100.c
  print_load_notice; committed through a temporary index). Left: the rest of the "could not load Bank 2"
  files (a Bank 2 cut in the middle was not measured).
- [_] **H14** The ND-100 forms of the measured batches still open: ndmonlib M103 (327B function 3), M104 (60B,
  347B not measured), M105 (241B with accounting started; the fourth batch), M95 (56B, 57B, 220B open
  cases), M111 (54B with an empty name: 057B as SYSTEM, 056B as LANE2), M62 (214B register form not
  measured), M3, M10, M15, M17, M18, M19, M21, M24 (the ND-100 parts left), M30, M31, M33, M47 (334B, 400B,
  321B from the ND-500 outside 1-8, 65B/334B above 377B). Repo: ndmonlib. Needs: A1. Lane: MON.
  from: those ndmonlib entries.
  Part done 2026-12-11: 327B function 3 on an open disk file from an ND-100 program (the full name and an
  apostrophe byte by byte at X, the byte after it kept; nd-lang probe MONWA row i), ndmonlib 5f90128 (NDInsight
  4454ab2e, nd500x 095ffda, nd100x 9beb06e). 214B register form from an ND-100 program (M62; nd-lang probe
  MONUX, docs/measurements/moncall-214b-nd100-2026-12-11.md): the name and an apostrophe only, the byte after
  it kept, 250B no such user, 026B directory 1 or 7; ndmonlib 30d355f (NDInsight 927b20ff, nd500x 5e42bc4,
  nd100x aa6fca7); a remote user (bit 15 of X) still stops. Left: the rest of the list above. The sintranx
  pin was not moved.
  Part done 2026-12-11 (later): 54B with an empty name from an ND-100 program (M111; nd-lang probe MONE6,
  docs/measurements/moncall-54b-nd100-2026-12-09.md section 5): 057B when SYSTEM is logged in, 056B for any
  other user (0 to 41 files, also with SYSTEM's copy of the program); ndmonlib b05af75 (NDInsight 3bae8023,
  nd500x d6ea679, nd100x 741b48a); an RT program and the ND-500 form still stop. 56B/57B across a log-out
  (M95; probes MONUP, MONUQ, docs/measurements/moncall-56b-57b-logout-2026-12-11.md): a log-out sets the
  five words to zero; ndmonlib da61d0c and 3489f7e (NDInsight 70086479, b372f216; nd500x ee9fa9d, nd100x
  d93e600). M15, M17, M18, M21: their ND-100 answers were already built; tests for every measured row added
  and the entries brought up to date, ndmonlib 5031138 (nd500x d3e3c57, nd100x f17a177). Left: M104 (60B,
  347B), M105 (241B with accounting, 142B report, 315B), M95 (220B cases, ENABLE-TERMINATION-HANDLING), M111
  (RT program), M3, M10, M19, M24, M30, M31, M33, M47. The sintranx pin was not moved.
  Part done 2026-12-11 (evening): 35B from an ND-100 program (M19; nd-lang probe ON35N,
  docs/measurements/moncall-35b-nd100-2026-12-11.md): T the format, A the number, P+1; format 8 six octal digits
  and B, format 10 a blank, the sign, five digits; every other format prints nothing; ndmonlib 8147f2a
  (NDInsight e8c19109). 334B from an ND-100 program above 377B (M47; probes MON3H, MON3I, 1467 numbers,
  docs/measurements/moncall-334b-above-377b-nd100-2026-12-11.md): the bytes as written, in ndmonlib
  metadata/sintran_334b_texts_high.txt, ndmonlib 2a7d3d2 (NDInsight 25f806b3); 7600B-7604B still stop. 321B from
  the ND-500 outside 1 to 8 as a direct call (M33 closed; probes G321N, G321P,
  docs/measurements/moncall-321b-nd500-outside-2026-12-11.md): above 8 W1 174B, function 0 with a descriptor
  W1 201B, the normal return and nothing written; ndmonlib 2634e42 and 561c039 (NDInsight 423abbd7, c037c9df;
  nd500x 26654d0, nd100x 298d254). Left: M104 (60B, 347B), M105 (241B with accounting, 142B report, 315B), M95
  (220B cases, ENABLE-TERMINATION-HANDLING), M111 (RT program), M3, M10, M24, M30, M31, M47 (7600B-7604B, the
  ND-500 form of 334B above 400B, 64B/65B codes not in the file). The sintranx pin was not moved.
  Part done 2026-12-11 (round 5): M10 2B and 22B to numbers above 177B from an ND-100 program (nd-lang probe
  MONTF, docs/measurements/moncall-2b-22b-devices-above-177b-2026-12-11.md): 377B, 400B, 7777B, 77777B equal;
  200B and 1000B give 5 DEVICE NOT RESERVED on lane 2 where ndmonlib gives 123B/240B - recorded in M10, not
  fixed (no device model for those numbers); ndmonlib 7477650 (nd500x dd7c932, nd100x ca68217). The other
  entries of the list were not reached this round.
  Part done 2026-12-11 (round 6): D after 2B, 22B and 64B from an ND-100 program (nd-lang probes MONUA, MONUB,
  docs/measurements/moncall-64b-2b-22b-d-register-2026-12-11.md): D holds what A holds on the error and the
  skip return, on lane 2 and in ndmonlib alike; nothing to fix, noted in M10, ndmonlib 7b36d03 (nd500x
  fa93693, nd100x f2d439a). Left: M104 (60B, 347B), M105 (241B with accounting, 142B report, 315B), M95 (220B
  cases, ENABLE-TERMINATION-HANDLING), M111 (RT program), M3, M10 (devices 200B, 1000B), M24, M30, M31, M47.
  The sintranx pin was not moved.
  Part done 2026-12-11 (round 6, later): 220B with X = 0 reads the name from the terminal as 50B (M95; nd-lang
  probe MONUC); 2B to every number 200B to 3777B (M10; probes MONUE to MONUL,
  docs/measurements/moncall-220b-2b-devices-nd100-2026-12-11.md): 5 for the lane-2 system's devices, 123B up to
  3400B; 1206B, 3401B and 3402B-3777B stop by name; ndmonlib 4ac2550 (NDInsight cd4cf62a, nd500x 9826204,
  nd100x cab4079). Left: M104 (60B, 347B), M105 (241B with accounting, 142B report, 315B), M95 (words after
  ENABLE-TERMINATION-HANDLING: the command asks RT OR BACKGROUND and TERMINAL NUMBER, probe MONUD), M111 (RT
  program), M3, M10 (22B on the device list, 1206B, 3401B up), M30, M31, M47. The sintranx pin was not moved.
  Round 7 (2026-12-12): M24 built, 16B answers 0 with no terminal type set (ndmonlib 9175053).
- [ ] **H15** File layer leftovers: ndmonlib M48 and M51 (file dates and the clock), M44 (the terminal scratch
  file), M54 (a SINTRAN name reaching outside the root, part open), M56. Repo: ndmonlib. Needs: A1.
  Lane: MON. from: ndmonlib M48, M51, M44, M54.
- [ ] **H16** The MON catalogue (JSON of every call from the YAMLs, variants, limits, PDF book) kept current
  with each handler change; its `--check` in ndmonlib CI. Repo: ndmonlib. Needs: -. Lane: MON.
  from: memory "MON catalogue decisions".
- [ ] **H17** S28 and S39: CPU time of ND-500 programs has no rate (owner question: what one second of the
  machine is), and a .snx program reports no instruction count, its 64 MiB memory limit not a setting.
  Repo: sintranx, nd500x. Needs: -. Lane: SX. from: BUGS S28, S39.
- [ ] **H18** nd100x pins for the termination commands (ndmonlib c144524) and the nd100x shell running them after
  a user break with no MODE job (ndmonlib BUGS M172): WAITING, ~/repos/nd100x is checked out on another
  session's branch hdlc-refactor with uncommitted files; main must be free first. Repo: nd100x. Needs: -.
  Lane: MON. from: ndmonlib M172, sintranx S119.

## Phase I - Directories, disc images and the file apps

Goal: host folders and .IMG disc images as SINTRAN directories, and the file apps on top.
Needs: E2 (commands go through the ported parser). In this order (owner 2026-12-09):

- [_] **I1** ENTER-DIRECTORY / RELEASE-DIRECTORY: several host folders and .IMG disc images as SINTRAN
  directories (design plan-directories.md; the ndfs library needs partial writes W1-W14). Also
  RELEASE-DIRECTORY from 70B (INSTALL-GAMES-NO) and ENTER-DIRECTORY as an initial command (S41).
  Repo: ndmonlib, sintranx, norskdata-ndfs. Needs: E2. Lane: SX. from: PLAN 2026-12-09 phase 3 item 1;
  not-implemented-stops.md row 20; owner's list 2026-12-10.
  Round 5 (2026-12-11): nothing to build in sintranx yet. ndmonlib finds files itself (mon_path) and has no
  call-out to a directory table in sintranx; plan-directories.md puts the table in ndmonlib, the owner's
  direction (2026-12-11) puts the mounts in sintranx with ndmonlib going through the kernel: that interface
  in ndmonlib comes first.
  Round 7 (2026-12-12): the interface is in ndmonlib (e51520c..8283096). `include/ndmon/mon_host_services.h`:
  one host table (entries session, rt, slicer, fa_client, directories; the old setters stay and work).
  `include/ndmon/mon_host_files.h`: `MonDirectoryHost` (stat, list, make_dir, remove_dir, remove, rename for
  a path under the SINTRAN root); the host decides whether a path is a folder, an .IMG or another system
  (owner rule 2026-12-11). mon_path.c, the path work and folder listings of mon_file_table.c and the side-file
  removal of mon_xat.c go through it; no entry = host folders as before (tests host_services, host_files with
  a fake host). For sintranx: fill a MonDirectoryHost from the VFS, set it with mon_host_services_set. Left
  (ndmonlib docs/plan-host-services.md section 4): the bytes of open files (FILE*), the list of directories
  (count, entry, find, 026B, 027B), then pins and the sintranx wiring.
- [ ] **I2** LIST-DIRECTORIES-ENTERED, DIRECTORY-STATISTICS; then RESERVE-/UNRESERVE-DIRECTORY,
  SET-DEFAULT-DIRECTORY, CLEAR-DEFAULT-DIRECTORY, SET-MAIN-DIRECTORY, CLEAR-MAIN-DIRECTORY.
  Repo: ndmonlib. Needs: I1. Lane: CMD. from: PLAN 2026-12-09 phase 3 item 2; plan-sintran-commands.md.
  OWNER QUESTION (2026-12-14, lane B round 9): LIST-DIRECTORIES-ENTERED prints one line per entered directory,
  `DIR INDEX 0 : DISC-75MB-1 UNIT 0 : PACK-ONE` on lane 2 (nd-lang probe MPBU, UE-INST-C07 writes it to a file).
  The middle part is the disc the directory sits on: SINTRAN's device name and unit, given at ENTER-DIRECTORY.
  sintranx has no disc: the root is host folders, and ndmonlib's directory list (mon_host_files.c, one
  directory PACK-ONE) holds only name, index, main, default and read-only. Nothing in the root says which
  device and unit to print. Which should it print: (a) a fixed DISC-75MB-1 UNIT 0 for the root folder, as
  lane 2's test system has it; (b) a device name and unit set per directory in the root's settings (a new
  setting); (c) something else. Until answered the command stops by name for an entered directory (ndmonlib
  BUGS M140).
- [X] **I3** A menu bar (drop-down menus) inside app windows. Repo: sintranx. Needs: -. Lane: SX.
  from: PLAN 2026-12-09 phase 3 item 3.
  Done: sintranx 1e37615 (Services and Users tools: File and Service/User menus; the editor had its own;
  window_read gives menu places; test ui_app tool_menus). Left: the file browser and the task manager are not
  window-call windows and have no menu bar; the Keys and VM tools have none yet.
  Done: the task manager (File Close; Program End, as Delete) and the file browser (File Open, Close) have a
  menu bar drawn by the desktop (`src/win/menubar.c`), a fixed-height bar between the title bar and the
  contents (`sx_wm_set_bar`), so the task manager's list scales and the bar does not; window_read gives
  its places like a window-call bar's; test ui_app desk_menus (failed first on the old binary).
  Done: the Keyboard keys tool (File Close; Key: Set key, None, Default, Set colours), the Key list
  (File Close) and the Virtual machines tool (File Close; Machine: an item a button), everything else
  one row lower; test ui_app tool_menus clicks Key, None and Machine, Start (failed on the old
  binary). The new Terminals window has File Close too.
- [ ] **I4** File browser: a selector for DIRECTORY (entered directories and images) and COSMOS HOST (systems
  XMSG knows); open, view and copy through the same file layer and COSMOS transfer. Also S67 (which file
  types open in the editor: owner's choice) and S68 (no refresh, unsorted new files, cut details).
  Repo: sintranx. Needs: I1, I3, G5. Lane: SX. from: PLAN 2026-12-09 phase 3 item 4; BUGS S67, S68.
- [ ] **I5** ND Commander: a two-pane file manager (model RetroCommander), each pane a local directory or a
  COSMOS host; copy, view, open, delete, rename through the same SINTRAN commands and COSMOS calls.
  Repo: sintranx. Needs: I4. Lane: SX. from: PLAN 2026-12-09 phase 3 item 4a.
- [ ] **I6** For .IMG directories: CREATE-, RENAME-, COPY-, SAVE-, TEST-, REGENERATE-DIRECTORY,
  DUMP-/CHANGE-DIRECTORY-ENTRY. Repo: ndmonlib, norskdata-ndfs. Needs: I1. Lane: CMD.
  from: PLAN 2026-12-09 phase 3 item 5.
- [ ] **I7** UNLOCK-DIRECTORY, SET-DIRECTORY-UNAVAILABLE/-AVAILABLE: not in the manuals; measure on lane 2
  first. Repo: nd-lang (measurement), ndmonlib. Needs: I1. Lane: MEAS. from: PLAN 2026-12-09 phase 3 item 6.
- [ ] **I8** 221B CreateFile with a start page and a page count on a mounted .IMG directory: place the file
  through the image's own page map (norskdata-ndfs), with SINTRAN's answers 072B SPACE ALREADY ALLOCATED,
  100B OUTSIDE DEVICE LIMITS or the file made (nd-lang probe MONRJ on lane 2). ndmonlib reads no NDFS images
  today; on a PC folder root the call is refused by name. Repo: ndmonlib, norskdata-ndfs. Needs: I1.
  Lane: MON. from: ndmonlib M118; owner's decision 2026-12-11.

## Phase J - The Control Panel

Goal: one Control Panel window, an icon per area; every window changes what the matching SINTRAN commands
and tables change; a setting SINTRAN has no place for is named as sintranx's own.
Needs: O1 (form controls), I1 (directories).

- [X] **J1** The Control Panel window with icons: Directories & images, Network, Users, Services, Terminals,
  Printers, Desktop, Time & date, Keyboard, Sound; today's users, services and keys tools become three of
  them. Repo: sintranx. Needs: O1. Lane: SX. from: PLAN 2026-12-09 phase 4.
  Done: sintranx 4dffd09: start menu row "Control Panel" (`src/apps/control_panel.c`, a MON 175B native
  program), a button for each of the ten areas; Users, Services, Keyboard open the existing tools through
  the start menu's rows and rules (Users and Services refused for GUEST, the refusal on the note line); the
  other seven say "<area>: not built yet."; test ui_app control_panel clicks every button as SYSTEM and as
  GUEST. Icons: window call element kind 11 (picture) and function 600 SET-PICTURE (RGBA pixels; design
  section 20, NDInsight 175B_UserDef5.yaml), a 32 x 32 icon under each button's label
  (`src/apps/control_icons.c`); tests unit_wincall win_picture and ui_app control_panel (both failed
  first: kind 11 refused, no picture lines).
  Pending: the NDInsight 175B_UserDef5.yaml entry (kind 11, function 600, the changes line) is written
  but not committed, as that file also holds another session's uncommitted edits; the exact lines are
  in window-call-design.md section 20.
- [_] **J2** Network window: the XMSG system number and name (default 900), the links (HDLC over TCP:
  listen/connect, host, port, partner), later Ethernet, the COSMOS file server on/off, remote log-in.
  Repo: sintranx. Needs: J1, F6. Lane: SX. from: PLAN 2026-12-09 phase 4; memory "XMSG system number 900".
  Done: the Network window, read only (`src/apps/network_tool.c`): start menu row, Control Panel button
  and MCP tool `network`; system number and name and XMSG's state from ndmonlib's records on the kernel
  thread, the link of SINTRANX/settings/XMSG.json and whether it runs (main.c network_link_text), XROUT's
  remote systems and routes; tests unit inspect network, ui_app network_window and control_panel (failed
  on the old binary: no start menu row Network). Left: changing the settings in the window; Ethernet;
  the COSMOS file server on/off (today in the Services window); remote log-in.
  How the settings change (coordinator 2026-12-12, from the owner's F6 rule, memory "XMSG systems
  configured"): the window writes XMSG-COMMAND lines into the start-up job (the guide's
  XMSG-STARTEX:MODE and :BATC, appended to SINTRANX/initial-commands.txt), which take effect when
  sintranx starts again, and says so; it never calls ndmonlib's setters live. Test: the file's content,
  and a fresh start applies it. The link's transport (TCP, host, port) is the core lane's src/net.
  Done (round 8): SYSTEM's Network window has the fields Name and "Number, or via" and the buttons Add
  system (DEFINE-REMOTE-NAME,,NAME,NUMBER) and Add route (DEFINE-SYSTEM-ROUTE,,NAME,VIA); each line goes
  into SYSTEM/XMSG-STARTEX.MODE before its EXIT (made with @XMSG-COMMAND and DEFINE-LOCAL-SYSTEM,<number>
  when missing), the batch job XMSG-STARTEX.BATC and SYSTEM-OUTPUT-1.SYMB are made when missing, and
  SET-ERROR-DEVICE 1, BATCH and the APPEND-BATCH line are added to initial-commands.txt only when not
  there (network_tool.h sx_network_startup_add); nothing changes while sintranx runs; GUEST has no
  buttons. Tests unit inspect network_startup (file contents, a line once, no EXIT refused) and mcp_app
  network_startup (the window writes three lines, the running system unchanged, a fresh start on the
  same root runs the real XMSG-COMMAND and XROUT has LANE2 100, LANEB 200 and the route). Left: Ethernet;
  the COSMOS file server on/off; remote log-in; taking a line out of the start-up job (no button yet).
  Done (round 9): Remove system and Remove route take a name's DEFINE-REMOTE-NAME,,NAME, or
  DEFINE-SYSTEM-ROUTE,,NAME, lines back out of SYSTEM/XMSG-STARTEX.MODE (network_tool.h
  sx_network_startup_remove; DEFINE-LOCAL-SYSTEM, @XMSG-COMMAND and EXIT cannot be named; the batch
  job and initial commands stay); tests unit inspect network_startup (did not compile before: no
  such call) and mcp_app network_startup (6 checks failed on the old binary: no buttons; now the
  mode file loses LANEB's two lines and a fresh start's XROUT has LANE2 and no LANEB). Left:
  Ethernet; the COSMOS file server on/off; remote log-in.
  Done (round 13): the COSMOS file server on/off: the window shows "COSMOS file server: running" or
  "stopped" (the service FASERV, cosmos/fa.h SX_FA_SERVICE, read from the service manager); SYSTEM has
  the buttons Start file server and Stop file server, which go through sx_svc_act as the Services
  window's Start and Stop do (a stop that would end other services stops nothing and says so; that
  path has no test yet). Tests unit inspect network (the line with no service manager) and ui_app
  network_file_server (GUEST: the line, no buttons; SYSTEM: Start, running in service_list, Stop;
  failed on the old binary: no line, no buttons). Left: Ethernet; remote log-in.
  Done (round 14): the stop that would end other services has its test: ui_app network_file_server
  makes SSH depend on FASERV and runs both; Stop file server stops nothing, the note says "Not
  stopped: ... Stop it in the Services window." and both still run; with SSH stopped first, Stop
  file server stops it. It is a test of a path already built, so it passed at once; with the stop
  forced (network_tool.c file_server, by hand and put back) it failed.
- [X] **J3** Users window: create/delete, password, page quota per directory; password reset by SYSTEM (asks
  first; through ndmonlib; if ndmonlib has no reset command, measure SINTRAN's way on lane 2 first);
  TAKE-USER-SPACE in the window; S69 (the Pages field ignored by Create: owner's choice). Repo: sintranx,
  ndmonlib. Needs: J1. Lane: SX. from: PLAN 2026-12-09 phase 4 and "Users"; BUGS S69.
  Done: Take space (TAKE-USER-SPACE name,pages through ndmonlib, button and menu item) and the
  directory's line under the list (pages of PACK-ONE given to no user, ndmonlib
  mon_config_get_unreserved_pages); test unit usertool actions. Left: password reset by SYSTEM -
  ndmonlib has the store call (mon_password_clear) but no SINTRAN command for it, and SINTRAN's own way
  is not measured on lane 2 yet; S69.
  Done (round 7): password reset by SYSTEM, SINTRAN's way as measured on lane 2 (nd-lang
  docs/measurements/clear-password-lane2-2026-12-12.md: SYSTEM can only clear a password; the user logs
  in with none and sets one with CHANGE-PASSWORD; a session logged in goes on): button and menu item
  "Clear password" asks first, then runs CLEAR-PASSWORD name through ndmonlib; test unit usertool actions
  and not_system (failed first: no such action). Left: S69.
  Done (round 14): S69 - SINTRAN's CREATE-USER takes a name only and space comes with GIVE-USER-SPACE,
  so the pages field stands on its own row, "Pages to give or take:", with Give space and Take space;
  Create, Delete and Clear password stand on the name's row; test unit layout users_pages_row (failed
  first). Left: nothing.
- [ ] **J4** Services window: every service on/off, start at boot, settings, built-in or the real ND program;
  records of other programs (`PROGRAM=(SYSTEM)X:PROG`) after V3 of plan-rt-services.md. Repo: sintranx.
  Needs: J1. Lane: SX. from: PLAN 2026-12-09 phase 4 and "Services".
  Done: on/off, start at boot (Automatic, Manual, Disabled) and the settings and comment were there; the
  detail line now says what a service runs and whether that is built into sintranx (SINTRANX:name) or an
  ND program (sx_svc_detail); test unit svcadmin. Left: choosing the program (services.h has no call
  that changes it) and records of other programs, both after V3 of plan-rt-services.md.
- [_] **J5** Terminals window (number, type for VTM, window/line/port, background program, modes, the 80x25
  console, keyboard); Desktop window (console scale);
  Time & date window (SINTRAN clock, the 30-year date shift stored at first open, host clock or by
  hand); Keyboard window (layout, national variant, host keys to ND function keys through VTM's tables per
  terminal type, never hard-coded; the SINTRAN-or-PC key setting, line_editor_shared_keys in the shell); Sound window. Repo: sintranx.
  Needs: J1. Lane: SX. from: PLAN 2026-12-09 phase 4; memory "Use VTM, never hard-coded keys",
  "Console is 80x25", "Owner answers 2026-12-02".
  Done: the Terminals window, read only (`src/apps/terminals_tool.c`): start menu row and Control Panel
  button; one row a terminal of ndmonlib's list - number, user, type with its VTM name, where (console,
  TAD, in use, free), background program BAKnn, 52B mode - read on the kernel thread; tests unit
  termtool and ui_app terminals_window (failed on the old binary: no row "Terminals"). Left: "in use"
  does not tell a terminal window from a network line (the session record does not say; run.c is the
  core lane's); the type becomes editable only when ndmonlib's logical-device database holds it
  (owner decision via the coordinator 2026-12-12: default 93, TDV 2200/9S ND-NOTIS; PLAN C9); the
  Desktop, Time & date, Keyboard and Sound windows.
  Done (round 14): Where tells a terminal window ("window") from a network line ("line") in place of
  "in use", through run.h sx_runner_terminal_is_line (core lane, 4c65300), read on the kernel thread;
  tests unit termtool rows (failed first: "in use", no line row) and ui_app terminals_window,
  tools_refresh.
  Done (round 15): SYSTEM sets a terminal's type from the Terminals window (Terminal: and Type: fields,
  Set type; a chosen row fills Terminal:) through ndmonlib's own SET-TERMINAL-TYPE <decimal number>,<type>
  in a session of the tool's user (users_tool.h sx_users_door_line); what it prints and refuses is
  ndmonlib's, as measured on lane 2 (nd-lang docs/measurements/set-terminal-type-other-2026-12-09.md):
  SYSTEM sets any terminal, another user YOU ARE NOT AUTHORIZED TO DO THIS, no terminal or a type that is
  no number ILLEGAL PARAMETER. Tests unit termtool set_type (failed first: no sx_terminals_set_type) and
  ui_app terminals_window (failed on the old binary: not two fields). Guide 04-desktop-tools.md.
  Done (round 6): the Time & date window, read only (`src/apps/time_tool.c`): start menu row and Control
  Panel button; SINTRAN's date and time, the host's, the 30-year rule, pinned or host
  clock, time since the start, from ndmonlib's clock on the kernel thread; tests unit inspect time and
  ui_app control_panel. Left: setting the clock from the window (not built); the Desktop and
  Keyboard windows, not built (the Control Panel's Keyboard opens Keyboard keys); Sound waits on Q5.
  Done (round 7): the Keyboard window (`src/apps/keys_tool.c` sx_keyboard_tool_program): start menu row
  and the Control Panel's Keyboard button; any user picks the layout (national variant) of the own
  terminal windows, or the system's; saved as LANGUAGE= in the user's KEYBOARD:SXCF and taken by the
  open windows at once; tests unit keystool language_rows and ui_app keyboard_window (failed on the old
  binary: no row "Keyboard"). Left: setting the clock from Time & date - ndmonlib 63e52f7 has the call:
  mon_clock_set(minute, hour, day, month, year) in mon_clock.h, SINTRAN values (year 1982-2000), 0 done,
  -1 outside UPDAT's limits, -2 a day above 28 or hour 24 (not carved, BUGS M126); 111B SetClock (ND-500)
  uses it; the SINTRAN-or-PC key setting in the Keyboard window; the Desktop window (sintranx
  keeps no desktop settings yet: backdrop, theme and fonts are fixed in main.c); Sound waits on Q5.
  Done (round 9): Time & date sets the clock, for SYSTEM only: the field "New date and time"
  (YYYY-MM-DD HH.MM, SINTRAN's date) and the buttons Set clock (ndmonlib mon_clock_set on the kernel
  thread, time_tool.h sx_time_set) and Use host clock (mon_clock_set_offset_zero, sx_time_use_host);
  each answer of the call is a sentence (a day after 28 and hour 24: "can't be set yet", BUGS M126);
  the Clock row says "set by hand" with the seconds added; tests unit inspect time_set (did not compile
  before) and mcp_app time_set (9 checks failed on the old binary: no field or buttons). Left: the SINTRAN-or-PC key setting in the Keyboard window; the Desktop window; Sound waits on Q5.
  Done (round 10): the Desktop settings window (`src/apps/desktop_tool.c`): start menu row and the
  Control Panel's Desktop button; any user sets the backdrop and task bar colours (#RRGGBB, empty for
  the built-in one), saved in the user's (USER)DESKTOP:SXCF as KEYBOARD:SXCF is
  (`src/session/desktop_setting.c`: sx_user_file_load, written private, refused when another user may
  change it), drawn at once and at every log-in; tests unit admin desktop_user_text, desktop_tool_take,
  desktop_user_file and ui_app desktop_settings (three starts on one root: the picture's colours after
  Save, after a restart, and built-in again after Built-in colours and a restart; failed on the old
  binary: no row "Desktop settings"). Left: the SINTRAN-or-PC key setting; console
  scale (no place for it in sintranx yet: it is fixed in main.c); Sound waits on Q5.
  Done (round 11): the SINTRAN-or-PC key setting per user: the Desktop settings window's field
  "Keys at @" (sintran, pc, or empty for the system's LINE-EDITOR.json), kept as the line
  `keys = sintran|pc` in (USER)DESKTOP:SXCF; a terminal window's shell takes the user's line over
  the system file when it starts (shell.c user_shared_keys); Built-in colours leaves it; tests unit
  admin desktop_user_text and desktop_tool_take (did not compile before: no keys field) and ui_app
  desktop_settings (after a restart GUEST's TAB completes WHO-I to WHO-IS-ON; fails with the shell
  part taken out). Time zone setting: owner 2026-12-12: dropped; SINTRAN follows the PC's local time.
  Removed (owner 2026-12-13, not in SINTRAN and not asked for): the host's time zone in Time & date,
  and the backdrop and task bar colours of the Desktop settings window (the window keeps "Keys at @";
  DESKTOP:SXCF holds only the keys line).
  Left: console scale; Sound waits on Q5.
- [_] **J6** Question boxes: the lock and password change on the log-in page have no title band; programs have
  no icons of their own. Repo: sintranx. Needs: -. Lane: SX. from: PLAN 2026-12-09 "Question boxes".
  Done: the log-in, lock, password and shutdown pages (src/login/page.c) wear the system question box's
  title bar: 20 pixels, the system band's colour (wm.h SX_WM_BAND_*, shared with main.c), small white
  text (owner 2026-12-11); test unit_page page_password_form (failed first on the old 70-pixel brown
  heading). Left: programs have no icons of their own.
- [X] **J7** Version on the task bar and an About / System info window (owner 2026-12-13: "a build date time
  and version showing to the far right on the bottom status bar ... and an About window or system info with
  information about sintranx, all its sub repos"). Repo: sintranx. Needs: -. Lane: SX. from: owner 2026-12-13.
  Done: `tools/build_info.cmake`, run by the target sx_build_info at every build, writes sx_build_info.c
  (system/build_info.h): `git describe --tags --always --dirty`, the commit, dirty or clean, build time,
  build type, compiler, host at configure time, and every submodule of `git submodule status --recursive`
  (path, commit, describe, not the pinned commit). The task bar shows "sintranx <version>  <build time>"
  at the far right. Start menu "About sintranx" (apps/about_tool.c): that, the MD5 of the program file
  (host/sx_md5.c, RFC 1321, worked out at start), and now: host OS and CPU, cores, memory, SDL version,
  up time, SINTRAN root, XMSG system number and name, terminals and log-ins, windows, tasks by group;
  Copy puts the text on the clipboard, Refresh reads it again. MCP tool system_info gives the same text.
  Tests: unit about (build_info, modules_match_gitmodules, md5 with the RFC 1321 A.5 cases, text) and
  ui_app about_window (failed on the old binary: unknown tool). Not done: a Control Panel button (the
  panel's areas are its own list, J1); the Windows OS version (SDL gives only the platform name there).

## Phase K - Printing over XMSG/COSMOS

Goal: printing built in and switchable to the real ND programs; later in the emulators.
Needs: F2, J1 (Printers window).

- [ ] **K1** Measure the spooling commands on lane 2, then build: APPEND-SPOOLING-FILE, LIST-SPOOLING-QUEUE,
  REMOVE-FROM-SPOOLING-QUEUE, DELETE-SPOOLING-FILE, MOVE-SPOOLING-QUEUE-ENTRY, SET-NUMBER-OF-PRINT-COPIES,
  STOP-/START-/ABORT-/RESTART-PRINT, START-/STOP-SPOOLING; later BACKSPACE-/FORWARD-SPACE-PRINT,
  GIVE-/TAKE-SPOOLING-PAGES, SPOOLING-PAGES-LEFT, DEFINE-SPOOLING-CONDITIONS, DEFINE-SPOOLING-FILE-MESSAGE,
  SET-/LIST-SPOOLING-FORM. Repo: ndmonlib. Needs: E2. Lane: CMD. from: PLAN 2026-12-09 phase 5;
  plan-sintran-commands.md.
- [ ] **K2** The print queue manager app and the Printers window, using the same commands. Repo: sintranx.
  Needs: K1, J1. Lane: SX. from: PLAN 2026-12-09 phase 5.
- [ ] **K3** Print output per printer: a file or a generated PDF in an output folder; learn from RetroCore
  Emulation.Abstractions src/Printing and RetroTerm Terminal/Printing (C#; needed in C). Repo: sintranx
  (or a library). Needs: K2. Lane: SX. from: PLAN 2026-12-09 phase 5.
- [ ] **K4** Printing in the emulators: nd100x, RetroCore, the nd-120 Verilog. Repo: nd100x and others.
  Needs: K3. Lane: EMU. from: memory "TADADM + COSMOS server goals".

## Phase L - Links further out

Goal: sintranx talks to RetroServer, to telnet users and over Ethernet.
Needs: G3 (real SINTRAN partner first).

- [ ] **L1** sintranx <-> RetroServer: CONNECT-TO with a real SINTRAN on nd100x passes both ways (ctest
  link_real_app); RetroServer gets more than one peer machine and an HDLC link (sent to its session).
  Repo: sintranx, RetroServer (request). Needs: G3. Lane: XMSG. from: PLAN 2026-12-09 phase 6 and
  "Two sintranx talking XMSG".
- [ ] **L2** Telnet log-in (MTAD terminals via the TCP/IP card mailbox; check the NDInsight brief first); national
  characters over ssh. Repo: sintranx. Needs: G3. Lane: SX.
  from: PLAN 2026-12-09 phase 6, "Desktop" (remote users).
- [ ] **L3** Ethernet: XMSG over the COSMOS Ethernet hub (libxmsg has no Ethernet transport: request); the
  frame format and how machines find each other read from the COSMOS manuals and hub captures first; how
  a desktop program reaches Ethernet analysed first; the C# NdLinkLayer connection part ported into
  libxmsg. Repo: libxmsg (request), sintranx. Needs: G3. Lane: WIRE. from: PLAN 2026-12-09 phase 6 and
  "Two sintranx talking XMSG".
- [ ] **L4** Two sintranx joined: two kernels by a byte pipe in a unit test, two sintranx on one machine
  (app test), sintranx to nd100x `--hdlc`, then two machines by hand; links shown in a window and over MCP.
  Repo: sintranx. Needs: G3. Lane: XMSG. from: PLAN 2026-12-09 "Two sintranx talking XMSG".
  Round 6 (2026-12-12): ndmonlib da69e4c: the system name and the background restart flags are per kernel
  (mon_xmsg_set_name, mon_xmsg_name_of, mon_xmsg_restart_flag), so two kernels made with mon_xmsg_start run
  in one unit test (test_xmsg two_kernels_own_names); the MON-call path still uses the one system kernel.
  Round 5 (2026-12-11): two kernels in one process need ndmonlib first: mon_xmsg_system() is one XMSG system
  per process (src/support/mon_xmsg.c). Two sintranx on one machine is already tested (link_app,
  fa_link_app, chat_app); left there: links in a window and over MCP, nd100x --hdlc, two machines.
- [ ] **L5** The proof: chat across a trunk, to nd100x with real SINTRAN and CHATSER, and to C# RetroServer
  with the chat; a step-by-step guide of both sides' configuration. Repo: sintranx, ndchat. Needs: L1, L4,
  M3. Lane: XMSG. from: PLAN 2026-12-09 "Two sintranx talking XMSG".
- [ ] **L6** XMSG-COMMAND: how it sets up HDLC and Ethernet links; the newest version preferred, the two copies
  compared first; the COSMOS Ethernet RT interface from manuals and carve. Repo: nd-lang (measurement),
  ndmonlib. Needs: F6. Lane: MEAS. from: PLAN 2026-12-09 "Two sintranx talking XMSG".

## Phase M - TADADM, chat and the other XMSG services

Goal: every XMSG service found is supported, built in and switchable to the real ND program.
Needs: F2.

- [ ] **M1** TADADM and SINTRAN's TAD driver copied in a new ndmonlib library (libxmsg's tad_responder only as
  a test partner): how TADADM gives out TADs, how a connection reaches log-in, a command listing
  connections, COSMOS RT servers on TADs; ndmonlib M80, M77, M78 (105B, 124B, 152B of TADADM); TADADM,
  START-TADADM, STOP-TADADM to "matches lane 2". Repo: ndmonlib. Needs: F2. Lane: XMSG.
  from: memory "TADADM + COSMOS server goals"; ndmonlib M80, M77, M78; plan-sintran-commands.md.
- [ ] **M2** CONNECT-TO to the local machine with the real program, then over the network; what TADADM as an
  RT program says about RT programs goes into plan-rt-services.md; the same log-in between two machines.
  Repo: sintranx. Needs: M1. Lane: XMSG. from: PLAN 2026-12-09 "TADADM and CONNECT-TO".
- [ ] **M3** Chat server, server monitor and chat client on sintranx (ND-100, ND-500 and .snx builds of the
  ndchat programs); which programs, what each needs, worked out when XMSG is in; CHATRT:MODE stops at
  RT CHATSER (S58, needs N2). Repo: sintranx, ndchat. Needs: F2, N2. Lane: XMSG.
  from: PLAN 2026-12-09 "Chat server"; BUGS S58; memory "ndchat product decision".
- [ ] **M4** User environment (UE1) and the SIBAS database server, and each other XMSG service found.
  Repo: ndmonlib, sintranx. Needs: M1. Lane: XMSG. from: PLAN 2026-12-09 phase 7; cosmos-coverage.md UE1.
- [ ] **M5** ND TCP/IP: measure first - run real ND TCP/IP under real SINTRAN with the emulated Ethernet card,
  record and decode the messages between SINTRAN's programs and the card's program; first decide which
  emulator makes the capture easiest; deep analysis of NDInsight's COSMOS-vs-TCP/IP page first.
  Repo: nd-lang (measurement). Needs: -. Lane: MEAS. from: PLAN 2026-12-09 "ND TCP/IP: owner decision".

## Phase N - RT programs and segments

Goal: RT programs run as services inside sintranx, reentrant programs and segments as SINTRAN.
Needs: E2.

- [_] **N1** Reentrant programs (quick form): a name table filled by DUMP-REENTRANT, DUMP-PROGRAM-REENTRANT,
  DEFINE-REENTRANT-PROGRAM, DELETE-REENTRANT, shown by LIST-REENTRANT; pages loaded once and copied on
  write; LOAD-/CLEAR-REENTRANT-SEGMENT; S50 (NOTIS-DS needs segment DS1D, steps 1-3 done, plan
  plan-reentrant-segments.md); ndmonlib M63, M64 (named segments). Repo: ndmonlib, sintranx. Needs: E2.
  Lane: CMD. from: PLAN 2026-12-09 "Reentrant programs"; BUGS S50; ndmonlib M63, M64.
- [ ] **N2** RT programs: RT and ABORT by name, the time queue, priorities, waiting and resuming; RT, SET, ABSET,
  INTV, CONCT, DSCNT, PRIOR, UPDAT, CLADJ, FIX, UNFIX, PRSRV, PRLS, RTON, RTOFF, IOSET, ENTSG, FIXC,
  LIST-SEGMENT, LIST-RT-DESCRIPTION, LIST-TIME-QUEUE, LIST-EXECUTION-QUEUE, RTENTER, GET-RT-NAME,
  RTOPEN-/RTCONNECT-/RTCLOSE-FILE, LIST-RTOPEN-FILES, RTRESERVE-/RTRELEASE-OPEN-FILE-ENTRIES; ndmonlib
  M74, M75, M43. Repo: ndmonlib, sintranx. Needs: N1. Lane: CMD. from: plan-sintran-commands.md;
  nd-lang plan-modern-sintran.md section 10; ndmonlib M74, M75, M43.
- [_] **N3** LIST-RT-PROGRAMS, LIST-RT-ACCOUNT, LIST-SERVERS values (ndmonlib M106, not-implemented C3), and
  START-/STOP-RT-ACCOUNT, START-SERVERS; S41 item 2 (bak_fourth, bak_fifth). Repo: ndmonlib.
  Needs: N2. Lane: CMD. from: ndmonlib M106; not-implemented-stops.md C3; BUGS S41.
  Part done 2026-12-12 (MON round 10): START-RT-ACCOUNT, STOP-RT-ACCOUNT and LIST-RT-ACCOUNT with entries in
  RTPROJ:DATA, the layout as lane 2 printed it and the time a fixed 0 by the owner's decision (nd-lang
  rt-accounting-2026-12-12.md; ndmonlib 657b77f, pinned in nd500x 14328e3, nd100x 19927a1). Left: real
  accounting (M106), STOP-RT-ACCOUNT's messages, LIST-RT-PROGRAMS of a running program, START-SERVERS.
- [ ] **N4** The RT loader and real segments (backfill from the carve): RT-LOADER, MON 167B/212B, segment
  numbers; ndmonlib M71, M72, M73; whether nd100x can map one page into several CPUs. Repo: ndmonlib,
  nd100x. Needs: N2. Lane: CMD. from: PLAN 2026-12-09 "Reentrant programs"; ndmonlib M71-M73.
- [ ] **N5** S59: under valgrind the @ prompt lands inside REGSA's first output line. Repo: sintranx.
  Needs: N2. Lane: SX. from: BUGS S59.
- [ ] **N6** The fixed number of ND-100 and ND-500 machines (16 each) becomes a setting SYSTEM can change,
  with the scheduler the owner asked for (plan-rt-services.md Q2); the thread mapping for RT programs
  decided when RT work starts. Repo: sintranx. Needs: N2. Lane: SX. from: PLAN 2026-12-09 "Waiting on
  the nd-lang session"; nd-lang plan-modern-sintran.md section 13.

## Phase O - Desktop, form controls, terminal emulation, Inspector

Goal: the desktop complete, every screen reachable over MCP.
Needs: A1.

- [ ] **O1** Standard form controls as new 175B element kinds (drop-down, radio buttons, check box, number
  field, multi-select list, slider, tabs, group box, progress bar, disabled state and tooltip), each in
  NDInsight `Developer/MON/calls/175B_UserDef5.yaml` in the same work; then switch the tool windows field
  by field (from the 2026-12-09 plan's table: Virtual machine - Kind and Boot drop-downs, CPU no, Memory
  Kw and Terminals number fields, Disks a list with Add/Remove, HDLC and Ethernet check boxes, Start and
  Stop drop-down or radio buttons; Services - Run check box, Start mode, Depends on a multi-select list;
  Users - Pages number field; Keys - Colours; which values each choice takes is read from the code first;
  also the file browser, the editor's dialogs and the question boxes). The
  owner put these after chat works. Repo: sintranx, NDInsight. Needs: M3 (owner order). Lane: SX.
  from: PLAN 2026-12-09 "Standard form controls"; memory "Owner answers 2026-12-05 evening".
- [X] **O2** S42: MCP tools still needed - window_click, window_key/window_text, password_change,
  files_select/files_open, editor_open/editor_save, user_add/remove/set, keys_set, clipboard_get/paste,
  window_drag, menu_show. Repo: sintranx. Needs: -. Lane: SX. from: BUGS S42.
  Done: window_click, window_type (keys and text), window_read existed; sintranx 4dffd09 adds window_drag
  (press, move in steps of 8 pixels, release, through the same SDL events as the mouse) and menu_show (a
  click on the start button, the rows with their click points); test ui_app drag_and_menu.
  Done: sintranx 6cc4016: password_change, files_select, files_open, editor_open, editor_save, user_add,
  user_remove, user_set (the Users tool's Give space), keys_set, clipboard_get, clipboard_paste, in
  `src/mcp/mcp_steps.c`; each opens its tool from the start menu when not shown and clicks and types at
  the places window_read gives (a list's line now also says `top T row_h H`). New test ui_app step_tools
  (failed first: none of the eleven tools existed); found BUGS S78 (the editor cannot open the file it
  has open).
- [X] **O3** Terminal windows can be resized; the font scales so the 80x25 screen fills the window.
  Repo: sintranx. Needs: -. Lane: SX. from: PLAN 2026-12-09 "Desktop".
  Done: sintranx 1e37615 (border drag changes the scale, wm sx_wm_set_scalable; unit test wm_scale_drag);
  sintranx 4dffd09: test ui_app drag_and_menu drags a terminal's corner 300 x 150 pixels with window_drag,
  the window grows and still shows 25 rows; a title bar drag moves it and keeps the size.
- [X] **O4** Task manager: each new part adds itself to `system/tasks.h`; scrolling past 25 rows; S66 (it
  cannot end a program: no click, no key). Repo: sintranx. Needs: -. Lane: SX.
  from: PLAN 2026-12-09 "Desktop"; BUGS S66.
  Done: sintranx 1e37615 (scrolls past 25 rows; S66 fixed: click, Delete ends a program; test ui_app
  task_manager); sintranx 4dffd09: test ui_app parts_in_task_list opens every start menu row that starts
  a part (all but the heading, Console, Change password, Lock, Logout, Shutdown and the Task manager
  itself) and finds a new row in the task list for each.
- [ ] **O5** The overview picture's missing window (NOTIS graphs or Tektronix output) and NOTIS-DS back on the
  screenshots page, when the terminal has its Tektronix plotter or the NOTIS-BG test runs. Repo: sintranx.
  Needs: O8. Lane: SX. from: PLAN 2026-12-09 "Desktop", phase 8.
- [_] **O6** The on-screen keyboard window has no test that clicks it; a VT100 window (ssh line) has no
  on-screen keyboard (RetroTermWeb has only the TDV 2200's). Repo: sintranx, RetroTermWeb. Needs: -.
  Lane: TERMWEB. from: PLAN 2026-12-09 "Terminal emulation".
  Done: test ui_app onscreen_keyboard: the K box (new MCP tool window_boxes) opens KEYBOARD TERM n, a
  click on the key 5 at its place (window_read of a keyboard window now lists `key x,y,w,h "c"`) puts 5
  on the @ line (failed on the old binary: no window_boxes). Left: the VT100 window's keyboard
  (RetroTermWeb).
- [X] **O7** S15: LED prints its screen control as text (the console does not carry out cursor and erase
  sequences); settled by the terminal emulation. Repo: sintranx. Needs: -. Lane: SX. from: BUGS S15.
  Done 2026-12-12: rechecked in a root holding LED-NEW:DOM and DDBTABLES-E:VTM (nd500x 56ef113 through
  nd100x fa20d13): LED-NEW:DOM in a terminal window draws its screen - row 0 "LED:", row 1 the date, row 2
  "Main" in inverse, a line drawing at the right of row 0 - and no control sequence shows as text. The
  window's TDV 2200 emulation (RetroTermWeb) carries it out; no sintranx change was needed. Test
  `led_app` (tests/test_led_app.py, NOT RUN without SX_LED_DOM and SX_ND_SYSTEM); it passes on the
  binary before this round too, as the fix came earlier. Not compared with LED's screen on lane 2.
- [ ] **O8** NOTIS-BG graphics test when RetroTermWeb supports TDV 2200 Tektronix graphics (the TD720 board):
  the library test against the xterm byte streams, the install, the run, the comparison with the D102
  captures, an MCP test (notis-bg-graphics-test.md); light pen through mouse clicks in that design.
  Repo: sintranx, RetroTermWeb. Needs: -. Lane: TERMWEB. from: PLAN 2026-12-09 "NOTIS-BG graphics test";
  memory "Light pen via mouse".
- [ ] **O9** TDV 1200 in the console windows' Terminal menu, after VT100: confirm the model with the owner
  first; port it from RetroTerm (C#, the golden oracle; "TDV1200" type, VTM types 110 and 113) into
  RetroTermWeb with its tests, then into sintranx. Repo: RetroTermWeb, sintranx. Needs: -. Lane: TERMWEB.
  from: PLAN 2026-12-09 "Terminal emulation"; owner's list 2026-12-10; memory "TDV: C# is golden oracle".
- [_] **O10** Inspector: a read-only start-menu tool for SYSTEM listing ndmonlib's and sintranx's records,
  drawn as boxes and arrays; records copied out on the kernel thread; each structure describes its fields
  in one table, which also serves an MCP tool. Repo: sintranx. Needs: -. Lane: SX.
  from: PLAN 2026-12-09 "Inspector".
  Done: `src/apps/inspector.c`, start menu row Inspector (SYSTEM only) and MCP tool `inspect`: groups
  Sessions, Programs, Terminals, TADs, Open files, Reservations, XMSG ports; each kind of record has one
  field table (name, width, reader) that makes the window's heading and rows and the MCP text; read on
  the kernel thread; tests unit inspect groups, rows, text and ui_app inspector_window (failed on the
  old binary: no start menu row Inspector). Left: drawn as boxes and arrays (a list today); sintranx's
  own records (the task list, terminal windows).
  Done (round 7): sintranx's own records as two more groups: Tasks (every entry of the task list, which
  holds the terminal windows, services and system parts: id, group, log-in, name, owner, what; tasks.h
  sx_tasks_copy) and Kernel (the kernel thread's calls run and news given); the group buttons wrap to a
  second line; tests unit inspect own_records and ui_app inspector_window (failed on the old binary: no
  group Tasks or Kernel). Left: drawn as boxes and arrays (still a list); the window manager's own
  window records (they belong to the UI thread, not readable on the kernel thread); how many calls wait
  in the kernel's queue (kernel.h gives no such count; src/kernel is the core lane's).
  Done (round 8): the Terminals group reads each terminal's record in ndmonlib's logical-device database
  (C9, ndmonlib 4c67588, mon_device_records.h): Mode, Type (CTTYP) and "Set while free" (the type came
  from 17B with no session there), in place of MonSystem.terminal_mode and terminal_type_free, which C9
  took away; the Terminals window's Type and Mode come from the same record. No separate Devices group:
  the database has one record per terminal of the list and no way to walk it other than by device
  number, so it would repeat the Terminals group row for row. Tests unit inspect rows, mcp_app
  inspector_window.
  Done (round 9): ndmonlib 63e52f7 took MonDeviceRecord.type_free away (a type set on a free terminal
  stays), so the column "Set while free" went with that pin (5060c62). Boxes: under the list a drawing
  (175B drawing element, pixel space) with a box a record, its fields inside as "Field: value"
  (inspector.h sx_inspect_box cuts them out of the row by the field widths), left to right, the rest
  counted; the list stays, so window_read and the MCP tool keep the text; a refused drawing shows its
  status in the note. Tests unit inspect inspect_box (did not compile before) and mcp_app inspector
  (2 checks failed on the old binary: no drawing, no frame pixels 60A0E0 in the window's picture).
  Left: the window manager's own window records; how many calls wait in the kernel's queue.
- [X] **O11** The Services and Users tools' question boxes and windows are not clicked or drawn in a test.
  Repo: sintranx. Needs: O2. Lane: SX. from: PLAN 2026-12-09 "Services", "Users".
  Done: sintranx 4dffd09, test ui_app question_boxes: Users - Delete GUEST asks, Cancel keeps GUEST,
  Delete deletes it; Services - SSH depends on FASERV, both running, Stop on FASERV asks naming SSH,
  Cancel keeps both running, Stop stops both. Every press by window_click at window_read's places.
- [ ] **O12** S55, S56, S57: the graphics tests are out of the build (GFXSEND.PROG/.DOM cannot be made without
  Norsk Data code); they come back when nd-lang's planc compiles SXGFX.PLNC and GFXSEND.PLNC for ND-100
  and ND-500 and an ND-100 linker exists. Repo: nd-lang, sintranx. Needs: -. Lane: -.
  from: BUGS S55, S56, S57.
- [ ] **O13** S29: a line longer than 80 columns is cut on the console (filed, not to be changed now; owner).
  Repo: sintranx. Needs: owner. Lane: SX. from: BUGS S29.
- [ ] **O14** The screen library for chat: type into CHAT and CHATUI as a user on .snx, compare with the
  ND-500 builds with the real libraries, fix only what chat hits; rare VTM parts stay refused by name
  (nd-lang BUGS P37, P38, P41, P42). Repo: nd-lang. Needs: -. Lane: -.
  from: memory "Screen work: chat first"; nd-lang BUGS P41, P42.

## Phase P - Emulator work sintranx depends on

Goal: the nd100x and nd500x faults that sintranx or the oracle runs hit, fixed; every nd500x CPU change also
in RetroCore's ND-500 CPU with its tests run before and after.
Needs: -.

- [_] **P1** nd100x: console text sometimes never reaches SINTRAN (nd100x BUGS D5); read the console input
  trace kept on a failure. Not reproduced on 2026-12-10 (960 boots, 3,600 oracle steps). The trace
  now covers the read side too (nd100x a72fab1): R for SINTRAN reading the card's data register,
  I for its writes to the input control register, so a stall after the card shows. Repo: nd100x.
  Needs: -. Lane: EMU. from: nd-lang TODO.md A3.
  Done 2026-12-11 (part): reading the input path found a real loss on the telnet and DAP paths, fixed in
  nd100x 7bf0124 (the queue count was a plain volatile shared by two threads; test terminal_queue_threads
  failed first). Not the --pipe stalls (one thread there); those stay open in nd100x BUGS D5.
  2026-12-11 round 2: not reproduced, no cause found. Trap for the next try: planc100-oracle.sh runs the
  shell lane by default now (no SINTRAN boot, no console), so a D5 run needs ORACLE_SHELL=0. Of 12 such
  sessions side by side (60 sources each, input trace on), several ended at once with exit 2 and no text;
  not looked into, the run was stopped at the time limit. Also done: nd100x BUGS T3 (a second DAP client
  reset after a disconnect) fixed at its cause in libdap 449ee5d, nd500x d9ce300, nd100x 09aa576.
  2026-12-11 round 3: the exit 2 found, D5 still not reproduced. planc100-oracle.sh takes the ND-100 lane
  lock (/tmp/nd100-lane.lock), so ORACLE_SHELL=0 sessions started side by side run one after the other and
  the rest wait without a word; stopped by a time limit they all end in the same second, exit 2, no text
  (measured: 5 sessions, limit 45 s, the 3 still waiting ended together). nd-lang ec9832d7: the script
  now says when it waits for the lock and why it exits 2. Then 8 sessions really side by side (each its own
  ND100_LANE_LOCK), 40 sources of tests/oracle100 each, nd100x 6d1564b Release, input trace on: 320
  compiles, loads and runs, the same results in all 8 sessions, no step waited in vain. Cause still unknown.
  2026-12-12 round 4: the first report's trigger once more (nd100x 6e7846b Release, planc-run --on 100
  --debug, DA3, ORACLE_SHELL=0, input trace on): the linker took every command, not reproduced. What was
  tried is now in nd100x BUGS D5 (nd100x fa20d13). Left open, described.
- [X] **P2** nd100x P27: nd120_tpe_pipe sometimes stops with "TPE42 The clock does not work" (a clock pulse
  among 152,001 instructions is a matter of phase at full speed). Repo: nd100x. Needs: -. Lane: EMU.
  from: nd-lang BUGS P27.
  Done: nd120_tpe_pipe runs with the instruction-counted clock (nd100x eeb9743, owner decision 2026-12-10); a hand boot without it stays open in nd100x BUGS I2.
- [_] **P3** nd500x P7 (ENTS past the top of the stack does nothing), P18 (a restarted string instruction
  starts again instead of going on; also RetroCore), P33 (the 1987 words: since 2026-12-10 NCPLC, WHOLE, RHOLE, FE9F and FE77 stop by name in nd500x a26699c and RetroCore 612e037b4; not built, as no manual gives the third operand, FE9F or FE77; open until the owner decides; PLCCN still two operands). Repo: nd500x, RetroCore.
  Needs: -. Lane: EMU. from: nd-lang BUGS P7, P18, P33 (P30 fixed:
  nd500x be8208e removed the dead code).
  2026-12-11 round 3: no CPU change; both need the owner. P7: the fix is committed (nd500x e3828d9,
  RetroCore 69864fd89 and c5946d920); open are only the four points ND-05.009.4 does not state (nd-lang
  BUGS P7 list 1-4). P18: the manuals do not say which saved registers a string instruction keeps its
  place in, so building it would mean inventing that layout (nd-lang BUGS P18); left open, not built.
  Done 2026-12-12 (owner decision): P18 needs no interruption support, as sintranx is not a real-time
  system; nd500x and RetroCore restart a string instruction from the start, which is not exactly what the
  original does. Revisit when a working ND-5000 microcode CPU exists. A look at the ND-5000 control store
  MICRO-5800-B30 (read in the listing, not run; NOT VALIDATED on a machine): BMOVEBY enters at 001210
  (fresh, BMOVEBY_F 006046) or 001211 (restart, BMOVEBY_FR 006041), split by a test on bit 2 (BM02 = the
  PD bit). A fresh start sets PD in the micro status (006050) and copies the count into scratch register
  SC1 (006051); the loops count SC1 down per element; a restart works out elements done as SC2 - SC1
  (006042) and goes on; the end clears PD (RESET_PD 006233). So the place is kept in a scratch register,
  SC1, as the owner guessed. Not checked: whether CNTXTSAVE/LOAD keep SC1 over a page fault (SC1 is saved
  at context block +6CH; no reload was found). P7 points 1 and 3 seen the same way in the ND-5000 ENTS
  (ENTS_2 004207, ENTS_STO 004213): on overflow STO is set in the micro status, and only when it is
  enabled (MIC,TE) does it jump to TRAP before the frame writes; the compare is a carry test (A-B with
  carry in). Points 2 and 4 not looked at.
- [X] **P4** nd-lang H18, the one part left: PLANC-500 G compiling DCL31 under SINTRAN III on lane 2 waits in 120B
  WriteToFile (ESCAPE: N500 USER BREAK at 1 411545B, measured again 2026-12-10). Corrected 2026-12-12: the lanes do
  NOT differ - both loop on DCL31 (see the line below the measurements). (H19 closed
  by ndmonlib e9571ec, ccb4122; B10 part 2 checked closed; the rest of H18 fixed or the same on both lanes.)
  Repo: nd100x, ndmonlib. Needs: -. Lane: EMU. from: nd-lang BUGS H18.
  2026-12-12 (measured, lane 2, lane2-probes.sh with MON log): it is NOT a wait. After the 8 warnings the
  compiler calls 120B WriteToFile again and again on file 42B, 512 bytes a block (2,070 calls in the first
  3,000 monitor calls, blocks past 4000B), and the pack copy keeps being written. The listing taken off after
  the run's 600 s is 5,648,384 bytes: line 10's object listing without end, two lines repeated with the
  address going down each time: `(ADI,4) DATA (#DCLC)+2264B` and `(FMO,4 #DCLC-2264B)`. ESCAPE just lands
  in 120B because that is where the loop spends its time. nd500x ends the compiler after the same 8
  warnings. Next: find where the two lanes part (a trap the compiler's handler gets on one lane and SINTRAN
  gets on the other is the first thing to check, as in P11 - GUESS, NOT VALIDATED).
  2026-12-12 (measured, lane 2, nd100x 2b818dc with the THA fix): unchanged - the same 8 warnings, then the
  listing without end (7,048,192 bytes taken off). So the THA reload of P11 is not the cause here.
  2026-12-12 correction (read in nd-lang oracle-out/DCL31, lane 1 = nd500x with planc500-oracle.sh, 2026-11-23):
  lane 1 loops the same way. Its DCL31.LIST (954,368 bytes) holds line 10's pair `(ADI,4) DATA (#DCLC)+2264B` /
  `(FMO,4 #DCLC-2264B)` 7,626 times, the address 2264B lower each round, and compile.log has no summary line: the
  run was ended from outside (the script's timeout, ORACLE_TIMEOUT, 300 s by default), not by the compiler. Its
  stderr has 15,253 `[MMU] TRAP: No data capability` lines for segment 0, address 6. "nd500x ends the compiler after
  the 8 warnings" above was a misreading of the console. Open: is it an ND-500 CPU fault both lanes share (lane 2
  runs the nd500x CPU too) or does the real compiler loop on DCL31? Only another CPU or the compiler's code can tell.
  2026-12-12 (round 7, nd500x 7f154c4, planc500-oracle.sh with a 40 s limit and an instruction trace): NOT
  DECIDED. Measured: the same listing (line 10's pair, address 2264B lower each round), 3,567 `No data
  capability` traps for segment 0 in 40 s (first addresses 16H, 6H, then 15246H again and again). Not found
  yet: the compiler's loop itself - the trace (1.7 GB) prints no trap and no effective address in segment 0,
  so the trapping instruction and the handler's entry could not be picked out of it; the busiest code is the
  listing and file writing (08000194H-08000267H, 080039BAH-080039DFH, 0801F40CH-0801F45FH, the routine at
  080224B4H called from 08021557H). Next: a trace line for each trap (P of the trapping instruction, the
  handler P), then the instructions of that loop against ND-05.009.4.
  2026-12-12 (round 8, nd500x d8ec053, trap trace `--trap-trace <file>`): the loop is the compiler's own code;
  no CPU fault found on the path that makes it (details in nd-lang BUGS H18). Every protect violation goes to the
  compiler's handler 08021A4BH, which puts the pointer into segment 1 and returns to the same P. The walk follows
  word +20H from 0801480AH, an 18H-byte entry of the compiler's built-in name table (`ASSERTFALS`) that its name
  lookup returned for a variable DCL31 names after a reserved word; +20H is the next entry's flag word
  (00015241H). PV on segment 0, PUTBI, DIV4 and CHAIN checked against ND-05.009.4: as nd500x does. Not closed:
  the instructions of the compile before that path were not all checked. Next: read the callers between the
  lookup and the walk (08006BCFH-08006D26H), then the owner decides whether H18 closes as a real-compiler fault.
  2026-12-12 (round 9, nd500x 14328e3, trace through a pipe limited to the declaration reader, the lookup, the
  walk 08013202H and the trap handler): ready to close as a real-compiler fault, owner to confirm (nd-lang
  real-compiler-faults.md 4.3, BUGS H18). The declaration reader hands every redeclared predeclared word's
  built-in entry to 08013202H (08006C02H), which walks word +20H as a chain of records. The loop is in the BYTES
  call (line 10), not ASSERTFALS (that call ends); 00015241H is in the domain file already (RANGEERROR's "RA").
  The compiler's own handler sets saved R := segment of saved B (08003B10H), so pointers 1 and 15241H both become
  08000000H, the list code (08013384H) writes there, and the walk alternates between them for ever.
  Closed 2026-12-12 (owner 2026-12-12), not as a real-compiler fault: a PLANC language rule, reserved words are not
  valid variable names. DCL31 breaks that rule, and how PLANC-500 G behaves after that (the loop) is not a compiler
  fault (nd-lang BUGS H18 closed, real-compiler-faults.md 4.3, nd-lang 3645bab2).
- [_] **P5** nd500x's instruction test file and RetroCore's generator have drifted (one source, regenerable); waits
  for the owner's decision (still so on 2026-12-12; not done). The radix part is in nd500x 40bb85d; left of it: one NDIX init file (nd-lang TODO.md A7).
  Done 2026-12-12 (owner: RetroCore's generator is the one source): both Python case scripts ported to C#
  (RetroCore d6f87e4c8, local, not pushed; the 15,929 FConst_/Ext87_ cases equal case for case); the 6 float
  divide-by-zero cases were already right in the generator and equal in both files; nd500x's file is now a
  fresh export, 100,437 -> 100,442 (nd500x 4b4cf49, nd100x pin 6f22bd4; differences by name in the commit);
  RetroCore test TestConformanceFileMatchesExport fails when they differ; nd500x's guide "Regenerating Tests"
  rewritten. Left: retire the two Python scripts only when the owner says so; the NDIX init file (A7).
  2026-12-12 (round 7, nd500x eb4d06d): each Python script says in its first comment that RetroCore's
  ScriptCaseGenerators.cs is the source and the script is kept for reference. Why the negative sample changed
  (7,517 -> 7,522, from the 713th): the sampler draws once per positive case without a trap, from a static
  Random(42); Mul_MulOverflow_BY_V0_1000 became an IOS trap case in RetroCore 070472781 (2026-11-23), one draw
  fewer between the last equal negative and the next; nd500x 097f181 took that case over by hand and kept the
  old sample (docs/SYNC-BACKLOG.md). Not done: an export at 070472781 and its parent to show it alone.
  Repo: nd500x. Needs: -. Lane: EMU. from: nd-lang TODO.md A7, E5.
- [X] **P6** nd500x inside nd100x is built without its MON libraries (ND500X_WITH_NDMON=OFF); one library call
  in nd100x and nd500x that sets up the machine exactly as `--shell` does. Check what is still open of
  both. Repo: nd100x, nd500x. Needs: -. Lane: EMU. from: PLAN 2026-12-09 "Waiting on the nd-lang session".
  Done: both parts were already done (sintranx c4b700f).
- [ ] **P7** The .snx runtime for wasm32 with the call door as one routine; the stand-in host of nd-lang's gate
  serves only 0B and 2B (W1); the open .snx format points C1-C16 go to the owner. S19 (a native .SNX file
  is not run) closes with it. Repo: nd-lang, libwasmvm, sintranx. Needs: -. Lane: -.
  from: nd-lang TODO.md E6; nd-lang BUGS W1; BUGS S19; memory ".snx format decision".
- [X] **P8** nd500x has no build-and-test CI job on push (only WASM and docs run); add one, as nd100x has.
  Repo: nd500x. Needs: -. Lane: EMU. from: coordinator 2026-12-11 (nd100x d80384f pin move).
  Done: nd500x 7a17560 (build-test.yml: Release -O3, ND500X_WERROR, ctest with stdin from /dev/null); its
  first run found cJSON missing for a parent that adds ndmonlib first, fixed in f2891f5; CI green.
- [X] **P9** nd500x -Werror build fails in its own code: `src/ndlib/ndlib_aout.c:355`, `ndlib_symbols.c:394`,
  `ndlib_dom.c:1011`; fix, then turn on ND500X_WERROR in the P8 CI job. Repo: nd500x. Needs: P8. Lane: EMU.
  from: coordinator 2026-12-11.
  Done: nd500x 7a17560; the three were the first of 33 files, all fixed at the cause (one real fault among
  them: the 256th CALL operand wrapped the 8-bit operand count and overwrote operand 0 in the list).
- [X] **P10** nd500x's DOM load refusals hold the host path (`src/mon/nd500_run.c` check_linked_segments,
  nd500_run_stage_dom_to: "DOM load failed: <path>"); sintranx prints them on the user's terminal. Say it in
  plain words without the path, with a test that fails first, as nd100x did for S75. Repo: nd500x, then
  nd100x and sintranx pins. Needs: -. Lane: EMU. from: BUGS S75.
  Done: nd500x 4a68893 (the four texts name the file; test_run_stops failed first), nd100x pin in 7bf0124.
  Done 2026-12-11: sintranx pins nd100x e08512a (nd500x 4c06e15 inside, which holds f2891f5) and ndmonlib
  81130da (the one that nd100x carries); make test 101 of 101; headless, a broken BAD.DOM prints
  `BAD.DOM: DOM load failed: BAD.DOM` (no host folder). BUGS S76 closed.
- [X] **P11** LED-NEW:DOM (the ND-500 screen editor) traps without end in sintranx and nd500x (44B at
  1 377143B, then 43B at 1 400404B) in a root with only LED-NEW:DOM and DDBTABLES-G06:VTM. Repo: nd500x,
  nd100x pin, sintranx pin. Needs: -. Lane: EMU. from: the sintranx desktop agent, 2026-12-12.
  Done 2026-12-12 (part): the cause is a missing file plus an nd500x CPU fault. With terminal type 6 LED opens
  DDBTABLES-E:VTM, then DDBTABLES-D:VTM (SINTRAN takes DDBTABLES-E11 by abbreviation; nd500x does too),
  prints `'DDBTABLES-D/E :VTM' FILE DOES NOT EXIST` and writes through a pointer that is 0. With the
  table there it reaches its screen on both lanes. The endless traps were nd500x: a protect violation inside
  the program's stack-underflow handler went to its PV handler again, though OTE is cleared there
  (ND-05.009.4 ch. 6, "forcing propagation to the mother domain"). Fixed in nd500x 56ef113 (test
  local_trap_gate failed first; fault_loop JUMPS changed to the manual's rule), nd100x pin fa20d13.
  RetroCore already refused this (CpuND500.Trap.cs, !pcb.InsideTrapHandler): no change there. Now LED
  ends with one protection violation. Lane 2 (LED-CONV:DOM, the same file, tables taken off the pack):
  same text, then SINTRAN ends it at the FIRST PV, 1 15052B, logical 0 24B, where nd500x still gives that
  PV to LED's handler. Measured why (ND500X_THADBG on lane 2): THA there is 0806011CH, the DOM header's, with
  an empty slot 36, while LED set THA itself with `THA:=` before (nd500x trace); so on lane 2 LED's own
  THA is gone by the time of the trap. Open: which is right - is THA reloaded from the domain at a monitor
  call or swap on a real machine? Not validated; ask before changing either lane. sintranx pin not moved.
  2026-12-12 (settled by the manual): ND-05.009.4 section 16.27: "Registers residing in the domain
  information table are modified whenever they are changed. These registers are loaded from the domain
  information table before execution is started." THA is one of them (Table 6, 266B). nd500x's THA:= wrote
  only the live register, and nd100x mfbus_bridge.c reloads THA from DIT 266B on every activation, so lane 2
  handed LED the header value back. Fixed in nd500x 443a20b (THA:= also writes DIT[CED] 266B; test tha_dit
  failed first), nd100x pin 2b818dc, RetroCore ThaSet the same (test TestND500_ThaLoadGoesToTheDit).
  Measured after: LED-CONV:DOM without the D/E tables, terminal type 6, on lane 2 and in nd500x --monitor
  gives the same: PV at 1 15052B and at 1 277645B and stack underflow at 1 27B to LED's handler (lane 2 THA
  0801D598H), then PV at 1 377143B, logical 0 14B, ends the program. With the tables LED reaches its screen.

## Phase Q - Later

Goal: recorded so the early design leaves room; not started before the phases above.
Needs: the phases named per todo.

- [ ] **Q1** (low priority) The real ND-500 monitor (ND-500:PROG / `ND name`): the ND-100 side of the link
  (MON 60B N500M) and the monitor's own calls, from the carve. sintranx runs as many virtual ND-5000 CPUs as
  it needs, one per :DOM: no swapper, no microcode load, no CPU-attach hardware; only the user-visible
  commands and calls. Repo: ndmonlib, sintranx. Needs: H3. Lane: -. from: PLAN 2026-12-09 "The real ND-500
  monitor"; memory "ND-500 monitor LOW pri"; owner's list 2026-12-10.
- [ ] **Q2** Virtual ND machines: full SINTRAN III machines inside sintranx, a VM manager, virtual cables and
  switches (plan-virtual-machines.md); 175B from inside a booted SINTRAN needs a DMAC patch (notes in
  `research`); NDIX comes in here as one more machine kind. Repo: sintranx. Needs: L4. Lane: -.
  from: PLAN 2026-12-09 "Later phase"; memory "sintranx virtual machines", "175B in a SINTRAN VM",
  "libwasmvm split decision".
- [ ] **Q3** Several monitors: what SDL3 gives first, then a way to tell a window which monitor to use.
  Repo: sintranx. Needs: -. Lane: -. from: PLAN 2026-12-09 "Later: several monitors".
- [ ] **Q4** A .snx chat client with a modern window: brainstorm and drawn mock-ups from the real 175B elements,
  the owner picks, then the element list. Repo: sintranx, ndchat. Needs: O1, M3. Lane: -.
  from: PLAN 2026-12-09 "A .snx chat client".
- [ ] **Q5** Sound in 175B (sample channels, volume, pitch; goal a MOD tracker app; YAML updated with the
  design) and event sounds with volumes per event in the Sound window. Plan only. Repo: sintranx,
  NDInsight. Needs: J5. Lane: -. from: PLAN 2026-12-09 "Later (low priority)" items.
- [ ] **Q6** sintranx as a Technostation: research first, starting with whether the Technovision software is
  in the archive (plan-technostation.md). Repo: sintranx. Needs: M3. Lane: -.
  from: PLAN 2026-12-09 "sintranx as a Technostation".
- [ ] **Q7** ND TCP/IP over XMSG answered with host sockets at that interface (lower priority, after M5).
  Repo: sintranx, ndmonlib. Needs: M5. Lane: -. from: PLAN 2026-12-09 "Two sintranx talking XMSG".
- [ ] **Q8** Open design questions from the modern-SINTRAN plan: how sintranx and RetroServer share users; the
  number range for the new graphics MON calls; SDL3 builds on Windows, macOS and the browser (not tried).
  Repo: sintranx. Needs: -. Lane: -. from: nd-lang plan-modern-sintran.md sections 4, 13; README
  "Current limitations".

## Parallel lanes

Each lane is a group of todos that can run at the same time as the other lanes, because it owns its own
files. One agent per lane at a time.

| Lane | Todos | Repository and the area it owns |
|---|---|---|
| CI | A1, A2, A5, A6 | ndmonlib build flags and the CI workflows of every repository |
| TERM | C3-C9, D7, G7, H9 | ndmonlib console and terminal driver, line editor, `mon_console*`, handlers 1B, 3B, 13B, 14B, 21B, 50B, 227B, 230B, 300B-303B, 336B, 503B, 511B |
| CMD | D2, D5, D6, D9, D10, D13, E1-E3, E6-E12, E14, I2, I6, K1, N1-N4 | ndmonlib `src/support/mon_command*.c`, `mon_mode.c`, `mon_batch.c`, `mon_binary.c`, `test/commands/` |
| XMSG | F1-F7, F9, F10, G3-G5, G10, G13, L1, L4, L5, M1-M4 | ndmonlib `mon_xmsg*`, `mon_xrout*`, `src/net`, `src/tadadm`, `src/cosmos`, 200B/512B/513B handlers; sintranx `src/net`, `src/tad`, `src/cosmos` |
| MON | B4, H1-H8, H10-H12, H14-H16 | ndmonlib `src/handlers` not named in TERM or XMSG, `src/core/mon_calling.c`, the call YAML (both copies), the MON catalogue |
| SX | A3, A4, B2, D4, D8, D11, D12, D15, D16, E4, E5, G9, H17, I1, I3-I5, J1-J6, K2, K3, L2, N5, N6, O1-O5, O7, O10, O11, O13 | sintranx everything except `src/net`, `src/tad`, `src/cosmos` |
| MEAS | E13, G11, I7, L6, M5 | nd-lang `docs/measurements/`, `tools/image/` command files, the lane-2 pack copies; edits no code |
| EMU | H13, K4, P1-P5, P8, P9 | nd100x, nd500x (and RetroCore's ND-500 CPU for P3) |
| TERMWEB | O6, O8, O9 | RetroTermWeb |
| WIRE | G1, G2, L3, F8 (libxmsg part) | libxmsg, by request to its owner session (the hdlcgw session); never edited from here |

Rules that keep the lanes apart:

1. **One agent per repository checkout at a time** (house rule: no worktrees, no copies). ndmonlib holds
   five lanes (CI, TERM, CMD, XMSG, MON share one checkout): their todos are queued, one ndmonlib agent at a
   time, and the lane decides only the order. Real parallel work comes from different repositories (SX,
   EMU, TERMWEB, WIRE) and from MEAS, which edits no code. A lane that needs another lane's file asks that
   lane's agent; it does not edit the file itself.
2. **ndmonlib is edited only in its own repository** (WSL `~/repos/ndmonlib`), committed and pushed there,
   CI checked, never inside a submodule copy in sintranx, nd100x or nd500x.
3. **Pins only move forward**, to a commit that is pushed and whose CI is green; the pin move is its own
   commit with the parent's tests run and the count read.
4. **Commits through a temporary index** on a freshly fetched origin branch when other sessions have
   uncommitted files in the checkout: commit only your own paths, never stash, never stage and leave, diff
   against origin before pushing, push only your own commits.
5. **Lane 2 and the D100 copy:** each agent runs its own private pack copy in a temporary folder, records
   the PID, stops it by PID, deletes the copy. The owner's own D100 is never used unless he says so.
6. **A shared file between lanes** (for example `mon_command.c` called by a MON handler): the lane named in
   the table owns it; the other lane's todo waits or goes through that lane.
7. **Each finished todo** is marked `[X]` here with its Done line in the same sintranx commit (or the first
   sintranx commit after the work in another repository), and the matching row is deleted in the nd-lang
   list it came from.

## Implementation tree

Status by colour and by the mark in each box: `[X]` done (green), `[_]` started (yellow), `[ ]` not started
(grey). An arrow runs from a todo to the todo whose "Needs:" names it. The first graph shows the phases
and the phase-level Needs; then one graph per phase, where a todo of another phase that is needed is drawn
too, with its phase letter in front. Generated from the todo lines; keep it in step when a status or a
Needs changes.

### Phases

```mermaid
flowchart TD
    phA["[_] A - CI green and shared rules: 1 done, 0 started, 5 open"]:::started
    phB["[_] B - A test sintranx for the owner: 3 done, 2 started, 2 open"]:::started
    phC["[_] C - Terminal input and the line editor, shared in ndmonlib: 4 done, 4 started, 1 open"]:::started
    phD["[_] D - Sessions per terminal, batch and ESCAPE: 3 done, 3 started, 9 open"]:::started
    phE["[_] E - Command parsing at 100 and every SINTRAN command: 0 done, 7 started, 7 open"]:::started
    phF["[_] F - XMSG kernel pieces: 1 done, 0 started, 10 open"]:::started
    phG["[_] G - CONNECT-TO and the COSMOS file server against real SINTRAN: 1 done, 2 started, 10 open"]:::started
    phH["[_] H - Monitor calls that stop real programs: 1 done, 3 started, 13 open"]:::started
    phI["[_] I - Directories, disc images and the file apps: 0 done, 1 started, 6 open"]:::started
    phJ["[ ] J - The Control Panel: 0 done, 0 started, 6 open"]:::open
    phK["[ ] K - Printing over XMSG/COSMOS: 0 done, 0 started, 4 open"]:::open
    phL["[ ] L - Links further out: 0 done, 0 started, 6 open"]:::open
    phM["[ ] M - TADADM, chat and the other XMSG services: 0 done, 0 started, 5 open"]:::open
    phN["[_] N - RT programs and segments: 0 done, 1 started, 5 open"]:::started
    phO["[ ] O - Desktop, form controls, terminal emulation, Inspector: 0 done, 0 started, 14 open"]:::open
    phP["[_] P - Emulator work sintranx depends on: 2 done, 4 started, 4 open"]:::started
    phQ["[ ] Q - Later: 0 done, 0 started, 8 open"]:::open
    phA --> phB
    phA --> phC
    phC --> phD
    phA --> phD
    phC --> phE
    phA --> phE
    phA --> phF
    phF --> phG
    phA --> phH
    phE --> phI
    phO --> phJ
    phI --> phJ
    phF --> phK
    phJ --> phK
    phG --> phL
    phF --> phM
    phE --> phN
    phA --> phO
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase A - CI green and shared rules

```mermaid
flowchart TD
    subgraph phaseA["Phase A"]
        tA1["[X] A1 Fix the Release -O3 -Werror"]:::done
        tA2["[ ] A2 After each push in any lane, check the"]:::open
        tA3["[_] A3 S5 the sanitizer build of the app"]:::started
        tA4["[ ] A4 S16 and S30 a run ended with signal 9"]:::open
        tA5["[ ] A5 ndmonlib M49 testfiletable left its"]:::open
        tA6["[ ] A6 No lane-2 comparison in GitHub CI while"]:::open
    end
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase B - A test sintranx for the owner

```mermaid
flowchart TD
    subgraph otherB["needed from other phases"]
        tA1["[X] A1"]:::done
        tF3["[ ] F3"]:::open
    end
    subgraph phaseB["Phase B"]
        tB1["[X] B1 One sintranx built from master in its"]:::done
        tB2["[_] B2 A user-like sweep of the test sintranx"]:::started
        tB3["[X] B3 The 83 stand-alone BPUN programs not"]:::done
        tB4["[_] B4 The four products, installed as on the"]:::started
        tB5["[X] B5 S75 the lines around an ND-100"]:::done
        tB6["[X] B6 The error-device report for a program"]:::done
        tB7["[X] B7 Where a faults dump file goes"]:::done
        tB8["[X] B8 No dump line on the users screen"]:::done
        tB9["[_] B9 The error-device report of the other"]:::started
    end
    tA1 --> tB1
    tF3 --> tB4
    tB6 --> tB9
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase C - Terminal input and the line editor, shared in ndmonlib

```mermaid
flowchart TD
    subgraph otherC["needed from other phases"]
        tA1["[X] A1"]:::done
    end
    subgraph phaseC["Phase C"]
        tC1["[X] C1 The SINTRAN line editor is in ndmonlib"]:::done
        tC2["[X] C2 ndmonlib M112, what is left after"]:::done
        tC3["[_] C3 S65 what is left of SINTRANs EDIT at"]:::started
        tC4["[X] C4 nd-lang BUGS P44 a line sent in one"]:::done
        tC5["[X] C5 S26 a typed letter becomes a capital"]:::done
        tC6["[ ] C6 ndmonlib M35, M36, M96, M92, M88, M6"]:::open
        tC7["[_] C7 ndmonlib M87, the part left 227B"]:::started
        tC8["[_] C8 ndmonlib M66 336B on the ND-100 carries"]:::started
        tC9["[_] C9 Per terminal, the terminal words"]:::started
    end
    tA1 --> tC1
    tC1 --> tC2
    tC1 --> tC3
    tC1 --> tC4
    tC1 --> tC5
    tC1 --> tC6
    tC1 --> tC8
    tC3 --> tC9
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase D - Sessions per terminal, batch and ESCAPE

```mermaid
flowchart TD
    subgraph otherD["needed from other phases"]
        tA1["[X] A1"]:::done
        tC1["[X] C1"]:::done
    end
    subgraph phaseD["Phase D"]
        tD1["[X] D1 Measure the batch job headings second"]:::done
        tD13["[ ] D13 The system title the batch headings"]:::open
        tD2["[ ] D2 Batch forms not measured nd-lang"]:::open
        tD3["[X] D3 What real SINTRAN does when an initial"]:::done
        tD4["[X] D4 Per-user settings kept across a restart"]:::done
        tD5["[_] D5 Terminal memory, what is left after"]:::started
        tD6["[ ] D6 STOP-TERMINAL by SYSTEM of a terminal"]:::open
        tD7["[ ] D7 ESCAPE into a user escape handler 300B"]:::open
        tD8["[X] D8 104B wait wake"]:::done
        tD9["[ ] D9 ndmonlib M94 DISABLE- and"]:::open
        tD10["[ ] D10 ndmonlib M55, M53, M81, M60 sessions"]:::open
        tD11["[X] D11 S23 a monitor call that never returns"]:::done
        tD12["[ ] D12 Terminal output of a sintranx service"]:::open
        tD14["[X] D14 Initial commands that fail, as lane 2"]:::done
        tD15["[_] D15 Terminal 1 the console where it is not"]:::started
        tD16["[X] D16 The console window as the owner decided"]:::done
    end
    tA1 --> tD1
    tA1 --> tD3
    tA1 --> tD4
    tA1 --> tD5
    tA1 --> tD6
    tC1 --> tD7
    tA1 --> tD9
    tA1 --> tD10
    tA1 --> tD11
    tA1 --> tD12
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase E - Command parsing at 100 and every SINTRAN command

```mermaid
flowchart TD
    subgraph otherE["needed from other phases"]
        tA1["[X] A1"]:::done
        tC1["[X] C1"]:::done
        tD2["[ ] D2"]:::open
    end
    subgraph phaseE["Phase E"]
        tE1["[_] E1 The S3CP carve list and the comparison"]:::started
        tE2["[_] E2 The command table as data, lookup and"]:::started
        tE3["[ ] E3 ndmonlib M99 and M100 the open parts of"]:::open
        tE4["[X] E4 Bare name runs DOM too, after the real"]:::done
        tE5["[_] E5 TAB completion of programs in the"]:::started
        tE6["[_] E6 SET-LOCAL-MODE measure on lane 2 and"]:::started
        tE7["[_] E7 The partly-done commands, each to Done"]:::started
        tE8["[_] E8 File and user commands, partly done"]:::started
        tE9["[ ] E9 File and user commands not built"]:::open
        tE10["[ ] E10 Program, terminal and system commands"]:::open
        tE11["[_] E11 Batch and remote-queue commands not"]:::started
        tE12["[_] E12 Operator commands partly done ndmonlib"]:::started
        tE13["[_] E13 The manual-differences list nd-lang"]:::started
        tE14["[ ] E14 ndmonlib M9 70B CallCommand only"]:::open
    end
    tA1 --> tE1
    tE1 --> tE2
    tE1 --> tE3
    tE2 --> tE4
    tC1 --> tE5
    tE2 --> tE6
    tE2 --> tE7
    tE2 --> tE8
    tE2 --> tE9
    tE2 --> tE10
    tD2 --> tE11
    tE2 --> tE12
    tE7 --> tE13
    tE6 --> tE14
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase F - XMSG kernel pieces

```mermaid
flowchart TD
    subgraph otherF["needed from other phases"]
        tA1["[X] A1"]:::done
        tM3["[ ] M3"]:::open
    end
    subgraph phaseF["Phase F"]
        tF1["[ ] F1 XMSG library steps 0-2 in ndmonlib no"]:::open
        tF2["[ ] F2 ndmonlib M59 every 200B function and"]:::open
        tF3["[ ] F3 XROUT XSCRS as a client without"]:::open
        tF4["[ ] F4 ndmonlib M85, M86, M69, M70, M89, M68"]:::open
        tF5["[ ] F5 The XMSG tools case of a name for the"]:::open
        tF6["[ ] F6 XMSG systems and routes set by a"]:::open
        tF7["[ ] F7 ndmonlib plan-xmsg.md step 10 the"]:::open
        tF8["[ ] F8 XMSG library steps 3-5 move the kernel"]:::open
        tF9["[ ] F9 XMSG library steps 6-7 and open"]:::open
        tF10["[ ] F10 A MON call that waits gives the kernel"]:::open
        tF11["[X] F11 A remote LIST-FILES or COPY-FILE held"]:::done
    end
    tA1 --> tF1
    tA1 --> tF2
    tF2 --> tF3
    tF2 --> tF4
    tF2 --> tF5
    tF2 --> tF6
    tF6 --> tF7
    tF1 --> tF8
    tM3 --> tF8
    tF8 --> tF9
    tF2 --> tF10
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase G - CONNECT-TO and the COSMOS file server against real SINTRAN

```mermaid
flowchart TD
    subgraph otherG["needed from other phases"]
        tC1["[X] C1"]:::done
        tF2["[ ] F2"]:::open
    end
    subgraph phaseG["Phase G"]
        tG1["[X] G1 A message to a closed port ends the"]:::done
        tG2["[_] G2 Link faults from the RetroServer run a"]:::started
        tG3["[ ] G3 COSMOS file server and client against"]:::open
        tG4["[_] G4 The built-in file server service FASERV"]:::started
        tG5["[ ] G5 The COSMOS client COPY-FILE/LIST-FILES"]:::open
        tG6["[ ] G6 The FILE-TRANSFER program NDs own, or"]:::open
        tG7["[_] G7 The CR LF after a command typed at C-T"]:::started
        tG8["[X] G8 What SINTRAN prints with the"]:::done
        tG13["[ ] G13 The COSMOS clients error texts, as"]:::open
        tG9["[_] G9 Not tested although the ND program does"]:::started
        tG10["[ ] G10 TADADMs FD poll 57.00-57.07 s here"]:::open
        tG11["[_] G11 XMSG to another system, measured"]:::started
        tG12["[ ] G12 For RetroIO sent to its session, not"]:::open
        tG14["[X] G14 Programs run on a TAD inside a"]:::done
    end
    tG1 --> tG2
    tG1 --> tG3
    tG3 --> tG4
    tG3 --> tG5
    tG3 --> tG6
    tC1 --> tG7
    tG5 --> tG13
    tG3 --> tG9
    tG9 --> tG14
    tF2 --> tG10
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase H - Monitor calls that stop real programs

```mermaid
flowchart TD
    subgraph otherH["needed from other phases"]
        tA1["[X] A1"]:::done
        tN1["[_] N1"]:::started
        tC1["[X] C1"]:::done
    end
    subgraph phaseH["Phase H"]
        tH1["[_] H1 MON 205B from an ND-100 program"]:::started
        tH2["[X] H2 220B DirectOpen by SYSTEM or RT on"]:::done
        tH3["[_] H3 MON 60B, 347B with no ND-100 form"]:::started
        tH4["[_] H4 343B function 2B index 22B a live count"]:::started
        tH5["[X] H5 MON 151B the work part monwork151B 7"]:::done
        tH6["[_] H6 122B ReserveResource from an ND-100"]:::started
        tH7["[X] H7 323B SegmentOverlay, what still stops a"]:::done
        tH18["[X] H18 343B function 6B index 42B subindex 1B"]:::done
        tH19["[X] H19 SERVER-ADM and P-BACKUP-SERV-I make no"]:::done
        tH20["[_] H20 The H19 sweep against lane 2 what differs"]:::started
        tH8["[_] H8 215B GetObjectEntry of a LINK file"]:::started
        tH13["[ ] H13 Find a :LINK file and what reads it"]:::open
        tH9["[X] H9 50B OpenFile with the name read from"]:::done
        tH10["[X] H10 104B SuspendProgram unit type 0 from an"]:::done
        tH11["[_] H11 244B GetDirEntry for directory index 1"]:::started
        tH12["[_] H12 321B function 7 after a program that"]:::started
        tH13["[_] H13 The loader refusals L1-L5 33 BPUN with"]:::started
        tH14["[_] H14 The ND-100 forms of the measured"]:::started
        tH15["[ ] H15 File layer leftovers ndmonlib M48 and"]:::open
        tH16["[ ] H16 The MON catalogue JSON of every call"]:::open
        tH17["[ ] H17 S28 and S39 CPU time of ND-500 programs"]:::open
    end
    tA1 --> tH1
    tA1 --> tH2
    tA1 --> tH3
    tA1 --> tH4
    tA1 --> tH5
    tA1 --> tH6
    tN1 --> tH7
    tA1 --> tH8
    tH13 --> tH8
    tC1 --> tH9
    tA1 --> tH10
    tA1 --> tH11
    tH1 --> tH12
    tH2 --> tH12
    tH3 --> tH12
    tH4 --> tH12
    tH5 --> tH12
    tH6 --> tH12
    tH4 --> tH18
    tH6 --> tH19
    tH19 --> tH20
    tH7 --> tH12
    tH8 --> tH12
    tH9 --> tH12
    tH10 --> tH12
    tH11 --> tH12
    tA1 --> tH14
    tA1 --> tH15
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase I - Directories, disc images and the file apps

```mermaid
flowchart TD
    subgraph otherI["needed from other phases"]
        tE2["[_] E2"]:::started
        tG5["[ ] G5"]:::open
    end
    subgraph phaseI["Phase I"]
        tI1["[_] I1 ENTER-DIRECTORY / RELEASE-DIRECTORY"]:::started
        tI2["[ ] I2 LIST-DIRECTORIES-ENTERED"]:::open
        tI3["[X] I3 A menu bar drop-down menus inside app"]:::done
        tI4["[ ] I4 File browser a selector for DIRECTORY"]:::open
        tI5["[ ] I5 ND Commander a two-pane file manager"]:::open
        tI6["[ ] I6 For .IMG directories CREATE-, RENAME"]:::open
        tI7["[ ] I7 UNLOCK-DIRECTORY"]:::open
        tI8["[ ] I8 221B CreateFile with a start page on"]:::open
    end
    tE2 --> tI1
    tI1 --> tI2
    tI1 --> tI4
    tI3 --> tI4
    tG5 --> tI4
    tI4 --> tI5
    tI1 --> tI6
    tI1 --> tI8
    tI1 --> tI7
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase J - The Control Panel

```mermaid
flowchart TD
    subgraph otherJ["needed from other phases"]
        tO1["[ ] O1"]:::open
        tF6["[ ] F6"]:::open
    end
    subgraph phaseJ["Phase J"]
        tJ1["[X] J1 The Control Panel window with icons"]:::done
        tJ2["[_] J2 Network window the XMSG system number"]:::started
        tJ3["[X] J3 Users window create/delete, password"]:::done
        tJ4["[_] J4 Services window every service on/off"]:::started
        tJ5["[_] J5 Terminals window number, type for VTM"]:::started
        tJ6["[_] J6 Question boxes the lock and password"]:::started
        tJ7["[X] J7 Version on the task bar and About"]:::done
    end
    tO1 --> tJ1
    tJ1 --> tJ2
    tF6 --> tJ2
    tJ1 --> tJ3
    tJ1 --> tJ4
    tJ1 --> tJ5
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase K - Printing over XMSG/COSMOS

```mermaid
flowchart TD
    subgraph otherK["needed from other phases"]
        tE2["[_] E2"]:::started
        tJ1["[X] J1"]:::done
    end
    subgraph phaseK["Phase K"]
        tK1["[ ] K1 Measure the spooling commands on lane"]:::open
        tK2["[ ] K2 The print queue manager app and the"]:::open
        tK3["[ ] K3 Print output per printer a file or a"]:::open
        tK4["[ ] K4 Printing in the emulators nd100x"]:::open
    end
    tE2 --> tK1
    tK1 --> tK2
    tJ1 --> tK2
    tK2 --> tK3
    tK3 --> tK4
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase L - Links further out

```mermaid
flowchart TD
    subgraph otherL["needed from other phases"]
        tG3["[ ] G3"]:::open
        tM3["[ ] M3"]:::open
        tF6["[ ] F6"]:::open
    end
    subgraph phaseL["Phase L"]
        tL1["[ ] L1 sintranx - RetroServer CONNECT-TO with"]:::open
        tL2["[ ] L2 Telnet log-in MTAD terminals via the"]:::open
        tL3["[ ] L3 Ethernet XMSG over the COSMOS Ethernet"]:::open
        tL4["[ ] L4 Two sintranx joined two kernels by a"]:::open
        tL5["[ ] L5 The proof chat across a trunk, to"]:::open
        tL6["[ ] L6 XMSG-COMMAND how it sets up HDLC and"]:::open
    end
    tG3 --> tL1
    tG3 --> tL2
    tG3 --> tL3
    tG3 --> tL4
    tL1 --> tL5
    tL4 --> tL5
    tM3 --> tL5
    tF6 --> tL6
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase M - TADADM, chat and the other XMSG services

```mermaid
flowchart TD
    subgraph otherM["needed from other phases"]
        tF2["[ ] F2"]:::open
        tN2["[ ] N2"]:::open
    end
    subgraph phaseM["Phase M"]
        tM1["[ ] M1 TADADM and SINTRANs TAD driver copied"]:::open
        tM2["[ ] M2 CONNECT-TO to the local machine with"]:::open
        tM3["[ ] M3 Chat server, server monitor and chat"]:::open
        tM4["[ ] M4 User environment UE1 and the SIBAS"]:::open
        tM5["[ ] M5 ND TCP/IP measure first - run real ND"]:::open
    end
    tF2 --> tM1
    tM1 --> tM2
    tF2 --> tM3
    tN2 --> tM3
    tM1 --> tM4
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase N - RT programs and segments

```mermaid
flowchart TD
    subgraph otherN["needed from other phases"]
        tE2["[_] E2"]:::started
    end
    subgraph phaseN["Phase N"]
        tN1["[_] N1 Reentrant programs quick form a name"]:::started
        tN2["[ ] N2 RT programs RT and ABORT by name, the"]:::open
        tN3["[_] N3 LIST-RT-PROGRAMS, LIST-RT-ACCOUNT"]:::started
        tN4["[ ] N4 The RT loader and real segments"]:::open
        tN5["[ ] N5 S59 under valgrind the prompt lands"]:::open
        tN6["[ ] N6 The fixed number of ND-100 and ND-500"]:::open
    end
    tE2 --> tN1
    tN1 --> tN2
    tN2 --> tN3
    tN2 --> tN4
    tN2 --> tN5
    tN2 --> tN6
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase O - Desktop, form controls, terminal emulation, Inspector

```mermaid
flowchart TD
    subgraph otherO["needed from other phases"]
        tM3["[ ] M3"]:::open
    end
    subgraph phaseO["Phase O"]
        tO1["[ ] O1 Standard form controls as new 175B"]:::open
        tO2["[X] O2 S42 MCP tools still needed"]:::done
        tO3["[X] O3 Terminal windows can be resized the"]:::done
        tO4["[X] O4 Task manager each new part adds itself"]:::done
        tO5["[ ] O5 The overview pictures missing window"]:::open
        tO6["[_] O6 The on-screen keyboard window has no"]:::started
        tO7["[X] O7 S15 LED prints its screen control as"]:::done
        tO8["[ ] O8 NOTIS-BG graphics test when"]:::open
        tO9["[ ] O9 TDV 1200 in the console windows"]:::open
        tO10["[_] O10 Inspector a read-only start-menu tool"]:::started
        tO11["[X] O11 The Services and Users tools question"]:::done
        tO12["[ ] O12 S55, S56, S57 the graphics tests are"]:::open
        tO13["[ ] O13 S29 a line longer than 80 columns is"]:::open
        tO14["[ ] O14 The screen library for chat type into"]:::open
    end
    tM3 --> tO1
    tO8 --> tO5
    tO2 --> tO11
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase P - Emulator work sintranx depends on

```mermaid
flowchart TD
    subgraph phaseP["Phase P"]
        tP1["[_] P1 nd100x console text sometimes never"]:::started
        tP2["[X] P2 nd100x P27 nd120tpepipe sometimes stops"]:::done
        tP3["[_] P3 nd500x P7 ENTS past the top of the"]:::started
        tP4["[_] P4 nd-lang H18, DCL31 loops on both lanes"]:::started
        tP5["[_] P5 nd500xs instruction test file and"]:::started
        tP6["[X] P6 nd500x inside nd100x is built without"]:::done
        tP7["[ ] P7 The .snx runtime for wasm32 with the"]:::open
        tP8["[X] P8 nd500x has no build-and-test CI job"]:::done
        tP9["[X] P9 nd500x -Werror build fails in its own"]:::done
        tP10["[X] P10 nd500xs DOM load refusals hold the"]:::done
        tP11["[X] P11 LED-NEW traps without end in"]:::done
    end
    tP8 --> tP9
    classDef done fill:#d4edda,stroke:#1e7e34,color:#0b3d17
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```

### Phase Q - Later

```mermaid
flowchart TD
    subgraph otherQ["needed from other phases"]
        tH3["[_] H3"]:::started
        tL4["[ ] L4"]:::open
        tO1["[ ] O1"]:::open
        tM3["[ ] M3"]:::open
        tJ5["[_] J5"]:::started
        tM5["[ ] M5"]:::open
    end
    subgraph phaseQ["Phase Q"]
        tQ1["[ ] Q1 low priority The real ND-500 monitor"]:::open
        tQ2["[ ] Q2 Virtual ND machines full SINTRAN III"]:::open
        tQ3["[ ] Q3 Several monitors what SDL3 gives first"]:::open
        tQ4["[ ] Q4 A .snx chat client with a modern window"]:::open
        tQ5["[ ] Q5 Sound in 175B sample channels, volume"]:::open
        tQ6["[ ] Q6 sintranx as a Technostation research"]:::open
        tQ7["[ ] Q7 ND TCP/IP over XMSG answered with host"]:::open
        tQ8["[ ] Q8 Open design questions from the"]:::open
    end
    tH3 --> tQ1
    tL4 --> tQ2
    tO1 --> tQ4
    tM3 --> tQ4
    tJ5 --> tQ5
    tM3 --> tQ6
    tM5 --> tQ7
    classDef started fill:#fff3cd,stroke:#b8860b,color:#5c4400
    classDef open fill:#f8f9fa,stroke:#6c757d,color:#212529
```
