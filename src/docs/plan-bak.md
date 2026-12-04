# Plan: a "BAK" command - SINTRAN's own command table in sintranx

Outstanding work only; finished items are deleted. Owner's request of 2026-12-03.

**Next:** the owner picks option A, B or C (questions at the end). No code until then.

Read at sintranx `ba2e7a3`, ndmonlib `850e484` (the commit sintranx pins), NDInsight `069b4615`.
Marks: **[byte]** read from the carved words of SINTRAN III L07; **[inference]** my reading,
not run. Nothing here was measured on lane 2.

## What the owner asked for (2026-12-03)

The SINTRAN command shell stays sintranx's own (the `@` prompt in `src/shell`). Besides it, the
owner wants "the bak program as a binary that we can start ourselves with a command, maybe just
'bak'". On a real SINTRAN every terminal runs a background program (BAKnn); its command processor
is the code in segment `003-S3CP`. Its command table, called 3COMT, was carved on 2026-12-03:
NDInsight `tools/sintran-segment-carver/versions/L-VSX-500/re/command-processor/`
(`COMMAND-PROCESSOR-CARVE-2026-12-03.md`, `cmdtable-L07.generated.md`).

## The command table in short [byte]

- 256 records of 4 words from `052077B` (name, kind, routine, class); the end is the first record
  whose name word is `177777B`.
- Kind word 0: the command is a routine inside S3CP (STATUS, LIST-SEGMENT and about a hundred more).
- Kind word `177777B`: the command is a routine in the file system segment `006-S3FS` (the file,
  directory, user and spooling commands).
- Any other kind word: it points to a **parameter list**, and the routine word is a **MON call
  number**. S3CP asks for each parameter with the prompt the list names, then runs that one MON
  call. 16 commands are of this kind.
- The class word (0 everyone, 1 RT-privileged, 2 SYSTEM - the meaning is [inference] from which
  commands have class 2) must not be above the user's class, or the command fails with error
  message `342B`. An ambiguous abbreviation gives `341B`. The texts of 341B and 342B were not
  looked up.
- A word that is no command goes to the RECOVER routine (program names, reentrant subsystems).

## The 16 commands that are one MON call each

Parameter prompts read from the carved segment (`003-S3CP.bin`, base `030000B`); each list ends
with a zero word. The first two characters of each prompt (`R `, `ID`, `GG`, `IO`) look like a
parameter type code [inference, not decoded]; they are left out below. "RT prog" is the prompt
`RT-PROGRAM (NAME OR ADDRESS (OCT)):`. Class is the table's class word. The ndmonlib column is from
ndmonlib `src/core/mon_registry.c` and `docs/mon-implementation-status.md` (generated 2026-12-02).

| Command | MON | List at | Parameters asked, in order | Class | ndmonlib today |
|---|---|---|---|---|---|
| RT | 100B | `060227` | RT prog | 1 | marked validated, but only as the refusal an ND-500 program gets (error 1013B, as on SINTRAN); starting an RT program from the ND-100 is not there |
| SET | 101B | `060231` | RT prog, NO. OF UNITS, TIME UNIT | 1 | stub (not implemented) |
| ABSET | 102B | `060235` | RT prog, SECOND, MINUTE, HOUR | 1 | stub |
| INTV | 103B | `060231` | RT prog, NO. OF UNITS, TIME UNIT | 1 | stub |
| CONCT | 106B | `060242` | RT prog, LOGICAL UNIT NUMBER | 1 | stub |
| DSCNT | 107B | `060227` | RT prog | 1 | stub |
| PRIOR | 110B | `060245` | RT prog, PRIORITY | 1 | stub |
| CLADJ | 112B | `060256` | NO. OF UNITS, TIME UNIT | 1 | stub |
| FIX | 115B | `060261` | SEGMENT (NAME OR NUMBER (OCT)) | 1 | stub |
| UNFIX | 116B | `060261` | SEGMENT (NAME OR NUMBER (OCT)) | 1 | stub |
| PRSRV | 124B | `060263` | LOGICAL UNIT NUMBER, INPUT/OUTPUT(0 OR 1), RT prog | 1 | stub |
| PRLS | 125B | `060267` | LOGICAL UNIT NUMBER, INPUT/OUTPUT(0 OR 1) | 1 | stub |
| RTON | 136B | `060227` | RT prog | 1 | stub |
| RTOFF | 137B | `060227` | RT prog | 1 | stub |
| IOSET | 141B | `060272` | LOGICAL UNIT NUMBER, INPUT/OUTPUT(0 OR 1), RT prog, CONTROL CODE (OCT) | 0 | stub |
| FIXC | 160B | `060304` | SEGMENT (NAME OR NUMBER (OCT)), FIRST PAGE (OCT) | 1 | stub |

