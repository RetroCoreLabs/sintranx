# Plan: RT programs and boot services

Outstanding work only; finished items are deleted. Owner's request of 2026-12-02.

**Next:** V0 (a service record is read and checked). V3 and later wait for S1 to S6 and L1 of
`plan-sessions.md`.

Marks: **(inference)** was not seen directly. **[SINTRAN: ...]** is a place for a SINTRAN III fact that
another search collects; nothing in this plan states it before it is filled in. Numbers marked
"chosen" are picks of this plan, easy to change. Read at sintranx 56885cc and the ndmonlib it pins.

## What the owner asked for (2026-12-02)

More sintranx services, set up and started when sintranx boots, much like Windows services, but as
programs with no terminal. Their binary may be ND-100, ND-500 or native. SINTRAN's name for it is RT
(real time); the owner's assumption is that RT programs were served before terminal users
([SINTRAN: is it so, and by which rule]).

Already decided: RT programs are services only inside sintranx, never Windows services or systemd
units; they run with no terminal and go on until stopped; commands, the desktop and the MCP server
control them (nd-lang `plan-modern-sintran.md` section 10). Settings and logs are SINTRAN files,
system actions need SYSTEM, and a native program with no terminal is an RT program
(`plan-native-apps.md`). One kernel thread makes every ndmonlib call (`os-design.md`).

## 1. What a service is

A **service** is a kept description (the service record, section 2) of a program that sintranx starts
and looks after. While it runs, it is an **RT program**: a program record with session 0 and an owner
user, in the task list's RT group (`plan-sessions.md`, "RT programs and boot services"). The service
exists when nothing runs; the program record only while it runs. One service has at most one running
program.

| | Service | Session program | System part |
|---|---|---|---|
| Examples | print server, telnet server, a nightly job | editor, a compiler in a terminal | kernel thread, MCP server, desktop |
| Started by | service manager | a user, in a terminal or on the desktop | sintranx itself |
| Log-in session | 0, owner user named | the user's | 0, no user |
| Terminal and windows | none | yes | no |
| Lock, Logout | not touched | ended by Logout | not touched |
| Shutdown | stopped in order (section 3) | ended first | ended last |
| Can be stopped by hand | yes, SYSTEM | yes, its user | no |

An RT program that a user starts with SINTRAN's own command, with no service record, is an RT program
but not a service: it is listed in the same group and is not restarted ([SINTRAN: who may start one and
what it belongs to]).

**User.** A service runs as the user its record names. Every file call is checked by ndmonlib as that
user. Starting a program as another user without the password is, in nd-lang's plan (section 4.1), to be
measured before anything is built. Until that is done only `USER=SYSTEM` is carried out and every
other user is refused by name. This gives a service more rights than it needs; it is named as a limit, and ends
with request 5.

**No terminal.** A service gets a terminal session (`SxSession`) with no window. Writing to the
terminal goes to its output file (section 2). A terminal read, and any window call that opens a window (175B), stops
the program by name: "this service has no terminal". [SINTRAN: what an RT program's write to and read
from the terminal and the error device did.] It must not have terminal number 1: today every session has it, with its
scratch file SCRATCH01 (`plan-sessions.md`), so two programs would share one scratch file. [SINTRAN:
what an RT program had as scratch file.]

## 2. The service record

One SINTRAN text file for each service, `(SYSTEM)name:SRVC` (the type name is chosen), one
`KEY=VALUE` line a field. One file each, so a bad write or a bad line hurts one service only. Made, read and
written through ndmonlib's file calls on the kernel thread, as any SINTRAN file. An unknown key, a missing key or a
bad value is refused with the file, the line and the reason; the other services go on.

