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

## Keyboard keys and key list

"Keyboard keys" sets which TDV 2200 key each of the 24 ALT keys sends, for you alone; the choice
is kept in your file `(USER)KEYBOARD:SXCF`. "Key list" shows every TDV 2200 key, its key-top label
in your keyboard language and the PC keys that send it.

![The Keyboard keys window: the 24 ALT keys and the TDV key each sends.](images/keyboard-keys.png)

![The Key list window: every TDV 2200 key and the PC keys for it.](images/key-list.png)

## Console

Terminal 1 is SINTRAN III's operator console. As on a real machine, any user may use it. sintranx
keeps terminal 1's screen from the moment it starts, so the window on terminal 1 shows what was
printed there before it opened - first of all the texts of the initial commands (chapter 5).

The first terminal window you open takes terminal 1 while it is free, as SINTRAN gives a terminal
the lowest free number of its list; further windows get 44B, 45B and on (`WHO-IS-ON` prints the
numbers in decimal: 1, 36, 37). The start menu row **Console** brings terminal 1's window to the
front, or opens it again after it was closed, with its screen as it was. What an RT program writes
on its device 1 while no window is on terminal 1 is kept on that screen too.
