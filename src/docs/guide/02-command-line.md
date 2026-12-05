# 2. The command line

[Guide index](README.md)

Each console window runs its own @ command line on its own thread. Command names are found with
SINTRAN III's abbreviation rule (`LI-FI` is LIST-FILES), and the line can be edited the modern
way: arrow up and down for the history, left and right, Home, End, Delete, backspace, and TAB to
complete a command name.

## SINTRAN commands

The commands are carried out by ndmonlib, the library that answers SINTRAN III's monitor calls,
the same way as on a real SINTRAN III: CREATE-FILE, DELETE-FILE, LIST-FILES, COPY-FILE,
TERMINAL-MODE, and the log-in commands. A command that is not in sintranx yet says so by name.
Questions the command asks (FILE NAME:, OUTPUT FILE:) are answered on the next line; an empty
OUTPUT FILE: answer means the terminal.

![A console after CREATE-FILE NOTES:SYMB and LIST-FILES: the new file is listed.](images/terminal-commands.png)

A name that is no command runs the program of that name: see [Running programs](03-programs.md).

## Several consoles

"New terminal" in the start menu opens another console. Each has its own command line and its
own programs; they all belong to the same log-in session.

![Three console windows open at once, one of them showing a file list.](images/multiple-consoles.png)

## Keys

The console is a Tandberg TDV 2200 terminal. ALT with one of 24 PC keys sends a TDV key (Alt+H
HJELP, Alt+S SLUTT, ...). See [Desktop tools](04-desktop-tools.md#keyboard-keys-and-key-list) for
the two keyboard windows.

## Copy and paste

Drag with the left mouse button to mark text; it goes to the clipboard when the button comes up
(Ctrl+Shift+C copies it again). The middle button, Ctrl+Shift+V or Shift+Insert pastes it as if
it were typed: each line end is a RETURN, so pasted lines run one after another; the Norwegian
letters go in as your terminal's keyboard sends them; a long text is not cut off but goes in as
the program reads it. Shift+Insert sends your own key instead when you have put one on it in the
key map. Ctrl+C and Ctrl+V alone still go to the program. (No picture yet: it needs MCP tools for marking text and the clipboard, see the
plan.)