What this says:

- **None of the 16 works in ndmonlib today.** 15 are stubs, and RT only answers an ND-500
  program with SINTRAN's refusal.
- 15 of the 16 act on things sintranx does not have yet: RT programs (RT, SET, ABSET, INTV,
  CONCT, DSCNT, PRIOR, RTON, RTOFF), segments (FIX, UNFIX, FIXC), device reservations made for
  another program (PRSRV, PRLS) and device control (IOSET). CLADJ moves the system clock.
  So these 16 belong to the RT work in `plan-rt-services.md` and in nd-lang
  `docs/plan-modern-sintran.md` section 10, more than to a shell.
- **All 16 names are already known at sintranx's `@` prompt.** They are in ndmonlib
  `metadata/sintran_commands.txt` (the 252 names `HELP,,,` printed on lane 2), which the build
  turns into the shell's command list. Today they print `<NAME>: not in sintranx yet`.
- The class word is a rule the shell does not have yet: 15 of the 16 need class 1
  (RT-privileged), so a normal user gets error 342B.

## The house rule and the owner's request

nd-lang `docs/plan-modern-sintran.md` section 6 item 3 says: hook the console to the SINTRAN command
line "through the nd100x shell's existing command emulation, not a second command processor"; the
sintranx skill repeats it as "a new command is measured on lane 2 and built in ndmonlib". Every
terminal has ONE command processor (same plan, section 4 item 2).

The owner's request of 2026-12-03 touches that rule, and only he can say how far:

- Option A below **is** a second command processor inside sintranx. It keeps the rule that MON
  calls live in ndmonlib, but it breaks "not a second command processor" unless the owner's request
  is written down as the exception. To keep the harm small, option A would read the same names and
  call the same ndmonlib commands as the `@` prompt, never a list of its own.
- Option B is not a command processor written by us: it is SINTRAN's own, run as emulated ND-100
  code. It fits the rule "copy the real thing", but costs far more.
- Option C keeps one prompt: the table's rules go into the `@` prompt itself.

## Option A: a `BAK` command that opens a second prompt driven by 3COMT

In practice: typing `BAK` at `@` starts a prompt (name and look to be decided) that reads
commands the way S3CP does: names and abbreviations from 3COMT, the class check, the
ambiguous and unknown answers, and for the 16 MON-type commands the parameter prompts above, in
that order, then the one MON call through ndmonlib on the kernel thread. Every other command is
refused by name, or handed to the same ndmonlib command the `@` prompt uses.

Missing, in plain words:

1. **The table as data.** 3COMT is in a carved SINTRAN segment, and SINTRAN files never go into
   the repo. The table (names, kind, MON number, parameter prompts, class) must be written out once
   as a data file in ndmonlib `metadata/`, like `sintran_commands.txt`, made by a script from the
   carve and checked against `HELP,,,`. 3COMT has 256 records, with three names twice
   (STOP-SYSTEM, RESTART-SYSTEM, COLD-START) and spare records, so it does not match the 252
   measured names one for one; the difference must be written down.
2. **S3CP's own abbreviation rule, exactly.** sintranx's rule (`src/shell/command_lookup.h`)
   comes from the Users Guide. The carve has not decoded S3CP's compare routine (`035457B`) yet,
   nor the texts of errors 341B and 342B. Needs: finish that carve item, then measure a few
   abbreviations on lane 2.
3. **The user's class** (0, 1 or 2) in ndmonlib's session record, set at log-in as SINTRAN does
   (where SINTRAN sets it at BAK start is not found yet).
4. **The 16 MON calls as ND-100 calls in ndmonlib.** All are stubs. They need RT programs, the
   time queue, segments and device reservations first. Until those exist the commands can only
   refuse, which the `@` prompt already does.
5. **The parameter prompts.** Their texts would come from the data file; the answers can be read
   with the shell's existing ask-and-answer path (`MON_COMMAND_ASK`).

