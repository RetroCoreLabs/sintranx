# Plan: subsystems, log-in sessions, Lock, Logout, Shutdown

Outstanding work only; finished items are deleted. Owner's request of 2026-12-02. What is inference
is marked so. The facts about SINTRAN III's own ENTER, LOGOUT and password check are collected apart
from this plan.

**Next:** S0, after the editor is committed; L4 can go before it.

## What the owner asked for (2026-12-02)

- Start menu: the programs, then a dividing line, then Lock, Logout and Shutdown (read so: the
  request says a "splitter above before listing programs"; question Q1).
- Logout goes to the log-in screen and ends every program this session has running in the
  foreground. Programs of the same user in a terminal over telnet or ssh go on.
- So the task list must know the session of everything in it.
- The three subsystems (ND-100, ND-500, native) are real subsystems, and every running task has
  session information.
- Lock goes to the log-in screen without logging out. Another user logging in there is a new
  session, and the desktop shows only that user's programs.

## Words

SINTRAN III calls a terminal's or batch activity's program a **background program** and an RT program
a **foreground program** (ND-60.132.03 lines 770-793). The owner's "programs running in the
foreground" are the terminal's and the desktop's own, so SINTRAN's background programs. In this
plan and on screen: **the session's programs** for those, **RT programs** for SINTRAN's foreground
ones. The words foreground and background are not used for them.

SINTRAN's own log-in, log-out and stop do not have these: a Lock that keeps a session while another
user uses the terminal is not in the manuals looked at, so Lock is sintranx's own; a controlled
stop is SET-UNAVAILABLE, broadcast, wait and stop the rest, STOP-SYSTEM logs nobody out
(ND-30.003.007 section 3.1, given by the fact search, not read again here). Files opened by command
are closed at log-out (ND-60.132.03 line 2994).

## What the code is today (read at 74fd799)

| Part | Today |
|---|---|
| `SxSession` (`run/run.c`) | One per terminal window, and one per Files window (its door). Holds a `MonSession`, a console, an abort flag, the program running. Not a log-in: no number, no state. |
| Its user | Copied from `SxRunner.user` when it is made (SYSTEM, or `--user`). One user for the whole desktop. |
| Terminal number | `mon_session_init` gives every one terminal 1; nothing in sintranx calls `mon_session_set_terminal`. All windows share the scratch file SCRATCH01, and the process record's `session` is always 1. |
| Log-out | `mon_session_logout` (clears the scratch file) is not called. |
| Process record (`proc/proc.h`) | Has a `session` field: the terminal number for ND programs, 0 for the window demo. Nothing reads it but `sx_proc_info`. |
| Task line (`system/tasks.h`) | Group, name, owner text, what. No session. Terminals are listed as "local", not as their user. |
| Windows (`desktop/wm`) | One list, 32 windows, no owner. A 175B window is found by its handle; the service knows its program's number. `hidden` is the program's own (175B 104). |
| Files windows, demos, terminals | Held by `app/main.c`. |
| Closing a terminal | `terminal_free` on the UI thread: abort, close the console, join the shell. It waits for the program's end; the run ends at its next slice (run.h). |
| Closing a 175B window | CLOSE event; the program decides. |
| Ending sintranx | window close, MCP `quit`, `--exit-after`: the loop ends, demos are stopped and joined, windows closed one by one with the joins above. Nobody is asked. |
| Remote users | None: no telnet or ssh exists. |

## Design

### 1. The log-in session

New module `src/session/session.h`, a table with one lock, like `proc`:

| Field | What |
|---|---|
| number | from 1, never given twice; 0 is "sintranx itself" |
| user | as USERS.JSON spells it |
| kind | desktop, telnet, ssh (the last two reserved until remote log-in exists) |
| state | active, locked, ending |
| started | time of the log-in |

At most one desktop session is active. The table refuses: a second active desktop session, a start
in a session that is ending, an unknown number.

