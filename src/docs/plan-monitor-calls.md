# Plan: monitor calls on the PC, the ND-500 and the ND-100

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Outstanding work only. Next: step M2/M3 for the calls real programs use (66B, 71B/72B, 267B,
36B/307B first).

## Where things stand (checked 2026-11-30)

- **The PC already uses ndmonlib.** A PLANC program compiled to C runs its monitor calls through
  `runtime/planc_mon_ndmon.c`, which is the library routine `#MON_P` written on top of ndmonlib
  (`docs/host/design.md`, section "Monitor calls"; `docs/host/ndmonlib-review.md`).
- **nd500x uses ndmonlib** for the `--monitor` console mode.
- **nd100x uses ndmonlib in shell mode only** (`--shell`/`--monitor`, no SINTRAN; built 2026-11-30, M6).
  With SINTRAN booted its MON instruction traps to level 14 for SINTRAN, as before.
- **ndmonlib has one handler file per call, 234 of them** (`src/handlers/mon_<octal>B_<Name>.c` in the
  ndmonlib repository). Counted 2026-11-30 (`docs/measurements/ndmonlib-status-2026-11-30.md`): the
  registry says 45 validated, 17 in progress, 172 not implemented, and all 172 are stubs. Read by hand,
  2 of the "validated" ones were stubs too (13B, since fixed; 320B), and 144B and 327B answer success for
  function numbers they do not have. Of the 22 calls real programs use, 11 are registered validated,
  3 in progress and 8 not implemented; none is fully measured on SINTRAN III yet.
- **The handlers already reach their parameters through one layer:** `mon_read_param_word`,
  `mon_write_param_word`, `mon_read_sintran_string` and the rest of `include/ndmon/mon.h`, all on a
  `MonContext`. That layer is where an ND-100 binding attaches. The handlers themselves need not know
  which CPU called them.
- **Measured differences from real SINTRAN III** (under nd100x, lane 2): calls 22B, 24B and 162B
  (`docs/measurements/power-and-moncalls-2026-11-29.md`, section 4). They are being fixed in ndmonlib now.

## Why the ND-100 needs a binding of its own

The two CPUs call the monitor differently, so the same handler needs a different front end for each:

- **ND-500:** the call number and a parameter list in memory, read through the ND-500 call form.
- **ND-100:** the call number is in the MON instruction, and the parameters are in the registers
  (A, T, D, X), or behind an address in a register. Results go back in registers, and some calls return
  by skipping one instruction. Memory is 16-bit words reached through the page tables.
- **PC:** a byte array that stands in for the program's memory.

Each binding fills a `MonContext` and supplies the memory and register access. ndmonlib stays one set of
handlers. This matches the owner's decision of 2026-10-12: one implementation of each call, for the
emulators and for native programs.

## Steps

- [ ] **M2 Measure on real SINTRAN III.** For each call that real programs use, a probe run under nd100x
      with SINTRAN III (SYSTEM, then SET-AVAIL on the console; MON-CALL-LIB-A00 on the pack), with the
      answers recorded. A handler counts as validated only against these answers.
- [ ] **M3 Extend ndmonlib.** Implement or correct the calls from M1 and M2 in order of use, each with a
      test from the measured answers. Aim: every call used by the real programs, then most of the rest.
      A call that is not measured stays refused by name, never guessed.
- [ ] **M4 Write down the ND-100 calling form for each call:** which register or word holds each
      parameter, the result, and the skip return. Sources: the SINTRAN III monitor call manual and the
      MON dispatch in the carved SINTRAN image, both in NDInsight.
- [ ] **M5 ND-100 binding in ndmonlib:** generated fetch and return per call and CPU from the YAML
      `calling:` block, a shared work part, arrays by call number (owner: option A, fast). Built and
      measured for 2B, 22B, 162B (ndmonlib dd66d52; U1 settled: success skips, error to P+1 with the
      code in A; `docs/measurements/moncalls-nd100-first-2026-11-30.md`); the error answers of both
      CPUs measured and fixed (`docs/measurements/moncalls-m10b-errors-2026-11-30.md`, ndmonlib M10).
      The `calling:` blocks of the 22 calls are written, not yet generated (ndmonlib M12 lists the
      differences with the handlers). Open: what 140002B from 162B on the ND-100 means; an ND-100 probe
      per new block; moving the other handlers one call at a time.
      Design and steps: `docs/design-nd100-monitor-frontend.md` sections 4.2 and 5.
