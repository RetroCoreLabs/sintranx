# Screenshots

Every picture here was taken from a sintranx running with no window on the owner's screen, driven
over its own MCP server (`src/tools/docs_tour.py`, `make docs-images`). Before each picture the script
reads the screen over MCP: the text that proves the program works must be there and no error text may be;
a picture that fails its check is not written and `make docs-images` fails. The files are in the
repository: [src/docs/guide/images](https://github.com/RetroCoreLabs/sintranx/tree/master/src/docs/guide/images)
and [src/docs/images](https://github.com/RetroCoreLabs/sintranx/tree/master/src/docs/images).

## Several programs at once

Made from the scene file `src/tools/scenes/overview.json`, which gives each window its place and size.
Left: two consoles chatting over XMSG with nd-lang's ND-500 chat client OCHAT (SYSTEM and GUEST), and the
chat server OCHATSV below them. Middle: QED-1644L, Norsk Data's ND-100 line editor; LED-NEW, Norsk Data's
ND-500 screen editor; the console that started WINDOW.DOM. Right: the file browser, the drawing demo, the
task manager listing every program and its kind, and WINDOW.DOM's own window N500 (MON 175B). Not in the
picture yet: a program drawing NOTIS graphs or Tektronix output - the terminal window has no Tektronix
plotter yet.

![sintranx at 1920 x 1080 with ten windows side by side: two consoles chatting over XMSG with nd-lang's ND-500 chat (OCHAT), the chat server OCHATSV in a third, QED-1644L (ND-100) and LED-NEW (ND-500) in two more, the console that started WINDOW.DOM and its N500 window, the file browser, the drawing demo and the task manager listing every program.](sintranx/docs/images/sintranx-overview.png)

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

Real ND programs started in sintranx, each in a console of its own.

![LED-NEW, Norsk Data's ND-500 screen editor, started: its LED: prompt, the date and the Main menu line.](sintranx/docs/images/programs/led-new.png)
![LED-FORTRAN-A01 started: the LED: prompt, its command window line and the Main menu line.](sintranx/docs/images/programs/led-fortran-a01.png)
![PED-ENG-J, Norsk Data's ND-100 program editor: its banner, the line and column ruler and the Expand line.](sintranx/docs/images/programs/ped-eng-j.png)

Not working yet, so no picture: S3-CONFIG-E01 (stops at MON 343B function 2, index 22B, BUGS S48 and
ndmonlib M67) and NOTIS-DS-NO-D04 (`NO SUCH SEGMENT NAME` without its reentrant segments loaded; with them
it stops at an XMSG call, BUGS S50).

Earlier runs, kept with the plans that use them, are in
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
