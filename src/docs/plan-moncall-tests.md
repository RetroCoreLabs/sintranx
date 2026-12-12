# Plan: tests for every SINTRAN III monitor call, on four lanes

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Outstanding work only. Next: T2 batch 6 - FILESIZE (62B) on a file the program wrote, then 1B
with typed input, 214B, 100B and the calls ndmonlib does not have (section 6, "T2 left").

This plan is the test side of `docs/plan-monitor-calls.md` (its step M7). It says how each monitor
call is measured on SINTRAN III, how the answer is kept, and how the same probe is checked on the
other lanes.

Owner decisions of 2026-11-30, built into the sections below: the calling part of each probe is
generated from the YAML `calling:` block and the cases are written by hand (2.2); the goldens live in
nd-lang `tests/moncall/` (3.3); the PC lane runs the ND-500 form only (1, 4.3); RT-only calls and
calls needing hardware the machine lacks are first measured for their refusals and error answers
only, the rest NOT RUN with the reason, and a later stage T6 builds what is missing (5, 6); edge
values are the fixed list of 2.3, no sweeps.

What exists (T1, 2026-11-30): `tools/moncall/gen-probes.py` (the generator), `tests/moncall/cases/`
(the hand-written cases), `tests/moncall/nd500/` and `nd100/` (the generated probes),
`tests/moncall/golden/` (saved by `tools/moncall/save-goldens.sh`), `tools/moncall/run-host.sh`
and `run-nd500.sh`, the ctest tests `moncall_gen`, `moncall_host`, `moncall_nd500`
(`tests/moncall/CMakeLists.txt`). Measured end to end, equal on lanes 3a and 4: 2B
(`docs/measurements/moncall-t1-2b-2026-11-30.md`); T2 batches 1 to 5: 143B, 16B, 71B, 72B, 43B, 36B, 307B, 66B, 1B (errors), 0B, 62B, 76B, 3B, 32B,
70B, 50B, 221B (`docs/measurements/moncall-t2-2026-11-30.md`).

## 1. The four lanes

| Lane | What runs the call | CPU form | State 2026-11-30 |
|---|---|---|---|
| 2 | SINTRAN III VSX/500 L on nd100x with its emulated ND-5000, private copy of `ND5000.IMG` | ND-500 (PLANC-500 G + Linker B01, `tools/image/lane2-probes.sh`) and ND-100 (FMAC-1408D + BRF-LINKER C01, `tools/image/lane2-nd100.sh`) | both runners work; 2B measured on both CPUs |
| 3a | `nd500x --monitor` with ndmonlib | ND-500 | works; ctest `moncall_nd500` (`tools/moncall/run-nd500.sh`) |
| 3b | `nd100x --shell` with ndmonlib, no SINTRAN | ND-100 (our MAC, BPUN tape) | runs; ctest `moncall_nd100` (`tools/moncall/run-nd100.sh`), 2 of 18 equal (BUGS.md P10) |
| 4 | the PC: C back end, `runtime/planc_mon_ndmon.c` with ndmonlib | ND-500 form only (owner 2026-11-30) | ctest `moncall_host` (`tools/moncall/run-host.sh`) |

Lane 2 is the oracle. Lanes 3a, 3b and 4 are checked against it. Both are emulators; no real ND
hardware is used (lane 2 is the real system software on an emulated machine).

Lane 1 (the real compilers on nd500x) is not a monitor-call oracle: it runs on ndmonlib too.

## 2. Probe source and coverage

### 2.1 One probe per call per CPU

- **ND-500:** one PLANC-500 probe per call, `tests/moncall/nd500/M<octal>.PLNC`. PLANC first,
  because the same source then runs on lane 2, lane 3a (compiled by the real PLANC-500 G under
  nd500x) and lane 4 (compiled by our compiler to C). A call PLANC-500 cannot express (a form only
  `CALLG` gives, for example a different argument count) gets an ND-500 assembly probe beside it,
  `M<octal>A.S`, run on lanes 2 and 3a only.
- **ND-100:** one MAC probe per call, `tests/moncall/nd100/M<octal>.MAC`, in the shape of
  `tools/image/nd100-probes/MONP1.MAC`: after each `MON` a `JPL I (SVN` (return to P+1) and a
  `JPL I (SVS` (skip), both saving A, D, T, X.
- Calls marked `nd100: false` in the YAML get no ND-100 probe (58 calls); `nd500: false` gets no
  ND-500 probe (57 calls). Counted from `compatibility:` in ndmonlib `metadata/calls`, 265 files.

