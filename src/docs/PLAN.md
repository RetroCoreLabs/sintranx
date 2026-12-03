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
  same data as text. The drawing uses the drawing areas of the window call.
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

## TADADM and CONNECT-TO (as soon as XMSG is up; owner, 2026-12-02)

"we shoukd queue up that we need to het tadadm to work as soon as we have xmsg up and running, then
connect-to can connect to local machine or over the network, and we could probably learn what tadadm
running as a rt program needs to be able to work. maybe we should analyse tadadm and connect to and
thei mon usage asap afer xmsg is implemented."

In order, the first one straight after XMSG works:

1. Analyse TADADM and CONNECT-TO: every monitor call each makes, with which parameters, and what the RT
   program TADADM needs from the system (RT description, segments, priority, its XMSG ports, the TAD
   device numbers and data fields). From the real programs (carve, disassembly, a run under lane 2) and the
   manuals; what is missing in ndmonlib is listed call by call.
2. What that says about RT programs in general goes into [plan-rt-services.md](plan-rt-services.md):
   TADADM is the first real RT program to run as a service.
3. TADADM runs as a service; it answers CONNECT-TO and gives the caller a TAD (1400B and up, kept for this:
   [plan-sessions.md](plan-sessions.md)) with a log-in session of its own.
4. CONNECT-TO to the local machine, then to another machine over the network.

Tests: CONNECT-TO on the local machine reaches the log-in prompt and WHO-IS-ON shows the TAD number; the
same between two machines. Nothing here starts before XMSG is there.

## Later phase: virtual ND machines

Full SINTRAN III machines inside sintranx, a VM manager, virtual cables for XMSG lines and
virtual switches for ethernet: `plan-virtual-machines.md`. Not early; the early work keeps room
for it (a VM console window kind, a start menu item, a task manager group).

## Kernel

- **A MON call that waits** (a terminal read with no key typed) must give the kernel thread
  back and be resumed when its key comes, as SINTRAN III sets a waiting program aside
  (BUGS.md S6).

## Waiting on the nd-lang session

- Next pin move (nd-lang, 2026-12-02; the ndmonlib and nd500x commits were not pushed then):
  `mon_session_remove(NULL)` once after `mon_init` frees terminal number 1, BAK01 and SCRATCH01 for the
  first window (BUGS S21); 30B and 27B know BAK01 to BAK99, BAK05 up from L07's symbol list only.
  nd500x `nd500_debugger`: `nd500_dap_start(NULL, port)`, `nd500_dap_add_machine(m, number, name)` a
  program, `nd500_dap_remove_machine` before the machine is freed and with no CPU lock held; dumps with
  `nd500_dump_load`. An ND-500 dump made before its MAP block version 2 is refused by name.

- The numbers of ND-100 and ND-500 machines are fixed (`SX_ND100_MACHINES`, `SX_ND500_MACHINES`, 16 each): a setting a system manager can
  change, with the scheduler the owner asked for (plan-rt-services.md Q2).
- nd500x inside nd100x is still built without its MON libraries (ND500X_WITH_NDMON=OFF);
  nd-lang to switch it on when the parent has a `mon` target.
- One library call in nd100x (and nd500x) that sets up the machine exactly as `--shell` does,
  so sintranx does not copy front-end code (asked 2026-12-01). Running :PROG/:BPUN/:DOM waits
  on it.

## Question boxes and log-out (owner, 2026-12-03)

- **Log-out like Windows/KDE**: only the program's own box comes first (the editor's Save / Do not save /
  Cancel). Save or Do not save: the log-out goes on by itself (built). Cancel in the program: the log-out
  stops. The system's list ("Still running: ...", Log out anyway / Cancel) comes only when a program has not
  answered after about 5 seconds, never at the same moment as a program's box. Today both come at once.
- **Buttons**: sized by their text, placed from the bottom right with even gaps, Cancel always last at the far
  right; Enter = the usual choice, Esc = Cancel. Today `button_place` (apps/editdialogs.c) puts them at fixed
  200-pixel steps, so a long text ("Log out anyway") runs under the next button.
- **Who asks** (all four): the title names the owner ("Text editor: ...", "SINTRAN: Log out"); system boxes
  (log-out, shutdown, lock, password) have a title band of their own colour from the theme; an icon at the
  left (system symbol or the program's icon, with a question or warning mark); a program's box opens centred
  over its own window and moves with it, a system box in the middle of the screen.
- **Desktop during a log-out**: while the log-out waits, the desktop goes grey behind the boxes; the start
  menu, the taskbar and other windows do not react, only the boxes the log-out waits on and the windows they
  belong to. Esc or Cancel ends the log-out and frees everything. Today the start menu works and new programs
  can be started meanwhile (each one then also holds the log-out up).

## The ssh server as the first service (owner, 2026-12-03)

The ssh server becomes the first sintranx service ([plan-rt-services.md](plan-rt-services.md)): its
setting `(SYSTEM)SSH:SXCF` starts it at boot when ON=YES; it is listed in the task list's service group;
SYSTEM stops and starts it there while sintranx runs. Stopping with users connected: SYSTEM first sees
who is connected (Stop / Cancel); then each user gets "The ssh server is stopping", their program is
ended and they are logged out, as at a shutdown. This builds the first parts of the service plan
(service record, service manager) that TADADM and a print server use later. Today: fixed at start-up
(--ssh or the setting), runs until sintranx closes.

## Users: SINTRAN's commands, then a window (owner, 2026-12-03)

CREATE-USER, DELETE-USER, LIST-USERS and GIVE-USER-SPACE are measured on lane 2 and built in ndmonlib's
command list by nd-lang (asked 2026-12-03); sintranx carries them out at @ and over ssh. Then a "Users"
program for SYSTEM: a window listing the users with New, Remove, Set password and Page quota, done
through the same command forms, no second way. Today only a password can be changed (start menu,
CHANGE-PASSWORD).

## Reentrant programs and RT programs (owner, 2026-12-03)

Now (quick): programs always run emulated on nd100x; around them a name table (name, program, start,
restart) shaped like SINTRAN's reentrant subsystem table, filled by DUMP-REENTRANT,
DUMP-PROGRAM-REENTRANT, DEFINE-REENTRANT-PROGRAM, DELETE-REENTRANT and shown by LIST-REENTRANT; found at @
after the commands and before :PROG files (abbreviations as SINTRAN). A program's pages are loaded once
and shared by every user's CPU; each run gets a private copy of the pages it writes (SINTRAN's
copy-on-write, Real Time Guide chapter 15). RT <name> and ABORT <name> start and stop RT programs by name.
The commands are C in ndmonlib (nd-lang). No segment numbers and no RT-LOADER yet: a program or mode file
that needs them stops with a named error.
Later (backfill): real segments, RT descriptions, RT-LOADER, MON 167B/212B, from the carve
(NDInsight re/command-processor/, carving started 2026-12-03) and lane-2 measurements (the six listed by
the research: LIST-REENTRANT, a DUMP/LIST/DELETE cycle, two users at once, name clashes, warm/cold start,
ND-500 standard domains). Open: whether nd100x can map one page into several CPUs.
