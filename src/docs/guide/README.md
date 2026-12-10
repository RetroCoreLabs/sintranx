# sintranx user guide

sintranx behaves like a whole SINTRAN III computer in one desktop program: several users, several
consoles, ND-100 and ND-500 programs, and tools of its own. This guide shows what it does today,
from the first log-in to looking after users and services. Every picture is taken from the
program itself (see [Pictures](#the-pictures-and-the-rule)).

## Chapters

| # | Chapter | What is in it |
|---|---|---|
| 1 | [Getting started](01-getting-started.md) | start, log in, the desktop, lock, log out, change password, shut down |
| 2 | [The command line](02-command-line.md) | the @ prompt, SINTRAN commands, several consoles, keys, copy and paste |
| 3 | [Running programs](03-programs.md) | ND-500 (:DOM), ND-100 (:PROG, :BPUN), WebAssembly (.snx), programs with windows |
| 4 | [Desktop tools](04-desktop-tools.md) | task manager, file browser, text editor, the window and drawing demos |
| 5 | [Administration](05-administration.md) | users, services, log-in over ssh |
| 6 | [Scripting over MCP](06-scripting.md) | driving sintranx from scripts and tests |
| 7 | [A test system with the ND programs](07-test-system.md) | ~/sintranx.sh: a sintranx with every ND-100 and ND-500 program, and which ones stop |
| 8 | [XMSG systems and routes](08-xmsg-systems.md) | XMSG-SYSTEMS:SNX: a window with the XMSG systems and routes this machine knows |
| 9 | [The second test sintranx](09-b1-test-sintranx.md) | ~/sintranx-b1/start.sh: every ND program of the archive and the COSMOS programs, MCP port 5860 |

What is planned and not built yet, and the chapters still missing a picture, are listed in
[../plan-user-guide.md](../plan-user-guide.md).

## The pictures, and the rule

The pictures in [images/](images/) are made by `make docs-images` (from the repository root).
It runs `src/tools/docs_tour.py`, which starts sintranx with no window on a fresh temporary
SINTRAN root, drives each chapter through sintranx's own MCP server and saves each picture with
the MCP tool `screenshot`. Nobody's desktop is used, and nothing is drawn by hand. Before each
picture it checks the screen over MCP (the text that proves the program works, and no error text,
`src/tools/scene.py` BAD); a failed check writes no picture and makes `make docs-images` fail.
The same run plays the scene files in `src/tools/scenes/` (the overview picture): each window's
program, what to type, and its place and size (MCP tool `window_place`).

**Rule:** after a large change to anything visible - the desktop, a window or tool, the start
menu, the log-in page, a command's output, start-up, the programs a chapter shows - the pictures
are retaken with `make docs-images` in the same piece of work. Then:

1. look at every PNG in `images/`: it shows what the page says, nothing is cut off, no picture
   is an error;
2. correct the pages where a picture changed what they should say;
3. a line `FAILED` from the tour is a defect to fix, never something to commit around;
4. when the architecture changes (a new thread, subsystem, service or way into the program), the
   pictures in `src/docs/images/` are redrawn too.

The ND-100 chapter needs real Norsk Data programs, which are not in this repository; the tour
takes them from the folders `src/local.mk` names on your machine, and says which chapter it
skipped when they are missing.