| Key | Values | Default |
|---|---|---|
| NAME | as the file | from the file |
| PROGRAM | a SINTRAN file name with user and type, `(SYSTEM)X:PROG`; or `NATIVE:name` for a built-in native program of `subsys/native` | required |
| ARGUMENTS | text the program gets as its command line | empty |
| USER | a user of USERS.JSON | SYSTEM |
| START | BOOT, MANUAL, INTERVAL n unit, AT time, DISABLED | MANUAL |
| PRIORITY | [SINTRAN: range and default of an RT program's priority] | [SINTRAN] |
| AFTER | names of services, which must run first | none |
| RESTART | NEVER, FAILURE, ALWAYS | FAILURE |
| STOPTIME | seconds allowed for an ordered stop | 10 (chosen) |
| OUTPUT | a SINTRAN file that gets its terminal output and why it ended | `(SYSTEM)name:SLOG` |

The machine is not a field: the subsystem that claims the file decides it (`plan-sessions.md`,
"Target"). A `.snx` file is refused by name until the owner has decided that format; nothing here
depends on it.

**Who may write it.** SYSTEM. A file's default rights give a friend write and append (ndmonlib
`mon_file_rights.h`: public R, friend RWA), so a record made with them could be changed by a friend
of SYSTEM. The record is made with no write or append for friend and public, and the manager refuses a
record whose rights are wider, or whose owner is not SYSTEM. The same test is made on the program file:
a file that others may write must not run as its owner. Rights are read at every start.

**Output file.** Opened for append, written by the kernel thread as the service's terminal output. A
limit of 1 MB (chosen): when it is reached the file is renamed `name:SLG1` (one old copy) and a new one
begun. If it cannot be written, the service does not start (refused by name): a service whose
errors go nowhere cannot be looked after.

**The audit log** (`plan-native-apps.md`, OS part 4; not built) is a second file: start, stop, abort, restart,
failure, changed record, refused action, each with time, who (user and session, or "MCP"), and
what. Until it exists the manager writes those lines to `(SYSTEM)SERVICES:SLOG`.

## 3. The service manager

New folder `src/services`, a library: records, the table of states, the order and the rules, with no
SDL window and no emulator header, so that unit tests drive it with a fake subsystem and a fake clock.

**Threads.** One **service thread** owns the table and takes requests from one queue (start,
stop, abort, restart, list, "program n ended", "time n is due"). It never waits for a program and never joins. Each running service
has its own program thread, made by `sx_program_start`. The joins are done by the reaper of
`plan-sessions.md` L5. The desktop, the MCP server and commands put a request in the queue and get an answer back; no
lock is held while anything is called. The open thread question of nd-lang's plan (one thread, a pool,
one each) is answered here by one thread each: a program needs its own CPU state anyway, and a waiting
thread costs little (inference).

**One way in and out.** Start: `sx_program_start` with session 0. Stop: `sx_program_stop(number)`. End:
how it ended, from the subsystem, as a value and not as text: ended itself, stopped by a monitor
call, fault, aborted, not loaded. `sx_run_program` gives -1 and a text today, so this is asked of step S1 of
`plan-sessions.md`. The manager does not test the kind of machine anywhere.

### States

| State | Means |
|---|---|
| stopped | not running, nothing planned |
| waiting | for the services in AFTER, for its time, or for a restart; says for what |
| starting | asked of the subsystem, not yet on the machine |
| running | its program has begun. "Begun", not "ready": an ND program cannot tell us it is ready |
| stopping | asked to end, within STOPTIME |
| not ending | STOPTIME passed and it has not ended; nothing is freed under it |
| failed | ended badly and is not restarted; says why |
| disabled, refused | START=DISABLED; a record that cannot run, with the reason |

A change of state is written to the log and shows at once in the task manager. Only the moves of this
table are possible; an unknown one is an error in a unit test.

### Boot order

1. Kernel thread, SINTRAN core, machines: as `main()` does now.
2. The manager reads every `(SYSTEM)*:SRVC`, checks it, and works out the order.
   - AFTER names a service that is not there, or is DISABLED: refused by name.
   - A ring of AFTERs: every service in it is refused, with the ring written out.
3. BOOT services start in order, those with no order between them by name. The next waits for "running" of
   those in its AFTER, not for the rest. A service whose AFTER failed stays "waiting for X, which failed".