Work: the data file and its script (small); the prompt itself (small, it uses the shell's line
editor and lookup); the open carve items (medium); the class in ndmonlib (small); the 16 MON calls
(large - this is the RT and segment work, and it is the same work with or without `BAK`).

Risks:

- Two prompts that look alike but answer differently: confusing for users, and twice the tests.
- The table and the `@` list drift apart unless both come from one data file.
- It looks like a set of working commands while 15 of 16 can only refuse until the RT work is done.
- It breaks the written house rule unless the owner states the exception.

## Option B: run the real BAKnn / S3CP code on nd100x

In practice: `BAK` starts an emulated ND-100 with SINTRAN's command segment loaded and runs the
real command processor; its MON calls go to ndmonlib like any program's.

Missing (from the carve's section 7):

1. **About 45 calls into SINTRAN's resident code** (queues, reservations, locks, datafields, the
   file system entry FILSYS, error handling). Each needs the real resident code carved together
   with the data it walks (RT descriptions, queues, datafields, the segment table), or an exact copy
   of what it does. A rough copy is not allowed (house rule: emulate the mechanism).
2. **Two page tables.** 204 places switch to the alternate page table to read tables. nd100x runs
   programs in sintranx with one map and no devices.
3. **Privileged instructions**: `TRR PCR`, `IOXT`, `IRR`/`IRW` (registers of other interrupt
   levels). In sintranx's ND-100 runs an IOX ends the program today.
4. **The background program's frame** set up as SINTRAN does at BAK start (table address, user
   class, input pointer); where SINTRAN does it is not found yet.
5. **The segments themselves** (`003-S3CP`, `041-S3IMED` for line editing, `006-S3FS` for the
   file commands), loaded from the owner's SINTRAN image at run time, never from the repo.
6. **The MON calls it makes** (about 34 numbers in the carve's list, plus the 16 above) in ndmonlib.

Work: very large. The carve's own judgement is "close to booting a cut-down SINTRAN". The cheap
parts are the MON calls and S3IMED; the rest is resident code and data.

Risks:

- Months of carving before the first command answers; a resident routine that is not exact gives
  wrong answers far from where the fault is.
- The resident data (RT descriptions, queues) would exist twice: inside the emulated SINTRAN and in
  ndmonlib's own records, and the two must agree.
- nd100x changes (privileged mode, two page tables) are emulator work, owned by the sintranx
  session, and every ND-100 CPU change also goes into RetroCore's ND-100 CPU.
- It overlaps `plan-virtual-machines.md` (booting a whole SINTRAN), which is a later phase.

## Option C: no second prompt; the table's rules go into the `@` prompt

In practice: the `@` prompt learns the class check, the parameter prompts of the 16 commands (from
the same data file as in option A) and the error texts 341B/342B; the 16 commands start working one
by one as the RT work brings their MON calls into ndmonlib. No `BAK` command.

Work: as option A without the second prompt. Risk: it does not give the owner the separate
"bak" he asked for.

## Steps that serve every option (no decision needed to start them)

1. Finish the carve items they all need: S3CP's compare routine, the texts of 341B and 342B, and
   where SINTRAN sets the user class at BAK start. (NDInsight, read-only from this repo.)
2. Write 3COMT as a data file in ndmonlib `metadata/`, made from the carve by a script, with the
   differences to `HELP,,,` listed. (ndmonlib work, by the session that owns ndmonlib.)
3. Measure on lane 2: the 16 commands as a normal user and as SYSTEM (prompts, error texts), and a
   handful of abbreviations.

## Questions for the owner

1. **Which kind of "bak"?** (A) A second prompt inside sintranx that follows SINTRAN's own command
   table, written by us in C, carrying out commands through ndmonlib and refusing the rest by name:
   small, but a second command processor. (B) SINTRAN's real command processor code run on the
   ND-100 emulator: faithful, but close to booting SINTRAN, months of work. (C) No second prompt:
   put the table's rules into the existing `@` prompt and do the RT work first.
2. **The house rule "no second command processor"**: if A, is your request the exception, and
   should nd-lang `docs/plan-modern-sintran.md` say so?
3. **The 16 commands need RT programs** to do anything. Should the RT work in
   `plan-rt-services.md` come before any `BAK` prompt, so the commands work when it arrives?
4. **"As a binary"**: did you mean a program file that sintranx starts like any other program
   (only option B gives that), or a command built into sintranx named `BAK`?
