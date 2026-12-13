# 4. Desktop tools

[Guide index](README.md)

These are programs built into sintranx. Each is a row of the start menu, and each draws its
window through the same window call (MON 175B) an ND program uses.

## About sintranx

Start menu **About sintranx**, for any user. It says what this sintranx is, in plain text:

- **sintranx**: the version (the latest git tag, or the commit id when there is none, with
  `-dirty` when the tree had changes), the commit, dirty or clean, when it was built, the build
  type, the compiler and the machine it was built on. The version and the build time are also
  at the far right of the task bar, so the release in use is seen at once.
- **Submodules (git commit)**: every library sintranx is built from (ndmonlib, nd100x, nd500x,
  libxmsg, libdap and the others), each with the git commit it was at.
- **Program**: the program file and its MD5, worked out when sintranx started.
- **Now**: the host system and CPU, the number of cores, the memory, the SDL version, how long
  sintranx has run, the SINTRAN root folder, the XMSG system number and name, the terminals and
  how many are logged in, the windows, and the task list's entries by group.

**Copy** puts all of it on the clipboard as text; **Refresh** reads it again. The same text
comes from the MCP tool `system_info`.

## Task manager

Lists what runs: the console windows and their programs, the kernel thread every monitor call
goes through, the SINTRAN core with its root folder, the MCP server, the services.

The list scrolls with the mouse wheel and Page Up / Page Down; the last row says which rows are
shown. To end a program, click its row (it is marked) and press Delete: a program in a terminal
window ends as ESCAPE ends it, and the terminal goes back to the @ prompt; another program of
this log-in is stopped as logging out stops it. Up and Down choose the program above or below.
Services and system parts are not ended here (the Services tool starts and stops services); the
last row says so.

The menu bar: File, Close closes the window; Program, End ends the chosen program, as Delete
does. The list grows and shrinks with the window; the menu bar keeps its size.

![The task manager listing the running consoles, programs and system parts.](images/task-manager.png)

## Control Panel

One window with a button for each area of the system, its name above an icon: Directories &
images, Network, Users, Services, Terminals, Printers, Desktop, Time & date, Keyboard, Sound.
A click on the icon is a click on its button. Users, Services, Terminals, Network, Desktop,
Time & date and Keyboard open the tools of those names (Desktop opens Desktop settings). Users and Services are
for SYSTEM only: for another user the line at the bottom of the window says the area is refused
and who may open it. The other areas have no window yet, and the line says so, for example
"Printers: not built yet."

## Terminals

Start menu **Terminals**, or the Terminals button of the Control Panel. One row for each terminal
this SINTRAN has, in SINTRAN's order, as the monitor-call library has it; the list follows log-ins
and new terminal windows every two seconds. Any user may open it; SYSTEM can set a terminal's
type there (below).

- **Number**: the terminal's number, octal with a B, as SINTRAN prints it (1B is the console).
- **User**: who is logged in there; empty when nobody is.
- **Type**: the terminal type number and its name from the system's VTM file (a terminal window
  is 103, the TDV 2200; 6 after the window's Terminal menu switched it to VT100); "not set" when
  nothing set it. The type belongs to the terminal, not to who is logged in: it stays over a
  log-out and the next log-in, as on SINTRAN III. Its start value comes from `DEVICES.JSON` in the
  root, when there is one.
- **Where**: console (terminal 1), TAD (a log-in from another machine over XMSG), window (a
  terminal window on this desktop), line (a log-in over a network line, such as ssh), free.
- **Bkgnd**: the terminal's background program, BAKnn.
- **Mode**: the terminal mode word (TERMINAL-MODE, monitor call 52B), octal. It belongs to the
  terminal too; a log-in clears only its bit 4B (stop on a full page).

**Setting the type.** Click a row (its number goes into **Terminal:**) or type the number, octal
with a B as the list shows it or decimal; type the new type number in **Type:** and press
**Set type** or Return. This is SINTRAN's own `SET-TERMINAL-TYPE <terminal>,<type>`, as typed at
the @ prompt, and it answers as SINTRAN III does: SYSTEM sets the type of any terminal, logged in
or not; any other user gets YOU ARE NOT AUTHORIZED TO DO THIS; a number that is no terminal, or a
type that is not a number, gives ILLEGAL PARAMETER. The line at the bottom says what happened.

The menu bar: File, Close closes the window.

## Network

Start menu **Network**, or the Network button of the Control Panel. Any user may open it. The
lines, read again every two seconds, show XMSG as it is now:

