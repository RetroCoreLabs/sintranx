# 4. Desktop tools

[Guide index](README.md)

These are programs built into sintranx. Each is a row of the start menu, and each draws its
window through the same window call (MON 175B) an ND program uses.

## Task manager

Lists what runs: the console windows and their programs, the kernel thread every monitor call
goes through, the SINTRAN core with its root folder, the MCP server, the services.

![The task manager listing the running consoles, programs and system parts.](images/task-manager.png)

## File browser

Users on the left, the chosen user's files in the middle, the chosen file's details on the right.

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

## Keyboard keys and key list

"Keyboard keys" sets which TDV 2200 key each of the 24 ALT keys sends, for you alone; the choice
is kept in your file `(USER)KEYBOARD:SXCF`. "Key list" shows every TDV 2200 key, its key-top label
in your keyboard language and the PC keys that send it.

![The Keyboard keys window: the 24 ALT keys and the TDV key each sends.](images/keyboard-keys.png)

![The Key list window: every TDV 2200 key and the PC keys for it.](images/key-list.png)
