# Plan: named reentrant segments (BUGS S50)

Next: NOTIS-DS-NO-D04 now gets through its three 323B calls and stops at MON 200B XMSGFunction
(call 21, P=153431B, all registers 0; before it 262B, 143B twice, 312B, 321B, 30B). XMSG work is a
decision of its own. On this plan: step 4 (the number rule) and step 5 (DELETE-REENTRANT, the RT LOADER).

The owner said "yes, plan and build". The install counts as correct only when DS1D comes from the
same commands the real installer types. Nothing is placed by hand.

## What SINTRAN III does (every fact with its source)

| Fact | Source |
|---|---|
| A reentrant subsystem is a program loaded onto a segment. `@RECOVER` (and `@<name>`) looks in the reentrant table before the `:PROG` files | ND-60.128.5 SINTRAN III Reference Manual, DUMP-PROGRAM-REENTRANT |
| `@DUMP-PROGRAM-REENTRANT <subsystem>,<program file>[,<segment name>]`: loads a `:PROG` onto a segment with the RT LOADER, adds the subsystem to the table, sets the protect flag `ree-sub`; SYSTEM only | same manual |
| `@LOAD-REENTRANT-SEGMENT <file name>,<segment name>`: builds a reentrant segment from a `:PROG`; SYSTEM only | same manual |
| `@DELETE-REENTRANT <name>` clears the segment and the table entry; `@LIST-REENTRANT [<subsystem>]` lists the table; `@DUMP-REENTRANT` does the same from a `:BPUN` | same manual |
| NOTIS-DS D04 is installed by the XCOM macro `DS-INSTALL-D:XCOM`, started by `INSTALL-DS-D:PROG` from the first floppy. It needs 634 segment-file pages, plus 180 + 300 for the DS and backup segments on the ND-100. Default users NOTIS and NOTIS-DS. The database is ISAM files the installer makes | NDInsight `Installation/Software/NOTIS-FAMILY-INSTALL-GUIDE.md` section 5.3; the macro text (`NEEDSEG==634`, `NEEDDSSEG==180`, `NEEDBSSEG==300`) |
| The installer writes `DS-LOAD-<ver>:MODE` holding `@LOAD-REENTRANT-SEGMENT (<user>)DS-SEG1-<ver> DS1D`, `... DS-SEG2-<ver> DS2D`, `@DUMP-PROGRAM-REENTRANT NOTIS-DS (<user>)NOTIS-DS-<lang>-<ver> DSD`; before that `@DELETE-REENTRANT NOTIS-DS` and in `@RT-LOADER` `CLEAR-SEGMENT` / `DELETE-SEGMENT-NAME` for DS1D, DS2D, DSD | `DS-INSTALL-D:XCOM` lines 2935-2975 (floppy 210691D04-XX-01D) |
| The same pattern in the WP installer (`@DELETE-REENTRANT`, `RT-LOADER CLEAR-SEGMENT`, `DELETE-SEGMENT-NAME`, `@DUMP-PROGRAM-REENTRANT`, `@LOAD-REENTRANT-SEGMENT`); these change the segment table on a running SINTRAN and cannot be done from outside with ndtool | install guide section 4.2 (near line 218) and 6.1 |
| As SYSTEM on lane 2 the three commands print nothing; the segments became 132B, 133B, 134B; LIST-REENTRANT then has `0B 1B 134B NOTIS-DS`; LIST-FREE-SEGMENTS lost 132B-134B but still has 32B-34B | nd-lang `docs/measurements/reentrant-segments-2026-12-04.md` section 2 |
| The names are on the disc: `ndtool --segments` shows DS1D/DS2D/DSD after the run, and 322B found them after a new boot | same, sections 2 and 3 |
| 322B on the ND-100: a name a segment has gives the skip return with the number in A, D T X as loaded; matched exactly (`ds1d`, `S3CP ` not found); a name no segment has gives P+1, A 177777B | same, section 3; `moncall-322b-2026-12-04.md` |
| NOTIS-DS-NO-D04 loads A=3 D=23447 X=2 and calls 322B for DS1D, then prints `NO SUCH SEGMENT NAME` on P+1 | sintranx BUGS S45, S50; `measurements-programs-ped-led-s3config.md` |
| A segment the commands made: LOGAD 000100B (page table 1, page 0), FLAG 000121B, SGSTA 160000B, for DS1D, DS2D and DSD alike (and BACKUP-SYSTEM-I 130B) | lane 2, `ndtool --segments -v`; nd-lang `docs/measurements/reentrant-segments-2026-12-04.md` section 4 |
| A segment's pages: Bank 1 from page 0; a two-bank :PROG's Bank 2 from page 100B (Bank 2's virtual 0 there; DSD page 100B all 0) | same, section 4 (`ndtool --export-segment`) |
| The words after a bank's end up to its page end: the bank goes through a 140000B-word (48-page) buffer, each piece from buffer word 0, whole pages written; the rest of the page is what the buffer held. DS1D's 1011 = its words 140000B earlier; DS2D's 330 = DS1D's words at the same addresses; DSD Bank 1's 319 = 140000B earlier; DSD Bank 2's 78 = Bank 1's at (virtual - 2000B). The buffer's place in the RT LOADER is not carved; what it holds before the first load after a start is not known | same, section 4 |
| 323B copies no page. SPLRE takes the background pages inside the areas off the background segment (2REMP) and stores the segment in RSEGM | NDInsight `SINTRAN/NPL-SOURCE/NPL/RP-P2-SEGADM.NPL` SPLRE 071066B (071376B, 071512B) |
| The call's page p is logical page p+100B: LOGPA = page table << 6 \| page, PIT entry at 174000B + 2*LOGPA. So area 2 at page 100B is page table 2 page 0, where a two-bank segment has its Bank 2 | SPLRE 071276B, 071337B; `IP-P2-SEGADM.NPL` STPAGE 035505B |
| The page-table bits: STRSEG enters the reentrant segment with REPT (140507B, ND-110): protect word AND 073777B (write permit and page used cleared) + the physical page. The protect word of a segment page is its SGSTA. For these segments: 060000B, read and run, no write | `IP-P2-SEGADM.NPL` STRSEG 035352B, 036466B; REPT in the RASK listing REPK2 10644-10704, as nd100x `cpu_instr.c` nd110_enter_page_table has it |
| Only the area pages show the segment: DS1D over pages 60B-67B, word 140000B read DS1D's word (144151B); page 54B (a DS1D page outside the area) kept the program's word; the program's code page stayed | lane 2, nd-lang probe MONSO2; measurement section 5 |
| Back to SegmentNo 0: the area pages come back from the program's swap copy, written by the 323B with SegmentNo 0 and RSEGM 0 (WSEGX); words written after that copy are gone (222 became 111) | same; SPLRE 071134B |
| NOTIS-DS-NO-D04 calls 323B (0, 0, 100B, 101B, 55B, flag 1) first, then (132B, 0, 70B, 100B, 0) after 322B DS1D, then 0 again after working in DS1D | sintranx MON-LOG of the run, calls 2, 6, 13 |

## Steps

4. The number rule (M64): why 32B-34B were passed over. Read the RT LOADER's choice in the S3RTL carve,
   or measure on a pack with another free list.
5. `@DELETE-REENTRANT`, and the RT LOADER commands the installer uses: CLEAR-SEGMENT,
   DELETE-SEGMENT-NAME, LIST-FREE-SEGMENTS (measured output above), NEW-SEGMENT,
   NEW-BACKGROUND-SEGMENT, READ-PROGFILE, READ-BINARY, SET-PAGE-TABLE, DECLARE-PROGRAM,
   CHANGE-RT-DESCRIPTION, DELETE-PROGRAM, END-LOAD, EXIT. Each measured on lane 2 before it is copied.
6. Running the installer itself (`INSTALL-DS-D:PROG` with `DS-INSTALL-D:XCOM`). What the macro needs:
   - the XCOM language: `^IF`, `^IFNOT`, `^IFDEF`, `^IFNOTDEF`, `^GOTO`, labels, `^CALL` / `^RETURN`,
     `^TYPE`, `^ASK`, `^WRITE`, `^OPENR`, `^OPENW`, `^READ`, `^CLOSE`, `^ENTER`, `^ABORT`, variables with
     `:==` and `=`, `<...>` expansion, `_FIND`, `_FILEERROR`, `^@<command>` (a SINTRAN command run
     from the macro, its output caught);
   - termination handling: `@LIST-TERMINATION-HANDLING,b,<file>` and
     `@DEFINE-TERMINATION-HANDLING,b,(SYSTEM)DS-XCOM:PROG ?/CONT` (macro lines 393-411), and the
     ENABLE-/DISABLE-TERMINATION-HANDLING and NEXT-TERMINATION-COMMAND commands the owner named;
   - the SINTRAN commands it gives: CREATE-USER, GIVE-USER-SPACE, CREATE-FILE, DELETE-FILE,
     DELETE-USER-FILE, SET-FILE-ACCESS, SET-FRIEND-ACCESS, CREATE-FRIEND, COPY-FILE, RENAME-FILE,
     ENTER-DIRECTORY, RELEASE-DIRECTORY, LIST-DIRECTORIES(-ENTERED), DIRECTORY-STATISTICS,
     USER-STATISTICS, LIST-USERS, SET-TEMPORARY-FILE, CLEAR-DEFAULT-DIRECTORY, SET-ERROR-DEVICE,
     MODE, SCHEDULE, RT-LOADER, ND-500-MONITOR (only for an ND-500 install), DELETE-REENTRANT;
   - the floppy as a directory (`ENTER-DIRECTORY ...,FLOPPY-DISC-1,0`).
   Each is a step of its own, measured first. The macro checks segment-file space through RT-LOADER
   output (`FREE PAGES ON SEGMENT FILE:`, macro line 1101), so that text has to be measured too.
7. The ND-500 form of 322B (`CALLG GetSegmentNo, 1, SegmentName`; W1), when an ND-500 program needs it.
