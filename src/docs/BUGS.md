# sintranx defects and unmeasured behaviour

Each entry names what is not yet as real SINTRAN III does it, and how it gets settled. Lane 2
is real SINTRAN III running on nd100x.

## S133 - A bare ND-500 domain name: the fall-back to SYSTEM's DESCRIPTION-FILE and to a :DOM is not measured - OPEN

What sintranx does: src/subsys/nd500/nd500_domain.c stages a bare `ND <name>` from a standard domain of that name,
else from the entry of that name in the user's own DESCRIPTION-FILE:DESC, else in SYSTEM's, else from a :DOM of the
name (own, then SYSTEM's).

Measured (MON lane low boot 385, new-planc row MLA-NDLOOK, SINTRAN III VSX/500 L on nd100x, pack NLL.IMG, WSL
~/mlow-keep/b385-transcript.txt): as SYSTEM, `ND LINKAGE-LOAD-H02` (an entry of DOMAIN-USER's DESCRIPTION-FILE
only) gave NO SUCH DOMAIN, while `ND (DOMAIN-USER)LINKAGE-LOAD-H02` and `ND LINKAGE-LOADER` (the standard domain)
started the linker; as DOMAIN-USER all three started it. So a bare name is not looked for in another user's
DESCRIPTION-FILE, which sintranx already keeps to. sintranx m26 starting LINKAGE-LOAD-H02 as SYSTEM came from a
LINKAGE-LOAD-H02:DOM in its root (its MON log: 50B #28 opened that :DOM with the skip, file 101B), not from the rule.

Not measured: whether a user who is not SYSTEM falls back to SYSTEM's DESCRIPTION-FILE, and to a SYSTEM :DOM. Row
new-planc MLB-NDFALL (DOMAIN-USER types ND LED-B03, only in SYSTEM's DESCRIPTION-FILE; ND CPU-STAT, only a SYSTEM
:DOM; ND CONVERT-DOM-A03, its own :DOM) is queued as MON lane low boot 445. Until it lands the fall-back stays as
it is. The named form with a user who has no DESCRIPTION-FILE is S125.

## S132 - Keys never reach the TD720 cross-hair, so NOTIS-DRAW gets no cursor position - OPEN

NOTIS-DRAW B04 (Draw, Lines) sends US ESC SUB (1F 1B 1A) to put up the TD720 cross-hair, then prints `Sorry!
The cursor position was not found` (NOTIS lane, run sdr2 on m19, `~/notis-lane/sx/sdr2/transcript.bin` in WSL).
The cross-hair is in the terminal library (RetroTermWeb `c/src/td720.c`; `rt_td720_start_cross` turns it on).
Keys move or end it only through `rt_term_crosshair_key` (`c/src/term.c`): while it is up it takes the key,
and when the cross ends it sends the report through the terminal's send callback. No file in sintranx outside
`src/external` calls `rt_term_crosshair`, `rt_term_crosshair_key` or `rt_term_crosshair_to` (checked by search,
2026-12-26). `sx_console_put_key` and `sx_console_tdv_key` (app/console.c) queue every key for the program and
never ask whether the cross-hair is up. So neither the window keyboard nor the MCP send tool can move or end the
cross, and the program never gets a position. Also: `src/tek/tek_gin.c` (library sxtek) is linked only into
the unit tests, not into the app.

**Next:** a test that fails first: feed US ESC SUB, put a key, and expect the report on the program's input,
not the key itself. Then route keys through `rt_term_crosshair_key` in the console's key path while the
cross-hair is up. What the real TD720 sends for each key is taken from td720.c, whose comments cite the ROM.
Checking that against a real terminal is a separate step, not done yet.

**Waits on a decision (2026-12-26):** the rule that turns a TDV key into a cross-hair code (the four arrows by
keyboard position C48, A48, B49, B47 to B1H-B4H; a typing key of one byte below 7FH is the pick; any other key
neither moves nor picks; the same key again within 100 ms makes the step grow) is static code in RetroTerm's
own app (RetroTermWeb `c/apps/common/session.c`, `cross_code` and `cross_key`), not in its library. Copying it
into sintranx would keep the same logic in two repositories. The chosen way is one library function in
RetroTermWeb that both use, which is work for RetroTermWeb's owner. No RetroTermWeb session could be asked, so it
is a question for Ronny, and this entry stays open until it is answered.

## S131 - Every NUL a program writes with 2B is dropped; only plain NULs at the console were measured - OPEN

`run/run.c` `io_write_char()` drops every byte whose low 8 bits are 0 before it reaches the window. The
measurement behind it (PLAN H20, round 3, 2026-12-11): on lane 2 SIMPLE-MAIN gave MON 2B with A 0 before each
of the 20 letters of `NO SUCH SEGMENT NAME`. The console card got the 20 letters and no byte 0 (nd100x
ND100X_INPUT_TRACE). That run was on the console, the terminal of the console card. Its terminal type is not in
the record, so whether it was type 93 is not known. Only A 0 was measured, not 200B (NUL with the parity bit).
Test: run/nd100_nul_not_written.

**That measurement does not hold (2027-01-02).** nd100x's terminal card threw every 0 away before it traced it,
so the trace could not show one. Measured again with a breakpoint on each write of 0 to a terminal's data
register, SINTRAN III VSX/500 M: `COPY TERMINAL (SYSTEM)ECHOPL:PROG` writes 271 zeros to register 305 in a few
seconds, from SINTRAN's terminal driver (P 056537B, level 10, A = 0). So SINTRAN sends a 0 on. nd100x 17f987b
lets them through (nd100x fault list T2). Not measured again: the NULs of SIMPLE-MAIN through MON 2B. To do here:
take the drop out of `io_write_char()`, with a test that fails first, and look at run/nd100_nul_not_written,
which checks for the drop.

**The case not covered:** NULs that are data, not padding. On a TDV 2200 (type 93) the cursor command DLE (20B)
takes the row and the column as the next two bytes, and 0 is the first row or column. (NO-GA)BREAKOUT (md5
e5c25d7809e6f5a006b3298d584e498f), after `SET-TERMINAL-TYPE ,93`, writes 031 020 000 000 020 002 040 040 020 002
000 and then its question (the documentation lane, m19, read from the 2B calls of the MON log). With the NULs
dropped, the last DLE takes 002 and 'D' as row and column. The question is drawn from row 2, column 68, with the
'D' lost, where row 2, column 0 is expected. Why nothing is drawn after `NEED` is not explained.

**Next:** lane 2 boot 173 (MON lane low, `~/mlow-keep/b173-session.log` in WSL) keeps the bytes real SINTRAN sends
for BREAKOUT on type 93. If the NULs after a DLE reach the terminal there, the rule is too wide: change it, with a
test that fails first. If they do not, BREAKOUT draws the same way on real SINTRAN, and the rule stays.

## S130 - connect_to_commands_app fails under load: the local character arrives where 267B's timed read is not measured - OPEN

On 2026-12-26 the Release ctest of sintranx (nd100x fe1d6be, ndmonlib 4a34b1c, on top of 0e2e78b) failed
connect_to_commands_app once, while two nd500x builds ran on the same machine. The same binary passed the test in
Debug, and three times more when it was run alone. In the failed run, CT6 (one local character, typed as NUL while
connected to LANE2) stopped by name:

```
[STOP] 267B TimeOut: No Wait is on for the own terminal and a byte read or an
[STOP] earlier 267B has come after the 1B that found no byte, not the measured
[STOP] early end and byte read; whether a typed byte still ends the call is not
[STOP] measured
[STOP] at P=130676: A=004062 D=000053 T=060000 X=004065 B=004251 L=005155
```

The five later checks (CT16, CT5, CT2) failed because the connection program had already stopped.

**Cause, as far as it is known:** the test types the NUL once the screen has been quiet for 1 s
(tests/test_connect_to_commands_app.py step()), not at a set point in the program. Under load the byte arrives while
COS-CONN-TO-E02 is in the 1B/267B sequence that the stop names, and what real SINTRAN does there is not measured.

**Next:** a lane-2 run that types the local character during COS-CONN-TO-E02's 267B wait, and its answer built into
ndmonlib's 267B. Making the test type at a different moment would hide the gap, so that is not the fix.

## S129 - ENTER-DIRECTORY with an empty first parameter refused once with ILLEGAL CHARACTER IN PARAMETER: cause not found - OPEN

On 2026-12-25 (nd-lang ND-500 lane, FORTRAN-500 install rerun), sintranx m16 (`sintranx` md5
d0d845cab1d8f8aefdb99183977652f9: sintranx 7f6f6d1, nd100x af35eb6, nd500x 4f6af89, ndmonlib bebb215),
started with `--root <a copy of the test root> --user SYSTEM --mcp-port 5963 --mon-log`. The floppy
210190K02-XX-01D (archive image ND-disk-00093, md5 7cde7e416ca1ec59c9698dc06896d4a0) was mounted on
FLOPPY-DISC-1 unit 0 over MCP (`disc_mount`) about 15 seconds after the start, and then the first line typed
on terminal 1 was:

```
ENTER-DIRECTORY,,FLOPPY-DISC-1,0
```

It answered `ILLEGAL CHARACTER IN PARAMETER` and `@`, and the floppy was not entered (the installer line after
it gave AMBIGUOUS FILE NAME). Real SINTRAN III takes the same line: lane 2 boot 99 (nd-lang
`~/mlow-keep/b99-transcript.txt` lines 58-66) gave `@`, and LIST-DIRECTORIES-ENTERED then listed the floppy at
DIR INDEX 40.

**Retries, all passed:** the same line on the same root and floppy, typed the same way, four more times: m14
once and m16 once without `--mon-log` (both followed by LIST-DIRECTORIES-ENTERED, floppy at DIR INDEX 40), and
m16 twice with `--mon-log` (`@`). The failed run's console output (WSL `~/n500-lane/m14-f6/sx7.log`, kept in
`~/n500-lane/m16-keep/sx7.log`) holds only the start lines, and the run's MON-LOG folder got no file for this line,
so no log records how the line was read.

**Not known:** what made the one run read a character as illegal: the moment of the mount against the
typing, the terminal's input at the first line after log-in, or something else. **Next:** a test that mounts the
floppy and types this line at once after the start, many times, printing the characters the command line reader
received when it refuses.

## S128 - SINTRAN's :PROG warning 307B (2-bank file, 1-bank segment) never happens: not modelled - OPEN

SINTRAN III L07's resident code (NDInsight tools/sintran-segment-carver/versions/L-VSX-500/resident/
SINTRAN-DATA_commoncode.dis, read here): 013712 `LDX I 100` (pool 014012 = 145571), 013713 `LDT I 100`
(pool 014013 = 004320), 013714 `LDDTX 2`, 013715 `LDT 104` (pool 014021 = 000200), 013716 `SKP IF DD UEQ ST`;
when the word read equals 200B, 013720 `LDA 102` (pool 014022 = 000307) and 013721 `MON 64` print error 307B,
then 013722 jumps to 013742. The text is in ND-30.003.007 (SINTRAN III System Supervisor, NDInsight
Operations/SINTRAN, error table line 14247): 199 (307B) "Warning; 2-bank prog. file, but segment is only
1-bank"; its comment 27 says the warning can be ignored, that SINTRAN found an old format in a :PROG file when
starting the ND-100 program, and that reloading the program removes it. sintranx gives every :PROG page tables
1 and 2 (nd100x src/ndmon/nd100_run.c, machine_prog_map_two_bank), so this test is never made and 307B never
printed. NOT VALIDATED: which structure 145571B and 004320 point at and which field `LDDTX 2` reads (the
application lane's reading: the program's segment; comment 27's: the :PROG file's format); that 013742 goes on
as a 1-bank start. Carved since (silent lane, NDInsight tools/sintran-segment-carver/versions/L-VSX-500/re/
command-processor/PROG-LOADER-2BANK-WARNING.md, c94f58ba; its readings, not checked here): the word is SEGLE,
the segment's length in pages; OPPSTART never writes a background segment's SEGLE, so it comes from the
generated segment table. Checked here: NDInsight SINTRAN/NPL-SOURCE/NPL/0.SIN-GEN.NPL lines 346-347 hold
`FLBPA=100 % FIRST LOGICAL PAGE IN BACKGROUND SEGMENT` and `LOADR=200 % LENGTH OF BACKGROUND SEGMENT`. So on a
default-generated system every background segment may be 200B long and every 2-bank :PROG get 307B; NOT
VALIDATED: that this source is L07's, and why 200B means 1-bank. Not built: the lane-2 SEGLE of the
background segment is still to be read.
Settled by: the carve of the structure, then a lane-2 :PROG that gets 307B, then a test first.

## S127 - a program stopped by name leaves its files open until log-out, so a half-written last word is lost - OPEN (question)

The application lane (2026-12-24): DMAC's BRF on sintranx is 1642 bytes, lane 2's is 1643. DMAC stopped by name at
133B, and the last odd byte of a half-filled word was never written (the application lane's reading; not checked
here).
What the code does (read 2026-12-24, ndmonlib b7f89b2, nd100x 5ecfd98):
- a normal end (0B, mon_end_program), an ERROR 24 (mon_nd100_error24) and a user break in a monitor call
  (mon_end_program_user_break) all close the program's files, the scratch file not (mon_file_table_close_all_but_scratch);
- a stop by name (ND100_RUN_MON_STOP, nd100x nd100_run.c run_finish) runs only run_program_end, that is
  mon_nd100_program_end then mon_terminal_program_end: the terminal strategies and the time queue, no file close;
- the files are closed later by CLOSE-FILE -1/-2, at log-out (ndmonlib mon_file_table.c release_session), or at
  the next program's normal end on the terminal: close_all_files closes every file whose open_gen is at least the
  session's file_generation, and a stopped program's files carry the same generation (read, not run).
Why this is a question and not a fix: a stop by name is not a SINTRAN III ending (SINTRAN never stops a program
that way); it is the emulator saying a part is not built. Whether its files should then be closed as at a normal
end (so the output on disc is what the program wrote up to the stop) or left open (so nothing looks finished) has
no lane-2 answer. The real repair for DMAC is building 133B. A test is written once the answer is known; a test
now would pin a choice nobody has made.
Asked as Question 71 on the plan page (new-planc docs/measurements/test-system-layout-2026-12-13.md).
Settled by: a ruling (close at a stop as at an end, or keep as it is), then a run test that opens a file, writes an
odd number of bytes, and stops by name.

## S126 - RT-LOADER's DUMP-SEGFILE-BITMAP is not built, so the NOTIS DS batch job ends early - OPEN

The NOTIS DS install's batch job types DUMP-SEGFILE-BITMAP in RT-LOADER; on sintranx (~/m5-sxpin) the job ends
there, before its "Segment files OK!" (the NOTIS lane, 2026-12-24; read by that lane). RT-LOADER here is
ndmonlib's loader (mon_rt_loader.c), which knows the command's name but does not carry it out.
What the command does, from the manual (ND-60.051.08 SINTRAN III Real Time Loader, page 32, not measured): it
asks SEGMENT FILE NO.: and OUTPUT FILE:, then prints the segment file's page bit map as rows of eight octal
words, each row led by its word offset in octal (0, 200, 400 ...), one bit per page, 1 used and 0 free; then
NUMBER OF PAGES IN SEGMENT FILE:, FREE PAGES ON SEGMENT FILE: and NUMBER OF CONTINUOUS FREE PAGES:. With no
segment file number it dumps all four segment files.
Lane 2's screens, all three forms (NOTIS lane, run l2/nrg3, 2026-12-24, read by that lane): WSL ~/notis-lane/l2/nrg3-rtl-screen.txt (md5 ac4ff00933ef8707a5780ad87c814d77). With no number the dump covers
files 0-2 and ends SEGMENT FILE NO.   3 NOT DEFINED; with a number the header line is left out; output to a
file prints nothing on the screen. The files it wrote are kept byte for byte in new-planc
docs/measurements/notis-lane-calls-2026-12-24/ (e16a97e63, read by the NOTIS lane): rtl-bitmap-file-0.SYMB
(5134 bytes, md5 8e084ccf9f4266c93bebdd30c2d3a7a6; CR LF CR LF, then the rows, no header) and
rtl-bitmap-file-all.SYMB (6240 bytes, md5 def55336a0d0c434c0a9935358310077; CR LF, then SEGMENT FILE NO:  0 ...).
Waits on Question 70 on the plan page (new-planc docs/measurements/test-system-layout-2026-12-13.md): what
sintranx should print, since it keeps no segment-file records of its own; ndmonlib M220 stops by name until it
is answered.
NOT VALIDATED: which segment files the test root's system has, and where
RT-LOADER reads the bit map from (RT-LOADER's own source is not in NDInsight's NPL tree; not carved).
Settled by: the NOTIS lane's capture of lane 2's output at the start of its RG boot, then the command built where
the loader lives (ndmonlib), from the pages the test root's segment files really use, test first.
The build is ndmonlib's: BUGS M220 (ndmonlib 761297a) holds it, with the instruction lane's RT-LOADER carve and a
lane-2 run read back byte for byte as what it needs; until then the loader stops by name ("RT-LOADER: the
command DUMP-SEGFILE-BITMAP is not built").
Carved since (the instruction lane, new-planc `docs/measurements/nd100-instruction-diffs-2026-12-23.md` section 22,
not run): the handler is DUBIC 053010B in S3RTL and makes no MON call; it prints the loader's own map, built at the
loader's start from the page counts of segment files 0-3 (read at its file opens, MON 76B) and the segment table,
which marks the used pages; each word is bit-mirrored. Padding, the output file and some characters are still
open; the lane-2 run settles them.

## S125 - An ND-500 domain started by its file name with a directory: the fall-back when that user has no DESCRIPTION-FILE - OPEN

`ND (ADA-COMMON)ADA-COMPILER-A00` on sintranx stops: "N500M (60B) function 10B: the domain
(PACK-ONE:ADA-COMMON)ADA-COMPILER-A00 could not be placed: (PACK-ONE:ADA-COMMON)ADA-COMPILER-A00: there is no
(PACK-ONE..." (the text cut at 60 characters by ndmonlib, mon_60B_N500M.c). `place_domain` (subsys/nd500/
nd500_domain.c) takes a name with a directory as a file name and looks only for `<name>:DOM`. On lane 2 the same
line starts the Ada compiler (banner "- ND - ADA COMPILER - Version: A00", the "ADA :" prompt), though the files are
only the pair ADA-COMPILER-A00:PSEG and :DSEG (the application lane, 2026-12-24, ADA-A00.IMG as ADA-TEST, WSL
`~/app-keep/adal`, `~/app-keep/adad`; read by that lane, not re-checked here).
Lane 2's 60B calls of that start, from memory dumps at each call: 55B (start-place), 6B twice with the bare name
"(PACK-ONE:ADA-COMMON)ADA-COMPILER-A00" (no type), then 56B with P 004000 037551 (the P ndmonlib gives the
standard domain ADA). Between them SINTRAN's own 50B opens the name with type PSEG (skip, A=102B); a second 50B
follows. Measured since (the application lane, dumps `~/app-keep/adad/dump-50-1.bin`, `dump-50-2.bin`): the 50B after the
first 6B opens the name with type PSEG, the one after the second 6B with type DSEG, so the first 6B places the
:PSEG and the second the :DSEG; each open is followed only by a 43B close, no guest read. The two 6B blocks
differ only in one word (000560 and 177777), meaning NOT VALIDATED. Still NOT VALIDATED: what SINTRAN uses to place the pair when no standard-domain record gives P and THA (THA is the trap
handler address; NDInsight's format notes carve it from the description file, word 23B, not from the :PSEG).
Carved by the ND-500 lane (not run): 6B is ISEGLOAD (5P-P2-MON60.NPL line 1350, 031625B), which copies only the
name; the place is SGLOA (142637B in 030-S3SM5, worker PLACE 143111B), which opens a file (helper 100732B, its MON
50 at 100735B) and closes it (143517B) with no read between, then fills the physical-segment tables.
Measured since (the ND-500 lane, new-planc `docs/measurements/nd500-registers-2026-12-23.md` section 31e): SGLOA
stops twice on lane 2 (:PSEG, then :DSEG), level 1; its request block (,B -11 = 165777B) is the same at both stops
but word 52B (0, then 7); words 43B-44B 004000 000000, 47B 33B, 51B 0, 54B 0. Nothing in it gives P or THA for the
pair. Carved since (section 31f, the L07 listing, not run): word 52B indexes GETLS (075532B), a 14-entry jump
table, so it picks the segment kind; words 43B-44B are a 32-bit byte address, shifted into a 1K-word page number;
word 47B goes to PLACE (143111B) in T (measured since: in A); word 54B counts shared parts; word 45B is read by no code there. NOT
VALIDATED: what GETLS's kinds are, what PLACE does with 47B, and where P 004000 037551 comes from.
Measured since on lane 2 (ND-500 lane, section 31g, new-planc f2a677d4e; read by that lane): during ND
(ADA-COMMON)ADA-COMPILER-A00, which started normally, the stops came SGLOA, GETLS entry 0, PLACE, SGLOA, GETLS
entry 7, PLACE, all on level 1, PCR 025606B. At PLACE (143111B): A 33B, T 0, D 0, X 0 for the first place
(:PSEG), and A 33B, T 0, D 0, X 140000B for the second (:DSEG). So word 47B (33B for both) reaches PLACE in A,
not T as the carve said. GETLS gives 0 for kind 0 and 140000B for kind 7. The only differences SINTRAN acts on
between the two places are word 52B (0/7) and GETLS's result (0/140000B).
Read since (ND-500 lane, section 31h, new-planc 3a4e30f84; not checked here): GETLS's result comes from a table
at 040017B+kind in 030-S3SM5 (L07 listing). By the ND-500 Reference Manual ND-05.009.4 p.45, figure 9, a data
capability has bit 15 write permitted, bit 14 parameter access, bit 13 shared, bits 0-12 the physical segment, so
the :DSEG gets writable data with parameter access and the :PSEG a plain program segment. P 004000 037551 is the
STADR of the entry ADA-COMPILER-A00 in (ADA-COMMON)DESCRIPTION-FILE:DESC on ADA-A00.IMG (md5
5458e6cbaf2a2580a7afb261edfb5d10, entry at byte 312); the same entry has THA 0x0804224E and PSEG and DSEG use 2.
NOT VALIDATED: that PLACE ORs GETLS's result into the capability it writes; that SINTRAN reads the entry from that
description file on the long-name start (a lane-2 run is queued by the ND-500 lane); the ND-500 block at 000350.
Measured since on lane 2 (ND-500 lane, new-planc `docs/measurements/nd500-registers-2026-12-23.md` sections 31t and
31u, commit d12b2d596; read by that lane, the page read here): on `ND (ADA-COMMON)ADA-COMPILER-A00` ND-500-MON-J's
first 50B opens `(ADA-COMMON)ADA-COMPILER-A00:DOM` and gets the error return with 56B; its second 50B opens
`(ADA-COMMON)DESCRIPTION-FILE:DESC`, the description file of the user the name gives, and gets file number 101B,
from which it reads the ADA-COMPILER-A00 entry. sintranx's `stage()` (subsys/nd500/nd500_domain.c) looks only for
the :DOM and never falls back to that DESCRIPTION-FILE. The ND-500 lane's sintranx run (m8, section 31t) wrote an
empty MON log, so whether ND-500-MON-J's own two 50B opens run on sintranx before its 60B is NOT VALIDATED.
Measured again on lane 2 (MON lane low, boot 22, new-planc `docs/measurements/nd500-s125-domain-place-2026-12-25.md`
section 7a, dump at the second 50B): `ND (DOMAIN-USER)FORTRAN-500-K02` opens `(DOMAIN-USER)FORTRAN-500-K02:DOM` (56B),
then `(DOMAIN-USER)DESCRIPTION-FILE:DESC` (works), and the compiler starts.
Built (test first, test_run.c nd500_domain_file_form_desc failed 4 checks before): with no :DOM, `stage()` now
places the entry of that name from the named user's DESCRIPTION-FILE (`stage_named_desc`). Boot 27 (section 7b):
with both the :DOM and the entry, the :DOM runs; the test checks that too.
Still open, and stopped by name: a named user with no DESCRIPTION-FILE. Measured in boot 30 (section 7c, WSL
`~/mlow-keep/b30-transcript.txt` lines 85-109, read here): there is no fall-back to SYSTEM's; `ND (UTILITY)FORTRAN-500-K02`
prints CR LF, `DESCRIPTION FILE ERROR: (UTILITY)DESCRIPTION-FILE`, CR LF, `NO SUCH FILE NAME`, CR LF, and goes back to
@, no file left open. Not built because ndmonlib's place hook (mon_60B_N500M.c, 10B) answers only placed or failed,
and a failure is a stop by name: printing SINTRAN's text and ending the command needs a third answer in that
interface, which is a question for the owner. NOT VALIDATED: whether a typed pack (PACK-ONE:UTILITY) shows in the
message.
Settled by: the owner's answer on the hook, then a test first in ndmonlib and here.

## S124 - SINTRAN's own start-up enters of SYSTEM and RT are not made - OPEN

On lane 2 (the silent lane, 2026-12-24, WSL `~/silent-lane/pc6.hits`, nd-lang
`docs/measurements/silent-rows-2026-12-23.md`) SINTRAN III's start first sets every user's enter count to 0 (the
boot loop at 062114B-062116B, level 1), then makes enters and leaves of its own before anyone logs in: SYSTEM
+1 -1 +1 -1 +1 and RT +1, so the start ends with SYSTEM 1 and RT 1; the console log-in then makes SYSTEM 2. The
carve (L07 006-S3FS) names RT's as ENSYS from ENTRCORE, the core part of RTENTER, and the kept SYSTEM one as the
batch processor's `@ENTER SYSTEM` (LOAD-MODE:BATC). That these are those steps, and which file opens make the
two SYSTEM +1 -1 pairs, is NOT VALIDATED. sintranx's start now does the reset (core.c, ndmonlib
`mon_config_users_clear_enter_counts`; test `core_enter_counts_at_start`). After it, sintranx's batch process
logs in as SYSTEM (`shell/batch.c`), so SYSTEM ends the start at 1 as on lane 2; that this is the same step as
lane 2's batch processor's ENTER is NOT VALIDATED. RT reads 0 where lane 2 reads 1: sintranx's start makes no RT
enter. Not set to 1 by hand: the count must come from that enter through the normal enter path. A log-in adds 1
and the session's end gives it back (`run/run.c` `session_end_call`; before 2026-12-24 the desktop's log-out
left the 1 on the user); test `enter_count_app`, which failed first on both.
The callers, caught on lane 2 (the silent lane, nd-lang `docs/measurements/silent-rows-2026-12-23.md` commit
1ebfdc3e1; all in 003-S3CP, the command processor): the reset runs inside ENDIR of the main directory (051725,
JNALL at 140651); SYSTEM +1 -1 at 106456/106530 and again at 061456/061576 (a file opened as SYSTEM and closed);
RT +1 at 073327, inside the routine at 073313 that matches ENTRCORE step for step (skips if the RT-entered flag at
004267 is set, so RT is entered once only), called from 073276 = ENTRT, command table entry 48 at 052377 = the
RTENTER command (silent lane, commit 15821a1fb; read by that lane, not re-checked here); SYSTEM +1 kept at 061676 (ENFUS, just before
the batch job's mark, read as its `@ENTER SYSTEM`); the console log-in at 061153. RTENTER is in neither lane 2's initial-command
buffer (INIBU 074123 in segment 3, read offline from the base pack) nor (SYSTEM)LOAD-MODE:BATC (silent lane, read
by that lane, not re-checked here). Measured on lane 2 (silent lane, boot pc10,
commit 3a88fc0ff; not re-checked here): a breakpoint at ENTRT stopped once, L=106534, so the caller is SINTRAN's
start-up routine 106422-106540. In order: enter SYSTEM (FILSYS ENSYS 106456); run each command of a '-ended text
with MON 70 (106452, 106521); leave SYSTEM (RLUSE 106530); call ENTRT (106533), RT 0 to 1; HOLD (106536).
NOT VALIDATED: that the text is the initial-command buffer INIBU, and what the second SYSTEM pair opens.
**Settled by:** sintranx's start-up doing the same steps (enter SYSTEM, initial commands, leave SYSTEM, enter RT
once) through the normal enter path, test first.

## S123 - A standard domain (ND ADA) is not placed: its segment number is not measured - FIXED 2026-12-23

