# sintranx plan

Next: the basic commands (owner, 2026-12-02): nd-lang measures LIST-FILES, COPY-FILE,
(USER)NAME:TYPE names with the program-finding rules, ENTER/LOGOUT/WHO-IS-ON on lane 2 and
builds them in ndmonlib; sintranx moves its pin and wires each into `sx_session_command`.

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

## Kernel

- **A MON call that waits** (a terminal read with no key typed) must give the kernel thread
  back and be resumed when its key comes, as SINTRAN III sets a waiting program aside
  (BUGS.md S6). Needed before two programs can run at once.

## Waiting on the nd-lang session

- nd500x inside nd100x is still built without its MON libraries (ND500X_WITH_NDMON=OFF);
  nd-lang to switch it on when the parent has a `mon` target.
- One library call in nd100x (and nd500x) that sets up the machine exactly as `--shell` does,
  so sintranx does not copy front-end code (asked 2026-12-01). Running :PROG/:BPUN/:DOM waits
  on it.
