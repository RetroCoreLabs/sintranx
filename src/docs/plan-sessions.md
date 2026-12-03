# Plan: subsystems, log-in sessions, Lock, Logout, Shutdown

Outstanding work only; finished items are deleted. Owner's request of 2026-12-02. What is inference
is marked so. The facts about SINTRAN III's own ENTER, LOGOUT and password check are collected apart
from this plan.

**Next:** K1 (the task manager). Built: the log-in sessions, the page, Lock, Logout, the password check, the
admin group, Shutdown; their rules below are what the code does.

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
| Terminal numbers | "terminal numbers are special logical numbers we need to use the correct"; telnet and ssh: "do #2 for telnert/ssh [a terminal number, like a window] ... when we get xmsg/cosmos and connect to then tadadm will answer the calls from conntect-to over the network and there we will use 1400+" | the numbers are SINTRAN's logical device numbers (ND-860228 appendix B: terminal 1 is 1, 2 is 11B, 3 is 42B, 5 to 8 are 44B to 47B ...), not 1, 2, 3. Windows, telnet and ssh take the first free one of the host's terminal list, default the lane-2 pack's; TADs (1400B up) are kept for TADADM. ndmonlib's work (nd-lang); sintranx takes what `mon_session_add` gives |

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

## What the code is today, of what is left

| Part | Today |
|---|---|
| Closing a 175B window | CLOSE event; the program decides. |
| Remote users | ssh ([ssh-server.md](ssh-server.md)): a log-in session of kind ssh each. No telnet. |

## Design

### 1. The log-in session

New module `src/session/session.h`, a table with one lock, like `proc`:

| Field | What |
|---|---|
| number | from 1, never given twice; 0 is "sintranx itself" |
| user | as USERS.JSON spells it |
| kind | desktop, telnet, ssh (telnet reserved until it exists) |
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

1. Ask. Every program window with a close box gets CLOSE, so a program can ask about unsaved text
   in its own question box (OPEN-WINDOW flag 20 octal). Save or Do not save there: the program ends
   and the log-out goes on by itself. Cancel there: the program says REFUSE-CLOSE (MON 175B function
   105) and the log-out stops. Only when a program has not ended and shows no box of its own for
   SX_LOGOUT_ANSWER_MS (5 seconds, owner 2026-12-03) does the desktop show its list, "SINTRAN: Log
   out", with "Log out anyway" and "Cancel" - never beside a program's box. While the log-out waits
   the desktop is locked and greyed: only the boxes it waits on and their programs' windows react;
   Esc elsewhere ends the log-out. Cancel: nothing is stopped; programs that ended themselves stay
   ended. ND terminals are not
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
   programs in locked sessions are asked but shown in the list as "locked session of USER", and each remote
   user as "USER over ssh" (chosen: he loses his line). The list offers "Shut down" and "Cancel"; with
   nothing to list there is no question. On the log-in page the question is on the page.
   The same rules as a log-out (owner, 2026-12-03, "Same as log-out"; one function for both,
   `sx_ask_step` in login/logout.c): the programs' own boxes first, the system's list only 5 seconds
   (SX_LOGOUT_ANSWER_MS) after the programs were asked or a program's box was last open; the desktop is grey
   and locked while it waits; Esc, or Cancel in the list or in a program's own box, ends the shutdown.
2. The ssh server takes no new connections; each remote user gets the line "sintranx is shutting down." and his
   line ends as at LOGOUT. All sessions to ending, all reaped, time limit 10 seconds. Nobody can log in, and the
   page says "Shutting down".
3. The programs of session 0 (RT programs, when there are any), the newest first, each when the one before has
   ended or after 2 seconds (chosen), time limit 10 seconds together; the services' order of
   `plan-rt-services.md` comes with them. Then the program ends as at quit, with status 0. What does not end is
   named in the log; the process then ends without freeing it, with status 1 (chosen).
