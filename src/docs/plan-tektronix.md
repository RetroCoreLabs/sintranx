# Plan: Tektronix 4010/4014 graphics in the terminal window

**Next:** step 1, the GIN reply encoder and its tests.

Owner decision 2026-12-02: the sintranx terminal window learns Tektronix graphics, ported to C
from RetroTerm (C#, MIT), which already has it (`src/RetroTerm.Core/Terminal/Graphics/` and
`Terminal/Emulators/Tektronix/` in the RetroTerm repository). Sources RetroTerm cites: the
Tektronix 4014 manual (Appendix F, tables F-2, F-5), DEC's VT330/VT340 Graphics Programming,
chapter "4010/4014 Mode", and its own study of an ND graphic terminal test program.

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
3. Pixel plane: `src/app/tek_plane.[ch]` (lines, patterns with phase, writing modes, clipping; exact pixels).
4. Plotter: `src/app/tek_plot.[ch]` (move/draw, point plot, incremental).
5. Console hook: escape tracker, ESC FF / CAN / ETB / ENQ, cursor after graph mode, snapshot.
6. GIN input: crosshair, the reply in place of a key.
7. Drawing in `main.c` `draw_terminal` (a texture per terminal).
8. Corpus tests: RetroTerm's gnuplot `.tek40xx` files, exact pixels.
9. Later: 12-bit addressing, the ND `ESC "` graphics module (with the TDV 2200 work).

Not ported: RetroTerm's polygon area test (a tolerance gate), its rendering tests judged by eye.
