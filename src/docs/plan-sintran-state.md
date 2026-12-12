# Plan: SINTRAN state for the shells

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Next: step 3 (the terminal datafield), when a program stops on a call that needs it; the
structures after it as we go (owner, 2026-12-01).

Owner request, 2026-12-01: find every SINTRAN structure the monitor calls expect, make C structs for
them, have the shell set-up fill them, and let the monitor calls read them. Several users over TCP,
each with their own state; on the ND-100 each user has a reusable area of 2 x 64K words.

Steps 1 and 2 are built (ndmonlib 097c039, nd100x 05de5bf, nd500x 3bb682b; evidence in
docs/measurements/sintran-state-2026-12-01.md). What is left is below.

## 1. Why

Today ndmonlib answers a call from whatever the handler can reach: a global variable, a config file,
a fixed value, or a measured answer copied in. Examples, all in ndmonlib (commit 26f1dd0):

- 143B ExecutionInfo returns fixed values for the mode and the input and output devices; only the
  user index comes from the config.
- 262B GetSystemInfo returns 24 bytes measured on lane 2.
- 27B GetRTDescr copies from the RT description MonSystem keeps (ndmonlib 4a761bd). Only RSEGM,
  word 21 and A have a source; the other words are left in the caller's buffer (ndmonlib BUGS.md
  M43; docs/measurements/nd100-compilers-shell-2026-11-30.md section 21). Still to find: the
  STATU/ACTPR bits of a background program, the time words, the register block, and D 116B.

Every such answer is right for one program in one session. With two users, two programs or a
program started by another program, they are wrong in ways no test sees. The fix is the one the
owner described: the shell keeps the same records SINTRAN keeps, and the calls read them.

## 2. What the shells keep

Since ndmonlib 097c039 the rows below marked "no" for "per user" live in the records of
`include/ndmon/mon_session.h` (section 5.1), one session today. The table says where each one came
from.

| Thing | Where | Per user? | Notes |
|---|---|---|---|
| Open files | ndmonlib `mon_file_table.c`: `open_files[]`, `reservation_table[]` | no, one global table | Has a nesting "generation" so a program started by 317B/70B closes only its own files. Holds host `FILE*` and an object-entry copy. |
| Terminal modes | ndmonlib `mon_terminal_state.c`: `terminal_states[]` by device number, echo/break tables, no-wait flags, 321B UE data | per device number, one process | Close to SINTRAN's terminal datafield already (echo and break tables are SINTRAN's). |
| Console I/O | ndmonlib `console_io` (one `ConsoleIO`), type-ahead ring, command buffer | no | One console per process. |
| Current user | ndmonlib `mon_config.c`: `g_current_user`, user index from a file under the SINTRAN root | no | `LOGIN` in the shell sets it. |
| Clock | ndmonlib `mon_clock.c`: system start, session start | no | 114B time used is "since session start". |
| Domain / run number | ndmonlib `mon_config.c`: `g_domain`, `g_run_number` | no | ND-500 only. |
| RT description | MonSystem: the terminals' background RT programs (BAK01 023337B only) | shared | The address only; the words are SINTRAN III state (27B). |
| TCP | nd500x `nd500x_telnet.c`, nd100x `src/ndlib/telnetserver.c` | **one client** | nd500x's file says it is single-terminal on purpose. No fork, no per-connection state. |
| ND-100 program memory | nd100x `nd100x_shell.c`: bank 2 of a two-bank :PROG at the second 64K words of physical memory, page tables reset per program | one program at a time | The 2 x 64K word area exists, once. |

Still file-scope in ndmonlib, on purpose (they are the host program's, not SINTRAN III's): the
handler registry, the log settings, the host hooks (program starter, 70B and 317B callbacks) and the
host terminal mode saved at start. The single MonSystem object itself is the one root.

## 3. The structures

Sources, in order of trust: the carved L07 image (NDInsight `tools/sintran-segment-carver/
versions/L-VSX-500/`), the L07 symbol lists (NDInsight `SINTRAN/NPL-SOURCE/SYMBOLS/L07/`, names cut
to 5 characters), the manuals, then NDInsight write-ups. Marks: **[V]** read from carved bytes or a
lane-2 measurement; **[S]** offsets from a symbol list, use not carved; **[I]** inferred;
**[OPEN]** not known.

### 3.1 RT description (one per RT program; background programs have one per terminal)

