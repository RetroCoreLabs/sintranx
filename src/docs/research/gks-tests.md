# Building and checking GKS test programs for sintranx

Research only, 2026-12-02. Nothing in any repository was changed. "Judgement" marks my own opinion.

## 0. The one fact that decides everything

**We have no copy of ND's GKS library, and no GKS manual text.**

- What we have: one product sheet, `NDInsight Installation/Product-Info/ND-210753-A1-EN.md`.
  It says GKS-2D-500 is "a set of FORTRAN subroutines" (line 39), ISO 7942, level 2B (lines 41-43),
  drivers for HP 7475 plotter, Tektronix 4014, Tektronix 4105 and the ND 103240 terminal (lines 74-78),
  needs "ND 210190 FORTRAN for ND-500" (line 142), manuals ND-GKS User Manual ND-65.019.1 and
  Reference Manual ND-65.020.1 (lines 148-149). It has one code sample, `SUBROUTINE DUCK`, calling
  `GPL` (polyline) and `GPLI` (lines 103-125). The OCR text is damaged (`DATA MTX2` vs `PTX2`,
  `GPLI` is not a standard FORTRAN-binding name) - do not trust it as source.
- It is an **ND-500 product only**; nothing found says ND sold GKS for the ND-100.
- Other hits in NDInsight: a Technovision workstation sheet with "128 Kbyte EPROM GKS firmware"
  (`Installation/Product-Info/ND-9752-A1-EN.md` line 73), and a board slot "RAM/ROM GKS"
  (`Reference-Manuals/ServiceManuals/ND-NDSH02-03-EN.md` line 20406). No manual files named
  65.019 / 65.020 or GKS exist under NDInsight (file-name search, verified).
- Disc images: `ndfs_scan.py the ND disc-image archive --name *GKS*` and `--user *GKS*` found **0 files**. Caveat:
  1511 images found, only 367 opened as NDFS; the other 1144 were not searched (unverified for GKS).
  Searches for `*GRAF*`, `*TEK*`, `*PLOT*` found only unrelated files (GRAFS on a 1981 floppy under
  `the disc-image archive, folder Frode/GRAFS Norsk versjon`, a game file).

So today **there is no oracle** for GKS: no real ND GKS to run in nd500x. Every "compare against the
real system" option below waits on finding the library (and the manuals).

## 1. Compilers and tools per target

Source for the state columns: `NDInsight Installation/Software/toolchain/README.md` lines 20-39.

| Target | Compiler | State (shell / lane 2) | Fit for GKS |
|---|---|---|---|
| ND-500 | FORTRAN-500 K02 (ND-210190) | runs / runs | The language the GKS product needs (product sheet line 142). |
| ND-500 | PLANC-500 G00 (ND-210310) | runs, byte-equal / runs | Could call FORTRAN routines; calling convention not checked by me (unverified). |
| ND-500 | ND C (NC-A06) | runs, byte-equal / runs | Same, unverified. |
| ND-500 | ND Linker B01 (ND-211224) | runs / runs | Links :NRF objects plus libraries into a :DOM. |
| ND-100 | FORTRAN-100 F02, FTN-2090I | runs, byte-equal / runs | No ND GKS for ND-100 known. |
| ND-100 | PLANC-100 F00 | runs, byte-equal / runs | Same. |
| host | nd-lang `planc` (src/driver) with be-nd500 / be-nd100 / be-c, `ndlink` | per `the nd-lang project notes` | nd-lang has **no FORTRAN compiler** (`src/` has fe, npl, mac, be-*, ndlink - verified by listing). |
| native | host C, linked against a host GKS (see 2) | - | Only target with a ready GKS. |

How to link ND GKS: unknown. The product sheet gives no library file name. Judgement: it would be one
or more NRF library files given to the ND Linker like the FORTRAN run library; this cannot be checked
without the files or the manual.

The sintranx window call (`~/repos/sintranx/src/win/wincall.h` lines 58-64) has only open/close window,
label, button, set text - **no line, point or fill**. Any GKS on sintranx needs drawing calls added first.

## 2. Existing GKS test material