4. MCP `quit` and `--exit-after`: no question, at once. SIGINT and SIGTERM too (chosen: the host wants it). The
   MCP tool `shutdown` asks like the menu. The host window's close box asks as Shutdown does.

Who may: members of the admin group (section 9), at first only SYSTEM; others are refused by name. On the
log-in screen nobody is logged in: its Shutdown button asks for the name and password of an admin, and so does
MCP `shutdown`. Who may is told only to who gave a right password. When the SINTRAN core did not start there are no users, and
Shutdown ends sintranx.

### 5. The log-in screen

- Full desktop, a plain warm colour, in the middle: the name of the system, a "User" field
  a "Password" field, Log in and Shutdown buttons; the users of the locked sessions listed below. TAB, ENTER
  and the mouse. Drawn with `ui.h`, not through 175B (no program may draw a log-in window).
- No start menu, no taskbar.
- The desktop starts at it. `--user NAME [--password TEXT]` logs in at start without it; a refused one
  ends the program with status 1.

### 6. The start menu

The rows Change password, Lock, Logout and Shutdown are there, below a dividing line.

### 7. What is asked of nd-lang (ndmonlib)

Left: CHANGE-PASSWORD, CLEAR-PASSWORD and ENTER use the password functions (`mon_password.h`); MON 44B, 241B
and 326B the word or text they carry. Measured on lane 2: the dialogue texts, ENTER's waiting time and count
of tries. Which numbers a real system gives its terminals: sintranx gives each terminal session the lowest
free one from 2, and 30B has an answer in three of them (BUGS.md S21).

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
  Count 600000 (chosen; one check took 566 ms on the development machine, with that one file optimised;
  2960 ms not optimised, so it always is). The salt comes from the host (`getrandom`, `BCryptGenRandom`).
- **Case:** hashed after SINTRAN's a-z to A-Z, so that one password does not work in one place and fail in another. It loses
  some strength; chosen for agreement.
- **What it does not do:** in a stolen USERS.JSON the word throws out 65535 of 65536 guesses at no cost, and
  opens COSMOS by itself. So the file must not be readable (mode 0600, no SINTRAN name for it), and the modern
  hash mainly stops log-in at the desktop by a text that only happens to have the same word.
- **No password** (SINTRAN allows it; ND-30.003.007 line 776 says SYSTEM and RT should always have one): word 0 or no key,
  and no `password` key. The empty field logs in, a typed text does not (to be measured, request 4f). Every user of
  today is so. Lock still works for such a user. That a user has no password is shown to nobody on the
  screen: not on the page, not at Lock, not at log-in (owner: "dont scream that to anhyone"). A new password that is not empty but has the word 0 is refused.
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
- `places` in the table is how many programs of a subsystem run at once. The ND-100 and the
  ND-500 say 16 each, and each `run` makes a machine of its own.
- A program on the desktop (the Files window, `SxProgram.on_desktop`) has no thread. `sx_program_stop`
  asks, the desktop closes its window and calls `sx_program_closed`.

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

### What is left of the target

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
(`sx_procs_of` never gives it), and Shutdown ends it in order. It has no terminal window.

## Steps

Sizes: S a few hours, M a day or two. Each ends with all tests green.

| # | Step | Size | What proves it |
|---|---|---|---|
| K1 | Task manager: own session, "See all", End; `sx_program_end` with the table of section 10 | M | each cell of the table as a case, with a refusal for every "no"; kernel lines have no number; a busy native program is shown as not ending and nothing is freed |

## Questions for the owner

- **Q1.** The menu: programs on top, then a line, then Lock, Logout and Shutdown at the bottom
  (recommended, built so), or these three at the top with the line under them?
- **Q6.** May every user switch the task manager to "See all" (to look, not to end others' programs), or only the admins,
  at first SYSTEM (recommended: reading of the answer)? SINTRAN shows every user who is logged in, but not
  everybody's RT programs. Can be built without the answer.