- **System number** and **System name**: this system's XMSG number (900 unless the root's
  `SINTRANX/settings/XMSG.json` says `"system_number"`) and its name (`"system_name"`; none by
  default).
- **XMSG**: whether XMSG runs, and how many times it was started.
- **Link** and **Partner**: the key `"link"` of the same file - listens or connects, the address,
  the port and the logical unit, and the other system's name and number - and **State**: running,
  or why it stopped or did not start. "Link: none" when the file has no link.
- **COSMOS file server**: running or stopped - the service FASERV, the same one the Services
  window shows.
- **Remote systems** and **Routes**: the other systems and the routes XMSG's router knows.

The same text comes from the MCP tool `network`. To change the system number, the name or the
link, edit `SINTRANX/settings/XMSG.json` and start sintranx again.

**Starting and stopping the COSMOS file server (SYSTEM only).** The buttons **Start file
server** and **Stop file server** start and stop the service FASERV at once, as Start and Stop in
the Services window do; the file server keeps its settings, start mode and comment there. When a
stop would also end services that depend on it, the window stops nothing and says so; stop it in
the Services window, which asks first.

**Adding remote systems and routes (SYSTEM only).** Under the list are two fields, **Name** and
**Number, or via**, and four buttons:

- **Add system**: a system name and its decimal number. Writes `DEFINE-REMOTE-NAME,,NAME,NUMBER`.
- **Add route**: a system name and the name of the system the route goes via. Writes
  `DEFINE-SYSTEM-ROUTE,,NAME,VIA`.
- **Remove system**: only the name. Takes every `DEFINE-REMOTE-NAME,,NAME,` line out of the job,
  whatever the number.
- **Remove route**: only the name. Takes every `DEFINE-SYSTEM-ROUTE,,NAME,` line out of the job.
  Take a system's route out before the system: a route to a system that is no longer defined is
  refused by XMSG-COMMAND at the next start (its answer is in the output file below).

The answer is under the buttons; "The start-up job has no line ..." when there was nothing to take
out. `DEFINE-LOCAL-SYSTEM`, `@XMSG-COMMAND` and `EXIT` cannot be taken out, and the batch job and
the initial commands stay.

Nothing changes while sintranx runs. Each line goes into the start-up job, and takes effect the
next time sintranx starts, when the real XMSG-COMMAND runs it, as on a SINTRAN III machine (see
"Batch jobs and the start-up job" in chapter 5). The window makes what is missing:

- `SYSTEM/XMSG-STARTEX.MODE`, the XMSG-COMMAND lines (`@XMSG-COMMAND`,
  `DEFINE-LOCAL-SYSTEM,<this system's number>`, the lines added, `EXIT`);
- `SYSTEM/XMSG-STARTEX.BATC`, the batch job that runs the mode file;
- `SYSTEM/SYSTEM-OUTPUT-1.SYMB`, where the job's output goes - XMSG-COMMAND's answers to each line
  are there after the next start;
- the initial commands `SET-ERROR-DEVICE 1`, `BATCH` and
  `APPEND-BATCH 1 (SYSTEM)XMSG-STARTEX:BATC SYSTEM-OUTPUT-1`, each added to
  `SINTRANX/initial-commands.txt` only when the file does not have it already.

The line under the buttons says what was written. A line the job has already is not written
twice. XMSG-COMMAND (`SYSTEM/XMSG-COMMAND.PROG`) must be in the root for the job to work.

## Desktop settings

Start menu **Desktop settings**, or the Desktop button in the Control Panel. Any user sets the
meaning of two keys at his own @ prompt:

- **Keys at @**: who gets TAB and BACKSPACE at the @ prompt. `sintran` is SINTRAN III's meaning
  (TAB fills with spaces to the next tab stop, BACKSPACE copies the rest of the previous line);
  `pc` makes TAB complete a command name and BACKSPACE delete the character left of the cursor.
  Empty: the system's choice counts (`SINTRANX/settings/LINE-EDITOR.json` in the root,
  `sintran` when nobody changed it).

Type the word and press **Save**. A word other than `sintran` or `pc` is refused and the line at
the bottom says so. The choice is kept in your file `(USER)DESKTOP:SXCF` as one line
(`keys = pc`); a terminal window uses it from the next one you open, and it holds at every later
log-in, also after sintranx is started again. A file that another user may change is not used:
the system's keys count, and the log says why.

