# How far PED, LED, S3-CONFIG and NOTIS-DS get in sintranx (2026-12-04)

Owner, 2026-12-04: copy in PED and LED from a SINTRAN disk, maybe S3-CONFIG (good coverage of
monitor calls) and NOTIS products, and see how far they get. Nothing was fixed in ndmonlib here; what
it needs is listed call by call at the end.

## How it was measured

- The programs come from disk images on this machine (`src/tools/fill-run-root.sh`, never in git):
  PED-ENG-J:PROG and :HELP from `c3/2024/WD0-M.IMG`; LED-NEW:DOM and LED-FORTRAN-A01:DOM from the
  ND500_DOMS folder (nd-lang's oracle root); S3-CONFIG-E01:PROG with S3-CONFIG-E00:CNFG from
  `Mega64/nd120/WD0.IMG`; S3-CONFIGURATION:PROG and :CNFG from `HDD/BIGDISK0-M.IMG`;
  NOTIS-DS-NO-D04:PROG, :CONF and :NDPF from `Frode/210691D04-NO/210691D04-NO-01D.img` (all paths
  under ND_ARCHIVE).
- sintranx built at commit f6c407f plus the `--mon-log` switch of this change, pins ndmonlib 5c60814,
  nd100x's ndmonlib 5c60814, nd500x's ndmonlib bfc5a7d.
- Each program ran in a headless sintranx (`SDL_VIDEO_DRIVER=dummy`, MCP on a free port, a root made
  by fill-run-root.sh with the make-run USERS.JSON), logged in as SYSTEM, started with the MCP `run`
  tool at TERM 1; `--mon-log 3` or `4` wrote ndmonlib's log of every call. The pictures are the MCP
  `screenshot` tool's, of the terminal window.

## Results

| Program | Kind | How far | What stops it |
|---|---|---|---|
| PED-ENG-J | ND-100 :PROG | prints `No scratch file opened, PED terminated` and ends | the terminal scratch file is not open as file 100B (S43) |
| LED-NEW | ND-500 :DOM | 22 calls: terminal table DDBTABLES-E:VTM read, screen set up; then a trap | 412B FSCNT on file 100B fails (S43); LED then uses segment 0: `TRAP. Trap no: 44B (Protect violation)`, P = 1 15052B |
| LED-FORTRAN-A01 | ND-500 :DOM | prints `No file open with this number` and ends | the same 412B FSCNT on file 100B (S43) |
| S3-CONFIG-E01 | ND-100 :PROG, 2 banks | loads; 143B RSIO; stops | MON 214B GetUserName has no ND-100 entry (S44) |
| S3-CONFIGURATION | ND-100 :PROG, 2 banks | the same as S3-CONFIG-E01, same P (000246) | MON 214B (S44) |
| NOTIS-DS-NO-D04 | ND-100 :PROG, 2 banks | loads; stops at its first monitor call | MON 322B GetSegmentNo (S45) |

### PED-ENG-J

![PED-ENG-J](images/programs-2026-12-04/ped-eng-j.png)

The log, in order: the program's start step opens `(SCRATCH)SCRATCH01:DATA` and is refused
(`MON OPEN: ... is open (1 opens, state 2), access 2 -> -2109`); PED's first call is 76B SETBS on file
100B (`File 100 not open`); then its text through 2B OUTBT and 0B LEAVE.

### LED-NEW

![LED-NEW](images/programs-2026-12-04/led-new.png)

Calls before the stop: 1B, 143B, 262B, 143B, 13B, 16B, 50B OPEN of DDBTABLES-E:VTM (given file 100B),
74B, 144B MAGTP, 74B, 144B, 43B CLOSE, 17B, 504B x2, 143B, 263B x2, 71B DESCF, 504B, then 412B FSCNT on
file 100B: `File 100 not open`, ERROR. The MMU then says `No data capability! domain=1 segment=0
vaddr=0x00000014`; the trap handler's 143B, 504B, 334B GETXM (error 7644B), 504B, 0B. 144B and 71B are
marked in-progress in ndmonlib (each logs "implementation incomplete").

### LED-FORTRAN-A01

![LED-FORTRAN-A01](images/programs-2026-12-04/led-fortran-a01.png)

The same 412B on file 100B; LED prints error 132B through 334B GETXM (`No file open with this number`)
and leaves.

### S3-CONFIG-E01 and S3-CONFIGURATION

![S3-CONFIG-E01](images/programs-2026-12-04/s3-config-e01.png)

Both stop at P=000246 with `[STOP] MON 214B: no ND-100 calling form (no calling.nd100 block in its
YAML)`, registers A=004402 D=000017 T=000000 X=000000 B=004613 L=013153 (by the YAML's ND-100 form, A
is the name buffer and X=0 asks for directory 0, user 0). The picture shows the second fault of this run: the stop text's later lines start at column 77 (S46).

### NOTIS-DS-NO-D04

![NOTIS-DS-NO-D04](images/programs-2026-12-04/notis-ds-no-d04.png)

Stops at P=000376 on MON 322B (A=000003, D=023447, X=000002, B=060670).

## Second run, after the ndmonlib fixes (2026-12-04, evening)

What changed: ndmonlib 04f0061 (S43, the terminal scratch file), 573613d (S47, no K-flag error line),
a4abd3b (S44, 214B on the ND-100) and 0b9c44a (S45, 322B on the ND-100, measured on lane 2 with nd-lang
probe MONSG). sintranx built from this tree with ndmonlib checked out at 0b9c44a (the commit pins
573613d, the newest one on GitHub; a4abd3b and 0b9c44a change YAML files and wait for the NDInsight
push), nd100x d438bec. Same way of running as above: a headless sintranx on a root of its own made by
`fill-run-root.sh` (which now also takes PED's UE-ERRORS-ENG-A:ERR), logged in as SYSTEM, the MCP `run`
tool at TERM 2, `--mon-log 3` and `4`, pictures with the MCP `screenshot` tool.

| Program | How far now | What stops it next |
|---|---|---|
| PED-ENG-J | the 76B on file 100B succeeds; prints `MAIN - Bad file number`, the banner and `PED:`; HELP lists commands; EXIT back to @ | the message before the banner and HELP lines joined by `&&` (S49) |
| LED-NEW | 412B FSCNT connects file 100B as segment 2; the screen is drawn (`LED:`, the date line, the `Main` bar); EXIT prints `<Exit LED Editor>` and goes back to @ | nothing seen yet; LED:INIT is missing in the root (open gives -46, LED goes on) |
| LED-FORTRAN-A01 | the same: `LED:`, ` Home Command Window  May 26, 1987.`, the `Main` bar; EXIT back to @ | nothing seen yet; LEDINIT-A:INIT missing (LED goes on) |
| S3-CONFIG-E01 | 214B gives `(0,0) SYSTEM'`, 262B the system info; stops at P=000653 | MON 336B TerminalFunction: no ND-100 form (S48) |
| S3-CONFIGURATION | the same as S3-CONFIG-E01, same P | MON 336B (S48) |
| NOTIS-DS-NO-D04 | 322B asks for the segment `DS1D`: P+1, A 177777B; prints `NO SUCH SEGMENT NAME` and ends | ndmonlib keeps no named segments (S50) |

Before the fixes the ND-100 runs logged `set_k_flag callback is NULL!` once per call; none now (S47).
144B MAGTP, 71B DESCF, 72B EESCF and 313B IBRISZ still log "implementation incomplete" in the LED runs;
they did not stop LED.

![PED-ENG-J after HELP](images/programs-2026-12-04/ped-eng-j-2.png)

![LED-NEW](images/programs-2026-12-04/led-new-2.png)

![LED-FORTRAN-A01](images/programs-2026-12-04/led-fortran-a01-2.png)

![S3-CONFIG-E01](images/programs-2026-12-04/s3-config-e01-2.png)

![NOTIS-DS-NO-D04](images/programs-2026-12-04/notis-ds-no-d04-2.png)

## Terminal (TDV 2200) faults seen, against the C# RetroTerm

- **Lines of the stop text start at the column where the line before ended (S46).** Not a fault of
  the terminal: the text ends its lines with LF alone. In the C# RetroTerm a TDV 2200 LF moves the
  cursor down and leaves the column (`TDV2115CompatibilityHandler.cs`, case 0x0A), as sintranx's
  terminal does. The writer is at fault.
- **A character past column 80 overwrites column 80** (seen in the same picture: `[ST3`, `-`). This is
  S29, already filed. The C# full reset sets end-of-line wrap on (`TerminalEmulatorBase.cs`,
  `AutoWrapMode = true` in the reset), its soft reset sets it off; which one a TDV 2200 window starts
  with in the C# program was not traced, so this is not called a fault here.
- No other terminal difference was seen: the programs stopped before drawing a full screen. PED and
  S3-CONFIG never reached their screen code.

## What ndmonlib needed, call by call (first run; items 1, 2, 3 and 5 fixed, see the second run)

1. **The terminal scratch file as file 100B in every program (S43).** Blocks PED, LED-NEW and
   LED-FORTRAN. The open at program start is refused because the file is already open (the open at
   core start, as file 64 = 100B, `mode=2, scratch`); afterwards 76B and 412B find no file 100B.
2. **214B GetUserName on the ND-100 (S44).** The YAML has the ND-100 form (A: 16-byte name buffer,
   X: directory index left byte, user index right byte, T: remote name; skip return on success, error
   in A); the handler has no `mon_work_214B`, so `gen_mon_calling.py` makes no ND-100 entry. The stop
   text says the YAML has no block, which is not so for 214B. Blocks both S3-CONFIG programs.
3. **322B GetSegmentNo (S45).** No `calling:` block in the YAML, and the handler is an empty stub that
   sets -1 (`TODO: Implement`). Blocks NOTIS-DS. Its ND-100 form is to be read from the manual and
   measured on lane 2.
4. **144B MAGTP and 71B DESCF**: used by LED before it stops, marked in-progress; they did not stop
   it. To be checked when LED gets past 412B.
5. **`mon_set_success: set_k_flag callback is NULL!` (S47)**: an ERROR log line on every successful
   call of an ND-100 program (39 in PED's short run). The nd500x glue gives a `set_k_flag`, the nd100x
   glue none.

## NOTIS-WP: what an install would need (not tried)

The floppies in `Frode/10079M07-NO` and `10079M08-NO` (labels: "NOTIS WP for ND-100", user
FLOPPY-USER, 1987-1988) hold, on `10079M07-XX-01S`: DDBTABLES-E04:VTM, INST-WP-100-M04:PROG,
WP-SETUP-M03:XCOM, TF-LIB-COMPRESS:PROG, WP-PRINTERS-L03:SYMB; on the `-NO-` disks WP-MAIN-NO-M07 (or
M08):PROG with its NYE-FUNK-WP-NO-M :STXT, :BDT, :TEXT and LANGUAGE-DEP-NO:LDEP. To install:

- the floppy files under a user FLOPPY-USER in the root (or a floppy drive: sintranx has no devices;
  an ND-100 IOX ends the program);
- WP-SETUP-M03:XCOM is a `^`-command script (`^GOTO`, `^IF`, `^TYPE`, `^CALL`, `^ON_ESCAPE`) that also
  uses `@DEFINE-TERMINATION-HANDLING`, `@ENABLE-` / `@DISABLE-TERMINATION-HANDLING` and
  `@NEXT-TERMINATION-COMMAND`; which SINTRAN program runs `:XCOM` files was not found here, and none
  of these commands is in sintranx;
- INST-WP-100-M04 and WP-MAIN are ND-100 :PROGs: they will meet at least S43 (scratch file) like PED.

## Third run of NOTIS-DS-NO-D04: named segments (2026-12-04)

sintranx with ndmonlib bbe8270 (named reentrant segments, BUGS S50) and nd100x 0ff5cbf. A headless
sintranx on a root of its own (fill-run-root.sh, plus DS-SEG1-D04:PROG and DS-SEG2-D04:PROG from the
floppy 210691D04-XX-01D), logged in as SYSTEM, the MCP `run` tool at TERM 1. Typed first, as the
installer's DS-LOAD mode file does: `LOAD-REENTRANT-SEGMENT (SYSTEM)DS-SEG1-D04 DS1D`, the same for DS2D,
then `DUMP-PROGRAM-REENTRANT NOTIS-DS (SYSTEM)NOTIS-DS-NO-D04 DSD`. `LIST-REENTRANT` then listed
`0B 1B 134B NOTIS-DS`, as lane 2 did. A second start of sintranx on the same root still had them
(SEGMENTS.JSON).

NOTIS-DS-NO-D04 now gets segment 132B from 322B for DS1D and goes on to its next call, where it stops:
`[STOP] 323B SegmentOverlay: reentrant segment 132; the shells load no reentrant segment (BUGS.md M45)`,
at P=000303, A=000003 D=023447 T=000050 X=000006. That is step 3 of `plan-reentrant-segments.md`: the
segment's pages.

![NOTIS-DS-NO-D04](images/programs-2026-12-04/notis-ds-no-d04-3.png)

## PED-ENG-J and "MAIN - Bad file number": the monitor-call log (2026-12-04)

sintranx b78316b with ndmonlib 9286183 (the monitor-call log, `mon_call_log.h`), a headless sintranx
on a root of its own (fill-run-root.sh), logged in as SYSTEM, started with `--mon-log`: every run wrote
`<root>/MON-LOG/PED-ENG-J-<date>-<time>-T<terminal>-<n>.LOG`, each call with its registers in and out,
every word it read or wrote, and its return. The MCP `run` tool started PED; the logs were read with the
MCP `mon_log` tool.

**At terminal 1 PED prints no message; at terminal 36 (the second window) it does.** The second run of
this file was at TERM 2, which is terminal 36 in SINTRAN III; that is why the message showed there.

PED's calls at terminal 36, in order (octal; 71B/72B pairs and 22B screen output left out):

| # | Call | In | Answer |
|---|---|---|---|
| 1 | 76B SetBlockSize | T 100B (the terminal scratch file), A 2000B | skip |
| 2 | 50B OpenFile | `UE-ERRORS-ENG-A`, type `ERR`, access 3 | skip, A 101B: the error-text file is file 101B |
| 3 | 76B SetBlockSize | T 101B, A 200B | skip |
| 4 | 143B ExecutionInfo | | A 0, D 44B, T 44B: the terminal's own number (1 at terminal 1) |
| 5 | 16B GetTerminalType | T 44B | skip, A 147B (103 decimal, the window's type) |
| 6 | 1B InByte | T 0 (the command line) | skip, A 215B (the CR that ends the line) |
| 112 | 117B ReadFromFile | file 100B, block 0, 2000B words to 032000B | P+1, 22B NO SUCH PAGE (an empty scratch file) |
| 115 | 120B WriteToFile | file 100B, block 0 | P+1, A 0 |
| 220 ... 337 | 117B / 120B | file 100B, blocks 0 to 2 | the same: read 22B, then written |
| 435 | 312B CheckMonCall | A 162B | skip |
| 436 | 143B ExecutionInfo | | D 44B, T 44B |
| 437 | **13B ClearInBuffer** | **T 44B, the number 143B gave** | **P+1, A 2B: Bad file number** |
| 438, 439 | 3B SetEcho, 4B SetBreak | T 44B | P+1, A unchanged |
| 440 ... 442 | 117B ReadFromFile | file 101B, blocks 0, 17B and 11B, 200B words | the text of error 2B |
| 443 ... | 2B, 22B | | `MAIN - Bad file number` on the screen |

Files: 100B is the terminal scratch file (`(SCRATCH)SCRATCH36:DATA`), open before PED starts (S43);
101B is UE-ERRORS-ENG-A:ERR, opened by PED itself; at terminal 1 PED later opens DDBTABLES as 102B
(the terminal tables). Nothing was "bad" about a file: the 2B came from 13B on the terminal's own
number. ndmonlib's ND-100 13B took only T 1 and gave 2B for every other number, an inference written
in its YAML. nd-lang probe MONTW had measured 13B at terminal 39 on lane 2: the own number (47B) skips,
another terminal gives 5B, 0, 2, 11B, 100B and 777B give 2B (nd-lang
`docs/measurements/terminal-numbers-2026-12-02.md` section 7). At terminal 1 the own number is 1, so
the fault never showed there.

Fixed in ndmonlib bd6b731 (13B YAML in NDInsight 5d2b2422): an ND-100 13B of 1 or of the own terminal
number goes on, another terminal 5B, any other number 2B. Run again at terminal 36: 13B of 44B gives
the skip return, PED draws its editor screen with no message, HELP (the key H) shows the help menu with
its boxes, and E ends PED back at @.

**The HELP lines joined with `&&`** (S49, second half) were not seen in these runs, at terminal 1 or
36: PED writes the help text with 2B CR and 2B LF at each line end and the TDV box characters as
`ESC N` and a letter, and the window draws them as boxes on lines of their own. Which change between
the second run and this one made the difference was not looked into.

PED reads its commands one key at a time (310B In8AndFlag gave one byte with T 100001B): `H` alone
shows the help, so typing `HELP` gives the help and then `E`, which is PED's EXIT. That is PED, not a
fault.

![PED-ENG-J at terminal 36 after the fix, HELP](images/programs-2026-12-04/ped-eng-j-3.png)

## S3-CONFIG-E01 after 336B and 343B were built (2026-12-05)

The steps of S48, in order. Each MON call was measured on lane 2 (SINTRAN III VSX/500 L on nd100x)
with an nd-lang ND-100 probe before it was built in ndmonlib; nd-lang
`docs/measurements/moncall-336b-nd100-2026-12-05.md` has the probe output.

1. **MON 336B, call 5.** The code before the call fills a three-word list with the addresses of the
   function code, the array length and the array, and loads A with the list's address; the dump gave
   function 301B (get SCSI device definition), length 1, array 2210B 0 5 44B. The constant compared
   with A after the call is 201B (illegal function code), P-relative at file word 1303B, not 25.
   Probes MONIB, MONIC, MONID: the skip return, A 0, D T X kept, words 2-4 the definition. Built in
   ndmonlib 24f4d55 (`mon_work_336B_Terminal`, BUGS M66).
2. **MON 343B CONFG, call 16 on.** Not in ndmonlib at all before. Entry from the NPL source
   (RP-P2-CONFG.NPL, MNCFG): A a list FUNCTION, INDEX, SUBINDEX, VALUE. Probe MONIE read functions 1,
   2, 4 and 5 for the indexes 0-77B. Built in ndmonlib 2087c8a and 8394374 (BUGS M67).
3. **Where it stops now: call 73**, MON 343B function 2, index 22B (TERMINALS). MNCFG counts the
   terminals in SINTRAN's timer table (TERCNT); ndmonlib has no model of that table and stops by name
   rather than give lane 2's 50B.

Run: a headless sintranx (MCP on a port of its own) on a root made for the run with S3-CONFIG-E01:PROG
and S3-CONFIG-E00:CNFG, logged in as SYSTEM, `--mon-log`, pins nd100x 4d2f10c and ndmonlib 8394374.
The MON-LOG (73 calls: 312B, 143B, 214B, 262B, 336B, 50B of the CNFG file, 76B, six 117B, 43B, then 58
343B):

```
#5 ND-100 MON 336B Terminal  return to 000654B
  in     A=004440B D=000001B T=000113B X=000003B L=013153B B=004613B
  out    A=000000B D=000001B T=000113B X=000003B L=013153B B=004613B
  return skip (P+2), ok
#16 ND-100 MON 343B Configuration  return to 043427B
  in     A=004462B D=000000B T=000000B X=004470B L=013153B B=004650B
  return skip (P+2), ok
#73 ND-100 MON 343B Configuration  return to 043427B
  in     A=004462B D=000000B T=000000B X=004470B L=013153B B=004650B
  return stopped: Configuration (343B): function 2B, index 22B is a live count in SINTRAN, not carried out
```

![S3-CONFIG-E01 at call 73](images/programs-2026-12-05/s3-config-e01-3.png)

The stop text's first line runs past column 80 and the last character overwrites column 80 (S29).
