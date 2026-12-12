# SINTRAN dates: the limits, what ours does, the choices (analysis 2026-12-02)

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Analysis and measurement only. Lane 2 = SINTRAN III VSX/500 L on nd100x (`build/bin/nd100x`, sha256
0812071167dd10f2..., built 2026-12-02 10:39), private pack copies, `tools/image/lane2-commands.sh`, user SYSTEM.
Code read: ndmonlib ce1fcb5 (the pin of nd100x ff3e311 and nd500x d3f6bf8; sintranx a95c667 pins 804daed),
norskdata-ndfs b58d302, RetroIO 4ceee12. No real ND hardware. "Inference" marks what was not measured or read.

Asked because of ndmonlib BUGS.md M48: 41B gives a file put in by hand the host's times and an open count of 1.

## 1. The date forms and their limits

| Form | Holds | At the end | Source |
|---|---|---|---|
| Clock, seven words (113B, DATCL) | full year | runs on past 2000 by itself: 2001, 2013, 2014, 2024 seen | measured; 113B YAML |
| UPDAT (111B, @UPDAT) | 1982 to 2000 | any other year: ERROR 11 ILLEGAL PARAMETER IN UPDAT (1981, 2001, 2013, 2014, 2026 again today) | table 041135B in 016-S3SRPIT, sintran-date-window-2026-12-01.md |
| the same, in the manuals | 1950:2013; "later than 1 January 1981"; "< 1976 is illegal" | the manuals disagree with each other and the code | ND-60.133.02A p. 155; ND-60.050.06 (CALL UPDAT) |
| CLADJ (112B) | an amount forward; negative = the clock stands still | no year check; large steps miscount, below | ND-60.133.02A 9.10.3.1; measured |
| 11B GetBasicTime | 1/50 s since the start | not a date | ND-860228.2 p. 223 |
| File date, 32 bits: year-1950 (6), month (4), day (5), hour (5), minute (6), second (6) | 1950 to 2013 | year modulo 64: 2014 is 1950 | ND-30.003.007 p. 403 (files), p. 401 (users); 006-S3FS 034335B..034360B; measured |
| Panel clock | 16-bit count of 12-hour periods from 1 January 1979 | overflow 28 August 2068 | ND-06.015.02 p. 266; the pack booted at 16 December 1988, not the panel's date |
| 262B | five words, full year | ours gives the measured constant 1988-12-16 09:34; generation time or boot clock not settled | mon_262B_GetSystemInfo.c |
| Console error line | `1988-12-16 09:34:49` | four digits | measured |
| Two digits | NLL prints 19 and year modulo 100 (`19 0` in 2000); BACKUP asks yy.mm.dd | year 2000 ambiguous | year-1926-2026-12-01.md; ND-60.250.1 p. 52-53 |

The calendar routine makes every 4th year a leap year (`3/\D=0`, MNTH1, XC-P2-2.NPL 027232; that source is s3vs-4,
not L), so 2000 is right and 2100 would be wrong. No day of the week was found in the 113B words, DATCL or the
file date.

### Measured today

Clock:

| Typed | DATCL after |
|---|---|
| UPDAT 59,23,28,2,2000; CLADJ 1,4 | 00.59.03 29 FEBRUARY 2000 |
| UPDAT 59,23,28,2,1999; CLADJ 1,4 | 00.59.03 1 MARCH 1999 |
| UPDAT 59,23,31,12,2000; CLADJ 1,4 | 00.59.05 1 JANUARY 2001 |
| on to 31 December 2013, CLADJ 2,4 | 01.00.57 1 JANUARY 2014 |

Files made with CREATE-FILE, shown by FILE-STATISTICS:

| Clock | CREATED |
|---|---|
| 1 December 1999 | 12.00.04 DECEMBER 1, 1999 |
| 1 January 2001 | 00.59.08 JANUARY 1, 2001 |
| 31 December 2013 23.00 | 23.00.51 DECEMBER 31, 2013 |
| 1 January 2014 01.00 | 01.01.00 JANUARY 1, 1950 |
| 23 September 2024 | 01.00.53 SEPTEMBER 23, 1960 |