Internal layout, 22 words (`5RTSI=26B`), offsets from SYMBOL-1-LIST, the same in K03, L07, M06
(NDInsight `SINTRAN/SINTRAN Structures/SINTRAN-STRUCTURES.md` section 2) **[S]**:

| Word (octal) | Name | Meaning |
|---|---|---|
| 0 | TLINK | time queue link |
| 1 | STATU | status bits |
| 2 | INPRI | initial priority |
| 3 | PRITY | priority (also TYPRI) |
| 4, 5 | DTIM1, DTIM2 | time of next start (32 bits) |
| 6, 7 | DTIN1, DTIN2 | interval (32 bits) |
| 10 | STADR | start address |
| 11, 12 | SEGM1, SEGM2 | segments |
| 13 | WLINK | execution or waiting queue link |
| 14, 15 | ACT1S, ACT2S | active segments |
| 16 | INIPR | initial page-table/ring bits |
| 17 | ACTPR | active page-table/ring bits |
| 20 | BRESL | reservation chain head |
| 21 | RSEGM | reentrant segment |
| 22 | BUFWI | buffer window |
| 23 | TRMWI | terminal window |
| 24 | N5WIN | ND-500 window |
| 25 | RTDLG | address of the register block |

Register block (pointed to by RTDLG) **[S]**: P, X, T, A, D, L, S, B in words 0..7, then a bitmap.

What the caller of 27B gets (26 words) and how each comes from the internal one: **[V]**, carved
from 016-S3SRPIT worker RDSC 037404B and measured with probe MONRA on lane 2 (nd-lang
docs/measurements/nd100-compilers-shell-2026-11-30.md section 16). Words 0..7 copy S0, packed S1/S16/S3,
S4..S7, S10, packed S11/S12; 8..15 copy the register block; 16..22 come from S13, packed S14/S15,
packed S17 with S1 bits, S20, S21, 0, S25; 23..25 are not written. A is the number of connected
devices (CNCNT on S+4 and S+23).

Note: the internal words that 27B reads at S+4 and S+23 for the device count are by offset the
time word and TRMWI; how a count comes out of them is **[OPEN]** until CNCNT 037350B is read.

### 3.2 Queues

All are links through RT descriptions or datafields, with heads at fixed addresses **[S]**
(SINTRAN-STRUCTURES.md section 7; NDInsight `SINTRAN/OS/02-QUEUE-STRUCTURES-DETAILED.md`):

| Queue | Head | Link | Order |
|---|---|---|---|
| time queue | BTIMQ 004012B | TLINK (RT word 0) | earliest first |
| execution queue | BEXQU 004013B | WLINK (RT word 13B) | priority, circular |
| monitor queue | MQUEU 004011B | MLINK (datafield word 5) | first in, first out |
| waiting queue of a device | BWLIN (datafield word 2) | WLINK | |
| reservations of a program | BRESL (RT word 20B) | RESLI (datafield word 0) | circular back to the owner |

In the shell these are not a scheduler. Only one program runs per session, so the execution queue
has the running program and nothing else; the time queue is empty unless 101B..103B/126B..130B are
built; a device waiting queue holds a program only while it is blocked in a read.

### 3.3 I/O datafield (one per device; a terminal has an input and an output half)

Standard 7-word head **[S]** (SINTRAN-STRUCTURES.md section 8.1): RESLI, RTRES (owner RT), BWLIN,
TYPRI (type and ring bits), ISTAT, MLINK, MFUNC.

Terminal part: the background fields sit at **negative** offsets from the datafield address. From
SYMBOL-1-LIST **[S]**: DFLAG -12B, ECHOT -11B, BRKTA -10B, BRKMA -15B (also in FILSYS-SYMBOLS and
RTLO-SYMBOLS with the same values). Many other names share these small negative values (they are
offsets in other datafield kinds), so the full terminal layout is **[OPEN]** and must be carved
from the terminal driver, not taken from the symbol list by value.

Warning: the "Terminal Datafield" table in `02-QUEUE-STRUCTURES-DETAILED.md` section 2.4 (BUFST,
SPEED, PARITY, DATABITS, ...) gives no source and does not match the symbol list. Do not use it.

### 3.4 File system: open files, object entries, user entries

- Object entry and user entry on disk: **[V]** NDInsight `SINTRAN/Filesystem/on-disk-format/
  object-entry.md` and `user-entry.md`. ndmonlib's `ObjectEntry` already follows the object entry.