4. The log-in screen and the desktop do not wait for this, so a service that does not start cannot keep users out.
5. `--no-services` starts sintranx with none, so that a bad service can be mended. MCP and the
   services window can still start them one by one.

The SINTRAN start-up mode file (`plan-native-apps.md`, OS part 5) may start RT programs too: those are RT
programs without a record. Which comes first: [SINTRAN: what the machine does at start].

### Stop, abort, restart

- **Stop** asks. A native program is woken with the stop answer its window call and its waits get
  (`sx_proc_stop`). An ND program cannot be asked by sintranx, so stop of an ND service is an abort
  ([SINTRAN: what ABORT does to an RT program, and whether one can catch it]).
- **Abort** ends at the CPU's next slice (5000 instructions on the ND-100, 4096 on the ND-500;
  the `nd100_run.h` tick and nd-lang's plan-many-cpus). A native thread cannot be ended safely by force; it
  becomes "not ending".
- **Restart** is stop, then start when it has ended.
- Files and reservations are given back by ndmonlib at the end of the program (`plan-sessions.md`
  section 7: today a top-level program's end clears the reservations of every session; request 2).

### A service that fails

| Ended how | RESTART=FAILURE | ALWAYS | NEVER |
|---|---|---|---|
| ended itself | stopped | again | stopped |
| fault | again | again | failed |
| a monitor call sintranx does not carry out, a terminal read | failed | failed | failed |
| not loaded, no such file, rights | failed | failed | failed |
| aborted by a user | stopped | stopped | stopped |

Today both ends of the third row look the same from the machine (inference), and both are treated alike.
The third and fourth row would give the same again, so they
are never tried again. A restart waits 1, 2, 4, then 8 seconds (chosen). After 4 bad ends
within 10 minutes (chosen) it is "failed" and stays so until SYSTEM starts it; 10 minutes with no bad end set the
count to zero. Ending itself within 10 seconds counts as a bad end with ALWAYS, else it would start
for ever.

### A service that hangs

What can be seen: it stays in "starting" (waiting for its machine, which the program record
names); "stopping" longer than STOPTIME; a kernel call that takes long (the watchdog of `plan-native-apps.md`, OS
part 1). What cannot: an ND program that loops or waits for ever looks the same as one at work, as
it has no way to say "I am well". So the manager shows its state and time, and SYSTEM decides. A regular
"I am well" message is possible later for programs written for sintranx, over local XMSG. Not planned now.

### Starts by time

INTERVAL and AT are SINTRAN's own time queue, and ndmonlib has none yet: the start calls (100B to 103B, 126B,
127B, 130B) are not built (nd-lang `plan-sintran-state.md` 5.3, step 7; `mon_100B_StartRTProgram.c`
gives error 1013B to an ND-500 program and is not made for the ND-100). A second time queue in sintranx would give
two that do not agree, so there is none: these two kinds are refused by name until request 4. Then
the manager puts the service in ndmonlib's queue, and a timer on the service thread asks the kernel
thread for the next due one. Due while it still runs: [SINTRAN: what happens]. Due while
sintranx was not running: skipped and logged (chosen; [SINTRAN: the real rule]).

### The one-machine limit (BUGS S14)

Until nd-lang's plan-many-cpus is built (its steps 9 and 15), one ND-100 and one ND-500 program run at a
time. A service that goes on for ever on the ND-100 would leave every terminal with "waiting for the
ND-100 machine". And a terminal at CAT-500's prompt would hold up a service for ever. A program cannot be
set aside half way. So until then, unless the owner says otherwise (Q1):

- START=BOOT, INTERVAL and AT with an ND-100 or ND-500 program are refused by name: "needs several
  ND-100 programs at once, not in sintranx yet". They show in the services window as refused, not missing.
- MANUAL is allowed when the machine is free, with the notice that terminals then wait for it, and is
  refused, with the holder's name, when it is not. A service never waits in the machine's queue, and RESTART
  is not done.
- Native services have no such limit and all of this plan works for them.