| Material | What | Licence | Language | On ND FORTRAN? |
|---|---|---|---|---|
| ND GKS manual examples | ND-65.019/65.020 | ND copyright | FORTRAN 77 | Yes, if we find the manuals. **Not found.** |
| DUCK sample | product sheet lines 103-125 | ND | FORTRAN | Partial; OCR damaged. |
| NBS/NIST GKS validation | FIPS 120-1 requires validation of GKS bought by US agencies (https://nvlpubs.nist.gov/nistpubs/Legacy/FIPS/fipspub120-1.pdf). | US government work (judgement: likely public domain) | FORTRAN binding | **No download found.** NIST did publish a PHIGS test suite generated from a FORTRAN one (https://nvlpubs.nist.gov/nistpubs/Legacy/IR/nistir5238.pdf). GKS suite availability: unverified. |
| GMD/NCC GKS certification | European certification service | - | - | Nothing found online; unverified. |
| XGKS | Level 2C GKS for X11 with FORTRAN and C bindings (https://sourceforge.net/projects/xgks/) | "Other License", terms not read | C, FORTRAN binding | Library is C - no. Its FORTRAN test/demo programs, if any, could be compiled by FORTRAN-500 (unverified that they exist). |
| GR framework (gks inside GR, Forschungszentrum Juelich) | GKS in C with many output drivers | MIT from my own knowledge - **not verified this session** | C | Library no; useful as the native-side GKS and a picture reference. |
| NCAR Graphics GKS | GKS level 0A, FORTRAN (https://w3.pppl.gov/ngdoc/ng/gks/intro.html) | open source since 2000s (from memory, unverified) | FORTRAN | Judgement: the best candidate to *port* to ND FORTRAN if ND's own library is never found; size and FORTRAN 66/77 use unchecked. |

Rule reminder (global CLAUDE.md, "agreeing with another emulator is not verification"): another GKS
agreeing with ours proves nothing about ND GKS; it only catches regressions.

## 3. How to check output automatically

| Option | Proof strength | Needs | Judgement |
|---|---|---|---|
| Record the GKS call list (a trace in our GKS) | Shows the program called what we think; says nothing about what is drawn. | Our own GKS. | Good for the unit tests of the API layer; not proof of drawing. |
| GKS metafile (GKSM) / CGM written by the program | Byte file, easy to compare; byte-golden from real ND GKS if it has a metafile workstation (unknown - sheet does not list one). | Real ND GKS for golden. | Best golden if ND GKS writes one. |
| Tektronix 4014/4105 byte stream | ND GKS has a Tek 4014 driver (sheet line 76). Run real GKS in nd500x with the terminal output captured to a file: a pure byte golden, the same way compiler output is compared. | Real ND GKS + its terminal driver working in the shell or lane 2. | **Judgement: the strongest oracle**, and fits the nd-lang byte-for-byte method. |
| Render to image, compare pixels | Only exact pixel equality is allowed (no tolerance gates, global rule #0c). Golden must come from rendering the real ND Tek stream with a fixed renderer. | A Tek 4014 decoder. | Use as a second layer: decode the real Tek golden to an image, compare our sintranx window bitmap pixel-exact. |
| Real ND GKS in emulator as oracle | Same model as `tools/oracle/` in nd-lang. | Library files. | The goal; blocked on finding the files. |

## 4. First test programs (all FORTRAN-500 for the ND-500 target, plus the same in C for native)

Build on ND: FORTRAN-500 compile, ND Linker B01 link with the GKS library, run in nd500x `--monitor`
(shell) and on lane 2. Native: host C against our GKS. Proof as below.

1. **T1 open/close.** GOPKS, GOPWK (Tek 4014), GACWK, GDAWK, GCLWK, GCLKS. Proof: exact Tek bytes
   (clear-screen and mode codes) equal to the real run; error file empty.
2. **T2 one polyline.** T1 + GPL with 5 fixed points (a square). Proof: Tek bytes equal; decoded image equal pixel for pixel.
3. **T3 attributes and transformation.** GSWN/GSVP/GSELNT, two line types, GPM markers, GTX text.
   Proof: Tek bytes equal (catches the window-to-device maths and rounding of ND's REAL format).
4. **T4 fill area and segment.** GFA, GCRSG/GCLSG, then GSSGT move of the segment, redraw. Proof: bytes equal.
5. **T5 request locator.** GRQLC on the Tek workstation; the test feeds a fixed Tek GIN reply (cursor
   bytes) on the input. Proof: the returned X/Y and status printed by the program equal the real
   run's printout; the bytes sent to request the cursor equal.

## 5. Staged plan

1. **Find ND GKS.** Search the 1144 unopened images (other formats), the norskdata-software-archive,
   and ask collectors for ND-65.019/65.020 and the GKS-2D-500 floppies. Without them nothing is an oracle.
2. If found: install like other toolchain products (NDInsight toolchain.yaml + page), run T1 on lane 2,
   then in the nd500x shell; capture Tek output as golden files from the real run only.
3. Write a Tek 4014 byte decoder with unit tests (pixel-exact) - goldens = decoded real streams.
4. Add drawing calls to MON 175B; build our GKS (or the sintranx Tek window) and compare against goldens.
5. Native C programs reuse the same goldens via the Tek stream or image.

### Decisions for the owner (plain words)

- **If ND's GKS library cannot be found:** (a) stop GKS until it is found (recommended by me: without
  it there is nothing to prove against), (b) port an open-source FORTRAN GKS (NCAR) and accept that its
  output proves nothing about ND's, or (c) write our own GKS from the ISO standard, tests checked against
  the standard text only.
- **What counts as the answer in a test:** the exact bytes ND GKS sends to a Tektronix terminal
  (recommended, judgement), or a metafile, or a picture.
- **Should sintranx show GKS by pretending to be a Tektronix 4014 terminal window** (real ND programs
  then work unchanged), or by new drawing calls in MON 175B (needs our own GKS library)?
