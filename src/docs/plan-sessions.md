# Plan: subsystems, log-in sessions, Lock, Logout, Shutdown

Outstanding work only; finished items are deleted. Owner's request of 2026-12-02. What is inference
is marked so. The facts about SINTRAN III's own ENTER, LOGOUT and password check are collected apart
from this plan.

**Next:** S0, after the editor is committed; L4 and G1 can go before it. nd-lang: request 4, then L9.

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

## Decided (owner, 2026-12-02)

| Question | Decision, in the owner's words | Read as |
|---|---|---|
| Passwords, Lock | "i think we have a users json ? cant we put the hashed password there ? or maybe use the sintran password hasing as described in ndinsight (which is very  weak, but its that hash that goes on the wire when doing xmsg/cosmos)" | both, side by side, in USERS.JSON: section 8 |
| Logout | ask first (programs asked to close; then Log out anyway / Cancel) | section 3, as it was recommended |
| Shutdown | "users in admin group, in the beginning that will only be system - and groups are something new i think for sintranx (it maybe similar to friends ?) analyse, as we need to be compatible with the old system but still tr to be modern" | section 9 |
| Task manager | "sees all, but default only his session - and a switch on the task manaager to \"see all\". Also system can kill all processes (except kernel processes) users can only kill their own programs un their own session and rt prorams in thur name" | section 10. "Sees all" is read as: SYSTEM (inference, as the question asked was about SYSTEM; Q6) |

What waits for what: the admin group (G1) needs nothing. Shutdown (L8) and "see all" need G1. Ending a
program from the task manager (K1) needs S5, L1 and G1. The password check (L9) needs request 4 of
nd-lang. Lock needs L9: it is built in L7 and its row refuses by name until then. Logout (L6) needs none of them.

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
- Task manager: section 10.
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
   anyway" and "Cancel" (decided; no time limit: unsaved text is worth more than a fast log-out).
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
Who may: members of the admin group (section 9), at first only SYSTEM; others are refused by name. On the
log-in screen nobody is logged in: its Shutdown button asks for the name and password of an admin.

### 5. The log-in screen

- Full desktop, a plain warm colour, in the middle: the name of the system, a "User" field
  (a "Password" field when the check exists, L9), Log in and Shutdown buttons; the users of the locked sessions listed below. TAB, ENTER
  and the mouse. Drawn with `ui.h`, not through 175B (no program may draw a log-in window).
- No start menu, no taskbar.
- `--user NAME` still skips it at start; without it the desktop starts as SYSTEM as today until L9; a start
  option `--login` shows the screen, so it can be tested before.
- Before L9 the screen has **no password field** and says: "No passwords yet. Anybody can use any user
  name here." `--password` stays refused by name; Lock too. From L9 on: section 8.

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
4. Passwords, ndmonlib being the only writer of USERS.JSON (section 8):
   a. the SINTRAN word of a text (with the vectors of section 8 as tests);
   b. read a user's two values; a missing key is "none", a key of the wrong form is an error by name;
   c. make the modern hash of a text (slow, uses no ndmonlib record, may run on any thread) and compare it;
   d. store or clear both values in one write, only if they are still what the caller read;
   e. USERS.JSON and its `.TMP` made with mode 0600, and a test that no SINTRAN file name reaches USERS.JSON;
   f. CHANGE-PASSWORD, CLEAR-PASSWORD and ENTER use a to d; MON 44B, 241B and 326B the word or text they carry
      (the calls are stubs today). Measured on lane 2: the dialogue texts, the longest password, what a typed
      password does for a user with none, if bit 7 is kept, ENTER's waiting time and count of tries.
5. The user of a session: `mon_config_set_current_user` or a routine that checks and sets
   `MonSession.user`; today sintranx writes the field itself.
The many-CPU plan (nd-lang `plan-many-cpus.md`) is independent of this one, but one program at a time
(S14) still holds for all sessions together until it is built.

### 8. Passwords

**The SINTRAN word.** One 16-bit word at bytes 18-19 of the 64-byte user entry, high byte first
(NDInsight `SINTRAN/Filesystem/on-disk-format/user-entry.md` lines 114-139). Start at 0; for each
character up to CR: a-z to upper case, word rotated left 3 within 16 bits, plus the character. No salt,
case does not count, empty gives 0. Evidence:

| Evidence | Where |
|---|---|
| Carved: routine LOGIN at 060616B in segment S3CP of L VSX-500, loop 060754B-060773B | NDInsight `tools/sintran-segment-carver/versions/L-VSX-500/re/PASSWORD-ALGORITHM.md` lines 82-105 |
| Stored words of real accounts, two users | the same, lines 5-9 and 466-468 (the words are not printed there) |
| Log-in with AF, and with its word's octal digits 1 1 1 6, on an emulated ND-120CX under VSX/500 K | the same, lines 168-183 |
| On the wire: the COSMOS file access request has the word, never the text; a wrong one answers error 60B | NDInsight `SINTRAN/XMSG/DOC/XMSG-FA-ACCESS-PASSWORD-ON-THE-WIRE-2026-07-29.md` lines 37-85, 103-116 |
| Code with tests | `SintranPassword.cs` 45-73 (Xmsg.Api), RetroIO.Identity `SintranPasswordWord.cs` 48-71; in C, libxmsg `sintran_password.c` (1db3a8b) |

Worked by hand, AF: 0 rotated is 0, plus A (101B) = 101B; 101B rotated left 3 = 1010B, plus F (106B) = 1116B
= 590, the word of lines 173-175. On the wire: `secret` = 6D2AH, `ORANGE` = 382AH. Not proved: if bit 7 of
a character is kept (the same document, lines 39-46). The terminal log-in over XMSG (TAD) was not looked at: it carries a
terminal's characters with an echo-off message for the password, so the typed text goes over (inference).

It protects little: it has 65536 values, any text with the same value logs in, and who can read the word can log in (PASSWORD-ALGORITHM.md
section 6). MON 241B takes the word itself as the password (NDInsight `241B_NewUser.yaml`,
UserPassword: "the contents of the password location in the user entry"), and 44B gives it out, to RT and SYSTEM for other
users (`44B_GetUserEntry.yaml` line 12). So it is needed, and is as good as the password.

**USERS.JSON today**: no password key; unknown keys are kept (ndmonlib `docs/users-json.md` lines 43-46,
eb0b767); written in one step by ndmonlib (`mon_config.c` 141-151).

| Choice | For | Against | Cost |
|---|---|---|---|
| Only the SINTRAN word | pack images, 44B, 241B, COSMOS | any of many texts opens the desktop | S |
| Only a modern hash | good for log-in | COSMOS, 241B, 44B and packs cannot work: the word cannot be got from the hash | M |
| **Both** (chosen; RetroIO does it, `JsonRetroIDP.cs` 545-547) | each where it is needed | the word beside it helps who steals the file (below) | M, most of it nd-lang |

**Both.** Per user:

