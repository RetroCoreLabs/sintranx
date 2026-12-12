# Plan: a scheduler with priorities for ndmonlib and sintranx

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

**Next:** the owner's two answers (section 9); beside them probes SCH1 to SCH4 (section 7), which need no answer.

Outstanding work only. Nothing was run for this plan. Read on 2026-12-02: ndmonlib 073ede4, nd100x 9a84b67, nd500x
b00b6d5, sintranx 87b2728 (it pins nd100x d4e7094 and ndmonlib 9c64654, older than what is described here).

Marks: **(inference)** not seen directly; **[open]** looked for and not found, or sources disagree. Sources are in
NDInsight, with the line number: **VSX** ND-820023.1 System Documentation, **RTG** ND-60.133.02A Real Time Guide, **TUN**
ND-30.049.1 Tuning Guide, **RM** ND-60.128.5 Reference Manual, **LM** ND-60.136.04A ND-500 Loader Monitor, **YAML** the call
descriptions, **TS** `SINTRAN/NPL-SOURCE-2/NPL-CLEAN/` (`07-SINB-X`, `24-SYMBOLIC-DEBUGGER`: SINTRAN's own time slicer in NPL,
version J by `SINTRAN/NPL-SOURCE/README.md` 39; lane 2 is L), **N5** `SINTRAN/NPL-SOURCE/NPL/RP-P2-N500.NPL`. Numbers ending in B are octal.

Not used as a source: NDInsight `SINTRAN/OS/17-SCHEDULER-AND-PRIORITIES.md`. It puts the priority in the ACTPRI word and other
STATUS bits than VSX 1114-1131 and the symbol list, and says equal priorities share the CPU, against RTG 5014. Nor the pseudo
code of `104B-SuspendProgram` in the carve: its meaning is marked inferred, and VSX 1763 says otherwise.

Words: the **kernel thread** makes every ndmonlib call; a **program thread** runs one program's CPU; a **background program** is a
terminal's program (BAKnn in SINTRAN); a **tick** is SINTRAN's clock unit, 20 ms. **Ready** means: not waiting for anything.

## 1. Fixed by the owner

- A scheduler with priorities (2026-12-02). It was read in sintranx `plan-rt-services.md` Q2 as SINTRAN's rule: the higher number wins,
  also when the host has free CPUs.
- Every ND-100 and ND-500 program has a CPU of its own; at least a system option to run all or selected ones so (2026-12-02). Built
  (`plan-many-cpus.md`).
- RT programs are services inside sintranx only. Order is decided by the SINTRAN part, never by the host's scheduler
  (`plan-modern-sintran.md` 4.4).
- Emulate the mechanism, no shortcut. A modern OS wrapped around old ideas: the desktop, the MCP server and the kernel thread are not
  SINTRAN programs and are never in SINTRAN's queue, so SYSTEM can always look and abort.

## 2. What real SINTRAN does

1. **One execution queue**, highest priority (0 to 255) first; a newcomer goes behind its equals (VSX 1325, RTG 5012). The first program
   in it without the wait bit 5WAIT runs (VSX 1338, 1553). Programs waiting for I/O stay in the queue (VSX 1284). DUMMY, priority 0, is
   last, so no other priority-0 program ever runs (VSX 1336, RTG 5012).
2. **Equals do not share:** the first runs until it ends or waits (RTG 5014, VSX 1921). A higher newcomer takes the CPU at once (RTG 1415).
3. **A choice is made** at the end of monitor-level work, only when something changed the queue (MTOR not 0; VSX 1543-1557).
4. **The clock** interrupts every tick; that tick of CPU time goes to the program it interrupted (VSX 1846). Then due programs are taken off
   the **time queue** (ordered by time, equals in order of arrival; VSX 1406, 1862).
5. **Start** (RT, 100B): into the execution queue. Already active: bit 5REP, one more run at its end, however often asked (VSX 1594-1621,
   RTG 2791). Waiting in RTWT (135B), HOLD (104B) or TMOUT (267B): it goes on (VSX 1611-1615).
6. **HOLD** also enters the time queue and is ended early by an RT call (RTG 5776); with 5REP set it returns at once (RTG 5778). A zero
   count clears the repeat, interval and absolute-time bits (VSX 1764, RTG 5790-5794).
7. **Interval** (INTV, 103B): nothing starts; when the program is next started it also enters the time queue for the next run
   (VSX 1783-1785). ABORT (105B) stops, releases, and clears the repeat bit (RTG 5609); YAML 105B says the program restarts if the repeat
   flag is set **[open]**. RTOFF (137B) stops new starts, not a running program (RTG 5684-5686).
