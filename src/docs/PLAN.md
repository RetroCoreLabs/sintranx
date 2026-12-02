# sintranx plan

Next: native programs, the file browser and system settings (owner, 2026-12-02):
[plan-native-apps.md](plan-native-apps.md), step 1. The basic commands from nd-lang are in.

Outstanding work only; finished items are deleted. The overall plan and its background are in
nd-lang `docs/plan-modern-sintran.md`.

## Desktop

- **Task manager**: shows the task list (start menu, "Task manager"). Each new part adds
  itself to `system/tasks.h` when it starts: the kernel thread, the file system, COSMOS, XMSG,
  RT programs. The program a terminal runs replaces "shell" in its row. A list longer than
  25 rows needs scrolling.
- **Remote users**: ssh is there ([ssh-server.md](ssh-server.md)); left: telnet and public
  keys. Size (80 x 25) and national characters wait for the windows to have them.
- Ideas, to be refined as the system grows (owner, 2026-12-01).

## Terminal emulation (after the editor and graphics; owner, 2026-12-02)

- The terminal window needs VT100 (terminal type 6) or, better, TDV 2200 (terminal type 93), and the
  virtual keyboard. Window size: 80 x 25 for TDV, 80 x 24 for VT100. Today it is plain text
  80 x 24 (BUGS S15).
- The TDV emulation in C: an agent of its own, from the RetroTermWeb repository.

## Inspector: the debugger tool for SYSTEM (owner, 2026-12-02)

"we shluld add some debug windows in sintranx for system, to list all structures and have a waut to
navigate the structure arrays or listings  - visually". After the subsystems and the log-in sessions, as their
records are among the things shown. Not designed yet; the first thoughts:

- A start menu row "Inspector" (owner: "should be a debugger tool available on on the start menu,
  maybe called Inspector"), for the admin group (first only SYSTEM); read only.
- A list of the structures on the left, the entries of the chosen one in the middle, the fields of
  the chosen entry on the right; a field that points at another entry leads to it, and back.
- Visually: the structures are drawn as boxes with lines to what they point at, an array as a row of
  numbered cells; a click on a box or cell goes into it, with a way back. The lists above are the
  same data as text. The drawing waits for the drawing areas of the window call (W5, W7).
- Shown: the SINTRAN records of ndmonlib (system, sessions, programs, open files, reservations), the
  sintranx records (log-in sessions, program records, subsystems, task list, window call objects and
  event queues, kernel queue).
- The kernel's records are read on the kernel thread and copied out, never read from the window's
  thread. Numbers octal by default, as in the ND tools.
- Each structure describes its own fields in one table in its own folder; the window knows no
  structure by name. The same tables serve an MCP tool.

## Shell

- **TAB completion of programs** in the directory (commands complete already).
- **When a program runs** (:BPUN, :PROG, :PSEG/:DSEG, :DOM and other binaries), its terminal
  reads and writes behave as SINTRAN III's (ndmonlib's terminal driver), not as the shell's.
- Program completion needs the file system in the core; until then TAB completes commands only.

## Later phase: virtual ND machines

Full SINTRAN III machines inside sintranx, a VM manager, virtual cables for XMSG lines and
virtual switches for ethernet: `plan-virtual-machines.md`. Not early; the early work keeps room
for it (a VM console window kind, a start menu item, a task manager group).

## Kernel

- **A MON call that waits** (a terminal read with no key typed) must give the kernel thread
  back and be resumed when its key comes, as SINTRAN III sets a waiting program aside
  (BUGS.md S6). Needed before two programs can run at once.

## Waiting on the nd-lang session

- Moving the nd500x pin to the many-machines work (nd-lang, 2026-12-02; steps 7 and 8 not pushed
  then): code that reaches a program's memory or registers outside `nd500_mon_glue_call` first binds
  the trap store (`nd500_trap_bind`, and back). `subsys/nd500`'s window call memory runs inside the
  glue; check every place. One machine a run then: plan-many-cpus step 9.
- `mon_session_end(session)` (ndmonlib 5991e81) is called on the kernel thread when a terminal ends.
  It does not set the stop flag: set the run's stop flag first, then the wait counter, then call it.
  The record stays until the program's thread has ended.

- When the nd100x pin moves past the crash dumps, `run/run.c` handles the new endings
  ND100_RUN_FAULT, ND100_RUN_INPUT_ENDED and ND100_RUN_WATCHPOINT, which were
  ND100_RUN_MON_STOP until then (nd-lang, 2026-12-02).

- nd500x inside nd100x is still built without its MON libraries (ND500X_WITH_NDMON=OFF);
  nd-lang to switch it on when the parent has a `mon` target.
- One library call in nd100x (and nd500x) that sets up the machine exactly as `--shell` does,
  so sintranx does not copy front-end code (asked 2026-12-01). Running :PROG/:BPUN/:DOM waits
  on it.