| Key | Value | Checked for |
|---|---|---|
| `ndfs.password` (RetroIO's key name, `NdfsPropertyBagKeys.cs` 333) | the word, 0 to 65535 | COSMOS, 241B, 44B, copying a user to or from a pack |
| `password` | `pbkdf2-sha256:<count>:<salt, 32 hex digits>:<hash, 64 hex digits>` | every log-in with a typed text: desktop, unlock, telnet, ssh, and ENTER, 326B, `--password` |

- **Which hash:** PBKDF2 with SHA-256 from libxmsg `src/libxmsg/auth/auth_hash.c` and `.h` (the owner's own,
  MIT as ndmonlib is, 328 lines, only `string.h`, tested against the standards' examples, with a compare in
  even time). Copied into ndmonlib with its tests; it is no XMSG work. Nothing in sintranx's tree, ndmonlib
  or SDL has such code now (searched). Argon2id, as RetroIO has it, is harder to search on
  graphics cards but needs a new outside library in C. The value names its method, so it can be changed later.
  Count 600000 (chosen; time not measured). The salt comes from the host (`getrandom`, `BCryptGenRandom`).
- **Case:** hashed after SINTRAN's a-z to A-Z, so that one password does not work in one place and fail in another. It loses
  some strength; chosen for agreement.
- **What it does not do:** in a stolen USERS.JSON the word throws out 65535 of 65536 guesses at no cost, and
  opens COSMOS by itself. So the file must not be readable (mode 0600, no SINTRAN name for it), and the modern
  hash mainly stops log-in at the desktop by a text that only happens to have the same word.
- **No password** (SINTRAN allows it; ND-30.003.007 line 776 says SYSTEM and RT should always have one): word 0 or no key,
  and no `password` key. The empty field logs in, a typed text does not (to be measured, request 4f). Every user of
  today is so. Lock still works for such a user, and says that anybody can open it. For SYSTEM and RT the
  desktop shows a notice at log-in. A new password that is not empty but has the word 0 is refused.
- **Word only** (user from a pack): the typed text is checked by its word. Then the user must choose a password twice
  before the desktop shows (the same one is allowed), which stores both; the desktop does not store the typed text by
  itself, as it may be another text with the same word. A changed password is not written back to the pack.
- **Hash but no word:** log-in works; COSMOS and 241B as that user are refused by name.
- **Hash and word not of the same text** (edited by hand, or a word written from a pack): cannot be seen until a right
  text is typed; then named in the log. The hash decides log-in.
- **Where it runs:** the kernel thread only copies the two values out; the hash is worked out on a thread of its own
  (it would stop every MON call otherwise); a change is stored by a kernel call (4d). The text is wiped after use and is never
  in a log, task line, event log or MCP answer.
- **Wrong password:** the same message for a wrong name and a wrong password; 1 second longer wait for each wrong try
  in a row, at most 10 (chosen; SINTRAN holds too, PASSWORD-ALGORITHM.md 185-192). No lock-out on the desktop.
- **Forgotten:** CLEAR-PASSWORD, SYSTEM only (ND-60.128.5 lines 1681-1692), clears both. SYSTEM's own: both keys taken
  out of USERS.JSON by hand on the host.

Project passwords belong to accounting, not to users (section 9); not built, a project is refused by name.

### 9. The admin group

**SINTRAN III has no groups of people.** What it has:

| Thing | What it decides | Source |
|---|---|---|
| Three kinds of user area: public, RT, SYSTEM | which commands; by name, fixed | ND-30.003.007 section 1.3, lines 752-762 |
| Many people on one user area | several may be logged in on it at once | the same, line 774 |
| Own, friend and public letters R W A C D on every file | file access only | ND-60.128.5 lines 8742-8757 |
| Friends: at most 8 a user, of the same main directory, each with letters; they replace public access, also when less | file access only | ND-60.128.5 lines 2186-2191, 8904-8907; user entry bytes 48-63 |
| SYSTEM is advised to be made a friend to read a user's files; so not above file rights (inference; line 776 says who logs in as SYSTEM can reach everything, for one by CLEAR-PASSWORD) | | ND-30.003.007 lines 7441-7446 |
| Project name and password (accounting) | who pays; asked at log-in when accounting runs; nothing about access | ND-30.003.007 lines 12435, 12596-12600; ND-10315B line 349 |

| | Friends | Unix or Windows group | Admin group here |
|---|---|---|---|
| Belongs to | one owner's files | the system | the system |
| Who makes it | each user for his own files | administrator | SYSTEM |
| How many | 8 | many | one group |
| Decides | file letters | file access, and system rights | four actions, no file access |

A friend list says "X may use MY files". It cannot say "X may stop the system": it has no letter for it, its
holder is one user, and anybody may make friends. If the friends of SYSTEM were taken as admins, RT and
COSMOS-BASIC would be admins on the real pack (`user-entry.md` lines 91-97). So a group is not the same thing.

**Design.** One group, ADMIN, in a SINTRAN file owned by SYSTEM, `(SYSTEM)GROUPS:SXGR` (type name chosen), one line
`ADMIN=SYSTEM,NAME`; this is where settings live by the decision in `plan-native-apps.md`, and ndmonlib needs no change.

- No file: ADMIN is SYSTEM alone. SYSTEM is always in it. An unknown user, key or bad line makes the whole file
  refused by name in the log, and ADMIN is SYSTEM alone.
- The file is refused when friend or public may write or append (as service records are, `plan-rt-services.md`).
- Read at each question, by the kernel thread. `sx_admin(user)` is the only question asked; no other code tests
  the name SYSTEM for a system action.

| Action | Who |
|---|---|
| Shutdown | ADMIN |
| See and end all programs | ADMIN (section 10) |
| Start and stop services | ADMIN |
| Log another session out | ADMIN |
| Install services or programs for all, settings, make users, edit the group | whoever may write SYSTEM's files; so SYSTEM. ADMIN gives no file access |

The first four are sintranx's own actions. The last row stays with SINTRAN's file rights, so an admin that is not
SYSTEM logs in as SYSTEM for it. This row makes the group safe: nothing runs with SYSTEM's rights for another user. It narrows
"system actions need SYSTEM" (`plan-native-apps.md` line 37) for the first four rows only.

**A SINTRAN program sees nothing different:** no MON call, file right, user entry, 241B user type (0 public, 1 SYSTEM, 2 RT)
or command reads the group. STOP-SYSTEM and other commands that are only for SYSTEM stay so when ndmonlib has them;
an admin who is not SYSTEM uses the menu.

### 10. The task manager: seeing and ending

Opens showing the lines of its own session and the RT programs in its user's name. A switch "See all", off at each
opening, adds every session (with a session and user column), all RT programs and the kernel parts. Only
ADMIN has the switch (Q6). SINTRAN lets every user see who is logged in (WHO-IS-ON, ND-60.128.5
lines 10604-10605), and lists RT programs to RT and SYSTEM only (6118-6119).

| Who | Own session's programs | Own programs in another session (also same user) | Others' programs | RT programs in own name | Other RT programs | Kernel parts |
|---|---|---|---|---|---|---|
| User | yes | no | no | yes | no | no |
| RT (as a user) | yes | no | no | yes | no | no |
| ADMIN | yes | yes | yes | yes | yes | no |

"In own name" is the program record's owner user, not who started it. SINTRAN runs RT programs' file access as user RT
(ND-60.128.5 line 8182), so one without a service record belongs to RT. SINTRAN's own rules are others:
ABORT of an RT program and STOP-TERMINAL are for RT and SYSTEM (lines 684, 10008), and users abort their
own batch jobs (line 761). The @ commands keep SINTRAN's rule; the table is for the desktop and the
call `sx_program_end(asking session, number)`, which tests it once. MCP is the system tool: as ADMIN.
Every refusal says which rule.

**Kernel parts** are the lines of the system group. At 4e6bba7 (`app/main.c` 1024-1115) these are Desktop, Kernel,
SINTRAN core, MCP server and ND-100 machine; the ND-500 machine, when it gets a line, and later the service
manager are of the same kind. None has a program record, so there is no number to end. A test forbids one. (SINTRAN marks
such programs "SINTRAN kernel" in a list too, ND-30.003.007 lines 2549-2580.)

**What can be ended safely today** (read, not run):

| Runs | How | Ends | Does not |
|---|---|---|---|
| ND program running | `sx_session_abort` (`run.c` 668-689), stop flag 770, 857 | at its next slice | while a monitor call is being carried out: it ends after it |
| ND program waiting for a key, window event or its machine | the same wakes each | at once | |
| Native program waiting in a window call | `sx_proc_stop` (`proc.c` 245-264) | at its next window call or wait | a native program in a loop without window calls: a thread cannot be killed safely, the line says "not ending" |
| ND program by number | `sx_proc_stop` closes only its windows; the CPU goes on (`proc.h`, sx_proc_stop) | no | needs `sx_program_stop` of S5 |
| Files window | closed by the desktop, no record | | needs S6 |
| Program in its terminal only, the shell staying | abort ends the program, the terminal goes back to @ | yes (`run.c` 1004 clears the flag at the next run) | |
| RT program | none exist | | needs `plan-rt-services.md` |

Ending does not ask the program, as it is a kill: the box says that unsaved text is lost, with End and Cancel.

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
| L7 | Log-in screen and `--login`, log in again, second user, Lock (its row refuses by name until L9) | M | MCP app test, lock through MCP: lock, log in as another user, the first's terminal is not shown but runs; log in as the first: it is back | |
| G1 | The admin group: file, `sx_admin` | S | unit tests: no file, SYSTEM alone, second member, unknown user, file that a friend may write refused; a SINTRAN file open as a member of ADMIN is still refused 111B | |
| K1 | Task manager: own session, "See all", End; `sx_program_end` with the table of section 10 (after S5, L1, G1) | M | each cell of the table as a case, with a refusal for every "no"; kernel lines have no number; a busy native program is shown as not ending and nothing is freed | app/main.c |
| L8 | Shutdown (after G1), window close box, `shutdown` in MCP | S | app test: a program with a CLOSE answer is asked; quit still at once; a user outside ADMIN is refused by name | |
| L9 | Passwords (after request 4): the check on its own thread, log-in screen, unlock, `--password`, change-password box, the Lock row on | M | the words AF, ORANGE, TIGER42, secret; wrong, empty, no password, word only, hash only; ORANGE as orange; another text with the same word is refused; a MON call is answered while a check is running; no text in log or MCP answers | |

L1 to L5 and L7's layout need nothing that does not exist. The telnet and ssh kinds are only values
until remote log-in is built; the rule "the same user's remote programs go on" is tested with two
desktop-kind sessions until then.

## Questions for the owner

- **Q1.** The menu: programs on top, then a line, then Lock, Logout and Shutdown at the bottom
  (recommended, as built by L4 unless answered), or these three at the top with the line under them?
  Can be built without the answer.
- **Q6.** May every user switch the task manager to "See all" (to look, not to end others' programs), or only the admins,
  at first SYSTEM (recommended: reading of the answer)? SINTRAN shows every user who is logged in, but not
  everybody's RT programs. Can be built without the answer.
