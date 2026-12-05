# Plan: RT programs and boot services

Outstanding work only; finished items are deleted. Owner's request of 2026-12-02.

**Next:** the rest of V0 (the keys not read yet, the states waiting and failed, restart rules). V3 and later wait for L1 of
`plan-sessions.md`.

Marks: **(inference)** was not seen directly. **[not found: ...]** is a SINTRAN III
fact that was looked for and not found; nothing is stated in its place. Numbers marked
"chosen" are picks of this plan, easy to change. Read at sintranx 56885cc and the ndmonlib it pins.

SINTRAN facts carry their source and its line number in NDInsight: **RTG** Real Time Guide ND-60.133.02A,
**VSX** System Documentation ND-820023.1, **SUP** System Supervisor ND-30.003.7, **TUN** Tuning Guide
ND-30.049.1, **LREL** L release ND-860230.6, **LM** ND-500 Loader Monitor ND-60.136.04A, **YAML** the
call descriptions (from ND-860228.2). Those lines were read; none was run on lane 2.

## What the owner asked for (2026-12-02)

More sintranx services, set up and started when sintranx boots, much like Windows services, but as
programs with no terminal. Their binary may be ND-100, ND-500 or native. SINTRAN's name for it is RT
(real time); the owner's assumption is that RT programs were served before terminal users. That is not a rule: both are
in one queue ordered by priority, and an RT program may be above or below a terminal's program (RTG 5078,
section 4).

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
| Can be stopped by hand | yes: the user it runs for, or SYSTEM | yes: its user, or SYSTEM | no |

An RT program that a user starts with SINTRAN's own command, with no service record, is an RT program
but not a service: it is listed in the same group and is not restarted. SINTRAN's commands for RT programs are for a
user logged in as RT or SYSTEM (RTG 1224). In SINTRAN a terminal's program is itself an RT program,
BAKnn (RTG 1397); in sintranx's lists only those with no terminal are called RT programs.

**SINTRAN had a service manager of its own**, for the servers ND delivered with SINTRAN: LIST-SERVERS shows name,
version and start code (0 by hand or never, 1 at SINTRAN's start, 2 by START-SERVERS); START-SERVERS
starts those that are passive; both for SYSTEM only (LREL 907-923, 950-960). Our START=MANUAL is code 0 and BOOT is code 1. Code 2
has no counterpart until its table is known ([not found: where the table is and how START-SERVERS reads it]).

**User.** In SINTRAN an RT program has no logged-in user: it reaches files as user RT, and looks in SYSTEM's
files when no user is named (RTG 7808, 7814). So the default here is `USER=RT`, and RT must be in
USERS.JSON (else refused by name). RTENTER must have been given since start before RT programs use
files (RTG 7810); sintranx does it once at its start, by ndmonlib's command when that exists (request 6).
A service that runs as another user is sintranx's own addition. It is what "an RT program in a user's name"
(owner, 2026-12-02) needs. Starting a program as another user without the password is to be measured first (nd-lang's
plan, 4.1), so until request 5 every user but RT is refused by name.

**ND-500.** No ND-500 RT description was found. A process on the ND-500 may be taken by an ND-100 RT
program with the N500M call (LM 4887-4889), which is how an ND-500 server ran (inference). A service whose
program is a :DOM that sintranx starts straight is therefore sintranx's own: to the records it is an RT
program like the others.

**No terminal.** A service gets a terminal session (`SxSession`) with no window. Writing to the
terminal goes to its output file (section 2). A terminal read, and any window call that opens a window (175B), stops
the program by name: "this service has no terminal".

**Device 1 in an RT program - MEASURED on lane 2, 2026-12-05** (nd-lang probes DEV1A and DEV1B, RT-loaded
with DECLARE-PROGRAM and started with RT; `docs/measurements/rt-loading-lane2-2026-12-05.md` section 4 there).
With the console (terminal 1) logged in as SYSTEM at the @ prompt: **OUTBT (2B) to device 1 without a
reservation writes to the console** (skip return, A kept); **INBT (1B) from device 1 takes the error return at
once with A 5, "Device not reserved"** (Monitor Calls line 22741); **RESRV (122B) of device 1, output and input
part, wait flag 1, gives -1** both times, and after it OUTBT still writes and INBT still gives error 5. Neither
program was ended by these calls. Not measured: the same with nobody logged in on the console.

**What a service does with its terminal output (owner, 2026-12-05):** exactly what real SINTRAN does, as
measured above - its device-1 output goes to the console (terminal 1), its device-1 input gets error 5 - and
also each output line is copied to the service's log, marked there as a sintranx addition. Nothing built yet.

The text that follows is the reading from the manuals made before the measurement:

**Device 1 in an RT program (the manuals).** In an RT program logical device 1
is the system console (terminal 1), not a terminal of its own: "In RT programs, this will instead refer to
the system console" (RTG 13555); "Device number 1 is console terminal" (Monitor Calls, DeviceControl notes,
NDInsight `Developer/MON/Monitor Calls.md` 22644); the monitor calls that take a device number say "Only
used by RT programs. Your own terminal is always used in background program" (Monitor Calls 10626, 19531).
To use it the RT program must reserve it first: "An RT program can write a user defined error message on any
terminal including the error device as long as the terminal has been reserved. Some routine libraries write
to device 1, the console, regardless of the current error device" (RTG 9730); "device number 1 must have been
explicitly reserved prior to this" (Fortran CONNECT, RTG 13301; the same advice for BASIC PRINT/INPUT, RTG
13557). An error in an RT program's monitor call gives "an error message on the error device (default:
console) or leave[s] -1 in the A register. Serious errors terminate the program" (RTG 3767). So the answer
to "thrown away, an error, or the console" is: the console, once reserved; without the reservation an error.
**Which error, and whether the program is ended, is NOT MEASURED** - neither manual says, and the terminal
byte path (MON 2B GOTAB M2 071635B to the level-4 byte worker) is not carved (L07 `mon-analysis/2B-OutByte`:
only YFPUT, the file path, is byte-proven; the NPL source has no level-4 byte worker). The measurement still
to be made on lane 2: an RT program (RT-LOADER, then RT) that makes OUTBT (2B) and INBT (1B) to device 1
without RESRV, then with RESRV (122B) of device 1; what A holds, what the console shows, whether the program
ends. For sintranx this means a service has no console of its own; "the console" of a service is sintranx's
own choice, to be decided with the owner after that measurement. Nothing is built for it yet. An RT program could reserve a terminal and use it (RTG 6193);
sintranx refuses that by name for now. It must not have terminal number 1: today every session has it, with its
scratch file SCRATCH01 (`plan-sessions.md`), so two programs would share one scratch file. An RT program had no scratch file ("file 100") at all
(RTG 7840), so a service gets none.

