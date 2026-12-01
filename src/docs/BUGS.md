# sintranx defects and unmeasured behaviour

Each entry names what is not yet as real SINTRAN III does it, and how it gets settled. Lane 2
is real SINTRAN III running on nd100x.

## S1 - The command list is not SINTRAN III's own

`src/shell/commands.txt` (184 names) is copied from the index of `docs/SINTRAN-Commands.md` in
the nd100x repository. Its commit (b07f250, 2025-06-03) does not say where the list came from,
and it is incomplete: it has no EXIT, although the SINTRAN III Reference Manual
(ND-60.128.5) describes EXIT. A missing name changes what an abbreviation finds and when the
answer is AMBIGUOUS.

Settled by: running `HELP,,,` on lane 2 as SYSTEM and as a normal user, saving the output in
`docs/measurements/`, and replacing `commands.txt` with it.

## S2 - Echo and line ends on the command line are not measured

- CONTROL A is echoed as the byte 001. That is measured for a file name read by MON 50B
  (ndmonlib `mon_50B_OpenFile.c`), not for the command line. The window draws nothing for 001,
  so the deleted character stays on the screen. The SINTRAN III Users Guide's OCR text shows an
  arrow as the response.
- CONTROL Q echoes nothing here. The Users Guide's OCR text shows a left arrow.
- After RETURN the shell writes CR LF before its answer.
- The layout of the `AMBIGUOUS` answer (its own line, nothing before it).
- Other control keys (backspace included) are ignored.

Settled by: typing each key at the `@` prompt on lane 2 with a byte trace of the terminal
line, then copying what SINTRAN III sends.

## S3 - A full command name that also starts another command

`sx_command_lookup` takes an exact full name even when it is also the start of a longer name;
the Users Guide does not say. Settled by: finding such a pair in the `HELP,,,` list (S1) and
typing the short one on lane 2.

## S4 - Answers that are sintranx's own text

"`<name>: not in sintranx yet`" for a command not built, and "`<word>: no such command;
running programs is not in sintranx yet`" for a name that is no command. Real SINTRAN III
would run a program of that name (`@RECOVER` rules, Reference Manual), or answer with its own
error text. Settled by: building the commands and the program runs; the no-such-file text is
measured on lane 2.
