# GKS support in sintranx - research (2026-12-02)

Research only. No repository file changed. "Judgement" marks my own opinion. "UNVERIFIED" marks things I did not check in this session.

## 1. What ND shipped for GKS

Only one ND GKS product sheet was found.

| Fact | Source |
|---|---|
| Product **ND 210753 "GKS 2D for ND-500"** | NDInsight `Installation/Product-Info/ND-210753-A1-EN.md` lines 3-5 |
| "GKS-2D-500 is a set of FORTRAN subroutines"; "FORTRAN 77 subroutine library" | same file, lines 39, 90 |
| Follows ISO 7942; "conforms to level 2B. (Will be extended to 2C.)" | lines 41-43 |
| Primitives: polyline, polymarker, fill area, text, "cell area", plus circles, ellipses, splines (these three are ND additions, not in the standard - judgement from the standard's list) | lines 47-53 |
| Attributes: colour, line type, line width, text font | lines 55-59 |
| Segments; copy, translate, rotate; highlighting, visible, detectable; WISS (shared segment store) | lines 61-70 |
| Input in sample and request mode; event mode only "in level 2C" | line 72 |
| Drivers included: **HP 7475 plotter, Tektronix 4014, Tektronix 4105, ND 103240 terminal** (ND 103200 + 103210 graphic option) | lines 74-78 |
| Needs ND 210190 FORTRAN for ND-500 | line 142 |
| Manuals: ND-GKS User Manual **ND-65.019.1 EN**, ND-GKS Reference Manual **ND-65.020.1 EN** | lines 148-149 |
| The ND 103200 graphic option makes the terminal "Tektronix 4010/4014 compatible", 720 x 336 dots | `Installation/Product-Info/ND-103200-A1-EN.md` line 120 |
| TECHNOVISION CAD workstation (ND 9752) has "128 Kbyte EPROM GKS firmware" on its own 68000 | `Installation/Product-Info/ND-9752-A1-EN.md` line 73 |
| Service handbook: board slot "P12 RAM/ROM GKS", ND 110094 "Tek Graphics" board for controller ND 110091 | `Reference-Manuals/ServiceManuals/ND-NDSH02-03-EN.md` lines 20386-20406 |
| SINTRAN terminal type list has Tektronix 4105 (type 78) and 4125 (94) | `Developer/MON/Monitor Calls.md` lines 29358, 29370 |

Not found: any ND-100 GKS, any PLANC, Pascal or C binding, any metafile (GKSM/CGM) driver. Searched NDInsight with `\bGKS\b` (4 files, all listed above). The two manuals ND-65.019/65.020 are **not** in NDInsight (no hit for "65.019" or "65.020").

## 2. Do we have the real ND GKS binaries?

**No - not found.** Method: `ndfs_scan.py` over `the ND disc-image archive`: 1511 images, 367 opened as NDFS. Name `*GKS*`: 0 files. User `*GKS*`: 0. Positive control `FTP-CLIEN*` on the same run: 24 hits, so the scan works. Also tried `*GRAPH*` (only `GRAPHIC-TERM-B00:FONT/:TEST`, which is a terminal test, not GKS), `*TEK*`, `*PLOT*`: nothing GKS. No file or folder named `*210753*` or `*gks*` in `the ND disc-image archive` or NDInsight apart from the product sheet.
Not searched: volume labels for "210753" (a distribution floppy would carry that label, skill ndfs-images says so) - worth one more pass. UNVERIFIED.

So option (a) below cannot be done today. It needs the binary from a collector, or the ND-500 FORTRAN library from some tape.

## 3. Ways to support GKS in sintranx

**How ND GKS reaches the screen.** Its drivers are for Tektronix 4014/4105, the ND 103240 terminal (itself Tektronix 4010/4014 compatible) and an HP plotter. These are all serial devices that take escape/byte codes. So, by inference (UNVERIFIED - the reference manual is missing), ND GKS writes byte streams to a terminal or plotter line through normal SINTRAN output, not through a special MON call. Tektronix 4010/4014 coding is publicly documented (Tektronix 4014 manual; many open emulators, e.g. xterm's Tek mode).

**(a) Run ND GKS unchanged; sintranx terminal window understands Tektronix 4014 (and later 4105).**
- Cost: Tek 4014 decoder in the terminal window: vectors, alpha mode, GIN (crosshair input) - judgement: small, about 1-2 weeks. 4105 adds colour and areas: more.
- No new MON call. Also helps any other ND program that draws Tek (NOTIS-BG, `ND-103200-A1-EN.md` line 122).
- Blocker: we have no ND GKS binary. Only FORTRAN, only ND-500, level 2B.

**(b) Our own GKS (C library for native programs; FORTRAN and PLANC bindings) on MON 175B canvas.**
- Fits the plan in `src/docs/research/ui-model-research.md` lines 82-84, 122 (MON 175B function range 400-477 "drawing on a canvas") and line 169 (retained canvas: sintranx keeps the primitive list and redraws).
- Cost: judgement - level 0a/0b output + request input: weeks; level 1 with segments: more; 2C with event input: months. Bindings in FORTRAN and PLANC per ISO 8651-1 style names (GPL, GPM...).
- Programs written against ND GKS (FORTRAN, ISO names) should compile against it unchanged; ND extras (circles, splines) would need adding.

**(c) Both.** Tek window for old binaries; own GKS for new code. Judgement: the end state, but (a) waits on the binary.

**Mapping GKS onto a 175B canvas (judgement, the canvas is not built yet - `wincall.h` has no drawing functions today):**

| GKS | On the canvas |
|---|---|
| Polyline, polymarker, fill area, text | direct primitives in the canvas list |
| Cell array | needs a pixel-block primitive (big records; needs a count/batch call) |
| Attributes (colour index, line type/width, marker, text font/height, fill style) | state records in the list; bundle tables kept in the library |
| Transforms (window/viewport, NDC) | in the library; canvas gets device pixels |
| Segments | best kept by sintranx (it is retained already): named groups in the list, with visible/highlight/transform |
| Locator, stroke | mouse position/drag events on the canvas |
| Pick | needs sintranx to hit-test segments |
| Choice | buttons/menu elements |
| Valuator | slider element |
| String | text-field element |
| Request mode | WAIT-EVENT (blocking) |
| Sample mode | WAIT-EVENT with `SX_WIN_POLL` (`wincall.h` line 80) plus last-state query |
| Event mode | the existing event queue (`SX_WIN_QUEUE` 64, `wincall.h` line 51) |

## 4. The standard and open code (all UNVERIFIED this session - from memory, not fetched)

- ISO 7942:1985 (GKS), later ISO/IEC 7942-1:1994; bindings ISO 8651-1 FORTRAN, -2 Pascal, -3 Ada, -4 C. Sold by ISO; not free. Free text: draft/ANSI-era descriptions and books (e.g. Hopgood et al. "Introduction to the Graphical Kernel System"), and the GR/GLI documentation.
- Open code: GR framework `gr/lib/gks` (C, many drivers including Tek, PostScript, X, Qt); xgks (C, level 2C, X11, old); "GKS" in some netlib/fortran archives. Size: not measured.

## 5. Recommendation and plan (judgement)

1. Search once more for ND 210753 media by volume label; ask collectors for ND-65.019/65.020 manuals.
2. Add a Tektronix 4010/4014 mode to the sintranx terminal window (useful even without GKS).
3. Design the 175B canvas with GKS in mind: segments and pick in sintranx, batch drawing records.
4. Build our own GKS in C, level 0b first, then 1b, then 2C; then the FORTRAN binding, then PLANC.

**Decisions for the owner:**
- Is old ND software that draws Tektronix graphics worth a Tek window, even if ND GKS itself is never found?
- Should our own GKS copy ND's extras (circles, ellipses, splines) or only the ISO set?
- Which GKS level to aim for first: output only, or input too?
- Which languages: FORTRAN only (as ND did), or PLANC and C too?
