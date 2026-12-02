# Plan: subsystems, log-in sessions, Lock, Logout, Shutdown

Outstanding work only; finished items are deleted. Owner's request of 2026-12-02. What is inference
is marked so. The facts about SINTRAN III's own ENTER, LOGOUT and password check are collected apart
from this plan.

**Next:** L1 (the session table); G1 needs nothing. nd-lang: request 4, then L9.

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
| A window that dies (told to nd-lang) | "we need to be aware we are now creatign a more modern os, wrapped aroung old ideas. log-out, hang-up or stop-terminal is equal to one of our console windows dying (normal or not)", corrected: a window closing "is not 'the log-out' but its similar as a 'log out' in the way it releases resources" | only that window's resources are released; the user stays logged in and the other windows are left alone, nothing is printed. A terminal window is one SINTRAN session: closing it, EXIT and a crash call ndmonlib's one session-end routine (program ended, files closed, reservations freed, scratch file; safe to call twice and after a fault). Desktop Logout does it for every terminal of the log-in session |

What waits for what: the admin group (G1) needs nothing. Shutdown (L8) and "see all" need G1. Ending a
program from the task manager (K1) needs L1 and G1. The password check (L9) needs request 4 of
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

The rows Lock, Logout and Shutdown are there, below a dividing line, and refuse in a box with the
reason (`apps/notice.h`, BUGS.md S20) until L7/L9, L6 and L8.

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
| ND program running | `sx_session_abort` or `sx_program_stop`, the stop flag | at its next slice | while a monitor call is being carried out: it ends after it |
| ND program waiting for a key, window event or its machine | the same wakes each | at once | |
| Native program waiting in a window call | `sx_proc_stop` (`proc.c` 245-264) | at its next window call or wait | a native program in a loop without window calls: a thread cannot be killed safely, the line says "not ending" |
| ND program by number | `sx_proc_stop` closes only its windows; `sx_program_stop` (program.h) ends it | as by session | |
| Files window | `sx_program_stop` asks, the desktop closes it (program.h) | | |
| Program in its terminal only, the shell staying | abort ends the program, the terminal goes back to @ | yes (`run.c` 1004 clears the flag at the next run) | |
| RT program | none exist | | needs `plan-rt-services.md` |

Ending does not ask the program, as it is a kill: the box says that unsaved text is lost, with End and Cancel.

## The three subsystems: ND-100, ND-500, native

Owner, 2026-12-02: the subsystems must really be designed as subsystems, and all running tasks must
have session information. Line numbers are of commit 74fd799.

### What there is today

Each subsystem is a folder of `src/subsys` with a library of its own (`nd100`, `nd500`, `native`) and
one function that returns its table (`SxSubsystem`, `subsys/subsys.h`). `subsys/program.h` is the one
way in (`sx_program_start`) and the one way out (`sx_program_stop`), used by `run/run.c` for a
terminal's program and by `app/main.c` for the native ones. `run/run.c` holds terminal sessions, their
console and commands. Tests keep it so: `subsys_nd100_includes`, `subsys_nd500_includes` and
`subsys_no_kinds`.

- nd100x and nd500x each have a `cpu_protos.h`. A file that includes both compiles with one order of
  include folders only, so the two emulators are never linked into one library's include list.
- `places` in the table is the number of machines of a subsystem; `SxProgram.place` says which one a
  program has. Both ND subsystems say 1, and their `run` uses one machine. More machines: `places`,
  and one machine a place in `bring_up`.
- A program on the desktop (the Files window, `SxProgram.on_desktop`) has no thread. `sx_program_stop`
  asks, the desktop closes its window and calls `sx_program_closed`.
- The session in a record is the terminal's number (`SxProgramWhere.session`), 0 for a program
  started from the menu. The log-in session and a terminal field of its own are L1's.
- A terminal's user in the task list is "local" (`main.c` LOCAL_USER), not its user.

### Why the pieces are as they are (git log -S)

| Piece | Came with | Why it is so |
|---|---|---|
| `sx_run_program`, `nd100_lock` | 1b179a8, 8c78634 (2026-12-01) | the first program run, before there was a second machine; one ND-100 CPU a process |
| `nd500_lock` and machine beside it | 482d6b6 (2026-12-02) | the ND-500 added to the same file, as the second case |
| `sx_native_open` | 89ea2db | native programs reach files as a user, checked by ndmonlib; jobs on the kernel thread. Stays |
| `sx_files_create` | 106cbe1 | the Files window, before the window call existed, drawn by the desktop. Its own terminal session is its user and rights |
| `sx_windemo_start`, `sx_runner_set_procs` | 3618f9b, c419967 | the record made for every program, hung on the runner as an option so that tests without it work |
| `find_caller`, `SxMon175Caller` | 8439376 | the window call's handlers need the program of the session being served; find by the console, as run.c owns the session |