## Time & date

Start menu **Time & date**, or its button in the Control Panel. Any user may open it; it only
shows, read again every second:

- **SINTRAN date**: the date and time every program and every file date of this SINTRAN gets.
- **Host date**: the PC's own date and time.
- **Date rule**: SINTRAN's date is the PC's date 30 years back, always.
- **Clock**: the PC's clock, set by hand (the PC's clock plus how many seconds), or pinned to one
  fixed moment (a test run).
- **Up for**: the time since the system started.

**Setting the clock (SYSTEM only).** Under the list are the field **New date and time** and two
buttons:

- **Set clock**: type SINTRAN's date and time as `YYYY-MM-DD HH.MM`, e.g. `1990-05-01 12.30`. The
  seconds start at 0 and the clock runs on from there. SINTRAN takes the year 1982-2000, month 1-12,
  a day the month has (29 February in a leap year), hour 0-24 and minute 0-59 (hour 24 only with
  minute 00), as its own clock-setting monitor call does. Hour 24 is not built yet and says so.
- **Use host clock**: back to the PC's clock, 30 years back.

The answer is under the buttons. The clock set is kept only while sintranx runs; the next start has
the PC's clock again.

## Inspector

Start menu **Inspector**, for SYSTEM only. A read-only look at the records the monitor-call
library keeps for this SINTRAN. A button for each kind of record shows its rows, read again every
two seconds:

- **Sessions**: each session - terminal, user, logged in or not, background program, kind (TAD
  for a log-in from another machine, RT for an RT program), open files, the program it runs.
- **Programs**: each program running - terminal, ND-100 or ND-500, file name, start address
  (ND-100), instructions run, how many programs are under it.
- **Terminals**: each terminal, from the system's record of the terminal - number, mode word,
  TAD or not, terminal type, and whether the type was set while nobody was logged in there.
- **TADs**: each terminal access device - device, XMSG port, its state words, the partner
  (system/port), user and system.
- **Open files**: each open file - terminal, file number (100B up), kind (file, terminal, scratch,
  segment, job), access, position, path below the root.
- **Reservations**: each reserved device - who holds its input and its output.
- **XMSG ports**: each open port - its owner, whether an ND-500 program opened it, the names it
  holds.
- **Tasks**: sintranx's own task list - each terminal window, service and system part, with its
  group, log-in, name, owner and what it does (the same entries as the task manager).
- **Kernel**: the thread that runs every monitor call - how many calls it has run, and how many
  times it has told the windows that something changed.

Under the list the same records are drawn as boxes, one a record, each field on a line of its own
("Terminal: 44B", "User: SYSTEM", ...), the first in white. The boxes go left to right and on to
a new line; when there are more than the space holds, the last line says how many more there are,
and the list above has them all. A drawing that is refused says so in the line at the bottom.

The same rows come from the MCP tool `inspect` (`group` names one kind; without it, all of them).
The menu bar: File, Close closes the window.

## Virtual machines

Start menu **Virtual machines**, for SYSTEM only. A list of machines and a form to define one
(name, kind, CPU, memory, disks, terminals and lines). The machines themselves cannot run yet:
Start and Stop say so. The menu bar: File, Close closes the window; Machine has New, Edit, Save,
Delete, Start and Stop, the same as the buttons.

## File browser

Users on the left, the chosen user's files in the middle, the chosen file's details on the right.
The menu bar: File, Open opens the chosen file as a double click does (a program starts in a new
terminal, a text file opens in the text editor); File, Close closes the window.

![The file browser just opened: the users SYSTEM, GUEST and DEMO on the left, "choose a user" in the middle.](images/file-browser.png)

Choosing another user, opening a text file and starting a program from the browser work with the
mouse; their pictures need MCP tools that are not there yet (see the plan).

## Text editor

