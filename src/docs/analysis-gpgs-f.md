# GPGS-F and sintranx (analysis, 2026-12-05)

Source: NDInsight `Developer/Graphics/GPGS-F-Users-Guide-8th-edition-1995.pdf`, read in full
(347 pages; the last PDF page, 348, is empty). Page references are "manual page / PDF page".
"Manual says" is the document; "Reasoning" is ours.

Related: `analysis-graphics-tektronix-gks.md`, `spec-tektronix-library-needs.md`.

## 1. What GPGS-F is

- GPGS-F version 9503. Designed at Delft and Nijmegen; NORSIGD wrote the standard-Fortran
  version at RUNIT, Trondheim, in 1975 (xi/11). The 8th edition adds multi-window devices,
  more retained segments, unlimited library segments and 8-bit text, and is fully backwards
  compatible (xi/11).
- **Device independence:** everything that depends on the device lives in a separate *device
  driver*. Adding a device means adding a driver plus a table entry (1-1/17).
- The first call must be `GPGS`. Up to four devices can be open at once, but output goes only
  to the active one (1-1, 1-2/17-18).
- **Graphic mode:** GPGS switches the device into graphic mode when a segment opens
  (`BGNPIC`) and back to text when it closes (`ENDPIC`). `UPDAT(0)` forces text mode and
  empties the buffer. No other I/O should happen while a segment is open (1-5/21).
- **On ND (Appendix D, D-1/223):** output goes to a Fortran file number or a SINTRAN logical
  device number, by default the program's terminal. Files need access RW, or W for
  write-only drivers. Linking is "installation dependent" and not described. The font file is
  `(GPGS)GPGS-FONTS-xxx:DATA` on "ND-500(0)" (A-3/207).

### Coordinates, windows, clipping (Ch.2)

- Three systems: user coordinates, window coordinates (after the 4×4 transformation matrix),
  and NDC.
- NDC 0..1 is the largest *square* on the display, origin lower left; the longer side goes
  beyond 1.0 (2-2/24).
- `WINDW`/`VPORT` (and the 3D forms) set the window and viewport; `CLICTL` turns clipping on
  (it is off at start).
- **Order:** user → matrix → clip → **handed to the driver** → the driver maps window to
  viewport to NDC, then to device units (2-4/26).

### Segments and drawing

- Everything is drawn inside a segment, `BGNPIC(id)` ... `ENDPIC` (3-1/29).
- Primitives:
  - lines (`LINE` and its family), arcs (`CIRC`/`CIRD`, hardware or software through
    `SOFCIR`), ellipses, markers;
  - polylines (`TAB*`), curves (`CURV*`), polygons with fill (`POLY*`), pixel arrays
    (`PIXARR`, read back with `DATPIX`).
- Text: `CHARC`; sizes `CSIZES`/`CSIZEL`; slant, rotation and alignment; fonts 0-7 (0 built in,
  1-7 from the font file); national 7-bit sets (`CLANG`, 3 = Norwegian).
- **Line types:** 0 invisible, 1-5 fixed (solid, endpoint, dotted, dashed, dash-dot); 6 and up
  depend on the driver; user patterns go in 6-15 (`LPPATT`).
- **Colour:** an index into the driver's table; 0 is the background. The default table is
  black, white, red, green, blue, cyan, magenta, yellow. Monochrome devices use
  grey = 0.30 R + 0.59 G + 0.11 B (Ch.11).
- **Transformations:** translate, scale, rotate, shear, perspective, axonometric; a stack of 10
  (Ch.6).
- **Stored segments** (Ch.14-17):
  - pseudo segments, device-independent, kept by driver 0 in buffers or library files;
  - retained segments, belonging to one terminal and kept in the device or by the SIMU module.
  - In SIMU, selective erase means drawing the segment again in the background colour, which
    leaves holes where segments overlap (16-2/148).
- **Input** (Ch.8):
  - tools: 2 text, 3 pick, 101-199 valuators, 201-299 locators, 400-499 buttons, 900-999 escape
    functions;
  - request, sample and event modes. No driver supports event mode (8-5/83).
  - Echo types: 5 crosshair, 6 cursor, 7 rubber-band line, 8 rectangle, 10 drag.
  - Escape 920 sends characters straight to the device.
