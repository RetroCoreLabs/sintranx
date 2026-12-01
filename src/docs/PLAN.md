# sintranx plan

Next: the modern shell line (history, cursor keys, TAB completion), then the start menu and
the task manager.

Outstanding work only; finished items are deleted. The overall plan and its background are in
nd-lang `docs/plan-modern-sintran.md`.

## Desktop

- **Start menu** on the taskbar: starts programs. Only "Console" (a terminal) for now.
- **Task manager** window: lists everything that runs, in groups:
  - user apps: each terminal and the program running in it, per user;
  - RT programs;
  - system parts that no user started: the kernel thread (MON calls), the file system,
    COSMOS, XMSG and the other services.
- **Remote users**: users who log in over SSH or telnet appear in the task manager with their
  sessions and programs, like the local windows.
- Ideas, to be refined as the system grows (owner, 2026-12-01).

## Shell

- **Modern line editing** (owner, 2026-12-01): history with arrow up/down, backspace,
  Delete, arrow left/right; TAB completes command names and the programs in the directory.
  The shell's own line is sintranx's, not SINTRAN III's.
- **When a program runs** (:BPUN, :PROG, :PSEG/:DSEG, :DOM and other binaries), its terminal
  reads and writes behave as SINTRAN III's (ndmonlib's terminal driver), not as the shell's.
- Program completion needs the file system in the core; until then TAB completes commands only.

## Waiting on the nd-lang session

- The run-one-program call in nd100x and nd500x (`emulator-run-program-request.md`).
