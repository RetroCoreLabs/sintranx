# Analysis: SINTRAN's command processor "100%" in sintranx (BAK, MODE files, batch)

Owner's request of 2026-12-04: "we need to implement the bak - which is the command parser 100% like
sintran runs it. if that means running the shell as nd100x emulated code or if we actually manage to
port the shell to be working correct i dont know. when running MODE files they expect the parsing to
be actually working 100% and we also need to have batch processors. Help me analyse."

This is analysis only. Nothing was built. It follows `plan-bak.md` (the first step, sintranx `a6ba667`).

Read at: sintranx `a6ba667`, ndmonlib `850e484`, NDInsight `069b4615`, nd-lang `65a4a28b`.

Marks used on every claim:

- **[byte]** read from the carved words of SINTRAN III L07 (VSX/500 L), by the carve scripts or by a
  small scan made for this analysis (method given where used).
- **[lane 2]** measured on lane 2: the real SINTRAN III VSX/500 L running on the nd100x emulator with
  its emulated ND-5000 (nd-lang `tools/image/lane2-*.sh`). No real ND hardware is used anywhere.
- **[manual]** written in a Norsk Data manual (NDInsight `Reference-Manuals/`).
- **[label]** a name from a SINTRAN symbol list. A name is a hint, not proof of what the code does.
- **[inference]** my reading, not run, not proven.
- **[not known]** looked for in this session and not found.

Words used below:

- **Background program (BAKnn)**: on a real SINTRAN every terminal has one program that reads the
  `@` lines and carries them out. BAK01 is terminal 1's, and so on. Batch processors are the same kind
  of program, with no terminal [manual: Timesharing/Batch Guide ND-60.132.03 section 7.1].
- **Command processor**: the code that background program runs. In SINTRAN III it is segment
  `003-S3CP`. A **segment** is a block of code and data that SINTRAN maps into memory as one piece.
- **Resident code**: the part of SINTRAN that is always in memory (below address `030000B` here).
  S3CP calls into it directly, as plain subroutine calls, not through monitor calls.
- **MON call (monitor call)**: the documented door from a program into SINTRAN (`MON n`). ndmonlib is
  sintranx's C library that answers MON calls.
- **3COMT**: S3CP's table of command names. **COMAB**: the routine that looks a word up in it.
- **Page table**: the ND-100's map from program addresses to memory. SINTRAN gives the command
  processor two maps and switches between them; the second is called the **alternate page table**.
- Numbers ending in `B` are octal, as SINTRAN prints them.

## 1. Size and shape of the real command processor

### 1.1 Size [byte]

| Segment | What it is | Base address | Words | ND-100 pages of 1024 words |
|---|---|---|---|---|
| `003-S3CP` | the command processor | `030000B` | 53248 | 52 (fills `030000B`-`177777B`) |
| `006-S3FS` | the file system; holds the bodies of the file, directory, user and spooling commands | `026000B` | 54272 | 53 |
| `041-S3IMED` | line reading and writing for the terminal (read a character, edit a line, write) | `026000B` | 1024 | 1 |

Source: NDInsight `tools/sintran-segment-carver/versions/L-VSX-500/re/segments-ref/<segment>/<segment>.meta.md`.
The page size of 1024 words is the ND-100's; it was not checked again in this session. S3FS and S3IMED
start at the same address, so they cannot be in the same map at the same time [inference: they are
swapped in when needed; not proven].

S3CP is **not** in the NPL source tree. Checked: no `COMAB`, `3COMT`, `SINCO` or `RECOV` in NDInsight
`SINTRAN/NPL-SOURCE/NPL/*.NPL`, and NDInsight `SINTRAN/NPL-SOURCE/NPL-COVERAGE-AND-GAPS.md` section 3
lists "Command processor S3CP" as missing, with the carve as the place to go. So the only source of
truth for the command processor is the carved binary, its disassembly, and lane 2.

### 1.2 The command table [byte]

256 records of 4 words from `052077B` (name, kind, routine, class). Counted for this analysis by
walking the records until the end mark `177777B`:

| Kind word | Meaning | Records |
|---|---|---|
| `0` | the command's body is a routine in S3CP | 127 |
| `177777B` | the body is a routine in S3FS, reached through the resident entry FILSYS (`016561B`) | 113 |
| anything else | a list of parameter prompts; the routine word is a MON call number | 16 |

The 256 include spare records and three names that appear twice (STOP-SYSTEM, RESTART-SYSTEM,
COLD-START), so they are not the 252 names `HELP,,,` prints on lane 2 one for one. Full table:
NDInsight `.../re/command-processor/cmdtable-L07.generated.md`.

### 1.3 How S3CP splits into parser, bodies and calls into resident SINTRAN

**(a) The parser itself.** The routines found so far [byte for addresses and calls, label for names]:

| Routine | Address | Does [byte unless marked] | Calls outside S3CP |
|---|---|---|---|
| SINCO, the dispatcher | `051611B` | looks the word up (COMAB), checks the class, picks one of the three kinds, prints error `341B` (ambiguous) or `342B` (class too low) through MON 64, hands an unknown word to RECOVER | through RECOVER and FILSYS: see below |
| COMAB / ABLOO, the table walk | `035344B` / `035351B` | walks 3COMT; reads each name word with the alternate page table switched on and off around it (`BSET ZRO SSPTM` `035362B`, `BSET ONE SSPTM` `035366B`); 0 = exact, 1 = partial, a second partial = ambiguous | S3IMED CREAD, O1REA, BACK only |
| ABL1, the name compare | `035457B` | compares the typed word with one name; character class `A-Z`, `0-9`, `*`; `-` is a separator [inference: the "LI-FI" rule per hyphen part; the body is not decoded] | S3IMED CREAD, O1REA, BACK only |
| GPAR, read one parameter | `035700B` | reads one answer for a prompt of the 16 MON-type commands | S3IMED EDIT, TCI, CREAD, CWRIT, SCAB; MON 50, MON 64 |
| S3IMED (whole segment) | `026000B`-`027777B` | reading characters, line editing, writing | MON 1, 2, 3, 4; resident `004273B`, `004414B` (labels ESCON / ESCOF), `004735B` (label M1MEX), `013605B` (no label found); and `067101B`, which is inside S3CP (label LOGOU) |

Method for the "calls outside" column: the carve's own scanner rules (NDInsight
`.../re/command-processor/scan_s3cp_calls.py`: a linear scan to `EXIT` or the NPL return, `JPL` and
`JPL I` targets, MON words, three levels deep), run from each entry address above, plus one flat scan
of all 1024 words of S3IMED. It over-counts and under-counts as that file says. Two places refer to
SINCO's address as a word (`050445B`, `051360B`) [byte]; which of them is the main command loop is
[not known].

What this shows:

- **The name lookup itself (COMAB, ABL1) calls no resident routine.** It uses S3IMED and the alternate
  page table only [byte, within the scanner's limits].
- **But "the parser" is not one separable piece.** Almost every command body calls S3IMED's
  EDIT / CREAD / TCI / SCAB itself (the carve's per-command list, `command-calls-L07.generated.md`):
  each command reads and checks its own parameters. Only the 16 MON-type commands are parsed by the
  table alone. So the comma and space rules, the prompts, the defaults and the error texts of a
  command live in that command's body, in S3CP or in S3FS [inference from the byte scan; it fits the
  lane-2 finding that file commands ask nothing inside a MODE job while HELP and MODE do].
- Where the line comes from: S3IMED's character read (TCI, `027032B`) reads either from a buffer
  whose address is in cell `54B`, or by `MON 1` with logical unit 1 [byte, `027045B`-`027063B`].
  That the buffer is the stored command line and that unit 1 is where MODE plugs in the job file is
  [inference; not decoded].
- The texts "ILLEGAL COMMAND" (`031073B`) and "NO SUCH COMMAND" (`034655B`) are in S3CP [byte]; which
  routine prints them is [not known]. The texts of errors 341B and 342B were not looked up.

**(b) Command bodies.** 127 routines in S3CP and 113 in S3FS. The S3FS ones are not scanned in the
carve. The S3CP ones that matter for this analysis [byte, routine addresses from 3COMT]:
MODE `102555B` (uses MON 50, MON 64 and FILSYS), BATCH `103047B` (MON 124B, CREAD), APPEND-BATCH
`103354B`, ABORT-BATCH `104745B`, ABORT-JOB `104650B`, LIST-BATCH-PROCESS `104016B`, LIST-BATCH-QUEUE
`104144B`, SCHEDULE `105014B`, RECOVER `070134B`. None of their bodies has been read instruction by
instruction.

**(c) The calls into resident SINTRAN.** From the carve's section 6 and its per-command list. Names
are labels; "what the name suggests" is **guessing from the name**, not a reading of the code, except
where marked. "Parser" means reached from SINCO, COMAB, ABL1, GPAR or S3IMED in the scan above.

| Address | Label(s) | What the name suggests [guess] | Reached by |
|---|---|---|---|
| `004273B` | ESCON / RRPOO | turn ESCAPE handling back on | parser (S3IMED) and bodies |
| `004414B` | ESCOF / FCPUN / KABAC | turn ESCAPE handling off | parser (S3IMED) and bodies |
| `004735B` | M1MEX / MTOMA | a memory-to-memory move | parser (S3IMED) and bodies |
| `013605B` | - | - | parser (S3IMED) |
| `016561B` | FILSYS / SFILS | enter the file system segment (the S3FS commands go through it [byte]) | dispatcher for every S3FS command; bodies |
| `013244B` | RSATE | - | dispatcher via RECOVER; bodies |
| `022157B` | FSEMA | a file system semaphore (lock) | dispatcher via RECOVER; bodies |
| `016352B` | ERSYS | system error | dispatcher (scan depth 3) |
| `000215B` | ER126 / ERRFA | fatal error | bodies only |
| `010376B` | LOGPH | logical to physical device | bodies only |
| `004475B` / `004515B` | XGTDF / XSTDF | get / set a datafield (a device's record) | bodies only |
| `015013B` / `015016B` | GET1L / PUT1L | get / put one word with the other page table | bodies only |
| `010563B` / `010610B` | BRESE / BRELE | reserve / release a device | bodies only |
| `010500B` / `010506B` | LOCK / UNLOC | lock / unlock | bodies only |
| `011016B` | FREXQ | take a program out of the execution queue | bodies only |
| `010760B` | TOWQU / STADM | to the waiting queue | bodies only |
| `011312B` | ANTIJ | - | bodies only |
| `017471B`, `017514B`, `017343B`, `017427B` | FIBCK, GBTIN, GBPIU, 9GTLO | - | bodies only |
| `015435B` | CHKAD | check an address | bodies only |
| `006652B`, `006625B` | XQCOP, TQCOP | copy the execution / time queue | bodies only |
| `014750B` | ABADM | - | bodies only |
| `002406B` | LODX | - | bodies only |
| `021140B`, `021154B`, `021161B` | LAMDI, LAMIN, LAMEN | - | bodies only |
| `016427B` | SMCAL | - | bodies only |
| `016113B` | CMTNO | - | bodies only |
| `016046B` | CM144 | - | bodies only |
| `020036B` | RCTMO | - | bodies only |
| `004116B`, `004177B` | ALTOF / SINAL, UCACH / DALTO | alternate page table off; - | bodies only (LOGOUT) |
| `004762B` | M2MEX | - | bodies only |
| `013631B` | 2BDUM | - | bodies only |
| `010760B`, `002010B`, `007763B`, `004735B` | - | - | bodies only |

Besides direct calls, S3CP leaves its own segment in three more ways [byte for the instruction words;
that each is reached code is inference]: 204 switches of the alternate page table (`BSET ZRO/ONE
SSPTM`), privileged instructions (`TRR PCR` at five places, `IOXT` at four, `IRR`/`IRW` that read
registers of other interrupt levels), and `EXR` of a built MON word for the 16 MON-type commands.

**Answer in short:** S3CP is 52 pages; it talks to resident SINTRAN through about 45 direct
subroutine calls, a second page table and privileged instructions, not only through MON calls. The
name lookup is small and nearly self-contained; the parameter parsing is spread through the 240
command bodies.

## 2. How MODE and batch feed the command processor

### 2.1 What the manual says [manual: ND-60.132.03 section 7]

- A **mode job** is a file of lines typed as they would be at the terminal. `@MODE <input file>,<output
  file>` replaces the command input (normally the terminal) with the file; command output goes to the
  output file. At the end of the input file input and output go back to where they were. MODE files may
  contain `@MODE` (nesting); the inner job's output goes to the outer job's output file.
- A **batch job** is the same kind of file, run by a **batch processor** - a background program with
  no terminal, one per processor, the number fixed at system generation. States: PASSIVE (not
  started), IDLE (started, queue empty), ACTIVE (running a job). User SYSTEM starts and stops one with
  `@BATCH` and `@ABORT-BATCH`.
- `@APPEND-BATCH <batch no.>,<input file>,<output file>` puts a job on a processor's queue;
  `@LIST-BATCH-QUEUE`, `@LIST-BATCH-PROCESS`, `@ABORT-JOB <batch no.>,<user>`,
  `@DELETE-BATCH-QUEUE-ENTRY` manage it.
- A batch job starts with `@ENTER <user>,<password>,<project password>,<max. minutes>` (a log-in);
  jobs in one file are separated by `@ENTER`; `@ENTER` is ignored in a mode job. Double ESCAPE logs a
  batch job off. Not allowed in batch: `@MODE`, TERMINAL as output, `@LOGOUT`, `@APPEND-BATCH`.
- `@SCHEDULE <dev>,...` reserves devices for the job and waits until all are free. `@CC` is a comment.
- Every SINTRAN command in a job must start with `@`; all parameters on the same line.
- An error in a job: the message and `*** BATCH JOB ABORTED ***` go to the job output file and the job
  is aborted. An error on the job input or output file goes to the error device (batch only).
- MON 143B (RSIO) tells a program whether it runs interactive (0), batch (1) or mode (2), with the
  job input and output file numbers and the user number.
- The ESCAPE rules inside a mode job (what ESCAPE does to a running mode job): [not known] - not found
  in the manual sections read.

### 2.2 What lane 2 showed [lane 2]

Measured 2026-12-02 and 2026-12-03, written in nd-lang `docs/measurements/sintran-command-lines-2026-12-02.md`
section 3, and built into ndmonlib `src/support/mon_mode.c` (its header comment repeats the rules):

- A job begins and ends with CR LF. Each line is echoed as it stands without its LF bytes, then CR,
  then CR LF. LF ends no line; CR and CR LF do. A last line without CR is echoed and not run.
- Blank lines are passed over; spaces before `@` are allowed; a space after `@` prints an empty line
  and runs nothing; lower case runs.
- A line without `@`: empty line, ILLEGAL COMMAND, ` *** BATCH JOB ABORTED ***`, and all jobs around it
  end. A MODE whose file cannot be opened aborts the job. **An error of a command (NO SUCH FILE NAME,
  AMBIGUOUS COMMAND, FILE ALREADY EXISTS) does NOT stop the job** - which is not what the manual's
  sentence suggests.
- Inside a job the file system commands ask nothing (a missing parameter stays missing); HELP and MODE
  print their question and take the job's next line.
- A program started from a job reads the next lines of the job; at the end of the file inside a
  program the program ends.
- LOGOUT inside a mode job logs the terminal out.

Not measured on lane 2 yet: batch processors at all (BATCH, APPEND-BATCH, ENTER, SCHEDULE, max time,
the output file, double ESCAPE), ESCAPE during a mode job, RSIO answers inside a job.

### 2.3 Inside the real code

Which device and routine deliver the job's lines: [not known]. What is proven [byte]: S3IMED's
character read takes either a buffer or `MON 1` on logical unit 1, and the MODE body (`102555B`) opens
files (MON 50) and enters the file system (FILSYS). The guess [inference] is that MODE and the batch
processor make logical unit 1 of the background program read the job file, so the command processor
does not know where its line came from - which would fit "the parsing is the same as at the terminal".
That is the first carve item to settle (section 5, step 1).

### 2.4 What must be "100%" for MODE files to work

A MODE file is nothing but command lines and answers. So "MODE works 100%" needs **all** of this:

1. The job engine: the line, echo and abort rules of 2.2, nesting, output files with parity, RSIO.
2. **The parsing of every command that can appear in a file**: names and abbreviations, comma and
   space rules, which parameters are asked and which are not inside a job, defaults, and the exact
   error texts with their empty lines - because a different answer changes what the next line means
   (lane-2 file MMK: a question that reads the wrong answer turns the next line into ILLEGAL COMMAND
   and aborts the job).
3. Which errors abort a job and which do not.
4. Programs reading job lines, and what happens at end of file inside a program.
5. For batch: the processors, the queue, `@ENTER`, `@SCHEDULE`, the time limit, the output file.

Today ndmonlib's command line (`src/support/mon_command_line.c`) has bodies for about two dozen
commands (22 `run_` routines counted in that file; other commands may be carried out elsewhere in
ndmonlib), each written from lane-2 measurements. The other names of the 252 answer "not in sintranx
yet". Batch is not there at all.

## 3. The options

### A) PORT: the parser in C, translated from the carved code; command bodies through ndmonlib

What it means: take the carved routines - the dispatcher, the table walk, the name compare, GPAR, the
S3IMED line reading and editing, and for each command the parameter-reading steps at the head of its
body - and write the same steps in C, instruction by instruction in behaviour: the same order of
checks, the same character classes, the same errors at the same point. The command table becomes a
data file made by a script from the carve (never SINTRAN bytes in the repo). What the command then
DOES stays in ndmonlib, as today.

Work, in plain words:

1. Decode what is not decoded yet: the name compare body, the main command loop, who prints ILLEGAL
   COMMAND / NO SUCH COMMAND, the texts of 341B / 342B, how MODE switches the input, the RECOVER path
   (program files and reentrant subsystems).
2. Port the lookup and the dispatcher (about 1000 words of ND-100 code [estimate from the address
   ranges: `035344B`-`036200B`, `051611B`-`052076B`, plus the main loop]).
3. Port S3IMED's line reading and editing (1024 words; part of it is already matched by sintranx's
   line editor from measurements).
4. For each of the 240 command bodies, port the parameter-reading part. This is the large part: the
   bodies are spread over 52 + 53 pages, and the split between "reading parameters" and "doing the
   work" has to be found in each one. The S3FS side has partial carves already (NDInsight
   `.../segments-ref/006-S3FS/FLPAR-MDEAB-FILENAME-RESOLVER-CARVE.md`, `GFILI-COMPLETE-CARVE.md`).