- [ ] **M6 what is left of nd100x shell mode** (built 2026-11-30, nd100x 8b911ad, not pushed: MON goes to
      ndmonlib only in `--shell`/`--monitor`, `src/frontend/nd100x/nd100x_ndmon.c`, test
      `ndmon_shell_tests`; `~/run_100.sh` with `~/ND100USERS`; lane 3b `moncall_nd100`):
      - the `@` shell itself over telnet, as nd500x serves its monitor shell; today `--telnet` serves the
        console terminal (the program's output) and the shell reads stdin;
      - `MON 0` ends the run by name ("no ND-100 calling form"): 0B needs its handler moved to a work part
        and the generator to know `form: no_return`;
      - every other call stops by name until its handler is moved (BUGS.md P10);
      - 66B and 313B, which also read the terminal, need their ND-100 forms (1B reads it since nd100x
        543eb3e: the console card's input, a wait makes the MON run again, ended input stops by name).
      - **ND-100 compilers against lane 2** (`docs/measurements/nd100-compilers-shell-2026-11-30.md`
        sections 7 to 9): FTN-2090I and GPM-2365B write files byte-equal with lane 2, BASIC runs a
        program, PLANC-100-C compiles AS1 with AS1.LIST and AS1.BRF byte-equal. CC-100-A starts
        CC-COM-100 through 70B; with ndmonlib 8372677 (nd100x 852a816) CC-COM-100 compiles four test
        sources with the same printed text and byte-equal .BRF files as lane 2, and CC-BRF-100 prints
        the same usage and -H text (measurements section 10). Open:
        - MAC-1415C file assembly stops at 15B (meaning unknown);
        - NDP-COMPILER-E runs to `NDP:` (HELP, EXIT); its COMPILE was not tried;
        - PLANC-100-F00 loops on data-bank pages above its image (how SINTRAN sets them up is not found);
        - FORTRAN-100-F02, E-FORTRAN-100 and PICASSO-COMPILER stop at 321B. Measured (section 10):
          with T 0, A 1, D 27B it skips, keeps A D T X, and writes 30B words at X (0 0 0 0 75B 7770B,
          then zeros). What words 4 and 5 are is not known, so it is not built yet: read the
          selector-1 arm of UEADM (003-S3CP 066455B) for them. FORTRAN-100-E00 loops
          (header 0) and the G02 copy is broken;
        - 70B/317B commands from an ND-100 program (WHO-IS-ON, CREATE-FILE) stop by name;
        - the shell does not echo what is typed (SINTRAN echoes in each terminal mode);
        - 27B and 321B stay stops.
      - **Real programs in shell mode, and where each stops** (measured by the nd-lang session 2026-11-30 on nd100x with
        2-bank :PROG support: Bank 2 behind page table 2, MON 33B/34B done on the CPU side; the :PROG files
        are from `ND5000.IMG`, users SYSTEM and UTILITY, read from a private copy). Every run stopped by
        name at a call with no ND-100 calling form, none on a page fault or a wrong instruction:

        Run again 2026-11-30 with nd100x 77e9437 (RUN-PROGRAM resets the CPU before every load) and
        ndmonlib 967346a (ND-100 forms of 0B, 312B, 262B, 12B; measured in
        `docs/measurements/moncalls-nd100-262b-312b-2026-11-30.md`):

        | Program | Banks | Instructions | Stops at |
        |---|---|---|---|
        | `BRF-LINKER-C01:PROG` | 2 | 115 | 143B ExecutionInfo |
        | `S3-CONFIG-E01:PROG` | 2 | 81 | 143B ExecutionInfo |
        | `ND-500-MON-J:PROG` | 2 | 105 | 12B SetCommandBuffer; ND-100 form given in 967346a, not run again since |
        | `NOTS-SERVICE-C01:PROG` | 1 | 1855 | 143B ExecutionInfo |
        | `BACKUP-SYS-I05:PROG` | 2 | 29 | 50B OpenFile |
        | `XMSG-COMMAND:PROG` | 1 | 31 | 143B ExecutionInfo |
        | `BACKUP-SERV-I05:PROG` | 1 | 459 | 143B ExecutionInfo |

        Next: **143B** (5 programs) and **50B**, both taken by other work.

        **ND-100 compilers from all images** (measured by the nd-lang session 2026-11-30, nd100x 85ed59f with
        ndmonlib d636a60; list of images and copies, DMAC and FMAC in
        `docs/measurements/nd100-compilers-shell-2026-11-30.md`). Run again with nd100x 52d66a7
        (ndmonlib c46d229: 1B, 3B, 4B, 11B, 113B taken; measured with probe MONPA, section 5 there):
        NPL-1896D compiles a source typed on stdin (`END OF COMPILATION, 0 ERRORS`); GPM-2365B,
        BASIC, MAC-1415C and FTN-2090I run on to 1B and wait for terminal input; NRL-1935J answers
        HELP and stops at **321B** on EXIT. Left: **321B** NRL-1935J, COB-GEN-C00 (lane 2 gave a skip
        and then a SINTRAN halt, not understood); **27B** PLANC-100-A-I01 (26 words measured, their
        meaning not proven); **114B** NDP-COMPILER-E (not measured);
        50B PLANC-100-C, CC-BRF-100, CC-100-A, CC-COM-100 and 143B FORTRAN-100-F02, E-FORTRAN-100,
        PICASSO-COMPILER (other work). Not at a call: PLANC-100-F00 loops walking a chain of blocks
        at 154023B whose size word is 0 (memory nothing wrote; what should set it up is open,
        section 6 there); FMAC-1408D loops at its start: its start word is `JMP I ,B -1`, and the B
        SINTRAN gives it is not known (probe MONP9: a :PROG starts with B 002602B, which does not
        fit FMAC); header words 4 and 5 are old text, so the loader takes it for 2-bank - open.
        DMAC-1915G:BPUN has no start address in the file (empty preamble); RUN-PROGRAM refuses it
        by name since nd100x 85ed59f. No ND-100 PASCAL, SIMULA or COBOL compiler on any image.

- [ ] **M6b Compilers in shell mode** (owner 2026-11-30: every ND-500 compiler runs in `nd500x --monitor`;
      a call ndmonlib does not carry out stops by name and is then added). Measured by the nd-lang session 2026-11-30 with
      nd500x ec5c9aa and ndmonlib a11c971, a private root (SYSTEM of `~/ND500USERS`, the old-format domains with
      their DESCRIPTION-FILE:DESC in a user the root's USERS.JSON names), a small real source each. Which
      compilers exist and where: `docs/measurements/moncall-421b-2026-11-30.md` section 5. Not found anywhere:
      PASCAL-500, SIMULA-500.

      | Program | Run | Stops at |
      |---|---|---|
      | PLANC-500-G00 + LINKER-B01 | compile, link, run (lane 1) | nowhere: runs (NRF byte-equal to lane 2 for G421, G421P) |
      | FORTRAN-500-K02 | `COMPILE HF,HF:LIST,HF:NRF` on a 4-line program, link, run (user DOMAIN-USER of a private root with the HD00_imaged.img FORTRAN-500-K02 :PSEG/:DSEG/:LINK, its DESCRIPTION-FILE:DESC, FORTRAN-LIB-K02:NRF, EXCEPT-LIB-D02:NRF and the FORTRAN auto job) | nowhere: compiles, links and runs, prints HELLO (2026-11-30). Last fault: 45B gave TYPRING 0 for unit 1 where SINTRAN III gave 114054B; the runtime tests bit 15 (5IOBT, INBT/OUTBT allowed) to set up the unit's output routine, so WRITE(1,..) called address 0 at 08003D3FH. Fixed in ndmonlib 52ec740 (BUGS.md M27), nd500x 39b40c2. The root's job file and libraries are the owner's data and were not changed. Checked again 2026-12-01 (nd500x 137005f and 6c1afc1): a private root with LINKER-AUTO-FORT.JOB.ORIG-PRE-SITE-EDIT (the job of the ND Linker manual section 4.3) as LINKER-AUTO-FORT:JOB compiles (`- NO MESSAGES`), links (FORTRAN-LIB and EXCEPT-LIB through SPECIAL-LOAD) and runs `FORMAT(6H HELLO)`: prints HELLO; no regression. `FORMAT(5HHELLO)` prints ELLO: the first character is taken as carriage control (inference: standard FORTRAN, not compared on lane 2, which has no FORTRAN-500) |
      | NC-A06 (ND C) | `NC-A`, `compile HE,"HE","HE"`, `EXIT` | nowhere since nd500x 47cf52b / ndmonlib edf8f8c (measured by the nd-lang session 2026-11-30). Lane 2 (probes Q31A to Q31O, `docs/measurements/moncall-317b-2026-11-30.md`) showed that SINTRAN III does not return to the caller after 317B has started another program (NC-A, CAT-CAT5-B). nd500x used to return to it, and the first NC then read freed heap. Now: a source with errors gives NC, then NC again, `NC: `, EXIT, `@`. A source with no errors gives NC, then CAT-CAT5-B06 (`code generation : ok`), then NC; the NRF is 1012 bytes. Since nd500x 57f6143 / ndmonlib d8e2242 (2026-11-30, `docs/measurements/nc-hello-2026-11-30.md`): a hello program compiles (NRF and LIST byte-equal to lane 2), links with LINKER-B01 and LINKER-AUTO-C:JOB (the :DOM differs from lane 2 only in the 2-byte link lock, taken from the time) and runs with the same output. The NC that CAT starts again prints no banner on lane 2 either. Open: no NC header file (STDIO:H) exists on any pack read, so `#include <stdio.h>` fails on both lanes (owner question). Since ndmonlib f65f455 / nd500x ac3101c (2026-12-01, `docs/measurements/file-access-2026-12-01.md`): fopen for writing runs (237B SetFileAccess built, the access word of every file kept and checked on open, as measured on lane 2); the 237B test program prints what lane 2 printed and its file gets the same access. A wider stdio program (FS) with the hand-made 500-stdio.h prints the same on both lanes (2026-12-01, `docs/measurements/stdio-fs-2026-12-01.md`): getc counts 12 of 14 bytes, feof 0 after EOF, fileno(stdout) 268439556, putchar and fprintf(stdout) print nothing. Not an emulator fault: the header's `_iobuf` does not match NC-LIB (inference; the real layout is open, BUGS.md P11). Lane 2 prints one empty line before `program FS terminated` that lane 1 does not |
      | COBOL-85-K01 | start | 421B measured and done (`moncall-421b-old-format-2026-12-01.md`); 422B for segment 2 a second time gives 174B as on lane 2 (`moncall-422b-in-use-2026-12-01.md`) and COBOL prints ILLEGAL PARAMETER. Why it asks for segment 2 twice is not known: on lane 2, COBOL put on the pack with the floppy's DESC (strings rewritten) printed nothing in 180 s after `ND COBOL-85-K01` (2026-12-01). Next: find how COBOL-85-K01 is installed (no install script on its floppy), then run it on lane 2 |
      | LINKAGE-LOAD-H02 | `SET-DOMAIN "G5DAO"`, `LOAD-SEGMENT G5DA`, two `LIBRARY-SEGMENT-LOAD`, `LIST-DOMAIN` | nowhere since nd500x 04084cd / ndmonlib 70e0f63 (2026-12-01): it loads a PLANC-500 program with MON-CALL-LIB-A00 and PLANC-LIB. Before: `Fatal error on the "DESCRIPTION-FILE"` (50B gave 116B where SINTRAN III gives 105B, and 43B -1 closed the scratch file so the DESC got 100B, not 101B), then a loop on 104B HOLD (stub). `moncall-50b-open-twice-2026-12-01.md`, `moncall-104b-2026-12-01.md`. Not checked: running the domain NLL made in nd500x |
      | ADA-COMPILER-A00 + LINK-LOAD-ADA | in a private nd500x root with the ADA-COMMON files of a lane-2 install: `LIBRARY`, `CREATE-LIBRARY-PARTITION TEST`, `COMPILE ADA-DEMO 0`, LINK-LOAD-ADA, then `TEST` with 4 | nowhere (2026-12-01, ndmonlib 26f1dd0, nd500x 0c056a2, `docs/measurements/moncall-237b-214b-2026-12-01.md` sections 3 and 4): the compile prints the same lines as lane 2 and its NRF is byte-equal; LINK-LOAD-ADA loads every unit; the Hanoi demo asks for the number of discs, draws all 15 moves and ends normally. Calls measured and built on the way: 214B second call and its descriptor, 162B to device 0, object entry names of abbreviated opens, 336B functions 0 and 1, 45B unit 0, 256B on TERMINAL. Open: on lane 2 LINK-LOAD-ADA ends in NO SUCH PAGE (page fault at logical 18000000H after 412B), so the demo has no lane-2 run to compare with, and whether that is a fault of nd100x's ND-5000 or of ADA is not found; the first LINK-LOAD-ADA command answers "No such (ambiguous) domain" in the shell only (SINTRAN's domain lookup order not measured) |
      | BM-FILERE-B02 | start | **513B XMSGCallB**: XMSG, on hold (no XMSG work). nd500x printed it as "MON ? (UNKNOWN)" until ec5c9aa |
      | CAT-CAT5-B06, AUTOMAKE-500-C00, CONVERT-DOM-A03, CODE-COVERAGE, LED-NEW | start, HELP, EXIT (nd500x 04084cd, the nd-lang session 2026-12-01) | nowhere. Real jobs, both lanes (2026-12-01): AUTOMAKE `SET-VALUE ABC 1`, `LIST-VALUES` the same text; CONVERT-DOM-A03 `LLDOM,LINKAGE-LOAD-H02,N,Y,` the same progress lines, the :DOM 2316049 bytes on both, 7 bytes differ at places exactly 1 MB apart (the lane-2 copy taken off with ndtool; inference: the ndtool read offset), and LLDOM runs to `Nll:` on both. LINKAGE-LOAD-H02 and LINKER-B01 print the year 1926: 19 and the year modulo 100 from 113B, and SINTRAN III VSX/500 L takes no year after 2000 (`year-1926-2026-12-01.md`); which year nd500x gives is an owner question. Later the same night: CAT-CAT5-B06 `generate-code HW,"HWC"` on the :CAT that NC `check HW,"HW","HW"` makes: the :NRF byte-equal on both lanes, and CAT ends by itself after `code generation : ok` on both (the :CAT and :LIST differ only in the user name and the date). CODE-COVERAGE: the same questions and answers on both lanes (`Program language:`, `Unknown language`, `DUMP-LOG file:`, `NO SUCH FILE NAME`); a real coverage run needs a DEBUGGER dump-log, which no lane can make yet. LED-NEW: byte for byte the pack's LED-CONV:DOM (MD5), and in nd500x it runs exactly as LED-B03 (same instruction counts); see the LED-B03 row |
      | LED-FORTRAN-A01 | start; then `READ-FILE HL:SYMB`, `WRITE-FILE "HL5"`, `EXIT` typed at `LED:` (keys come from stdin through 503B, a line at a time) | the same on both lanes (2026-12-01): READ-FILE and WRITE-FILE give `No such command.` in this editor, EXIT prints `<Exit LED Editor>` and the `@` comes back. Started with `HL:SYMB;...` it reads the file (`2 lines read (20 bytes.)`). Lane 2 asks for the terminal type first (answered 6); nd500x does not, its terminal has type 6 already. 317B `TERMINAL-MODE,,N,N,,` measured with probe G31T and carried out; 263B measured with G263 and fixed. Its own command names (the FORTRAN LED) not looked up |
      | FILE-COMPARE | `COMPARE FA:SYMB FB:SYMB` with the log file "FC-LOG", TERMINAL, NOSUCHX, an existing file, an empty answer | nowhere, and every answer as on lane 2 since ndmonlib 45144ef: TERMINAL is the own terminal, file number 1 (probe G5TM, `moncall-50b-terminal-2026-12-01.md`). The log file differs from lane 2 from byte 25 (not compared further) |
      | LED-B03 (and LED-NEW) | `LED-B03 HL:SYMB;WRITE-FILE HL2:SYMB;EXIT`; and `LED-B03`, then `READ-FILE HL:SYMB`, `WRITE-FILE "HL5"`, `EXIT` typed | lane 1 (2026-12-01): stopped at **334B GetErrorMessage** (ErrorNo 56B) after reading the file. 334B measured with probes G334 and G33A and done (ndmonlib 00fba0e, nd500x 6c1afc1, `moncall-334b-2026-12-01.md`); now it reads the file (`2 lines read (20 bytes).`), prints `No such file name` for WRITE-FILE HL2:SYMB, and for `WRITE-FILE "HL5"` asks `Update the default file name to HL5 (Y/N)?`. Lane 2 gives no answer to compare: after the terminal type (6) LED-B03 draws its first screen and then prints line-drawing characters without end (2.4 MB in one run) until `NO MORE PAGES AVAILABLE FOR THIS USER`; lane 1 draws ten of them. Why is not known (lane-2 run `ND LED-B03` twice, with and without the start-up commands). Not the terminal type: with `SET-TERMINAL-TYPE ,6` typed before `ND LED-B03 HL:SYMB;...` lane 2 drew the same first screen and flooded the same way (about 1 MB in 90 s; the nd-lang session 2026-12-01). On lane 1 it reads 2 lines (20 bytes) and prints `No such file name` |
      | CPU-STAT | start | lane 1: prints the system information (instruction set, `Sintran III VSX-500`, version L, generated 16 December 1988 9:34) and ends. Lane 2: `NOT READ ACCESS` for user LANE2 (file access rights: parked owner question) |
      | WP-500-N08, WP-PRINT-N08, the DIALOG-SYS, SIB2-500 and other old-format domains with more than one segment (HD00_imaged.img) | start (lane 1; lane 2 has none of them) | the loader loads every segment since nd500x 5f78390 (2026-12-01, `docs/measurements/old-domain-segments-2026-12-01.md`). WP-500-N08 runs and prints `You must log in via USER-ENVIRONMENT`; WP-PRINT-N08, UNIQUE-II-S-C, UNIQUE-DOC-S5-C and XTRA-SIBAS-500-C stop at 513B (XMSG, on hold); SERV2A-500-DOM at **MON 432B** (not in ndmonlib's table; it makes the call itself with two words 0. From PLANC the Monitor Call Package refuses 432B with -2 on both lanes and never calls the monitor (probe G432), so what SINTRAN answers needs a probe that makes the call itself, in ND-500 assembler. `moncall-503b-432b-327b-2026-12-01.md` section 3). The SIB2-500 domains with a `-COMMON`/`-COM`/`-FIX` segment (DESC flag 20B, no :PSEG, data files not of the usual size) are refused by name: how SINTRAN loads those is not known (owner question) |
      | SUPER (N500-KJEMI, N5000-SUPER-TEST, old format) | `SUPER` (lane 1) | **327B function 2 on 6**: below file number 100B lane 2 gives 133B for the numbers that are (inference) logical devices of its SINTRAN and 132B for the rest, 6 gives 132B (probe G32C, `moncall-503b-432b-327b-2026-12-01.md` section 4); nd500x has no list of logical devices, so it still stops (owner question). Its macro SUPER-RUN:MACR opens the FORTRAN units in the ND-500 Monitor first (command files: parked). 327B on open and unopened disk files done (ndmonlib b55229d, 8894dcd, `moncall-220b-327b-401b-2026-12-01.md`) |
      | NOTIS-ID-B06N (HD00_imaged.img DOMAIN-USER) | start | **513B XMSGCallB** at once: XMSG, on hold. The ID-*SERVER-B03 domains beside it are servers of the same family (inference from the names) and were not started |
      | DS-BSSERVER-D03, DS-DSSERVER-D03 (HD00_imaged.img user NOTIS) | start (lane 1, the nd-lang session 2026-12-01) | past 220B; with SYSTEM's UE-ERMSG-NO-C12:ERR in the root (found by its short name UE-ERMSG-NO-C) both print their banner and stop at **513B** (XMSG, on hold); without it they print `Cannot open error file.` and stop at 104B unit 0. `moncall-503b-432b-327b-2026-12-01.md` section 6 |
      | ADA-LILO-A00 | start | no lookup fault in nd500x (2026-11-30). (LED-B03 needs the pack's SYSTEM DESCRIPTION-FILE:DESC, md5 f5764200...; the private root of 2026-12-01 had it.) ADA-LILO-A00 is no domain name: the DESC of floppy 10745A00-XX-01D names the domain LINK-LOAD-ADA, whose segment files ADA-LILO-A00:PSEG/DSEG/LINK are 0 bytes on that floppy; the install copies ADA-LILO-COPY of floppy 02D into ADA-LILO-A00 byte for byte (MD5, `ada-install-2026-12-01.md` section 5) |

      503B (2026-12-01, `docs/measurements/moncall-503b-130b-2026-12-01.md`, ndmonlib 8b8a810, nd500x
      c8a8f44): the MAC table that stood in for the system tables 3 to 6 and the CR guard are gone; strategies
      3 to 6 stop by name (their measurement on the terminal: probe G503T, `lane2-commands.sh`); a file open for
      sequential write gives 127B as on lane 2. Open: 503B on a file open for reading (the linker's LINKER:INIT)
      not measured. The second TERMINAL number 130B: 2B and 45B act on the terminal, 120B gives 174B, after
      43B 2B gives 123B and 45B 2 (probe G5TN); 1B on it reads the terminal and 117B gives 174B (probe G5TI);
      built in ndmonlib 1de56b6 (nd500x b8a9ead). 503B on the terminal: the one-byte reads of G503T to G503W
      came from a BYTES buffer, which the Monitor Call Package passes as three operands; with one operand
      (G503X, G503Z) strategies 1, 2 and 7 read the whole line, as ndmonlib does (M32 closed). Open: the
      even-parity top bit lane 2's terminal adds (owner question), strategies 3 to 6 and 9 (G503Y, G503S),
      `moncall-503b-432b-327b-2026-12-01.md`. 220B DirectOpen answers as 50B for a public user (probe G220, ndmonlib b55229d).
      The shell echoed a typed-ahead command without its first bytes (`@XIT`, `@ILES`); the line itself ran
      whole. Fixed in nd500x 8c276a0 (test shell_typeahead).

      Calls taken by other work and not done here: 50B, 143B, 221B, 100B, 151B, 267B, 330B, 44B, 214B (batch 5),
      312B, 0B, 262B, 16B (ND-100). None of the compilers above stopped at one of them.

- [ ] **M7 Tests across all three:** the same probe run on the PC, under `nd500x --monitor` and under the
      new nd100x mode gives the same answers as SINTRAN III (M2). These go into the gates.
      Test plan: `docs/plan-moncall-tests.md`.

- [ ] **M8 (stretch, owner 2026-11-30) Monitor-call trace in the RetroCore ND-100 emulator, from the YAML.**
      RetroCore (Azure DevOps repository, C#) has a partial debug layer that logs a MON call and its
      parameters while real SINTRAN runs: `Emulated.HW/ND/CPU/ND100/Instructions.SystemControlInstructions.cs`
      calls `SintranLayer.TraceMonitorCall` (filtered to MON 200B/201B unless `ND100_MON_TRACE_ALL=1`), with
      one file per call in `Emulated.HW/ND/CPU/ND100/Sintran/` (about 14 today: 1B, 2B, 11B, 13B, 16B, 50B,
      67B, 117B, 131B, 143B, 200B, 201B, 262B). It only describes; it never answers in SINTRAN's place.
      Goal: every call and every function code decoded with named parameters and results, generated from
      the YAML `calling:` blocks (nd100 part) rather than written by hand, so a full trace of a program's
      monitor calls can be switched on. Needs the `calling:` blocks filled first (M4); RetroCore changes
      follow its own rules (RetroCore test suite before and after) and need the owner's go-ahead to start.

## Order

M2 and M3 first; measured and fixed so far: 22B, 24B, 122B, 162B, 313B, 327B function 3, 21B, 13B,
66B, 36B and 307B (`docs/measurements/moncalls-lane2-2026-11-30.md`, `moncalls-lane2-break-2026-11-30.md`);
2B with a byte element measured and found right (`moncalls-2b-byte-and-13b-script-2026-11-30.md`).
313B and 66B count the console in use since ndmonlib 430df6d; 11B and 262B measured and fixed,
214B and 67B refused (`docs/measurements/moncalls-m7-122b-214b-2026-11-30.md`).
Since ndmonlib e6c1877 (`docs/measurements/moncalls-m8-2026-11-30.md`): 122B answers from the
measured device lists, 143B gives the user index of USERS.JSON in the root, 100B gives
1013B, 144B and 327B stop by name for the functions not measured, 320B is not implemented.
Since ndmonlib 1cb5aec (`docs/measurements/moncalls-m9-2026-11-30.md`): 144B function 0 reads
as SINTRAN III does (byte count, DeviceParam2 an output, the errors measured), 320B gives 153B
for the form the ND tools use.
Open in ndmonlib: 122B above 1789/1794, where SINTRAN III stops (its BUGS.md M2); 144B 174B in
MC31 not explained; 327B functions 2 and 4 (M8); 70B needs a command processor; 214B: the linker command that makes it
is not found. M4 to M7 (the nd100x side) follow
right after M3. The owner moved them forward on 2026-11-30, so they no longer wait for PLANC to be validated.
The SINTRAN III runs use a private copy of ND5000.IMG.
