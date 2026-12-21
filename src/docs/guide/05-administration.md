# 5. Administration

[Guide index](README.md)

The tools in this chapter are in the start menu of user SYSTEM only.

## Users

The Users tool looks after the users of the root (the list in `USERS.JSON` and their folders).
Its menu bar has File (Close, the same as the close box) and User (Create, Delete, Give space,
Take space, Clear password: the same as the buttons of those names). The window has two rows under
the list. The first, Name, has Create, Delete and Clear password: as on SINTRAN III, CREATE-USER
takes a name only and a new user has no pages. The second, Pages to give or take, has Give space and
Take space, which move the number of pages typed there from the directory to the user and back, as
GIVE-USER-SPACE and TAKE-USER-SPACE do; Enter in that field is Give space. The line under the list
says how many pages of the directory are given to no user.

Clear password is how SYSTEM resets a password, as on SINTRAN III: it asks first, then runs
CLEAR-PASSWORD for the user. SINTRAN cannot set another user's password, only clear it; the user
then logs in with the name alone and sets a new password with CHANGE-PASSWORD. A session the user
has logged in already goes on.

![The Users tool, opened by SYSTEM: the users SYSTEM, GUEST and DEMO, a name field and the Create, Delete and Give space buttons.](images/users-tool.png)

## Services

Services are the parts sintranx starts at boot or by hand - the ssh server is one. The Services
tool shows each one's state and start mode (automatic, manual, disabled) and starts and stops it.
Each service has its record `SINTRANX/services/NAME.SRVC`. A stop with users still connected
asks first; each user is told, their program ends and they are logged out.
Its menu bar has File (Close, the same as the close box) and Service (Start, Stop, Restart,
Automatic, Manual, Disabled: the same as the buttons of those names). The line under the buttons
says what the chosen service runs - a part built into sintranx (`SINTRANX:name`) or an ND program -
and its settings and comment.

![The Services tool: the SSH service, stopped, start mode manual.](images/services-tool.png)

### The COSMOS file server

The service `FASERV` (row "COSMOS file server") is the COSMOS file server `*FA-SERVER`: other
systems on the XMSG link read and write files in this sintranx's root through it, the files
opened as the user the client names. It is off at first: its record
`SINTRANX/services/FASERV.json` is made with start mode manual and no settings, and while it is
stopped nothing is named `*FA-SERVER`. (A service name is at most 7 letters and digits, so the
longer name COSMOS-FILE-SERVER cannot be one.)

To switch it on, as SYSTEM in the Services tool, give it two settings in its Settings field and
press Start (or set the start mode to automatic to start it at every boot):

```
token=90BB conversation=42
```

- `token` (hexadecimal, required): the word the server puts on its replies. Real servers were
  seen using 90BB (D102) and 9081 (D100); how a real server picks it is not known, so sintranx
  has no default.
- `conversation` (hexadecimal, required): the number of the first conversation; it counts
  up by one per conversation. Real servers' numbers were small (0004, 003F, 0042 to 0046).

When it runs, the row says `*FA-SERVER port XXXX`, and each open conversation shows as a user
of the service. A request the server cannot answer yet (a directory listing, for one) stops the
whole server; the log names the case.

## Initial commands

SINTRAN III carries out its initial commands (start-up commands) as SYSTEM when it starts.
sintranx keeps them in the host file `SINTRANX/initial-commands.txt` in the root, beside
`services/`: one command a line, written as `LIST-INITIAL-COMMANDS` prints them; empty lines are
skipped; at most 32 lines of under 120 characters. At boot sintranx reads the file, gives the
list to `LIST-INITIAL-COMMANDS`, and carries out each line in order as SYSTEM. No file: no
initial commands.

Each line's text goes to terminal 1, the console (chapter 4, Console), as real SINTRAN prints it
at boot (measured on lane 2): no echo of the line, no number, and no empty line at the end where
the same command typed at `@` has one before the prompt. A line that fails prints its error text
and SINTRAN goes on with the next one, as on lane 2. For example the lines `XYZZY-NONE`,
`SET-ERROR-DEVICE 1` and `RT XYZ` leave this on the console:

```
"XYZZY-NONE"
NO SUCH FILE NAME

ILLEGAL PARAMETER
```

A line sintranx cannot carry out yet (today `ENTER-DIRECTORY`, a program named as a command, a
command that asks a question) is not done and prints nothing; the log names it and says why
(BUGS S41), and sintranx goes on with the next line. Example, the lane-2 pack's list:

```
ENTER-DIRECTORY PACK-ONE DISC-75MB-1 0
SET-ERROR-DEVICE 1
BATCH
APPEND-BATCH 1 (SYSTEM)LOAD-MODE:BATC SYSTEM-OUTPUT-1
```

Here `SET-ERROR-DEVICE 1`, `BATCH` and `APPEND-BATCH` are carried out: batch process 1 starts,
`WHO-IS-ON` lists it as `670  SYSTEM`, as on lane 2, and it runs the job `(SYSTEM)LOAD-MODE:BATC`.

## Batch jobs and the start-up job

A batch job is a file whose first line is `@ENTER <user>,<password>,<project>,` and that ends with two
ESC characters. Between them are commands, and the lines programs read, as in a mode file. A batch process
(started with `BATCH`) runs the jobs given to it with `APPEND-BATCH <batch no.>,<input file>,<output file>`,
one after the other, in a session of its own with no window (terminal 670 for process 1). What the job
prints is added to the end of the output file (it must exist; a name without type is `:SYMB`), after a
heading with the user and time, and followed by the log-out lines. `LIST-BATCH-QUEUE 1` shows the jobs
waiting; `LIST-BATCH-PROCESS` shows the one running.

