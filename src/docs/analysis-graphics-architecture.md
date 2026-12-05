# Graphics architecture: kernel, UI threads, viewers (analysis, 2026-12-05)

## Decided by the owner, 2026-12-05

1. **The picture:** kept centrally as the drawing commands. The local desktop, a later remote
   ndterm and MCP each replay them (option E).
2. **One store, two kinds:** terminal Tektronix steps and 175B records live in one shared store
   with change counters and replay, each kept as it arrived. Tek stays byte-exact for late
   viewers.
3. **Turning commands into pixels:** stays on the desktop thread, with the per-frame cap, until
   measurements say otherwise.
4. **Fix and measure, after the current XMSG step:**
   - a drawing batch wakes the desktop loop;
   - only the changed part of a picture is uploaded;
   - the six measurements in section 6 are run.

No API (GPGS, GKS or other) is chosen yet. That comes after this architecture.

The owner's questions:

1. Could drawing be native kernel code with one UI thread (one shared by all programs, or one
   in the kernel)? How do other systems do it?
2. Should the Tektronix library (built by the ndterm session) also be used inside the kernel,
   for faster graphics for .snx programs or new MON calls?
3. Agree the architecture before any API (GPGS, GKS or anything else).

Related: `analysis-graphics-tektronix-gks.md`, `spec-tektronix-library-needs.md`,
`analysis-gpgs-f.md`.

Part 1 is read from the code. Part 2 is from general knowledge, with the source to check
named, and was not checked this session. Nothing here is measured.

## 1. How drawing reaches the screen today (from the code)

### Threads

- **Desktop thread** (`main()` in `src/app/main.c`): the only thread that touches SDL rendering.
  - Its loop: wait for an event with a 100 ms timeout → run the UI request queue → sync the
    windows → `draw` → `SDL_RenderPresent`.
  - Other threads ask it for things with `ui_send` (a list under a lock, plus an SDL event to
    wake it).
- **Kernel thread** (`src/kernel/kernel.c`): runs requests one at a time. Every ndmonlib call
  goes through `sx_kernel_call`.
- **Program threads** (`src/run/run.c`): one per terminal or session, running nd100x or nd500x.

### A 175B call

1. The program's MON 175B is carried out on the kernel thread while the program waits.
2. `carry_out` (`src/run/mon175.c`) refuses a program on a terminal line, then calls
   `sx_win_call` (`src/win/wincall.c`).
3. `sx_win_call` copies the request and its drawing batch out of guest memory (at most 64 KB
   per batch) and runs it under the window-service lock.
4. The batch is **kept as it was sent**, in that drawing area's `SxDrawing` (at most 1 MiB per
   area). Coordinates become pixels only when the drawing is played.
5. Waiting for an event parks the **program's** thread, not the kernel thread.

### Where the picture lives

- All drawing state is in **one window service** (`SxWinService`): windows, elements, drawing
  areas and the per-program event queues, guarded by one lock.
- **Pixels are made on the desktop thread, in software.**
  - `update_pictures` copies out the records not yet played and plays them with the raster code
    into a pixel buffer, at most 8,000,000 units of work per frame.
  - Then **the whole buffer is uploaded** to the GPU (`SDL_UpdateTexture` of the full texture)
    on every change.
  - Terminals work the same way.

### Gaps found in the code

- **Nothing wakes the desktop loop when a batch arrives.** There is no wake call in
  wincall.c, so a new drawing waits for the next input event or the 100 ms timeout. Read from
  the code, not measured.
- **Remote viewers:** ssh carries only the 80x25 terminal lines, and 175B is refused on a line.
  No remote viewer can see a 175B window today.
- **MCP:** screenshots read pixels from the desktop renderer, not the drawing records.

### Summary

sintranx already works like X11 crossed with Display PostScript. A central service owns all
drawing state, programs send command batches, and the service keeps the commands and makes
pixels itself.

## 2. How other systems do it (not checked this session; source named for each)

| System | Who owns drawing state | Threads | What crosses | Gain / cost |
|---|---|---|---|---|
| X11 | The server: screen, window tree, contexts | Classic Xorg: one loop for all clients | Commands over a socket | Works over a network; one hung request stalls everyone. Source: X protocol spec; Gettys & Scheifler 1986. |
| Wayland | Each client owns its buffers; the compositor owns their stacking | The client draws on its own threads; the compositor has one loop | Pixels (shared buffers) | A hung client cannot stall the compositor; no remote drawing. Source: the Wayland protocol book. |
| Windows | win32k in the kernel (windows, queues, GDI); DWM composites since Vista | One message queue per UI thread | GDI commands into the kernel; since Vista a surface per window | Fast, but a fault in kernel drawing code took the machine down; composition moved out for robustness. Source: Microsoft Learn; *Windows Internals*. |
| macOS | WindowServer composites; each app owns its backing store and layer tree | The app's main thread run loop; a separate render server | Pixels plus a layer tree | Smooth animation even with a busy app. Source: Apple Core Animation guide. |
| BeOS / Haiku | app_server | A thread per window, in both the app and the server | Commands over ports | Very responsive; many threads and hard locking. Source: Haiku app_server docs; Be Book. |
| Plan 9 | devdraw in the kernel; rio gives each window its own /dev/draw | One process per client | Commands written to a file | Network-transparent, small. Source: Pike, "8½". |
| Android | The app's display list; SurfaceFlinger composites | UI thread records; RenderThread plays on the GPU | Commands inside the app, buffers to the system | A slow UI thread does not stop playback. Source: source.android.com graphics architecture. |
| Classic Mac / Win16 | Shared globals | One event loop for the whole machine | Direct calls | Simple; one stuck program freezes everything. |
| VNC / RDP / NeWS | VNC: pixel rectangles; RDP: commands, later pixels; NeWS: programs | A server encoder plus a client | Pixels, commands or code | Commands use little bandwidth; pixels work for anything. Source: RFC 6143; MS-RDP specs; *The NeWS Book*. |

