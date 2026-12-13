# 2. The command line

[Guide index](README.md)

Each console window runs its own @ command line on its own thread. Command names are found with
SINTRAN III's abbreviation rule (`LI-FI` is LIST-FILES).

## Editing the line

The @ prompt has SINTRAN III's own line editor: each new line is edited against the line typed
before it (the "old line"), with the control keys below. Letters are stored as capitals as you
type them (the screen shows what you typed). A line holds at most 103 characters.

| Key | What it does |
|---|---|
| CTRL-A | take the last character off (shows `^`) |
| CTRL-Q | throw the whole line away (shows `_` and starts a new row) |
| CTRL-W | take the last word off (shows `\`) |
| CTRL-C | copy one character of the old line |
| CTRL-B | skip one character of the old line (shows `%`) |
| CTRL-H, BACKSPACE, DEL | delete the character left of the cursor (not SINTRAN's CTRL-H) |
| CTRL-D | copy the rest of the old line and run it |
| CTRL-F | the same, without showing it |
| CTRL-O *x* / CTRL-Z *x* | copy the old line up to the next *x* (without / with *x*) |
| CTRL-P *x* / CTRL-X *x* | skip the old line up to the next *x* (without / with *x*), `%` for each |
| CTRL-U | copy the old line up to the next tab stop |
| TAB | spaces to the next tab stop: 8, 14, 30, 40, 50, 60, 70, 80 |
| CTRL-E | insert mode on (`<`) and off (`>`): in insert mode what you type does not use up the old line |
| CTRL-R | show the rest of the old line, then your line again |
| CTRL-T | the same, with your line lined up under it |
| CTRL-V *x* | put the key *x* in as it is, even a control key (shown `&` and a letter) |
| CTRL-Y | finish the line from the old line without running it; it becomes the old line |
| CTRL-L | end the line with a form feed |

So, to run the last command again, press CTRL-D. To fix a typing error early in a long command,
press arrow up, move to the error with arrow left and correct it.

The PC keys SINTRAN does not use work as well: arrow up and down walk the history, left and
right, Home, End, Backspace and Delete move and edit inside the line. They work the same way when a
command asks a question (`OUTPUT FILE:`); arrow up and down then walk the earlier answers.

TAB is wanted by both. By default it does what SINTRAN does (above). To give it the PC meaning
instead (TAB completes a command name), set `"line_editor_shared_keys": "pc"` in `SINTRANX/settings/LINE-EDITOR.json` in the
SINTRAN root and open a new console. The file is made with `"sintran"` the first time a console
starts.

## SINTRAN commands

The commands are carried out by ndmonlib, the library that answers SINTRAN III's monitor calls,
the same way as on a real SINTRAN III: CREATE-FILE, DELETE-FILE, LIST-FILES, COPY-FILE,
TERMINAL-MODE, and the log-in commands. A command that is not in sintranx yet says so by name.
Questions the command asks (FILE NAME:, OUTPUT FILE:) are answered on the next line; an empty
OUTPUT FILE: answer means the terminal.

![A console after CREATE-FILE NOTES:SYMB and LIST-FILES: the new file is listed.](images/terminal-commands.png)

A name that is no command runs the program of that name: see [Running programs](03-programs.md).

## EXPLAIN and DESCRIBE

`EXPLAIN <command>` (or `DESCRIBE <command>`, the same command) prints a command's description
from the SINTRAN help in the console: the command's page of the SINTRAN III Reference Manual
ND-60.128.5, whole and in the manual's order, cut at 80 columns, and, for a command sintranx does
not carry out yet, the line "Not available yet in sintranx." above it. The name may be shortened as at the @ prompt
(`EXPLAIN LI-FI` is LIST-FILES). A name that fits several commands lists them; an unknown name
says so.

These two are sintranx's own commands; SINTRAN III does not have them. They never change what a
SINTRAN III command or its short form means: `EXP` is still EXPAND-FILE and `DE` still answers
AMBIGUOUS COMMAND, so EXPLAIN is reached from `EXPL` on and DESCRIBE from `DES` on. The same text
is in the [SINTRAN help window](04-desktop-tools.md#sintran-help).

## Several consoles

"New terminal" in the start menu opens another console. Each has its own command line and its
own programs; they all belong to the same log-in session.

![Three console windows open at once, one of them showing a file list.](images/multiple-consoles.png)

## Keys

The console is a Tandberg TDV 2200 terminal. ALT with one of 24 PC keys sends a TDV key (Alt+H
HJELP, Alt+X SLUTT, ...). See [Desktop tools](04-desktop-tools.md#keyboard-keys-and-key-list) for
the two keyboard windows.

## Terminal type: TDV 2200 or VT100

Each console window is a Tandberg TDV 2200 terminal when it opens. The T box in its title bar
opens the window's Terminal menu, which lists the terminals the window can be: TDV 2200 and VT100
(a DEC VT100), with a `*` before the one in use. Ctrl+Shift+T switches to the next one without
the menu.

A switch is like plugging another terminal onto the same line: the screen starts blank, the
window then understands that terminal's screen codes, and the keys send what that terminal's keys
send (on a VT100 the arrow keys, F1 to F4 as PF1 to PF4, the keypad). A VT100 has 24 lines; the
25th line of the window stays empty. The on-screen keyboard (the K box) is a TDV 2200's, so a
VT100 window has none.

The switch also sets the window's SINTRAN terminal type, the number programs read to know which
codes to send: 103 (Tandberg TDV 2200/9S 25 ND-NOTIS) for TDV 2200, 6 (DEC VT100 (80 columns))
for VT100, the numbers in the system's terminal list `DDBTABLES-G06:VTM`. `GET-TERMINAL-TYPE`
shows it. `SET-TERMINAL-TYPE` changes only that number, as on SINTRAN III, where it tells the
system which terminal is on the line but cannot change the terminal: give it a number that does
not match the window and full-screen programs send codes the window does not understand.

![LED's help page in a console window switched to VT100.](images/terminal-vt100.png)

## Copy and paste

Drag with the left mouse button to mark text; it goes to the clipboard when the button comes up
(Ctrl+Shift+C copies it again). The middle button, Ctrl+Shift+V or Shift+Insert pastes it as if
it were typed: each line end is a RETURN, so pasted lines run one after another; the Norwegian
letters go in as your terminal's keyboard sends them; a long text is not cut off but goes in as
the program reads it. Shift+Insert sends your own key instead when you have put one on it in the
key map. Ctrl+C and Ctrl+V alone still go to the program. (No picture yet: it needs MCP tools for marking text and the clipboard, see the
plan.)