5. The MODE engine and the batch processors following the MODE and BATCH bodies.

Risks:

- The line between "parsing" and "doing" inside one body is a cut we make, not one SINTRAN makes. A
  body that reads a parameter, checks a file, then reads the next parameter cannot be cut cleanly; the
  ported part and ndmonlib must then hand state back and forth.
- A port can drift from the code without anyone noticing, unless every rule is pinned by a lane-2
  test (section 4).
- Whether this is allowed under the house rule "emulate the mechanism, no host-language stand-ins for
  real code": a port that follows the carved algorithm step by step is copying the mechanism; a
  parser written from lane-2 observations (what ndmonlib has today) is copying the answers. Only the
  first meets the rule. The owner decides whether the MON call is the only place where C may stand in
  for SINTRAN (see questions).

How 100% is proven: the lane-2 comparison of section 4, all of it, with no allowed differences.

### B) EMULATE: run the real S3CP on nd100x

What must exist underneath [byte for the list of needs, from the carve's section 7 and section 1.3
above]:

1. nd100x running in privileged mode with two page tables mapped as SINTRAN maps them for a background
   program (204 switch points).
2. The privileged instructions (`TRR PCR`, `IOXT`, `IRR`, `IRW`) and whatever devices the `IOXT`
   address.
3. The ~45 resident routines and **the resident data they walk**: RT descriptions, the execution and
   time queues, datafields, the segment table, the reentrant table at `044002B`.
