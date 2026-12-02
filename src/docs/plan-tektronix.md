# Plan: Tektronix 4010/4014 graphics in the terminal window

**Next:** parked (owner, 2026-12-02: the window call design comes first). Step 1 done; then step 2.

Owner decision 2026-12-02: the sintranx terminal window learns Tektronix graphics, ported to C
from RetroTerm (C#, MIT), which already has it (`src/RetroTerm.Core/Terminal/Graphics/` and
`Terminal/Emulators/Tektronix/` in the RetroTerm repository). Sources RetroTerm cites: the
Tektronix 4014 manual (Appendix F, tables F-2, F-5), DEC's VT330/VT340 Graphics Programming,
chapter "4010/4014 Mode", and its own study of an ND graphic terminal test program.

## Owner decisions (2026-12-02)

- Resolution as RetroTerm: the 5-byte 4014 form decoded, the two extra bits dropped, a
  1024x780 picture. RetroTerm's tests copy across unchanged.
- Character size codes accepted and ignored (grid stays 80x25); margins 1 and 2 only once
  graphics are on the page; beam and write-through left out until a real ND program uses them;
  hard copy (ESC ETB) skipped until sintranx has a printer. Each skipped code is counted.
- ND's graphics extras (7-byte crosshair reply, the plane hidden until shown, filled rectangles,
  circles - RetroTerm's NorskDataGraphicsModule) are ported NOW, with the plain Tektronix part.
- RetroTerm is the owner's own code: the port is GPL-2.0-only like the rest of sintranx, no MIT
  notice. RetroTerm's sample files may be copied into the test data.
- GKS: the owner wants native GKS support, possibly as a high-level API that does not go through
  Tektronix codes, for speed. Being analysed (src/docs/research/).

## What is ported

Alpha, graph, point plot and incremental modes; omitted unchanged coordinate bytes; line styles
(RetroTerm's own 16-bit masks, copied as they are); DEC writing modes (overlay, erase,
complement); bypass; page erase (ESC FF); GIN crosshair input (ESC SUB, 5-byte reply) and ESC
ENQ status; the text cursor moved to the last point when graph mode ends.

## Where it goes

- `console.c` `sx_console_write`: after the parity strip, an escape tracker and `tek_feed`
  before the text switch; both writers (programs and the shell) pass through here.
- A 1024x780 pixel plane, 1 byte a pixel, inside `SxConsole`, under the console lock; the UI
  thread copies it only when changed and draws it scaled under the text.
- ESC ENQ replies go into the key ring on the program thread; GIN replies replace the key the
  user presses while armed; the mouse moves the crosshair.
- Integer maths only, so rounding cannot differ from RetroTerm's (C# rounds halves to even).

## Steps (each small, with tests ported from RetroTerm's)

1. GIN encoder/decoder: `src/app/tek_gin.[ch]`, `src/tests/test_tek.c`.
2. Vector decoder: `src/app/tek_decode.[ch]` (all decoder tests).
3. The shared drawing core (owner, 2026-12-02): built in `src/draw/raster.[ch]` with lines (RetroTerm's
   walk, any 16-bit pattern and phase), polygons and text, clipped, 32-bit pixels. Left: circles,
   writing modes (erase, complement), a 1-byte plane or the plane in 32 bits. It is
   used by the Tektronix plane and later by the window call and GKS
   (`research/gks-in-the-window-call.md`); exact pixels in tests.
4. Plotter: `src/app/tek_plot.[ch]` (move/draw, point plot, incremental).
5. Console hook: escape tracker, ESC FF / CAN / ETB / ENQ, cursor after graph mode, snapshot.
6. GIN input: crosshair, the reply in place of a key.
7. Drawing in `main.c` `draw_terminal` (a texture per terminal).
8. Corpus tests: RetroTerm's gnuplot `.tek40xx` files, exact pixels.
9. The ND `ESC "` graphics module, 7-byte GIN reply, plane hidden until mode 17 (now, by owner decision).

Not ported: RetroTerm's polygon area test (a tolerance gate), its rendering tests judged by eye.