- The open-file table in memory: FOFT 066072B / SOFT 066123B (find / set an open-file slot) and
  FOPEN 067432B in 006-S3FS **[I]** (NDInsight `SINTRAN/Filesystem/code-logic/s3fs-code-map.md`).
  An open file is a mass-storage file datafield; ndmonlib already copies one of its words (word 21B,
  the max byte pointer of a sequential write). The full layout is **[OPEN]**.
- User index and directory index: today from a config file under the SINTRAN root.

### 3.5 Segment table and page tables

Segment table entry, 8 words, **[V]** on L07 (NDInsight `SINTRAN/OS/
22-READING-RT-AND-SEGMENT-TABLES-FROM-MEMORY.md` section 3, read live over DAP). In the ND-100
shell the page tables are the emulator's real ones; in the ND-500 shell the domain's segments and
the process descriptor (N500DF, NDInsight `SINTRAN/OS/N500DF-STRUCTURE-COMPLETE-REFERENCE.md`).

### 3.6 Time

System clock words and the time used per program (TUSED 041303B in SYMBOL-1-LIST) **[S]**. The
format the calls return is measured (11B, 113B, 114B are built and measured). The RT description
time words DTIM1/DTIM2 hold the next start time in basic time units **[I]** (MONRA's word 3 changed
between runs).

### 3.7 System record

