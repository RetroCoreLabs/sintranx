# sintranx plan

Next: the task manager window.

Outstanding work only; finished items are deleted. The overall plan and its background are in
nd-lang `docs/plan-modern-sintran.md`.

## Desktop

- **Task manager** window: lists everything that runs, in groups:
  - user apps: each terminal and the program running in it, per user;
  - RT programs;
  - system parts that no user started: the kernel thread (MON calls), the file system,
    COSMOS, XMSG and the other services.
- **Remote users**: users who log in over SSH or telnet appear in the task manager with their
  sessions and programs, like the local windows.
- Ideas, to be refined as the system grows (owner, 2026-12-01).

## Shell

- **TAB completion of programs** in the directory (commands complete already).
- **When a program runs** (:BPUN, :PROG, :PSEG/:DSEG, :DOM and other binaries), its terminal
  reads and writes behave as SINTRAN III's (ndmonlib's terminal driver), not as the shell's.
- Program completion needs the file system in the core; until then TAB completes commands only.

## Later phase: virtual ND machines

Full SINTRAN III machines inside sintranx, a VM manager, virtual cables for XMSG lines and
virtual switches for ethernet: `plan-virtual-machines.md`. Not early; the early work keeps room
for it (a VM console window kind, a start menu item, a task manager group).

## Waiting on the nd-lang session

- The run-one-program call in nd100x and nd500x (`emulator-run-program-request.md`).