8. **Waiting for a device:** a queue by priority, equals in order (RTG 5008, VSX 1709). **Anti-jamming:** the holder of a system resource
   (ring 2 or 3) that a higher program waits for gets a high priority until it lets go (VSX 1715; TS 07 247-345 sets 67B; VSX 1715
   says "the same priority as the first program waiting" **[open]**).
9. **Time slicer** RTSLI: an RT program of priority 128 (measured list, `list-rt-programs.txt` of the L carve), every 25 ticks, half a
   second (VSX 1929). Time unit 12 ticks of CPU time, 240 ms (VSX 1933; TS 07 149 has 14B). Each time-sliced program stands on an element
   of its class: a priority and a number of units. When used up it goes to the class's next element, the last ones in a loop.
   Whole algorithm: TS 24 473-525; ND-500: N5 66-213.
10. **Break and escape:** a break character typed to a program waiting for that terminal (TS 07 206-213), or an escape, sets a bit; RTSLI gives the break or
    escape element at its next run, so up to 0.5 s later (TUN 1903). Break only up to the limit (40B in TS 07 151 and the example of RM 11566; 44B
    in TUN 1899) **[open]**. With 22B units or more a number of 0 to 17B is added, taken from the time used (TS 24 514, TUN 1925).
11. **Class 0** (interactive) in TS 07 165-170, priority(units): 60B(1) 55B(3) 44B(6) 40B(14B) 30B(30B) 24B(50B) 20B(4) then back to 24B. VSX 2133-2168 and
    TUN 1863-1881 show the same start but their drawings are damaged; RTG 5092-5102 describes other times and priorities (an older slicer, inference). The tables can be changed by SINTRAN's operator (RM 11538).
12. **RT programs:** fixed priority unless PRIOR (110B) changes it (RTG 5016). TUN 1845 says they cannot be time sliced, VSX 1931 and 2057 that
    any can be put in **[open]**. @PRIOR on a background program has no lasting effect (RTG 5074).
13. **ND-500:** a queue of its own by priority, with the same slicer on ND-500 CPU time (N5; TUN 1847). A monitor call is carried out by a
    twin program on the ND-100, in the ND-100's queue, at the process's ND-100 priority (LM 5303; TUN 1849), with a limit: above a share of
    ND-100 time over 2 seconds it falls to 20B (LM 5287-5311). The ND-500 priority goes up by one per call at the two lowest levels
    (TUN 1923). SPRIO (507B) fixes the priority, 0 gives it back to the slicer (YAML 507B).
14. **A monitor call is part of the program:** its code is usually run on level 1 (VSX 2289), so a higher program can cut
    in, and its time is the program's (inference).
15. **Who may:** 100B to 103B, 105B to 107B, 110B, 126B, 127B, 130B, 135B to 137B, 507B: user RT and SYSTEM (YAML); 104B, 134B, 151B, 267B: all.
    From an ND-500 program 100B gave error 1013B on lane 2 (probe MC31), though the YAML says "ND-100 and ND-500".

Not found: the NPL or a carved reading of the routines TOEXQ, TOWQU, RTENTRY and the time queue routines. MONEN and STUPR are in the
carved L image (`026-S3IMPIT`, 032000B and 032034B). In `044-S3IDPIT` at TOEXQ's address there is no code to read (text in that view),
so TOEXQ must first be found in the right view.

## 3. What a program can see

| Seen by | What |
|---|---|
| 110B | the old priority it returns; a later 110B shows what the slicer did |
| 27B | STATU bits, PRITY, time words, queue links (ndmonlib M43: not kept today) |
| 114B | CPU time used: grows only while the program runs |
| 11B, 113B around 104B, 267B | when it ran again, A of 267B (0, 1, -1; RTG 5762-5764) |
| 122B, 123B, 124B, 125B, 140B | who gets a device first; a wait in priority order |
| 100B to 103B, 105B, 126B, 127B, 130B, 135B to 137B | whether, when and how often another program ran |
| 121B (WAITF), 36B | file transfers without waiting, and their end |
| shared memory, internal devices, XMSG (hold) | whether two programs ever ran at the same time, and in what order |
| LIST-EXECUTION-QUEUE, LIST-TIME-QUEUE, LIST-RT-PROGRAMS, LIST-RT-DESCRIPTION | the queues themselves |

It cannot see: which host thread or CPU it has, or the number of instructions between two ticks.