262B's 24 bytes, 340B ReadSystemRecord, 143B's mode: one table per shell, filled at start from the
system it stands in for (lane 2's measured values). Not per user.

## 4. Which calls read or write which structure

Method: the handler code in ndmonlib for the calls that are built, and the call's function for the
rest. Only 27B is carved down to the field level; for the others the column says which record the
call is about, not which words it touches. A keyword search of the YAML files was tried and gave
noise (every file mentions files, devices and ND-500), so it was not used.

| Structure | Calls (built in ndmonlib in **bold**) |
|---|---|
| RT description | **30B**, 27B, **100B**, 101B, 102B, 103B, **104B**, 105B, 106B, 107B, 110B, 126B, 127B, 130B, 134B, 135B, 136B, 137B, 151B, 152B, 406B, 207B; **0B**, **400B** (end the program) |
| register block | 27B, 165B, 166B, 420B; the trap and break paths |
| execution / time queues | 100B..107B, 126B..130B, 134B..137B, **104B** (suspend), 267B, 514B |
| device datafield, reservation | **122B**, **123B**, 124B, 125B, 140B, 141B, **144B**, **263B**, 330B, 332B, **45B** |
| terminal datafield | **1B**, **2B**, **3B**, **4B**, 13B, 14B, **16B**, **17B**, **21B**, **22B**, 23B, **24B**, 26B, **32B**, **35B**, **36B**, **52B**, 63B, **66B**, **67B**, **71B**, **72B**, 161B, **162B**, 227B, 230B, 275B, 276B, 277B, **300B**, **301B**, 302B, 303B, 306B, **307B**, **310B**, **313B**, 325B, **336B**, **405B**, **503B**, **504B**, **511B** |
| open-file table | 5B, 6B, 7B, 10B, **25B**, **41B**, **42B**, **43B**, **50B**, **62B**, **73B**, **74B**, 75B, **76B**, 77B, **117B**, **120B**, 121B, **220B**, **221B**, 231B..236B, 237B, 252B, 253B, **257B**, 272B, **351B**, **412B**, **413B** |
| user and directory entries | 44B, 56B, 57B, **143B**, 213B, **214B**, 215B, 216B, **217B**, 241B..250B, 273B, 274B, 311B, **320B**, **321B**, **327B**, 326B |
| segments, page tables | 33B, 34B, 53B, 115B, 116B, 132B, 133B, 157B, 160B, 164B, 167B, 212B, 222B, 322B, 323B, 337B, 341B, 350B, 404B, 410B, 411B, 417B, **421B**, **422B**, 440B, **441B** |
| ND-500 process | **60B**, 425B, 426B, 427B, 436B, 437B, 500B..507B, **510B** |
| time | **11B**, **113B**, **114B**, 111B, 112B, **142B**, 267B |
| system record | **262B**, 340B, 343B, 344B |
| command processor state | **12B**, **15B**, **70B**, **317B**, 254B |

## 5. The plan

### 5.1 Shape

One C header per SINTRAN structure in ndmonlib, word layout as SINTRAN has it (`uint16_t w[22]`
with named offsets from the symbol list, not a C struct with C field types, so the bytes can be
copied out exactly as SINTRAN copies them). A session record owns them:

```
MonSession          one per connected user (TCP or the local console)
  user, user index, directory index
  terminal datafield (input half, output half)   <- today's TerminalState, moved in
  open-file table                                <- today's open_files[], moved in
  console I/O, type-ahead, command buffer
  clock: logged-in time
  program stack                                  <- today's file "generation"
    MonProgram      one per running program (a program started by 317B/70B is a second one)
      RT description (22 words) + register block (8 words + bitmap)
      reservation chain
      time used
      ND-100: its 2 x 64K word memory area; ND-500: its domain and process descriptor
MonSystem           one per shell process
  system record, clock base, device datafields that are not terminals,
  execution queue and time queue heads
```

Built in ndmonlib 097c039 as `MonSystem`, `MonSession`, `MonProgram` (mon_session.h). Differences
from the sketch above: the RT description belongs to the terminal (its background RT program, in
MonSystem's table), not to each program, as lane 2 showed (30B gives BAK01 to every program on
terminal 1); the program holds the registers at the call, not the RT register block; one program
record per session, not a stack yet (a program started by 317B/70B still shares it; nd500x sets the
domain back after a nested run). `MonContext.session` names the session; mon_dispatch and
mon_nd100_dispatch serve it for the length of the call, and the support code reads mon_session()
and mon_system().

### 5.2 What fills what

| Field | Filled from | Counterpart today |
|---|---|---|
| RT STADR, SEGM1/2, ACT1S/2S | the loader: start address and segments of the :PROG or domain | yes, the shells know them |
| RT register block | the CPU registers, saved at the moment SINTRAN would save them (a monitor call, a break, a wait) | yes, the emulator has them; when to save is **[OPEN]** (see 6) |
| RT STATU, PRITY, INPRI, INIPR, ACTPR | the program's kind (background, on terminal N), ring, page tables | partly; bits **[OPEN]** until carved |
| RT TLINK, WLINK, BRESL | the queues in MonSystem / MonSession | WLINK: execution queue of one; BRESL: from today's reservation table |
| RT DTIM1/2, DTIN1/2 | time queue | no counterpart until the start calls are built |
| RT BUFWI, TRMWI, N5WIN, RSEGM | windows and reentrant segment | no counterpart |
| terminal datafield DFLAG, ECHOT, BRKTA, BRKMA | today's terminal state | yes |
| terminal datafield TYPRI, RTRES, BWLIN | device kind, owner RT, a reader blocked on it | yes, once RT descriptions exist |
| open-file entries | today's open-file table | yes |
| user entry fields | the user file under the SINTRAN root, then the directory | partly |
| memory area (ND-100) | one 2 x 64K word area per session, reused by each program in it | one area exists, for one session |

### 5.3 Order

Steps 1 (RT description, program record) and 2 (session record) are built. Left from them: nd500x
does not call mon_program_load yet (its record has the domain only); a program stack per session
when a nested program needs its own record; the 27B words with no source yet (BUGS.md M43).
The terminal's scratch file SCRATCHnn lives in the session record (ndmonlib e1fd11f). Still
open (M44): the extra page after a log-out, and the names for terminals 2 and up.

3. **Terminal datafield.** Carve the terminal datafield layout (negative offsets) from the
   terminal driver; turn `TerminalState` into the datafield words. 336B, 306B, 330B, 332B then read
   it.
4. **Several sessions over TCP.** nd500x and nd100x accept more than one client, one `MonSession`
   each, logical terminal numbers from SINTRAN's list. Each needs its own CPU and memory: on the
   ND-100 one 2 x 64K word area per session; on the ND-500 one process and domain per session.
   One emulator process with several CPUs (owner, 2026-12-01; section 7).
5. **Open-file table** as SINTRAN's file datafields (FOFT/SOFT carved first), per session; 257B,
   351B, 41B read it.
6. **User and directory entries** from the directory image, for 44B, 213B..216B, 241B..250B.
7. **Queues and the start calls** (100B..110B, 126B..137B, time queue), only when a program that
   needs them is on the list.

## 6. Open questions (measure or carve before building)

1. The register block words of 27B: the same in two calls of one run, not the registers at the
   call, different between boots (MONRA, MONRB). That SINTRAN III writes them when it takes the
   program off the CPU is inference from that; which moment exactly (a terminal wait, a time
   slice, a break) is not measured. Measure on lane 2 only when a program needs those words.
2. D came back 116B after 27B in both cases. Where it comes from: read RDSC's exit.
3. The count of connected devices (A): read CNCNT 037350B.
4. The STATU and ACTPR bits for a background program on a terminal: read from lane 2's 27B answer
   and the manual (ND-60.062.01 Fig. 3.3), then decide which the shell sets.
5. Whether 30B skips on the ND-100 (MONRB cannot show it; P+1 is from the manual's example), and
   the BAKnn addresses of terminals 2 and up (read SYMBOL-2-LIST when a second terminal exists).

## 7. Several users: how the records map onto the threads model

Owner, 2026-12-01: several users run in ONE emulator process. A central SINTRAN part owns the shared
state (file system, reservations, process information); each user or running program runs on its own
thread; a monitor call is handed over, thread-safely, to the central SINTRAN thread. Not built; XMSG
stays on hold.

| Record | In the threads model | Who touches it |
|---|---|---|
| MonSystem | the central SINTRAN part: reservations, the SINTRAN root, the clock base, the terminal type list, the background RT table, the list of sessions | the SINTRAN thread only |
| MonSession | one per connected user: user, terminal modes, open files, console, command buffer, logged-in time, its program | the SINTRAN thread while it runs a call for that session; the user's I/O thread only through the console transport |
| MonProgram | one per running program, inside its session: loader fields, domain, registers at the call | written by the SINTRAN thread from the call it was handed; the program's CPU thread waits meanwhile |

How a call runs then:

1. The program's CPU thread meets a MON instruction. It packs the call (number, registers or the
   argument addresses, its MonContext with `session` set) and puts it on the SINTRAN thread's queue,
   then waits.
2. The SINTRAN thread takes one call at a time. `mon_session_serve(ctx->session)` makes that session
   the one served, exactly as mon_dispatch does today; the handler runs with mon_session(),
   mon_program() and mon_system() pointing at that user's records and the shared part.
3. The answer (registers, skip, wait or stop) goes back to the waiting CPU thread, which goes on.

Why the records fit: no handler keeps state of its own any more; the only "current" pointer
(`MonSystem.serving`) is written and read by the one SINTRAN thread, so it needs no lock. What still
has to change for threads: memory reads and writes of a call go to the calling program's memory
(`ctx->read_word` and friends already name the CPU), the console transport must be one per session
(today one host standard input), and a wait (`wait_requested`) parks the call on the session instead
of rewinding the CPU.

## 8. The nd100x "glass template" checked against L07 (2026-12-01)

Where it is: nd100x `template-glass/`, 78 tracked files. It is the web front end of the emulator
(the "glass" look: windows, menus, a terminal), not a code generator and not a C header. The SINTRAN
structures are in its debug windows, all JavaScript:

- `template-glass/js/sintran-symbols.js`: the tables: fixed addresses, per-version addresses (K03,
  L07, M06), RT description, STATU bits, segment table entry, I/O datafield head, TYPRI bits,
  register block. The one file that holds layouts.
- `template-glass/js/sintran.js`: the SYSEVAL system words (SYSNO, HWINFO, SINVER, REVLEV, GENDAT,
  UNAFLAG).
- `template-glass/js/sintran-processes.js`, `sintran-queues.js`, `sintran-devices.js`,
  `sintran-segments.js`, `sintran-dev-names.js`, `sintran-rt-names.js`: windows that read memory
  with those tables; no new layouts, except the terminal datafield pairing (below).
- `template-glass/data/symbols/{K03,L07,M06}/SYMBOL-2-LIST.SYMB.TXT`: copies of the symbol lists,
  used to name RT programs (an RT description has no name word).

The source it names: NDInsight `SINTRAN/SINTRAN Structures/SINTRAN-STRUCTURES.md`, "verified from
SYMBOL-1-LIST across K03/L07/M06". That is the same source as section 3 of this plan, so the
template agreeing with the plan is not a second proof. Each value below was looked up by name in
the L07 lists (NDInsight `SINTRAN/NPL-SOURCE/SYMBOLS/L07/SYMBOL-1-LIST` and `SYMBOL-2-LIST`), and
the per-version addresses also by value. No carved code was read for this section; nothing here is
**[V]** from bytes.

Marks: **verified** = the L07 symbol list has the same name with the same value (still **[S]** in
section 3's terms); **unverified** = no symbol found to check; **wrong** = the list says otherwise.

| Structure | What the template has | Agrees with plan | Check against L07 |
|---|---|---|---|
| RT description | 22 words (26B), TLINK 0 .. RTDLG 25B, same names and offsets as section 3.1 | yes | verified, all 18 names and 5RTSI=26B |
| STATU bits | BACK 0, USED 1, TSLI 2, ESCF 3, BRKF 4, SWWA 8, RTOF 9, TMOU 10, INT 12, RWAI 13, WAIT 15 (decimal bit numbers) | new (3.1 has no bits) | verified: 5BACK=0 .. 5WAIT=17B, all 11 equal |
| Register block | P X T A D L S B in words 0..7, then a page bitmap of 8 words (words 8..15) | yes for 0..7 | 0..7 as plan [S]; bitmap length unverified (no symbol) |
| Queue heads | RTREF 004007B, CURPR 004010B, MQUEU 004011B, BTIMQ 004012B, BEXQU 004013B | yes (3.2) | verified |
| Other fixed words | SGMAX 004015B, RTSTA 004020B (RT table start), RTEND 004323B (end), SEGTB 004320B, SEGST 004321B, CORMB 004322B, CNVRT 004327B | new | verified |
| System words | SYSNO 004051B, HWINFO 004052B.., SINVER 004055B, REVLEV, GENDAT 004060B..004064B, UNAFLAG 004107B (bit 15 = unavailable) | new (fits 3.7) | SYSNO, HWINF, SINVE, UNAFL verified; REVLEV/GENDAT words and all bit meanings unverified (the template cites NPL PH-P2-OPPSTART, a different revision) |
| I/O datafield head | RESLI 0, RTRES 1, BWLIN 2, TYPRI 3, ISTAT 4, MLINK 5, MFUNC 6, HSTAT 10B, MTRAN 11B, MEMA1 15B | yes for 0..6; HSTAT/MTRAN/MEMA1 new | verified |
| TYPRI bits | CLDV 2, NORE 3, BAD 4, TERM 5, IBDV 6, HDMA 7, FLOP 8, MT 9, M144 10, SPLI 11, ISET 12, CONC 13, RFIL 14, IOBT 15 | new | 13 verified as 5xxxx names; M144 unverified (only `M144B=12B` exists, another name). The meanings in its comments ("BAD = TAD", "IBDV = disk") have no source |
| Terminal datafield pairs | read half DTnnR, write half 13B words later; DT01R per version | new | verified for terminal 1: DT01R=053607B, DT01W=053622B, 13B apart. "Every terminal follows in 26B steps" unverified |
| Segment table entry | 8 words: SEGLI, PRESE, LOGAD, SEGLE, MADR, FLAG, SGSTA, BPAGL | yes (3.5) | verified |
| L07 addresses | FBPR 023337B, LTBP 030505B, LBPR 031041B, STSIN 012117B, DT01R 053607B, LGTFPHPAGE 170223B | new | verified by value (9FBPR, 9LTBP, 9LBPR, STSIN, DT01R, LGTFP) |
| L07 SBPRT | 0xBE73 = 137163B | new | **wrong**: SYMBOL-2-LIST has SBPRT=136163B (1000B lower) |

Two faults in the template itself, besides SBPRT: `sintran-processes.js` tests the TYPRI bits
against the ISTAT word (word 4) to name a device, while `sintran-devices.js` and the table use TYPRI
(word 3); and it reads kernel tables through page table 7 always ("DPIT is always PIT 7", no source).

### What it closes, and what it does not

- Closes: the STATU bit numbers (open question 4, the numbering only; which bits a background
  program on a terminal has is still to be read from lane 2's 27B answer); the extra datafield head
  words HSTAT, MTRAN, MEMA1; the RT table bounds RTSTA/RTEND; the terminal read/write pairing for
  terminal 1. All at **[S]**.
- Does not close: the terminal datafield beyond DFLAG/ECHOT/BRKTA/BRKMA (the template has nothing at
  negative offsets); the open-file table (nothing); CNCNT and the device count (nothing; CNCNT is
  037350B, code, still to be read); 27B's words (nothing; the template shows the internal 22 words,
  not 27B's 26); D after 27B. The queue heads were already in section 3.2; the template agrees.

### Could ndmonlib use it instead of its own tables

Not as code: it is JavaScript in a web page. The tables in `sintran-symbols.js` are the same
name-and-offset pairs as `MON_RT_*` in `mon_session.h`, which already match. The way to share them
would be one data file (name, offset, source) generated into both the C enum and the JavaScript,
taken from the symbol lists rather than from either copy. Not done.
