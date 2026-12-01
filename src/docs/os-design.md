# sintranx as an operating system

sintranx is designed as an operating system that happens to run inside one host program.
Its system calls are SINTRAN III's monitor calls (MON calls). Users, programs and file
system objects are protected from each other the way SINTRAN III protects them.

This page says how that protection works, what it rests on, and where the gaps are.

## One shell, two machines

Every user gets the same console interface and the same sintranx shell. The shell reads the
SINTRAN commands. When a command runs a program, the shell picks the machine from the file
type: :PROG and :BPUN run on the ND-100 emulator (nd100x), :DOM on the ND-500 emulator
(nd500x). Both emulators are libraries inside sintranx; neither one's own shell is used
(owner decision, 2026-12-01; the request to the emulators is
[emulator-run-program-request.md](emulator-run-program-request.md)).

## One SINTRAN core for everything

There is ONE emulated SINTRAN III inside sintranx (owner decision, 2026-12-01). It is
started once and stays running across every console, every user and both machines:

- **one ndmonlib**, linked once. The ND-100 programs (nd100x) and the ND-500 programs
  (nd500x) both make their MON calls into that same copy;
- **one SINTRAN core** (ndmonlib's `MonSystem`): the user list, the program table, the
  terminals, the clock, the reservations. A program on the ND-500 and a program on the
  ND-100 see the same users, the same reservations and the same clock;
- **one file system** inside that core: every directory, open file and reservation,
  whichever machine or console the request comes from;
- each console is a session (`MonSession`) and each running program a program record
  (`MonProgram`) in that core, whether it runs on nd100x or nd500x.

**MON calls go through one kernel thread** (owner decision, 2026-12-01). Every thread that
runs guest code (a user's program, an RT program, either machine) does not run a MON call
itself. Its CPU's MON handler puts the call in one queue and the program's thread waits. One
kernel thread takes the calls from the queue one at a time, runs them in ndmonlib against the
shared core, writes the answer back into that program's registers and wakes its thread. So
the core is only ever touched by the kernel thread; no MON handler needs a lock of its own.
A call that waits inside SINTRAN (a terminal read with no key typed, a reservation held by
another program) must not hold the kernel thread: it is parked and the next call in the queue
runs. How that parking works is open, to be measured on how SINTRAN III does it.

Consequence for the build: today nd100x and nd500x each carry their own ndmonlib submodule,
at different commits (nd100x `f77cdbd`, nd500x `c8052ad`, at the commits sintranx points at).
Inside sintranx there may be only one; see
[emulator-run-program-request.md](emulator-run-program-request.md).

## Two kinds of code, two kinds of protection

| Code | Runs on | What protects the rest of the system from it |
|---|---|---|
| A user's program (:PROG, :BPUN, :DOM) | an emulated ND-100 or ND-500 CPU | the emulated memory management, and the MON call checks |
| sintranx itself (the SINTRAN part, ndmonlib, the emulators, the UI) | the host CPU | nothing but its own correctness |

### A user program can only reach its own memory

A guest program never touches host memory. Every load and store it does goes through
the emulated CPU into the emulated memory of that program. The host's memory, the other
programs' memory and the SINTRAN part's records are not in its address space at all, so it
has no way to name them.

On top of that, the emulated memory management unit does what the real one did:

- **ND-100:** page tables with read, write and fetch permission per page (RPM, WPM, FPM)
  and a ring level per page (nd100x `src/cpu/cpu_mms.c` checks all four). A program that
  breaks them gets the same page fault or protect violation as on a real machine.
- **ND-500:** segments per domain, with their own capability bits (nd500x).

Paging is therefore possible: it is part of the machine being emulated, not something
sintranx has to invent. Each program gets its own page tables (ND-100) or its own segment
table (ND-500), filled by the loader in the SINTRAN part.

Not verified yet: whether nd100x shell mode sets up the page tables with the protection
bits a real SINTRAN loader sets, or loads a program with permissive pages. This is measured
before the per-program tables are built.

### The MON call is the only way out

The only door from a program into the system is a MON call. Every MON call is handed to
the SINTRAN part, which runs them one at a time (plan section 3), and every one is checked
there against the caller's records:

- **who is calling:** the program record and the user it runs for;
- **files:** the directory and file access rules (the access word, the .xat side files,
  ndmonlib `mon_xat`), the same checks SINTRAN III makes, measured on lane 2
  (nd-lang `docs/measurements/file-access-2026-12-01.md`);
- **reservations:** a device or file reserved by one program cannot be used by another;
- **other programs and users:** starting, stopping or reading another program needs the
  rights SINTRAN III asks for (SYSTEM, or the same user).

A MON call that sintranx does not handle stops the program with the call's name; it never
returns a made-up answer.

## The weak spot: sintranx's own code

The protection above is as good as the emulator and ndmonlib are correct. All of sintranx
runs in one host process, so a fault in our own C code (a bad pointer, a buffer overrun in
a MON call handler) can damage another program's records or another user's open files.
SINTRAN III has the same exposure to bugs in its own kernel; the difference is that our
kernel is younger.

Ways to make that smaller:

1. **One host process per guest program**, with the SINTRAN part as a separate process the
   programs talk to over a pipe or socket. The host operating system then keeps one
   program's emulator from damaging another's. Costs: more moving parts, a slower MON call,
   and no host processes in the browser (WASM).
2. **One process, careful code:** sanitizer builds (address and undefined-behaviour checks)
   in CI, fuzzing of every MON call handler with bad arguments, no shared state outside the
   SINTRAN part.

**Decided (owner, 2026-12-01): way 2.** sintranx is one host process. Its own code is
hardened: CI runs sanitizer builds, and every MON call handler is fuzzed with bad arguments.

## Open questions

1. How users are stored and shared with RetroServer (plan, open questions).
2. The thread mapping for RT programs (plan section 10).
