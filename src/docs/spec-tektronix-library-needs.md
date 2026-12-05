# What sintranx needs from the Tektronix part of the RetroTermWeb C library (2026-12-05)

The owner's decisions:

- **Who builds it:** the ndterm session builds Tektronix 4010/4014 (TDV 2200 graphics board
  TD720) into the RetroTermWeb C library. sintranx builds nothing of it now.
- **What sintranx gives:** this file, the spec of what sintranx needs from that library so it
  works best here, including use inside the sintranx kernel ("probably").
- **Picture size:** keep 1024 x 780, with hardware-accelerated rescaling and resizing.
- **GKS:** to windows first (window call 175B), a Tektronix output later.

Background and sources: `analysis-graphics-tektronix-gks.md` in this folder.

## 1. Same shape as the rest of the library

- Plain C, no SDL, no threads, no files, no sockets. The caller owns every buffer, and the
  per-byte path allocates nothing.
- Same results every time: the same bytes in always give the same picture out. That lets
  sintranx tests, the C#-against-C comparison and MCP screenshots compare exactly.
- Fed through the same byte path as text: the bytes a program writes go into the terminal
  object as today, and GS, FS, RS, US, CAN and CR switch modes as the TD720 does. sintranx must
  not need to look at the bytes itself to find the graphics.

## 2. The picture comes out as a list of drawing steps, not pixels

This is the main need. It gives the hardware scaling the owner asked for, and it lets the
kernel keep the picture.

- Output: an ordered list of steps in Tektronix coordinates (1024 x 780, or 4096 x 3120 with
  the 4014's extra address bits):
  - a vector from one point to another;
  - a point;
  - a text run with its character size;
  - each with its line style and beam mode (normal, write-through, defocused);
  - an erase marker.
- Storage-tube rule: the list grows until `ESC FF`, which empties it. A write-through step is
  shown and then dropped from the list, as on the tube.
- A change counter that rises on every change, so a viewer redraws only when needed.
- `rt_tek_steps(term, first, out, cap)`, or similar: copies steps from index `first`, so a
  viewer can draw only what is new since its last frame.
- A size limit set by the caller. The behaviour when the list is full must be written down and
  tested: drop the oldest, or erase as the real terminal would. Never silently lose the newest
  steps.
- Text mode stays on the existing 80x25 cell grid. The doc must say how the two layers stack
  (the TD720 ROM decides; until it is read, say "not measured").

The sintranx window then draws the list with the GPU: SDL lines, points and text, scaled to
any window size with the 1024 x 780 aspect kept, and redrawn at any size from the same list.
No pixel buffer is needed for scaling.

## 3. Turning the list back into bytes

`rt_tek_encode(steps, count, out, cap)`: writes the Tektronix bytes that redraw a list.

This is why the picture belongs in the kernel (the owner's "probably"). The reason is who owns
the picture, not speed:

- **Many viewers, one picture:** a local window, an ssh user's ndterm and MCP all see the same
  picture.
- **A viewer that attaches later** (a new ndterm over ssh, a reopened window) is sent
  `rt_tek_encode` of the current list, and is then exactly where everyone else is.
- **Screenshots and MCP** read the list without a window (headless runs, tests).

So sintranx would run the library's decoder headless on the kernel side, once per SINTRAN
terminal, and each viewer only draws or forwards. The library must therefore work with no
window and no renderer at all.

## 4. Replies the terminal sends back

The same way the library already returns replies (an out buffer the caller sends back to the
program as typed input):

- `ESC ENQ` status, and the TDV's own 7-byte reply.
- The TD720 identify answer to `ESC " 17 h`, read from the ROM (routine 04F3): the text
  `TD720 FW067 V1.4 (C) Copyright Digital Engineering, Inc. 1984`, then the two end characters
  (RAM F0A7/F0A8, reset 0D and FF, each sent only if not FF; set by `ESC " a;b l`). NOTIS-BG
  refuses to draw without it (see the analysis).
- The ESC ENQ and crosshair replies are not read from the ROM yet (routines 07BA, 1EB1/1BF7).
  The retroterm-ibm session owns that Ghidra work.
- Crosshair input (GIN, `ESC SUB`): the library reports "crosshair is up". The host gives back
  the position in Tektronix coordinates plus the key pressed, and the library builds the reply
  bytes. sintranx maps the mouse to the crosshair.
- Every reply is written down with its source (4014 manual, TD720 ROM or document, C# code),
  and anything not measured is marked so.

## 5. Threads in sintranx (for the library author to know, not to build)

- The decoder runs on whichever thread feeds the terminal. In sintranx that is the thread
  where the program's output arrives.
- Viewers read steps from the render thread. The library needs no lock of its own. A
  copy-steps call plus the change counter is enough: sintranx holds its own lock around the
  terminal object.

## 6. Tests sintranx would like to be able to rely on

- The C# RetroTerm decides; C must give the same step list for the same bytes. The comparison
  tests already exist for text.
- A round trip: `encode(steps)` fed back into a fresh terminal gives the same steps.
- Byte captures from a real program. NOTIS-BG C04 run on real SINTRAN in nd100x (lane 2) is the
  first candidate.
- The full-list case and the write-through case each have a test.

## 7. Not needed from the library

- No GKS. GKS for native programs is sintranx's own, through 175B, drawn straight into windows.
- No colour (Tektronix 4105) until a real program needs it.
- No plotter or CGM output.