### 2.2 Written by hand, or generated from the YAML

Owner decision 2026-11-30: the calling part is generated, the cases are written by hand.

- `tools/moncall/gen-probes.py` reads the call's YAML in ndmonlib (`external/ndmonlib/metadata/
  calls`) with the helpers of ndmonlib's own generator (`tools/gen_mon_calling.py`) and writes, from
  the `calling:` block, the loads, the `MON` and the two return paths of the ND-100 probe and the
  `MONITOR_CALL` routine with its `ON ROUTINEERROR` for the ND-500 probe.
- The cases are `tests/moncall/cases/M<octal>.cases`: one line per case, the CPUs it runs on, one
  value per parameter, a note.
- The generator knows the forms ND-500 `pass: address`, `kind: int32`, `io` I, O or IO, return
  `k_flag`; ND-100 `loc: reg` or `loc: list` (with `list_reg`), `kind: int16`, return
  `skip_on_ok` or `none`. A case value `T<n>`
  marks an ND-500 output as machine-dependent (printed `T` when written). Any other form stops it
  with the file and the field named. A form is added when the first call that needs it is probed
  (texts, buffers and `reg_addr` came with 3B, 32B and 70B; still to add: output texts such as
  214B's, `reg_field`), never guessed.
- `moncall_gen` (ctest) fails when a probe on disk is not what the generator writes today.
- A call without a `calling:` block gets its block in NDInsight first (owned by the ndmonlib work,
  plan-monitor-calls.md M5); until then no probe.

### 2.3 What each probe covers

For every call, one test case per line of this list, each numbered so the result line can name it:

1. **Good input**, the plain case from the manual's example.
2. **Every error the manual lists** for the call. The YAML has no error list (one file in 265 has
   an `errors:` key); the errors come from the manual text of the call and Appendix A of the
   manual. A step of T2 writes them into the probe's case list, with the manual page.
3. **Edge values:** device 0, 1 (own terminal), a number with no device (777B), the scratch file
   (100B, open), a file number not open (101B), a negative number, 0 and the largest count, an
   empty string, a string with no apostrophe, a buffer one byte too short where the manual gives a
   size. This fixed list only (owner 2026-11-30); no sweeps of every value.
4. **Function codes:** each function of a multi-function call (144B, 327B, 336B, 60B and the
   others with `function_codes:`) as its own case, also one number above the last one.
5. **ND-500 only:** the descriptor forms PLANC hands over (`BYTES`, `INTEGER`, arrays), and the
   argument counts the manual allows (162B with 2 and with 3 arguments).

A probe prints one result line per case, the same on every lane (section 4.1).

## 3. Measuring on SINTRAN III and keeping the answers

### 3.1 How a probe runs on lane 2

- ND-500: `tools/image/lane2-probes.sh OUT PROBES...` (compile with PLANC-500 G, link with
  MON-CALL-LIB-A00 and PLANC-LIB, run). ND-100: `tools/image/lane2-nd100.sh OUT PROBES...`.
- Each run copies `ND5000.IMG`, boots once, logs in once and then does every probe given. So
  **many calls per boot** is already how both runners work; the batch is the argument list.
- What is kept per probe: what the program printed, the register lines (ND-100) or the `W1` /
  `ErrCode` lines (ND-500), and every file the probe made, taken off the pack with `ndtool`.

### 3.2 Cost

Measured: a boot and login take 19 s; a batch of 120 PLANC-100 compile-link-run probes took
739 to 757 s, about 6 s a probe (`docs/measurements/moncalls-lane2-2026-11-30.md` section 7).
Measured in T1 with one probe each (2B): the ND-500 runner took 79 s from start to report
(boot, login, swapper, PLANC-500 G, Linker B01, run); the ND-100 runner 33 s (boot, login,
FMAC-1408D, BRF-LINKER C01, run). T2 batch 1: five ND-500 probes 179 to 187 s, two 91 s; five
ND-100 probes 95 to 97 s - about 30 s (ND-500) and 15 s (ND-100) per extra probe
(`moncall-t2-2026-11-30.md`).

Batching rules:

- one batch per CPU and per state class (section 5): calls that change nothing share a boot;
  calls that change system state get a boot of their own or a batch that ends with them;
- a probe that closes the scratch file (M43 case 08, CloseFile -2) goes last in its batch: the
  scratch file stays closed for the rest of the login, and probes after it found file 100B not
  open (M62, M76 case 01) or got 100B from OpenFile (M50 on the ND-100; batch 5);
- probes that read the terminal are kept out of a batch, as `lane2-probes.sh` does for IN01-IN05,
  until the runner can type ahead for them;
- at most three batches side by side on the machine (three ran side by side without a stall).

### 3.3 Goldens

- Kept in nd-lang (owner 2026-11-30) in `tests/moncall/golden/<cpu>/M<octal>.out`, made only by
  `tools/moncall/save-goldens.sh` from a lane-2 run, never edited by hand (the rule of
  `tests/oracle`), with `M<octal>.src` naming the run (date, pack MD5, nd-lang commit). ndmonlib's
  own unit tests copy the cases they need.
- `M<octal>.files/`: the files the probe made, taken off the run's pack with `ndtool` by
  `save-goldens.sh`. A probe names every file it makes `M<octal>-<something>`. First used by M70;
  `run-nd500.sh` and `run-host.sh` compare them (`tools/moncall/compare-files.sh`).
- A golden is made again only by running the script; a change in a golden goes in its own commit
  with the measurement note that explains it.
- Every new finding goes into the YAML `calling: ... measured:` list with the golden as evidence
  (the form 22B already uses), and anything odd SINTRAN III does into a measurement note.

## 4. Comparing the lanes

### 4.1 The result line

Each case prints one line, the same format on every lane:

    <case> <R|N|S> <values>

- `<case>`: the case number of section 2.3.
- ND-100: `N` = came back to P+1, `S` = skipped; then A, D, T, X in octal as SINTRAN gave them back,
  then any words the call wrote to memory (a buffer printed in octal).
- ND-500: `R` = took the error return (K set, caught with `ON ROUTINEERROR`), `N` = normal; then
  `ErrCode` / W1 in octal, then every output parameter.
- What the call printed on the terminal comes before its line, as it did.

### 4.2 What counts as equal

- **Equal:** the whole output, byte for byte, after the probe's own start banner and before its
  end, and every file the probe made, byte for byte.
- **Allowed to differ, by name only:** the clock (11B, 12B, 262B time fields) and anything a
  case marks as machine-dependent. Such a field is printed as `T` (taken) by the probe itself, not
  masked by the compare script. No tolerance, no ignore list (house rule: a failure stays red with a
  BUGS.md entry).
- Lane 2 against itself: each new probe is run twice on two boots; a field that differs between the
  two is machine-dependent and gets a case note before it is kept.

### 4.3 How each lane runs the same probe

| Probe | Lane 2 | Lane 3a | Lane 3b | Lane 4 |
|---|---|---|---|---|
| `M<n>.PLNC` | `lane2-probes.sh` | `planc500-oracle.sh` (real PLANC-500 G on nd500x, then run under `--monitor`) | - | `planc` to C, run on the PC |
| `M<n>A.S` | `lane2-probes.sh` path for assembly (to add) | nd500-as, run under `--monitor` | - | - |
| `M<n>.MAC` | `lane2-nd100.sh` | - | nd100x console mode with ndmonlib (M6), from our MAC (`src/mac`) BRF | - |

Files the probe makes: on lane 2 taken off the pack; on 3a/3b/4 read from the private root folder
ndmonlib works in.

## 5. Calls that cannot run in a probe as it is

Counts from ndmonlib `metadata/mon_function_groups.json` (the manual's chapter 2 sections) and the
`compatibility.manual_box` of the 265 YAML files. A call can be in more than one group.

| Category | Which calls (source) | What to do |
|---|---|---|
| Stops or leaves the program | 0B, and calls that abort or restart (from the 2.8 error-handling and 2.10 RT groups) | last case of a probe; the result is the text SINTRAN prints and the next prompt |
| Needs hardware not on the lane-2 machine | 2.7 printer (4), 2.11 device handling (56), 2.13 data communication (11): tape, floppy, line printer, HDLC | first (owner 2026-11-30): measure only the error answers ("no such device", "not reserved") and the reserve/release of devices the machine has; the rest NOT RUN with the reason in the coverage report; full measurement in T6 |
| Changes system state | 2.9 file system operations (32): users, directories, passwords, SET-AVAIL-like; 2.12 segment administration (27) | own batch, on its own pack copy (already private per run); the probe undoes what it did when it can; compare the files and directory listing afterwards |
| Privileged | manual box "User RT and user SYSTEM" (43) and "User SYSTEM" (4) | run as SYSTEM in a batch of its own; one case as the work user (LANE2) to measure the refusal |
| RT programs only | manual box "RT programs" (35), 2.10 RT program execution (30) | first (owner 2026-11-30): the refusal a background program gets, and the error answers; the rest NOT RUN with the reason; full measurement from an RT program in T6 |
| Background programs only | manual box "Background programs" (21) | the probes are background programs already |
| Internal use | 2.14 (3) | not probed; listed as such |
| No box read | manual box empty in 75 YAML files (OCR) | read the manual page first, then put in a category |
| 400B and above on the ND-100 | the 8-bit field of MON cannot hold them (design doc 1.1) | ND-500 probe only, unless the manual shows an ND-100 form |

The exact list per call is made by T3 from the YAML and kept in the coverage report, not here.

## 6. The order

| Step | Calls | Count | Lane-2 probes (both CPUs) | Rough time |
|---|---|---|---|---|
| T2 | the 22 calls real programs use (`docs/measurements/ndmonlib-status-2026-11-30.md` section 3) | 22 | about 40 | 2 to 3 days |
| T3 | the calls measured in part already: 11B 13B 21B 22B 24B 67B 100B 122B 143B 144B 162B 214B 262B 313B 320B 327B and the others of the moncalls notes | about 16 | about 30 | 2 days |
| T4 | the rest of 2.3 to 2.6 (common, files, input/output, terminal) | about 90 | about 150 | 1 to 2 weeks |
| T5 | 2.8 to 2.12 (errors, file system, RT, devices, segments), with section 5 | about 110 | about 150 | 2 weeks |

| T6 | build all: an RT test program and the missing devices in nd100x, then every call of section 5 measured in full | about 140 | about 150 | weeks; see below |

### T2 left (the 22 calls; done: 2B, 143B, 16B, 71B, 72B, 43B, 36B, 307B, 66B, 0B, 3B, 32B, 70B, 50B, 221B; 1B error cases)

- [ ] **1B InByte with input:** device 1 and 0 need the lane-2 runner to type ahead (the error
      cases are done, batch 3); lane 3a has `ORACLE_INPUT`.
- [ ] **50B and 221B, what is left** (ndmonlib BUGS.md M23, open): 221B gives 067B for -1 pages
      and 075B for 7777777B pages (ndmonlib keeps no page count per user), so `M221.cases` 05 and
      06 run in the ND-100 probes only. `M50.cases` 06 and 10 (access code 10) are answered by
      ndmonlib af07cb8 as SINTRAN III did: mark them `both`, run M50 twice on lane 2 (ND-500) and
      save the goldens. What a transfer through a file opened with code 10 or 11 does: measure it
      (ndmonlib stops by name now).
- [ ] **267B and 100B** (cases written, probes held back until measured): ND-500 lane 2 run once
      (267B: cases 01 to 05 N 0, then case 06 stopped the program with ILLEGAL TIME PARAMETER,
      error 12, so 06 to 08 go into probes of their own; 100B: 1013B for all four cases); the
      ND-100 run was lost to the boot fault. A second boot on each CPU, then goldens, then 267B
      TimeOut in ndmonlib. The cases (columns: case, CPUs, then the YAML parameters):
      `M267.cases` (NoOfUnits, UnitType, Status): 1 both 1 2 123456B one second; 2 both 0 2
      zero seconds; 3 both 5 1 five basic time units; 4 both 0 3 zero minutes; 5 both 0 4 zero
      hours; 6 both 1 0 unit type 0; 7 both 1 5 unit type 5; 8 both -1 1 a negative count.
      `M100.cases` (the RT description address): 1 both 0 the program's own; 2 500 777B; 3 500
      1; 4 500 -1.
- [ ] **214B, 44B, 100B, 151B, 267B, 330B** as the plan's order; 214B needs an output text form
      (`io: O`) and `reg_field` (two bytes of X) in gen-probes.py; 44B, 151B, 267B, 330B are not
      in ndmonlib (BUGS.md M12) and stay red or NOT RUN with an entry until measured.
- [ ] **The ND-100 answers** of batches 1 to 3 (ndmonlib BUGS.md M15, M17, M18) wait for lane 3b.
- [ ] **FILESIZE (62B) on a file the program wrote** (ndmonlib BUGS.md M16: 1556 after records 1
      and 3, 0 after a sequential open, where ndmonlib gives 2048): needs a probe that opens
      and writes a file (50B, then 120B or 2B), now possible: 50B is measured (batch 5). `0 BLOCKSIZE` (76B size 0)
      is fixed (batch 3); what size 0 leaves in force is not measured (M18).
- [ ] **NDInsight schema:** 71B, 72B and 143B do not pass `mon-call.schema.json` (`source.page`
      0 or missing) - so before this stage too; not changed here.

### T6 - build all (owner 2026-11-30)

So that every call is measured in full, not only its refusals. Two parts:

1. **An RT test program.** An ND-100 RT program loaded with the RT-LOADER on the lane-2 pack, that
   runs the RT-only calls (manual box "RT programs", 2.10) and writes its result lines to a file
   (an RT program has no terminal of its own), which the runner takes off the pack with `ndtool`.
   Needs: the RT-LOADER commands on SINTRAN III VSX/500 L measured, a way to start it from the
   background probe (100B StartRTProgram) and to wait for its end, and a ND-500 form where the
   manual gives one.
2. **The missing devices in nd100x**, each with what the calls need from it. The list comes from
   the call YAML names, not yet read call by call in the manual; T5 makes the exact list per call.
   nd100x today has (its `src/devices`): CDC, drum, ethernet, floppy, HDLC, line printer, paper
   tape reader and writer, RTC, SCSI, SMD, terminal, Winchester. The lane-2 machine (`machine.ini`
   of the runners) switches on only the SMD and the octobus.

   | Device | Calls (from the YAML names) | What it needs |
   |---|---|---|
   | line printer | 2.7 printer calls | already in nd100x: switch it on in the lane-2 `machine.ini`, a host file to read what was printed |
   | floppy | 144B DeviceFunction (floppy functions) | already in nd100x: switch on, a private floppy image per run |
   | HDLC | 201B HDLCfunction, 2.13 | already in nd100x (`--hdlc` TCP bridge): a peer on the other end that answers, and a capture |
   | magnetic tape | 144B DeviceFunction (tape functions), 266B ND500MagTape, 345B MTAFunction | not in nd100x: a tape controller with a tape image file (read, write, file marks, rewind, end of tape) |
   | CAMAC | 147B CAMACFunction, 153B CAMACIOInstruction | not in nd100x: a CAMAC crate controller that answers its IOX addresses |
   | graphics | 155B GraphicFunction | not in nd100x: the device the manual names for it (to read first) |
   | PIOC | 255B PIOCCFunction | not in nd100x: the PIOC card |
   | card reader | 2B text ("card readers") and DeviceControl | not in nd100x: a card reader with a card deck file |
   | DMA | 333B DMAFunction | to read in the manual first: which device |

   Each device gets its own plan item in nd100x when T6 starts, with its manual and its tests.

Lane-2 boot time is a small part; most of the time goes in reading the manual per call, writing
the cases, and finding out why a lane differs. Each step ends with ndmonlib fixed or the
difference in ndmonlib `docs/BUGS.md`, never with a lane left different and unnamed.

## 7. Gates

- **ctest, always run (no emulator):** `moncall_host` - every PLANC probe on lane 4 against its
  golden. Uses only the repo; it fails, never skips. `moncall_gen` - the probes are what the
  generator writes. Both built and green.
- **ctest, needs nd500x (`ND500X`, `SINTRAN_ROOT`):** `moncall_nd500` - lane 3a against the
  goldens. Missing tools: `NOT RUN`, never pass, as the other oracle gates. Built.
- **ctest, needs nd100x (`ND100X`, built with its external/ndmonlib):** `moncall_nd100` - lane 3b
  against the goldens. Missing tools: `NOT RUN`. Built; red on 15 of 16 (BUGS.md P10).
- **Not in ctest:** lane 2 itself. It takes minutes per batch and makes the goldens; it is run by
  hand or by `tools/run-gates.sh --lane2` (new switch, like `--nd100`), which reports NOT RUN when
  `ND_BASE_IMAGE` or `ND100X` is missing.
- **Coverage report:** `tools/moncall-coverage.sh` writes `docs/measurements/moncall-coverage.md`
  from the goldens and the last gate run: one row per call, columns: category, ND-100 probe,
  ND-500 probe, cases, measured on lane 2 (date), passes on 3a / 3b / 4, BUGS.md entry. Made by the
  script, never edited by hand.
- A call with no golden is "not measured" in the report, never "passes".