The door, the process table, the window call service, the terminal session and the runner stay.
`sx_program_find` and `sx_program_kind` (`run/program_find.h`) are used only by tests; removing them
is the owner's decision.

### What is left of the target

- `sx_programs_of(session)`, the list for Logout and the task manager: L1.
- The record's fields log-in session and terminal or window it came from; when it was started: L1.
- `sx_program_doing` is not shown in the task manager yet: K1.
- The Files window becomes a program with windows of its own (no step yet).
- `.snx` is refused by name (BUGS.md S19) until question 1 of `plan-native-apps.md` is answered; the
  loader goes into `subsys/native`.
- The table has no `available()`: the places say who has a machine, `sx_program_doing` what a program
  waits for.
- A program is found by its type; by its content mark in plan-native-apps step 5.

**RT programs and boot services.** Room only; what they are is in `plan-rt-services.md`. One is a
program record like any other, on any of the three subsystems, with session 0 and an owner user,
started by `sx_program_start` with session 0 (which no log-in session can ask for) and stopped by
`sx_program_stop`. No log-in session owns it: Logout and Lock do not touch it
(`sx_programs_of(session)` never gives it), and Shutdown ends it in order. It has no terminal window.

## Steps

Sizes: S a few hours, M a day or two. Each ends with all tests green.

| # | Step | Size | What proves it |
|---|---|---|---|
| L1 | Session table; number in the program record and task line; refused when unknown or ending | M | `unit_session`; a start in an ending session is refused; lines carry the session; a record with session 0 and an owner user is not in any session's list |
| L2 | `wm` shows one session; task manager filtered | M | `test_wm`: windows of another session are not drawn (count, hit, focus, button) |
| L3 | Session's user goes to `SxSession`, Files and demo; runner no longer holds the user | M | a terminal in user A's session lists A's files, at the same time one in B's lists B's |
| L5 | Reaper thread; `close_window` uses it (S14 rest) | M | closing a window whose program does not stop for 5 s returns at once |
| L6 | Logout | M | two sessions: one logs out; only its programs and windows end, the other's run on; a CLOSE refusal keeps the session; needs request 1 for the reservation test (named in BUGS till then) |
| L7 | Log-in screen and `--login`, log in again, second user, Lock (its row refuses by name until L9) | M | MCP app test, lock through MCP: lock, log in as another user, the first's terminal is not shown but runs; log in as the first: it is back |
| G1 | The admin group: file, `sx_admin` | S | unit tests: no file, SYSTEM alone, second member, unknown user, file that a friend may write refused; a SINTRAN file open as a member of ADMIN is still refused 111B |
| K1 | Task manager: own session, "See all", End; `sx_program_end` with the table of section 10 (after L1, G1) | M | each cell of the table as a case, with a refusal for every "no"; kernel lines have no number; a busy native program is shown as not ending and nothing is freed |
| L8 | Shutdown (after G1), window close box, `shutdown` in MCP | S | app test: a program with a CLOSE answer is asked; quit still at once; a user outside ADMIN is refused by name |
| L9 | Passwords (after request 4): the check on its own thread, log-in screen, unlock, `--password`, change-password box, the Lock row on | M | the words AF, ORANGE, TIGER42, secret; wrong, empty, no password, word only, hash only; ORANGE as orange; another text with the same word is refused; a MON call is answered while a check is running; no text in log or MCP answers |

L1 to L5 and L7's layout need nothing that does not exist. The telnet and ssh kinds are only values
until remote log-in is built; the rule "the same user's remote programs go on" is tested with two
desktop-kind sessions until then.

## Questions for the owner

- **Q1.** The menu: programs on top, then a line, then Lock, Logout and Shutdown at the bottom
  (recommended, built so), or these three at the top with the line under them?
- **Q6.** May every user switch the task manager to "See all" (to look, not to end others' programs), or only the admins,
  at first SYSTEM (recommended: reading of the answer)? SINTRAN shows every user who is logged in, but not
  everybody's RT programs. Can be built without the answer.