The limit is asked of the subsystem (`available()`, its count of programs at once), not written down
for a machine name; when nd-lang's steps make the count bigger, the refusals end. Same with `.snx`.

A second limit of the same kind, found by reading: **a program that suspends itself stops everyone.** MON 104B sleeps in
the call (`mon_clock_hold`, ndmonlib `mon_clock.c`) and sintranx makes every call on the kernel
thread, so a service doing "wait a minute, work, wait" stops all calls of all users each minute. Not
run, only read. ndmonlib has a way for a call to wait off that thread (`mon_wait.h`), which 104B
does not use. Request 1; no ND service that waits by 104B can be a good service before it.

### Shutdown

After the log-in sessions have ended (`plan-sessions.md` section 4): nothing new starts; services are
stopped in the opposite of the start order, those without order between them together, each with its
STOPTIME and 60 seconds for all (chosen). What has not ended is named in the log; the process then ends without freeing it. MCP
`quit` and `--exit-after` stop all at once, with no waiting in order. [SINTRAN: whether a controlled
stop ends RT programs, and in what order.]

## 4. Priority

[SINTRAN: the scheduler's rule: range of priorities, which a terminal's program has and how it
changes with time, whether a ready RT program always goes first, what SINTRAN does with two of one priority.]
The RT description has words for the initial and current priority, INPRI and PRITY (nd-lang
`plan-sintran-state.md` 3.1, from a symbol list).

sintranx is not one CPU with many programs: each program has a host thread, and with many CPUs they run truly at
the same time. Priority therefore has four places, and only some can be honoured exactly:

| Place | What sintranx can do | Exact? |
|---|---|---|
| Order in the kernel's call queue | take the highest priority first, first come first served within one | yes; a call already running is not cut off. Today the queue is in order of arrival (`kernel.h`) |
| Waiting for a machine (S14) | highest priority first | yes, but the one that has it is not cut off |
| Running beside lower programs | **a gate**: at each slice a lower program waits while a higher one is ready | yes within a slice, only if sintranx knows who is ready. A ready program is one not in a wait of a call |
| Host's threads | `SDL_SetCurrentThreadPriority` | a hint only: SDL says it may fail or need administrator rights |

Host threads alone cannot keep a SINTRAN rule. On Linux, raising a thread above normal needs a right
that a normal user lacks; its real-time class would be held to 95 percent of the CPU by the kernel.
On Windows, a thread of higher priority stops lower ones for as long as it is ready, and Microsoft warns that
programs must be so only briefly. Both would put the desktop and the kernel thread at risk: a lower
program in a kernel call that a higher one waits for (the reverse case) is as bad. So the
host's priority is **not** used for services, except that the kernel thread and the desktop may be
at least normal. nd-lang's plan-modern-sintran 4.4 says the same: time slices and order are
decided by the SINTRAN part, never by the host.

Order of building: the call queue first (after the SINTRAN rule is known), then the gate, after
several programs at once exist; before that, with one ND program of a kind, it has nothing to choose
between. The gate's cost, and the price of it: with strict order a loop in a high program holds up
everyone below for good, as on one CPU. Whether that is wanted on a machine with many is Q2. Until
built, PRIORITY is kept in the record, shown, and said to be not used. It never claims an effect.

## 5. Who sees and controls it

| Place | What |
|---|---|
| Task manager, group "RT programs" | the running ones: service name, machine, owner, state, since when. All users see it |
| Services window (start menu "Services", native) | all services: state with its reason, start kind, AFTER, last end; buttons Start, Stop, Abort, Restart; the output file's last lines; a form for the record. Buttons are off, and say why, for a user other than SYSTEM |
| SINTRAN commands | through ndmonlib only, each measured first. HELP printed these (`metadata/sintran_commands.txt`): RT, ABORT, RTON, RTOFF, PRIOR, SET, ABSET, INTV, CONCT, DSCNT, LIST-RT-PROGRAMS, LIST-RT-DESCRIPTION, LIST-TIME-QUEUE, LIST-EXECUTION-QUEUE, GET-RT-NAME, RT-PROGRAM-LOG, RT-LOADER, START-SERVERS. [SINTRAN: what each does, who may]. Until then sintranx prints `not in sintranx yet`, as today. sintranx adds no command of its own |
| MCP tools | `service_list`, `service_start`, `service_stop`, `service_abort`, `service_restart`, `service_log` (the last lines of the output). MCP is a system tool and not a user; the log says "MCP" |
| Audit log | every action and every refusal (section 2) |

