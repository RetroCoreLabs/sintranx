# Tektronix 4010/4014 and GKS in sintranx (analysis, 2026-12-05)

The owner asked: should Tektronix 4010/4014 drawing (which the TDV 2200 supports) go into the
sintranx kernel for speed, and should sintranx support GKS directly? This builds on the files
already here: `plan-tektronix.md` (parked 2026-12-02), `research/gks-support.md`,
`research/gks-hunt.md`, `research/gks-in-the-window-call.md`, `graphics-library.md`, the 175B
drawing batch, `src/draw/raster.[ch]` and `src/gfx/`.

Each claim says where it comes from. "Not checked" marks what is from memory or reasoning.

## 1. The Tektronix 4010/4014 protocol

Sources: the 4014 manual `docs/spec/Tektronix/4014-um.pdf` in the RetroTerm repository, and
DEC's VT330/340 "4010/4014 Mode" chapter as RetroTerm worked through it in
`docs/TEKTRONIX-4014-GAP-2026-08-17.md` (RetroTerm repository). The PDFs were not reopened
for this analysis.

Taken from those files:

- Mode bytes: GS draws vectors, FS plots points, RS is incremental plot, US returns to text,
  a bare CAN leaves graph mode.
- An address is 4 bytes of 5 bits each.
- Escapes: `ESC FF` erases the screen; `ESC 8`..`ESC ;` set the character size (74x35 up to
  133x64); `ESC a`..`ESC g` set the line style; `ESC CAN` makes the terminal ignore data;
  `ESC ETB` makes a hard copy; `ESC ENQ` asks for status; `ESC SUB` raises the crosshair.
- Text wraps at the margin instead of scrolling. A real 4014 is a storage tube: what is drawn
  stays until `ESC FF`.

From memory, not checked:

- The 4014's 12-bit addressing (an extra byte carrying the two low bits of X and Y).
- The focus and write-through beam codes.
- The incremental-plot letters.
- The byte order of the crosshair reply.
- The whole Tektronix 4105 colour protocol.

## 2. The TDV 2200 graphics option

Source: `docs/spec/TDV2200/TDV2200-GRAPHIC-OPTION-TD720.md` in the RetroTerm repository.

- It is a separate board, TD720, with its own Z80 and firmware from Digital Engineering (1984).
- It speaks Tektronix 4010/4014 plus the board's own `ESC " n h` commands. These come from
  Digital Engineering's firmware; nothing shows they are ND's, and no manual for them exists
  (the 1982 Retro-Graphics manual does not have them). The `h` dispatches through a jump table
  at ROM 0430, indexed by n. Two entries are decoded: `ESC " 17 h` = identify, and
  `ESC " a;b l` = set the two end characters (RAM F0A7/F0A8). The rest of the ROM dispatch
  (U61, 023B and 0284) handles GS, FS, RS, US, CR, BEL, CAN (only when RAM F072 = 3), ESC FF,
  ESC SUB, ESC ENQ, ESC ETB, ESC 0-3 character size, ESC lower-case line style, and private
  groups `ESC "`, `ESC /`, `ESC '`, `ESC *`. The bytes are matched; each routine's meaning is
  the Tektronix standard one but not read.
  (ndinsight session, 2026-12-05; NDInsight `Installation/Software/ND-210793/RETROTERM-TDV-8BIT-MODE-SPEC-2026-12-04.md`
  section 8b. The session retroterm-ibm owns the Ghidra work on the ROMs.)
- Identify reply (ROM routine 04F3, confirmed in Ghidra by retroterm-ibm): the text
  `TD720 FW067 V1.4 (C) Copyright Digital Engineering, Inc. 1984`, then F0A7 and F0A8, each sent
  only if not FF. The reset values are 0D and FF, so the reply is the text plus CR.
- NOTIS-BG (BG-UI2 octal 022640-023041) sends `1F 1B 22 31 37 68` at start and polls up to 20
  times (about 1.9 s). With no answer it says "This terminal has no graphic option". With an
  answer it reads up to 7 more bytes and tests the 2nd character of that read (AND 0177):
  'O' = terminal type 116, 'W' = 106. Guess, not checked: the first read takes "TD720 ", so the
  tested character is 'W'.
- ESC ENQ (ROM 07BA) and crosshair replies (1EB1 / 1BF7, chosen by RAM F0A9): not read. The
  "7-byte ESC ENQ reply" below is the C# RetroTerm's TDV reply; it is not confirmed against
  the TD720 ROM.
- There is no separate "graphics on" command: GS, FS or RS start drawing; US or CR return to text.
- NOTIS-BG sends `ESC " 17 h` at start and refuses to draw if the identify text does not come back.
- The resolution is 720 x 336. How the firmware scales Tektronix coordinates onto that, and
  how the drawing shares the screen with the 80x25 text, are not read from the ROM yet.
- The C# RetroTerm has it all (`Tek4014Emulator.cs`, `TektronixVectorDecoder.cs`, and the TDV's
  7-byte ESC ENQ reply).
- The RetroTermWeb C library, which ndterm and the sintranx console are built from, has no
  Tektronix code yet (sintranx `src/CMakeLists.txt` line 76, `console.h`).

## 3. ND software that draws this way

Searched with `ndfs_scan` over 1511 archive images (367 could be opened).

Found:

- NOTIS-BG C04 and NOTIS-DRAW B04 as ND-100 `:PROG` files: `(NOTIS)BG-UI0..2`, `BG-PR0..3`,
  `BG-RAST`, `NOTIS-BG-SW-B02`, `DRAW0..3-B04` and their fonts, on several disc images
  (MacDisk, scsi-1, scsi-k, test).
- GRAFS (1981) and the test program GRAPHIC-TERM-B00.

Not found:

- No file named GPGS, GKS, Plot-10 or Tektronix.
- GPGS is linked into NOTIS-BG. Its texts ("*** GPGS error number ... in routine ...",
  "Driver not implemented or at least not loaded") are in `(NOTIS)BG-PR0-EN-C04:PROG`, the
  print and plot part, and only there among the eight C04 programs. The link library
  BG-PART5-B03 holds the GPGS entry points (NDInsight `Developer/Workflow/LINK-LIBRARY-NAME-INDEX.md`
  line 2978). Whether the screen parts (BG-UI*, BG-RAST) draw through GPGS is not checked.
  No stand-alone GPGS is on any disc image. (ndinsight session, 2026-12-05.)
- GPGS-F is a device-independent FORTRAN graphics library from Delft and Nijmegen, made in
  FORTRAN by NORSIGD at RUNIT Trondheim from 1975. Its manual's appendix E (GPGS-F User's
  Guide, 8th edition 1995, norsigd.no) gives the drivers:
  - 20 = Tektronix 4010-4013 and compatibles;
  - 21 = 4014-4015;
  - 62 = 4105;
  - 63 = Tandberg TDV 2200 with graphic option;
  - 55 = TDV 2215 semigraphics;
  - 73 = ND Technostation.

  The bytes driver 20 sends are not known; no capture exists, because NOTIS-BG has never had
  its identify answer. Full table: NDInsight `Developer/Graphics/GKS-AND-GPGS-GRAPHICS-LIBRARIES.md`.
- GRAFS (floppies "GRAFS, Norsk versjon, 5-5-81") holds a database and VTM screen forms. The
  name does not prove it is graphics. GRAPHIC-TERM-B00:FONT and :TEST (floppy 210523G02) have
  not been opened.
- No ND-500 drawing program.

NOTIS-BG draws through GPGS, not GKS (NDInsight `Installation/Installation-Description/ND-10724-2-EN.md`
line 832: GPGS driver numbers, NOTIS terminal 20, Tektronix 4105 62). ND-GKS (ND-210753,
FORTRAN 77, ISO 7942 level 2B) existed with drivers for HP 7475, Tektronix 4014, Tektronix 4105
and an ND terminal with a graphics option; its manuals are not in NDInsight and no copy of it
was found.

Whether NOTIS-BG runs on sintranx today is not checked. It needs the TD720 identify answer
first, and its sister program NOTIS-DS stops at the User Environment server.

## 4. Options

### a. Tektronix drawing only in the terminal library - recommended

Port Tektronix 4010/4014 into RetroTermWeb C from the C# code, with the existing C#-against-C
comparison tests. This is what the hardware does: the program sends bytes, the terminal draws.
One implementation then serves ndterm, ndtermx, the sintranx windows and ssh users alike.

### b. A Tektronix layer in the kernel - not recommended

Reasoned, not measured:

- At 9600 baud a real terminal managed about 190 vectors a second.
- In sintranx each monitor call is one hand-over to the kernel thread (`nd100.c` line 84),
  roughly microseconds (an estimate). Output already runs hundreds of times faster than the
  real line, and decoding the bytes costs next to nothing.
- A kernel layer would be a second copy of the terminal, and it could draw things no real
  terminal did.
- If output speed ever matters, the fix belongs in the general output path, where text gains
  too.

The missing measurement: 10,000 vectors sent one byte per call against one string per call.

### c. GKS for native programs through the window call (175B) - recommended, as designed

Batched drawing through 175B is where the real speed is, and windows redraw themselves.

- GKS output must never be turned into Tektronix bytes inside sintranx, or the other way round.
- A GKS "Tektronix terminal" output for remote users could come later. It would write bytes
  like any other program.

### d. CGM picture files and HP-GL plotters - later

These are converters from the stored 175B drawing stream, run as print services once printing
exists.

## 5. Recommended order of work

1. Port Tektronix 4010/4014 into RetroTermWeb C.
2. Add the TD720 parts the ROM shows: the identify answer, the ESC ENQ reply, the crosshair reply.
3. Run NOTIS-BG C04 on real SINTRAN in nd100x (lane 2) and capture the bytes it draws with.
4. Run NOTIS-BG in sintranx.
5. Measure the output path once (option b).
6. GKS on 175B: output first, then segments, then input.
7. CGM and HP-GL.
8. Tektronix 4105 colour, only if a real program needs it.

## 6. Open questions for the owner

1. Where the Tektronix code lives: in the shared terminal library, or in sintranx's own console
   as `plan-tektronix.md` says today.
2. One drawing engine or two: the terminal library and the window call share one piece of code
   for lines, styles and text, or keep one each.
3. Picture size: keep the 1024x780 picture decided on 2026-12-02, or read the TD720 ROM first
   and copy its exact 720x336 mapping.
4. A Tektronix layer in the kernel: no, or decide after the measurement.
5. Tektronix 4105 colour: later, or plan it now.
6. GKS output: to windows only, or also to remote Tektronix terminals.