Patterns:

- Window systems in the kernel went there for speed, then moved composition out for
  robustness.
- Every modern system splits the work in two: a kept description (display lists or layer
  trees) and per-window pixels composited together.
- Robustness comes from one queue or thread per client.
- Command-based remote drawing uses less data, but only for content drawn as commands.

## 3. Options for sintranx

Programs are emulated CPUs on host threads and cannot reach host memory, so "robust" here
means three things:

- a program must not stall the shared threads;
- a program must not exhaust shared limits;
- a fault in sintranx's own drawing code must stay contained.

sintranx is one process, so no thread layout fully protects against a crash in the drawing
code; fuzz tests and caps do.

**A. Keep what exists.**
- No cost.
- One heavy picture slows the desktop thread (capped per frame); everyone shares one lock.
- No remote viewing; MCP gets pixels only.

**B. One shared kernel UI thread owning all drawing state.**
- Mostly exists already: the state is central and the kernel thread runs the window calls.
- A separate UI thread only adds a crossing, unless the pixel work moves there too.
- One program's heavy drawing then delays everyone (the classic Xorg weakness).

**C. A playback thread per window (Haiku-like), with the desktop thread only compositing.**
- Best for CPU robustness: one heavy picture delays only its own window.
- Costs a thread per window, buffer hand-off between threads, and harder locking.
- `picture.c` already copies its records out, so it could move fairly cleanly.

**D. Client-side drawing (Wayland-like): each program draws its own buffer.**
- For ND programs this means drawing in the emulated CPU (very slow), or in effect C.
- It loses the records, so remote viewers and MCP get pixels only. That is the opposite of the
  Tektronix spec.
- At most a later extra: "a pixel area the program fills".

**E. A mix (recommended): records kept per window on the kernel side, with any number of
players.**
- The records in the window service stay the single truth.
- Each viewer replays them its own way:
  - the local desktop (software raster today, or GPU calls later);
  - a remote ndterm or ndtermx (later);
  - MCP and headless tests, reading records with no window.
- Costs one viewer interface ("subscribe, copy records from offset N", the same as
  `picture_new` today).
- It fits the current code best.

## 4. The Tektronix library in the kernel (question 2)

- **One store, two record kinds.** The 175B records and the Tek step list overlap a lot (move,
  line, polyline, text, styles, clear). Tek adds the storage-tube rules: write-through steps
  are dropped, and `ESC FF` empties the list.
- Share the store type and the players: records, serial number, change counter, copy from
  offset N, cap. But keep the two record languages:
  - Tek steps stay what the terminal received, so a late viewer can be sent them byte-exact;
  - 175B records stay what the program sent.
- This keeps the earlier rule: never turn one into the other inside sintranx.
- **Speed: no gain by itself.**
  - A 175B batch is already one crossing for up to 64 KB of records.
  - Decoding Tek in the kernel changes *where* decoding happens, not the number of crossings.
  - The gain is many viewers and late joiners, not speed.
- **The likely costs, in order (expected, not measured):**
  1. the software raster on the desktop thread;
  2. the full-texture upload on every change;
  3. the missing wake-up (up to 100 ms delay);
  4. the crossings, which matter only for one-byte-per-call output.

## 5. Recommendation

- **E, on what exists:** the kernel-side window service, plus a Tek store per terminal later,
  owns all drawing as kept records with change counters.
- Programs hand over records: 175B batches, or terminal bytes decoded into Tek steps.
- Every viewer copies records from its last offset and plays them.
- The desktop thread stays the only SDL owner and composites per-window textures. SDL's
  renderer is meant for one thread anyway.
- Add C (a playback thread per window) only if measurements show the raster hurts the desktop.
- Fix the missing wake-up whatever is chosen: a batch should wake the desktop loop.

## 6. What to measure first

1. The cost of one MON call across the kernel thread. Also 10,000 vectors sent one byte per
   call against one string per call.
2. 175B throughput with 64 KB batches: time on the kernel thread against time the program
   waits.
3. The desktop thread per frame: raster play, texture upload and present, at three picture
   sizes, with a drawing that changes every frame.
4. The delay from batch to screen (shows the 100 ms effect).
5. A full-texture upload against an upload of only the changed rectangle.
6. Lock waiting on the desktop thread while a program sends batches non-stop.

Results 3 to 5 decide whether option C or GPU playback is worth building. Results 1 and 2 decide
whether a new MON call is worth building.

## 7. Not read for this analysis

`graphics-library.md`, `research/gks-in-the-window-call.md`, `analysis-gpgs-f.md`,
`src/draw/raster.c`, `src/desktop/wm.c` and the 175B YAML. Nothing above relies on them.
