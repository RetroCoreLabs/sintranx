# XMSG systems and routes

XMSG is how SINTRAN III machines send messages to each other. Each machine has a system number
and may have a name, and a machine that cannot be reached directly can be reached through another
one: that is a route. On a real machine they are set by the program XMSG-COMMAND, normally from a
start-up mode file. **XMSG-SYSTEMS** shows what this sintranx knows, in a window.

![The XMSG systems and routes window](images/xmsg-systems.png)

## Start it

Type at the @ prompt:

    @XMSG-SYSTEMS:SNX

The program is a WebAssembly program (`.snx`) that opens a window. It asks the local XMSG router
the same questions a real SINTRAN III program asks, so it shows exactly what other programs on this
machine see. Logged in as SYSTEM you can also add systems and routes, remove a route and save
everything as a mode file; any other user gets the tables only, as the real XMSG-COMMAND, which
does not know its DEFINE- and REMOVE- commands for other users ("** Command not recognised **").

## What it shows

**Systems**, one row each, as the C-T: `LIST-SYSTEMS` command of CONNECT-TO lists them:

| Column | What it is |
|---|---|
| Number | the system number |
| Name | the name XMSG-COMMAND gave it (`DEFINE-REMOTE-NAME`), or this machine's own name |
| Status | `LOCAL`: this machine. `UNAVAIL.`: no connection to it at all. Empty: there is a route to it, but the connection is not up. Anything else is shown as the router's answer code, in octal. |

**Routes**, one row each: a system that is reached through another one (`DEFINE-SYSTEM-ROUTE`),
with the names of both. A system that only has a name and no route is not in this table; that is
how the real router answers too.

The line under the tables counts both and gives this machine's own system number.

## Keys and mouse

| Do | What happens |
|---|---|
| click a column heading | sort by that column; click it again to turn the order round (the heading shows `^` or `v`) |
| keys 1, 2, 3 | sort the systems by number, name, status |
| keys 4, 5, 6, 7 | sort the routes by system, name, via, via name |
| Refresh button, F5 or R | ask the router again |
| arrow keys, page keys | move in the list that has the keyboard (click a list to give it the keyboard) |
| Esc or the close box | end the program |

## Changing them (SYSTEM only)

Each change is made the way XMSG-COMMAND makes it, with the same letters to the XMSG router, so the
router gives the same answers as on a real SINTRAN III (measured on one, December 2026):

| Button or key | Same as | What happens |
|---|---|---|
| Add system or A | `DEFINE-REMOTE-NAME,,NAME,NUMBER` | a name and a decimal number. A name the router already has is refused: "XMSG Routing/Naming error: Another port already has this name". |
| Add route or T | `DEFINE-SYSTEM-ROUTE,,SYSTEM,VIA` | two names; each is looked up first. An unknown name is refused: "System name NAME is not known". The same route again is accepted. |
| Remove route or Del | `REMOVE-SYSTEM,,SYSTEM` | the route chosen in the routes list, after a question. The system keeps its name: XMSG-COMMAND has no command that removes a name. A system with no route is refused: "XMSG Routing/Naming error: Illegal system number parameter". |
| Save mode or S | - | writes the tables as XMSG-COMMAND lines into a new file NAME:MODE of your user (see below) |

The dialogs have OK (or Remove) and Cancel; Enter is OK, Esc is Cancel. A refusal is shown in the
dialog, which stays open.

Not measured, so not to rely on yet: a real SINTRAN III also accepts a second name for a number
that has one, and a name for this machine's own number; sintranx stops the program by name there.

## Save as mode file

The file has the form of `XMSG-STARTEX:MODE` (chapter 5, "Batch jobs and the start-up job"):

    @XMSG-COMMAND
    DEFINE-LOCAL-SYSTEM,900
    DEFINE-REMOTE-NAME,,LANE2,100
    DEFINE-REMOTE-NAME,,LANEB,200
    DEFINE-SYSTEM-ROUTE,,LANEB,LANE2
    EXIT

Run it on another sintranx with `@MODE XMSG-SAVED,TERMINAL` as SYSTEM, or from the start-up job, and
it shows the same systems and routes; the test `snx_apps_app` checks that round trip. A route whose
system has no name cannot be saved, because `DEFINE-SYSTEM-ROUTE` takes names.

## From a script

The window is an ordinary program window, so the MCP tools work on it as on every other one:
`window_read` with the window `XMSG systems and routes` gives every heading and row as text,
`window_click` clicks a heading or a button, `window_type` presses the keys above and types into
the dialogs (their titles are `Add system`, `Add route`, `Remove route` and `Save as mode file`),
and `window_close` ends it. The test `snx_apps_app` drives it that way.

## An example set-up

A start-up mode file with the lines below, run as SYSTEM with `MODE XMSG-START,TERMINAL`, gives
the picture above: this machine is 900, LANE2 (100) and RETROIO (901) are known by name and
LANEB (200) is reached through LANE2.

    @CC XMSG start-up for this sintranx
    @XMSG-COMMAND-L03
    DEFINE-LOCAL-SYSTEM,900
    DEFINE-REMOTE-NAME,,LANE2,100
    DEFINE-REMOTE-NAME,,LANEB,200
    DEFINE-REMOTE-NAME,,RETROIO,901
    DEFINE-SYSTEM-ROUTE,,LANEB,LANE2
    EXIT

## Building it

The program's source is `src/snx-apps/xmsg-systems.c` in this repository; `src/snx-apps/build-snx-apps.sh`
builds it with wasi-sdk into `XMSG-SYSTEMS.SNX`, which goes into a user's folder (or SYSTEM's) of the
SINTRAN root.