## 4. What ndmonlib and sintranx have

| Part | State |
|---|---|
| 104B | in ndmonlib it waits on the program's thread (M52). A retry after being woken early waits for the rest. No RT call wakes it; 0 units clears nothing |
| 30B, 27B | own RT address and some words; STATU, PRITY, queue links and times not kept (M43) |
| 100B | error 1013B for the ND-500 (measured); no ND-100 form |
| 101B to 103B, 105B to 107B, 110B, 121B, 124B, 125B, 126B, 127B, 130B, 134B to 137B, 151B, 152B, 206B, 207B, 267B, 500B to 502B, 507B, 514B | generated stubs. The dispatch never calls a stub (it is "not implemented") |
| 114B | elapsed host time since log-in, not CPU time (its YAML lists that as unverified) |
| 122B, 123B | reserve and release; a wait for a busy device (WaitFlag 0) stops or fails by the rules of its file, there is no waiting queue |
| RT descriptions | BAKnn only, in MonSystem; no RT program without a terminal |
| Waits of calls | `mon_wait.h`: a call can wait on the program's thread, ended by time or by the stop flag |
| Commands PRIOR, RT, ABORT, LIST-... | in the list of 252 commands; none carried out |
| Run libraries | ND-100: a hook after every 5,000 instructions (`nd100_run.h` 84); ND-500: a check every 4,096 (`nd500_run.c` 566), no hook for the host |
| sintranx | 16 programs of each kind on their own threads, all free; kernel calls in order of arrival (`kernel.h`); no priority anywhere |

## 5. The choices and what each costs

### 5.1 How programs are held to the order

| Design | For | Against |
|---|---|---|
| A. Host thread priorities | no code | not an order: hints only, may need administrator rights; can starve desktop and kernel (`plan-rt-services.md` 4). Rejected |
| B. A stop mark each lower program looks at | small | a lower program runs on beside the higher one for up to a slice. Shared memory shows it |
| **C. A CPU token** per real CPU: one for the ND-100, one per ND-500 CPU. Only its holder executes. It is handed over: the new holder starts only after the old one has stopped at its slice end | two programs of one CPU never overlap, the order is SINTRAN's; fits the threads built; unlike B the mistake cannot happen | each slice end reads one shared word; a start waits for the end of the running slice (length to be measured) |
| D. One thread runs all CPUs in turn | exact, no hand-over | undoes the own-thread work; a wait of one program must never block that thread: both run libraries change much |

**Recommended: C.** ndmonlib decides who has the token, sintranx's threads obey. SINTRAN can switch between any two instructions, C at a slice end:
a difference only in how many instructions pass, which nobody sees (section 3). The slice can be made shorter if SCH-speed says so.

### 5.2 Where the code lives

New in ndmonlib, `src/core/mon_sched.c`, no threads, called on the kernel thread only: the RT descriptions' priority, STATU bits and queue links;
execution queue, time queue, device waiting queues; the tick; the slicer; start, stop, wait, anti-jam. One interface to the host: "program n
may run", "program n must stop", "start program n". This keeps every SINTRAN rule in ndmonlib and lets it be tested with a pretended clock.
sintranx: the token, the 20 ms timer, the start and end hooks. The shells (one program at a time) use the same code with a token that is always free.

The other choice, all of it in sintranx, would put SINTRAN rules outside ndmonlib and make a second time queue, which `plan-rt-services.md` refuses.

### 5.3 Details that follow from section 2

- **RTSLI is an entry of the queue**, priority 128, whose work is the NPL's steps written in C (TS 24; N5), not a shorter rule. A program above 128
  delays it, as on the machine. The random addition is the time used AND 17B, as in the source, not a host random number.
- **CPU time** is charged by tick: at each tick the program holding the token gets one. Host time, so a fast host does more work per slice; the 240 ms
  stay 240 ms. Charging by instructions instead would make slices independent of the host but is not what SINTRAN does.
- **A call keeps the token** (point 14 of section 2) until it waits: for input, time, a device, another program. Then 5WAIT is set (or it leaves the queue) and
  the token goes on. A file transfer is a wait too in SINTRAN (VSX 1284); SCH9 first, then calls that transfer pages let go of the token.
- **An ND-500 call** lets the ND-500 token go and enters the ND-100 queue as the twin at the process's ND-100 priority, so a busy ND-100 delays it. The share limit of LM 5309
  is measured (SCH10) before it is built.