Large CLADJ steps are wrong: from 1 January 2000, 4 x 30000 + 2735 hours is 31 December 2013 by arithmetic, SINTRAN
gave 19 November 2012; one step gave a day 31 with no month name (`31   2015`). Inference from KALNX (XC-P2-2.NPL
027300): one month length is used for every month of the step. The dates above use the clock DATCL showed.

Words written into object entries on the stopped private pack (created and written), shown by FILE-STATISTICS:

| Word | CREATED |
|---|---|
| 0 | `00.00.00  ?0, 1950`; OPENED FOR WRITE left out |
| 1950-01-01, 1982-01-01, 1999-12-31 23.59.59, 2000-02-29, 2001-01-01, 2013-12-31 23.59.59 | as they are |
| all ones | `31.63.63  ?31, 2013` |
| 29 February 1994 | `FEBRUARY 29, 1994`, not checked |
| month 13 | shown as DECEMBER 5, 1996 |
| month 0, day 5, 1996 | `?5, 1996` |
| 25.61.62 | `25.61.62  DECEMBER 2, 1996` |

So 0 has no line only for the two OPENED dates; sintran-commands-2026-12-02.md line 136 needs "CREATED is always
printed". Files with a 0 creation date are on the base pack already (NC-A06:DOM, NC-LIB:NRF). LIST-FILES shows no
dates. The base pack's clock is 1988 while many of its files are from July 1998: dates later than the clock are normal there.

Comparing words (arithmetic): bit 31 is set for 1982 to 2013 and clear for 1950 to 1981 and for 0. An unsigned compare
follows the calendar. A signed 32-bit compare puts 0 and every year before 1982 AFTER every date from 1982 on.

## 2. What ours does now

| Place | Rule |
|---|---|
| 113B, 142B | mon_clock_breakdown: host local time, year minus TODAY's shift (mon_clock.c:109) |
| the shift | smallest whole decade that puts today in 1982..2000 and is a real day (mon_clock.c:76); 30 now |
| stored file dates (create, open, COPY-FILE) | the same, at that moment, packed in the side file (mon_file_table.c:2969, 2984) |
| 41B, stored dates there | the stored words, not shifted again (mon_file_object_entry) |
| 41B, no stored dates | host ctime, atime, mtime with TODAY's shift, count 1 (mon_file_table.c:1604) |
| FILE-STATISTICS facts (mon_file_info), sintranx file window | stored words, or "unknown"; host times never used; sintranx prints the SINTRAN year (native.c, sx_native_fact_text) |
| 11B, 114B | elapsed time, no date |
| 111B UPDAT | an unfinished stub, returns an error |
| 262B | constant, 1988-12-16 |
| pinned clock | every file date becomes the pinned instant; shift 0 for 1990 |
| nd100x panel | host year minus a fixed 30 (panel.c update_machine_time); 29 February 2028 becomes 1 March 1998 through mktime (by reading) |
| disc image tools (ndtool; RetroIO NdDateTime) | another rule, 2026-11-07: unchanged up to 2013, then 30 years back until it fits; 29 February becomes the 28th (nd_time.c) |
| our PLANC $DATE | host year, not shifted (src/fe/lexer.c date_text) |

The clock, the stored dates and 41B use the same shift at the same moment. What goes wrong (by reading, with arithmetic):

1. Host files older than 2012 go below 1982: 2010 to 1980, 1995 to 1965, 1980 to 1950. 1979 wraps to 2013, 1975 to
   2009: newer than everything. The host dates from 1980 on keep their order only under an unsigned compare.
2. 29 February of a host leap year whose shifted year has none is packed as it is: 2024 becomes 29 February 1994.
3. 29 February 2028: the shift is 40 that day only (1988). New files look ten years older, and host times read that day
   move ten years too.
4. 1 January 2031: the clock goes from 31 December 2000 to 1 January 1991. Stored dates stay (2000), host times move
   (2030 becomes 1990). A new file is older than an old one.
5. Files from a pack with 1998 dates are newer than today (1996) until 2028.
6. A file with stored dates, edited on the host, keeps the old written date: the stored word always wins. A make-like
   program or a compiler's date check would miss the edit (inference: no such program was run). With no stored dates the
   edit is seen.
