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
machine see. It does not change anything.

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

## From a script

The window is an ordinary program window, so the MCP tools work on it as on every other one:
`window_read` with the window `XMSG systems and routes` gives every heading and row as text,
`window_click` clicks a heading or the Refresh button, `window_type` presses the keys above, and
`window_close` ends it. The test `snx_apps_app` drives it that way.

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