- **The kernel thread's queue** then needs no order of its own for programs under the token, as one per CPU is in a call. It matters for free programs, native
  programs and the desktop only: they stay in order of arrival, after the held ones. This answers request 7 of `plan-rt-services.md`; its step V11 falls away.
- **Native programs** have no CPU that can be stopped between instructions. They get an RT description and a priority that is shown, and are free of the token. The help text says so.
- **The desktop, MCP and the kernel thread** are outside. A looping program of priority 200 does hold up all terminals' programs, as in SINTRAN; SYSTEM ends it from the task manager.
- **Terminal commands** are work of BAKnn (inference) and take the ND-100 token at its priority when they compute; they are short.
- **Files** of an ended service are closed (decided, Q3 of `plan-rt-services.md`); devices reserved by an RT program are released at its end (VSX 1642),
  a background program's are kept until log-out (measured, M53).

## 6. Steps

S up to half a day, M one to two days, L three to five (guesses). Each test fails first. Every call also updates both YAML copies.

| # | Step | Where | Size | Proof | Waits for |
|---|---|---|---|---|---|
| S1 | Find and read TOEXQ, TOWQU, FREXQ, RTENTRY, the time queue routines, HOLD, RTWT, PRIOR, ABORT and the L slicer's tables in the carve; note the revision differences against TS | NDInsight | M | bytes and addresses in a carve document | |
| S2 | The queues as pure data in `mon_sched`: insert, remove, choose, equal priorities, 5REP, time queue, interval, pretended clock | ndmonlib | M | unit tests of points 1 to 7, each against a probe's result | S1, SCH1 to SCH4 |
| S3 | RT programs without a terminal: description, name, start address, owner; 151B, 152B; 27B's kept words | ndmonlib | M | 27B and 30B equal the probes | S2 |
| S4 | 110B, 100B (ND-100), 105B, 134B to 137B, 101B to 103B, 126B, 127B, 130B; 104B and 267B woken by an RT call | ndmonlib | L | lane-2 probe outputs, both CPUs; user refusals | S3, SCH1 to SCH6 |
| S5 | CPU time by tick (114B, time words); 121B | ndmonlib | M | a program in HOLD gains nothing; SCH7, SCH9 | S2 |
| S6 | Device waiting queues by priority (122B WaitFlag 0, 124B, 125B), anti-jam | ndmonlib | M | SCH8 | S2 |
| S7 | Slicer: classes, tables, break and escape, ND-500 slicer, 507B | ndmonlib | M | the sequence of priorities of SCH5 with the pretended clock | S1, S5 |
| S8 | Hooks in the run libraries: ask at slice end, stop and go on; a hook after each slice for the ND-500 | nd100x, nd500x | S | ThreadSanitizer; booted lanes unchanged (`plan-many-cpus.md` 6); speed (SCH-speed) | |
| S9 | The token and the tick in sintranx | sintranx | M | two looping programs: at no moment do both run (a counter in shared memory); the higher waits only for the slice end; abort while waiting for the token ends at once | S2, S8, Q1 |
| S10 | ND-500 token and the twin for calls | both | M | SCH10 | S9, Q2 |
| S11 | Commands: PRIOR, RT, ABORT, RTON, RTOFF, SET, ABSET, INTV, HOLD, CONCT, DSCNT, LIST-EXECUTION-QUEUE, LIST-TIME-QUEUE, LIST-RT-PROGRAMS, LIST-RT-DESCRIPTION | ndmonlib | M | text equal to lane 2 | S4 |
| S12 | Services get their PRIORITY; INTERVAL and AT of service records; priority in the task list | sintranx | S | `plan-rt-services.md` V10, V12 (its gate is this token) | S9, S4 |
| S13 | 106B, 107B (connect a program to a device) | ndmonlib | M | SCH6 | S4 |

The boot of ndmonlib work is S2; S8 and S1 can go in parallel with it. RT-LOADER and segments stay where `plan-modern-sintran.md` section 10 has them (last); until then an RT program
is a program file named by a service record.

## 7. Measure on lane 2 first (listed, not run)

ND-100 MAC unless said; run as SYSTEM, or RT where the call needs it. Two terminals exist there (1 and 39, `terminal-numbers-2026-12-02.md`). RT probes need programs loaded with RT-LOADER; whether our tools can
do that on the pack is the first thing SCH1 finds. The names are free as of the check at the commit of this plan.