![The text editor's window, empty.](images/text-editor.png)

Opening, editing and saving a file: pictures planned (they need MCP tools for the editor).

## Window demo and drawing demo

Two small programs that show what the window call can do: buttons, fields, lists and text in the
window demo; lines, areas, markers and text drawn by the graphics library in the drawing demo.

![The window demo: buttons, fields and lists made through MON 175B.](images/window-demo.png)

![The drawing demo: lines, filled areas, markers and text in a drawing area.](images/drawing-demo.png)

## SINTRAN help

"SINTRAN help" in the start menu, or Ctrl+Shift+H in a console, opens the help window: every
SINTRAN III command with its description.

- **Search.** Type in the search field and the list follows at once. It finds the command name,
  any short form the @ prompt takes (`LI-FI` finds LIST-FILES), part of a name, and words of the
  descriptions (`passive state` finds ABORT).
- **List.** Each row is a command and a mark: `yes` sintranx carries it out, `not yet` it does
  not, `own` a sintranx command (EXPLAIN, DESCRIBE), `service` a command of the SINTRAN
  service program, `ND-500` a
  command of the ND-500 monitor. "Carried out" comes from ndmonlib's command list, the same list
  the @ prompt uses.
- **Description.** The chosen command's page of the SINTRAN III Reference Manual ND-60.128.5,
  whole and in the manual's order: function, related commands, format, parameters, rules and
  example. Above it, for a command sintranx does not carry out yet, the line "Not available yet in
  sintranx."
- **Keys.** Enter in the search field goes to the list; Up, Down, Page Up and Page Down there
  move through it; Enter on a row goes to the description, where the arrows scroll; Tab goes
  round. Esc goes back to the search field, then empties the search, then closes the window.
- **Mouse.** Click a row; turn the wheel over the list or the description.

![The SINTRAN help window after typing explain: EXPLAIN chosen, its description beside the list.](images/sintran-help.png)

The text comes from ndmonlib's command data (`test/commands/commands.json` in the ndmonlib
repository), read when the help is first opened, or from the file the environment variable
`SX_HELP_FILE` names; sintranx keeps no copy. A description shows, in this order: the manual's
format, parameters and rules (SINTRAN III Reference Manual ND-60.128.5, with its page); what was
measured on a real SINTRAN III (the questions a command asks, its refusals, and where the nd100x
help file is wrong); and last the text of nd100x's help file (the one its glass terminal shows
under View, Help), marked as such. That help file is not the manual: many of its formats differ
from the manual's, and where they differ the manual and the measurements win. A name only that
help file has (START, STOP, ...) is marked `file` and is not shown as a SINTRAN III command.
Scripts and agents get the same help over MCP: `help_search` and `help_show`
([Scripting](06-scripting.md)).

## Keyboard

Start menu **Keyboard**, or the Keyboard button in the Control Panel. Any user picks the keyboard
layout (the national variant: Norwegian, Danish, Swedish, German, US ASCII and the others) of his
own terminal windows, or the system's layout. Choose a row and press **Set layout** (or press the
row twice): it is kept as `LANGUAGE=` in your file `(USER)KEYBOARD:SXCF`, and the terminal windows
you have open use it at once.

## Keyboard keys and key list

"Keyboard keys" sets which TDV 2200 key each of the 24 ALT keys sends, for you alone; the choice
is kept in your file `(USER)KEYBOARD:SXCF`. "Key list" shows every TDV 2200 key, its key-top label
in your keyboard language and the PC keys that send it.

Both have a menu bar. Keyboard keys: File, Close closes the window; Key has Set key, None and
Default, the same as the buttons, and Set colours. Key list: File, Close.

![The Keyboard keys window: the 24 ALT keys and the TDV key each sends.](images/keyboard-keys.png)

![The Key list window: every TDV 2200 key and the PC keys for it.](images/key-list.png)

## Console

Terminal 1 is SINTRAN III's operator console. In sintranx it is a window of its own: start menu,
**System tools**, **Console**. Any desktop user may open it.

When it opens it is a log you can scroll back in: sintranx keeps terminal 1's screen from the
moment it starts, so the window shows what was printed there - the texts of the initial commands
(chapter 5), the error reports SINTRAN prints on the error device (terminal 1), and what programs
with no terminal of their own (RT programs) write on their device 1. Typing in it does nothing.

**Log in on console** in the window's Terminal menu (the T box in its title bar) makes it
terminal 1 as on a real machine: it shows nothing until you press ESCAPE; ESCAPE prints an empty
line, the date line, the version line (and the system's name, if it has one), an empty line and
`ENTER `. Any SINTRAN user may log in there, not only the desktop's user. After `LOGOUT` the
terminal waits for ESCAPE again.

That log-in belongs to the desktop user who chose it. When the desktop is locked or another user
logs in on the desktop, sintranx logs the console session out (a program running there is
stopped) and closes the console window; the screen is kept for the next Console window.

Terminal windows (New terminal) never take terminal 1: they get 44B, 45B and on (`WHO-IS-ON`
prints the numbers in decimal: 36, 37).
