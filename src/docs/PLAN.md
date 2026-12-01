# sintranx plan

Next: build ndmonlib into sintranx and start the one SINTRAN core (MonSystem) on the kernel
thread; then running programs once nd-lang delivers the run-one-program libraries.

Outstanding work only; finished items are deleted. The overall plan and its background are in
nd-lang `docs/plan-modern-sintran.md`.

## Desktop

- **Task manager**: shows the task list (start menu, "Task manager"). Each new part adds
  itself to `system/tasks.h` when it starts: the kernel thread, the file system, COSMOS, XMSG,
  RT programs. The program a terminal runs replaces "shell" in its row. A list longer than
  25 rows needs scrolling.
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