4. The background program's frame cells set as SINTRAN sets them (`B-75` table address, `B-141` user
   class, `B-145` input pointer, more); who sets them is [not known].
5. S3FS for 113 of the commands. S3FS works on SINTRAN's own directory and file structures on a disk
   image. sintranx keeps files in host folders through ndmonlib's file layer. So either the file
   commands run on a real disk image (and do not see sintranx's files), or S3FS's disk access must be
   served by ndmonlib - a second boundary that is not documented anywhere.
6. The segments loaded from the owner's SINTRAN image at run time.

Would serving the resident routines in C be emulating a real boundary? **No, by the evidence.** The
MON call is a documented interface (the manuals list each call, its registers and its answers). The
calls from S3CP into resident code are plain subroutine calls into the middle of SINTRAN, with no
document, sharing SINTRAN's internal tables. Answering them in C is exactly a "host-language stand-in
for real code", which the global rule forbids. Doing B properly means running the real resident code
too - and then most of SINTRAN is running.

Size: in practice this is booting SINTRAN without its devices. The carve's own words: "close to
booting a cut-down SINTRAN". How long: [not known]; plan-bak.md guessed months, and I have nothing
better than that guess.

How 100% is proven: by construction for the code that runs real; the comparison of section 4 is still
needed for everything around it (the data, the devices, ndmonlib's part).

### C) HYBRID: S3CP on nd100x with only the MON boundary served by ndmonlib

The question was whether S3CP talks to resident SINTRAN only through a defined interface. **It does
not** [byte]: section 1.3 lists about 45 direct calls into resident code, 204 page-table switches and
privileged instructions. So C as asked is not possible without falling into B.

A narrower hybrid that the evidence allows: run only the **name lookup** (COMAB and ABL1) and S3IMED on
nd100x, since they call no resident routine - but they still need the alternate page table (the table
walk switches it at `035362B`/`035366B`) and S3IMED calls three resident routines (ESCON, ESCOF, M1MEX)
plus `013605B`. The gain is small: the lookup is the easiest part to port, and the hard part (the
parameter reading inside 240 bodies) would still be ours. I do not recommend it.

### D) A full SINTRAN boot in a VM as the reference

Lane 2 already is this: the real SINTRAN III VSX/500 L booted on nd100x, from the owner's disk image.
It runs the real BAKnn, the real S3CP, the real MODE and the real batch processors. The later VM phase
of sintranx (`plan-virtual-machines.md`) would make the same thing a window inside sintranx.

As **the product** it gives 100% by definition, but the commands act on that VM's own disk and its own
SINTRAN, not on sintranx's world (its users, host folders, desktop programs). As **the reference** it
is what every other option is measured against, and it exists today.

## 4. How to prove 100%: run the same lines on lane 2 and on sintranx and compare the bytes

### 4.1 The harness (a sketch)

What exists: nd-lang `tools/image/lane2-commands.sh` copies the pack, adds a work user, puts files on
it, boots, logs in, types a list of lines with a wait after each, takes the user's files back, and
keeps the full console text. ndmonlib's tests already hold lane-2 bytes as expected answers.

What to add:

1. **One corpus format** used by both sides: the lines to type (or a MODE file and its name), the user
   (normal user and SYSTEM), and the starting files.
2. **The same starting state on both sides**: the same users, the same files with the same contents
   and types, the same date and time on lane 2 and in sintranx (the date shift is already fixed at 30
   years in ndmonlib). Without that, a listing differs for a reason that is not the parser.
3. **Lane-2 runner**: many lines per boot (a boot is slow); every output that matters written to an
   output file where the command allows it, so the bytes come back exactly through the disk, not
   through the console scrape; files taken back with ndtool.
4. **sintranx runner**: the same lines into the same shell with no window (the existing no-window
   test path), the console bytes and the files collected the same way.
5. **Compare**: console bytes and every file, byte for byte. A difference is a failure with the line
   that caused it; no "known differences" list, no allowed count. A line whose answer depends on
   something sintranx does not have (an RT program, a device) stays red with a BUGS.md entry until it
   is built, or is refused by name on purpose and that refusal is the expected answer.
6. **Goldens** come from lane-2 runs only, never edited by hand.

### 4.2 How big the corpus must be [estimate]

Per command (252 names): the full name; the shortest abbreviation that is unique; one that is
ambiguous; abbreviations per hyphen part; no parameters (which questions); all parameters with comma,
with spaces, with a trailing comma, with `,,`; one too many; a wrong value of each kind (not a number,
too long, illegal character, no such file/user). About 10 to 15 lines each, as a normal user and as
SYSTEM for the class check: **roughly 5000 to 7500 lines**. Then each command once inside a MODE file
(questions behave differently there): about 250 more files. Then the job rules: the existing files
MMA-MML and MP1-MP8, plus ESCAPE during a job, a program reading job lines, nesting three deep, every
abort cause. Then batch: start and stop a processor, append, the queue listings, `@ENTER` with a wrong
password, the time limit, `@SCHEDULE`, two jobs in one file, an error in a job. A corpus line costs
about one console wait on lane 2, so the lane-2 side is many hours of runs, done once and kept.

## 5. Recommendation and order of work

**Recommendation: keep lane 2 (option D) as the reference; build option A, but as a port from the
carved code, not from observations; do not attempt B or C now.** B is the only option that is 100% by
construction, but by the evidence it means running most of SINTRAN, and the file commands would then
not see sintranx's files - that is the VM phase, not a shell. C is not possible as asked, because S3CP
does not talk to SINTRAN only through MON calls. A, proven by a byte-for-byte lane-2 corpus with no
allowed differences, is the way to get a parser that behaves as SINTRAN's does while the commands act
on sintranx's world.

Order:

1. **Carve first (NDInsight, read only from here):** the main command loop, the name compare body,
   who prints ILLEGAL COMMAND / NO SUCH COMMAND, the texts of 341B / 342B, the MODE body `102555B` and
   how it switches logical unit 1, the BATCH and APPEND-BATCH bodies, the RECOVER path. Without these
   the port would guess.
2. **The harness and the first corpus before any parser code** (tests that fail first): the job rules
   already measured, then the name lookup, then commands in order of use in real MODE files.
3. **The command table as a data file** in ndmonlib `metadata/`, made by a script from the carve and
   checked against `HELP,,,`.
4. **Port the lookup and the dispatcher**; replace today's measured lookup with it.
5. **The MODE engine following the MODE body** (replacing the measured one where they differ).
6. **Command by command, the parameter reading** - most-used first, each one closed only when its
   corpus lines are equal on both sides.
7. **Batch processors**: background programs with no terminal in sintranx's kernel thread, the queue,
   `@BATCH`, `@APPEND-BATCH`, `@ENTER`, `@SCHEDULE`, the time limit - after they are measured on lane 2.
8. The 16 MON-type commands and the RT / segment / device commands follow the RT work
   (`plan-rt-services.md`); until then they are refused by name.

## 6. Questions for the owner

1. **Where may C stand in for SINTRAN?** Is the monitor call the only place, so the command
   processor must be a step-by-step copy of the carved code (option A as described here)? Or is a
   parser written from what lane 2 shows (as ndmonlib does today) acceptable?
2. **The house rule "no second command processor"**: if the port replaces the `@` prompt's own parser,
   there is still one. Is that the intent - one prompt, with SINTRAN's parser inside it - or do you
   still want a separate `BAK` program next to `@`?
3. **Batch processors**: how many, started by SYSTEM with `@BATCH` as on SINTRAN, and do they run
   inside sintranx (sharing its users and files)?
4. **Commands sintranx cannot do yet** (RT programs, segments, accounting, devices): does "100%" mean
   they must work, or is a refusal by name acceptable until the RT work is done?
5. **A full SINTRAN in a VM** is the only true 100%, but its commands act on its own disk, not on
   sintranx's files. Is that ever an acceptable answer for MODE and batch, or only the reference?
