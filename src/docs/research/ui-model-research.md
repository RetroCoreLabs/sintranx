# MON 175B window call: what to model it on

Research only. Read: sintranx `src/win/wincall.h`, `src/docs/plan-native-apps.md`, NDInsight
`Developer/MON/calls/175B_UserDef5.yaml`, NDInsight searches for ND graphics.

**About sources.** No web page was fetched in this session. What I say about X11, Win32, GEM and
the rest is from my own knowledge, marked "(own knowledge)". Where to read the real spec is given
as a link, but I have not opened those links today. Everything under "Recommended" is my own
judgement.

---

## 0. What ND itself had (checked in NDInsight)

- **GPM is not graphics.** NDInsight `Installation/Software/ND-GPM/README.md` and the Documentation
  Catalogue call it "a general purpose macrogenerator". Drop it.
- **VTM (Virtual Terminal Manager)**: ND's text-screen library (cursor, rectangles, keys). ND never
  published a manual; NDInsight `Developer/Languages/Application/VTM-API-REFERENCE.md` rebuilt it
  from vendor source and measured it. Coordinates are (line, position), row first (MEASURED there).
- **Tektronix 4010/4014**: the ND 103200 / ND 110001 terminals had a graphic option "turned into a
  Tektronix 4010/4014 compatible graphic terminal" (NDInsight Documentation Catalogue text). Tektronix
  4105 is named as a terminal type in VTM tables.
- **GKS**: ND sold a GKS product (NDInsight `Installation/Product-Info/ND-210753-A1-EN.md`, "GKS is an
  ANSI and ISO standard"). GKS gives a "workstation" model: open workstation, draw primitives with
  attributes, input in request / sample / event modes.
- **CTI Colour Terminal Interface** (ND 106850, ND 685): "a semigraphic display system for colour
  presentation of alphanumeric text and graphic symbols" (Documentation Catalogue). Contents not read.
- **NOTIS**: only seen as "NOTIS terminal" in a print-setup line. No windowing API found. Not verified
  further.

So: ND had no window system. The nearest ND thing in spirit is GKS (a device-neutral drawing and
input model) and VTM (a call library for screens). Both are worth borrowing words from, not shape.

---

## 1. Comparison table

Constraints: **Small** = fixed small records, works for a 16-bit program with little memory.
**No callbacks** = the program is never called by the system. **Untrusted** = every input is easy to
check. **Messages** = calls could travel as XMSG letters. **Grows** = extends without breaking.

| Model | Small | No callbacks | Untrusted | Messages | Grows | Note (own knowledge) |
|---|---|---|---|---|---|---|
| X11 protocol | partly (variable requests) | yes | yes, server checks all | **yes, built for wire** | **yes: extensions, version in setup** | Client-chosen resource IDs, events are fixed 32 bytes. Spec: https://www.x.org/releases/current/doc/xproto/x11protocol.html |
| Wayland | no (shared memory buffers, fds) | yes | yes | local only, needs fds | yes, versioned interfaces | Client draws everything itself into buffers. Too heavy for ND-100. https://wayland.freedesktop.org/docs/html/ |
| Win16/Win32 | yes (MSG is small) | **no: WndProc callback** | weak (pointers in params) | no | so-so | GetMessage loop is good; window classes and callbacks are not. |
| Classic Mac Toolbox | yes | mostly (event loop) | weak (pointers, handles into app memory) | no | poor | WaitNextEvent loop and FindWindow hit test are good ideas. |
| **GEM AES** | **yes, built for 68000 with small RAM** | **yes: evnt_multi loop** | medium (object trees in app memory) | no | poor | Object tree with numbered objects, one wait for many event kinds, timer in the same wait. |
| Amiga Intuition/GadTools | yes | yes (IDCMP message port) | weak (shared structs) | **message port idea fits** | BOOPSI tags grow well | Events arrive as messages on a port, which the program replies to. Tag lists (id, value) extend without breaking. |
| Plan 9 rio/draw | yes | yes | yes | **yes, file/message protocol** | medium | draw device takes small binary messages; good proof that a byte protocol is enough. |
| Turbo Vision | yes | no (virtual methods) | n/a (in-process) | no | n/a | Good widget set for text screens; wrong shape for a system call. |
| Retained widgets (server keeps them) | **yes, program sends little** | yes | yes | **yes** | yes | What wincall.h already does. |
| Immediate mode (Dear ImGui) | **no: rebuild UI every frame** | yes | yes | no, far too chatty | yes | A frame of calls per redraw is too many MON calls for an emulated ND-100. |
| ReGIS / Tektronix / Sixel | yes, text streams | yes | yes (parser) | yes | poor | Drawing only, no widgets or events model worth copying. Tektronix is ND's own. |
| NeWS / Display PostScript | no (program runs in server) | yes | **no: runs guest code** | yes | yes | Running untrusted code in the server is the opposite of what we want. |
| GKS (ND sold it) | yes | yes | yes | yes | so-so | Workstation + primitives + three input modes. Good for the canvas layer. |

---

## 2. Recommended model (own judgement)

**"Small X11, with GEM's event loop and Amiga's tag idea." Retained elements kept by sintranx; the
program only sends requests and takes events.**

Borrow:

1. **From X11: the protocol shape.** Every call is a request record with a header; every event is
   a fixed-size record; a server that checks everything; a version handshake at the start; named
   optional extensions. This is what makes the XMSG step later a copy, not a redesign: a request
   record IS the message body. Do **not** borrow client-chosen IDs (the server should hand out
   handles; it is easier to check) or X11's "client draws everything" (Expose redraw burden on a
   slow emulated program).