Since ndmonlib 94edf7e (60B 10B), 60B hands the ND-500 domain host the 127B record of a standard domain
(`MonNd500StandardDomain`: name, :PSEG, :DSEG, P, THA). Lane 2 (the ND-500 lane, 2026-12-23) places each
one from its :PSEG and :DSEG at a segment number of its own: ADA 1, LINKAGE-LOADER 22. `place_domain`
(nd500_domain.c) stops by name with "placing the standard domain ADA from ... is not built: its segment
number is not measured". Test `run/nd500_domain_host` (an Ada record) checks that stop.
Found after the stop was written (the ND-500 lane, 2026-12-23, from the standard-domain table in SEGFIL0:DATA
and LIST-STANDARD-DOMAINS; not checked by this lane): the segment number is bits 31-27 of P, and of THA
(LINKAGE-LOADER P B0000DD1 -> 22; ADA 08003F69, LINK-LOAD-ADA, CAT-CAT5-B, NC-A, COBOL, FORTRAN-500-K02 -> 1).
NOT VALIDATED: whether a data segment number can differ from the program segment number (THA has the same
number in all six). The stop now names this entry: the number is known, what is not built is the placing.
Settled by: nd500x staging a domain from one :PSEG and :DSEG pair at segment P >> 27 (no such function in
nd500x's ndlib.h today), then the hook places it with P and THA from the record (lane 2: PS 4C48000A at the
first place, TEMM1 FFFFFA00, TEMM2 1F, every other register 0) and the stop's text goes.
Fixed 2026-12-23: nd500x 30bd09b stages a :PSEG and :DSEG pair at segment P >> 27 with P and THA from the
record, OTE 0, TEMM1 FFFFFA00, TEMM2 1F (`ndlib_staged_load_pair`, the DESC loader's own staging), each file
whole: the record gives no size, and that SINTRAN maps the whole file is NOT VALIDATED. THA in another segment
than P stops by name (a domain of more segments cannot be told from the record). A standard domain that is one
:DOM file (60B 161B, ndmonlib 0dcfe8c's `dom`) is placed from that file; a record whose P or THA is not its
file's stops by name. `place_domain` hands the record to `stage` (nd500_domain.c `stage_standard`). Test
`run/nd500_domain_host`: the pair (registers as lane 2 at Ada's, COBOL's and FORTRAN's 12B), the :DOM, the
mismatch, and Ada's files missing (the SINTRAN name only) changed first and failed with the old stop; they pass.

## S122 - Linux sanitizer CI: unit_usertool found GUEST's old password word after CLEAR-PASSWORD - FIXED (the test)

Found 2026-12-22 in the CI of sintranx 318e298 (a pin move: ndmonlib fc02a06, nd100x 44438d4; no users or
password code changed, read in `git diff af4c373 fc02a06` of ndmonlib: only 205B, 323B, 412B, 422B and
`mon_types.h`). Run 50980947680, first attempt, job linux, step "Unit tests and real run with sanitizers":
`unit_usertool` failed ("98% tests passed, 1 tests failed out of 63", exit code 8). Read in its log:
- `tests/test_usertool.c:203: CHECK failed: strstr(text, "4660") == NULL && strstr(text, "\"GUEST\"") != NULL`,
  in test `actions`. The test's other three cases passed.
- The two checks before it passed: CLEAR-PASSWORD GUEST answered "The password of GUEST is cleared." So
  `mon_command_clear_password` reported a written file (`mon_password_store` returns an error when
  `mon_users_save` fails).
- No sanitizer report (AddressSanitizer, UndefinedBehaviorSanitizer or LeakSanitizer) is in the log.

Run here, the same day: the Debug suite 30 times, then `make sanitize` (build-san, address and
undefined-behaviour sanitizers) and the suite 20 times: no failure.

The cause, found the same day: the test looked for the DIGITS 4660, not for the password key. The file also holds
SYSTEM's `ndfs.last_entered`, the log-in time as an ND date word (ndmonlib `mon_nd_date_of`: year, month, day,
hour, minute and second in bit fields), and that number changes with the clock. Read from a local run with the
check made to fail on purpose (the file printed): `"ndfs.last_entered": 3140252919` at 07:19:55 on 2026-12-22.
Worked out from the same fields for the runner's time, 05:49 on 2026-12-22 (the job's log says 05:49:16Z; that the
runner's local time is UTC is NOT VALIDATED, it is the usual setting there): 3140246592 plus the second, so 3140246600 to 3140246655 for seconds 8 to 63. Every
one of those holds the digits 4660. So the check failed whenever the test ran in that minute after second 7,
on any build. The sanitizers had nothing to do with it. The password was cleared.

Fixed in the test (`tests/test_usertool.c`): the check looks for the key `"ndfs.password"`, and the file text
is printed to stderr when the check fails. Run: the Debug and sanitizer builds, the suite passes; with the
check made to fail on purpose, the file was printed. Not done: a test pinned to that clock minute (the test
cannot set the clock it reads).

## S121 - macOS CI: unit_ssh's test_refusals saw two different client texts - OPEN

Found 2026-12-22 in the CI of sintranx 45bf843 (a pin move; no ssh code changed): run 50965842375, job
macos 157339155802, `unit_ssh` failed ("98% tests passed, 1 tests failed out of 42", exit code 8). Read in its
log:
- `tests/test_ssh_client.py` `test_refusals` (called from `test_ssh.c` line 731, `run_client`) makes six refused
  log-ins and checks that the host ssh client's stderr, with the user name taken out, is one and the same text.
- It got two texts. Both end `USER@127.0.0.1: Permission denied (password).` One of them also has
  `/var/folders/.../askpass: line 2: printf: write error: Broken pipe` before it.
- The server side was the same as always: the log shows the refusals with their reasons ("no such user",
  "the user has no password, which is not enough over the network", "wrong password").

So the extra line comes from the test's own askpass helper: its `printf` wrote the password into a pipe the
client had already closed. Which of the six log-ins it was, and why the client closed the pipe first on that
runner, was not read. The same job passed on c56e252, 270b2ed and 3c539f3 the same day. NOT VALIDATED: that this
is only a timing race in the test's client side and not a server-side change in when the password is asked
for. The job was rerun once, on the same commit: it passed (run 50965842375, second attempt). A green rerun does
not close this entry.

How it gets settled: make the askpass helper's write failure not reach the compared text, or compare only the
client's own `Permission denied` line, and show with a test that a closed pipe in askpass no longer changes
the text. Then run the macOS job several times.

## S119 - the UE installer: DEFINE- and ENABLE-TERMINATION-HANDLING in its MODE job - OPEN

Found 2026-12-20 rerunning the User Environment installer on sintranx b22f731 (S117 fixed; a private copy of the
`~/m2-sxpin` build, private copy of the test root). After the banner and RETURN the installer's program writes
`(SYSTEM)X-COM-036:MODE`, calls MON 206B TerminationHandling (answer: error 174B), gives 70B
`MODE (SYSTEM)X-COM-036:MODE,UE-TEMP:SYMB` (job set up, ok) and ends with 0B; the screen shows only `@`. The job's
lines run after the program, their output in UE-TEMP:SYMB:
`@DEFINE-TERMINATION-HANDLING,B,UE-INSTALL-C ?/CONT` - "DEFINE-TERMINATION-HANDLING: not in sintranx yet";
`@ENABLE-TERMINATION-HANDLING,B,,,` - "not done: TERMINATION-HANDLING with a third parameter: not measured".
So nothing starts `UE-INSTALL-C /CONT` again and the installation goes no further. To settle on lane 2: 206B
with the installer's parameters (error 174B here), DEFINE-TERMINATION-HANDLING for B with a program and a
parameter, ENABLE-TERMINATION-HANDLING,B,,, and when the defined program then runs (at the end of the MODE job?).
For ndmonlib (the command lane). Until then the installer stops here, silently.
2026-12-20, measured on lane 2 (nd-lang termination-handling-lane2-2026-12-20.md section 7): the defined commands run
on the terminal when the MODE job reaches the end of its file, also when a program started it through 70B and ended
with MON 0. Built: ndmonlib c144524 (mon_mode_termination_next) and the sintranx shell runs them after the outermost
job and after a user break (test shell_mode_termination). Open until lane B's rerun confirms the installer goes on.

## S120 - an ESCAPE that does not break the program is echoed on the first terminal - FIXED in ndmonlib 5b267b1, pin not moved

ESCAPE item 2 of nd-lang docs/measurements/escape-user-break-lane2-2026-12-20.md: in a program that loops on
27B/323B/33B/34B (TLX-RP1-B00, OR-INVEDIT-C00, PG-BATCH-2-K66, PG-UTILITY-K66) an ESCAPE that is not taken
came back as the byte `\x1b` on the terminal; lane 2 writes nothing. Lane B reproduced it 10 of 12
(`~/laneB-esc-echo`). Measured here: on the first terminal window (MCP terminal 1) the ESC was echoed, on a
second window opened later nothing was, same program, same small root.

Cause, read in ndmonlib: mon_session_add_why gave the session its terminal (mon_session_set_terminal, which
clears 5ECHO) while the device records were not read yet, so only the session's own copy was cleared; the
next line read the terminal's record, the first read of the records, which fills every record with the
start value 5ECHO on and takes it off only for sessions already on the list - and this one was put on the
list after. So the first session started with the driver's echo on, and a byte typed while escape was off
(323B sets 5IESC) went through the echo test as SINTRAN's driver does only with 5ECHO set
(MP-P2-TERM-DRIV.NPL 054756B CALL ESCAPE, then 055026B IF DFLAG BIT 5ECHO). The ESCAPE handling itself was
right; the echo state was wrong.

Fix (ndmonlib 5b267b1): the record is read before the session takes the terminal. Test test_sessions
echo_off_first_session failed first; ndmonlib ctest 57 of 57. sintranx built on that ndmonlib: TLX-RP1-B00
on terminal 1, ESCAPE after 25 s, nothing written, 3 of 3 (before: `\x1b` every time). The sintranx and
nd100x/nd500x pins are not moved (the pin lanes own them).

## S118 - eleven tests say NOT RUN for missing files, and four of them failed when the files were given - OPEN

`ctest` on build-20261219-r43 (sintranx 9bfe130), 2026-12-20: 0 failed, 11 skipped. Every skip is a test
that ends with code 77 because a Norsk Data file it needs is not named in the environment. r41 skipped
only 5 of them: the CONNECT-TO tests ran then because `src/local.mk` (this machine's settings, not in git)
sets SX_COS_CONN_TO_PROG to a file in a test root of another session, and that file is gone since
(the folder itself is not ours and was not touched). So a skip count can grow with no change to the
code, and a "0 failed" says nothing about these tests.

Run again with the files given (copies found on this machine; folders are machine-specific and not
written here), on r43 and on master c0ecab5 with the submodule copies as checked out:

| Test | Needs | Result with the files |
|---|---|---|
| connect_to_app, connect_timeout_app, connect_to_commands_app, link_app, link_cut_app | SX_COS_CONN_TO_PROG | passed |
| link_real_app | SX_COS_CONN_TO_PROG, SX_ND100X, SX_ND100_PACK (nd100x ND5000.IMG) | passed (r43) |
| owner_session_app | SX_ND_SYSTEM_DIR with XMSG-COMMAND-J00/-L03, XMSG-COMMAND, CONNECT-TO | FAILED: `XMSG-COMMAND ? and EXIT: no 'List-Version'` |
| chat_app | SX_CHAT_DOMS, SX_ND_SYSTEM (DDBTABLES-D/E.VTM) | FAILED: the program asks `What is your terminal type?` again and again |
| led_app | SX_LED_DOM, SX_ND_SYSTEM | FAILED: LED-NEW asks `What is your terminal type?`; `Main` never comes |
| snx_apps_app | WASI_SDK | FAILED: `LANEB 200 is shown` (XMSG-SYSTEMS:SNX Add system dialog) |
| real_s3cp_comab | SX_S3CP_BIN, SX_S3IMED_BIN (carved 003-S3CP.bin, 041-S3IMED.bin) | still NOT RUN: no copy found on this machine |

chat_app and led_app, cause read in the code: since 5c874e0 (2026-12-14, owner decision of 2026-12-12) a
terminal window takes its type from the root's DEVICES.JSON, 0 when there is none, and with type 0 LED-NEW
and CHAT ask the type as SINTRAN III does. The two tests' roots had no DEVICES.JSON; nobody saw it because
both tests said NOT RUN. Fixed: both roots now get DEVICES.JSON with type 93, as `make run` gives a fresh
root; both pass on r43. (S116 is not the cause; that guess was wrong.) The cause of the owner_session and
snx_apps failures is not read yet.

Owner decision (2026-12-20, through the coordinator): one lasting folder for these files, `~/sintranx-testdata`
in WSL (SX_TESTDATA names another). Done:
- Every file was COPIED there from where it was found; its README.txt lists each file, its source and its
  sha256. The S3CP pair is the L07 carve (NDInsight tools/sintran-segment-carver/versions/L-VSX-500), the
  version real_s3cp_comab is written for. XMSG-COMMAND.PROG is 210373M: the 210373O copy first taken made
  owner_session_app fail (its `?` lists no new commands), so that failure was the file, not sintranx.
- src/tests/sx_testdata.py: a test takes its file from its own variable, else from the folder. A missing
  file makes the test FAIL with a message naming the file and the folder; no test of this list returns 77
  any more for an ND file (test_s3cp_real.c the same in C). src/local.mk.example (tracked) lists the
  variables pointing at the folder; the Makefile exports them.
- The tests have the ctest label `ndfiles`. CI has none of these files and runs `-LE "lane2|ndfiles"`.

Result with the folder in place (build from master 60472b2 plus this change), `ctest -L ndfiles`: 10 of 11
pass - real_s3cp_comab, the CONNECT-TO tests, link_app, link_cut_app, link_real_app, chat_app, led_app and
owner_session_app. With SX_TESTDATA naming a folder that does not exist, each test fails and names the files.

Still open:
- snx_apps_app (`LANEB 200 is shown`): FIXED. The Add system dialog stayed open with "XROUT answered code
  012B": XROUT's XSDRN gives XRPRV (10) to a port whose task has not given XFPRV, measured on lane 2 and
  built in ndmonlib d758338 (probes MONZL, MONZM) after the test last passed. XMSG-SYSTEMS:SNX now gives
  XFPRV with A -1 before its XFOPN, as XMSG-COMMAND does (src/snx-apps/xmsg-systems.c xmsg_privileged);
  the test passes. A failing wait in the test now prints the window and the open dialog.
- Not Norsk Data files, so not in the folder: SX_ND100X (link_real_app) must be set, and snx_apps_app still
  ends with 77 (skip) when WASI_SDK names no wasi-sdk. commands_console (77 when ndmonlib has no command
  data) and ssh_app (77 with no ssh client) are left as they were: their missing piece is not an ND file.

## S117 - the UE installer: LIST-TERMINATION-HANDLING through 70B - FIXED 2026-12-20

**Fixed** in ndmonlib 75f0ce4, sintranx b22f731 (lane 2, nd-lang
docs/measurements/list-termination-70b-lane2-2026-12-20.md). Rerun the same day: the installer gets past it (S119).

Found 2026-12-20 rerunning the User Environment installer on sintranx 5bd6bb8 (S116 fixed; a Release build of
that commit, private copy of the test root). After "Terminal type: 53" the installer prints its banner
("Installation of User Environment Version C02 ... Language: English") and asks `Type "return" to continue`;
after RETURN it gives 70B CallCommand `LIST-TERMINATION-HANDLING,B,(SYSTEM)TEMP-FILE-36D:TEMP`, which ndmonlib
stops by name: "the command LIST-TERMINATION-HANDLING ... is not built here". COS-LIB-IN-B02 stops at the same
command (nd-lang docs/measurements/sintranx-b2-sweep-2026-12-19.md). To settle on lane 2: what the command writes
into the file for a background name B (and whether B is a terminal or batch process name here). For ndmonlib (the
command lane). Until then the installer stops here.

## S116 - the UE installer: terminal type 0, then SET-TERMINAL-TYPE,,53 through 70B - FIXED 2026-12-20

**Fixed** in ndmonlib 9a5ffd4, sintranx 5bd6bb8 (measured on lane 2, nd-lang
docs/measurements/set-terminal-type-70b-lane2-2026-12-19.md; type 0 on terminal 1 is what SINTRAN gives where
nothing set it). Rerun 2026-12-20: the installer takes 53 and goes on to its banner (S117).

Found 2026-12-19 rerunning the User Environment installer on sintranx 6e21846 (S115 fixed), private copy of the
test root, SYSTEM on terminal 1. After the two COPY-FILEs (the copied :PROG is byte for byte the floppy's
UE-INSTALL-C01:PROG), MON 16B GetTerminalType answers A=0 for terminal 1 (monitor-call log, call #819), so the
installer prints "Unknown terminal type", lists some types and asks "Terminal type:". Answered 53, it gives
70B CallCommand `SET-TERMINAL-TYPE,,53`, which ndmonlib stops by name: "the command SET-TERMINAL-TYPE (line
SET-TERMINAL-TYPE,,53) is not built here". Two things to settle on lane 2: what 16B gives for terminal 1 there
(so whether the question is asked at all), and SET-TERMINAL-TYPE through 70B with the terminal number left empty.
For ndmonlib (the command lane). Until then the installer stops here.

## S115 - COPY-FILE from an entered disc: only PACK-ONE is taken as a directory - FIXED 2026-12-19

**Fixed** in ndmonlib f1cd2c1 (mon_name_owner: the directory whole or short from the entered list, the user by
SINTRAN's name comparison), in sintranx through 6e21846. Rerun the same day: both COPY-FILEs copy from the floppy.

Found 2026-12-19 running the User Environment installer (BUGS S113 fixed, sintranx 148ff99 and later, on a private
copy of the test root). `(210518C02-EN-01D:FLOPPY-USER)UE-INSTALL-C01` now starts, makes `UE-INSTALL-C:PROG` and
`:COM` in SYSTEM, and then types through MON 317B ExecuteCommand (monitor-call log of the run):
`COPY-FILE UE-INSTALL-C:PROG (210518:FL-US)UE-INSTALL:PROG`. sintranx prints the source name and DIRECTORY NOT
ENTERED, the same for the :COM file, and the installer ends at `@`. The floppy is entered as 210518C02-EN-01D.
Cause: ndmonlib `src/support/mon_command.c` copy_name_without_directory (line 1311 at ndmonlib 1ce2168) takes only
an empty directory or the literal PACK-ONE and answers 026B for any other name, from before discs could be entered.
The path layer already finds a directory in the entered list, whole or short (`mon_path.c` mon_translate_path,
mon_directory_find), but builds the user folder from the user part as written; whether a short user name
(FL-US for FLOPPY-USER) and a short file name (UE-INSTALL for UE-INSTALL-C01) are resolved before that on this
path was not checked. The PACK-ONE literal is also no longer the main pack's name on every root (S112, PACK.json).
To fix in ndmonlib (the file-layer lane): COPY-FILE hands a name with a directory part to the file layer, with
the short directory, user and file names found as SINTRAN finds them. Until then the installer stops here.

## S114 - a root whose user holds more files than the user's object blocks - FIXED 2026-12-19

Found 2026-12-19 in the B2 sweep on a copy of the B1 root (`~/sintranx-b1/root`): SYSTEM's folder holds 834 files
put there by hand (`src/tools/fill-run-root.sh`), USERS.JSON gives SYSTEM object indexes 0 to 830 and no
`ndfs.object_blocks` (so 1 block, 256 entries, ndmonlib a516c9f as lane 2 measured). `CREATE-FILE SWEEPA:SYMB,0`
then answers ATTEMPT TO CREATE TOO MANY FILES, so 6 of the 17 everyday checks fail (they passed on 2026-12-12,
before the block rule). On real SINTRAN a user cannot hold more files than its blocks give, so this root state has
no lane-2 answer. Open: whether ndmonlib gives a hand-put file an index past the user's blocks at all (it did, up
to 830), and whether fill-run-root.sh gives the user the blocks its files need (GIVE-OBJECT-BLOCKS). Owner's
decision; the B1 root is the owner's and was not changed.

**Fixed** (owner's decision 2026-12-19: the fill tool gives each user the blocks its files need, as
GIVE-OBJECT-BLOCKS would, 16 at most; ndmonlib keeps SINTRAN's limit): `src/tools/root_users.py` gives every user of
USERS.JSON the object blocks its folder's files need (side files not counted), only raising, and refuses by name,
writing nothing, a user with more than 4096 files. `fill-run-root.sh` calls it at the end, and puts each file it
takes out of an image under the user it belongs to on that image when the root has that user (else SYSTEM, said on
the line; the tool makes no user, since which slot CREATE-USER takes was not measured). Test root_users_tool
(written before the tool). On a copy of the B1 root the tool gave SYSTEM 4 blocks; the B1 root itself was not
changed (that needs the owner's OK).

## S113 - a program on an entered disc image does not start - FIXED 2026-12-19

**Fixed** in ndmonlib a3c1cd2 (mon_hf_open_read_stream), nd100x f92ba8a and nd500x 200bf70, pins moved in sintranx
148ff99. Seen working the same day on sintranx e797eeb: the installer below starts from the floppy and runs to
its first COPY-FILE (S115).

Found 2026-12-19 running the User Environment installer: after `ENTER-DIRECTORY ,FLOPPY-DISC-1,0` with the
language floppy 210518C02-EN-01D, `(210518C02-EN-01D:FLOPPY-USER)UE-INSTALL-C01` answers "Cannot open the program
file: No such file or directory". The program loader in nd100x (ndlib `ndlib_open_image`, used by `load_prog.c`,
`load_bpun.c` and `nd100_run_can_open`) opens the program through ndmonlib's `mon_host_open`, which is a plain host
`open()` of a host path. A file on an entered disc image is not a host file: host/sx_discs serves its bytes from the
image through the host file calls (`mon_hf_open`, `mon_hf_pread`). Fix: the loader reads the program through the host
file calls, in nd100x (moved here by the pin). Until then the installer stops at its first command.

## S112 - the main pack is set per root - FIXED 2026-12-19

The owner's decision (ndmonlib BUGS M153, 2026-12-19): which drive unit and directory name the root folder is,
is set per root in `SINTRANX/settings/PACK.json` (`device`, `unit`, `name`; made with DISC-75MB-1, unit 0,
PACK-ONE, the lane-2 reference pack, when missing; a bad record stops the start by name). The main directory is
listed under that name and drive. ENTER-DIRECTORY of that unit: the first one since the start, with the pack's
own name, is carried out and prints nothing (at boot SINTRAN enters the pack with it; lane 2,
initial-command-fails-lane2-2026-12-10.md); after that `UNIT OCCUPIED` for any name (measured,
nd-lang docs/measurements/enter-main-pack-lane2-2026-12-19.md). Not measured, stopped by name: another name
before the first enter, and another unit of the main pack's drive (lane 2's empty unit 1 gave TRANSFER ERROR and
a disc error report). Tests: discs_main_pack (failed with the answer switched off), unit_services
initial_commands (the reference pack's ENTER-DIRECTORY now carried out).

## S111 - a new file on an entered disc, and host times there - FIXED 2026-12-19

ndmonlib writes `ndfs.host_created` and `ndfs.host_written` (host times) beside the SINTRAN dates. The owner's
decision 2026-12-19: a disc keeps no host times; they are the object entry's created and last-write dates
turned by ndmonlib's one date rule (`mon_clock.h`, 30 years back, fixed: `mon_nd_date_of` one way,
`mon_date_sintran_to_host` the other). Read, the two keys and the file's own host time come from the dates;
written, a host time goes into its date - unless the same write changed that date's SINTRAN key, which is then
kept. A date word that is no date is given as text, so ndmonlib stops by name. So a new file can be made on a
disc. `rights.owner` (ndmonlib writes the creating user there; nothing in ndmonlib reads it): the owner's answer was
to measure SINTRAN and copy it. Lane 2 (nd-lang docs/measurements/file-in-another-users-area-lane2-2026-12-19.md):
user A, B's friend with directory access, made (B)AFILE:DATA; the entry went into B's object block, filed under B,
the pages charged to B, and nothing of A is in it. So a written creator, any user, is taken and kept nowhere, and
the disc serves none; a user can make a file in another user's area on a disc. Tests: discs_side_files (the
host-time and new-file checks failed on the previous disc host; the other-user file failed on 99e04b5). With the
clock pinned, ndmonlib wrote the PC time of a file's making from the real clock while CREATED came from the pinned
one, so the disc's created date became the real clock's: fixed at the root in ndmonlib 518a769 (both from
mon_clock_now; test_file_info failed first), pinned here.

## S110 - the directory index of an entered disc is not SINTRAN's rule - PARTLY FIXED 2026-12-24

`host/sx_discs.c` (`d_enter_dir`) gives an entered disc the lowest directory index that no entered disc
has, from 1. That rule is sintranx's own; how SINTRAN III picks the index was not measured. What lane 2
gave (nd-lang `docs/measurements/core-round29-2026-12-14.md` section 4, and the SCSI page): its first SCSI
pack DIR INDEX 1, and the floppy 210518C03-SW-01D DIR INDEX 40 after earlier tries, one of which
(TRANSFER ERROR) used an index up. The index is seen by programs (GDIRI, LIST-DIRECTORIES-ENTERED).
**Settled by:** a lane-2 probe that enters and releases discs in a known order and lists the indexes.

Fixed 2026-12-24 from the lane-2 probe (ND-500 lane, WSL `~/n500-lane/dirix2/transcript.txt`, two floppy
units and SCSI IDs 0 and 1): `d_enter_dir` now gives each device and unit a number at its first
ENTER-DIRECTORY, before the unit is read, so an ENTER that fails still takes one (lane 2: SCSI unit 1 with no
pack, TRANSFER ERROR, took 1 and unit 0 got 2). The device and unit keeps it, and RELEASE-DIRECTORY does not
give it back. Floppies count from 40 (unit 1 first got 40, unit 0 41), other discs from 1. A new sintranx
start counts again. Test: suite discs, `discs_dir_index` (failed first with the old lowest-free rule).
**Still open:**
- a restart inside one run: lane 2 only showed that a fresh boot gives the first floppy 40;
- where SINTRAN's code starts the counts at 40 and 1 (the carve: ENDIR, COLDE, GNNAM in 006-S3FS; not
  worked out);
- whether other disc kinds (SMD, Winchester) share the count from 1. sintranx has drives only for floppies
  and SCSI, so there is no other kind to give a number to;
- which other refusals take a number (DEVICE ERROR on floppy unit 2, DIRECTORY NOT ON SPECIFIED UNIT):
  not measured. In sintranx every ENTER that gets past the device and unit checks takes one.

2026-12-24, later: the two open points on refusals and restarts are measured (ND-500 lane, lane 2 runs r1, ra
and rb): an ENTER refused with DEVICE ERROR on an empty floppy unit took 40; a cold start from the same pack
counts again from 40 and 1. Both fit what sintranx does. The 243B name index (ndmonlib 6a27aa5,
`MonDirectoryInfo.name_index`) follows the same rule: the main pack's device 0, other device names 1, 2 ... in
the order first used, a refused ENTER too, both floppy units one number; `host/sx_discs.c` `given_name`, test
`discs_dir_index`. The carve fits both (L07 segment 6 S3FS, read in the listing, not stepped live; new-planc
`docs/measurements/nd500-registers-2026-12-23.md` section 26): COLDE 132072B calls GNNAM 133205B for a new
device name (first free entry of the table at 127510B); the directory record loop at 132772B starts at record 40
when a bit in word 13B of the device-name entry is set, else at 0, and writes the record before LOGPH reads the
unit (133101B). NOT VALIDATED: which bit that is and that it marks floppies; whether a non-floppy disc goes on
past record 39.

## S109 - files on an entered disc have no dates - FIXED 2026-12-19

ndmonlib keeps a file's SINTRAN dates, open count, file type flags and access word as side-file keys
(`NAME.TYPE.xat`). For a file on an entered disc, `host/sx_discs.c` now makes that side file from the
file's object entry when it is read, and puts the keys the entry has a word for back into the entry when
it is written (norskdata-ndfs `ndfs_update_object`). Every other key is refused by name in the log:
`ndfs.parity` set, `ndfs.pages_in_file`, `rights.owner`, a host time other than 0, an unknown key, or a
key the entry has taken out. A disc has no host times: the side file's `ndfs.host_created` and
`ndfs.host_written` are 0, and so is the file's own host time, so ndmonlib never counts the file as
edited on the host. Test: suite discs, `discs_side_files` (failed with the side-file paths switched off).
Not checked: whether every place in ndmonlib that shows a file's date reads the keys rather than the
host time.

## S108 - core_xmsg_system_number failed in a build that mixed two ndmonlib versions of MonSystem - FIXED 2026-12-18

**Fixed:** ndmonlib d277019 gives `mon_layout_check` / `MON_LAYOUT_CHECK` (the sizes of MonSystem,
MonSession and MonProgram compiled into the library against the caller's; its test refuses sizes that
differ, each record named). sintranx `core_start_call`, nd100x (`nd100x_ndmon_enable`, 05129f4) and nd500x
(`main`, ec9fdc8) check it before `mon_init` and stop with the record and both sizes named. A mixed build
now fails at start instead of reading the wrong field. The rule below for the sessions still holds.

**Seen, 2026-12-18 (lane B):** `sintranx_unit_tests --suite core` failed twice with the binary of
one build in the shared `build/` folder:
- the whole suite: `test_core.c:165: CHECK failed: start_and_read_system(dir) == 900` and
  `test_core.c:180: ... == 102`;
- the test alone straight after: only line 180.

The next build (only `test_core.c` changed) passed. So did 37 runs straight after, 40 runs of the test
alone, 80 runs of the suite eight at a time, and two full ctest runs (116 of 116).

**What was going on in that checkout (git reflog of `src/external/ndmonlib`):** lane B checked out
ndmonlib 08097d1 at 13:13:14 and started `make`. At 13:14:11 another session moved the same checkout's
submodules to ndmonlib 3382175 and nd100x c6c293a (sintranx 384364f). 3382175 adds
`sintran_rt[MON_SINTRAN_RT_MAX]` to `MonSystem`, before `xmsg_system_number`. Measured with the
compiler, `offsetof(MonSystem, xmsg_system_number)` is 376146 with 08097d1 and 377114 with 3382175
(`sizeof(MonSystem)` 825320 and 826304).

**Reproduced on purpose** in a build folder of its own: `test_core.c` compiled against the 08097d1
headers and linked with everything else built against 3382175. The test reads `mon_system()->
xmsg_system_number` at the old place and fails at lines 165 and 180, every run (3 of 3 for the suite,
and alone). That matches the first failure exactly. The second (line 180 only, when alone) is not
matched: built this way, the test fails at both lines when run alone too. NOT VALIDATED: which objects the
failing binary held (it is gone), and whether Ninja kept an object compiled from the old header
because it was written after the header changed.

**Cause:** objects compiled against two versions of ndmonlib's headers linked into one program, because
the submodule moved under a build in progress, in a checkout and a `build/` folder that several
sessions use at once. Nothing in sintranx or ndmonlib checks that the program and the library agree on
`MonSystem`, so the wrong field is read with no error.

**Settled by:**
- the check at the top of this entry (the unit tests start the core through `core_start_call` too);
- and, for the people: never move submodules in a checkout where another session is building; build
  in a folder of your own (`make debug BUILD_DIR=<folder>`).

## S107 - A second terminal session in one process had no scratch file - FIXED 2026-12-18

Found by the unit test `nd100_user_break_running_files` (test_run.c): run right after `nd100_user_break_running` in
the same process, its session's LIST-OPEN-FILES,, did not list the scratch file, and the program's own OPEN got file
number 100. Measured on the kernel thread: ndmonlib's console session held `SCRATCH/SCRATCH01.DATA` of the test's own
root, and the session's open of its scratch file was refused with -2109 (open by another). Cause: ndmonlib puts its
console session on the list only the first time it is used; core.c takes it off after mon_init. At the second
sx_core_start in a process the console was already off the list, so mon_init opened SCRATCH01 for it and
mon_session_remove(NULL), finding nothing to take off, left it open. Fixed in ndmonlib 70bba03: mon_init opens the
scratch file only for a session on the list (test_sessions second_start_without_console). The sintranx test now
checks the scratch file too; it fails with the ndmonlib before 70bba03.

## S1 - The command list is not SINTRAN III's own - FIXED 2026-12-02

The shell's list is now made at build time from ndmonlib's `metadata/sintran_commands.txt`:
the 252 commands `HELP,,,` printed on lane 2 (measured 2026-11-30, nd-lang
`docs/measurements/sintran-commands-2026-11-30.md`). The old 184-name `commands.txt` is gone.

## S3 - A full command name that also starts another command

`sx_command_lookup` takes an exact full name even when it is also the start of a longer name.
ndmonlib's `mon_command_find` records this measured at the console of lane 2: COPY ran COPY
although COPY-FILE and COPY-DEVICE are there too (ndmonlib `include/ndmon/mon_command.h`).
Still open: the rest of the matching rule (parts split at '-', each part a start of the same
part) is measured in ndmonlib but not checked against `sx_command_lookup`, and the answer text:
sintranx prints `AMBIGUOUS`, an ND-100 program's 70B printed an empty line and
`AMBIGUOUS COMMAND`; the console answer is not measured. Settled by: using `mon_command_find`
in the shell, or a test that runs both on every name in the list.

## S4 - Answers that are sintranx's own text

"`<name>: not in sintranx yet`" for a command not built, and "`<word>: no such command;
running programs is not in sintranx yet`" for a name that is no command. Real SINTRAN III
would run a program of that name (`@RECOVER` rules, Reference Manual), or answer with its own
error text. Settled by: building the commands and the program runs; the no-such-file text is
measured on lane 2.

## S5 - The sanitizer build of the app reports 112 bytes leaked inside the OpenGL driver

Measured 2026-12-01 in WSL (WSLg): `sintranx` built with `SX_SANITIZE=ON`, run for 3 seconds.
LeakSanitizer reports two 56-byte blocks. With `ASAN_OPTIONS=fast_unwind_on_malloc=0` the
stack is `main` -> `draw` -> `SDL_RenderPresent` -> SDL's `GL_RunCommandQueue` -> the OpenGL
driver (no symbols). No sintranx or ndmonlib frame is on it. The unit tests, which CI runs
under the sanitizers, open no window and report no leak. Open: whether SDL or the driver
should free it; to be checked on a machine with another OpenGL driver.

2026-12-11: the same sanitizer build (build-san, at 06b1bc4) run 3 s with `SDL_VIDEO_DRIVER=dummy
SDL_RENDER_DRIVER=software` (`--exit-after 3000`) ended with code 0 and LeakSanitizer reported nothing: with
no OpenGL renderer there is no leak, which fits the stack above. With `SDL_VIDEO_DRIVER=offscreen
SDL_RENDER_DRIVER=opengles2` the app printed nothing and did not end within 120 s (killed); why was not
looked into. Still open: SDL or the driver.

## S6 - A terminal read that waits for a key would hold the kernel thread - FIXED 2026-12-02

Found 2026-12-01 while wiring the run libraries (not built yet). ndmonlib answers a terminal
read inside the monitor call: when no key is waiting it calls the console's `wait_for_input` /
`wait_for_new_input` (`mon_console_wait_for_input`, ndmonlib `src/support/mon_file_table.c`)
and blocks until one comes. sintranx runs every monitor call on its one kernel thread
(`kernel.h`), so one program waiting for a key would stop every other user's and program's
calls. SINTRAN III does not do this: a program waiting for terminal input is set aside and
the monitor serves the others. The fix belongs in the design of the kernel thread and
ndmonlib together (a call that must wait gives the kernel thread back and is resumed when its
key comes); it is not to be papered over by running waits on the caller's thread. Until it is
fixed, only one program at a time may run (nd100x has one CPU per process in any case).


Fixed in ndmonlib 73a28d5, nd500x 6db7648, nd100x 772fd42: a call that waits for input returns on
the kernel thread and the wait is made on the program thread, then the call is made again.
sintranx: sx_session_abort wakes a blocked console wait (sx_console_wake). Test
nd100_abort_while_waiting fails without the wake.

## S7 - A program stopped by a monitor call is reported as ended normally (fixed)

Measured 2026-12-01, test `run_nd100_program` (`src/tests/test_run.c`), kept failing on
purpose. A :BPUN that calls MON 145B (no handler in ndmonlib) stops with the notice
"MON 145B: no ND-100 calling form", but `sx_run_program` returns 0, as for a program that
left with MON 0B. Cause, in nd100x `dbb5604`: `Nd100MonGlue` has only `stop_text`, and MON 0B
fills it too ("Program exit (MON 0B LEAVE)"), so the text cannot tell the two apart; and with
the host's own MON handler, `nd100_run_execute` reads its own unused glue and returns ENDED.
nd500x's glue has `program_ended` for this. Asked of nd100x (nd-lang): the same field, used by
the run library, and a request field for the host's glue. Not worked around by matching the
notice text. Fixed 2026-12-02 by nd100x 82887ef (Nd100MonGlue.program_ended, Nd100RunRequest.mon_glue);
sintranx passes its glue, and the test passes.

## S8 - ND-500 programs cannot run yet: nd500_run calls ndmonlib from the CPU's thread (fixed)

Read 2026-12-01 in nd500x `0146694` `src/mon/nd500_run.c`. Besides the monitor-call handler,
`nd500_run_execute` calls ndmonlib itself from the thread that runs the CPU: it serves the
session (a process-wide setting), sets the command text, the domain and the console, opens the
scratch file, polls for ESCAPE every 16384 instructions, and reads a waiting program's input
line. sintranx keeps every ndmonlib call on its kernel thread, because all terminals share the
SINTRAN state; these calls would race with another terminal's. Asked of nd500x (nd-lang): every
such call goes through the host's monitor thread, proven by a test that runs the monitor work
on a second thread. Fixed 2026-12-02 by nd500x 7df5a19 (Nd500RunRequest.mon_enter, mon_glue);
sintranx runs those steps on its kernel thread.

## S9 - The ND-500 run test needs a :DOM that is not in this repository yet (fixed)

`run_nd500_program` (`src/tests/test_run.c`) runs the :DOM named by `SX_TEST_DOM` and fails
when it is not set, so `make test` fails on a machine without it. With nd-lang's
`tests/ndlink/TRAP2.DOM` it passes (2026-12-02): the window shows the three lines of nd-lang's
`tests/oracle/traps/TRAP2.out`. That file is the ND Linker's uncompressed layout (areas at
fixed file offsets, 6.3 MB on a host disk); fixed 2026-12-02: no compressed layout exists
(nd-lang's ndlink writes only B01), so the file is kept as a sparse tar of 1.6 KB in
`src/tests/data` and CMake unpacks it for the tests (`src/tests/data/README.md`).

## S10 - nd500x shifts into the sign bit when it reads a read-only page entry - FIXED 2026-12-02

Measured 2026-12-02: `run_nd500_program` with TRAP2.DOM in the sanitizer build. UBSan:
`nd500_mmu.c:1652: left shift of 128 by 24 places cannot be represented in type 'int'` (nd500x
`d4f243a`): the four bytes of a page table entry are shifted as `int`, so an entry with bit 31
set (read-only) is undefined behaviour in C. The fix belongs in nd500x; asked of nd-lang.

Fixed in nd500x 8e414aa (each byte widened to uint32_t before the shift), carried by the
nd100x pin 0342132; the sanitizer build passes 10 of 10.

## S11 - Interactive ND-100 programs stop at their first keyboard read - FIXED 2026-12-02

Measured 2026-12-02 through the MCP server: QED-1644L, MAC-1415C, MAC-1628C, NPL-1896D,
FTN-2090I, BRF-LINKER-C01, BRF-EDITOR-1858F, LOOK-FILE-2244E, NRL-1935J and GPM-2365B print
their banner and prompt, then stop at the first MON 1B (DITAP-1880D at 50B) with
"the call waits for input; this shell has no terminal input". ND-500 programs prompt and wait
correctly.

Cause: nd100x `src/ndmon/nd100x_ndmon.c` decides that there is no input from its own global
console (`s_console`, set only by `nd100x_ndmon_set_input`), not from the console of the session
it serves; sintranx gives each session its own console. Setting the global from one terminal
would read the wrong window's keys with two terminals open, so sintranx does not do it.

Settled by: nd-lang changes the glue to use the served session's console (asked 2026-12-02);
sintranx moves the nd100x pin and a test types into QED.

Fixed in nd100x 0342132 (the input wait asks the served session's console). Checked through the
MCP server on the new pin: NPL-1896D, FTN-2090I and MAC-1415C print their prompt and wait for
keys. The unit test nd100_reads_keyboard types its key only once the program's read is blocked
(sx_console_key_waits): it fails on the old pin b942a67 and passes on 0342132. A key typed
before the read is found at once and never reaches the wait that S11 broke (nd-lang's trace,
0 of 6 runs waited), which is why the first version of the test passed on both pins.
Still open, as S6: the wait blocks inside the kernel call, so other terminals' MON calls wait
too and the abort flag is not seen until a key comes.

## S12 - QED answers every typed line with PARITY ERROR AT LINE 1 - FIXED 2026-12-02

QED-1644L compares every byte it reads with a table of even-parity characters (code at
007244B). On lane 2 the terminal card sets bit 7 to even parity: A RETURN H E gave 101 215
110 305 (octal); the window gave bit 7 clear (nd-lang measurements
nd100-compilers-shell-2026-11-30 section 23). Fixed in src/run/run.c: the read, peek and
look-ahead a program sees give each byte with even parity (mon_even_parity); the shell's own
prompt still reads the bytes as typed. Test nd100_key_parity ('C' read as 303B) failed before
the change. Checked through the MCP server: QED takes text; NC-A06 and LINKER-B01 start and
prompt, their typed input not yet checked with the parity console. Checked by nd-lang on lane 2, the nd100x shell and a parity console: `.` alone does not end
QED's text, CTRL-L (014B) does (manual ND-60.031.04); after it `1,$P` gives `?` everywhere, so
the sintranx screen was right. Open: a custom escape
character with odd parity (mon_is_escape_break compares the whole byte) is not measured.

## S13 - FMAC-1920C:PROG taken off a disc image cannot be loaded

Measured by nd-lang 2026-12-02 on SI1.img (read only): the file's object entry records its last
byte as 28790, so ndtool -x gives the recorded 28,791 bytes, but the program's header needs
28,792. The next byte on the same disc page is 377B (last word 125377B). SINTRAN III's loader
reads whole pages, so on lane 2 it gets that byte; a host file of the recorded length cannot
hold it, and nd100x names the missing word. Not appended by hand. Open, for the owner: how a
file taken off an image keeps the rest of its last page (norskdata-ndfs / ndtool, or a side
file beside it). FMAC-1920C stays out of the make run root until then.

## S14 - Only one program of a kind ran at a time - FIXED 2026-12-02

Seen 2026-12-02: with CAT-500 at its prompt in one terminal, LED-NEW:DOM started in another showed
nothing; after a click on X the whole desktop stopped answering. sintranx had one nd500x machine
and one nd100x CPU for the process, so a second program waited. No thread stacks were taken of
that hang. From the code: the wait was in SDL_LockMutex, which an abort cannot end, and closing
a window waits for its shell on the UI thread, so the desktop waited for the other program.

The first step: a waiting terminal said what it waited for, and closing it ended the wait. In
the real program, three times with no window on screen: a waiting LED, a running CAT-500 and a running LED all closed at once, and the program ended with status 0. The X box itself
and a start from the Files window are not tried.

The ND-500: each run has a machine of its own, 16 at most (`subsys/nd500/nd500.h`); the next program
waits, says so, and can be stopped (tests `nd500_two_at_once`, `nd500_same_dom`, `nd500_endless`,
`nd500_fault`, `nd500_limit`). A machine there is no memory for is refused by name; not tested.

The ND-100: each run has a CPU of its own (nd100x d4e7094, ND100X_CPU_LOCAL), 16 at most
(`subsys/nd100/nd100.h`), with the same wait above that. Tests `nd100_two_at_once`, `nd100_same_file`,
`nd100_endless`, `nd100_fault`, `nd100_two_windows`, `nd100_limit`, `gfx_nd100_send_two`: all failed with the one CPU;
`nd100_and_nd500` did not. Such a CPU has no devices: an IOX ends the program as a privileged
instruction. A program that starts another (70B, 317B) still stops by name: sintranx gives ndmonlib no
starter. Not tried: real ND-100 compilers side by side.

## S15 - LED cannot be used: the window prints its screen control as text - FIXED 2026-12-12

LED-NEW:DOM runs, but its screen is `<[?3l=(B)0[1;1H[2J...`: the console is plain text (console.h,
phase 1) and does not carry out cursor and erase sequences. Settled by: the terminal emulation.

Rechecked 2026-12-12 (PLAN O7) in a root with LED-NEW:DOM and DDBTABLES-E:VTM, nd500x 56ef113: the
terminal window's TDV 2200 emulation carries LED's screen out (row 0 "LED:", row 2 "Main" in inverse, a
line drawing on row 0) and no sequence shows as text. Test `led_app` (NOT RUN without the ND files).

## S16 - A test run of the program ended with signal 9, cause not known

2026-12-02, with no window on screen: after CAT-500 and a waiting LED were closed and LED was
started alone, port 5800 refused and bash reported Killed. The same steps then ran three times
without it. The system log (dmesg) showed no out-of-memory kill of the program. Settled by: a run
that shows who sent it.

## S17 - A file open in one session is not kept from another - FIXED 2026-12-02

Fixed in ndmonlib 59cf22f (pin 9c64654): an open is refused with 155B or 156B, 105B or 116B, as measured
on lane 2. Tests `text_other_session` and `editor_two` (both failed before: the second open was given).
The editor holds its file with access code 2 until it is closed or opens another file, so a program in
any terminal, the user's own too, is refused 155B meanwhile, for reading as well as for writing
(plan-editor.md, "What we take": LED's UPDATE-FILE). Two sessions is what counts, not two users.
Still so at ndmonlib ef060a9 (2026-12-03: `text_other_session` and `editor_two` pass).

## S19 - A native program file (.SNX) is not run

What is in one is not designed (plan-native-apps.md, question 1). The native subsystem claims the
type and refuses: "native files: not in sintranx yet" (test `subsys_native`). Settled by: the answer
to that question, then the loader in `src/subsys/native`.

## S20 - Shutdown in the start menu and on the log-in page is refused - FIXED 2026-12-02

Built (plan-sessions.md section 4; tests `mcp_app`, `ssh_app`, `unit_logout`, `unit_admin`).

## S21 - MON 30B stops by name in the fourth terminal and later - FIXED 2026-12-03

Pins nd100x 84ca660, nd500x d9bc14b, ndmonlib ef060a9. Terminal numbers are now SINTRAN's logical
device numbers from the system's list (ndmonlib `mon_system_set_terminals`, default the lane-2 pack's: 1,
44B to 47B, 60B to 67B, 7, 17B, 52B to 57B, 70B to 77B, 1040B to 1052B; TADs 1400B to 1411B kept for
TADADM). `sx_core_start` takes ndmonlib's console session off the list (`mon_session_remove(NULL)`), so
the first window or ssh line is terminal 1, the next 44B, then 45B (test `terminal_numbers`, failed before:
45B and 46B for the second and third). ndmonlib now has the BAK01 to BAK99 addresses (BAK01 to BAK04
measured on lane 2, BAK05 up from the symbol list, not measured; ndmonlib `mon_session.c`). An open Files
window or editor still takes no number and is not in the session list.

Output a program sends to another terminal (2B, 22B, 24B, 162B, 504B after 122B, ndmonlib
`mon_set_terminal_output`) goes to that terminal's window, never waiting for it; a terminal no session has
drops it (`sx_runner_terminal_output`, test `terminal_numbers`).

## S26 - A typed letter becomes a capital when it is read, not when it is typed - FIXED 2026-12-11

Fixed 2026-12-11 (ndmonlib 03488e0, PLAN C5): ndmonlib gives the mode to the host (ConsoleIO.capitals_changed)
and run.c turns each key as it is typed with that copy (mon_capital_when_typed, sx_console_set_key_turn);
`converts_when_typed = true`. Test run/capital_when_typed failed first.

With 52B bit 0 (capital letters) on, SINTRAN III converts a key when it is typed: keys typed before 52B
set the mode were read as typed, keys typed while it was set came as capitals after it was cleared
(nd-lang probe GTOX, lane 2; ndmonlib `ConsoleIO.converts_when_typed`). sintranx's keys reach the
console's queue on the window's thread, where no ndmonlib call may be made (the kernel thread owns the
session's mode), so the console says `converts_when_typed = false` and ndmonlib converts when it takes
the byte. Differs only when the mode changes between a key and its read. Settled by: the window's key
path giving each key to the kernel thread as it is typed (`mon_terminal_in_byte`).

## S22 - unit_ssh failed now and then: the client ended with 255 after LOGOUT - FIXED 2026-12-02

Reported by the nd-lang session, 2026-12-02: one unit_ssh failure in a build-san run before f1a909d, not
repeated; its log is lost, so which check failed is not known. At f1a909d 24 of 24 sanitizer entries passed
there. Run 30 times in the sanitizer build on 2026-12-02 (at 708506a): 30 of 30 passed.

Failed once more, 2026-12-02, plain build, with four other tests and another session's valgrind beside it: the
check was "the client ends with code 0 at LOGOUT" (`test_ssh_client.py`, after the log-out text and
`test_many_connections`' log-ins; the code it ended with was not printed). The four runs after it passed.

Cause: after the log-out text, exit status and channel close the server ended the connection at once. What the
client still sent then reset it, and the client could lose the exit status. Forty copies of the suite beside
each other, twice: 2 of 80 failed, both at a log-out. The server now waits for the client's own end (at most
10 s; `net/ssh.c` wait_client); `test_client_ends_first` fails without that. After it: 600 of 600 runs passed in
the plain build (60 copies, load average 27 to 64) and 160 of 160 in the sanitizer build (40 copies). Not known:
whether the first failure, whose log is lost, was this one.

## S77 - A remote LIST-FILES or COPY-FILE held the kernel thread - FIXED 2026-12-11

`LIST-FILES SXA(SYSTEM).` and `COPY-FILE` with a name on another system ran ndmonlib's COSMOS client in a
loop on the kernel thread (net/xlink.c fa_pump, `poll_call` and `SDL_Delay(1)`) until the other system had
answered, up to 10 minutes. Every other terminal's and program's monitor calls waited that long (nd-lang
docs/analysis-cosmos-xmsg-placement.md; ndmonlib BUGS M119).
Fixed: the command is a job in ndmonlib; the kernel steps it after every call (xlink.c fa_after), the
terminal waits on its own thread (run.c `sx_session_line_remote_wait`, woken by `sx_kernel_news`), and a
link that stops ends the job at once. Test: `fa_link_app` freezes SXA (SIGSTOP) and a second terminal's
LIST-FILES is answered while the remote one waits (0.00 s in the run of 2026-12-11; the remote listing came
when SXA was let go). That test was not run against the old binary.
ESCAPE during the wait is not read (not measured on SINTRAN III); a TAD's line refuses a remote name by name.

## S76 - Host paths in refusals on the user's screen - FIXED 2026-12-11

Seen in the B2 sweep of 2026-12-11: `SIBAS-SERV-MH-D:BPUN` printed
`/tmp/.../root/SYSTEM/SIBAS-SERV-MH-D.BPUN: a :BPUN that does not start by itself (action 47040)`. A user
must not see the host's folders (house rule; nd100x's own texts lost theirs in BUGS S75).
Fixed: that text (nd100.c load) now names the file only (`SIBAS-SERV-MH-D.BPUN: ...`); test `run/run_texts`
(HELD.BPUN) failed first with the /tmp path, passes now.
Fixed 2026-12-11 too: every refusal of sintranx's own names the file (SxProgram.name), not its path: nd100.c
"an RT program is started by RT only", nd500.c the place-failed text, native_programs.c (three texts), snx.c
(seven texts; "not read" no longer adds SDL_GetError, which names the host path, SDL_iostream.c). Tests
`run/run_texts` (NONE.DOM) and `subsys` (CHAT.snx) changed first and failed with the path.
Still open, not sintranx's code: nd500x's own texts after the file name still hold the host path
(`nd500_run.c`: "DOM load failed: <path>", "DOM segment load failed: <path>", the two free-segment texts),
so NONE.DOM shows `NONE.DOM: DOM load failed: /tmp/...`. Settled by: nd500x naming the file only (an nd500x
change, then the pins).
Fixed 2026-12-11: nd500x 4a68893 names the file in those texts; sintranx now pins nd100x e08512a
(nd500x 4c06e15) and ndmonlib 81130da. Checked headless: a broken BAD.DOM in SYSTEM, typed at the @
prompt, prints `BAD.DOM: DOM load failed: BAD.DOM`.
Changed 2026-12-23 (TEST-REAL in round 57): the file name in front made SINTRAN's own free-segment text read
`TEST-REAL.DOM: "(SYSTEM)FORTRAN-LIB-K02:SEG"` / `FREE SEGMENT NOT FOUND`. Lane 2 (the instruction lane,
~/insn-lane/err/TREAL5/session.log, bytes 2337 to 2419) prints an empty line, then
`"(SYSTEM)FORTRAN-LIB-K02:SEG"`, then `FREE SEGMENT NOT FOUND`, each line ending CR LF, with nothing in
front. nd500x 8062768 now names the file in every one of its own refusals, so nd500.c prints nd500x's text as
it is. Test `run/run_texts` (NONE.DOM) changed first to `DOM load failed: NONE.DOM` and failed with
`NONE.DOM: DOM load failed: NONE.DOM`; passes now. NOT VALIDATED: the whole TEST-REAL screen at the @ against
lane 2, which ran it at the ND-5000: prompt inside ND-500-MON (round 58 shows it).

## S23 - A monitor call that never returns holds up Shutdown, quit and SIGTERM - FIXED 2026-12-11

Fixed 2026-12-11: after the main loop has ended (quit, SIGTERM/SIGINT, `--exit-after`), a watch thread
(`teardown_watch`, main.c) gives the teardown the shutdown's own limit, SHUTDOWN_LIMIT_MS (10 s); what has
not ended by then is left running and the process ends with exit code 1 and the log line
`quit: the teardown did not end in 10000 ms ...`, as a forced shutdown does. Test `teardown_app` (test_mcp_app.py
teardown_signal; first inside mcp_app, moved out in 8b2bf26 as it took mcp_app past 120 s under the
sanitizers in CI): a stuck program with the kernel thread held, then SIGTERM: exit code 1 and the log line.
With the binary before the change the process never ended and the test did not end either (killed by hand);
with it the test passes in 11 s.

Before:

The kernel thread makes every call, and the question who is in ADMIN too. Measured 2026-12-02 (with a
:BPUN that was a pipe nobody wrote, whose open never returned): MCP `shutdown` did not answer. The
desktop goes on and says after 10 seconds that the SINTRAN core does not answer; the close box and the
log-in page's Shutdown do nothing more. A shutdown that has begun ends the process after its time
limits (test `mcp_app`, with the kernel thread held still). Quit and SIGTERM wait for the program's
thread without end (read in `main()`, not run). A pipe, a socket or a device named as a file is refused
at once since ndmonlib 9c64654 and nd100x d4e7094 (test `mcp_app`). Still open: a time limit for quit
and SIGTERM, for a host call that does not return for another reason.

## S24 - memcheck_unit: password_threads failed when the host was busy - FIXED 2026-12-02

The test counted the kernel calls answered during a check (`answered >= 10`); valgrind runs one thread at a
time, and 6 were answered in a check of 11.3 seconds. Test `password_meanwhile` asks for the order instead: a
call to the kernel thread made after the hash has begun is answered before the hash ends. It failed when the
hash was run on the kernel thread (tried once). Three runs of the password suite under valgrind beside
memcheck_unit: each ended without a failed check.

## S25 - memcheck_unit does not end within its 900 seconds on a busy host - FIXED 2026-12-02

2026-12-02, load average 14.6 (other builds and valgrind runs beside it): stopped by its 900 second limit in
the password suite. Before that, ssh_line_flood failed (test_ssh.c 477: its 30 seconds were over before the
line was full, then 501) and nd100_limit failed in test_run.c as it was being written. Alone it took 484 s at
a05cc70. Not
raised: the limit.

memcheck_unit is now one entry for each suite, 23, each with the 900 s limit (the same 23 as the runner's table).
The waits of unit_ssh end at the text, key or end they wait for, with no time limit of their own.

## S27 - MODE is not carried out at the @ prompt - FIXED 2026-12-03

ndmonlib ef060a9 opens the job (`MON_COMMAND_MODE`, mon_mode.h); sintranx ends it at once and prints
`MODE: not in sintranx yet` (shell.c). Settled by: the job loop (mon_mode_next, the job's console for the
lines and their programs, mon_mode_question for questions), the owner's third item of 2026-12-03.
Since ndmonlib 967f033 a job belongs to its session (`MonSession.mode`; the mon_mode_* calls work on the
served session).

Fixed: shell.c run_job carries out each line of the job as if typed at @ (sx_session_mode_next puts the
job's console in before every line, on the kernel thread); a question inside the job is answered by the
job's next line (sx_session_mode_question); a form ndmonlib has not measured prints `MODE: not carried
out (<why>)`. Test: test_run.c shell_mode_job (a line, a program reading the job's next byte, a MODE
inside the job with its OUTPUT FILE: answered from the file). Not done: ESCAPE during a job (SINTRAN
III's answer to it is not measured).
2026-12-03: the shell's own texts (`<NAME>: not in sintranx yet`, `no such command or program`,
`MODE: not carried out`) go into the job's console as ndmonlib's texts do, so into the job's output
file (`sx_session_write_text`); test: test_run.c shell_mode_own_texts.

## S28 - CPU time of ND-500 programs: no rate (owner question)

ndmonlib needs the instructions one second of each machine is (`mon_cpu_rate_set`) to give TIME-USED and
114B. ND-100: the nd100x run library sets it itself at every monitor call from its speed setting
(`nd100x_ndmon.c` glue_call, `cpu_throttle_get_mhz`, 0.5275 MHz by default), so sintranx sets nothing.
ND-500: nd500x reads `cpu-instructions-per-second` from its config and has no default, because there is no
ND-5000 timing model; sintranx sets no ND-500 rate either, so TIME-USED and 114B stop by name for a user who
ran an ND-500 program, which is correct until a number is known. sintranx has no settings file for such
values. Question for the owner: where the ND-500 number comes from (a measured ND-5000, or a setting).

## S29 - A line longer than 80 columns is cut on the console (filed, not to be changed now)

Seen by the owner, 2026-12-03: the stop text of GIVE-USER-SPACE shows overwritten in column 80 instead of going
on in the next line. The text comes from ndmonlib `src/support/mon_command_line.c` (run_give_user_space:
`GIVE-USER-SPACE: USERS.JSON has no ` and `MON_CONFIG_UNRESERVED_KEY`, which is
`ndfs.directory_pages_unreserved`, mon_config.h); sintranx's shell puts `GIVE-USER-SPACE: not done: ` in
front (`shell/shell.c`, the `%s: not done: %s` line), so the whole line is about 91 characters. Every text
over 80 columns does the same. Not looked into: whether the console (`app/console.c`) is to wrap at column 80 as a TDV 2200 or a
VT100 with wrap on does, or the shell is to break the line; what SINTRAN III itself prints there is not
measured. Owner, 2026-12-03: file it, do not change it.

## S30 - memcheck_unit_logout failed once in a full parallel ctest run (open, cause not found)

Seen once, 2026-12-04: in a full `ctest -j8` run memcheck_unit_logout (the logout suite under valgrind)
failed; run alone it passed. Which check failed was not kept. Tried to repeat it on 9169aa3: 3 runs of
memcheck_unit_logout alone (2.6 to 2.8 s each) and 3 runs of `ctest -j8 -L "memcheck|unit"` (51 tests,
memcheck_unit_logout 3.0 to 3.6 s, load average about 4 to 5): every run passed. One full `ctest -j8`
(56 of 56) passed too. Not found: the cause. Not proven, only a place to look: the suite's waits
(`WAIT_FOR` in `tests/test_logout.c`) give up after 4000 tries of 1 ms plus the work between them, and
test_logout_cancel waits 2000 ms for the refused box; a much busier host could pass those limits, as
S24 and S25 were. Next time it fails: keep the test's output (`ctest --output-on-failure`), which names
the file and line of the check.

## S31 - SYSTEM's password in the make-run root was set, and the owner was locked out - FIXED 2026-12-04

On 2026-12-03 SYSTEM's password in `build/root/USERS.JSON` (the root `make run` uses) was set, and
log-in, Shutdown and close all asked for a password the owner did not know. It was cleared by hand.

What was proven from the evidence:
- No ctest entry used `build/root`. The unit suites make their roots with `mkdtemp`; the app tests
  (`run_app`, `start_service_app`, `memcheck_run_app`) used `build/run-root`; `test_mcp_app.py` and
  `test_ssh_app.py` make temporary roots. The one exception, `test_core.c`, named `/srv/sintran-root`,
  a folder it did not make (not `build/root`).
- `build/root` itself changed at 20:23:05 on 2026-12-03 (the folder's time; ndmonlib saves USERS.JSON
  as USERS.JSON.TMP and renames it, `mon_config.c`, which changes that time).
- At 20:21:43 an assistant session started the app on that root (`build/sintranx --root build/root
  --ssh`, on port 5800) so the owner could try ssh, and at 20:22:52 told the owner that ssh needs a
  full password and to set SYSTEM's with the start menu's "Change password" row. Thirteen seconds
  later the root changed. Commit f53c096 (20:19:48) had just added CHANGE-PASSWORD at the @ prompt.

What is NOT proven: who typed the password. The timing points to the "Change password" row in the app
that ran on `build/root`, used on that advice; no test or script was involved. Nothing records the
key presses, so this stays a strong inference.

Fixed so a test can never reach the make-run root, whatever the cause was:
- Every ctest entry runs with `SX_FORBIDDEN_ROOT` naming the make-run root (`SX_MAKE_RUN_ROOT`, by
  default `build/root` in the repository). `sx_core_start` refuses that root however it is spelled
  (`core/core.h` `sx_core_root_forbidden`), and the app ends at once with exit code 2 and the reason
  on standard error. Tests: `unit_core` `core_refuses_forbidden_root` (failed with 2 checks before
  the fix) and `forbidden_root_app` (failed before the fix).
- The app tests no longer share `build/run-root`: each run gets a root made and removed by
  `tests/run-temp-root.sh`. `test_core.c` makes its own root too.
- `root_hash_before` records every path, mode and file hash under the make-run root before any other
  test, and `root_hash_after` checks them after all others (a ctest fixture, so any filtered run gets
  both): a run that changes one byte there fails (`tests/root-hash.sh`).

## S32 - The @ prompt writes the whole line again after every key; SINTRAN echoes each key once - FIXED 2026-12-04

Found by the command-line comparison with lane 2 (ctest `bak_first`, `bak_second`;
`tools/bak_compare.py`, `tests/bak-corpus/`). Typing `LI` and RETURN at the @ prompt, lane 2's
console got `LI` and the line end; sintranx's console got CR `@L` CR `@LI` CR `@LI` and the line
end: the line editor (`shell/line_editor.c`) writes CR, the prompt and the line so far after each
key. With CR taken out, as lane 2's capture does, every line typed at @ differs: in `bak_second` 32
of its 40 lines (every line typed at @), in `bak_first` all lines typed at @. Answers to a question
(FILE NAME: and others) are echoed once and are equal. Settled by: the port of SINTRAN's line
reading (S3IMED, PLAN "SINTRAN command parsing at 100%"), which echoes what it reads.

Fixed in `shell/shell.c` (`echo_key`): a key that adds a character at the end of the line writes that
character once; BS at the end writes BS, blank, BS. Other edits of the modern line (cursor keys,
history, TAB, a change inside the line; owner decision 2026-12-01, `line_editor.h`) still draw the line
again; SINTRAN III has no such keys, so the corpus does not use them. Test: `unit_shell`
`shell_echo_once` (failed before the fix).

## S33 - A line starting with a blank runs the command; SINTRAN takes it as an empty line - FIXED 2026-12-04

`bak_second` line 7, ` LIST-FILES A,TERMINAL` (one blank first): lane 2 printed only the line end, an
empty line and `@`, and listed nothing; sintranx listed A:SYMB. Settled by: the port of the command
reader (S3CP), which reads the command word at the first character.

Fixed in `shell/shell.c` (`command_word`): a line whose first character is a blank has no command word
and is an empty line (S36's path). This follows lane 2. It does NOT follow the carve as read so far:
the carve's terminal path (S3CP GCOM `035567` passes leading blanks over, SINCO `051611` skips blanks
with SCAB) would run the command; the carve itself lists this as an open conflict between lane 2 and
the bytes (NDInsight `re/command-processor/ITEM1-MAIN-COMMAND-LOOP.md` section 7). Which code path
lane 2's typed lines take is not settled. Test: `unit_shell` `shell_leading_blank` (failed before).

## S34 - `*` in a command name is refused; SINTRAN matches it - FIXED 2026-12-04

Fixed in ndmonlib c27b19e (`mon_command_fits` / `mon_command_find`: a typed `*` stands for any one
letter or digit, never for a `-`; a name equal to a command with its `*` filled in is an exact fit),
pinned here. `bak_first` lines 11, 12, 13 and `bak_second` lines 10, 11 now equal lane 2.

`bak_second` lines 10 and 11, `L*ST-FILES A,TERMINAL` and `LI*-FI A,TERMINAL`: lane 2 ran LIST-FILES
(`FILE 0 : (PACK-ONE:LANE2)A:SYMB;1`); sintranx printed `program name: not done: the character '*' in a
file name (not measured)`. Same in `bak_first` line 11 (`L*ST-FILES`, where lane 2 asked FILE NAME:),
and because sintranx asked nothing there, `bak_first` lines 12 and 13 were answers on lane 2 and commands
on sintranx. Settled by: the port of COMAB, the name lookup, with its handling of `*`.

Open, belongs in ndmonlib (2026-12-04): the command lookup at the @ prompt is ndmonlib's
`mon_command_find` / `mon_command_fits` (`src/support/mon_command.c`), called from
`mon_command_begin`; sintranx does not look the word up itself and does not edit ndmonlib. The rule to
build there is byte-proven (S3CP ABL1 `035457`, NDInsight `re/command-processor/ITEM2-NAME-COMPARE-COMAB.md`
section 3): a typed `*` matches any one letter or digit of the name. The same file's section 4 also
shows that the first exact match wins and that two shortenings are ambiguous. Reported to nd-lang.

## S35 - An unknown word in lower case is quoted in lower case; SINTRAN quotes it in capitals

`bak_second` line 19, `xyzzy`: lane 2 printed `"XYZZY"` and `NO SUCH FILE NAME`; sintranx printed
`"xyzzy"`. Settled by: the port of the command reader, which turns the word into capitals before the
lookup and the message.

Open, belongs in ndmonlib (2026-12-04): the quoted name and NO SUCH FILE NAME are printed by ndmonlib's
`mon_command_program` (`src/support/mon_command.c`, `mon_command_put_text(name)` with the name as
typed); its command lookup already turns the word into capitals. Where SINTRAN III turns lower case
into capitals is not found in the carve (S3CP CLASS `035434` accepts only `A`-`Z`; ITEM1 section 7), so
sintranx does not upcase the line on a guess (that would also change parameters). Reported to nd-lang.

Measured on lane 2 (2026-12-04, `seventh.corpus`, docs/measurements-command-class-and-case.md section 2):
command names match without regard to case; file names in parameters and in answers to questions are
turned into capitals (`cr-fi new1:symb,0` makes `NEW1:SYMB`, `MixEd:Symb` makes `MIXED:SYMB`, the
answer `qans:symb` makes `QANS:SYMB`); an unknown word is quoted whole in capitals with its type and
directory (`"ABC:PROG"`, `"(LANE2)ABC"`), a missing file too (`"LOWC:SYMB"`); the echo stays as typed.
Open: whether a free text parameter is changed (no command that prints one was measured). The fix in
ndmonlib: `mon_command_program` quotes the capitals form of the word, and every name the commands pass to
the file layer is the capitals form; the echo is left alone.

## S36 - A bare RETURN at @ gives one line end too few - FIXED 2026-12-04

`bak_second` line 24 (an empty line): lane 2 printed two line ends and `@`; sintranx printed one line
end and `@` (with CR taken out). Settled by: the port of the command reader's empty-line path.

Fixed in `shell/shell.c` (`run_line`): an empty line writes the command loop's CRLF (S3CP OPCOM
`050346` calls S3IMED CRLF `026750` before every prompt) after the echo's line end. After a command
that ran, that line end is inside the texts ndmonlib prints (their framing was measured whole on lane
2), so the shell writes it only on this path. What CRLF `026750` does inside (always a line end, or only
when not at the start of a line) is not decoded. Test: `unit_shell` `shell_bare_return` (failed before).

## S37 - RT as a normal user says "not in sintranx yet"; SINTRAN says PROTECTED COMMAND

`bak_second` line 38 and `bak_first` line 20, `RT XYZ` as user LANE2: lane 2 printed an empty line,
`PROTECTED COMMAND`, an empty line and `@`; sintranx printed `RT: not in sintranx yet`. The class check
(SINCO's error 342B, analysis-bak-100.md section 1.3) comes before the command is carried out.
Settled by: the port of the dispatcher with the command table's class word, so a command sintranx
cannot carry out is still refused by class as on SINTRAN.

Open (2026-12-04), two things missing:
1. **The user's class.** SINCO `051646`-`051651` refuses with 342B when B-141 is lower than the
   command's class (signed); B-141 is copied from B-140 before each command (OPCFI `050466`). Who
   writes B-140 at log-in, and which value a normal user and SYSTEM get, is not known (NDInsight
   `re/command-processor/ITEM3-ILLEGAL-COMMAND-AND-ERRORS-341-342.md` section 3). Lane 2 shows only
   that LANE2's value is below 1 (RT's class); that is not the value itself.
2. **Where the check goes.** The command classes are byte data (3COMT word 3, `cmdtable-L07.generated.md`
   in the same folder: RT 1, STOP-SYSTEM 2, LIST-RT-DESCRIPTION 0, ...), but 3COMT has 256 records
   and the command list sintranx and ndmonlib use is the 252 names of HELP,,, (S1); the two are not
   matched up yet. The lookup and the refusal are ndmonlib's (`mon_command_begin`), and the 342B
   text (PROTECTED COMMAND) is ndmonlib's error text; the text index in S3ERRP is not decoded either.
A hand-made class list in sintranx is not allowed (no second command processor), so nothing changed
here. Reported to nd-lang.

Measured on lane 2 (2026-12-04, `third`..`sixth.corpus`, docs/measurements-command-class-and-case.md
section 1): an ordinary user (LANE2 made by ndtool, UTILITY on the pack) is refused class 1 and class 2,
so its class is 0; RT passes class 1 and is refused class 2 (class 1); SYSTEM passes both (class 2 or
more). The refusal comes before any question or parameter check. CREATE-USER is not refused by class: it
asks `USER NAME:` for everyone and then prints `YOU ARE NOT AUTHORIZED TO DO THIS` for every user but
SYSTEM, RT included. Open: whether the class follows the name, the slot (SYSTEM 0, RT 5) or a byte of the
user entry - the pack's RT is both. The fix in ndmonlib: a user class (SYSTEM 2, RT 1, others 0 until the
open point is measured) compared in `mon_command_begin` with the command's 3COMT class after the lookup and
before any question, printing the 342B text framed as an empty line, `PROTECTED COMMAND`, an empty line.

## S38 - A .snx program that reads a line from device 0 is stopped - FIXED 2026-12-04

The door's device-0 wait feeds the typed line with ndmonlib `mon_feed_typed_line` (as nd500x does
for a :DOM), and 1B INBT now answers through the call record (S40). One more fault was found on the
way: sintranx's terminal gives typed bytes with the even-parity bit (`ConsoleIO.even_parity`), so
RETURN came as 215B and `mon_feed_typed_line` never saw the end of the line; it now reads, keeps and
echoes the line without bit 7 (ndmonlib 119af23). Test `snx_read_device0` (module `READ0`): the CR
of the empty command line, then a typed `AB` RETURN, echoed by the program.

## S39 - .snx: no instruction count for TIME-USED, memory limit not a setting

The .snx subsystem does not report executed instructions to ndmonlib (`mon_cpu_executed`), so
TIME-USED shows nothing for a .snx program; the engine's budget counts are there to give it. The
memory limit is the fixed 64 MiB default (`SX_SNX_MEMORY_DEFAULT`); the owner's decision makes it
a setting SYSTEM can change, which is not built.

## S40 - .snx: a call that answers in W1 is stopped, so 1B INBT cannot be used - FIXED 2026-12-04

The door takes a call record (owner decision 2026-12-04, libwasmvm `src/docs/snx-format.md` B.3):
`snx.mon_call (i32 base, i32 record) -> i32`; the record holds header size, call number, W1 (given
to ndmonlib as `get_i1` before the call, the final W1 written back after it) and the flags word
(bit 0 = K), then the unchanged ND-500 CALL block. Tests `snx_k_and_w1`, `snx_long_header`,
`snx_door_stops` (header size below 16) and `snx_read_device0`.

## S41 - Lane-2 corpora third..seventh: differences left after ndmonlib 7e3318d (open, 2026-12-04)

PROTECTED COMMAND (S37) and capitals (S35) now match lane 2 in every line (ndmonlib BUGS M61: the class
is decided by the user's name, settled on lane 2 with renamed user entries). bak_first and bak_second
pass. What still differs, each a separate cause:
1. **WHO-IS-ON** (third, fifth, sixth line 07): lane 2 also lists `670  SYSTEM`. sintranx has no such second session.
   Measured 2026-12-08 on lane 2 (fresh boot of the same pack, WHO-IS-ON before START-SWAPPER, after it, and
   after LOGOUT and a new log-in): `670  SYSTEM` is there each time, already before the swapper is started.
   So it is NOT the lane-2 script's swapper log-in (that is terminal 1, and it logs out); the earlier note here
   was wrong. The pack's initial commands (fourth.expected line 06) end with `BATCH` and
   `APPEND-BATCH 1 (SYSTEM)LOAD-MODE:BATC SYSTEM-OUTPUT-1`, and the boot prints `BATCH NUMBER = 1`; that the
   670 session is this batch job: PROVEN 2026-12-08 (nd-lang
   `docs/measurements/who-is-on-670-batch-lane2-2026-12-08.md`): before, LIST-BATCH-PROCESS shows process 1
   `IDLE, NO USER LOGGED IN` and WHO-IS-ON lists `670  SYSTEM`; after `ABORT-BATCH 1`, process 1 is `PASSIVE`
   and WHO-IS-ON lists only terminal 1. So `670  SYSTEM` is batch process 1. Settled by: sintranx carrying out
   the initial commands' BATCH (a batch process with its own session) - half built.
   2026-12-09 (owner decision: carry out the pack's start-up commands at boot): measured again on lane 2
   (nd-lang `docs/measurements/batch-and-initial-commands-lane2-2026-12-09.md`): a bare BATCH alone gives
   `670  SYSTEM` (no job needed), a second gives `672`. ndmonlib 93c4663 has BATCH, SET-ERROR-DEVICE 1,
   GET-ERROR-DEVICE, LIST-INITIAL-COMMANDS and the system's initial-command list (`mon_batch.h`).
   FIXED 2026-12-09 for WHO-IS-ON: sintranx keeps the initial commands in the root's
   `SINTRANX/initial-commands.txt` (beside `services/`; `services/initial_commands.c`, guide chapter 5),
   gives them to ndmonlib's list at boot and carries out each as SYSTEM on the kernel thread, before
   anyone logs in; `tools/bak_compare.py` writes the lane-2 pack's four lines into the test root.
   SET-ERROR-DEVICE 1 and BATCH are carried out (batch process 1, `670  SYSTEM`); bak_third and
   bak_sixth pass (unit test services initial_commands).
   FIXED 2026-12-10 for APPEND-BATCH: batch jobs as measured on lane 2 (nd-lang
   `docs/measurements/batch-jobs-2026-12-09.md`), built in ndmonlib cb07378, c683fce (the queue, @ENTER, the
   job's lines run as a MODE job, the output file appended to with SINTRAN's heading and end, APPEND-BATCH,
   LIST-BATCH-QUEUE, DELETE-BATCH-QUEUE-ENTRY). sintranx `shell/batch.c` gives each batch process a hidden
   session with no window on terminal 670 (672 for process 2); it runs the job's commands and programs
   through the shell like a terminal does. A headless run of a test-root copy with the start-up
   `BATCH` + `APPEND-BATCH 1 (SYSTEM)XMSG-STARTEX:BATC SYSTEM-OUTPUT-1` ran XMSG-COMMAND from the job (each
   line `Ok`, WHO-IS-ON inside the job `===>    670  SYSTEM`), and `LIST-SYSTEMS` at `C-T:` on the desktop
   terminal (1) listed 100 LANE2, 200 LANEB, 900 SINTRANX, 901 RETROIO. Differences left: the job heading's
   second line (the system's name text) is missing; forms not measured stop by name (nd-lang
   not-implemented-stops.md row C8). Still open: ENTER-DIRECTORY is not built; it is refused at boot and the log names it
   ("initial command 1 not carried out: ENTER-DIRECTORY ..."), and sintranx goes on with the next line.
   FIXED 2026-12-10 for a failing initial command: measured on lane 2 (nd-lang
   `docs/measurements/initial-command-fails-lane2-2026-12-10.md`): SINTRAN goes on with the next line, so going
   on stays, and each line's text is printed on terminal 1 before the boot banner, without echo, number or the
   last empty line the form typed at @ has. sintranx now prints the texts on terminal 1's console, kept from
   boot and shown by the window on terminal 1 (start menu row Console) (`services/initial_commands.c` sx_initial_commands_boot_text;
   unit tests services initial_boot_text, initial_commands_console; mcp_app console_window). What is not
   measured (the banner, terminal 1 with nobody logged in, the text of a line sintranx does not carry out) is
   PLAN D15. 2026-12-11: terminal 1 with nobody logged in is measured and built (PLAN D16): the Console window
   (start menu, System tools) is the log of terminal 1 until "Log in on console", then silent until ESCAPE
   and SINTRAN's log-in; terminal windows no longer take terminal 1. The boot header is still missing (D15).
2. **Commands not carried out**: for RT/SYSTEM, who pass the class: LIST-RT-PROGRAMS, LIST-RT-ACCOUNT,
   LIST-INITIAL-COMMANDS, GET-ERROR-DEVICE, LIST-SERVERS print `not in sintranx yet`. (RT XYZ and
   LIST-RT-DESCRIPTION XYZ now give lane 2's `ILLEGAL PARAMETER`, ndmonlib 3af8dc9, and no longer differ.)
   Knock-on in fourth and fifth: where lane 2 asked OUTPUT FILE: (LIST-RT-PROGRAMS, LIST-INITIAL-COMMANDS,
   LIST-SERVERS), sintranx did not ask, so the corpus's next line `TERMINAL` was taken as a command and
   answered AMBIGUOUS COMMAND (fourth lines 03, 06, 09; fifth line 03). Checked 2026-12-05: bak_third..sixth
   fail the same way at pins ndmonlib c7a50f7 / nd100x c5e7f7c and at 36dc9c5 / 76e4853; items 1 and 2
   are the only differences, line by line.
   2026-12-09: LIST-RT-PROGRAMS (the live RT program table, values that change between runs: BPTMP
   T.LEFT 2 in fourth, 1 in fifth), LIST-SERVERS (XMSG servers started by LOAD-MODE:BATC) and
   LIST-RT-ACCOUNT (the accounting file's name not read from the carve) need the RT work and stay
   refused by name; fourth and fifth cannot pass before that.
3. **fourth.corpus fault** - FIXED 2026-12-04: each OUTPUT FILE: question (LIST-RT-PROGRAMS,
   LIST-INITIAL-COMMANDS, LIST-SERVERS) is now answered on purpose with a `LINE TERMINAL` right after
   it, and `fourth.expected` was recorded again on lane 2 (13 lines). What is left in fourth is item 2
   (the commands not carried out, now with their real lane-2 output: the RT program list, the initial
   commands, the server list, ERROR DEVICE: 1, the RT-ACCOUNT file error), item 1 (WHO-IS-ON, line 10)
   and item 4. `fifth.corpus` (user RT) had the same fault (the line after LIST-RT-PROGRAMS, the
   only command there that passes RT's class check and asks); FIXED 2026-12-04 the same way, a
   `LINE TERMINAL` after it, and `fifth.expected` recorded again on lane 2 (11 lines).
4. **fourth: extra file `SSH.SRVC`** in SYSTEM's folder - FIXED 2026-12-04: sintranx made
   `(SYSTEM)SSH:SRVC` at every boot. The owner chose to keep sintranx's own records outside the user
   folders: they are now `SINTRANX/services/NAME.SRVC` in the root, beside `USERS.JSON`
   (`services/service_file.c`), and an old `(SYSTEM)SSH:SRVC` is moved there once at start (unit test
   svcadmin record_move).
5. **seventh lines 10, 18 - FILE numbers**: lane 2 gave MIXED:SYMB 2, QANS:SYMB 3, and MIXED kept 2
   after QANS was deleted; sintranx gives QANS 2, MIXED 3 and keeps 3. Measured on lane 2
   (measurements-command-class-and-case.md section 4): a new file gets the lowest free FILE number of
   the user, a delete frees its number and renumbers nothing, LIST-FILES lists in number order. (The
   earlier note here that lane 2 renumbers was wrong.) FIXED 2026-12-04 in ndmonlib 5c60814: a new
   file gets its number at its create, the lowest free one of the user; a delete renumbers nothing
   (ndmonlib test_command_files: the whole lane-2 numbering run, and seventh's files).

## S42 - MCP cannot reach every screen of the desktop - FIXED 2026-12-11

Owner rule 2026-12-04: MCP controls everything in sintranx; every thing the desktop does is also
an MCP tool on the same live state. The user guide's tour (`src/tools/docs_tour.py`,
`src/docs/plan-user-guide.md` section 3) found these screens and actions it cannot reach:

- MCP tool needed: `window_click` - a button or field of any window, by window and element name.
- MCP tool needed: `window_key` / `window_text` - keys and text into the window in front.
- MCP tool needed: `password_change` - send or cancel the change-password page (once opened by
  `menu_open "Change password"` it covers the desktop and no tool can close it).
- MCP tool needed: `files_select`, `files_open` - the file browser.
- MCP tool needed: `editor_open`, `editor_save` - the text editor.
- MCP tool needed: `user_add`, `user_remove`, `user_set` - the Users tool.
- MCP tool needed: `keys_set` - the Keyboard keys tool.
- MCP tool needed: `clipboard_get`, `clipboard_paste`, `window_drag` - copy and paste.
- MCP tool needed: `menu_show` - the start menu drawn open.

The tools that exist since this entry: `screenshot`, `menu_open`, `window_list`, `windows`,
`window_click`, `window_type`, `window_read`, `window_scroll`, `window_drag` and `menu_show`
(sintranx 4dffd09).

**Fixed** 2026-12-11: the rest - `password_change`, `files_select`, `files_open`, `editor_open`,
`editor_save`, `user_add`, `user_remove`, `user_set`, `keys_set`, `clipboard_get`,
`clipboard_paste` - in `src/mcp/mcp_steps.c`: each clicks and types on the live window at the places
window_read gives (test ui_app step_tools).

## S43 - The terminal scratch file is not open as file 100B in a program - FIXED 2026-12-04

Seen running PED-ENG-J, LED-NEW and LED-FORTRAN-A01 (`measurements-programs-ped-led-s3config.md`).
At core start ndmonlib opens `(SCRATCH)SCRATCH01:DATA` as file 64 (100B), `mode=2, scratch`. At each
program's start the open of the same file is refused: `MON OPEN: '.../SCRATCH01.DATA' is open
(1 opens, state 2), access 2 -> -2109` (ndmonlib `mon_file_table.c`, share_answer). The program then
finds no file 100B: PED's 76B SETBS says `File 100 not open` and PED prints `No scratch file opened,
PED terminated`; LED's 412B FSCNT on file 100B fails, LED-NEW traps (44B protect violation, segment 0),
LED-FORTRAN prints `No file open with this number`. The same refused open shows before every program
measured (ND-100 and ND-500). Not traced: which session holds the first open, and whether the fix is
in sintranx (which session opens it) or in ndmonlib (the scratch file's share rule). Settled by: a
test that runs a program and finds file 100B open as the scratch file, then PED and LED again.

**Fixed** in ndmonlib 04f0061 (pinned here): `mon_init` opens the console session's scratch file
(SCRATCH01, 100B); sintranx takes the console off the session list at core start (`mon_session_remove`),
but the console kept SCRATCH01 open, so the first terminal's open of it was refused as open by another
session (-2109). A session taken off the list now closes the terminal scratch file it holds (kept, no
log-out). ndmonlib test_sessions no_console (failed first). Run again: PED's 76B on 100B and LED's 412B
on 100B succeed; PED, LED-NEW and LED-FORTRAN reach their prompts
(`measurements-programs-ped-led-s3config.md`, second run).

## S44 - MON 214B GetUserName has no ND-100 entry; the stop text gives the wrong reason - FIXED 2026-12-04

S3-CONFIG-E01 and S3-CONFIGURATION stop at P=000246: `[STOP] MON 214B: no ND-100 calling form (no
calling.nd100 block in its YAML)`. The YAML (ndmonlib 5c60814 `metadata/calls/214B_GetUserName.yaml`)
has a `calling.nd100` block; the handler has no `mon_work_214B`, and ndmonlib's generator makes an
entry only for a handler with one. Needs (ndmonlib, nd-lang): the work part and its ND-100 entry,
measured on lane 2; and a stop text that says which of the two is missing.

**Fixed** in ndmonlib a4abd3b (local, not on GitHub yet: it changes a YAML file and waits for the NDInsight
push; pinned here only for the second run, the committed pin is 573613d): `mon_work_214B_GetUserName`
for both CPUs, the ND-100 entry generated from the manual's register form (not measured on lane 2 for the
ND-100, ndmonlib BUGS M62); the stop text for a call with a block and no work part now says so. Run again:
both S3-CONFIGs get `(0,0) SYSTEM'` and go on to S48.

## S45 - MON 322B GetSegmentNo is not built - FIXED 2026-12-04

NOTIS-DS-NO-D04 stops at its first call, P=000376: `[STOP] MON 322B: no ND-100 calling form`. The YAML
has no `calling:` block and the handler is an empty stub that sets -1. Needs (ndmonlib, nd-lang): the
call's ND-100 form from the manual, measured on lane 2, then the handler.

**Fixed** in ndmonlib 0b9c44a (local, waits for the NDInsight push like S44): measured on lane 2 with
nd-lang probe MONSG - P+1, A 177777B for every name tried; ndmonlib keeps no named segments, so every
name gets that answer (ndmonlib BUGS M63). Run again: NOTIS-DS asks for the segment `DS1D` and prints
`NO SUCH SEGMENT NAME` (S50).

## S46 - Stop and dump texts end their lines with LF alone (fixed, 2026-12-04)

After `[STOP] MON 214B: ...` the next lines (`[STOP] at P=...`, `-- dump ...`) start at column 77, the
column where the first line ended, and run into column 80 (picture in
`measurements-programs-ped-led-s3config.md`). The texts use bare `\n`: nd100x `src/ndmon/nd100x_ndmon.c`
(ndmon_stop) and sintranx `src/subsys/nd100/nd100.c` (tell_end, `"\n-- dump "`). The terminal is right:
a TDV 2200 LF moves down only, in sintranx and in the C# RetroTerm (`TDV2115CompatibilityHandler.cs`).
Settled by: CR LF at the end of each line where the text reaches the console, with a test on the
screen after a stop.

Fixed where the text reaches the terminal: the shell (`src/shell/shell.c`, the end of a program run)
passes the run's text through `sx_text_lines` (`src/app/console.c`), which makes each LF not after a CR
into CR LF. That covers the texts of nd100x, nd500x and sintranx's own at once; nd100x keeps LF in its
texts, which also go to a host log (stderr) where a CR does not belong. Test `console_text_lines`
(did not build before): the strings, and a stop text on the console grid, each line from column 0.

## S47 - `set_k_flag callback is NULL!` logged as an error on every ND-100 call - FIXED 2026-12-04

With `--mon-log`, every successful monitor call of an ND-100 program logs `[MON:ERROR]
mon_set_success: set_k_flag callback is NULL!` (39 times in PED's short run). ndmonlib
`mon_params.c` (mon_set_success) expects the glue's `set_k_flag`; the nd500x glue gives one, the
nd100x glue none. Not known: whether an ND-100 program needs anything there (on the ND-100 the call's
answer is the skip return). Needs (nd-lang): either the nd100x glue's answer or no error line for an
ND-100 call.

**Fixed** in ndmonlib 573613d (pinned here, and in nd100x d438bec and nd500x cddc00f): the ND-100 has no
K flag, so `mon_set_success` logs nothing for an ND-100 call (`ctx->caller_nd100`); the nd100x glue
needs nothing. ndmonlib test_calling (failed first). Run again: no such line in any ND-100 run.

## S48 - S3-CONFIG stops at MON 336B TerminalFunction: no ND-100 form (fixed 2026-12-05; next stop MON 343B, ndmonlib M67)

After S44, S3-CONFIG-E01 and S3-CONFIGURATION get past 214B and 262B and stop at P=000653:
`[STOP] MON 336B: no ND-100 calling form (no calling.nd100 block in its YAML)`, registers A=004440
D=000001 T=000113 X=000003 B=004613 L=013153 (both programs alike). Needs (nd-lang): the ND-100 form
of 336B from the manual and lane 2, then the work part (ndmonlib's ND-500 336B stops every function it
does not carry out by name, nd-lang moncall-237b-214b-2026-12-01.md section 4).

Read 2026-12-04 (re-run with ndmonlib 2356ef6, MON-LOG on: still call 5, the same registers). The code
before the call (S3-CONFIG-E01:PROG from `Mega64/nd120/WD0.IMG`, Bank 1, 000616B-000653B, nd100-dis on
byte-swapped words): it fills a 4-word list through the pointer at B-162 and a 3-word list through the
pointer at B-161, sets A to that second pointer + 1, and calls MON 336; after the return it compares A
with 25 and on not-equal copies 4 words back. The manual's MAC example (T = terminal, L = function,
A = flag) does not match this shape, so the ND-100 form is NOT settled: it needs a lane-2 probe (the
carve has no calling form: `mon-analysis/336B-Terminal`, the MFELL bridge is not carved). Not yet done.

Fixed 2026-12-05 (`measurements-programs-ped-led-s3config.md`, last section): the ND-100 form measured on
lane 2 with nd-lang probes MONIB, MONIC and MONID (A the address of a list of the addresses of the
function code, the array length and the array; the compare after the call is with 201B, not 25) and
built in ndmonlib 24f4d55. S3-CONFIG-E01 then stopped at MON 343B CONFG, built from the NPL source and
probe MONIE in ndmonlib 2087c8a and 8394374. It now stops at call 73, MON 343B function 2 index 22B (the
terminals counted in SINTRAN's timer table, ndmonlib BUGS M67). Pins nd100x 4d2f10c, ndmonlib 8394374.

Still so 2026-12-07 (pins nd100x 3bdb80d, ndmonlib 4248bc3): `[STOP] Configuration (343B): function 2B,
index 22B is a live count in SINTRAN`, P=043426. Its picture was taken off the screenshots page (listed
there as not working); `docs_tour.py` takes a picture again when this is fixed and the program is
added back to its real-program chapter.

## S49 - PED: "MAIN - Bad file number" before its banner, and HELP lines joined by && (fixed, 2026-12-04)

After S43 PED-ENG-J prints `MAIN - Bad file number`, then its banner and `PED:`; HELP prints the help
lines with `&&` where each line should end, so the lines run together and past column 80 (picture
`images/programs-2026-12-04/ped-eng-j-2.png`); EXIT goes back to @. The help file's text (PED-ENG-J:HELP,
block 44) holds plain CR LF, and no call in the log returned an error before the message: 76B on 100B
and 101B, 50B of UE-ERRORS-ENG-A:ERR, 143B, 16B (type 103), 1B on device 0, 71B/72B pairs, 312B on 162B,
3B, 4B, then 117B blocks 0, 15 and 9 of the error file (the text of the message). Not known: which
answer PED takes as a bad file number, and what PED does with CR and LF from the help file. Settled by:
PED on lane 2 (it is not on ND5000.IMG; it would have to be put there) and a comparison of the calls.

Fixed (measurements-programs-ped-led-s3config.md, last section): the message showed only at a terminal
other than 1 (the run was at TERM 2, SINTRAN terminal 36). The monitor-call log showed PED asking 13B
ClearInBuffer of the number 143B gave it (44B) and getting 2B, whose text it read from the error file.
ndmonlib's ND-100 13B took only T 1; nd-lang probe MONTW had measured the own number as the skip return.
ndmonlib bd6b731 follows MONTW. The `&&` lines were not seen in the runs with the log, at terminal 1 or 36.

## S50 - NOTIS-DS needs the segment DS1D (open, 2026-12-04; steps 1-3 done)

After S45 NOTIS-DS-NO-D04 asks 322B for the segment `DS1D`, gets P+1 and A 177777B (as lane 2 answers
for a name no segment has) and prints `NO SUCH SEGMENT NAME`. The owner said "yes, plan and build";
the plan is `plan-reentrant-segments.md`. On lane 2 the installer's own commands
(`LOAD-REENTRANT-SEGMENT (SYSTEM)DS-SEG1-D04 DS1D`, `... DS-SEG2-D04 DS2D`, `DUMP-PROGRAM-REENTRANT
NOTIS-DS (SYSTEM)NOTIS-DS-NO-D04 DSD`) made segments 132B, 133B, 134B, and 322B then found them (nd-lang
`docs/measurements/reentrant-segments-2026-12-04.md`). ndmonlib bbe8270 has those three commands and
LIST-REENTRANT, and 322B finds the names (ndmonlib BUGS M63, M64). Step 3 (ndmonlib df1ce74 and
2356ef6, nd100x 3f743b4 and 1e3ed64): the commands keep each segment's pages as the segment file
holds them, and 323B points the program's area pages at them, read-only, and gives the pages back from
the swap copy, as measured on lane 2 (probe MONSO2). NOTIS-DS-NO-D04 now gets through its three 323B
calls and stops at MON 200B XMSGFunction (P=153431B). Open: that call, and plan steps 4 and 5.

XMSG (plan-xmsg.md): the core starts XMSG at its start (test `core_starts_xmsg`), a program's end
disconnects it (run.c `xmsg_end_call`), and ndmonlib b55a1a8 answers XFDUM, XFGET, XFREL, XFOPN,
XFWRI, XFREA, XFRHD and XFMST as measured on lane 2 (nd-lang
`docs/measurements/xmsg-first-functions-2026-12-04.md`). Call 25 (T=023014B A=0 D=132B X=1) is a
letter to XROUT, XSLET to the server name `*UEXPM`, sent from NOTIS-DS's own port 1; on lane 2 XROUT
answers it XRUNN, unknown name (nd-lang `docs/measurements/xmsg-xroute-letter-2026-12-04.md`). With
ndmonlib c7a50f7 (XROUT as a task of its own) NOTIS-DS-NO-D04 runs calls 21 to 25 and stops at call 26,
XFRCV with XFWAK (T=040015B A=1 D=1777B X=1), not measured (plan-xmsg.md, Next).

2026-12-07 (pins nd100x 3bdb80d, ndmonlib 4248bc3), in the root `docs_tour.py` makes (fill-run-root.sh
brings NOTIS-DS-NO-D04 without its segment files DS-SEG1-D04 and DS-SEG2-D04): `NO SUCH SEGMENT NAME`
and back to @. Its picture was taken off the screenshots page (listed there as not working) until it
runs: the segment files and their LOAD-REENTRANT-SEGMENT commands in the tour's root, and the XMSG stop
above.

## S51 - test_mcp_app.py "after cancel" can read the end of the program instead of WHO-IS-ON (fixed, 2026-12-04)

CI run 47387275245 (commit d19feba) failed only in mcp_app: `shutdown_tests: after cancel`. Three local
runs passed. The test sends `q` to the waiting ECHO program, waits for the echoed `q`, and calls the
MCP tool `run` with `who-is-on` at once. `tool_run` (src/mcp/mcp.c) takes the session's line count
before it types and returns as soon as the count grows; the ECHO program's own line can end after that
first look, so on a slow machine `run` returns the screen of the program's end, without `===>`. Settled
by: `run` waiting until the terminal has no program running before it types (or refusing while one
runs), with a test that holds the program's end back.

Fixed: the session says whether the shell is in a line (`SxLineResult.in_line`: set by
`sx_session_line_taken` when the shell has a whole line, cleared by `sx_session_line_done`). `tool_run`
waits, on the console's change signal, until `in_line` is false before it types; the shell draws its
prompt after the line is done, which wakes the wait. Test: `test_nd100_reads_keyboard` checks
`in_line` while the program waits for its key and after its end (did not build before the change).


## S52 - ssh_app failed once in a run of the five ssh tests - FIXED 2026-12-04

**Cause:** at a shutdown with a text (`sx_ssh_shut_down`), `wait_client` in `src/net/ssh.c` did
not wait for the client's own end of the connection: its loop stopped at once because the server
was stopping. The server sent the exit status, EOF and channel close, and then at once
`ssh_disconnect` and closed the socket. A LOGOUT waits for the client (test
`test_client_ends_first`); the shutdown did not. A client that read the channel close and the
disconnect in one read, or whose own close was answered by a reset, ended with code 255. Whether it
did depended on timing, so the test failed only now and then.

**Fix:** `orderly_end` - the end of a line keeps its time (flush, then wait for the client, within
`GOODBYE_MS`) at a shutdown with a text, as at a log-out; only `sx_ssh_stop` (no text) ends every
line at once. Test `shut_down_waits` in `test_ssh_app.py`: one client through the holding proxy of
`test_client_ends_first` (what the server sends is kept until it has been quiet a second). Before
the fix it failed every time (`at a shutdown the server waits for the client's end`); ssh_app
passed 10 of 10 before the test was added, so the old test alone could not show it.

The history:

`ctest -R ssh` on the local build failed `ssh_app` once (17.96 s); the same test passed alone right
after, and the five ssh tests passed in later runs. The failing run was made without
`--output-on-failure`, so its message was not kept; the cause is not known. The next time it fails,
keep the output (`ctest -R ssh_app --output-on-failure`) and read what the test was waiting for.

Seen again in CI run 47431170134 (commit 2193586, 2026-12-04), output kept: test_ssh_app.py
`shut_down`, the check `the line ends in order: 255`. Both ssh users had got the text `sintranx is
shutting down.`, but one ssh client then exited with code 255 (the connection dropped without an
orderly close) instead of 0. So the race is in how the shutdown closes an ssh channel, not in the
login. Not yet found: whether the server closes the socket before it sends the channel's exit status
and close.

## S53 - unit_logout shutdown_left failed once with sanitizers - FIXED 2026-12-04

CI run 47438763674 (commit 21bd9e4), step "Unit tests and real run with sanitizers":
`test_logout.c:295: CHECK failed: sx_shutdown_left(...) == 0` in `test_shutdown_left`. The same test
passed in the plain build of that run and in the run before.

**Cause:** the test's last check counts the programs of the shown session with no exception
(`except` 0), and the shutdown question it opened is one of them. After the Cancel answer the question
program ends on its own thread; the test checked right after the answer, before that end, and on the
slower sanitizer build it was still running. The program does not have this race: the shutdown passes
its question as `except` (`src/app/main.c`, `shutdown_asking`).

**Fix:** the test waits for the question program's end (`sx_program_running`) before its last checks.
The failure did not show locally before the fix (it needs the slower timing); after it, the logout
suite passed 20 of 20 in the plain build and 20 of 20 in the sanitizer build.

**That fix waited for the wrong state (found 2026-12-08, memcheck_unit_logout, test_logout.c:298).** A
program has ended when it is reaped (`sx_programs_reap` -> `end_program` -> `sx_proc_end`), not when its
thread is finished: `sx_program_running` is false from the moment the thread sets `finished`, but the
record stays in the process table, and `sx_shutdown_left` counts it, until the reap. WAIT_FOR reaps and
then checks, so the thread could finish between the two and the last check counted the question. The
test now waits until the question's process record is gone (`sx_proc_info` fails), and the new test
`finished_not_ended` shows the two states (finished and not running, still counted; reaped, gone). The
code is the same at 2bda18c. After it: logout suite 9 of 9 in 8 runs under valgrind and in the whole
ctest.

## S54 - mcp_app: the client of a program that shuts down at once - FIXED 2026-12-05

CI run 47442178155: `shutdown_tests` started sintranx with `--open Shutdown` as SYSTEM, nobody else
logged in, and connected an MCP client to it. That shutdown asks nothing and ends the program at once,
so the client's first request (`notifications/initialized`) could find the server gone:
`RemoteDisconnected`. The case only checks the exit code; the test now starts that program with no
MCP client. The program is right to end there.

## S55 - gfx_nd100_send is out of the build: GFXSEND.PROG cannot be made without Norsk Data code (open, 2026-12-05)

The test ran `src/gfx/nd/GFXSEND.PROG` (GFXSEND.PLNC with the graphics library SXGFX.PLNC) on
nd100x in sintranx and checked the picture and the printed lines. The program was made with the
real PLANC-100 F, BRF-LINKER and PLANC-1BANK, so it was taken out of the repository and its history
before the repository went public (owner, 2026-12-05). The test is under `SX_GFX_ND_PROGRAMS` in
`tests/test_gfx.c` and not built. Missing, measured with nd-lang's `planc` on 2026-12-05:
`--target 100` refuses SXGFX.PLNC (an inline assembly line, line 356; CONVERT between REAL and
other types, lines 414-417) and GFXSEND.PLNC (start values, lines 87-90), and nd-lang has no
ND-100 linker (a :PROG needs the real BRF-LINKER and PLANC-1BANK). Comes back when nd-lang can
build GFXSEND.PROG; `src/gfx/nd/build.sh` and the sources stay.

## S56 - gfx_nd100_send_two is out of the build: the same GFXSEND.PROG (open, 2026-12-05)

Two GFXSEND.PROG runs at once on nd100x. Out of the build for the same reason as S55 and comes
back with it: nd-lang `planc` support for SXGFX.PLNC (the inline assembly line, REAL conversions)
and for GFXSEND.PLNC on ND-100, and an ND-100 linker.

## S57 - gfx_nd500_send is out of the build: GFXSEND.DOM cannot be made without Norsk Data code (open, 2026-12-05)

The test ran `src/gfx/nd/GFXSEND.DOM` on nd500x in sintranx. The domain was made with the real
PLANC-500 G, ND Linker B01 and PLANC-LIB, so it was taken out of the repository and its history
(owner, 2026-12-05); the test is under `SX_GFX_ND_PROGRAMS`. Missing, measured 2026-12-05:
nd-lang's `planc` refuses SXGFX.PLNC for ND-500 (inline assembly, line 358), and GFXSEND's
OUTPUT calls need a run-time library of our own beyond the two routines in
`tests/data/PLANCRT.s`. Comes back when nd-lang can build GFXSEND.DOM.

## S58 - CHATRT:MODE stops at RT CHATSER: no RT program runs in sintranx (open, 2026-12-06)

Run 2026-12-06 (pins ndmonlib f149ed8, nd100x 1bd60f4; root a copy of `/tmp/ndchat-sx` with CHATSV,
CHATLIB, XMP-100-1-B02, MON-CALL-1B-A00, PLANC-1BANK-I01 and ndchat's CHATRT:MODE, F00 changed to I01).
The job's loader part gives lane 2's lines one for one (nd-lang
`docs/measurements/rt-commands-lane2-2026-12-06.md` sections 4 and 5), then `@RT CHATSER` stops by name:
"running RT programs is not in ndmonlib yet" (plan-xmsg 5b step 5; ndmonlib BUGS M74). The job then runs
`@LIST-RT-DESCRIPTION CHATSER` (CHATSER never started, START ADDRESS 41102B as lane 2) and `@CHAT-MON`,
which was not in that root (NO SUCH FILE NAME), so its SET-NAME line gave ILLEGAL COMMAND and ndmonlib
ended the job. When a stop happens inside a loader part of a job, the job's next loader lines run as @
commands (the first gives ILLEGAL COMMAND, and ndmonlib aborts the job as SINTRAN III does). What a
sintranx stop inside a job should do instead is sintranx's choice, and that choice is not made yet. Measured
since (nd-lang `docs/measurements/rt-start-lane2-2026-12-06.md` section 4, run RTL6): on lane 2 a loader
error inside a job (LOAD of a file that is not there) ends the loader too, and the job's next line goes to
the command processor (XYZZY: ILLEGAL COMMAND, BATCH JOB ABORTED), the same as sintranx does after a stop;
ndmonlib 6c0572e prints that error itself. An `@` line inside the loader part is a loader line on lane 2
(`@cc`: AMBIGUOUS COMMAND, the loader stays). Step 5: ndmonlib 6c0572e hands RT to a host (MonRtHost) and
nd100x 46a9447 loads a segment as RT starts it (nd100_run_load_rt). The job's long `@cc`
lines give "CC: not done: more or longer parameters than were measured".

2026-12-06, later (pins ndmonlib f8ad710, nd100x 1be2a95): sintranx is the RT host now (`subsys/nd100`
`sx_nd100_rt_subsystem`, nd100.h): RT runs the program on an ND-100 CPU of its own, on its own thread,
through sx_program_start (a task-list record), with a session that has no terminal
(MonSession.rt_program). Its device-1 output goes to terminal 1's window, as lane 2 measured with the
console logged in (ndmonlib f8ad710: 1B error 5, 122B -1, 123B back at P+1; the cases not measured stop by
name, ndmonlib BUGS M75), and each line is copied to `(SYSTEM)NAME:SLOG` marked
`[sintranx: copy of console output]`; why it ended, when not by itself, goes there marked `[sintranx]`. At
its end mon_rt_ended gets its registers; ABORT sets its stop flag. Test `run`/`rt_programs`: the lane-2
BRFs of REGSA, DEV1A and DEV1B (tests/data/README.md), RT-loaded with lane 2's dialogue, print lane 2's
lines (REGSA all 0, then 000011 000022 000044 000033 000064 000055; DEV1A `S 000101 N 000005`; DEV1B
`177777 177777 S 000102 N 000005`). Still open here: CHATRT:MODE with CHATSER on the new host, and
LIST-RT-DESCRIPTION of a started program (ndmonlib M74). Fixed since: ABORT now returns only when the
program's thread has called mon_rt_ended (`sx_nd100_rt_wait_aborted`, called after each command line),
so it is PASSIVE at once as lane 2 showed (RTL4); test `rt_programs` with LOOPA (tests/data/README.md),
which failed `running == 0` straight after ABORT before the change. Lane 2 run RTL7 (nd-lang
`docs/measurements/rt-list-description-lane2-2026-12-06.md`) showed the same for a program that was running
(LOOPA, ACTIVE): PASSIVE straight after ABORT.

2026-12-06, the chain with the real install files (`NDCHAT-INSTALL-2026-09-02.img`: CHATSV and CHATLIB BRFs,
CHAT-MON:PROG, CHAT:PROG; XMP-100-1-B02, MON-CALL-1B-A00, PLANC-1BANK-I01; ndchat ee7fec4 CHATRT:MODE with
F00 changed to I01, as lane 2 run RTL3): the job RT-loads CHATSER, `RT CHATSER` starts it and it prints
`CHATSV: room open, port 1 command 3 trunk 4` (lane 2: ports 9, 10, 11 - port numbers are ndmonlib's own),
its characters mixed one by one with CHAT-MON's start text on terminal 1 (how SINTRAN III mixes an RT
program's output with a terminal program's was not measured). Stops met and closed in ndmonlib, each
measured first: XSNSP from a port that is not a connection port (MONYD, ndmonlib d5e06ec), XFRCV with a
current message (MONYE, MONYF, ndmonlib 01be728). With ndmonlib 01be728 (pin not moved here yet: the
sintranx suite has not run on it) the next stops are: CHAT-MON's SET-NAME printed `xmpfrea st = 16907`
and, after START-TRUNK 102, `XROUT: still holds a letter it could not answer`; CHATSER ended at
`XROUT: service 000B is not built` (XFSND T 002014B, X 1: a letter with byte 1 = 0 to XROUT). Not
analysed yet: the RT program has no MON-LOG in sintranx, so what CHATSER sent cannot be read; an RT
MON-LOG is the next step. LIST-RT-DESCRIPTION of a started program still stops by name (ndmonlib M74);
RTL7 gives its LAST STARTED forms (SECS from 3 s, then MINS and SECS) and the ACTIVE line.

2026-12-06, later (pins ndmonlib 6f4f10e, nd100x 906f4a7; root a copy of `/tmp/ndchat-sx` with the files above
and ndchat ee7fec4's CHATRT:MODE - the install floppy's own CHATRT.MODE is the older file with one more empty
line, which stops the RT LOADER at "an empty line at the * prompt (not measured)", so the floppy copy is not
the one lane 2 ran). The chain runs to its end: `RT CHATSER`; CHAT-MON SET-NAME prints `this machine is now
FJELL` (`xmpfrea st = 16907` does not show any more), START-TRUNK 102 and 103 `trunk added`, LIST-TRUNKS
`102 unknown`, `103 unknown`, as lane 2. Closed on the way, each from the CHATSER MON-LOG read call by call:
the trunk letters to D102/D103 come back whole with XRUKS (ndmonlib f8dfe2c, lane 2's trace); CHATSER's XFRCV
on its own port 1 gave XEIPN (-22) once CHAT-MON had ended, because the RT program's session had terminal 1's
background program as its XMSG task, so CHAT-MON's end closed CHATSER's ports - an RT program is now a task of
its own (ndmonlib 6f4f10e; COSMOS Programmer Guide chapter 1; on lane 2 CHATSER kept its ports). CHATSER then
waits as lane 2 showed it (XFRCV on its three ports, MON 267B with a wait, MON 11B, again), and retries its
trunk letters on that timer. Two CHAT:PROG clients talk: SYSTEM on terminal 1, then a GUEST desktop session
(lock, log in as GUEST) with CHAT on terminal 3; each sees the other's line (pictures in
`docs/images/programs-2026-12-06/`). Still open:
- the installed CHAT:PROG asks GetUserName for directory 0, user 0 (X = 0, its second call, no ExecutionInfo
  before it), so as GUEST it names itself SYSTEM and the room refuses `nickname 'SYSTEM' is taken`; `/nick
  GUEST` then joins. That is the program (the fix is ndchat source fault SF4, not in this binary), not sintranx.
- CHATSER prints `SV: DROP text past end` on terminal 1 after each of its own trunk letters to `D900`
  (sintranx's own system number) comes back XRUKS: its letter's body declares 25 text bytes (`32 00 00 19`
  `SYSTEM/LOBBY GUEST/LOBBY`) but its XFWRI wrote 28 bytes (4 + 24). Measured on lane 2 (2026-12-06,
  CHATSER from the same install files, two CHAT clients in LOBBY): lane 2 prints it too, 4 lines per batch on
  terminal 1 only, batches about 60 s apart, none with one client and none after both quit. So it is CHATSER's
  own behaviour, nothing for sintranx to fix. Not yet compared: the count per batch and the timing in sintranx.
- CHATSER's console output goes to terminal 1 and lands on top of the CHAT screen there (RT device-1 output to
  the console was measured). Lane 2 does the same (measured 2026-12-06): the RT program's bytes go out at once at
  CHAT's cursor, with no hold, no redraw and no log; CHAT does not repaint after it. Matches sintranx.
- LIST-RT-DESCRIPTION of a started program still stops by name (ndmonlib M74).

## S59 - rt_programs under valgrind: the @ prompt lands inside REGSA's first output line (open, 2026-12-06)

CI run 47623873908 (commit dd6d3b9, job "Unit tests, real run, valgrind", test memcheck_unit_run): suite
`run`, test `rt_programs`, test_run.c `first` failed. The screen after `RT REGSA` read `0` on one line and
`@00000 000000 000000 000000 000000 000000` on the next: the shell's `@` prompt was written after the RT
program's first character, so the wait for `000000 000000 000000 000000 000000 000000` never matched. The
same job passed on c7d1b86 (76 of 76). How SINTRAN III mixes an RT program's console output with the
command processor's prompt was not measured (S58), so neither the order sintranx should give nor a fix is
known; whether the pin move to ndmonlib 6f4f10e (an RT program as its own XMSG task; REGSA makes no XMSG
call) changed the timing is not checked. Next: measure on lane 2 what the console shows when RT starts a
program that writes at once, then make the test wait for that.

Again in CI run 47916387525 (commit c135446, pins ndmonlib 9c714c1, nd100x 3734a62): the screen read `0`
then `@00000 000000 000000 000000 000000 000000`, the same split. The `ERROR 24 AT 1010; ILLEGAL
INSTRUCTION` in that log is not REGSA's: it is the expected text of another test in the same suite
(test_run.c, the illegal-instruction case), printed as its fault text. Run locally out of tree on the
same commit, `--suite run rt_programs` passed plain and under valgrind (1 of 1), so it depends on timing.
The order on lane 2 is in nd-lang `docs/measurements/rt-start-lane2-2026-12-06.md` section 2: `@RT REGSA`
then `@000000 000000 ...` - the prompt first, the RT program's output after it on the same line. Why
SINTRAN III gives that order (device 1 reserved by the terminal's background program, the command
processor's prompt written before the RT program runs, or priorities) is not known, so the fix is not
built: next, measure an RT program that writes several lines at once while the terminal waits at `@`.

2026-12-09: memcheck_unit_run failed once in another session's run with 4 tests in parallel and passed run
alone; that failing output was not kept, so whether it was this split is not known. Tried to make it fail
again on b11958b (own build dir, Debug): one full `ctest -j8` (89 tests) and three `ctest -j8 -L memcheck`
runs (35 tests each), load average 2 to 4.5: memcheck_unit_run passed all four times (126 to 157 s). Cause
not found; still open.

Again 2026-12-09 in CI runs 48388313565, 48391294340 and 48392665575: the screen read `0`, then
`@0000 000000 000000 000000 000000 000000`. rt_programs now waits for each RT program's end and reads
what it printed from its NAME:SLOG (every device-1 line, written before the program counts as
ended), so the test no longer depends on where the prompt lands. The order itself is still open:
lane 2 gives the prompt first; sintranx can give a character of the program first.

## S60 - FTN-2090I reads the keyboard but nothing is echoed (fixed 2026-12-07)

Reported by the owner. Cause found (reproduced 2026-12-07): FTN-2090I never sets echo itself (its calls are
2B OutByte, 113B, then 1B InByte on terminal 1; no 3B, 4B, 503B, 16B/17B). The program run before it on that
terminal, PED-ENG-J, ended with MON 3B SetEcho A=-1 (no echo) and 4B SetBreak 0. ndmonlib keeps echo and
break per session in `MonSession.terminals[]` (src/support/mon_terminal_state.c) and nothing puts them back
when a program ends: `mon_terminal_state_reset()` has no callers. FTN alone echoes; PED, EXIT, then FTN does
not. NOT MEASURED: what SINTRAN III does with 3B/4B settings at program end. Next: a lane-2 probe (program A
sets 3B -1 and ends, program B reads with 1B; is the key echoed? the same for 4B), then the fix in ndmonlib
(the terminal settings back to SINTRAN's at program end), a unit test that fails first, the 3B/4B YAMLs,
and a pin move here.

Fixed: measured on lane 2 (nd-lang docs/measurements/terminal-settings-program-end-2026-12-07.md): 3B -1 and
4B 1 do not outlive the program, ended by 0B or ESCAPE. ndmonlib 36851e8 `mon_terminal_program_end`, called
by nd100x 479a0c0's run library at every end (test_run_console: the echo after ECHA failed first). Still NOT
MEASURED: at the end or at the next command line; ND-500 programs (nd500x does not call it). ndmonlib M82.

## S61 - ESCAPE in FTN-2090I writes a dump file instead of just ending the program (fixed 2026-12-07)

Reported by the owner: ESCAPE while FTN-2090I waits in MON 1B (P=013477) prints `[STOP] User break (ESCAPE)`
and writes `FTN-2090I-001:DUMP`. Cause found: ndmonlib's 1B, 310B and 503B handlers stop the program with
`mon_request_halt("User break (ESCAPE)")` (mon_1B_InByte.c:237, mon_310B_In8AndFlag.c:132,
mon_503B_InputString.c:401); the nd100x run library treats every MON stop as a crash and dumps it
(nd100_run.c:385-388); sintranx prints it as a stop (src/subsys/nd100/nd100.c `tell_end`). SINTRAN prints
`USER BREAK AT <address>B` and gives the @ prompt back, with no dump (nd-lang
docs/measurements/nd100-compilers-shell-2026-11-30.md, lines 434 and 1620). Fix: a user break is its own kind
of end in ndmonlib and the run libraries (nd100x, and nd500x if it has the same path), never dumped; sintranx
prints SINTRAN's text. NOT MEASURED: which address SINTRAN prints when ESCAPE hits a program waiting in 1B
(the MON instruction 013477B or the return 013500B) - lane 2 settles it.

Fixed: lane 2 printed `USER BREAK AT       1B` for MON 1 at 1B: the MON's own address, 8 characters
right-aligned. ndmonlib 36851e8 sets MonContext.user_break; nd100x 479a0c0 ends the run as
ND100_RUN_USER_BREAK with no dump and the address in Nd100RunResult.at; `tell_end` gives SX_END_USER_BREAK
and the shell prints CR LF, the text, CR LF, then the prompt (test nd100_user_break failed first). ND-500
programs: not changed, not measured.

## S62 - CONNECT-TO to another sintranx stops: a secure XSLET to another system is not measured (fixed 2026-12-08)

ctest `link_app` (tests/test_link_app.py): two sintranx on 127.0.0.1, SXA (100) listening, SXB (901)
connecting, each naming the other in the key "link" of SINTRANX/settings/XMSG.json (net/xlink.h). The TCP
line and the link come up. On SXA, `COS-CONN-TO-E02 SXB` (the real Norsk Data program) then stops:

    [STOP] 200B XMSGFunction: XROUT: a secure XSLET to *TADADM on system 901: not md
    [STOP] at P=120455: A=000000 D=000000 T=003014 X=000001 B=004561 L=005155

ndmonlib XROUT (src/support/mon_xrout.c `forward_remote`) forwards only the XSLET measured by nd-lang probe
MONYQ (XFROU alone: frame flags 86h, role E4h); COS-CONN-TO sends its letter to *TADADM secure, and what
SINTRAN puts on the line for that, and what comes back, was never measured. Settled by: lane 2, two
SINTRAN III systems linked, the real CONNECT-TO measured byte for byte on the line (PLAN.md Phase 2, the
lane-2 items), then ndmonlib builds that case. Until then `link_app` stays red; nothing is worked around.

Fixed 2026-12-08: measured by nd-lang (`docs/measurements/connect-to-remote-lane2-2026-12-08.md`, two linked
lane-2 SINTRANs, every frame of the real CONNECT-TO). ndmonlib 35d42ff, c110891, 704c26c and 360dd04 build it: the
secure letter is forwarded as the non-secure one; the remote XROUT takes -2 naming its own XMSG name;
TADADM answers a letter from another system without reading it; XMCSM is the size of the message's buffer
both ways (0400h, 0108h, 0008h on lane 2 against CONNECT-TO's 1024, 264 and 8-byte buffers), so TADADM's
28-byte answer fits over the 13-byte TAD open; roles 40h and 54h are received as T 1 and T 3; a message from
the other system wakes a background program's port as a local one does; a high-priority one is queued at
the head. `link_app` passes both ways (SXA -> SXB and SXB -> SXA: log-in, WHO-IS-ON, LOGOUT, back to @).
Still open in ndmonlib (BUGS M79): this side sends role 00h/94h and frame flags 82h where lane 2 had
40h/54h and 92h/96h (what sets those is not measured; the receiver gives the same types). A letter to a name
nobody holds on the other system now comes back as measured (ndmonlib d70815b, libxmsg ca85f9e): `link_app`
first runs CONNECT-TO into SXB before its START-TADADM and sees "Remote terminal access not running on SXB"
and the C-T: prompt, as lane 2 printed it.

## S63 - TADADM's FD poll to a partner on another system: 57.00-57.07 s here, 57.10-57.20 s on lane 2 (open, 2026-12-08)

Built: tad/tad.c steps ndmonlib's `mon_tadadm_service_tick` (TADADM's HOLD loop, 19 HOLDs of 3 s between
FDs to a TAD whose partner is on another system; nd-lang `docs/measurements/tadadm-fd-step-lane2-2026-12-08.md`)
on the kernel thread, from the host's own thread every SX_TAD_TICK_MS (100 ms) with SDL_GetTicks, or a
test's clock (`sx_tad_set_clock`). Unit test `tad_hold_loop_clock` (fake clock, no sleeping).

Measured 2026-12-08 through a TCP relay between sintranx (200, LANEB) and the real SINTRAN III on nd100x
(100, LANEA), the set-up of ctest `link_real_app`, the real CONNECT-TO logged in on TAD 768 and idle for
130 s: sintranx sent `00 00 00 02 FD 00` (6 bytes, XMSG frame 82h/94h, as the other letters of M79) at
host times 111006.957, 111063.953 and 111121.022 (the last after LOGOUT, as on lane 2); gaps 56.996 s and
57.069 s. Each was answered by the real side 100 ms later with its 3-byte acknowledgement of the same
sequence number, and WHO-IS-ON after the 130 s still listed `768  SYSTEM`. Lane 2 measured 57.10-57.20 s:
there the sends inside the walk take time on the machine; here the model gives exactly 19 x 3 s, and the step
is up to 100 ms late. Whether the 0.1-0.2 s difference matters to anything is not known. Settled by: ndmonlib
building the walk's own time (ndmonlib BUGS M79), or a measurement showing it does not matter.

**Built** in ndmonlib e653070 (pinned here): measured on lane 2 (nd-lang
`docs/measurements/tadadm-fd-xfwtf-lane2-2026-12-08.md`), the FD's XFSND 121014B returns 1 ms after the other
system's acknowledgement datagram (0.19-0.20 s after the call) and the next 19 HOLDs count from there.
ndmonlib's tick now waits for the acknowledgement on the link and starts the next HOLD at its time (test
`tadadm_service`, failed first).

**Run again 2026-12-08** against the real SINTRAN through a logging TCP relay (sintranx built from f4d49cd,
ndmonlib e653070; the set-up of ctest `link_real_app`, only the real CONNECT-TO into LANEB, logged in on TAD
768, 260 s idle, LOGOUT): five FDs sintranx -> real at host times 614.163, 671.365, 728.477, 785.682, 842.858
(the last after LOGOUT). Gaps on the wire: 57.202, 57.112, 57.205, 57.176 s (lane 2: 57.10-57.20; 57.187 and
57.189 in the xfwtf run). The real side's acknowledgement of each came 0.100-0.101 s after the FD; from it to
the next FD 57.102, 57.012, 57.105, 57.075 s, so 19 x 3 s plus 0.012-0.105 s of the 100 ms host tick (lane 2:
the next send 56.988-57.000 s after its return). What is left is the tick's lateness, up to 100 ms, in place
of lane 2's walk time; whether it matters to anything is not known. ndmonlib e20901c (pinned here) also polls a
TAD whose partner is on this system (measured on lane 2, every 57.000 s).

**Built 2026-12-08** (ndmonlib fa4b350, pinned here): the 100 ms poll is gone. ndmonlib's
`mon_tadadm_service_wake` names when the next tick is due: the millisecond the current HOLD ends, or "at the
acknowledgement" while the FD's XFSND (XFWTF) waits. TADADM's thread (tad/tad.c) waits exactly that long, and
the XMSG link (net/xlink.c, `SxXlinkSetting.on_input`) wakes it after each input, so the acknowledgement is
taken when it is read off the line. Tests: ndmonlib `tadadm_service` (failed first: drives the loop only at its
wake times, every wake on a whole 3 s, FDs exactly 57.000 s apart), sintranx `unit_tad` (`sx_tad_next_wait`
with the fake clock). The link thread still reads the line every SX_XLINK_POLL_MS (20 ms), so the time
ndmonlib records for an acknowledgement can be up to 20 ms late. Still to do: the relay rerun against the real
SINTRAN, more than 4 rounds, with the gaps written here.

## S64 - COSMOS file server: a case it stops by name stops the whole server, and the Services tool still says running (open, 2026-12-09)

Built: the service FASERV (cosmos/fa.h, row "COSMOS file server", record `SINTRANX/services/FASERV.json`)
hosts ndmonlib's `mon_fa_service` (ndmonlib 2d5bd01, its BUGS M90) on the one XMSG kernel, on the kernel
thread after every call (`sx_kernel_add_after`). Off by default; settings `token` and `conversation`,
both hexadecimal and both required: the token real servers used was 90BB (D102) and 9081 (D100), and how a
real server picks it is not known (ndmonlib BUGS M90), so there is no default. Test `unit_fa` replays
libxmsg's captured read (PATCH-FILE:OUT) and write (WRTEST1:OUT) through sintranx's kernel thread; every
server message equals the real D102's.

Open: when `mon_fa_service_run` stops a case by name (today the directory walk, the object entry words and
anything the five captures do not show), fa.c logs the text, keeps it (`sx_fa_stop_text`) and stops the whole
server, so *FA-SERVER is no longer named; the service manager has no way to hear that, so the Services tool
still shows FASERV running until SYSTEM stops it. Whether a real server keeps serving other conversations after
such a case is not known. Settled by: the cases built in ndmonlib, and a service manager call for a service that
ended by itself.

2026-12-11: the service manager part is built. `sx_services_ended` (services.h) marks a running service stopped
and keeps the text (list: `ended: <text>`); fa.c calls it when the server stops by name, so the Services tool
shows FASERV stopped and SYSTEM can start it again. Tests unit fa `fa_stop_by_name_shows_stopped` (a session
message from another port than the client's; failed without the fa.c call) and unit services `service_ended`.
In the ndmonlib pin 5fb0a89 a case not built inside one conversation already ends that conversation only
(mon_fa_service.c conversation_end); the whole server still stops on: a message of another type on the named
port or a session port, a session message from another port, XROUT's XSNAM status. Still open: those cases,
measured on real SINTRAN and built in ndmonlib.

## S80 - COS-CONN-TO-E02 stops at its start with GetTerminalMode (306B) - FIXED 2026-12-12

`connect_to_app` run by hand (SX_COS_CONN_TO_PROG set; ctest says NOT RUN without it) on sintranx 96da83d +
this round: after `COS-CONN-TO-E02 LANE2` and the version line the program stops with
`[STOP] GetTerminalMode (306B) from an RT program or on a terminal other than 1 ...` at P=131173. ndmonlib
mon_306B_GetTerminalMode.c (pin 5fb0a89) stops for an RT program or a terminal other than 1. Which of the two
holds for the test's terminal is not checked yet, nor which commit changed it (D14, 3f5fd35, gave terminal 1 to
the console window). Every CONNECT-TO test (connect_to_app, connect_to_commands_app, link_app, PLAN G9) depends
on it.

Cause (2026-12-12, read in the code and run again on nd100x 29d5f8d / ndmonlib d12a6c2): the terminal, not RT.
The stop shows T=1 (its own terminal), and the test's window is a terminal session (run.c session_init_call),
never an RT program. Since 3f5fd35 (PLAN D14) that function gives every terminal window, when the console
window exists, the first free terminal other than 1 (what the first window got before it was not run again). The window must not get terminal 1 (owner decision on D14), so the fix is ndmonlib's: 306B on a
terminal other than 1, measured on lane 2. Sent to the ndmonlib MON-calls lane 2026-12-12. Not hidden any
more: the Makefile exports SX_COS_CONN_TO_PROG from src/local.mk, so `make test` runs connect_to_app (red)
where the program file is; CI has no local.mk and skips it (exit 77).

2026-12-12, pins nd100x 6e7846b / ndmonlib 3388208 (306B on other terminals built): the program now prints
CONNECTION ESTABLISHED and TAD LOGICAL UNIT NO: 768, then stops at the next call with the same check:
`[STOP] UserControl (260B) from an RT program or from a program on another terminal`, P=131256, A=156 D=1
T=1 (ndmonlib mon_260B, terminal_no != 1). Sent to the ndmonlib MON-calls lane. connect_to_app,
connect_to_commands_app and link_app stay red until 260B is built; G9's CT8 test waits on it too.

## S65 - The @ line editor: three parts of SINTRAN's EDIT not ported (open, 2026-12-09)

The @ prompt runs a port of S3IMED EDIT 026060 (`shell/line_editor.c`, owner decision 2026-12-09).
Three parts are not ported because what they do, or where their input comes from, is not known:

- **The 105th byte of a line.** CREAD and CWRIT (027257) check the index against 150 (104): at 150
  a text is printed through B-35 and a CR is stored. Which text, and where the CR goes, was not
  read. sintranx keeps at most 103 characters and refuses (does not store, does not echo) a
  character past that.
- **A display terminal.** CTRL-A, CTRL-Q and CTRL-W rub out with BS SP BS on a display terminal
  and print `^`, `_` CR LF and `\` on other terminals (VDUTT 026655: terminal word -17 bits 13 and
  14). Lane 2 terminal 1 is not a display (vectors V2, V3, V8). What sets those bits for a TDV 2200
  (the window's type 103) is not known, and ndmonlib does not keep that word. sintranx windows use
  the measured lane-2 form; the display form is ported and tested but not switched on.
- **Lower case kept.** ETCI (027160) keeps lower case only when terminal word 3 bit 5 and word -22
  bit 7 are both set; what sets them (a TERMINAL-MODE form) is not known and ndmonlib does not keep
  those words. sintranx always changes a-} to A-] (measured V4 for the default).

Also not measured: the terminal driver's echo of the character read after CTRL-O, -P, -V, -X, -Z
(sintranx echoes a printing character, as for a typed one; with CTRL-V that character then shows
twice, once from the driver and once from EDIT's TCO 026527). Settled by: lane-2 probes with these
keys, and reading 027257-027311 and the terminal-mode commands that set the three bits.

Measured on lane 2 at the @ prompt and built in ndmonlib 135021d (BUGS M114; nd-lang
docs/measurements/at-prompt-edit-lane2-2026-12-10.md), 2026-12-10:

- The 105th byte: the same as in MONED - the byte is cut, the line starts again, `
TOO LONG STRING
`
  before RETURN's CR LF (RETURN as the 105th byte: CR LF, the message, the empty line); CTRL-A and CTRL-Q
  after a cut print the message first. In ndmonlib behind MonLineEdit.cut_long; sintranx does not set it yet
  and still refuses past 103 characters.
- The display form: bits 13 and 14 of the terminal type word SET-TERMINAL-TYPE stores (166147B, TDV 2200/9S
  25 NOTIS, gave BS SP BS; the model number `,103` gave the word 103 and `^`). ndmonlib
  `mon_edit_display_type(type)`; sintranx's windows still use the lane-2 terminal-1 form.
- The echo after CTRL-O, -P, -V, -X, -Z: the driver prints nothing for the character read (CTRL-V a printed
  only `A`). Fixed in the ndmonlib editor; sintranx gets it with the pin.
- Lower case kept: TERMINAL-MODE NO, TERMINAL-MODE YES (the driver then makes the echo upper case) and type
  166147B all gave upper case in the line. Word 3 bit 5 is 5TERM, set on every terminal; what sets word -22
  bit 7 is still not known.

FIXED 2026-12-10 in sintranx for the cut and the display form (ndmonlib pin 135021d): `sx_editor_begin` sets
cut_long, a key after a cut that was not measured ends the line with SX_EDIT_STOP and the shell prints
ndmonlib's not_measured text by name and does not run the line, and each line takes the display form from the
own terminal's type word (`sx_editor_set_display_type`, `sx_session_terminal_type`). A character typed with the
cursor moved inside the line by the PC keys is put in at the cursor by sintranx (EDIT with cut_long writes
only at the end). Unit tests shell shell_cut_at_105 (rows A3, A4, C1), shell_cut_not_measured_stops,
editor_display_type; each failed before. Left: lower case kept (PLAN C3).

## S66 - The task manager cannot end a program (fixed)

Fixed in sintranx 1e37615: a click chooses a row, Delete ends the program (test ui_app task_manager).

Found using the desktop through the MCP window tools: start QED in TERM 1, open the Task manager.
QED.PROG is listed, but the window takes no click, no right click and no key (`main.c`
`mouse_down` has no branch for `SX_CONTENT_TASKS`, the window is "a text list, no keyboard" in
`wm.h`). A program can only be ended from its terminal (ESCAPE) or by closing that terminal.
Settled by: rows that can be chosen and an End button (or a named action), built as a program
window or in `draw_tasks`, with an MCP test that ends a program.

## S67 - The file browser opens only :SYMB, :TEXT and :PLNC in the editor (open, 2026-12-09)

A double click on a text file of another type - `COS-START-E04:MODE`, `LINKER-B01:HELP`,
`S3-CONFIG-E00:CNFG` - does nothing and says nothing (`files.c` `is_text`). Which types count as
text is the owner's choice. Settled by: that list decided, and a note in the Details panel when a
file is neither a program nor a text.

## S68 - File browser: no refresh, unsorted new files, cut details (open, 2026-12-09)

- A file made while the browser is open (CREATE-FILE NOTE:SYMB in TERM 1) shows only after
  another user is clicked and the first one again; it is then the last row, after XKATTEJAKT,
  not in name order.
- The Details panel cuts its lines at the window's edge: "Own RWA-D Friend RWA",
  "Pages: unknown: the" (window 960 x 480, the default size).
Settled by: a refresh when the window is clicked or gets the focus, the order checked against
LIST-FILES on lane 2, and the details wrapped.

## S69 - Users: the Pages field is ignored by Create (fixed 2026-12-13)

Name TESTER, Pages 100, Create: the user is made with 0 reserved pages and the note says only
"User TESTER created."; the pages count is used by Give space. Settled by: either Create gives
the pages too or the field says it belongs to Give space (owner's choice).

Fixed: SINTRAN decides it, so no owner's choice was needed. CREATE-USER takes a name only
(ND-60.128.5 page 68, format `@CREATE-USER [directory-name:] user-name`; lane 2, nd-lang
docs/measurements/sintran-command-lines-2026-12-02.md: the new user has 0 of 0 pages and more
parameters are passed over); pages are given with GIVE-USER-SPACE. The window now has two rows:
"Name:" with Create, Delete and Clear password, and "Pages to give or take:" with Give space and
Take space (src/apps/users_tool.c). Test unit layout users_pages_row (failed first: the pages
label and the Give space button were on the name's row).

## S70 - Remote LIST-FILES stops at a host file never opened: it has no creation date (fixed 2026-12-09)

`li-fi sxa(sys).` from SXB to SXA (tests/test_fa_link_app.py) ends with libxmsg -6 (no answer in
time). SXA's file server ends the conversation at the first file of the walk, by name:
`the walk entry's creation date: the file has no such date in its side file (put in by hand and
not opened yet)` (ndmonlib mon_file_walk_entry, BUGS.md M90; seen with `--mon-log 2`). The test's
SXFILE.TXT and BIGFILE.TXT are host files put in by the test and never opened. Their open count
is no longer the stop (ndmonlib bdbefa9: a file never opened was opened 0 times, owner's decision
2026-12-09); the dates are the next missing fact. The COPY-FILEs both ways are byte-equal.
fa_link_app stays red on this until it is settled. Settled by: the owner's rule for the dates of a
host file never opened through SINTRAN (the 2026-12-02 rule stores them at the first open only).

Fixed: the owner's decision 2026-12-09 - the first listing of such a file stores its dates as a
first open does. ndmonlib e5c9951: mon_file_info (FILE-STATISTICS, LIST-FILES and the file
server's walk entry) calls file_dates_sync, the same routine the first open calls, so the side file
gets ndfs.date_created, ndfs.last_read_date, ndfs.last_write_date and ndfs.host_created (the host
time 30 years back), and the created date does not change after that. The pin is at e5c9951
(74f70d0); fa_link_app passes, remote `li-fi sxa(sys).` included.

## S71 - unit_run shell_mode_job red since the ndmonlib pin carries the MODE port (fixed 2026-12-09)

ndmonlib d5157b9 ported MODE from SINTRAN III L07 step by step: in a job the input is switched
before the output parameter is fetched, so the OUTPUT FILE: of a MODE in a job is read from the
NEW file (vector Q1 of NDInsight re/command-processor/MODE-BATCH/TEST-VECTORS.md, lane 2). The
pin reached it with ce1d110 (bdbefa9 sits on top of it). tests/test_run.c test_shell_mode_job
still feeds the old form (TERMINAL as the outer job's next line) and fails at test_run.c:2221
(unit_run, memcheck_unit_run; master at 387af02 with pin ee63222 was green). A rewrite of the test
to the measured form is uncommitted in the shared checkout by another session and still fails there
(OUTPUT FILE: TERMINAL, then ILLEGAL COMMAND). Settled by: that test brought to the Q1 form and
green against the pin.

Fixed: the rewritten test still failed because the program in the job (ECHOPROG) closed the job's
file when it ended: ndmonlib's program end closed every file but the scratch file, so the inner
MODE got the same file number and read the ended file. On lane 2 a job's input and output files
stay open after a program in the job ends and after @CLOSE-FILE -1 in the job (nd-lang
docs/measurements/program-exit-open-files-2026-12-09.md); ndmonlib 36672d1 does the same. With the
test in the Q1 form, the ndmonlib pin at e5c9951 and the nd100x pin at a932406, unit_run passes.

## S72 - commands_console: SET-TERMINAL-TYPE 36,53 not refused, and a prompt read with the next line (fixed 2026-12-09)

CI run 48414739051 (commit 6c8858b, ndmonlib pin 34b3bf7): commands_console printed only an empty
line for SET-TERMINAL-TYPE 36,53 where lane 2 refused it as another terminal (YOU ARE NOT AUTHORIZED
TO DO THIS); the same run said "this console is terminal 36". The case is right: the console window
was terminal 36 (44B) itself, so it set its own type. Cause: a case ending at a question closes the
window and opens a new one (tests/test_commands_console.py), and terminal_close answered as soon as
the window was off the desktop; the reaper ends its SINTRAN session later (main.c terminal_end
"does not wait for its end"). When the new window's session was made first, terminal 1 was still
taken and ndmonlib's mon_session_add gave the next free number, 36. Reproduced on the old build: 1 of
15 runs of the test got terminal 36 and failed the same way.

A second race in the same test: the MCP tool run returned when the shell published the line's end
(sx_session_line_done), and the shell drew its `\r@` prompt only after that, so the prompt was
sometimes read as the start of the next case's output (LIST-RT-PROGRAMS without its prompt, then
LIST-INITIAL-COMMANDS starting with `\r@`; 1 of the same 15 runs).

Fixed: terminal_close waits until the terminal's session is off SINTRAN's list (main.c
s_terms_ending, host_close_terminal), so the window opened next gets terminal 1; the shell publishes
a line's end once the next @ prompt is on the screen (shell.c line_open), so run's answer includes
the prompt. With both, 15 of 15 runs of the test passed.

Found while checking the run suite under valgrind: shell_line in tests/test_run.c gave up silently
after 10 s; shell_session_commands then read the screen and USERS.JSON before CHANGE-PASSWORD had
ended (no pbkdf2 in USERS.JSON, 1 of 7 runs). It now waits up to 300 s for the line's end and fails
loudly after that.

## S73 - unit_ssh hung for 6 hours in CI: bytes typed during a program were lost at its end (fixed 2026-12-10)

Since 082f139 (ndmonlib pin 0c0037b) every CI build job ran into GitHub's 6-hour limit in "Unit tests,
real run, valgrind", in unit_ssh: ssh_line_drop and ssh_server waited for ever. Since ndmonlib e2a3d8b
every byte typed while a program runs goes into ndmonlib's terminal input buffer (72 bytes, as SINTRAN
III). The @ prompt reads sintranx's own console, so the bytes still in that buffer when the program ended
were never read. ssh_line_drop types `qCREATE-FILE LATE:DATA,0` RETURN `EXIT` RETURN while ECHO:BPUN
reads one byte: `q` was read, the rest stayed in ndmonlib, and the shell waited for a key that never came.

Lane 2 (SINTRAN III VSX/500 L, ND-100 probe TECH: prints ?, reads one byte with MON 1, writes it, ends),
with QSET-TERMINAL-TYPE,,6 RETURN GET-TERMINAL-TYPE RETURN typed in one go while it read: `?QQ`, then
`@SET-TERMINAL-TYPE,,6` and `@GET-TERMINAL-TYPE`. The rest of the line and the next line were kept, ran
at the next @ prompts, and were each echoed only when the @ read them (nd-lang
docs/measurements/type-ahead-2026-12-09.md).

Fixed: when a program ends, run.c (typeahead_back_call) takes the bytes left in ndmonlib's buffer
(mon_console_take_readahead) and puts them back in front of the console's keys (sx_console_unread).
ndmonlib 7b898b0 (d08439a) hands those bytes over without echoing them, so the @ prompt echoes them once,
when it reads them. Before that they were echoed twice: once when taken and again at the @.
ssh_line_drop now also checks the lane-2 output: `qq`, then `@CREATE-FILE LATE:DATA,0` echoed once, then
`@EXIT`. The check failed (double echo) before the ndmonlib change.

So that a hang fails in minutes: each unit suite has a ctest TIMEOUT of 300 s, and every test without a
limit of its own gets 600 s (src/CMakeLists.txt).

## S74 - ESCAPE during a MON 104B wait does not break the program (fixed, 2026-12-10)

Lane 2 (nd-lang docs/measurements/type-ahead-2026-12-09.md section 2 case f, probe TAH: B, a 104B wait,
E): WHO-IS-ON RETURN and then ESCAPE typed during the wait gave `USER BREAK AT 6B` and `@` at once, with
no E, and WHO-IS-ON was never echoed or run. In sintranx the program waited out its whole time and ended
normally. Test: mcp_app, type_ahead ("ESCAPE behind typed-ahead text did not break").

Cause, read in the code: ndmonlib's 104B waited with mon_clock_hold_call, which asks the run library for
ONE wait of the whole time. sintranx runs that wait on the program's thread (mon_wait_time), and the wait
ended early only when the run's stop flag was set. sintranx sets that flag only in nd100.c poll_break,
which runs between CPU instruction slices, and no slices run while the program waits. So the ESCAPE was
seen only after the wait.

Fix, the way SINTRAN III does it: its terminal driver looks at every typed byte when it comes in and calls
ESCAPE for the escape character (MP-P2-TERM-DRIV 054756B), so a waiting program is taken away at once.
(The ESCAPE routine itself is not in the NPL sources in NDInsight, SINTRAN/NPL-SOURCE and NPL-SOURCE-2,
so how it takes the program out of the time queue was not read; the lane-2 result above is the
behaviour copied.) Now a typed key wakes the wait: ndmonlib deb64f9 adds ConsoleIO.wait_for_input_until
and 104B waits with mon_wait_time_or_typed, which ends at once when a key is typed; the call is made
again, puts the bytes through the terminal driver (mon_console_poll_user_break), and an ESCAPE ends the
program with USER BREAK at the MON (the bytes before it thrown away); any other key, and it waits for the
rest of the time. sintranx gives the hook (run.c io_wait_for_input_until on
console.c sx_console_wait_keys_until, a condition wait woken by every key). Normal waits keep one wait of
the whole time. mcp_app passes; ndmonlib test_hold_104B_typed_escape.

The earlier try (20 ms slices through mon_clock_hold_call_until) was not kept. Of its four failing
ndmonlib checks, three expected one wait of the whole time, which the fix keeps. The fourth (a wait under
100 ms for 5 basic time units, no run library) could not be made again: that code is gone, and the slice
path with no run library waited at least its whole time in 30 rounds (ndmonlib
test_hold_until_whole_time). Its cause stays unknown.

## S75 - A program ended with ERROR 24: the lines around it are not SINTRAN III's - FIXED 2026-12-11 (rest: PLAN B9, P10)

Measured on the 86 stand-alone :BPUN programs (PLAN B3; nd-lang
`docs/measurements/bpun-standalone-b3-2026-12-10.md`). The ERROR 24 line itself is equal to lane 2's for
all 86, to the address. Around it, after `LOAD-BINARY NAME:BPUN`:

- lane 2: one empty line, the ERROR 24 line, two empty lines, `@`;
- sintranx: two empty lines, the ERROR 24 line, an empty line, `-- dump PROGRAM-nnn:DUMP --`, an empty
  line, `@`; and the dump file is written into the user's area. Lane 2 prints no dump line and writes no
  file.
- lane 2 then prints the error-device report (`ERROR * 15B:44B * ... * BAK01.<address>B`,
  `SINTRAN III Runtime System`, `Privileged instruction`) on its console, which is the error device
  there. What sintranx should do with it was not measured.

Settled by: the blank lines and the dump line made as lane 2's (the dump kept only where the owner wants
it, by a setting), and the error-device report measured and built.

Fixed 2026-12-11 (sintranx, nd100x 3d30037):

- The lines: an ND-100 fault's text now ends with an empty line of its own (`tell_end`, nd100.c), and the
  shell adds no line end before a text that starts with one (`program_said`, shell.c). The terminal now
  shows the command, one empty line, the ERROR 24 line, two empty lines, `@` - the same as lane 2. Test
  `run/shell_privileged_bpun` (failed first: two empty lines before, the dump line after). The `[STOP]`
  texts of sintranx's own stops also start with a line end, so they now have one empty line before them
  instead of two (not a SINTRAN text; no lane-2 counterpart).
- The dump: written as before. It is a deliberate feature (nd100x c547167 "A program that a fault ended
  leaves a dump", ndmonlib ba8f8b0 and `docs/dump-files.md`), so it was not removed. Only its line on the
  terminal is gone for an ND-100 fault: the name goes to the host log (`SDL_Log`). The file is still
  written into the user's own folder, which lane 2 does not do; where it should go is the owner's call
  (PLAN B7). ND-500 faults and monitor-call stops: see the last item.
- The error-device report, measured 2026-12-11 on lane 2 (SINTRAN III VSX/500 L, nd-lang
  `tools/image/lane2-commands.sh` with a telnet terminal, private pack copy; commands: SYSTEM
  SET-AVAILABLE on terminal 1, LANE2 logged in on terminal 1 and on terminal 39,
  `LOAD-BINARY CACHE-2063D:BPUN` typed on terminal 39, then WHO-IS-ON, waited 15 s): terminal 39 showed
  `@LOAD-BINARY CACHE-2063D:BPUN`, empty line, `  ERROR 24 AT  15221; PRIVILEGED INSTRUCTION`, two empty
  lines, `@`, and no report; terminal 1 (the console) showed nothing either. So the report is not printed
  for a program on another terminal; the B3 run saw it only because the program ran on terminal 1. Left:
  the report for a program on terminal 1 (its exact bytes were not kept by B3), PLAN B6.
- The report on terminal 1, measured 2026-12-11 (nd-lang
  `docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md`): after the next `@`, CR LF,
  `ERROR   * 15B:44B * YYYY-MM-DD HH:MM:SS * BAK01.<address>B`, `          SINTRAN III Runtime System`,
  `          Privileged instruction`, each ending CR LF, and no `@` after it. Built: the shell prints it on
  terminal 1 for ERROR 24 PRIVILEGED INSTRUCTION (`sx_session_error_report`, run.c); test
  `run/shell_privileged_bpun_console` (failed first). The reports of other faults: PLAN B9.
- ILLEGAL INSTRUCTION on terminal 1, measured 2026-12-11 (nd-lang
  `docs/measurements/error-device-report-faults-lane2-2026-12-11.md`, probe ERDA): the same report with
  `15B:42B` and `Illegal instruction`. Built in `sx_session_error_report`; test
  `run/shell_illegal_bpun_console` (failed first: no report). Outside segment bounds (15B:16B, a fourth
  line `Page number...........<n>B`) is measured there too. Printed since 2026-12-18 for an RT program that
  ends on a page fault outside its segments (sintranx d244a98, nd100x 5b26c4a `Nd100RunResult.fault_pgs`;
  nd-lang `docs/measurements/rt-loader-ueseg-lane2-2026-12-18.md` runs UE1, UE3, UE5; test
  `run/rt_outside_segment`), on the console, P at the faulting instruction. Still not printed for a
  background program on a terminal (nd100x prints no ERROR 14 line there), and not measured for an RT program
  started from another terminal or after SET-ERROR-DEVICE.
- The dump line after an ND-500 fault and after an ND-100 or ND-500 monitor-call stop is gone too (owner
  2026-12-11: users see no dump, as on SINTRAN III; the files go to a dump folder, ndmonlib B7): the name
  goes to the host log. Test `run/nd500_fault` (failed first). PLAN B8.
- A :BPUN or :PROG that cannot be loaded no longer shows the host path: nd100x 3d30037 says
  `Could not load the :BPUN file - not running.` (and the same for open, :PROG, Bank 2, page tables, no
  start address; nd100_run.c and nd100x_shell.c). Test `run_end` in nd100x (failed first). nd500x still
  has the path in its DOM load refusals (`src/mon/nd500_run.c` check_linked_segments and
  nd500_run_stage_dom_to): PLAN P10.
- The dump file's place, closed 2026-12-11 with the pins at nd100x aa6fca7 and ndmonlib 30d355f (ndmonlib
  590a44b, PLAN B7): a fault's dump is written to `<root>-DUMPS/<USER>/NAME-nnn.DUMP` beside the root, not into
  the user's area. Seen headless (`LOAD-BINARY CACHE-2063D:BPUN` on a root copy: the screen as lane 2's, the
  dump in `root-DUMPS/SYSTEM/CACHE-2063-001.DUMP`). Tests `run/nd100_fault`, `nd500_fault`,
  `shell_privileged_bpun`, `shell_privileged_bpun_console`, `shell_illegal_bpun_console` failed first (they
  looked in the user's folder) and now check the new place; the tests' `remove_tree` also removes the dump
  folder, which they left in /tmp before.
- The report ndmonlib leaves for the error device (65B ErrorMessage and the other callers of
  `mon_error_report_set`) from a program on a terminal other than 1: until now printed nowhere
  (`sx_session_take_mon_report`, run.c, "printed nowhere"). Lane 2 printed only the text on the program's own
  terminal 39 and the block, with BAK02.10B, on the console (probe QERB; new-planc
  `docs/measurements/test-system-layout-2026-12-13.md`, question 41). The owner's answer to question 41
  (2026-12-22): the console window shows it. Built 2026-12-22: the report goes to terminal 1's output (the session
  on terminal 1, or the console window's kept screen when none has it), and the program's own window keeps only its
  own text. Test `run/error_report_to_console` (failed first: the console's screen did not have the block). Not
  measured: whether lane 2 prints it on the console at once or after the console's next `@`. Unchanged: ERROR 24
  from a program on another terminal has no report anywhere, as lane 2 (`sx_session_error_report`).
  Still printed nowhere: a session with no terminal.
- 2026-12-23: a window that took terminal 1 because no console window was set (the desktop's only terminal) now
  shows the block too, both ndmonlib's report and the ERROR 24 block (`on_terminal1` in run.c). Before, it was
  printed nowhere: FILE-MAN-EN-C00, DEBUGGER and DEBUGGER-F01 showed "ERROR 24 AT ...; PRIVILEGED INSTRUCTION"
  but not "ERROR * 15B:44B * ..." (application lane). Under the owner's answer to question 41, terminal 1's
  window is the console window. Tests `run/shell_privileged_bpun` and `run/shell_errormessage_bpun` now expect
  the block in that window (both failed first); `run/nd100_error_end_crlf` checks the end before the block.
- 2026-12-23, device 2 (MON 2B and its kin, XBU0001R, ZSB0001): ndmonlib sends a program's bytes for device 2
  from another terminal to terminal 1, and sintranx shows them in the session on terminal 1 or on the console
  window's kept screen. Test `run/error_device_to_terminal1` passed at once, so the routing was already there.
  The app always sets the console window (main.c), so in the application lane's run the text is on terminal 1's
  screen. Whether that is where it was missed was NOT VALIDATED.

## S79 - ESCAPE stops FM-SIN-EN-C01 and WP-CMD-N05 in sintranx; on lane 2 it does not

Measured 2026-12-11 (PLAN H20; lane 2 = `lane2-commands.sh`, each program put on user LANE2 of a private
pack copy, ESCAPE typed after 20 s, nd100x `ND100X_GUEST_MON_TRACE` on). Both programs loop on 34B, 33B,
27B (A 3, answer A 0, P+1) and 323B (A 3, P+1) from 13B, 15B, 46B and 304B, on lane 2 and in sintranx alike,
with the same answers. On lane 2 ESCAPE printed nothing and the loop went on until the run stopped the
emulator (7964 rounds of WP-CMD-N05); sintranx prints `USER BREAK AT` and the address and gives the @.
TRUE-TRMH-OE-A00, which loops on 34B, 312B and 33B, IS broken by ESCAPE on lane 2 (`USER BREAK AT 721B`).
Why SINTRAN holds the break back for the 323B loop is not found (a guess, not validated: the program spends
its time on monitor level in 323B, or the reentrant segment changes how ESCAPE is taken). Settled by: reading
the ESCAPE path of SINTRAN for a program in or around 323B (L07 carve), or a probe that loops on 323B alone.

Found 2026-12-11 (round 4). SINTRAN III's 323B (SPLRE, NDInsight `SINTRAN/NPL-SOURCE/NPL/RP-P2-SEGADM.NPL`
071072B) sets bit 5IESC of the caller's terminal input datafield word DFLAG on entry ("DISABLE ESCAPE AND
REMEMBER ESCAPE STATE") and clears it again at the end (ESPLRE 071043B) only when it was clear before. 5IESC is
the bit 71B DisableEscape sets; the manual (71B): "When escape function is disabled, the escape character is
treated as any other character". Probe ESB (prints S, then `SAA 3; LDT; LDX; MON 323; JMP` for ever; lane 2,
lane2-commands.sh, ND100X_GUEST_MON_TRACE): S printed, ESCAPE typed after 5 s, no @ in 40 s; 193165 rounds of
323B in the run, the loop never stopped, and the next line typed (`PESC`) was not run as a command. The control
(probe UBRK, a JMP to itself) is broken by ESCAPE. Not built: sintranx would need ndmonlib's 323B to set and
clear the escape-disabled state of the terminal around its work, and a rule for when an ESCAPE typed during a
loop of 323B calls is looked at. When SINTRAN's terminal driver handles the typed ESCAPE relative to the
program's monitor calls is not read (the routine ESCAPE is not in the NPL sources; its carve is not done), so
that moment is not known; a host 323B takes no time, so copying only the bit would still break the loop as
today. Needs: ndmonlib (323B and the escape state) and that reading. Left open.

Round 9 (2026-12-12): ndmonlib now sets and clears the bit around its 323B (M121, in the pin 63e52f7). What
sintranx does with it for a loop of 323B calls was not run: no test of such a loop exists here. What is still
missing is one fact: what SINTRAN does with an ESCAPE typed while 5IESC is set. Either (a) it is an ordinary
byte 33B in the input buffer and never breaks (the 71B text), or (b) it is kept and taken when the bit is
cleared. The ESB run cannot tell them apart: ESB never reads its terminal, and one ESCAPE was typed. The
lane-2 runs that settle it: (1) a probe that loops on 323B as ESB for 10 s with ESCAPE typed at 5 s, then
gives MON 1B once and prints the byte it got in octal - 33B printed is (a), USER BREAK at the end of the loop
is (b); (2) ESB with 20 ESCAPEs 1 s apart, counting the breaks, which shows how much of the loop SINTRAN
spends with the bit set. With (a) and no breaks in (2), sintranx is right only if an ESCAPE between two 323B
calls of such a loop is also kept as a byte, and that is the rule to read in the ESCAPE carve. Not changed
in round 9.

Round 10 (2026-12-12): both runs made (nd-lang 868c315c, docs/measurements/escape-during-323b-loop-lane2-
2026-12-12.md; probes ESC and ESS, commands ESCD). Of 11 ESCAPEs typed during a loop of 323B, 2 broke the
loop (`USER BREAK AT       6B`, the word after the MON 323; `7B` in the other probe) and 9 did not. In the
traced ESS run the ESCAPE did not break, the loop ran to its end and the MON 1B after it read 33B: answer
(a), the ESCAPE is an ordinary byte, and it stays one after 323B has enabled escape again. So SINTRAN decides
break-or-byte when the ESCAPE is typed; ndmonlib's mon_1B_InByte.c decides it when the byte is read, from
the escape state at the read. That is the difference left, and it is ndmonlib's (the console input must mark
each typed ESCAPE from the terminal's 5IESC at the moment it is typed); assigned 2026-12-12 to the
MON-calls lane. In sintranx a host 323B holds the bit for no measurable time, so a typed ESCAPE falls between
calls and breaks, as the 2 breaking ESCAPEs did on lane 2; FM-SIN-EN-C01 breaking here and not in one lane-2
run is the same race, not a different rule. The terminal driver's own routine is still not read (GUESS, NOT
VALIDATED: the 2 breaks came between two 323B calls). OPEN until ndmonlib classifies at typing time.

Round 12 (2026-12-13): ndmonlib now decides at typing time (fa45731, 16aaaf7: an ESCAPE typed while 5IESC
is set is a byte 33B, also after 323B has enabled escape again; one typed while escape was on stays a
break), and both are in the pin bdb4943 that sintranx carries since this round. Nothing in sintranx
changes with it: the bit is set only while ndmonlib's 323B runs on the kernel thread, and a key typed in
a window comes in on the typing thread, so in practice every ESCAPE typed during a loop of 323B calls
falls between two calls and breaks, as 2 of 11 did on lane 2. The difference left is the time SINTRAN's
323B holds the bit, which a host 323B does not take. Not built; OPEN, for the owner to judge whether
that time should be made.

Round 13 (2026-12-13), the time measured (not asked of the owner). Read in RP-P2-SEGADM.NPL: SPLRE sets
5IESC at 071072B, after GET6 and before the XCSEGS level switch, and ESPLRE (071043B, the last step
before RETSTUPR) clears it, so the bit is held for nearly all of a call. The one early exit, 071111B
(the NSEGB check), goes to RETSTUPR without passing ESPLRE (read, not run). Lane 2, probe nd-lang
tools/image/nd100-probes/EST.MAC (lane2-nd100.sh): MON 11B before and after 4000 calls of 323B with
ESS's list, then 4000 calls of 11B. Printed `S 000000 002431 000000 007723 000000 007724 000000 007734 E`:
323B 2746 basic units (54.9 s) for 4000 calls, 13.7 ms per call on the emulated clock; 11B 8 units for
4000, about 40 us per call. So SINTRAN holds the bit for about 13.7 ms per call, and the loop between two
calls is a few instructions. This does not match 2 breaks out of 11 in round 10. What does is not found.
GUESS, NOT VALIDATED: most of the 13.7 ms is the shadow-segment write-back WSEGX at 071134B (D0=0 and
CORSEGM=0). Handed to the MON-calls lane (ndmonlib's 323B). Nothing in sintranx changed. OPEN.

## S78 - The text editor cannot open the file it has open: FILE ALREADY OPEN - FIXED 2026-12-11

Seen 2026-12-11 with the MCP tool `editor_open` (PLAN O2): a text file opened in the editor by a double
click in the file browser, then File, Open of the same file in that editor, says "Not opened:
(SYSTEM)HELLO:SYMB: FILE ALREADY OPEN". The editor opens the new file before it closes the one it has
(`src/apps/editor.c` open_file: `sx_native_text_open`, then `change_file` closes the old one), so the
second open of the same file is refused by the file layer. Not decided: whether File, Open of the open file
should read it again from the disc (as most editors do) or say that it is open already. Settled by: that
choice, then a test that opens the same file twice.

Fixed 2026-12-11 (owner's choice: read it again from the disc; unsaved text is asked about first):
open_file lets go of the editor's file before it opens the one asked for, and opens the old one again
when that open fails. Test unit_editor editor_open_again (failed first: a "Not opened" box).

## S81 - The tools' lists never refreshed: their timer events were dropped - FIXED 2026-12-12

Found 2026-12-12 in a headless run of the new Time & date window: "Up for" stayed at 0 s. Every tool with a
refresh timer (Terminals, Users, Services, Virtual machines, and the new Inspector, Network, Time & date) read
its records once, at the start, and never again: a log-in, a new terminal window or a user made at the @
prompt did not show until the window was opened again. Cause, read in the code: a timer's event names no
window (`src/win/wincall.c` run_timers fills it with zeros but the kind and the timer's handle), and each
tool's event loop let through only the events of its own window (`if (ev.window != t->window) continue;`),
so the timer event was thrown away before the TIMER branch. Fixed in the seven loops in `src/apps`: a timer
event is let through. Test ui_app tools_refresh (failed first on the old binary: the new terminal window never
showed in Terminals, Time & date did not go on).

## S82 - CONNECT-TO from one sintranx to another says the two systems are the same (fixed, 2026-12-12)

link_app on pins nd100x fa20d13 / ndmonlib 8b5d706 (the first run since S80 that gets past the program start):
SXB types COS-CONN-TO-E02 SXA; the program prints `=== CONNECTION ESTABLISHED ===`, then
`(REMOTE AND LOCAL SYSTEMS ARE THE SAME)`, the log-in on SXA works (WHO-IS-ON shows 768 SYSTEM), and after
LOGOUT and the LOCAL character it prints `Returning to: SXA , as user: SYSTEM` where SXB is its own name.
So the program read its own system name as SXA. Not found yet which call gives it (XSGIN or XSGNI through
XROUT); ndmonlib da69e4c changed where XROUT takes the own name (one name per kernel, PLAN L4), not checked
as the cause. Sent to the XMSG lane. link_app stays red until it is found.

Fixed in ndmonlib 8f0bc23 (XSGNI), carried by ndmonlib 4c67588 and nd100x 6f22bd4; sintranx moved its pins to
them in 02c2e48. link_app passed on that build on 2026-12-12 (ctest -R link_app with SX_COS_CONN_TO_PROG set,
32 s).

## S83 - memcheck_unit_run: console_login fails under valgrind - FIXED 2026-12-12

Seen in the round-6 make test (pins nd100x fa20d13 / ndmonlib 8b5d706) and twice more run alone under
valgrind: after the first log-in banner and NOBODY typed, test_run.c line 1800 waits 30 s for the second
ENTER prompt and it does not come; without valgrind the test passes. Whether it is only slowness (the 30 s
limit) or a wait that valgrind exposes, and whether it came with the pin move, is not checked. The UI lane saw
it too (its own build, nd100x fa20d13): the screen ends at `ENTER NOBODY`, `PASSWORD: ` - so the second CR,
typed ahead before the password read starts, may be lost there (GUESS, NOT VALIDATED).

Measured 2026-12-12 (round 7, a log line at each key the log-in takes and around the password check, run
under valgrind, then taken out again): no key is lost. Both CRs after NOBODY reach mon_login_byte; the
check of the refused name works out the PBKDF2-SHA256 hash of 600,000 rounds (session/password.c, the same
time for every answer) and took 11.6 s under valgrind (GUEST's empty password: 11.4 s), against about 0.1 s
natively. With the 1 s delay of a wrong attempt the second ENTER came 12.6 s after the keys on an idle
machine - slowness, not a lost key. Two causes made the 30 s too short: (1) the test's first wait (keys
before ESCAPE) never ended on its condition and always ran its whole 30 s, because run.c waited for ESCAPE
with sx_console_read_key, which is not counted in sx_console_key_waits; the run took 31.8 s natively for
that. Fixed: console_wait_escape waits with sx_console_wait_keys (counted); the test now checks the count
went up (failed first: `sx_console_key_waits(c) > waits`); console_login takes 1.4 s natively, 26 s under
valgrind. (2) the hang guard of console_output_has was 30 s for a step that holds one such hash; it is now
CONSOLE_HANG_MS, 120 s, with the measured reason beside it (the wait still ends as soon as the text is there).

## S84 - A program run inside a CONNECT-TO connection (on a TAD) is refused by sintranx - FIXED

Found 2026-12-12 (PLAN G9, CT16). On lane 2 (nd-lang docs/measurements/connect-to-g9-lane2-2026-12-12.md),
logged in through the TAD, `COS-CONN-TO-E02 LANE2` at `R@` ran the program, which printed CR LF,
`TERMINAL ACCESS DENIED:`, `You are already remotely connected. Please return to`, `your local system and
disconnect before new connection.`, then `R@`. sintranx prints `COS-CONN-TO-E02 LANE2: not done: programs on
a TAD are not built in sintranx` (src/tad/tad.c, MON_COMMAND_NO_SUCH). Test
tests/test_connect_to_commands_app.py checks the lane-2 text and fails on it (runs where src/local.mk names
SX_COS_CONN_TO_PROG). Needs: running a program on a TAD.

Round 9 (2026-12-12): the text is the program's own, not SINTRAN's. `TERMINAL ACCESS DENIED:` and `You are
already remotely connected. Please return to` are in the data of COS-CONN-TO-E02:PROG (the file the test
uses, 7-bit text at byte 8079, next to `FATAL SYSTEM MALFUNCTION:`). So tad.c cannot print it: that would be
a text chosen by the program's name. The fix is the real program running on the TAD and finding itself
there; which monitor call it uses to see that is not known (not traced). What running a program on a TAD
needs, read in the code: (1) the TAD's session is the MonSession tad.c makes at MON_TAD_EV_ENTER (host_fn),
and its console is the link's own ConsoleIO (ndmonlib src/tadadm/mon_tad_driver.c, `session->console =
&l->console`); the runner runs programs only in an SxSession, which holds a MonSession and a ConsoleIO of
its own over an SxConsole (src/run/run.c struct SxSession) - the runner needs a way to run a program in the
TAD's session with the link's console and the TAD's number; (2) a program runs on its own thread, while
every TAD's line is done on tad.c's one host thread - one program thread per TAD; (3) the link's ConsoleIO
gives write_char, read_char and char_available only, no wait_for_input, so a program that reads its
terminal has nothing to wait on - ndmonlib's TAD console needs the waits (ndmonlib); (4) ESCAPE from the
other system to a running program. Not built in round 9.

Round 10 (2026-12-12): planned as PLAN G14 steps 1-5. Part (3) was offered to the XMSG lane, which owns
ndmonlib's TAD side; assigned to it 2026-12-12 by the coordinator, after its current push. Parts (1),
(2) and (4) not built in round 10.

Round 11 (2026-12-12): fixed (PLAN G14 steps 2-5). A program typed on a TAD runs in the TAD's own
MonSession on a thread of its own (src/run sx_session_create_tad, src/tad prog_thread); ESCAPE from the
other system stops it. ctest connect_to_commands_app passes, CT16 included: the real COS-CONN-TO-E02
running on the TAD printed its own `TERMINAL ACCESS DENIED:` text.

## S86 - A TAD link that ends while its program starts leaves the program's session on the closed link - FIXED 2026-12-13

Found by reading the code (round 13, PLAN G14). prog_start (tad/tad.c) made the program's session with
sx_session_create_tad, which hooks the TAD's console on the kernel thread, and only then set u->prog_s on
the host's thread. A MON_TAD_EV_DISCONNECTED handled on the kernel thread in between found prog_s NULL,
so sx_session_tad_release was not called: the TAD's console stayed the session's io, and the session's
link pointer pointed at the link ndmonlib then closed, until the session was freed. Fixed: the record is
set inside the same kernel call as the hook (sx_session_create_tad's new record argument). With that, the
program's end asked TADADM for a prompt on the TAD whose session had ended, and TADADM stopped by name
(`a prompt on a TAD with no session`); prog_end_call now gives no text and no prompt once the connection
ended (TadUser.gone, set at DISCONNECTED). Test: unit tad_link_end_at_program_start sends the disconnect
from sx_tad_set_prog_start_hook, so it hits that moment without a sleep; it failed before each fix.
Seen and not followed: the program's `OK`, written after the link closed, came out on the test's stdout.
Where that text goes once the link is closed is not read.

## S85 - B2 sweep of 2026-12-12: program stops not yet in this file or in not-implemented-stops.md - OPEN

Found 2026-12-12 by the B2 sweep (PLAN B2; `src/tests/test_console_sweep.py`, programs part, 6 jobs, on
private copies of the B1 root `~/sintranx-b1/root`, logged in as SYSTEM, headless; sintranx master
`4ca9446` with the working tree's pins nd100x `c04df70`, ndmonlib `ffe563f`). Each row: what was typed at `@`
and what the sweep read as the stop. None is in sintranx's own folders: each goes to the lane named.

| Typed | What came out | Lane |
|---|---|---|
| DS-SERVICE-C02, BACKUP-SERV-H01, BACKUP-SERV-H04, XMSG-XROU-NX-J00:BPUN, XMSG-XR-S-CX-J00:BPUN, XMSG-XR-S-NX-J00:BPUN, XMSG-XROU-CX-J00:BPUN | `[STOP] GetErrorDevice (254B) from the ND-100: no user on terminal 1 (or its background program not known); only a user on terminal 1 was measured` | ndmonlib (MON calls); built in ndmonlib 5460fb9 (A 1, D 0, measured on lane 2), sintranx pin not moved |
| 210636C00-IN-EN, INST-BASY-H00, 210733C00-IN, COS-LIB-IN-B02, INST-BASY-I04, INST-BASY-I05 | `[STOP] CallCommand (70B) from an ND-100 program: the command SET-TEMPORARY-FILE (line SET-TEMPORARY-FILE "(SYSTEM)TEMP-FILE-36D:TEMP") is not built here` | ndmonlib (commands); measured from 70B on lane 2 (nd-lang docs/measurements/s85-command-lines-70b-lane2-2026-12-13.md): a new quoted name makes the file, not built (no temporary mark in the file layer, 233B a stub) |
| BONDESJAKK, LIMERICKS, ORM | `[STOP] CallCommand (70B) ...: the command TERMINAL-MODE (line TER-MOD N N N N) is not built here: TERMINAL-MODE: the answer 'N N N N' to CAPITAL LETTERS? was ...` | ndmonlib (commands); built in ndmonlib 27d5b97 (measured from 70B, nd-lang docs/measurements/s85-command-lines-70b-lane2-2026-12-13.md), sintranx pin not moved |
| INSTALL-WP-100-L | `[STOP] CallCommand (70B) ...: the command COPY-FILE (line COPY-FILE (SYSTEM)XCOM:PROG (10079L-1:FL-USER)XCOM:PROG) is not built here` | ndmonlib (commands); the 70B door built in ndmonlib 6cdec23 (measured, nd-lang docs/measurements/s85-command-lines-70b-lane2-2026-12-13.md), sintranx pin not moved; the (DIR:USER) destination of this line is not measured |
| XMSG-IN-L03 | `[STOP] CallCommand (70B) ...: the command CREATE-FILE (line CREATE-FILE XMSG-IN-L:OUTP 0) is not built here: CREATE-FILE with a name character other than A-Z or 0-9, ...` | ndmonlib (commands); built in ndmonlib 27d5b97 (measured from 70B, nd-lang docs/measurements/s85-command-lines-70b-lane2-2026-12-13.md), sintranx pin not moved |
| UE-PSERVER-B00, UE-PSERVER-C02, UE-PSERVER-C03 | `[STOP] StopRTProgram (105B) from a program that is not an RT program: not measured` | ndmonlib (MON calls) |
| DOC-IN-S5-C05 | `[STOP] a directory part (DIR:USER) (not measured)` | ndmonlib (file layer) |
| F48MAC-1408D, LIST-RANKING, AIM, FMAC-1408D, FMAC-1920C | `Could not load the :PROG file - not running. Bank1 needs words 144304B to 177777B; the file ends at word 177777B, 1 words short. ...` | the root's files (copied by length, the text says so); core lane to judge |
| INST-ENCRYPT-A01 | `Could not load Bank 2 of the :PROG file - not running. Bank2 needs words 000000B to 062652B; the file ends at word 020152B, 17729 words short. ...` | as the row above |

Round 12 (2026-12-13), the last two rows judged by the core lane: the loader's text is right and the
files are short. Header words read from the files (big-endian): F48MAC-1408D, FMAC-1408D, FMAC-1920C:
Bank 1 144304B..177777B = 14140 words, so 512 + 28280 = 28792 bytes are needed and each file has 28791
(the last word has 1 byte of 2). AIM: Bank 1 0..025260B = 10929 words, the file 8320 bytes (3904 words of
data, 7025 short). LIST-RANKING: Bank 1 0..013247B = 5800 words, 4096 bytes, 4008 words short. INST-ENCRYPT-A01: Bank 2 0..062652B = 26027 words from
byte 0x20200, so 183638 bytes needed, the file 148180. The files were copied off their discs by their
length; SINTRAN III loads whole pages. Where these copies came from is not known (they are not in
src/tools/fill-run-root.sh). The fix is in the root, not in the loader: take the files off their disc
images with their whole last page, or more pages where the bank needs them (whether SINTRAN reads pages
past the last page of the file for AIM, LIST-RANKING and INST-ENCRYPT-A01 is not known). Padding the files
in the loader would invent words; not done. OPEN.

Round 13 (2026-12-13), core lane. Where the copies came from: the test root ~/sintranx-test/root was
filled from the ND archive images with ndtool, taken by length (guide page 07-test-system.md); the files
carry no .xat and no fill script names them. Each root copy was matched, byte for byte over its length, to
an image file: F48MAC-1408D to (SYSTEM) on HDD/1325.img, FMAC-1408D to (SYSTEM) on
Frode2/Studio-54/adventure/nd100x/SMD0.IMG, FMAC-1920C to (SYSTEM) on HDD/1325.img, AIM to (EMULATOR) on
cv/BD.IMG, INST-ENCRYPT-A01 to (IMAGES) on cv/BD.IMG, LIST-RANKING to (NO-GA) on HDD/BIGDISK0-L.IMG
(432 images of the archive opened as NDFS; 1454 files refused). Taken off again with every page the file
owns (its index block, or its contiguous run of pages_in_file pages), into the root:
- F48MAC-1408D, FMAC-1408D, FMAC-1920C: 15 pages, 30720 bytes; the bank's last word is now there.
  FMAC-1408D runs (`- MACF -`, `IMAGE-FILE :`); FMAC-1920C runs (prints nothing, waits for input, broken
  by ESCAPE at 16205B). F48MAC-1408D now loads and stops with `ERROR 24 AT 144365; ILLEGAL INSTRUCTION`:
  a new fault. Which instruction is at 144365B is not read.
- LIST-RANKING: the BIGDISK0-L copy owns only 2 pages (4096 bytes), so whole pages do not help. The
  copy of (GAMES) on S/ND-GAMES.image is the same file (its first 4096 bytes are equal), with 3072
  bytes in the file but 6 data pages in its index (12288 bytes); the bank needs 12112. Put in the
  root from there, it runs (`File name:`). So SINTRAN III's loader reads the pages the file owns,
  not only its byte count.
- AIM (5 pages, contiguous) and INST-ENCRYPT-A01 (73 pages, contiguous): the file owns fewer pages
  than its banks need (AIM 10240 of 22370 bytes, INST-ENCRYPT-A01 149504 of 183638), and no other
  copy is on any image opened. The loader still refuses them with the same text. Not tested: whether
  real SINTRAN loads these files, and from which pages. A contiguous file is followed on the disc by
  the next pages, so reading on past its end would give whatever is there (GUESS, NOT VALIDATED).
  Nothing padded. Left OPEN: F48MAC-1408D ILLEGAL INSTRUCTION; AIM and INST-ENCRYPT-A01 to be run on
  lane 2 from their own pack to see whether SINTRAN loads them.

Round 14 (2026-12-13), core lane.
- F48MAC-1408D: the program itself (its file), not the CPU and not the loader. Run in nd100x
  `--shell --trace` from a copy of the root file: the start word 177777B is `JMP I -1` through
  177776B = 167400B; 167400B..167703B are all 0 on the file, so the CPU runs `STZ 0` words to
  167704B, falls into a routine there and leaves it by `EXIT` at 167725B with L = 0, runs on from
  address 0 through the zero and data words, and stops at 144364B on the word 150122B (the line
  prints the address after it, 144365B). The same bytes with FMAC-1408D (same header, start
  vector 167400B) hold code there. Words that are 0, per 1K page of Bank 1, F48MAC-1408D against
  FMAC-1408D: page 65B 514 / 0, 71B 1024 / 19, 72B 964 / 2, 73B 521 / 8. So the root copy (taken off
  HDD/1325.img in round 13, every page it owns) has whole pages of zeros inside its code: the file on
  that image is damaged. Not run on lane 2. Not a CPU question for the coordinator: the CPU did
  what the words say. (Seen on the way, not judged: nd100x's disassembler prints 150122B as
  `TRR LMP` while the instruction table, mask 177760B at 150100B, has no entry for it.)
- AIM: real SINTRAN refuses it too. Lane 2 (SINTRAN III VSX/500 L on nd100x, nd-lang
  tools/image/lane2-commands.sh, user LANE2), the root's 10240-byte copy (every page it owns on
  cv/BD.IMG) put as `AIM:PROG`: typing `AIM` printed `NO SUCH PAGE` and the @ came back. The file
  owns fewer pages than its Bank 1 needs; it is damaged (short). Closed for AIM. sintranx's text for
  it is its own ("Could not load the :PROG file ..."), not SINTRAN's `NO SUCH PAGE`: S88.
- INST-ENCRYPT-A01: real SINTRAN does NOT refuse it. The same run, the 149504-byte copy (73 pages)
  as `INST-ENCRYPT-A01:PROG`: SINTRAN printed `WARNING; NO SUCH PAGE IN DATA BANK, PROGRAM STARTS
  AS 1-BANK` and ran it (no output in 40 s; ESCAPE gave `USER BREAK AT 145B`). Its Bank 2 is cut
  in the middle (file ends at byte 0x24800, the bank needs 183638 bytes, to 0x2CD56). nd100x load_prog.c gives
  that warning only for a file that ends before the first Bank 2 page, and refuses a Bank 2 cut in
  the middle ("not measured" in its comment): now measured, S88.

S85 stays OPEN for the rows of other lanes; the six short files are done here (F48MAC-1408D and AIM
damaged, INST-ENCRYPT-A01 to S88).

Round 15 (2026-12-13), core lane: the six files are closed here. F48MAC-1408D: the file is damaged (whole
pages of zero words inside its code, round 14 trace); AIM: damaged (short), real SINTRAN says `NO SUCH
PAGE` too (round 14, lane 2); FMAC-1408D, FMAC-1920C, LIST-RANKING: run from their whole pages (round 13);
INST-ENCRYPT-A01: now runs as SINTRAN runs it (S88, nd100x d0cc36f). FMAC-1920C off cv/BIGDISK0-L.IMG
((SYSTEM)FMAC-1920C:PROG, 28791 bytes, 15 pages, read with ndtool -x, image not changed) is byte-equal over
its 28791 bytes to the root's FMAC-1920C.PROG (from HDD/1325.img): the same file. Run from a private copy of
~/sintranx-b1/root (test_console_sweep.py programs --only FMAC-1920C, sintranx d2d32a2 with pins nd100x
2ce260f, ndmonlib 1edacad, fresh build): FMAC-1920C, F32-FMAC-1920C and F32-FMAC-1920C:BPUN each print
`- MACF -` and `IMAGE-FILE :` and wait for input; ESCAPE ends them. The rows of other lanes stay OPEN.

## S88 - A :PROG whose pages end inside a bank: sintranx's answers are not SINTRAN's - OPEN

Measured on lane 2 2026-12-13 (S85 round 14): a file that ends inside Bank 1 (AIM) gives
`NO SUCH PAGE` and the @; a file that ends inside Bank 2 (INST-ENCRYPT-A01) gives `WARNING; NO SUCH
PAGE IN DATA BANK, PROGRAM STARTS AS 1-BANK` and runs as a 1-bank program. nd100x src/ndlib/load_prog.c
(pin ec20c43) refuses both with its own text "... words short ...". The fix is in nd100x (its root
repository, then the pins), so it goes to the nd100x lane. Not measured: whether SINTRAN loads the
Bank 2 pages that are there before it gives the warning, and the error number and address SINTRAN
keeps for the NO SUCH PAGE refusal.

Round 15 (2026-12-13), the Bank 2 half fixed: nd100x d0cc36f (its commit text calls this entry S89, the
number it had before the release agent's renumbering; it is S88). prog_load_bank2 gives warning 310B and
starts the program as a 1-bank program when a page Bank 2 needs lies past the file's last page (2048-byte
pages); a file that ends inside its own last page is still refused. Test test_load_prog (failed first:
2 checks). Pinned here with nd100x 2ce260f. Still OPEN: a file that ends inside Bank 1 (AIM) gets
sintranx's own text, not `NO SUCH PAGE`; the error number and address SINTRAN keeps for it are not measured.

Checked and not faults: `ST-SY`, `RE-SY` and `CO-ST` answer `AMBIGUOUS COMMAND` although one name of the
252 matches each; the real command table holds STOP-SYSTEM, RESTART-SYSTEM and COLD-START twice
(analysis-bak-100.md section 1.2). Totals of the round: PLAN B2.

## S87 - The TAD test's BPUN programs are a form real SINTRAN refuses with END OF FILE - OPEN

`src/tests/test_tad.c` runs TADHI.BPUN and TADLOOP.BPUN, written by its `write_bpun` (the form of
`test_run.c` `write_bpun`: CR LF, `001000/000000`, `000000`, `000001!`, then the block of words at
1000B with its count and checksum). sintranx loads and runs them. Real SINTRAN does not: on lane 2
(SINTRAN III VSX/500 L on nd100x, nd-lang run tl4, 2026-12-13) `LOAD-BINARY TXLOOP:BPUN` of the
same form, put on the pack with ndtool, printed `END OF FILE` and came back to the prompt. nd-lang `docs/measurements/tad-output-loop-lane2-2026-12-13.md` section 1 has the
frame. So the test checks a loader path that accepts what SINTRAN refuses.

For the core agent: find the BPUN form SINTRAN loads (not measured in run tl4), make `write_bpun` write it, or run a program made by the
real MAC and BRF-LINKER instead (run tl4 made `PTXLOOP:PROG` that way); then check whether sintranx
should refuse the old form as SINTRAN does.

Round 14 (2026-12-13), core lane: the test now writes TADHI.PROG and TADLOOP.PROG (`write_prog`: the
512-byte header block, start and Bank 1 at 1000B, no Bank 2, the words, zeros to the end of the 2048-byte
page). Files of exactly those bytes were put on lane 2 (SINTRAN III VSX/500 L on nd100x, nd-lang
tools/image/lane2-commands.sh, user LANE2): `TADHI` printed `OK` and gave the @; `TADLOOP` ran until
ESCAPE, `USER BREAK AT 1000B`. So the test's programs are now a form real SINTRAN runs. Still OPEN: does
sintranx's loader take a file real SINTRAN refuses (the old block-form BPUN, and how SINTRAN answers when
its name is typed bare rather than given to LOAD-BINARY, is not measured).

Round 15 (2026-12-13), core lane, not built. To copy SINTRAN the reason it says END OF FILE is needed, and it
is not read. Seen: real BPUN files on cv/BIGDISK0-L.IMG (FMAC-1408D, QED-1644L, DITAP-1880D:BPUN) start with
at least 48 zero bytes, and their text part deposits a bootstrap (`<addr>/` words, `<addr>!`, nd100x
load_bpun.c); the test's form starts with CR LF and puts two zero words at 1000B and `000001!`. Which of these
SINTRAN's LOAD-BINARY trips on is a guess (NOT VALIDATED): the routine behind LOAD-BINARY must be read in the
carve first. A refusal keyed on this one form would be a hand rule; not made.

## S93 - XMSG-COMMAND LIST-SYSTEMS and LIST-PORTS stop at 200B XFSIN (fixed)

Seen 2026-12-13 by the owner (XMSG-COMMAND-J00, then LIST-SYSTEMS) and again by the owner-style test
(nd-lang docs/measurements/owner-style-test-2026-12-13.md, build of cfce808 with ndmonlib 1edacad, nd100x
2ce260f). `[STOP] 200B XMSGFunction: function XFSIN (T 000020B, A 000000B, D 000047B, X 000003B) is not
built`, after `*- WARNING: You can now bypass system protection mechanisms -*`. LIST-SYSTEMS stops this way in
XMSG-COMMAND-J00 always, and in XMSG-COMMAND-L03 and XMSG-COMMAND (210373M) on a root with no XMSG link.
LIST-PORTS stops this way in all three. With the owner's D100 link, L03 and M LIST-SYSTEMS printed an empty
list while XROUT held D100. Not fixed here: 200B XFSIN belongs to ndmonlib's XMSG lane. Test:
tests/test_owner_session_app.py (XFAIL).

Fixed with ndmonlib 902071b (20afbfb: XFSIN and XFABR, libxmsg 315fbb6), pinned in core round 18 with
nd100x 7fc5ea0. tests/test_owner_session_app.py on a Debug build: all six LIST-SYSTEMS and LIST-PORTS
cases pass and their XFAIL marks are off (4 of them were XPASS before). The L03 and M LIST-SYSTEMS cases
typed no answer to `XROUT system?` and `System?` and looked for `List-Systems`, a text lane 2 does not
print; they now answer RETURN at both and look for `System table status:`, as lane 2 printed (nd-lang
docs/measurements/xfabr-lane2-2026-12-13.md). 17 of 17 as expected (TERMINAL-STATUS stays XFAIL, S94).
A remote system with a started link still stops by name in ndmonlib (M131).

## S94 - TERMINAL-STATUS at @ is not built - OPEN

Seen 2026-12-13 by the owner-style test: `TERMINAL-STATUS` at @ answers `TERMINAL-STATUS: not in sintranx
yet`. TERMINAL-STATUS is a SINTRAN III command. Test: tests/test_owner_session_app.py (XFAIL).

## S92 - unit_tad fails on Linux: TADADM stops with `7BDAT from the partner with no 7RFI out` (fixed)

Seen 2026-12-13 by the release agent (fresh Linux build of d04721c) and by the core lane (fresh Debug
build /tmp/sxc15/build of d2d32a2, both with pins nd100x ec20c43 / ndmonlib 6cdec23 and with nd100x 2ce260f /
ndmonlib 1edacad). tad_connect_to_session: after TADHI the TADLOOP line is refused by TADADM (`TAD 768 driver:
7BDAT from the partner with no 7RFI out: not measured`), so the ESCAPE part gets 7ESRS and no 7RESE, and the
later tests of the suite fail after it. The test before round 14 (4c65300^ test_tad.c) fails the same way, and
no TAD file changed since 4c65300, whose run passed unit_tad with the same pins. The machine was busy (load
about 14 on 20 cores). In ndmonlib src/tadadm/mon_tad_driver.c mon_tad_link_want_input sends the 7RFI letter
(end_letter) and only then sets rfi_out; whether the partner's next letter can be handled before that, on
another thread, is a GUESS, NOT VALIDATED (the threads of the TAD driver are not read). Not fixed: ndmonlib's
TAD driver, to its lane. Stays red.

Core round 17 (2026-12-13, Debug build of 56d8a5d with nd100x eee1c33 / ndmonlib de33eca): fails the same
way, and the race GUESS above is now read against the code and does not hold as written: the driver's
letters and the partner's letters are both handled on the kernel thread (sintranx run/run.c, "Reads and
writes come on the kernel thread, the waits on the program's thread"; tad/tad.c after_call runs the service
after each kernel call; the driver's waits wait_any and wait_more_until send nothing). The order seen in
this run: TADHI printed OK and the prompt letter ended in 7RFI; TADLOOP then counted as running and the
slicer found a program READY on the CPU; TADADM stopped with `7BDAT from the partner with no 7RFI out`, and
the ESCAPE got 7ESRS and no 7RESE. Whether the process and slicer checks saw TADHI still ending, rather than
TADLOOP, is NOT VALIDATED. rfi_out is only cleared by partner_text, partner_escape and the memset of a new
link (mon_tad_link_open); TADADM also printed `a letter on a TAD port with no link`. Next step: a trace of
the link's rfi_out and every letter on the kernel thread, in order. Stays red.

Core round 18 (2026-12-13, Debug build with ndmonlib 902071b / nd100x 7fc5ea0): the trace was taken with
gdb dprintf at every place rfi_out is set or cleared, at text_byte, pump, link open and close, and at the
test's every letter in and out (no source change). Read in order: rfi_out is set and cleared on one thread
only, so there is no race. TADHI and TADLOOP are both taken with 7RFI out. After the TADLOOP line the
shell writes CR LF to the link; TADLOOP writes nothing more, so that CR LF waits in the letter. At the
ESCAPE the driver sends 7ESRS, then the waiting CR LF with 7RESE at its end in one letter
`00 00 00 06 01 02 0D 0A 16 00`. That is SINTRAN's behaviour, measured on lane 2 (nd-lang
docs/measurements/tad-output-loop-lane2-2026-12-13.md, run tl4: a program's first letter starts with
`01 02 0D 0A`, and at an ESCAPE the text not yet sent goes with 7RESE). The test looked only for a bare
6-byte 7RESE, never answered 7RECO, so no prompt came; its next line (WHO-IS-ON) was then a 7BDAT with no
7RFI out, and that is the stop the earlier rounds saw. So the 7BDAT refused was WHO-IS-ON, not TADLOOP, and
the fault was in the test, not in the driver. Fixed in tests/test_tad.c: the ESCAPE part looks for that
letter (k_rese_crlf) and prints any other letter it gets.

## S90 - Windows: the ssh server is not built - OPEN

Found 2026-12-13 when the Windows build was brought up (src/cmake/platform.cmake). `net/ssh_key.c`
keeps the server's host key safe by POSIX means: it makes the key folder with mode 0700, writes the key
with `O_CLOEXEC`, `fsync` and `link`, and refuses a key file whose `lstat` shows another owner
(`geteuid`) or any group or other mode bit. Windows files have no owner uid and no mode bits; the
same check there needs the file's security descriptor (owner SID and its access list). Until that is
written, a Windows build is made with `SX_SSH` OFF: `net/ssh_none.c` answers `--ssh` with "this sintranx
was built without the ssh server", and `unit_ssh` is not built there. Needs: the host key check with
the Windows access list, then `net/ssh.c` (its wake pipes and `fcntl` too) on Winsock through
`host/sx_net.h`.

## S91 - Release -O3 -Werror build: format-truncation in program.c and vm_manager.c (fixed)

Found 2026-12-13 with GCC 11.4.0 (Ubuntu 22.04, the same version as the CI Linux job), configured
`-DCMAKE_BUILD_TYPE=Release -DHOUSE_WERROR=ON`. Three `-Werror=format-truncation=` errors stop the
build: `subsys/program.c` lines 74 and 80 (a `%s` of up to 1023 bytes into a 256-byte field) and
`vm/vm_manager.c` line 43 (a `%ld` of up to 19 digits into a 10-byte field). The CI Linux job builds
Debug and passes with the same GCC; the Windows and macOS jobs build Release
and can meet the same errors. Needs: a look at each field's real largest value, then a field that
fits or a cut that is checked (the snprintf result tested).

Core round 17 (2026-12-13): program.c say_waiting's line is now large enough for two whole file names
(SxProgram.path, 1023 bytes each) and the text, and vm_manager.c's CPU field holds any long, so neither is
cut. apps/vm_tool.c: the tool's user field is as large as SxProgram.user. The same build then stops in
apps/files.c:72, apps/services_tool.c:60, shell/shell.c:509, tests/test_shell.c:555, 563, 571, 580 and
tests/test_ssh.c:290, 310 (format-truncation, GCC 11.4 Release -DHOUSE_WERROR=ON); the release lane fixed
those in 9aac7bf, and the GCC 11.4 Release -DHOUSE_WERROR=ON build of sintranx and sintranx_unit_tests goes
through.

## S95 - ACCOUN-SERV-PROG prints nothing; real SINTRAN stops it with ERROR 24 PRIVILEGED INSTRUCTION - OPEN

Test install round 2, 2026-12-13 (nd-lang docs/measurements/test-system-layout-2026-12-13.md, phase 1). sintranx
(~/sintranx-test/build-20261213-1130, headless copy of the test root, no XMSG link): `ACCOUN-SERV-PROG` as SYSTEM
prints nothing in 25 s, and HELP gets no answer. Lane 2 (SINTRAN III VSX/500 L on nd100x, nd-lang
tools/image/lane2-commands.sh, the same file put as LANE2/ACCOUN-SERV-PROG:PROG): `ERROR 24 AT 67402; PRIVILEGED
INSTRUCTION`, then the @ and the error-log entry `BAK01.67402B Privileged instruction`. Not measured: what real
SINTRAN does when SYSTEM runs it, or as an RT program (lane 2 ran it as LANE2).

Core round 18 (Debug build, ndmonlib 902071b / nd100x 7fc5ea0, a copy of root-backup-20261213-1147 as
SYSTEM): sintranx now prints `  ERROR 24 AT  67402; PRIVILEGED INSTRUCTION` and comes back to @, the same
line as lane 2. Not checked: the error-log entry `BAK01.67402B Privileged instruction`. Left OPEN until
that is checked.

## S96 - ENNS0-LNK prints nothing; real SINTRAN ends it with ILLEGAL MONITOR CALL 124 - OPEN

Same round and lanes as S95. sintranx: nothing in 25 s. Lane 2 (as LANE2): `ENNS0-POSU UE-library routineerror: 46`,
`ERROR 00 AT 30677; ILLEGAL MONITOR CALL`, `124`, then @. SINTRAN L refuses MON 124B there and the program says
so; sintranx gives no output at all.

Core round 18 (same build and root as S95, as SYSTEM): sintranx prints the program's banner
`ENNS0-COSMOS Ethernet II Option : B01 - 1987-02-27`, then stops by name: `ForceReserve (124B) from a
program that is not an RT program: not measured` at P=030676 (lane 2's ERROR 00 is AT 30677, the word
after it). ndmonlib has the measured end for an illegal call (mon_nd100_illegal_monitor_call), but 124B
from a background program is measured only as LANE2, and lane 2 printed `ENNS0-POSU UE-library
routineerror: 46` first, where sintranx prints the banner, so the two runs part before the call. Needs:
the same program on lane 2 as SYSTEM, then 124B in ndmonlib (its MON lane).

## S97 - FILE-MAN-NO-C00 says "Errorcode: 46 Error in texts"; real SINTRAN asks the terminal type - OPEN

Same round. sintranx, `(ND-OPERATIONS)FILE-MAN-NO-C00:PROG` as SYSTEM: screen codes, then `Errorcode: 46 Error in
texts`, then @. Lane 2 (put as LANE2/FILE-MAN-NO-C00:PROG, typed by bare name): the list of terminal types and
`What is your terminal type?`. Error 46 is NO SUCH FILE NAME; which file it opens is not read yet (the next step is
the run's MON log).

Core round 18 (same build and root as S95): the text is now `Errorcode:   39` and `Error in texts`, after the
same screen codes, then @. Which call gives 39 is not read yet. Still OPEN.

## S98 - :BPUN files that LOAD-BINARY starts on SINTRAN are refused by sintranx - FIXED (ndmonlib a6d2b59, 1a354b1)

Cause: a :BPUN found at the @ prompt was loaded by nd100x's own loader (`nd100_run_load`), which stops on a
non-zero action word and reads the preamble its own way. SINTRAN III starts a :BPUN only with LOAD-BINARY
(S3CP 071001B), which never reads the action word and gives END OF FILE when the preamble has no 125001B.
Fixed: the shell reads a found :BPUN with ndmonlib `mon_command_load_binary_path` and starts it as
LOAD-BINARY does (`sx_session_found_bpun`); test run `shell_bpun_by_name` failed first. All 18 measured
with LOAD-BINARY on lane 2: nd-lang `docs/measurements/bpun-start-s98-2026-12-13.md`. Still open: `NAME:BPUN`
typed with its type is a :PROG load on SINTRAN III, and a bare name finding a :BPUN is sintranx's extension
(owner question in nd-lang `docs/measurements/test-system-layout-2026-12-13.md`). ndmonlib 1a354b1: a block
count word of 0 is 65536 words (BACKUP-SYSTEM-B). Retest on a root copy: 13 of the 18 answer as on lane 2;
XMSG-XROUT-L03, COS-COSP-VSX-E02 and COS-FAU-VSX-E03 still differ (table in that page, section "S98 round");
the last two are RT programs on the real discs.

Found first:

Same round. sintranx, run by full name `(BPUN-FILES)NAME:BPUN`: ACCOUNTS-2183A `Could not load the :BPUN file - not
running.`; DUMPFL-2327A and F32-EXTR-2232B `a :BPUN that does not start by itself (action ...)`. Lane 2, `LOAD-BINARY
NAME:BPUN` as LANE2: ACCOUNTS-2183A prints `SINTRAN III ACCOUNTING PROGRAM SUT-2183A` and asks; DUMPFL-2327A prints
`-- DUMPFL V0.0 --` and then its own open error for MEMTOF:BPUN; F32-EXTR-2232B prints `- NORD FILE EXTRACT UTILITY
COMMAND` and `INPUT FILE:`. Also measured: the bare name of a :BPUN with no :PROG beside it gives `NO SUCH FILE NAME`
on SINTRAN L, so these are started with LOAD-BINARY there. Refused the same way in sintranx and NOT yet run on lane 2
(the lane-2 run stopped at FILSYS-INV-2135H, which did not leave with ESCAPE): PED-ENG-J, COS-COSP-VSX-E02,
COS-FAU-VSX-E03, DIR-BACKUP-D01, TCP-SER-B0/B1, XMSG-XROUT-L03 ("does not start by itself") and BACKUP-SYSTEM-B,
COS-TADADM, ENCOSE0-DUMP, TCP-SER-B2/B3, ENCOS-SER-B0..B3 ("gives no start address").

## S99 - Programs the real discs install as reentrant subsystems or RT programs that sintranx cannot install that way yet - OPEN

From the round-3 check of every :MODE and :BATC file on all 415 images of the ND image archive (nd-lang
docs/measurements/test-system-layout-2026-12-13.md, section "Where each program goes", gaps table). Read in ndmonlib
fed03ca: `src/support/mon_command_line.c` carries LOAD-REENTRANT-SEGMENT, DUMP-PROGRAM-REENTRANT and LIST-REENTRANT.

- DUMP-REENTRANT, the form with start and restart address (`DUMP-REENTRANT BACKUP-SYSTEM-B 0 0 (SYSTEM)BACKUP-SYSTEM-B`
  in SYSTEM/DUMP-REENTRANT:MODE of HDD/BIGDISK0-L.IMG), is only a name in the generated command list
  (`mon_s3cp_cmdtable_gen.c`); no routine carries it out. Discs install BACKUP-SYSTEM-B, DEBUGGER-F01,
  NOTIS-TF-SWE-K and WP-MAIN-SWE-K (all :BPUN) with it.
- RT-LOADER: `mon_rt_loader.c` refuses the steps not measured; GRAFS:BPUN is installed with `@RT-LOADER GRAFS`
  (LASSE/DUMP-GRAFS:MODE).
- 22 programs a disc installs with DUMP-PROGRAM-REENTRANT or LOAD-REENTRANT-SEGMENT have no segment in the test
  root's SEGMENTS.JSON (PED-ENG-J, BRF-LINKER-C01, PLANC-100-A/B-I01, the SIBAS II F programs, NOTIS-DS-SW-D04,
  DS-BACKUP-SW-D04, NCALC-S1/S2-SW-D03, OEA-AREAS-A00, SSY-MAIN/PSHA/SECO-A05, OWS-MAIN/UTIL-B00, ZX-ALL).
- SEGMENTS.JSON in the test root names all 54 segments' files `(SYSTEM)...`; the discs keep those files under
  NOTIS, UTILITY or ND-OPERATIONS (FIRMAI: `(UTILITY)OEB-FIRE1-A00` in UTILITY/DUMP-FIRE-EN-A00:MODE of SMD0.IMG).
  Checked 2026-12-13 (core round 20): the root's SEGMENTS.JSON now has 18 segments (126B-143B, after round 4); all
  18 still say `(SYSTEM)...`, and none of the 18 files is in the root any more under any user: they are in
  `ARCHIVE/SYSTEM-2026-12-09/`. So there is no real user in the root to point them at; not changed.

Done in ndmonlib d2cc41a and ad40d8a (measured on lane 2, nd-lang
docs/measurements/reentrant-other-user-define-lane2-2026-12-13.md): DUMP-PROGRAM-REENTRANT and LOAD-REENTRANT-SEGMENT
of another user's file (R in its access decides, for SYSTEM too; NOT READ ACCESS otherwise), NAME ALREADY USED ON
REENTRANT SUBSYSTEM, DEFINE-REENTRANT-PROGRAM, DELETE-REENTRANT of a listed name, and in the RT LOADER
DELETE-SEGMENT-NAME, CLEAR-SEGMENT of a subsystem's segment and RT-LOADER with text after it. Still open from that
page: DUMP-REENTRANT (its start and restart were measured, the segment pages it makes from a :BPUN were not read),
DEFINE-REENTRANT-PROGRAM's questions, LOAD-REENTRANT-SEGMENT onto a name that is there (SEGMENT NAME ALREADY DEFINED,
ERROR DETECTED BY RT-LOADER IN BUILDING SEGMENT), the start of a subsystem whose segment name was deleted (ERROR 16
SEGMENT NOT LOADED).

## S100 - macOS: unit_run finds no dump in <root>-DUMPS after a program fault - FIXED (ndmonlib 0ccae16)

Cause: ndmonlib kept the program's name (the host path the loader gives) in a 64-byte field
(MonProgram.name). On macOS the test root alone is some 50 characters, so the path was cut
inside "SYSTEM/" and the dump was named after that piece: S-001 and SY-001 in the runner's log
instead of FAULT-001 and the program's own name. The file was in the right folder under the wrong
name. ndmonlib fe072da makes the field 640 bytes (the root, at most 512, and the user folder and
file after it); its dump test test_long_path failed first.

Found first:

Found 2026-12-13 in the macOS CI job (build run 49119307931, sintranx dafbcc4); Linux passes the same
tests. Four tests fail at the check that the dump is in `<root>-DUMPS/SYSTEM/`: `nd100_fault`
(tests/test_run.c:832) and `shell_privileged_bpun`, `shell_privileged_bpun_console`,
`shell_illegal_bpun_console` (tests/test_run.c:1681). The log says the dump was written
("the ended ND-100 program's dump is SY-001:DUMP"), so the file is made somewhere, but not at the
path the test builds from the root it made. On macOS the root is in `$TMPDIR` (/var/folders/...,
where /var is a link to /private/var). The cause is not found: where ndmonlib's
`mon_dump_host_folder` (src/support/mon_file_table.c) puts the folder on macOS has not been looked
at on a Mac. Needs: the dump path printed by the failing test on the macOS runner, then the fix.

## S101 - Windows: unit_run has 3 failing tests and runs past ctest's 300 seconds - FIXED

Found 2026-12-13 when the Windows CI job ran the unit tests for the first time (build run
49120881929). Fixed the same day, each measured with a native Windows build (w64devkit GCC) of
the unit tests: core, termtool (ndmonlib 0ccae16: the console session kept SCRATCH01.DATA open
after mon_shutdown, so the test root could not be deleted, errno 13), svcadmin, fa, vm
(rename() refuses to replace a file on Windows: host/sx_files.c sx_file_replace), inspect (the
test wrote its files in text mode, "w", which on Windows writes CR LF for LF), core's forbidden
root (sx_realpath: _fullpath keeps an end slash and msvcrt stat() refuses it), and root_hash_after
(the msys job had no diff: diffutils added).

Still red in the local Windows run of `--suite run` (58 tests, about 150 s alone; with -j4 beside
the other suites it went past 300 s): rt_programs, mon_log (line 2755: no call-log path for the
second session), nd100_abort_while_waiting (line 2834: the process record's name is not
ECHOPROG.BPUN). nd500_window and nd500_two_at_once failed only because the local run had no
SX_TEST_WINDOW_DOM (ctest sets it).

2026-12-14, the three causes, found with a native Windows Release build (w64devkit GCC) and the
runner printing each case as it starts (test_main.c `START <name>`, then `ok`/`FAIL` with its
seconds, flushed, so a suite stopped at its time limit names the case that did not end):

- **The time-out was a hang in rt_programs, not a slow suite.** Every other case of `--suite run`
  takes 0-2 s alone. rt_programs stood still in `ABORT LOOPA` (gdb: the shell thread in
  sx_nd100_rt_wait_aborted, no program thread left). The ABORT came before LOOPA's new thread
  had taken its place, so take_place (subsys/program.c) returned false and rt_run never ran; the
  end work in rt_end_call (mon_rt_ended, the job slot, the aborted list) never ran either, and
  ABORT waited for ever. On Linux the new thread gets there first. Fixed: SxSubsystem.not_run,
  called on the program's thread in place of run when it is stopped before it has its place; the
  RT subsystem does its end there (nd100.c rt_not_run). Test unit_subsys
  subsys_stopped_before_place (one place, the second program stopped while it waits).
- **mon_log and nd100_abort_while_waiting:** ndmonlib's host paths have '\' between the parts on
  Windows (`sxrun...\SYSTEM\ECHOPROG.BPUN`), and sintranx took the file name after the last '/'.
  The MON-LOG file name had the whole path in it, so it could not be made. Fixed:
  sx_path_base (host/sx_host.h), '/' and, on Windows, '\'; used by program.c, run.c, nd100.c.
- **rt_programs then:** the :SLOG was opened in text mode ("a"), so Windows wrote CR LF. Now "ab",
  the same bytes on every host.

After the fixes the local Windows `ctest -L unit -j4`: unit_run passes in 11 s.

## S102 - Linux CI: mcp_app and ui_app run past 120 seconds in the sanitizer job - FIXED 2026-12-14

Measured 2026-12-14 on WSL with the CI's sanitizer build (Debug, SX_SANITIZE=ON), each test case
timed by start, MCP call and sleep (a profile of test_mcp_app.py):
- Every start spent 6 s before the MCP server listened: main.c worked out the MD5 of the program
  file (146 MB with the sanitizers, 14 MB in Release) for the About text at start. Now
  system/sysinfo.c works it out the first time the text is asked for (unit about text: failed
  before). A start then takes 0.5 s to the port.
- No test case spends its time in fixed sleeps: the loops wait on the screen, the task list or the
  process, 20 ms at a time. What is left is real work: each log-in's PBKDF2 of 600,000 rounds
  (session/password.c) about 2.6 s under the sanitizers (0.1 s natively), each start's machines,
  and in shutdown_tests the shutdown's own 10 s limit for a program that does not end (16 s).
- After the MD5 change: mcp_app 191 s, ui_app 205 s whole. The cases were split into entries of
  their own as console_app and teardown_app were: shutdown_app (shutdown_tests, 43 s), ui2_app (the
  second half of ui_tests, about 64 s); mcp_app about 62 s, ui_app about 64 s, all measured with
  no other load.

The first report:

Found 2026-12-13 in the Linux job "Unit tests and real run with sanitizers" (build runs 49120881929
on e8c84fc and 49144767355 on 6ba82cc): both tests time out at 120 s, every other test passes. On
WSL both pass in a plain Debug and a Release build (6ba82cc: ui_app 47 s in Release). Not run
locally with the sanitizers yet, so whether the sanitizers only make them slower or a wait in them
never ends is not known. Causes not looked for yet; the same tests pass on
Linux and macOS.

## S103 - a program started for a session that has ended opens its scratch file and keeps it open - FIXED 2026-12-14

Found 2026-12-14: unit_tad on Windows left a folder `sxtad<hex>` in the temporary folder, holding
only `SCRATCH/SCRATCH03.DATA`. The test ignored sx_tree_remove's answer; with it checked, case
tad_link_end_at_program_start failed at test_tad.c:553. gdb on a native Windows build (w64devkit
GCC) gave the order: the link's end (tad.c MON_TAD_EV_DISCONNECTED: mon_session_end gives the
session's files back), then the program's load (subsys/nd100/nd100.c load_call ->
mon_ensure_scratch_file), which opened (SCRATCH)SCRATCH03 again in the ended session. Nothing
closed it later. Linux lets an open file be deleted, so only Windows showed it; on every host it was
an open file left behind.

Fixed in sintranx, on the kernel thread in the same call as the load, so the session's end cannot
come between the check and the load: nd100.c load_call refuses a session that has ended
("session ended"), snx.c step_begin the same, and nd500.c mon500_enter makes no nd500_run step
for such a session (its first step, run_mon_begin, opens the scratch file; the program's first
monitor call is then stopped by name by ndmonlib's dispatch). Tests: unit_tad's three folder
removals are checked (failed on Windows before), unit_run nd100_ended_session_not_loaded
(run.h sx_session_mon added for it).

## S104 - an RT program's ND-100 memory between its runs: not measured

rt_run (subsys/nd100/nd100.c) gives every RT program run a new CPU (cpu_new), so its memory is zero
at each start. A terminal's background programs keep their memory between programs (the session's
kept CPU, kept_take; measured on lane 2 by nd-lang). What SINTRAN III leaves in an RT program's
memory between two runs was not measured, so nothing is changed here until it is.

## S105 - a 70B command that ndmonlib stops shows only the first 60 characters of the reason

When a program gives a command through MON 70B that ndmonlib has not built, ndmonlib stops the
program with "CallCommand (70B) from an ND-100 program: the command X (line ...) is not built
here: <reason>", and keeps only the first 60 characters of the reason (ndmonlib
`src/support/mon_command.c`, the `%.60s` in that text, pin ff3b3d3). The end of the reason is lost
on the screen: test `nd100_70b_mode_stops` (test_run.c) shows "MODE through 70B without both files
on the line (not measure" and "MODE through 70B with an input file that does not open (not ".
The stop still names the case, but the "(not measured)" that says why is cut. The fix belongs in
ndmonlib (nd-lang); after the pin moves, the test can check the whole reason.

## S106 - unit_subsys and memcheck_unit_subsys failed once in one full ctest run: cause not found (open)

On 2026-12-17, one full `ctest --test-dir build` (15:09 to 15:30) had two failures (its
`LastTestsFailed.log`): `unit_subsys` and `memcheck_unit_subsys`, about 13 minutes apart. The log
was overwritten by a rerun before it was read, so which check failed is not known. What has been checked:
- Both passed when run alone straight after, and in the next full run (116 of 116).
- 40 runs of the suite plain and 40 under valgrind, with ctest's environment, did not fail.
- The submodule pins were moved at 15:56, after that run, so a checkout under `src/external` during
  the walk is ruled out.
- No sintranx `.c` or `.h` outside `src/external` changed between 14:00 and the run, except this
  lane's own `shell.c` and `test_run.c` (no new include, no `SX_PROG_`).
- No test writes `.c` or `.h` files under `src/`.

Three tests in the suite (`subsys_nd100_includes`, `subsys_nd500_includes`, `subsys_no_kinds`) walk the
whole source tree with `nftw` and open every file; before this entry a failing walk or open printed
nothing. They now print the folder or file and the error (test_subsys.c `walk`, `open_source`), so the
next failure names its cause. The other tests of the suite wait at most 2000 polls of 1 ms for a
program thread's state (`state_is`); whether that limit was what failed is not known.

A separate thing found on the same day, not a sintranx defect: a full run that stopped at `mcp_app`
with no failure printed ended at 15:33:23, the same second as three other background jobs of the same
session, and WSL's start time is 15:33:27: WSL was restarted and took the run with it.
