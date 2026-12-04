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
