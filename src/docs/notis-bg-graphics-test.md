# Running the NOTIS-BG graphics test inside sintranx

What this is: the recipe for running NOTIS-BG (Norsk Data's business-graphics program, C04,
ND-100) inside sintranx and drawing its example charts on a TDV 2200 terminal window with the
TD720 graphics board. It waits for ndterm's C terminal library (RetroTermWeb, the ndterm session)
to support TDV 2200 Tektronix graphics. Then the test is run here and checked against the
captures listed below.

Sources: the NDInsight session's measurements on D102 (2026-12-05); the retroterm-ibm session's
reading of the TD720 board firmware (ROM). Every fact names where it comes from. Anything not
checked is marked **NOT VALIDATED** and must be checked before it is relied on. Paths starting
`NDInsight/` are in the NDInsight repository; `RetroTerm/` is the RetroTerm repository.

## 1. The test program

- **There is no separate test program.** The test is NOTIS-BG C04 drawing its own example
  charts, as measured on D102 by the NDInsight session.
- **The examples, under user NOTIS.** Each needs a chart description (`:CDBG`) and its data file (`:DABG`):

| Chart | Description file | Data file | Result on D102 |
|---|---|---|---|
| Column chart | `BG-EX01-EN-C04:CDBG` | `BG-EX02-EN-C04:DABG` | draws |
| Pie chart | `BG-EX03-EN-C04:CDBG` | `BG-EX04-EN-C04:DABG` | draws |
| Line chart | `BG-EX05-EN-C04:CDBG` | `BG-EX06-EN-C04:DABG` | draws no curve; xterm draws none either, so the fault is in BG's own output |
| Page | `BG-EX07-...:PABG` | - | fails "No such file name": it names -C00 files, only -C04 exist |

  The full file names of EX03-EX07 as written in the table are taken from the pattern of EX01/EX02.
  **NOT VALIDATED**: read the real names from the file list in section 2.
- **Where the program decides about graphics.** The SHIFT+PRINT graphics check is in the program BG-UI2 (reentrant program
  BGEN2C), entry 2a54; the decision is made at 2da3, from the word set by routine 2571 (NDInsight session).
- **Not looked at:** DRAW B04, the link library BG-PART5-B03 and GPGS (**NOT VALIDATED**). The DRAW files are
  listed in `NDInsight/Installation/Software/NOTIS-BG-DRAW-TPE-MANUAL-COPY-STEPS.md` lines 109-125.

## 2. Files to install (ND-100 BG C04)

From `NDInsight/Installation/Software/NOTIS-BG-DRAW-TPE-MANUAL-COPY-STEPS.md` lines 60-100, which
gives sizes, page counts and file rights. Programs are listed at lines 69-86.

| User | Files |
|---|---|
| NOTIS | `BG-100-DUMP-C:MODE` (install mode file); `BG-100-FONTS-C04:DATA`; `BG-RAST-C04:PROG`, `BG-PR0..3-C04:PROG`, `BG-UI0..2-C04:PROG`; `BG-148-EN-C04:NDPF` (help text); the example files above |
| SYSTEM | `BG-PRINTERS-C04:SYMB` (its device names must be edited to match the machine); `BG-ERRORS-A:SYMB` (BG creates it itself) |

- **The install step:** `@MODE (NOTIS)BG-100-DUMP-C:MODE` dumps 8 reentrant programs (BGEN0C..2C, PREN0C..3C ...).
  So sintranx needs reentrant-program dumps working for this. The reentrant segment work is
  in `plan-rt-services.md`. Check what the mode file runs before the test.
- **ND-500 variant:** the same document, lines 33-58. It also needs `UE-ERMSG-EN-C00:ERR`.
- **Terminal tables:** `NDInsight/Installation/Software/VTM-TERMINAL-TABLES-INSTALL-GUIDE.md`. Whether BG needs them
  is **NOT VALIDATED**.
- **Where the real files come from:** the ND archive images named in that document. Real ND files never go into
  this repository. They go into a run root with `src/tools/fill-run-root.sh` (its sources are
  set in `src/local.mk`).

## 3. Data needed while it runs

- fonts: `BG-100-FONTS-C04:DATA`;
- printer table: `BG-PRINTERS-C04:SYMB`;
- help text: `BG-148-EN-C04:NDPF`;
- the chart description and data files of section 1.

Whether anything else is needed is **NOT VALIDATED**.

## 4. Starting it and drawing a chart

As measured on D102:

1. Log in as **NOTIS**. As SYSTEM, the fetch answers "No such file name".
2. `@NOTIS-BG`
3. `AF` (Archive Fetch) opens a form. Give drawer `SINTRAN`, folder `NOTIS`, document
   `BG-EX01-EN-C04:CDBG`, then CR.
   - The form can come up empty. Blank drawer and folder give "RR: Unknown system".
   - Clear a field with DEL before typing a second name.
4. `AF` again for `BG-EX02-EN-C04:DABG`.
5. SHIFT+PRINT, which is `ESC [ 4 5 _` on a 7-bit line, then 6 CRs for the Display form.
6. The chart stays up until a key is pressed. END is `ESC [ 4 8 _`.
7. **Restart BG between charts.** It will not fetch a document that is already in its work area; it
   shows the old one instead.

Conditions:

- **The line must be 7-bit.** On an 8-bit line BG gives error 356.
- **Terminal type,** read from the code by the NDInsight session:
  - BG accepts types 78 and 106 at once.
  - For TDV types 53..103 it asks the terminal, and the second character of the answer, O or W,
    picks type 116 or 106.
  - Which type D102's line was set to: **NOT VALIDATED**.
  - sintranx terminal windows are TDV 2200, 80x25.