2. **From GEM AES: the event wait.** One call that waits for "any of these kinds, or a timeout",
   like `evnt_multi`. The timer lives in the wait, no extra thread or callback. Numbered objects in
   a tree, owned by a window.
3. **From Win32/Mac: the plain loop.** `WAIT-EVENT` then act, no dispatch by the system. No window
   classes, no callbacks.
4. **From Amiga BOOPSI / GadTools: attributes by number.** Set and get a property of an element as
   (attribute code, value) instead of a new function per property. One `SET-ATTR` / `GET-ATTR` pair
   covers text, enabled, checked, value, colour, position, size, and new attributes are added without
   new function codes.
5. **From GKS (ND's own): the canvas.** A canvas element takes a small list of drawing primitives
   (line, rectangle, text, fill) with attributes. Coordinates in pixels of the element.
6. **Keep retained mode.** sintranx draws and redraws; the program never gets a "please repaint"
   event for normal elements. Only a canvas may ask to be filled again, and even that can be kept
   (sintranx keeps the canvas picture).

Why: retained elements plus small fixed requests mean an ND-100 program sends a handful of MON
calls to build a window, then sits in one wait. Everything the guest sends is a fixed-size record
with numbers, so checking it is simple. The same record goes over XMSG later.

---

## 3. Versioning and extension rules (own judgement)

**R1. Every record starts with a header.**

```
word 0  function   (16 bits)
word 1  size       record size in bytes, as the caller built it
word 2  version    the interface version the caller was built for
word 3  status     out
```

The service reads only `min(size, what it knows)` bytes and writes back only up to the caller's size.
A newer field past the caller's size is taken as zero. This is how Win32 `cbSize` and X11 request
length work (own knowledge). An older program keeps working; a newer program on an older sintranx
gets a clear status if it needs a function that is missing.

**R2. Function 0 is `QUERY`.** It answers: interface version (major, minor), the highest function
code known, a bit set of feature groups present (windows, elements, canvas, images, clipboard,
remote...), and the limits (windows, elements, text length, queue length). Programs ask, never guess.

**R3. Function codes are in fixed ranges per area.** 16-bit codes, octal-friendly blocks of 64:

| Range (octal) | Area |
|---|---|
| 0-77 | service: query, version, hello/goodbye, limits |
| 100-177 | windows: open, close, title, move, size, show/hide, raise, state |
| 200-277 | elements: create (kind in a field), destroy, set/get attribute, parent, layout |
| 300-377 | events: wait, poll, mask, timers, focus |
| 400-477 | drawing on a canvas: begin, primitives, end, clear |
| 500-577 | fonts, colours, themes, metrics (text width) |
| 600-677 | images and bitmaps |
| 700-777 | clipboard, drag and drop |
| 1000-1077 | dialogs (message box, file chooser, ask text) |
| 1100-1177 | menus |
| 1200-1377 | remote windows / XMSG bridge |
| 70000-77777 | private / experimental; never in a released program |

**R4. Element kinds, attributes and event kinds are numbered tables too**, each with "0 = none",
reserved blocks, and no number ever reused.

**R5. Unknown things fail loudly and the same way each time.** Unknown function -> `BAD-FUNCTION`.
Unknown element kind or attribute -> `BAD-ARGUMENT` naming which (an extra out word "which field").
Unknown flag bits set -> refused, not ignored (so a flag can later get meaning safely). Reserved
fields must be zero; non-zero is refused. Unknown **event** kinds coming to an old program: the
program asked only for the kinds in its mask, so it never sees new ones.

**R6. Never change the meaning of a number.** A changed behaviour gets a new code. A field may be
added only at the end of a record.

**R7. Deprecation:** a code is marked deprecated in the YAML and QUERY's table; it keeps working at
least one major version; then it answers `BAD-FUNCTION`. Never reused.

**R8. Major version** only for a break; minor for additions. A program states the minimum it needs
with `HELLO`; refused by name if too new.

**R9. One description of the truth.** The record layouts, codes and limits live in one table
(header plus the NDInsight YAML), and the YAML is updated in the same commit, as the plan already says.

---

## 4. Object model (own judgement)

- **Handles**: 16-bit numbers handed out by sintranx, per program, with a generation count inside
  (already done). Never pointers. 16 bits is right for ND-100; see section 7 for the split.
- **Window**: a top-level frame owned by one program. Attributes: title, size, position hint,
  resizable, visible, minimum size, close behaviour.
- **Element**: kind + parent + attributes. **Elements nest.** A window holds one root container;
  containers (panel, row, column, grid, tabs, scroll area) hold elements. Nesting is needed for
  layout, tabs and scrolling, and adding it later would break every program that assumed flat
  windows. Stage 1 can keep fixed x,y placement inside the root, but the `parent` field must exist
  from day one.
- **Layout**: two ways, both on attributes: fixed (x, y, w, h) and flowing (a container lays out
  its children in a row/column/grid with gaps, alignment and "stretch" weights). Sizes in pixels of
  a base font unit, so a theme change does not break layouts (own judgement; dialog units in Win32 do
  this).
- **Retained elements versus canvas**: both. Elements are kept and drawn by sintranx. A **canvas
  element** keeps a list of drawing primitives sent by the program (GKS-like); sintranx redraws it
  from that list, so no repaint event is needed. Large pictures (images) come later through a
  bitmap object.
- **Text**: one character set agreed now. ND-100 programs use 8-bit ND/ISO bytes; native programs
  may want UTF-8. Recommend: text fields are UTF-8, and ND-100 libraries send plain 7-bit ASCII,
  which is the same bytes. Long text (over one record) goes in pieces with an offset ("append text").
- **Fonts**: a few named roles, not font files: normal, bold, fixed-width, title, small. Programs
  pick a role; the theme maps roles to real fonts. A call asks the width of a string in a role.
- **Colours and themes**: elements take **roles** (text, background, accent, warning...), not RGB.
  The theme record (already planned in step 3) maps roles to colours. A canvas may use RGB directly,
  as drawing is the program's picture.

---

## 5. Event model (own judgement)

- **One fixed event record**, the same size for every kind (X11 does 32 bytes; own knowledge).
  Suggested 16 words: kind, window, element, time (ms, low+high), x, y, buttons/modifier keys,
  key code, character, value (low+high), detail, lost count, reserved. Fits ND-100 easily.
- **Kinds** (each a number, reserved in blocks): mouse down, up, move, wheel, enter, leave; key
  down, key up, character typed; focus in, focus out; window resized, moved, close asked, shown,
  hidden; element activated (button click, Enter in a field), element value changed (checkbox,
  slider, list selection, text edited); timer; clipboard/drop arrived; remote link lost.
- **Mask**: a program says which kinds it wants (per window, or per element for mouse moves).
  Default mask: activated, value changed, close asked, keys. Mouse moves are off unless asked.
- **Merging**: consecutive mouse moves for the same window replace the last unread move (X11
  "motion hint" and most toolkits do this; own knowledge). Resize events merge the same way. Value
  changes for one element merge (only the newest value counts). Clicks, keys and close are never
  merged.
- **Queue**: one per program (as now), fixed length, `lost` count when full. Merging keeps it from
  filling with moves.
- **Wait**: `WAIT-EVENT` with a timeout (0 = poll, -1 = forever) and an event mask, like GEM
  `evnt_multi`. Timers: `SET-TIMER` (id, interval, repeat) puts timer events in the same queue.
- **Focus**: sintranx owns focus. Keys go to the focused element of the active window; Tab moves
  focus in element order. Text fields handle editing inside sintranx (so an ND-100 program does not
  get one event per key just to show typing) and report "value changed" / "activated".
- **No repaint events** for retained elements.

---

## 6. Staged roadmap (own judgement)

| Stage | Adds | Needs from the interface (decide now) |
|---|---|---|
| 1 (now + small) | QUERY/HELLO, record header, open/close window, label, button, set text, wait with timeout and mask, close event | header with size and version; function ranges; `parent` field; fixed event record; mask field |
| 2 | Generic `CREATE-ELEMENT` (kind field) and `SET-ATTR`/`GET-ATTR`; checkbox, text field, list, text panel; key and focus events; timers | attribute numbers table; value in event; long text in pieces |
| 3 | Containers and layout (row, column, grid, scroll, tabs); resize events; themes and font roles | nesting existed since stage 1; sizes in base units |
| 4 | Menus (window menu bar, pop-up menu), standard dialogs (message box, ask text, file chooser using the file browser) | menu items as elements with ids; dialog result as an event, never a blocking callback |
| 5 | Canvas with drawing primitives; mouse move/drag on canvas | drawing records with a count; batch of primitives in one call |
| 6 | Images / bitmaps (upload in pieces), icons | piece-wise transfer with offset; size limits in QUERY |
| 7 | Clipboard (text first), drag and drop of SINTRAN file names | owner-checked transfer; rights checks as in the plan |
| 8 | Remote windows over XMSG | records are self-contained (no pointers, explicit sizes, fixed byte order); handles are per link; every request checked as a local one |

The one rule that keeps stage 8 easy: **no field may ever point into the caller's memory except
the one record itself** (and, for bulk text/image, one buffer address + length that is checked and
copied). On the wire that becomes "record + payload".

---

## 7. Changes to wincall.h needed now (own judgement)

1. **Add the header** (function, size, version, status) at the start of `SxWinCall`. Today `status`
   is at the end and there is no size or version.
2. **Add function 0 `QUERY`** (version, highest code, feature bits, limits) and `HELLO` (program states
   minimum version). Move codes 1-6 into the ranges of section 3 now, while nothing depends on them.
3. **Fix the byte order and the record layout in words.** The record is copied from ND memory: say it
   is 16-bit big-endian words (ND order), and that `text` is packed two bytes per word, high byte
   first. A C struct with `char text[80]` relies on the host compiler's layout; define the wire layout
   by word offsets and convert, do not `memcpy` the struct. (Own judgement; I have not checked how
   the copy-in will be written, it is "not built yet" per the header comment.)
4. **Make the text not part of every record.** 80 bytes in every call, including WAIT-EVENT, is heavy
   for ND-100 memory and caps titles at 79. Better: text as a (buffer address, length) pair, copied
   and checked, with the 80-byte inline form kept only if the owner wants one-record simplicity.
5. **Add `parent`** (element or window) to element creation, even if only the window is allowed now.
6. **Generic element create**: one `CREATE-ELEMENT` with a `kind` field instead of `ADD-LABEL`,
   `ADD-BUTTON`, ... so a new kind needs no new function code. Add `SET-ATTR`/`GET-ATTR`.
7. **Handle width.** 16 bits is right for ND-100. Today the generation count shares those 16 bits with
   the index (512 objects = 9 bits, leaves 7 bits generation = 128 reuses before a stale handle can
   match again; own arithmetic, I have not read wincall.c to see the actual split). Write the split
   down in the header. Keep handle 0 = none. Handles are per program, so the limit is per program.
8. **Grow the event record** to a fixed 16 words with time, buttons/modifiers, key code, character,
   value; add the kinds list in reserved blocks. Rename `lost` to a count, not a 0/1.
9. **WAIT-EVENT gets a timeout and a mask** instead of only the POLL flag.
10. **Refuse unknown flag bits and non-zero reserved fields.**
11. **Name the coordinate rule.** Pixels, (x, y), origin top-left of the content. ND's VTM is
    (line, position) row-first (NDInsight, MEASURED); say plainly that 175B is x first, so nobody
    copies VTM habits.
12. **Update the NDInsight YAML** in the same commit (its usage text already lists mouse move, keys and
    resize, which wincall.h does not have yet).

---

## 8. Open decisions for the owner

1. **Text in the record, or text by address.** In the record: one copy, simple, but every call is
   about 100 bytes and titles stop at 79 bytes. By address: small calls and long texts, but every
   call that carries text checks one more address range in the program's memory.
2. **Who draws text-field typing.** sintranx edits the text inside the field and tells the program
   only when it changed or Enter was pressed (fast for ND-100, less control); or every key goes to the
   program and it updates the field (full control, many MON calls per key).
3. **Elements nest from day one, or flat windows now.** Nesting now: the parent field and container
   kinds exist before any program depends on flat windows; a little more work in stage 1. Flat now:
   quicker start, but a break later.
4. **Byte order of the record.** ND word order (big-endian) for every caller, native included, so the
   XMSG form is the same bytes; or host order for native programs and conversion only for emulated
   ones (faster native calls, two layouts to keep right).
5. **Colours by role only, or raw colours allowed on elements.** Roles only: every program follows the
   theme and the style guide; programs cannot pick their own look. Raw colours allowed: programs can
   look different, themes cannot fix them.
6. **Remote windows: same handles or a separate set per link.** Separate: a remote machine can never
   touch a local program's windows, and each link is freed as one unit when it drops; slightly more
   bookkeeping.
