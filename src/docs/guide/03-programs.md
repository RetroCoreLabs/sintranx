# 3. Running programs

[Guide index](README.md)

Type a program's name at the @ prompt. sintranx looks in your own folder first, then in SYSTEM's.
A name without a type runs a :PROG file; give the type for the others (`NAME:DOM`, `NAME:SNX`).
The file type chooses the machine: :PROG and :BPUN run on an emulated ND-100 (nd100x), :DOM on an
emulated ND-500 (nd500x), :SNX on a WebAssembly engine. Every monitor call the program makes is
answered by ndmonlib, and its terminal is the console window. Up to 16 ND-100 and 16 ND-500
programs run at once.

## ND-500 programs (:DOM)

`TRAP2:DOM` is a PLANC program compiled by the real PLANC-500 compiler; it prints three lines.

![TRAP2:DOM run in a console: the three lines it prints, then the @ prompt again.](images/nd500-program.png)

## ND-100 programs (:PROG, :BPUN)

Real Norsk Data programs such as the QED editor, the NPL and MAC compilers or the BRF linker run
the same way. They are not part of sintranx; `make run` copies them into the root from the
folders named in `src/local.mk`.

![QED-1644L, Norsk Data's line editor, started in a console.](images/nd100-program.png)

## WebAssembly programs (.snx)

.snx files are WebAssembly modules with SINTRAN's calls, run on the libwasmvm engine.

![HELLO:SNX run in a console.](images/snx-program.png)

## Programs with windows (MON 175B)

The window call, MON 175B, gives any program - ND-100, ND-500 or one built into sintranx - its own
windows with buttons, fields, lists and drawing areas
(`src/docs/window-call-design.md`). `WINDOW:DOM` is a small ND-500 program that opens one.

![WINDOW:DOM started from a console: the window it opened beside the console.](images/window-call-program.png)