A command acts on RT programs by ndmonlib's RT table: request 3 is that a running service has an entry there, with a hook to the
manager for start and abort. So the window, the command and MCP end in one queue.

## 6. Security

- **Install, change, start, stop:** SYSTEM (decided: system actions need SYSTEM). Any user may look
  at the list; the output file's own rights decide who reads it. A `MANUAL` service of a normal user's own is not planned.
- **What it may do:** what its user may, by ndmonlib's checks, and SINTRAN's own RT rights ([SINTRAN: which monitor
  calls are for RT programs only]). No call is added. No windows, no keyboard, no other program's
  memory. No limit on CPU time exists.
- **Files:** record and program must not be writable by others (section 2). The rights are read at
  start, so a later change shows at the next start. A program file changed while it runs does not
  change the run (inference: both loaders read the file at the start; not checked for ND-500 segments mapped from files).
- **Not protected today:** there are no passwords (`plan-sessions.md` section 5), so anybody can be
  SYSTEM at the log-in, and so install a service. A native service can damage all of sintranx (one process,
  `os-design.md`). The MCP port is open to every program on the same host. None of these is made
  worse by this plan; the services window says the first one in plain text until passwords exist.
- A service with the same name as a SINTRAN RT program: [SINTRAN: rules of RT names, length]; the
  name is refused if an RT program has it.

## 7. Taken from Windows and systemd, as ideas

| Idea | From | Here |
|---|---|---|
| A record with a start kind (automatic, by hand, disabled) kept by a manager; states with "pending" between | Windows service states ("Service State Transitions", SERVICE_STATUS, Microsoft Learn) | section 3. Windows' wait hint and check point need a program that reports; ND programs do not, so not taken |
| Services started at boot with those they depend on; a service started by hand is started too if one needs it | Windows, "Automatically Starting Services" | not taken in full: AFTER a MANUAL service that is not running is "waiting", so that a service never starts by surprise |
| A count of failures, reset after a quiet time, an action for the n-th | Windows, SERVICE_FAILURE_ACTIONS | the restart table |
| Order and need are two things (After=, Requires=) | systemd.unit(5) | one field, AFTER, means both; simpler, and no need for the other is known |
| Stop in the opposite of start order | systemd.unit(5) | Shutdown |
| Restart rules: no, on failure, always; a limit of starts in a time; some ends never restart; a stop time limit | systemd.service(5), systemd.unit(5) | RESTART, the table, STOPTIME |
| "Started" as soon as the program runs (Type=exec) against told ready (Type=notify) | systemd.service(5) | "running" is the first |
| A run that is due while the last still runs is left alone; missed runs may be run later (Persistent) | systemd.timer(5) | only as a comparison; SINTRAN's rule decides |
| Thread priority | Linux sched(7), Windows "Scheduling Priorities", SDL's header | section 4 |

Read for this plan: the pages named, through a fetch tool that gave summaries for the man pages (systemd.service
and systemd.unit not to their end). SDL's header was read in the repository.

## 8. Requests to nd-lang (ndmonlib)

1. **104B SuspendProgram must wait off the kernel thread** (by `mon_wait.h`), like a wait for input, and be ended by
   abort. And the same look at every call that can sleep or wait, 122B with "wait while busy" first.
2. **Reservations and files by program and session** (`plan-sessions.md` section 7, 1 and 2): a service's end
   must give back its own only.