Norsk Data's own example, on the SINTRAN packs, is a pair of files: a mode file with the work, and a batch
job that runs it. For the XMSG names and routes of the next section:

`SYSTEM/XMSG-STARTEX.MODE` (the work):

```
@XMSG-COMMAND
DEFINE-LOCAL-SYSTEM,900
DEFINE-REMOTE-NAME,,LANE2,100
DEFINE-REMOTE-NAME,,LANEB,200
DEFINE-REMOTE-NAME,,RETROIO,901
DEFINE-SYSTEM-ROUTE,,LANEB,LANE2
EXIT
```

`SYSTEM/XMSG-STARTEX.BATC` (the job; the last line is two ESC characters, written here as `<ESC><ESC>`):

```
@ENTER SYSTEM,,,
@MODE (SYSTEM)XMSG-STARTEX:MODE,,
<ESC><ESC>
```

Two ways to run it:

1. **By hand**, logged in as SYSTEM: `@MODE (SYSTEM)XMSG-STARTEX:MODE,TERMINAL` - the lines run at once
   and print on your terminal.
2. **At every start**, as SINTRAN installs do: create the output file once (for example an empty
   `SYSTEM/SYSTEM-OUTPUT-1.SYMB`), and end `SINTRANX/initial-commands.txt` with

   ```
   SET-ERROR-DEVICE 1
   BATCH
   APPEND-BATCH 1 (SYSTEM)XMSG-STARTEX:BATC SYSTEM-OUTPUT-1
   ```

   At boot batch process 1 runs the job; its output is in `(SYSTEM)SYSTEM-OUTPUT-1:SYMB`. After start-up,
   `CONNECT-TO` and `LIST-SYSTEMS` at `C-T:` list 100 LANE2, 200 LANEB, 900 (this system) and 901 RETROIO.

Not yet (each stops by name): an input file that does not exist, `TERMINAL` as the output, a job with a
password or project on its `@ENTER`, another user than SYSTEM giving `APPEND-BATCH`.

## XMSG systems: names and routes

The names of other systems, used by `LIST-SYSTEMS` and `CONNECT-TO` in the COSMOS program
`COS-CONN-TO-E02`, are set the way a SINTRAN III operator sets them: with the real program
`XMSG-COMMAND`, logged in as SYSTEM. This system's own number is the setting `system_number` in
`SINTRANX/settings/XMSG.json` (900 unless changed); `DEFINE-LOCAL-SYSTEM` must give that same number,
another number is refused ("Local system number already defined"), as on a real SINTRAN III.

The usual way is a mode file, as in the COSMOS Operator Guide (ND-30.025.02, `XMSG-START:MODE`). Put the
lines in a file such as `SYSTEM/XMSG-START.MODE` and type `MODE XMSG-START,TERMINAL` as SYSTEM:

```
@CC XMSG start-up for this sintranx: system 900, the lane-2 and RetroIO systems
@XMSG-COMMAND
DEFINE-LOCAL-SYSTEM,900
DEFINE-REMOTE-NAME,,LANE2,100
DEFINE-REMOTE-NAME,,LANEB,200
DEFINE-REMOTE-NAME,,RETROIO,901
DEFINE-SYSTEM-ROUTE,,LANEB,LANE2
EXIT
```

Each line answers `Ok`. Leave the first field of `DEFINE-REMOTE-NAME` and `DEFINE-SYSTEM-ROUTE` empty
(this system) or give this system's own number. Afterwards `LIST-SYSTEMS` at `C-T:` lists every name;
a system no link reaches shows `UNAVAIL.` (or an empty status when it has a route), and `CONNECT-TO` it
answers `Remote system <name> not available`, as on SINTRAN III.

To run it at every start, put it in a batch job given by the initial commands (section "Batch jobs and
the start-up job"). Not yet: XMSG-COMMAND's own
`LIST-SYSTEMS` (stops by name, XMSG function XFSIN), a route via a system with no name, and a second
route for the same system.

## The ND-100 machine

Programs run on the ND-100 machine described by `SINTRANX/settings/ND100.json` in the root. sintranx reads it
when it starts, and writes it with the defaults when it is not there:

```
{
  "cpu": 100,
  "fpu": 48,
  "mmu": 2
}
```

| Key | Values | Default | What it sets |
|---|---|---|---|
| `cpu` | 100, 110, 120 | 100 | the CPU model: ND-100/CX, ND-110/CX or ND-120/CX (which instructions exist) |
| `fpu` | 32, 48 | 48 | the floating point width. A program built for the other width runs wrong |
| `mmu` | 1, 2 | 2 | the paging system: 1 = paging system I (4 page tables), 2 = paging system II (16 page tables) |

A value outside its list, or no `cpu` or `fpu`, stops sintranx at start with the file and the key named.
A file with no `mmu` was written before that key existed (2026-12-21), when the machine always had paging
system II, so it means 2. MON 262B (GetSystemInfo) answers from `cpu` and `fpu` as
SINTRAN III does on that machine. The lane-2 SINTRAN III would not start on paging system I, so keep `mmu` at 2
unless a program needs the other.

## Log in over ssh

`--ssh` (or starting the SSH service) runs an ssh server inside sintranx, on 127.0.0.1:2222 unless
told otherwise. `ssh USER@127.0.0.1 -p 2222` gives a SINTRAN terminal with its own @ command line
and session. Everything about it: [../ssh-server.md](../ssh-server.md). (No picture: an ssh client
is not a sintranx window.)