## 5. What the terminal must answer

Bytes in hex, as captured on D102 (`bg-identify-answered.hex.txt`, section 6).

- **Identify:** at start BG sends `1F 1B 22 31 37 68` (US ESC " 1 7 h). It waits about 1.93 s for any
  answer; with none it later prints "This terminal has no graphic option".
- **Reply:**
  - `TD720 FW067 V1.4 (C) Copyright Digital Engineering, Inc. 1984` then CR (0D): 61 characters plus CR.
  - The text was read from the TD720 firmware (ROM routine 04F3; retroterm-ibm), and BG accepted it live.
- **Before each chart:** `1F 1B 22 35 3B 31 68 1B 22 37 3B 31 68 1B 2F 30 64 1B 22 31 64 1B 2F 31 3B 34 61 1B 2F 31 3B 34 3B 34 3B 34 62 1B 0C 18`.
  In words:
  - US;
  - ESC " 5;1 h (scaling off, board dots 0-719 x 0-335);
  - ESC " 7;1 h;
  - ESC /0d;
  - ESC " 1 d;
  - ESC /1;4a;
  - ESC /1;4;4;4b;
  - ESC FF;
  - CAN.
- **The picture:** `1F 1D`, then the vector stream, which ends `1F 18`.
- **After the key:** `1F 1B 0C 18 1F 1B 22 35 3B 30 68 18`, then the start text and the identify
  request again.
- **ESC x in the vector stream:** retroterm-ibm read in the board ROM that it selects line pattern 5, which
  `ESC /a` fills. **NOT VALIDATED** by the NDInsight session.
- **The board's full description:** `RetroTerm/docs/spec/TDV2200/TDV2200-GRAPHIC-OPTION-TD720.md`.

Added by retroterm-ibm (2026-12-05, from the board ROM and the captures):

- The end bytes after the identify text are CR after reset, and can be set by `ESC " 17;a;b l`
  (ROM 03EB). retroterm-ibm asks that the string bytes are re-checked in the ROM before they are
  coded.
- `ESC " 5;1 h` sets ROM flag F09F (coordinates as board dots).
- ESC FF erases the picture and, per the RetroCore run, the text screen too.
- ESC ENQ answers a status byte (35h text mode / 31h graphics mode), then x and y as two Tektronix
  bytes each, then CR. With `5;1 h` on, the position is in dots. Whether BG sends ESC ENQ or GIN
  during a chart: not seen in the captures (**NOT VALIDATED** that it never does).

These are requirements on ndterm's TDV 2200 graphics, and are already listed in
`spec-tektronix-library-needs.md`: the identify reply, the ESC " commands, the 720x336 board picture.

## 6. Captures to check against

All in `NDInsight/Installation/Software/ND-210793/captures/2026-12-05/` (checked present 2026-12-05):

- **Pictures:**
  - `bg-chart-run2-during.png`, `bg-ex03-ex04-pie.png`, `bg-ex05-ex06-line.png`;
  - `flicker-check/col-final.png` (column), `flicker-check/pie-4559060-final.png` (pie).
- **The whole line traffic both ways, in hex:**
  - `bg-identify-answered.hex.txt`;
  - `bg-ex01-ex02-gifrun.hex.txt`, `bg-ex03-ex04-gifrun.hex.txt`, `bg-ex05-ex06-gifrun.hex.txt`.
- **`xterm-oracle/`:** the exact chart byte streams (`ex01-ex02.raw.bin`, `ex03-ex04.raw.bin`,
  `ex05-ex06.raw.bin`), and xterm's Tektronix 4014 window drawing each of them
  (`xterm-ex0*-raw.png`). These are the first test for ndterm's C code. Feed the stream, then compare the picture.
- **The whole process,** fetch to chart, for all three charts: `bg-charts-process.gif` and `frames/`.
- **RetroTerm's test server** plays BG chart streams through any terminal (menu 5, entries N, P, L):
  `RetroTerm/src/tests/RetroTerm.TestServer/App/Data/notis-bg-car-sales.bin`,
  `notis-bg-animal-farm-pie.bin` and `notis-bg-smoothed-curve-line.bin` (files checked present).

## 7. The test in sintranx (when ndterm's TDV 2200 graphics are done)

1. **Library test, no SINTRAN.** Feed each `xterm-oracle/*.raw.bin` into ndterm's C library and compare the
   picture with the xterm picture and the D102 capture. That proves the library before BG runs.
2. **Install.** Fill a run root with the files of section 2 (user NOTIS and SYSTEM, quotas in
   USERS.JSON), and run the install mode file. Every stop is a sintranx/ndmonlib gap, handled the usual
   way: measured on lane 2, then built.
3. **Run.** Open a TDV 2200 terminal window, log in as NOTIS, and follow section 4 for EX01/EX02 and EX03/EX04.
   Check that sintranx's terminal answers the identify request (section 5), from ndterm's library and
   not from sintranx.
4. **Compare.** Take a settled screenshot of each chart and compare it with the captures. Record differences
   by name. EX05/EX06 drawing no curve is BG's own fault, as on D102.
5. **Automate.** An MCP-driven test that runs steps 3 and 4 and checks the picture, in sintranx's
   test set, skipped with a message when the ND files are not present.

## 8. Open points

- The exact names of EX03..EX07 and DRAW B04 / GPGS files: read from the install document.
- The terminal type number for a TDV 2200 with TD720: measure.
- Whether the terminal tables are needed: check.
- The ESC x line pattern: validate.
- The ND-500 variant: later.