| Probe | What it settles |
|---|---|
| SCH1 | load two small RT programs; LIST-RT-PROGRAMS and 27B of passive, ready, RTWT, HOLD, RTOFF: STATU bits, PRITY, DTIM words, what 151B and 152B give |
| SCH2 | 110B on itself (0), on another RT program, on BAK01: old value, A, refusals for a normal user, values 0, 255, 256, -1; from the ND-500 too |
| SCH3 | 100B on a passive, running (5REP; asked three times: one more run) and RTWT program; 135B alone; 105B on running, waiting, itself and with 5REP set (the disagreement of section 2 point 7); 134B, 136B, 137B; from the ND-500 each |
| SCH4 | two RT programs of equal priority, then of different ones, each counting in common memory: who runs when, and whether the second starts before the first waits |
| SCH5 | a background program in a loop reads its own priority from 27B with the time, 60 s, alone and against a second terminal's loop: the ladder, the loop at the bottom, the added units; then with a break character and with an escape |
| SCH6 | 101B, 102B, 103B, 126B, 127B, 130B with small values, a past time, 0 and negative; two programs due at one tick; an interval longer and shorter than the run; 104B ended by 100B, by 106B; 104B with 0 units; 267B A; a 101B destroyed by 104B |
| SCH7 | 114B before and after a loop, a HOLD, a wait for a key and a file read; one BAK program against an ended one |
| SCH8 | 122B with WaitFlag 0 by two waiting programs of different priority; the holder's priority (27B) meanwhile, for a ring-2 and a ring-1 device |
| SCH9 | 121B and 36B: a low counter running while a higher program reads a big file with and without waiting |
| SCH10 | ND-500 (PLANC-500): 507B, 110B, 114B; two ND-500 programs in loops; one making 10,000 cheap calls beside an ND-100 loop of higher and lower priority (the twin); LIST-TIME-SLICED-PROGRAMS, the ND-500 monitor's process list |
| SCH11 | `*LIST-TIME-SLICE-PARAMETERS`, `*LIST-TIME-SLICE-CLASS` 0 to 5, `*LIST-TIME-SLICED-PROGRAMS`: the L tables (break limit 40B or 44B), whether an RT program is in the list |
| SCH12 | the texts of PRIOR, LIST-EXECUTION-QUEUE, LIST-TIME-QUEUE and the other commands of S11, with wrong names and parameters |

**SCH-speed** (on the host, not lane 2): time per slice of 5,000 ND-100 and 4,096 ND-500 instructions, the cost of the slice-end look, of a hand-over,
and how long the kernel thread takes for a tick. Measured with the method of `plan-many-cpus.md` 6.

## 8. Risks

- Lane 2 runs the emulated CPUs of nd100x and nd500x on a host, so times there depend on the host; measure orders and priorities, and ticks only against the pack's own clock.
- A wrong break limit or class table changes response times, not answers: the tables are data with their source, taken from SCH11.
- 50 ticks a second are kernel calls. A long kernel call delays them; the missed ticks are caught up as SINTRAN does (VSX 1860).
- The token stops a program with no stop, only at a slice end. A program inside one endless instruction would hold it (inference: none exists).
- nd100x, nd500x and ndmonlib are changed only in their own repositories; sintranx moves its pins. Another session may be changing ndmonlib (M55).

## 9. Questions for the owner

Two. The rest follows from SINTRAN or was decided.

**Q1. Two of your statements meet here: the higher priority always wins, also when the computer has free processors; and every program gets a processor of its own. What should happen when several programs are busy at the same moment?**
1. *(Recommended)* As SINTRAN: only one ND-100 program runs at a time, and one ND-500 program; the others wait their turn by priority, and terminals' programs take turns. A setting can mark single programs (a service record, or a command by SYSTEM) to run outside this order, all the time. Cost: a busy program slows the terminals, and a program that loops at high priority stops them until SYSTEM ends it; a marked program can overlap others, so a program that counts on SINTRAN's order must not be marked.
2. Always one at a time, with no exceptions. Cost: the processors of the computer are not used for more than one of each kind.
3. All run at the same time; priority decides only who gets a device or a monitor call first. Cost: programs can see an order SINTRAN never gives, and a program of low priority runs beside a high one.

**Q2. A real ND-500 system could have one or several ND-500 processors, sharing one queue. How many ND-500 programs should run at the same moment in sintranx?**
1. *(Recommended)* One, as on the SINTRAN system we measure against; a number in the system settings may raise it later. Cost: a compile on one terminal waits behind one on another.
2. Two to four from the start, all taken from the same queue by priority. Cost: nothing we can measure against, as the system we measure on has one ND-500 processor; N5's loop over several processors is the only source.