**Open files.** In SINTRAN all RT programs share ONE list of open files, with numbers from 100B, and the
end of an RT program does not close them, so that one program may go on with another's file (RTG 7818,
7949; Fortran that is not reentrant closes its own files at a normal end). The owner's decision for a process record is the opposite (open files are given back when the
program ends). Files are closed at the end (Q3, section 10). Native services have files of their own.

## 2. The service record

One JSON file for each service, `SINTRANX/services/NAME.json` in the SINTRAN root, beside `USERS.JSON`
(owner, 2026-12-04: sintranx's own records are not kept in a SINTRAN user's folder, so no SINTRAN program
lists or changes them; until then they were SINTRAN files `(SYSTEM)NAME:SRVC`, and sintranx moves any such
file there once at start; an old KEY=VALUE `NAME.SRVC` is read once and written again as JSON). One JSON
object: name, program, start, after, and since 2026-12-04 parameters (named values the service reads at
its start, such as the ssh server's port and address) and a comment; ssh-server.md shows one. The table
below gives the fields by their old KEY names. One file each, so a bad write or a bad line hurts one
service only. Written whole to `NAME.json.new` and renamed over the old file. An unknown key, a missing key or a
bad value is refused with the file, the line and the reason; the other services go on.

| Key | Values | Default |
|---|---|---|
| NAME | as the file; at most 7 characters, A to Z and 0 to 9, as an RT name (RTG 2928) | from the file |
| PROGRAM | a SINTRAN file name with user and type, `(SYSTEM)X:PROG`; or `NATIVE:name` for a built-in native program of `subsys/native` | required |
| ARGUMENTS | text the program gets as its command line | empty |
| USER | a user of USERS.JSON | RT |
| START | BOOT, MANUAL, INTERVAL n unit, AT time, DISABLED | MANUAL |
| PRIORITY | 1 to 255; 0 is refused, as such a program never runs (RTG 5012) | 32 (chosen: ND's server programs had 32 and 33, TUN 1967-1977) |
| AFTER | names of services, which must run first | none |
| RESTART | NEVER, FAILURE, ALWAYS | FAILURE |
| STOPTIME | seconds allowed for an ordered stop | 10 (chosen) |
| OUTPUT | a SINTRAN file that gets its terminal output and why it ended | `(SYSTEM)name:SLOG` |

The machine is not a field: the subsystem that claims the file decides it (`plan-sessions.md`,
"Target"). A `.snx` file (a WebAssembly module, decided 2026-12-04, `plan-native-apps.md` step 6) is
refused by name until running one is built; services may be `.snx` programs then.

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
call, fault, aborted, not loaded. The value is there (`SxProgramEnd`, subsys.h). The manager does not test the kind of machine anywhere.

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
2. The manager reads every `SINTRANX/services/*.json`, checks it, and works out the order.
   - AFTER names a service that is not there, or is DISABLED: refused by name.
   - A ring of AFTERs: every service in it is refused, with the ring written out.
3. BOOT services start in order, those with no order between them by name. The next waits for "running" of
   those in its AFTER, not for the rest. A service whose AFTER failed stays "waiting for X, which failed".
4. The log-in screen and the desktop do not wait for this, so a service that does not start cannot keep users out.
5. `--no-services` starts sintranx with none, so that a bad service can be mended. MCP and the
   services window can still start them one by one.

### Starting services from the command line (built 2026-12-04)

Decided by the owner, 2026-12-04:

- `--start-service=NAME` starts service NAME at this boot, with the services in its AFTER first, as a
  BOOT service starts. Its record is not changed. It may be given more than once, for several services;
  small letters are taken as capitals; a name given twice counts once.
- It is refused by name, in the log, and the service stays stopped: a service that is not there
  (`--start-service=NOPE: refused: no service NOPE`), a service whose record says DISABLED, a service
  that needs a DISABLED service (also through others), a service in a ring of AFTERs. A bad name (empty,
  more than 7 characters, another character than A to Z and 0 to 9) is refused as a whole. sintranx
  goes on starting in every case.
- A record that says **DISABLED never starts**: not at boot, not by hand, not from the command line.
  MANUAL and BOOT records can be started from the command line.
- `--ssh` is a shorthand for `--start-service=SSH`; `--ssh-port` and `--ssh-address` start the ssh
  server too (ssh-server.md).
- `--help` lists these options with the others.

Code: `sx_services_options` and `sx_services_boot_once` (`src/services/services.h`), called from
`main()` after every service is added and before `sx_services_boot`. Tests: `unit_services`
(service_start_option, service_options), and the app tests `help_app` and `start_service_app`.

The SINTRAN start-up mode file (`plan-native-apps.md`, OS part 5) may start RT programs too: those are RT
programs without a record. In SINTRAN the start program starts the timer program, the time slicer and the file tables, then
gives the initial commands as SYSTEM, then enters user RT, then runs the cold-start file, then starts the
error program (VSX 8464-8469, 8557, 8573-8650). The programs of an installation were started by a
batch job, LOAD-MODE, which an initial command appends at every warm start (SUP 2975-3020, 16649). So here the start-up
mode file is run first, then the BOOT services.

### Stop, abort, restart

- **Stop** asks. A native program is woken with the stop answer its window call and its waits get
  (`sx_proc_stop`). An ND program cannot be asked by sintranx, so stop of an ND service is an abort. In SINTRAN
  ABORT ends the program, takes it out of every queue, gives back its reservations, gives no error
  report, and stops it from being run again until it is started by RT, SET or ABSET (RTG 5596-5611).
  Files stay open ("Open files", section 1). Nothing read says that a program can catch it.
- **Abort** ends at the CPU's next slice (5000 instructions on the ND-100, 4096 on the ND-500;
  the `nd100_run.h` tick and nd-lang's plan-many-cpus). A native thread cannot be ended safely by force; it
  becomes "not ending".
- **Restart** is stop, then start when it has ended.
- Reservations, and files (Q3), are given back by ndmonlib at the end of the program. Today a reservation
  belongs to a terminal session and is given back at its log-out, not at a program's end (request 2).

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

SINTRAN's own way is a program that is started when any user RT program ends by an error, QERMS or ABORT
(DEFINE-TERMINATION-HANDLING RT, ENABLE-TERMINATION-HANDLING RT); it asks RERRP which one and why, and
may restart it (RTG 9848-9864). The restart table is sintranx's own beside it. When ndmonlib has the
termination handling, a service must not be restarted by both: the manager then leaves a program alone
while a handler is enabled (V9). That an aborted service is not restarted agrees with SINTRAN.

The reason a service ended is written in the form SINTRAN gives the error device,
`hh.mm.ss ERROR n IN program AT address: text` (SUP 13895-13912), in the output file and the log. SINTRAN
sends run-time errors of RT programs to the error device (SUP 13890); sintranx's error device for
services is the log file (chosen).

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
thread for the next due one. The queue's rules, which are ndmonlib's to keep:

- Due while it still runs: it is run once more when it ends, only once however often it was due (RTG 2791,
  3523, 5198). It is never run twice at the same time.
- INTERVAL is the least time between two starts, and a delay is carried to the next ones (RTG 5487); when
  a delay is two intervals one run is lost (YAML 103B).
- AT is once, and a time already past today means tomorrow (RTG 5322). So a daily service is AT with
  INTERVAL 24 hours (inference: RTG says nothing of the two together in the lines read). The record allows both.
- Due while sintranx was not running: skipped and logged (chosen). [not found: what SINTRAN does about times
  that passed while the machine was off; a start time is kept as time units since restart (RTG 5198).]

### The limit of machines

16 ND-100 and 16 ND-500 programs run at the same time (BUGS S14); a service that goes on for ever keeps
its place. A service never waits in the machine's queue: with no free place it is refused by name. The limit
is asked of the subsystem (`available()`, its count of programs at once), not written down for a machine name.
Same with `.snx`.

A limit of another kind, found by reading: **a program that suspends itself stops everyone.** MON 104B sleeps in
the call (`mon_clock_hold`, ndmonlib `mon_clock.c`) and sintranx makes every call on the kernel
thread, so a service doing "wait a minute, work, wait" stops all calls of all users each minute. Not
run, only read. ndmonlib has a way for a call to wait off that thread (`mon_wait.h`), which 104B
does not use. Request 1; no ND service that waits by 104B can be a good service before it.

### Shutdown

After the log-in sessions have ended (`plan-sessions.md` section 4): nothing new starts; services are
stopped in the opposite of the start order, those without order between them together, each with its
STOPTIME and 60 seconds for all (chosen). What has not ended is named in the log; the process then ends without freeing it. MCP
`quit` and `--exit-after` stop all at once, with no waiting in order. In SINTRAN
a controlled stop is done by hand or by a mode file: users log out; batch, printers, XMSG, the ND-500 and the RT
programs with RT-open files are stopped; the lists are looked at for anything active or open; then
STOP-SYSTEM (SUP 2125-2190). SINTRAN gives no order among them, so the order here is sintranx's own. A LIST-RTOPEN-FILES
that is not empty is named in the log.

## 4. Priority

SINTRAN's rule:

- One execution queue for RT and terminal programs (RTG 5078), in order of priority, 0 to 255, a newcomer
  behind those of its own (VSX 1325, RTG 5012-5014). The first in it that does not wait runs. Priority 0 never runs. A
  higher newcomer takes the CPU at once (RTG 1415-1417). Two of one priority do not share: the
  first runs until it ends or waits.
- An RT program's priority is fixed unless PRIOR changes it. A terminal's is moved by the time slicer RTSLI, a
  program of priority 128 that runs every half second and lowers a program that has used its time (one unit
  is 240 ms of CPU), and raises it at a break or escape (VSX 1927-1933, 2104-2110; TUN 1895-1905).
- Usual values: terminals 16 to 48, batch 14 to 37, file servers 23 to 33, spooling 44 (TUN 1967-1977);
  RTERR and TIMRT 64, RTSLI 128 (RTG 2904-2925). So an RT program of 32 is above a terminal that
  computes and below one that has just had a key. ND's advice while testing: not above 40 (50B), so
  that a terminal can still stop it (RTG 4994).
- A program waiting for a device stands in a queue ordered by priority, behind its equals (RTG 5008).
- The sources disagree whether an RT program can be time sliced: TUN 1845 says not, VSX 1931 and 2057 say any
  can be put in. Treated as "not" until measured. An ND-500 process has two
  priorities, the ND-100 one used when monitor calls are made for it (TUN 1849).

[not found: the scheduler's own code; a default priority for languages without one; the order in which
monitor calls of several programs are served.]

The RT description has words for the initial and current priority, INPRI and PRITY (nd-lang
`plan-sintran-state.md` 3.1, from a symbol list).

sintranx is not one CPU with many programs: each program has a host thread, and with many CPUs they run truly at
the same time. Priority therefore has four places, and only some can be honoured exactly:

| Place | What sintranx can do | Exact? |
|---|---|---|
| Order in the kernel's call queue | take the highest priority first, first come first served within one | that SINTRAN serves calls so is inference from its other queues (RTG 5008); a call already running is not cut off. Today the queue is in order of arrival (`kernel.h`) |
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

Order of building: the call queue first (after request 7), then the gate, after
several programs at once exist; before that, with one ND program of a kind, it has nothing to choose
between. The gate's cost, and the price of it: with strict order a loop in a high program holds up
everyone below for good, as on one CPU. Whether that is wanted on a machine with many is Q2. A faithful gate
needs the time slicer too, as a terminal's priority moves; without it every terminal would keep one number.
Its tables and classes (VSX 4.2 on) are not carved, so V12 is larger than the gate. Until
built, PRIORITY is kept in the record, shown, and said to be not used. It never claims an effect.

## 5. Who sees and controls it

| Place | What |
|---|---|
| Task manager, group "RT programs" | the running ones: service name, machine, owner, state, since when. All users see it |
| Services window (start menu "Services", native; wears the system band, as the system's question boxes do, because it changes the whole system - owner 2026-12-04, built) | all services: state with its reason, start kind, AFTER, last end; buttons Start, Stop, Abort, Restart; the output file's last lines; a form for the record. Buttons are off, and say why, where section 6 does not allow them |
| SINTRAN commands | through ndmonlib only, each measured first. HELP printed these (`metadata/sintran_commands.txt`): RT, ABORT, RTON, RTOFF, PRIOR, SET, ABSET, INTV, CONCT, DSCNT, LIST-RT-PROGRAMS, LIST-RT-DESCRIPTION, LIST-TIME-QUEUE, LIST-EXECUTION-QUEUE, GET-RT-NAME, RT-PROGRAM-LOG, RT-LOADER, START-SERVERS. RT commands are for RT and SYSTEM (RTG 1224). ABORT and SET are as in section 3; RTOFF keeps a program from being started and lets a running one go on
(RTG 5642-5684), which is what START=DISABLED asks of it. START-SERVERS and LIST-SERVERS: section 1. Until then sintranx prints `not in sintranx yet`, as today. sintranx adds no command of its own |
| MCP tools | `service_list`, `service_start`, `service_stop`, `service_abort`, `service_restart`, `service_log` (the last lines of the output). MCP is a system tool and not a user; the log says "MCP" |
| Audit log | every action and every refusal (section 2) |

A command acts on RT programs by ndmonlib's RT table: request 3 is that a running service has an entry there, with a hook to the
manager for start and abort. So the window, the command and MCP end in one queue.

## 6. Security

- **Install, change, start:** SYSTEM (decided: system actions need SYSTEM; whether the admin group of
  `plan-sessions.md` may too is settled there). **Stop, abort:** SYSTEM for all but the kernel's own parts;
  another user only the RT programs in his own name (owner, 2026-12-02). **Shutdown:** the admin group, SYSTEM first.
  So the window's buttons follow the service's user, not only SYSTEM. Any user may look
  at the list; the output file's own rights decide who reads it. A `MANUAL` service of a normal user's own is not planned.
- **What it may do:** what its user may, by ndmonlib's checks, and SINTRAN's own RT rights: the calls that start, stop and set the priority of RT programs
  are marked for users RT and SYSTEM (YAML 100B, 103B, 105B, 110B; 151B is for all). [not found: calls that
  are for RT programs alone.] No call is added. No windows, no keyboard, no other program's
  memory. No limit on CPU time exists.
- **Files:** record and program must not be writable by others (section 2). The rights are read at
  start, so a later change shows at the next start. A program file changed while it runs does not
  change the run (inference: both loaders read the file at the start; not checked for ND-500 segments mapped from files).
- **Not protected today:** there are no passwords (`plan-sessions.md` section 5), so anybody can be
  SYSTEM at the log-in, and so install a service. A native service can damage all of sintranx (one process,
  `os-design.md`). The MCP port is open to every program on the same host. None of these is made
  worse by this plan; the services window says the first one in plain text until passwords exist.
- A service with the name of a SINTRAN RT program is refused. RT names are 7 characters at most and are never shortened
  when typed (RTG 2928-2932).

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
2. **Reservations and files by program**: by session is there (ndmonlib `mon_session_end`); a service's end
   must give back its own only.
3. **RT programs in the records**: an RT description for a program with no terminal (today MonSystem's
   table holds terminals' background programs only, 8 of them, by terminal), a name, a priority, and the
   hooks "start this", "end that". A session with **no terminal and no scratch file**, what device 1 answers then (to be measured), user RT, and the one list of open files that all
   RT programs share (RTG 7818-7840; see Q3).
4. **Time queue and start calls** (100B to 107B, 126B to 130B, 134B to 137B), measured on lane 2.
5. **Starting a program as another user**: what SINTRAN allows; the rule in section 1.
6. **Commands** of section 5, one at a time.
7. The order in which calls of several programs are served, if SINTRAN has one, for the kernel queue.

Also used, from plan-many-cpus: nd-lang steps 2 to 8, 11 to 13 and 16, and its sintranx steps 9 and 15.

## 9. Steps

TADADM, as soon as XMSG works, is the first real RT program to run as a service: its monitor calls and needs
are analysed first (PLAN.md, "TADADM and CONNECT-TO"), and may change the steps below.

S up to half a day, M one to two days (guesses). Each ends with all tests green. Each test is shown to fail first.

| # | Step | Size | What proves it | Waits for |
|---|---|---|---|---|
| V0 | The record's keys USER, PRIORITY, RESTART, STOPTIME, OUTPUT, ARGUMENTS; the states waiting, failed, not ending; restart rules, with a fake clock and fake programs | M | `unit_services`: a 4th bad end gives failed; the rules table row by row | |
| V1 | Service thread and queue, with fake programs | M | two threads ask at once; a program that never ends does not hold the thread; stop order is the reverse of the start order | V0 |
| V2 | Output with no terminal: a console that writes to a SINTRAN file; a read stops by name | S | in `unit_services`: text in the file with the limit and the old copy; a read ends the program with the text | V0 |
| V3 | Real start and stop through `sx_program_start/stop`, with a native test service | M | `test_services`: record, start, running, list in the RT group with session 0, stop, abort, restart; how it ended is a value | L1 |
| V4 | Boot start, `--no-services`, Shutdown order | M | app test: two services with AFTER start in order; one that does not end is named and Shutdown ends in time; the log-in screen is up although one hangs | V3, L8 |
| V5 | Not touched by Logout and Lock | S | app test: a service of session 0 runs through both | V3, L6, L7 |
| V6 | MCP tools; the log lines; the services window | M | `test_mcp_app`: start, stop and list; a user not allowed by section 6 is refused | V3; window: its own piece of work after the editor |
| V7 | ND-100 and ND-500 by hand, the refusals of section 3 | M | `test_services`: by hand with a free place works; with none it is refused by name | V3 |
| V8 | Boot services on the ND-100 and ND-500; restart | M | two terminals and a service run together | requests 1, 2 |
| V9 | RT records and SINTRAN's commands | M | by its lane-2 measurements | requests 3, 6 |
| V10 | INTERVAL and AT through ndmonlib's queue | M | by its lane-2 measurements; a service that is still running when due | request 4 |
| V11 | Priority: the call queue | S | a full queue with mixed priorities is served in order | request 7 |
| V12 | Priority: the gate | M | a lower loop stands still while a higher one computes; it goes on when that waits | V8, Q2 |

V0 to V2 need nothing that does not exist and touch no file of the editor's or the sessions' work
(only `CMakeLists.txt` and `tests/test_main.c`).

## 10. Questions for the owner

- **Q1, answered (owner, 2026-12-02):** every ND-100 and every ND-500 program shall have its own CPU
  instance: at least a system option to run every program, or selected ones, on a CPU of its own.
  "a service will typically never end, it should shit there and do its things, answering xmsg or
  timers or whatever". If one ND-100 CPU were shared instead, there would have to be scheduling
  with each program's own copy of its 2 x 64 K words of memory and its registers. Built as CPUs of
  their own: nd-lang plan-many-cpus. Built 2026-12-02 for both.
- **Q2, answered (owner, 2026-12-02):** "we need a scheduler with prios". Read as: SINTRAN's rule, the
  higher number wins, also when the host has free CPUs (the option recommended); not asked again.
- **Q3, answered (owner, 2026-12-02):** the file is closed when the program ends ("i would think close it
  is the corrrect"). This differs from SINTRAN, where RT programs share one list of open files and reach
  a file by its number (RTG 7818-7838). Two running services do not share file numbers unless a
  program is found that needs it.

`.snx`'s format is decided (2026-12-04, `plan-native-apps.md` step 6); running one is not built yet.
