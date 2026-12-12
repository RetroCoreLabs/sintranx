# Plan: what is left of the crash dumps

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

**Next:** step 1 - sintranx takes the dump: its `mon_enter` for the ND-100 run, the notice, the list.

A program that faults for ever is ended, and a program that a fault ended leaves a dump (nd500x and nd100x,
shells and run libraries), which both emulators' debuggers open, also from VS Code (`vscode-npl/README.md`). How it works: ndmonlib `docs/dump-files.md`; nd500x and nd100x
`docs/RUN-PROGRAM-LIBRARY.md`. What was measured: `measurements/crash-dump-2026-12-02.md`. This plan holds
what is not built. "Inference" marks what was not seen directly.

## 1. Opening a dump

| Where | What |
|---|---|
| sintranx | the report in a window, and the list in the task manager; "program ended, dump LED-NEW-001" after the stop text |

## 2. Open points

- **The older guard of 501 identical traps** (nd500x `src/cpu/cpu.c`) still ends a program that repeats one
  fault, with the plain ending `ND500_RUN_FAULT`, and it does not look at progress: a program that takes the same fault
  501 times and goes on each time is ended too (inference). Removing it is the owner's to say.
- **RetroCore's ND-500 CPU:** the rule lives where a program is run (the run library's setting, the ending and its
  text). RetroCore has no such library, so nothing was changed there. When it gets one, the rule goes with it.
- **ND-100 call chain:** a dump names the stop only, and the debugger shows that one frame. A chain exists when the program has C debug information.
- **ND-500 names:** frames are addresses; names and lines need the map file, which the debugger has.
- **The last instruction addresses of an ND-100** are in a dump only when the instruction ring is on.
- **PROG has no size, date or hash of the program file:** the run library knows the name only.
- Known limit of the fault measure: a program that leaves its handler by a jump and then takes 1,000 fatal traps,
  each within 10,000 instructions of the one before and with no input, is ended wrongly. A loop longer than 10,000
  instructions between faults, or one that reads a file each turn, is not seen.
- **Native (`snx`) programs:** PROG, STOP, FILE, SESS, MONC, CONS and VERS are the same; REGS, CALL and MEM depend on how a
  native program runs, which is open in sintranx `plan-native-apps.md`.
- The type-ahead and typed input are not blocks of their own, but both can be in the memory. A dump is
  never sent anywhere.

## 3. Steps

Sizes: S up to half a day, M one to two days, L three to five days (guesses).

1. **sintranx** (M, its own session): the new endings of `Nd100RunEnd`; `mon_enter` for both run libraries; the
   notice and the list; `*_RUN_STOP_DUMP` from the task manager for a hung program. Tests: two sessions, one killed, the
   other runs on; ending the app during a dump.
2. **Native programs**, after sintranx decides how they run.

## 4. Owner decisions (2026-12-02)

1. Dumps go in the user's own SINTRAN folder, readable only by that user, as a file of type DUMP.
2. Everything the program could reach is saved, at most 32 MB.
3. ESCAPE and a program that ends itself with a file error make no dump.
4. The last 10 of each user are kept, the oldest deleted by itself (part of the answer to 2).