3. **RT programs in the records**: an RT description for a program with no terminal (today MonSystem's
   table holds terminals' background programs only, 8 of them, by terminal), a name, a priority, and the
   hooks "start this", "end that". A session with **no terminal** (terminal number, scratch file, what a terminal read answers), as measured.
4. **Time queue and start calls** (100B to 107B, 126B to 130B, 134B to 137B), measured on lane 2.
5. **Starting a program as another user**: what SINTRAN allows; the rule in section 1.
6. **Commands** of section 5, one at a time.
7. The order in which calls of several programs are served, if SINTRAN has one, for the kernel queue.

Also used, from plan-many-cpus: nd-lang steps 2 to 8, 11 to 13 and 16, and its sintranx steps 9 and 15.

## 9. Steps

S up to half a day, M one to two days (guesses). Each ends with all tests green. Each test is shown to fail first.

| # | Step | Size | What proves it | Waits for |
|---|---|---|---|---|
| V0 | Record: read, check, write, rights; states, order, rings, restart rules, with a fake clock and fake programs | M | `unit_services`: every refusal by name; the ring; a record a friend may write is refused; a 4th bad end gives failed; the rules table row by row | |
| V1 | Service thread and queue, with fake programs | M | two threads ask at once; a program that never ends does not hold the thread; stop order is the reverse of the start order | V0 |
| V2 | Output with no terminal: a console that writes to a SINTRAN file; a read stops by name | S | in `unit_services`: text in the file with the limit and the old copy; a read ends the program with the text | V0 |
| V3 | Real start and stop through `sx_program_start/stop`, with a native test service | M | `test_services`: record, start, running, list in the RT group with session 0, stop, abort, restart; how it ended is a value | S1, S5, S6, L1 |
| V4 | Boot start, `--no-services`, Shutdown order | M | app test: two services with AFTER start in order; one that does not end is named and Shutdown ends in time; the log-in screen is up although one hangs | V3, L8 |
| V5 | Not touched by Logout and Lock | S | app test: a service of session 0 runs through both | V3, L6, L7 |
| V6 | MCP tools; the log lines; the services window | M | `test_mcp_app`: start, stop and list; a user other than SYSTEM is refused | V3; window: its own piece of work after the editor |
| V7 | ND-100 and ND-500 by hand, the refusals of section 3 | M | `test_services`: BOOT of a :PROG is refused by name; by hand with a free machine works; with a held one is refused with the holder's name | V3 |
| V8 | Boot services on the ND-100 and ND-500; restart | M | two terminals and a service run together; the refusals of V7 are gone | plan-many-cpus 9 and 15; requests 1, 2 |
| V9 | RT records and SINTRAN's commands | M | by its lane-2 measurements | requests 3, 6 |
| V10 | INTERVAL and AT through ndmonlib's queue | M | by its lane-2 measurements; a service that is still running when due | request 4 |
| V11 | Priority: the call queue | S | a full queue with mixed priorities is served in order | request 7, [SINTRAN] |
| V12 | Priority: the gate | M | a lower loop stands still while a higher one computes; it goes on when that waits | V8, Q2 |

V0 to V2 need nothing that does not exist and touch no file of the editor's or the sessions' work
(only `CMakeLists.txt` and `tests/test_main.c`).

## 10. Questions for the owner

- **Q1.** Today only one ND-100 program and one ND-500 program can run at a time, so a service on either
  that never ends makes every terminal user wait for it, for good. Until several can run at once: shall such services be
  refused at boot, with the reason shown (they can be started by hand when the machine is free), and only native ones
  start by themselves (recommended); or shall they start at boot anyway and the terminals wait? Needed at V7.
- **Q2.** SINTRAN ran on one CPU; sintranx runs on many. Once several programs can run: shall an RT program
  that is computing hold back the lower programs, as SINTRAN's rule will say, even when the host
  has free CPUs (recommended as the faithful way: order as on the real machine, a looping service can stop
  all users); or shall they run side by side, with priority only deciding who is served first by the kernel
  (faster, nobody is held up, not as SINTRAN)? Needed at V12.

`.snx`'s format stays the open question 1 of `plan-native-apps.md`.