7. ctime is "last change of the host's inode", not creation: a rename or chmod moves CREATED.
8. Round trip: pack to word to unpack is exact for 1950 to 2013. Host to pack loses the decade: the true year cannot be
   got back from the word alone. The two rules give the same year for host dates 2021 to 2030 only, 29 February apart
   (2014 to 2020: also the same under today's shift, not under each date's own decade).
9. Copy to a pack: measured, a file taken off with `ndtool -x --xat` (created word 3251538096, 7 July 1998) and put back
   with `--put --xat` got 1996-12-02 11:27:57 for CREATED and OPENED FOR WRITE (ndtool 0.0.9, built 12 November 2026).
   RetroIO's ApplyPortableMetadata copies all three dates (read, not run).
10. Day of the week: tm_wday is left as the host's (mon_clock.h); no call found hands it out. A program that computes a
    weekday from a shifted date gets another day than the host's.

## 3. The choices

### (a) Files put in by hand

| Choice | User sees | Programs see | Copy to a pack |
|---|---|---|---|
| Store at first use: written = host mtime shifted, created = the same, read 0, count 0, then the open counts | after the first open the same as any SINTRAN file | stable dates and a true count | the stored words, with a tool that takes them |
| Shift the host times at every open (today's 41B) | FILE-STATISTICS facts unknown, 41B has dates: they differ | dates move when the shift changes; count always 1 | not kept |
| 0, unknown | `CREATED 00.00.00  ?0, 1950` | oldest, or newest under a signed compare; COBOL-85-K01, ND-Ada, NC and CC-100-A call 41B on their sources (M48) | 0 |
| Stop by name | the program ends | those four compilers stop | - |

### (b) Files SINTRAN made

| Choice | Effect |
|---|---|
| Keep the stored words (now) | stable; a host edit is not seen |
| Keep them, and the true host time beside each; a host mtime later than the one kept counts as a write | a host edit gives a new written date |
| Host times shifted always | a pack's own dates are lost |

### (c) The clock

| Choice | Effect |
|---|---|
| Today's rule | always a date UPDAT takes; jumps back on 29 February 2028 (one day) and in 2031 |
| Shift fixed at 30, run on to 2013 | as SINTRAN ran here; works to host 2043; two-digit programs print odd years after 2000 (NLL `19 0`) |
| True host year | full year in 113B; the file year wraps (2026 is 1962) |

### The true host date beside the SINTRAN date

An extra side-file key (true host time, for the created and written dates). The window shows 2026, programs get 1996, host
edits are found, nothing has to be guessed back from a shifted word. An old reader keeps or ignores the key
(ndmonlib keeps unknown keys; other tools not checked).

## 4. Recommendation

1. Hand files: store at first use, with the true host time beside.
2. SINTRAN files: stored words stay; a host edit after the kept time counts as a write.
3. Clock: 30 years fixed, running on past 2000, to 2013. It stays a whole-decade shift.
4. 29 February with no match: the 28th, as the disc tools do. One rule in ndmonlib, the panel, ndtool and RetroIO.
5. A host date that lands before 1982: not decided here. 1 January 1982 keeps it older than every new file in both kinds
   of compare but is not a decade shift; keeping the decade leaves fault 1 above.
6. sintranx shows the true date, with the SINTRAN date beside.

## 5. Not measured

BACKUP's date intervals and NLL after 2000; any program that compares file dates; 41B and 113B from a program with the
clock after 2000 (DATCL and FILE-STATISTICS only); 112B from a program; the panel clock at boot; FORTRAN's and PLANC's
listing dates after 1999; RetroIO's copy back; opens after 2013 (only CREATE-FILE).

## 6. Owner decisions (2026-12-02)

1. Hand files: dates stored at the first open (the PC's date, 30 years back), opens counted from 0, the true PC date kept
   beside; a later edit on the PC updates the written date.
2. The clock: 30 years back, fixed, running on past 2000 to 2013 (the PC's 2043). Replaces the rule of 2026-12-01.
3. A 29 February with no match: 28 February a second time; one rule for the emulators and the disk image tools.
4. PC files that would fall before 1982: 1 January 1982; the true date is kept for sintranx.

Built 2026-12-02; what each part does, the numbers and what is open: `measurements/dates-built-2026-12-02.md`. Sections 2
and 3 describe the state before.