`SxSession` keeps its job (one terminal's SINTRAN side) and gets two things: the log-in session it
belongs to, and its user from it, not from the runner. `sx_runner_set_user` then only checks a name.
Name: in code and text "terminal session" for `SxSession`, "log-in session" for the new one.

**Who carries the number, and where it is forced.** Each of these takes the log-in session's number
as a parameter when it is made, and refuses a number that is not there or is ending:

| Thing | Where |
|---|---|
| Process record | `SxProcStart.session` becomes the log-in session; the terminal number moves to a field of its own, `terminal` |
| Task line | `sx_tasks_add` gets a session; the system group and RT lines have 0 |
| Terminal and Files window | held with the session that opened them |
| Window in `wm` | `sx_wm_open` gets a session (opaque number to wm) |
| 175B window | its program's record gives the session (`sx_win_next_new` hands out the owner) |

Checked in one place: `sx_proc_start` and `sx_tasks_add` are the only ways in. Start under the
session table's lock, so a program cannot start between "ending" and the list of what to stop.

ND programs (a run through `sx_run_program`) get it from their terminal session; native programs
from the desktop session that opened them.

### 2. The desktop shows one session

- `wm` gets a shown session. A window of another session is not drawn, not hit, has no taskbar
  button, cannot have focus. This is a second reason to be off screen, beside the program's own
  hidden, so both keep their meaning. Limits (32 windows, 32 window programs) are shared by all
  sessions for now; a full table refuses as today.
- Task manager: shows the lines of the active session, and the RT and system groups. SYSTEM sees all
  sessions, with a session column (inference, Q2).
- Keys, mouse and focus go through `wm`, so they reach only the shown session. A program in a
  session that is not shown gets FOCUS-OUT and goes on running; its window calls work as now.
- Lock: state locked, the desktop shows the log-in screen. Nothing is stopped.
- Log in as the user of a locked desktop session: that session is shown again. Another user: a new
  session beside it. Logging in as a user with several locked sessions cannot happen, as a user
  has at most one desktop session.
- MCP: it is a system tool, not a user. `terminal_list` and `tasks_list` list all sessions;
  terminal numbers stay unique over the whole program. New tools `session_list`, `lock`, `logout`,
  `login`, `shutdown`. `terminal_open` opens in the active session and refuses while the log-in screen shows.
  Existing tests log in by `--user` (SYSTEM) at start and see what they see today.

### 3. Logout

The session's programs = everything the desktop session owns: its terminals and the programs in them, its
Files windows, editors and other native programs. Not stopped: other sessions, also the same user's
telnet or ssh; RT programs; batch (when they exist). Background programs are nothing sintranx has
yet, so there is nothing to keep (inference: a program is started in a terminal or on the desktop).

Order:

1. Ask. Every program window with a close box gets CLOSE, so a program can ask about unsaved text.
   If a program still has windows, the desktop shows a list of those with two buttons, "Log out
   anyway" and "Cancel" (no time limit: unsaved text is worth more than a fast log-out; Q3).
   Cancel: nothing is stopped; programs that ended themselves stay ended. ND terminals are not
   asked, as SINTRAN programs cannot be asked; the list names the programs running in them.
2. State ending: nothing new starts in the session; the log-in screen shows at once.
3. Abort every terminal session (`sx_session_abort`), stop every native program (`sx_proc_stop`).
4. A **reaper thread** does the joins the UI thread does today, then `sx_session_destroy` (files,
   reservations, scratch file: 7), then the records. The UI thread never joins. What is not ended
   after 10 seconds is named in the log and on the log-in screen, and the session stays in state
   ending until it does: nothing is freed under a running program. A new log-in is not held up.
5. Last one out: the session's record is removed.

`close_window` for a single terminal uses the same reaper, which removes the rest of S14's hang.

### 4. Shutdown

1. Every desktop session's programs are asked as in 3.1; only the shown session can answer, so
   programs in locked sessions are asked but shown in the list as "locked session of USER". The
   list offers "Shut down anyway" and "Cancel". Remote users, when they exist, get a message and a
   time limit (later).
2. All sessions to ending, all reaped, time limit 10 seconds; then the RT programs (session 0), in
   the order `plan-rt-services.md` gives; then the program ends as `main()` does now. Programs that do not end are named in the log; the process then ends without freeing them.
3. MCP `quit` and `--exit-after` keep their meaning: no question, at once, as tests use it. The new
   MCP tool `shutdown` asks like the menu. The host window's close box asks as Shutdown does.
Who may: any logged-in user for now; "System actions need SYSTEM" is already decided in
`plan-native-apps.md`, so Shutdown from a user other than SYSTEM is refused by name (Q4).

### 5. The log-in screen

- Full desktop, a plain warm colour, in the middle: the name of the system, a "User" field
  (a "Password" field when the check exists, L9), Log in and Shutdown buttons; the users of the locked sessions listed below. TAB, ENTER
  and the mouse. Drawn with `ui.h`, not through 175B (no program may draw a log-in window).
- No start menu, no taskbar.
- `--user NAME` still skips it at start; without it the desktop starts as SYSTEM as today until the
  password check exists; a start option `--login` shows the screen, so it can be tested now.
- Password: SINTRAN III's check is not measured. No password is stored anywhere: not in
  USERS.JSON, not in ndmonlib, which has no ENTER, LOGOUT, WHO-IS-ON or list of sessions. So before
  the check exists the screen has **no password field** and says in plain text: "No passwords yet.
  Anybody can use any user name here." It chooses a user named in USERS.JSON and cannot refuse one
  for a wrong password; `--password` stays refused by name. A locked
  session is opened again the same way: **Lock does not protect anything before the password check
  exists**, and the Lock row says so when chosen (it must not be mistaken for security).

### 6. The start menu

`MenuEntry` gets a separator flag; `sx_wm_set_menu` takes the items and the rows before which a line
is drawn; hit testing skips it. The line is above the last group: Lock, Logout, Shutdown.

### 7. What is asked of nd-lang (ndmonlib)

1. Reservations carry no session (`ReservationEntry` has no such field), none is freed by a session's
   end, and a top-level program's exit clears the reservations of **every** session
   (`mon_file_table.c` 269-272). SINTRAN III keeps a program's device reservation until the user logs
   out (ND-60.132.03 line 2623) and, by the fact search, per user and terminal (ND-60.128.5 error
   140B, not read here). Needed for step L6; without it a log-out frees other users' reservations.
2. A way to close a session: close its files, give back its reservations, clear its scratch file
   (`mon_session_logout` does only the last, and the host must call it itself), in one routine.
3. Terminal numbers per session: which numbers a desktop's windows get, and whether a window of a
   second log-in of one user has a scratch file of its own; sintranx can call
   `mon_session_set_terminal` when that is decided.
4. ENTER (log-in) and LOGOUT as ndmonlib routines, with the password check and the stored password,
   measured on lane 2. Then `--password` and the log-in screen use it.
5. The user of a session: `mon_config_set_current_user` or a routine that checks and sets
   `MonSession.user`; today sintranx writes the field itself.
The many-CPU plan (nd-lang `plan-many-cpus.md`) is independent of this one, but one program at a time
(S14) still holds for all sessions together until it is built.

## The three subsystems: ND-100, ND-500, native

Owner, 2026-12-02: the subsystems must really be designed as subsystems, and all running tasks must
have session information. Line numbers are of commit 74fd799.

### What there is today

| | ND-100 | ND-500 | Native |
|---|---|---|---|
| Machine | `run/run.c` 298-305 (start), 332 (stop) | `run/run.c` 257-267, 308-318, 328-337 | none: the host CPU |
| Run | `run/run.c` 702-790 `load_call`, `mon_call`, `mon_handler`, `run_nd100` | `run/run.c` 794-890 `mon500_*`, `run_nd500` | each program its own thread: `apps/windemo.c`; the Files window runs on the UI thread, `apps/files.c` |
| Window call | `run/mon175.c` 40-90, 198 | `run/mon175.c` 95-145, 210 | `win/wincall.c` `sx_win_mon175` |
| Other calls | ndmonlib through `nd100_run` | ndmonlib through `nd500_run` | the door `native/native.c` |
| Start | `sx_run_program` on the shell's thread | the same | one start function a program: `sx_windemo_start`, `sx_files_create` |
| Stop | `sx_session_abort` | `sx_session_abort` | `sx_proc_stop` and a join (windemo); the Files window is freed by `close_window` (`main.c` 378-386) |
| Record | `record_start`, `run_recorded` | the same | windemo has one; the Files window has none, only a task line (`main.c` 605) |
| Task line of the machine | `main.c` 1115 "ND-100 machine" | none | none |

Shared and right as it is: the kernel thread, terminal sessions, the process table, the window call
service, the task list. ndmonlib's calls are one code for both CPUs.

**Where they are mixed:**

1. `run/run.c` (1053 lines) holds five things: program finding, terminal sessions and their console,
   commands, both machines, both runs. The machines are fields of `SxRunner` (70-77).
2. Cases keyed on the kind: `run.c` 160 and 624-635 (by file name), 914-918, 944, 999, 1007-1009;
   each new machine would need another branch in every one. `apps/files.c` 247-251 keeps a list of
   program types of its own.
3. `run.c` 719 and 804 hold static job records, for one program at a time.
4. Native programs have no common start or stop: `main.c` 83 and 609-640 hold the demos in an array
   of their own; 586-607 the Files windows; 378-386 and 1147-1161 each end one kind by name.
5. Two ways to stop (abort for ND, `sx_proc_stop` for native), so each caller must know the kind.
6. A program that waits for its machine has no record and no task line (`run.c` 931-955 starts the
   record after `take_machine`), so a log-out could not name it.
7. A terminal's user in the task list is "local" (`main.c` LOCAL_USER), not its user.

### Why the pieces are as they are (git log -S)

| Piece | Came with | Why it is so |
|---|---|---|
| `sx_run_program`, `nd100_lock` | 1b179a8, 8c78634 (2026-12-01) | the first program run, before there was a second machine; one ND-100 CPU a process |
| `nd500_lock` and machine beside it | 482d6b6 (2026-12-02) | the ND-500 added to the same file, as the second case |
| `sx_native_open` | 89ea2db | native programs reach files as a user, checked by ndmonlib; jobs on the kernel thread. Stays |
| `sx_files_create` | 106cbe1 | the Files window, before the window call existed, drawn by the desktop. Its own terminal session is its user and rights |
| `sx_windemo_start`, `sx_runner_set_procs` | 3618f9b, c419967 | the record made for every program, hung on the runner as an option so that tests without it work |
| `find_caller`, `SxMon175Caller` | 8439376 | the window call's handlers need the program of the session being served; find by the console, as run.c owns the session |

Nothing here is removed: the door, the process table, the window call service, the terminal session
and the runner stay. The kinds move behind one interface. `sx_program_find` is used only by its
tests now (`tests/test_run.c` 511-518); it is left alone, and removing it is the owner's decision.

### Target: `src/subsys`

One folder each: `subsys/nd100`, `subsys/nd500`, `subsys/native`, each a library of its own with one
public function that returns its table. Only `subsys/nd100` links nd100x, only `subsys/nd500` links
nd500x, and no file outside its folder includes their headers (checked by a test on the includes).

`SxSubsystem`, a table of functions and a name, kept by a registry (`subsys/subsys.c`):

| Function | What it does |
|---|---|
| `name`, `machine` | "ND-100", for the record and the task list |
| `claims(path, head)` | this subsystem runs this file: by its type today, by its content mark in plan-native-apps step 5 |
| `bring_up`, `take_down` | the machine (or nothing for native) |
| `prepare(start)` | makes ready: a place in the waiting list, memory |
| `run(program)` | on the program's own thread until it ends; gives how it ended |
| `stop(program)` | any thread, does not wait: abort for ND, wake and refuse for native |
| `doing(program)` | text for the task list: waiting for machine X, reading keyboard, window wait, running |
| `available()` | free, or the program that holds it; its count of programs at once (1 today, more after nd-lang steps 9 and 15, then only this number changes) |
| `window_memory(program)` | access to its memory for the window call, so `mon175` has no machine code in it: the checks of `mon175.c` 40-145 go to their subsystem |

The common part `subsys.c` does what all have in common and is written once: the record, the waiting
for a machine (today's `take_machine`), the message "waiting for ...", the session's abort, the
ending. `sx_program_start(session, where, path, args)` is the one way in; `sx_program_stop(number)`
the one way out; `sx_programs_of(session)` the list for Logout and the task manager. `run.c` is then
terminal sessions, commands and program lookup only.

**One program record** (today `SxProcInfo`, extended): number, name, machine (its subsystem), log-in
session, user, terminal or window it came from, state (waiting for the machine, starting, running,
stopping, ended), started, what it is doing. It is made when a program is asked for, **before** the
wait for its machine, so a waiting program is listed, stopped and logged out like a running one.

**Who uses only this:** shell, Files window, start menu, task manager, MCP server, Lock, Logout and
Shutdown. None of them tests the kind.

**Built-in native programs** (windemo, the editor): they are rows of a table in `subsys/native`
(name, entry function, window size) and are started by `sx_program_start` with a name in place of a
file, so they get a record, a session and a stop like any other. The Files window moves in two
steps: first it gets a record and is started and stopped through the interface though its drawing
stays in the desktop; later it becomes a program with windows of its own.

**.snx** is not designed (open question 1 of `plan-native-apps.md`). The native subsystem's `claims`
refuses a `.snx` file by name ("native files: not in sintranx yet") until the owner answers; the
loader then goes in there, and the others do not change. No stand-in is made.

### Session information on everything that runs

| Runs | Subsystem | Session, user | Where |
|---|---|---|---|
| a terminal | none (a place, not a program) | its log-in session | terminal record |
| ND-100, ND-500 program in a terminal | its own | the terminal's | program record |
| the same, waiting for the machine | its own | the terminal's | program record, state waiting |
| editor, Files window, window demo | native | the session that opened it | program record |
| ND machines, kernel thread, MCP server, desktop | none | 0: no session, shown in the system group | task line |
| RT programs and boot services (`plan-rt-services.md`) | their own | 0, with an owner user | program record |

Session 0 is only for system parts and for RT programs: `sx_tasks_add` refuses a line of the user
group with session 0, and one of the RT group with a session.

**RT programs and boot services.** Room only; what they are is in `plan-rt-services.md`. One is a
program record like any other, on any of the three subsystems, with session 0 and an owner user,
started by `sx_program_start` with session 0 (which no log-in session can ask for) and stopped by
`sx_program_stop`. No log-in session owns it: Logout and Lock do not touch it
(`sx_programs_of(session)` never gives it), and Shutdown ends it in order. It has no terminal window.

## Steps

Sizes: S a few hours, M a day or two. Each ends with all tests green. S0 to S6 change no behaviour;
they come before L1, as Logout and the task list then need only one interface (L4 alone does not).
They move code the editor works on now; "collides" says which files: start them when the editor is
committed.

| # | Step | Size | What proves it | Collides with the editor |
|---|---|---|---|---|
| S0 | Baseline: the tests as they are, plus tests that pin today's answers of a waiting program, an abort while waiting, and the texts shown | S | new tests pass before S1 | tests/test_run.c |
| S1 | `subsys.h` and the registry with both ND subsystems as thin wrappers of the functions of run.c; callers unchanged | S | all suites | CMakeLists.txt |
| S2 | ND-100: machine, load, handlers into `subsys/nd100` | M | `run` suite, byte for byte the same texts; a test that no other file includes nd100x headers (fails first) | run/run.c only if the editor changes it |
| S3 | ND-500 the same | M | as S2 | as S2 |
| S4 | The window call's memory checks to their subsystem; `mon175.c` keeps the two handlers | S | `nd100_window`, `nd500_window`, bad-address tests | no |
| S5 | `sx_program_start/stop`, record before the wait; shell and Files use it; the branches on the kind are gone | M | a waiting program has a record and state waiting, and can be stopped by number (fails first); `grep` test: no `SX_PROG_` outside `subsys` and the shell's answer | apps/files.c |
| S6 | Native table; window demo through it, then the editor; Files window gets a record; machine lines of ND-500 in the task list | M | start and stop of each by number; the demo tests | app/main.c, apps, the editor's files: after its commit |
| L1 | Session table; number in the program record and task line; refused when unknown or ending | M | `unit_session`; a start in an ending session is refused; lines carry the session; a record with session 0 and an owner user is not in any session's list | |
| L2 | `wm` shows one session; task manager filtered | M | `test_wm`: windows of another session are not drawn (count, hit, focus, button) | |
| L3 | Session's user goes to `SxSession`, Files and demo; runner no longer holds the user | M | a terminal in user A's session lists A's files, at the same time one in B's lists B's | apps/files.c |
| L4 | Start menu separator; rows Lock, Logout, Shutdown (each refuses by name until its step) | S | `test_wm` hit test around the line; unit test of the rows. Independent of S0-S6 | app/main.c |
| L5 | Reaper thread; `close_window` uses it (S14 rest) | M | closing a window whose program does not stop for 5 s returns at once | app/main.c |
| L6 | Logout | M | two sessions: one logs out; only its programs and windows end, the other's run on; a CLOSE refusal keeps the session; needs request 1 for the reservation test (named in BUGS till then) | |
| L7 | Log-in screen and `--login`, Lock, log in again, second user | M | MCP app test: lock, log in as another user, the first's terminal is not shown but runs; log in as the first: it is back | |
| L8 | Shutdown, window close box, `shutdown` in MCP | S | app test: a program with a CLOSE answer is asked; quit still at once | |
| L9 | Password check (after request 4) | M | by its measurements | |

L1 to L5 and L7's layout need nothing that does not exist. The telnet and ssh kinds are only values
until remote log-in is built; the rule "the same user's remote programs go on" is tested with two
desktop-kind sessions until then.

## Questions for the owner

- **Q1.** The menu: programs on top, then a line, then Lock, Logout and Shutdown at the bottom
  (recommended, as built by L4 unless answered), or these three at the top with the line under them?
  Can be built without the answer.
- **Q2.** Should SYSTEM's task manager show all sessions' programs (recommended), or only its own
  like everybody's? Can be built without the answer.
- **Q3.** At Logout a program still open, for example an editor with unsaved text, holds the log-out
  up until you choose "Log out anyway" or "Cancel" (recommended), or is it ended after a fixed time
  without asking? Can be built without the answer (recommended form).
- **Q4.** May any user shut sintranx down, or only SYSTEM (recommended, as already decided for
  system actions)? Needed at L8.
- **Q5.** Until the password check is measured: shall Lock be allowed without protection, with the
  notice (recommended), or stay refused until a password exists? Needed at L7.
