# Screenshots

Every picture here was taken from a sintranx running with no window on the owner's screen, driven
over its own MCP server (`src/tools/docs_tour.py`, `make docs-images`). The files are in the
repository: [src/docs/guide/images](https://github.com/RetroCoreLabs/sintranx/tree/master/src/docs/guide/images)
and [src/docs/images](https://github.com/RetroCoreLabs/sintranx/tree/master/src/docs/images).

## Several programs at once

The task manager on top lists an ND-100 program (QED-1644L, Norsk Data's line editor, in TERM 2), an
ND-500 program (WINDOW.DOM, with its window N500) and the drawing demo; TERM 1 shows the .snx program
HELLO:SNX and the ND-500 program TRAP2:DOM that ran there and ended.

![sintranx with three consoles, the N500 window of WINDOW.DOM, the drawing demo and the task manager open at once; the task manager lists QED-1644L.PROG as an ND-100 program and WINDOW.DOM as an ND-500 program.](sintranx/docs/images/sintranx-overview.png)

## Logging in

The log-in page, the desktop after logging in, the page after Lock, and changing a password.

![The log-in page: fields for user name and password, and the log-in button.](sintranx/docs/guide/images/login-page.png)
![The desktop after logging in as SYSTEM: one console window, TERM 1, and the taskbar.](sintranx/docs/guide/images/desktop.png)
![The log-in page after Lock: SYSTEM's session is locked and its programs run on.](sintranx/docs/guide/images/lock-page.png)
![The change-password page: old, new and again fields, Change and Cancel buttons.](sintranx/docs/guide/images/change-password.png)

## The command line

SINTRAN commands in a console, and several consoles at once.

![A console after CREATE-FILE NOTES:SYMB and LIST-FILES: the new file is listed.](sintranx/docs/guide/images/terminal-commands.png)
![Three console windows open at once, one of them showing a file list.](sintranx/docs/guide/images/multiple-consoles.png)

## Programs

An ND-500 program, an ND-100 program, a WebAssembly (.snx) program, and an ND-500 program that opens a
window of its own through the window call (MON 175B).

![TRAP2:DOM run in a console: the three lines it prints, then the @ prompt again.](sintranx/docs/guide/images/nd500-program.png)
![QED-1644L, Norsk Data's line editor, started in a console.](sintranx/docs/guide/images/nd100-program.png)
![HELLO:SNX run in a console.](sintranx/docs/guide/images/snx-program.png)
![WINDOW:DOM started from a console: the window it opened beside the console.](sintranx/docs/guide/images/window-call-program.png)

## Real Norsk Data programs

Runs of real ND programs in sintranx, kept with the plans that use them: LED, NOTIS-DS, PED and
S3-CONFIG.

![LED-FORTRAN-A01 in sintranx.](sintranx/docs/images/programs-2026-12-04/led-fortran-a01.png)
![NOTIS-DS-NO-D04 in sintranx.](sintranx/docs/images/programs-2026-12-04/notis-ds-no-d04.png)
![PED-ENG-J in sintranx.](sintranx/docs/images/programs-2026-12-04/ped-eng-j.png)
![S3-CONFIG-E01 in sintranx.](sintranx/docs/images/programs-2026-12-04/s3-config-e01.png)

The other pictures of these runs are in
[src/docs/images/programs-2026-12-04](https://github.com/RetroCoreLabs/sintranx/tree/master/src/docs/images/programs-2026-12-04)
and [programs-2026-12-05](https://github.com/RetroCoreLabs/sintranx/tree/master/src/docs/images/programs-2026-12-05).

## Desktop tools

The task manager, the file browser, the text editor, the window and drawing demos, and the two keyboard
windows.

![The task manager listing the running consoles, programs and system parts.](sintranx/docs/guide/images/task-manager.png)
![The file browser just opened: the users SYSTEM, GUEST and DEMO on the left, "choose a user" in the middle.](sintranx/docs/guide/images/file-browser.png)
![The text editor's window, empty.](sintranx/docs/guide/images/text-editor.png)
![The window demo: buttons, fields and lists made through MON 175B.](sintranx/docs/guide/images/window-demo.png)
![The drawing demo: lines, filled areas, markers and text in a drawing area.](sintranx/docs/guide/images/drawing-demo.png)
![The Keyboard keys window: the 24 ALT keys and the TDV key each sends.](sintranx/docs/guide/images/keyboard-keys.png)
![The Key list window: every TDV 2200 key and the PC keys for it.](sintranx/docs/guide/images/key-list.png)

## Administration

![The Users tool, opened by SYSTEM: the users SYSTEM, GUEST and DEMO, a name field and the Create, Delete and Give space buttons.](sintranx/docs/guide/images/users-tool.png)
![The Services tool: the SSH service, stopped, start mode manual.](sintranx/docs/guide/images/services-tool.png)
