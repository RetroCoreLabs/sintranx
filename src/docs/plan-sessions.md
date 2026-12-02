# Plan: log-in sessions, Lock, Logout, Shutdown

Outstanding work only; finished items are deleted. Owner's request of 2026-12-02. What is inference
is marked so. The facts about SINTRAN III's own ENTER, LOGOUT and password check are collected apart
from this plan.

**Next:** L1.

## What the owner asked for (2026-12-02)

- Start menu: the programs, then a dividing line, then Lock, Logout and Shutdown (read so: the
  request says a "splitter above before listing programs"; question Q1).
- Logout goes to the log-in screen and ends every program this session has running in the
  foreground. Programs of the same user in a terminal over telnet or ssh go on.
- So the task list must know the session of everything in it.
- Lock goes to the log-in screen without logging out. Another user logging in there is a new
  session, and the desktop shows only that user's programs.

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

Foreground = everything the desktop session owns: its terminals and the programs in them, its Files
windows, editors and other native programs. Not stopped: other sessions, also the same user's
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
2. All sessions to ending, all reaped, time limit 10 seconds, then the program ends as `main()`
   does now. Programs that do not end are named in the log; the process then ends without freeing them.
3. MCP `quit` and `--exit-after` keep their meaning: no question, at once, as tests use it. The new
   MCP tool `shutdown` asks like the menu. The host window's close box asks as Shutdown does.
Who may: any logged-in user for now; "System actions need SYSTEM" is already decided in
`plan-native-apps.md`, so Shutdown from a user other than SYSTEM is refused by name (Q4).

### 5. The log-in screen

- Full desktop, a plain warm colour, in the middle: the name of the system, "User" and "Password"
  fields, Log in and Shutdown buttons; the users of the locked sessions listed below. TAB, ENTER
  and the mouse. Drawn with `ui.h`, not through 175B (no program may draw a log-in window).
- No start menu, no taskbar.
- `--user NAME` still skips it at start; without it the desktop starts as SYSTEM as today until the
  password check exists; a start option `--login` shows the screen, so it can be tested now.
- Password: SINTRAN III's check is not measured. Until it is, a user with a password in the field is
  refused by name; an empty field logs in a user named in USERS.JSON. The screen says so. A locked
  session is opened again the same way: **Lock does not protect anything before the password check
  exists**, and the Lock row says that when chosen (it must not be mistaken for security).

### 6. The start menu

`MenuEntry` gets a separator flag; `sx_wm_set_menu` takes the items and the rows before which a line
is drawn; hit testing skips it. The line is above the last group: Lock, Logout, Shutdown.

### 7. What is asked of nd-lang (ndmonlib)

1. A program's exit clears the reservations of **every** session: `mon_file_table.c` 269-272 sets
   the whole `MonSystem.reservations` to 0. A reservation must belong to its session and be freed
   with it. Needed for step L6; without it a log-out frees other users' reservations.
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

## Steps

Sizes: S a few hours, M a day or two. Each ends with all tests green.

| # | Step | Size | Test, failing first |
|---|---|---|---|
| L1 | Session table; number in process record and task line; refused when unknown or ending | M | `unit_session`; `test_proc`: a start in an ending session is refused; `test_tasks`: the lines carry the session; `run` suite: an ND program's record has its terminal's session |
| L2 | `wm` shows one session; task manager filtered | M | `test_wm`: windows of another session are not drawn (count, hit, focus, button) |
| L3 | Session's user goes to `SxSession`, Files and demo; runner no longer holds the user | M | a terminal in user A's session lists A's files, at the same time one in B's lists B's |
| L4 | Start menu separator; rows Lock, Logout, Shutdown (each refuses by name until its step) | S | `test_wm` hit test around the line; unit test of the rows |
| L5 | Reaper thread; `close_window` uses it (S14 rest) | M | closing a window whose program does not stop for 5 s returns at once |
| L6 | Logout | M | two sessions: one logs out; only its programs and windows end, the other's run on; a CLOSE refusal keeps the session; needs request 1 for the reservation test (that test stays out, named in BUGS) |
| L7 | Log-in screen and `--login`, Lock, log in again, second user | M | MCP app test: lock, log in as another user, terminal of the first is not listed on screen but still runs; log in as the first: it is back |
| L8 | Shutdown, window close box, `shutdown` in MCP | S | app test: a program with a CLOSE answer is asked; quit still at once |
| L9 | Password check (after request 4) | M | by its measurements |

L1 to L5 and L7's layout need nothing that does not exist. L6 is complete but for the reservation
test. The telnet and ssh kinds are only values until remote log-in is built, and the rule "the same
user's remote programs go on" is tested with two desktop-kind sessions until then.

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