- **Capability record:** `DATDEV` (23-4..23-6). In effect it is each driver's capability table:
  storage method, hardware text sizes and directions, circles, colour table, fill, pixels,
  priorities, windows.
- **Errors:** a 7-word error vector; severity 3-4 stops by default; `ERROUT` can be replaced
  (Ch.24).
- **C binding:** `c_` plus the routine name, values in, pointers out (Appendix H).
- **MICRO-GPGS-F:** a 2D subset with the same driver interface (C-1).

### The driver interface

Manual says:

- A driver is a separate module, chosen by number through `NITDEV`, with a 4-letter name used
  when linking (1-2, E-1/225).
- What GPGS passes to a driver is "Device Independent Picture Code (DIPC)". Driver 2 SNAP dumps
  it as text, driver 3 META writes it as an ASCII metafile (played back by METASHOW), and
  driver 8 FILE writes it as binary (E-3/231, E-4/232).
- `INQDRV` tells whether a driver is linked into the program (1-5).

Not in the manual: the DIPC format, the driver entry points and calling convention, how the
driver table is built, or how linking works on SINTRAN.

Reasoning: a SNAP or META capture on a real system would show the driver interface exactly.

### Drivers that matter here (Appendix E; full table on E-1/227)

**20 / 21 TX14, Tektronix 4010-13 / 4014-15** (E/246-247):
- Viewport 1.3 × 1.0. Spot 1/780 (20) and 1/3120 (21). Reasoning: that is 1024×780 and
  4096×3120 addressing.
- One colour; no selective erase.
- Text in hardware: 1 size (20) or 4 sizes (21).
- Graphic cursor with the key returned through `REATOL`; bell (tool 4).

**63 TDGO, Tandberg TDV 2200 with graphic option** (E/262):
- Viewport 1.379 × 1.0; 0.190 m per NDC unit; **spot 1/522 × 1/336**.
- One colour (fixed table, length 1).
- **Solid polygon fill, 10 predefined patterns, 9 user patterns of 8×8, pixel arrays drawn and
  read back.**
- **Selective erase. 5 hardware line types. Hardware text in 9 sizes and 4 directions.
  Hardware circle arcs.**
- Graphic cursor plus key; bell; escape 920; pick with 10 levels.

**55 TD22, TDV 2215 semigraphics** (E/257): viewport 1.06 × 1.0; spot 1/150 × 1/75; the cursor
is triggered by an alpha key plus CR.

**62 TX05, Tektronix 4105** (E/261): 7 colours, fill, patterns, 9 line types, 10- or 12-bit
coordinates.

**73 TECH, ND Technostation** (E/273); **75 NOWS, ND OWS-55/85** (E/275); **87 LASR**,
Tektronix-mode laser printers (E/283); **91**, ND 720/730 laser printers (E/287); **90**,
PostScript; **35**, ISO CGM.

### The key finding for the TDV 2200 work

Reasoning, not verified: driver 63 lists hardware circles, polygon fill, 8×8 patterns, pixel
readback, selective erase and 9 text sizes. A plain Tektronix 4010 has none of these. So **the
TD720 almost certainly has commands beyond plain 4010** (the board's own `ESC "`, `ESC /`,
`ESC '`, `ESC *` groups are the likely place), and a program linked with driver 63 sends them.
A decoder for plain 4010/4014 alone will not be enough for NOTIS-BG if it uses driver 63.

Also reasoning: spot 1/522 × 1.379 ≈ 720 points across and 336 down, which matches the TD720's
720 × 336.

The manual gives no byte codes for any driver.

## 2. Options for sintranx

The fact that limits everything: drivers are linked into the program (E-1, 1-5, D-1). NOTIS-BG
already holds its GPGS core plus whatever drivers it was linked with. Which ones is not
verified; a symbol dump or an `INQDRV` probe would tell.

### a. GPGS stays inside the ND program, as on the real machine

The program's driver sends terminal bytes; the terminal library decodes them.

- **sintranx must:**
  - decode exactly what the linked driver sends: 4010 for driver 20, 4014 (12-bit) for 21, the
    TD720 extensions for 63;
  - pass the bytes untouched;
  - answer the cursor (position plus key), the bell and, for 63, pixel readback;
  - handle the switches between graphic and alpha mode.
