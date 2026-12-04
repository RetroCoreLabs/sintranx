# Plan: named reentrant segments (BUGS S50)

Next: read in SPLRE (RP-P2-SEGADM.NPL, 071066B) whether 323B maps the segment's pages into the program's
page table or copies them, and which page-table bits it sets; then build step 3 on that.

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

## Steps

1. DONE in ndmonlib bbe8270 (tests first; BUGS M63, M64): MonSystem keeps the named segments and the
   reentrant table, in `SEGMENTS.JSON` in the SINTRAN root, so they are there after a restart as on the
   real disc. LOAD-REENTRANT-SEGMENT, DUMP-PROGRAM-REENTRANT and LIST-REENTRANT as SYSTEM work as
   measured. 322B finds the names. Every form not measured stops by name.
2. Run the commands in sintranx as SYSTEM, then NOTIS-DS-NO-D04: it should get past 322B (DS1D 132B).
   Then see which call stops it next.
3. A segment's pages. The commands only record the name and the file. A program that uses the number
   (212B ReentrantSegment, 341B SegmentFunction, 337B ChangeSegment, 132B/133B) needs the segment's
   code in the ND-100 address space. Measure first: the page layout the RT LOADER gives a `:PROG`
   (ndtool `--export-segment DS1D` on the lane-2 pack of section 2 gives the real pages to compare with),
   then load it in nd100x the same way.
   Measured 2026-12-04 (lane 2, the three installer commands as SYSTEM on a fresh ND5000.IMG, then
   `ndtool --export-segment`; sintranx run with the monitor-call log):
   - DS1D 132B: 56 pages at logical base 0; its first 56333 words are the `:PROG` Bank 1 words
     (file offset 512 on) with no difference. The 1011 words after the file's last word, up to the
     page end, are NOT the file's next words (1004 of them not 0): what they are is not known.
   - DS2D 133B: 42 pages, the same (42678 file words equal, 330 words after them not the file).
   - DSD 134B (the DUMP-PROGRAM-REENTRANT one, a 2-bank `:PROG`): pages 0-77B hold Bank 1 (65217
     words equal; 319 after them differ), then pages 100B on hold Bank 2 as virtual 0 on: page 100B
     is all 0 and Bank 2 virtual 2000B..133661B is equal word for word. So one segment holds both
     banks, Bank 2 from segment page 100B.
   - NOTIS-DS-NO-D04 in sintranx, after 322B found DS1D (A=132B): 323B with the list at A=3, words
     20B-24B = 132B, 0, 70B, 100B, 0: DS1D over pages 0-67B (its own 56 pages), area 2 at page 100B
     with 0 pages. The instruction after the MON (000304B) is the same in DSD and DS1D (words
     270B-317B equal; only 371 of the 28672 words in pages 0-67B are), so the program goes on in
     DS1D's code. It stops there today: "323B SegmentOverlay: reentrant segment 132; the shells
     load no reentrant segment (BUGS.md M45)", P=000303.
   Not known, so not built: whether SINTRAN maps the segment's own pages (shared, which page-table
   bits) or copies them; which segment page area 2 starts at; what the words past the file end are.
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