- **Gives:** every existing program unchanged.
- **Faithful:** the most. **Cost:** a full TD720 decoder with its replies. **Speed:** fine.

### b. A sintranx driver at GPGS's driver boundary

- A new driver number would only reach programs relinked with it.
- Swapping driver code inside an already-linked program would be a binary patch, a stand-in,
  and is not allowed.
- It would need the undocumented driver interface (DIPC and the entry points), carved from the
  GPGS library or from SNAP dumps.
- It is a device that never existed. **Not recommended** unless the interface is recovered.

### c. GPGS as a native sintranx API for new .snx and PLANC programs

- The manual specifies it well: about 230 routines with exact arguments (Appendix F), a C
  binding (Appendix H), error numbers (Appendix I) and a capability record.
- Run it as a library inside the program that sends MON 175B batches (one batch per
  `UPDAT`/`ENDPIC`), as real GPGS keeps its core in the program.
- Not as a kernel service: that would load the one kernel thread with transformations, fonts
  and segment storage, which the real system never did.
- It is a new implementation of a documented API, and must be named that way, never presented
  as the real GPGS.
- **Compared with GKS:** GPGS is what ND and NOTIS programs actually used; the ideas are close
  (NDC, window and viewport, segments, input modes, pick).

### d. Both, with one drawing model underneath

The TD720 decoder and the native library (or 175B) feed one set of drawing steps: vectors,
text, fill, pixels, cursor. This is sound only if the emulated path keeps the TD720's real
limits (one colour, its resolution, its text sizes) and is never quietly "improved".

### Where the GPGS library is (for carving later; owner 2026-12-05: "document where it is, carving later if needed")

- **Linked into NOTIS-BG C04.** The GPGS texts ("*** GPGS error number ... in routine ...",
  "Driver not implemented or at least not loaded") are in `(NOTIS)BG-PR0-EN-C04:PROG`, the
  print and plot part. They are in that file only, of the eight C04 programs. Whether the
  screen parts (BG-UI*, BG-RAST) also draw through GPGS is not checked.
- **The library itself:** the link library `BG-PART5-B03` holds the GPGS entry points
  (NDInsight `Developer/Workflow/LINK-LIBRARY-NAME-INDEX.md` line 2978). That is the file to
  carve for the driver interface (DIPC and the entry points).
- **The disc images:** the NOTIS-BG C04 and NOTIS-DRAW B04 programs are on the archive images
  MacDisk, scsi-1, scsi-k and test (see `analysis-graphics-tektronix-gks.md` section 3).
- **Not found:** no stand-alone GPGS anywhere (no user GPGS, no `(GPGS)GPGS-FONTS-xxx:DATA` font
  file) on the 367 readable images. NORSIGD's own library and its manual are at norsigd.no.
- **What would answer the driver question without carving:** run a program linked with
  driver 2 (SNAP) or 3 (META) to dump DIPC; `INQDRV` lists the drivers a program has linked.

Sources: the ndinsight session, 2026-12-05; NDInsight `Developer/Graphics/GKS-AND-GPGS-GRAPHICS-LIBRARIES.md`.

## 3. Suggested order of work

1. Find which GPGS drivers NOTIS-BG has linked (symbols, or an `INQDRV` probe).
2. Capture the terminal bytes for driver 20 and driver 63 on lane 2. This needs the TD720
   identify answer first (see `analysis-graphics-tektronix-gks.md`).
3. Get the TD720 extension commands from the ROM (retroterm-ibm's Ghidra work).
4. Build the decoder and its replies in the terminal library (the ndterm session; sintranx's
   needs are in `spec-tektronix-library-needs.md`).
5. Build the shared drawing model under MON 175B.
6. Build the native GPGS-style C library for new programs, if wanted.

## 4. Points for the TD720 work

- Driver 63's capabilities are listed above.
- GPGS does hard copy by drawing again on a background device (`BACDEV`, Ch.19), not by a
  terminal copy command.
- The crosshair is locator echo type 5. Drivers 20, 21 and 63 only say "graphic cursor".
- GPGS treats graphic and alpha as two logical screens (8-11/89).

## 5. Errors in the manual

- The `WINNDC` arguments are misprinted (8-14).
- Appendix F says COTHSV uses "the HLS colour model".
- Driver 91 is named NDLA in Table E.1 but 'LASR' in its page heading.
