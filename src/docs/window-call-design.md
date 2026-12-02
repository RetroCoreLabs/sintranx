# MON 175B, the window call - design (W1)

**Status: confirmed by the owner (2026-12-02). Nothing here is built yet;** the code in `src/win/wincall`
is a first version from before these decisions and is rebuilt to this design in W2
(`plan-native-apps.md`). Sources: the "Decided" rows of `plan-native-apps.md`, and
`research/ui-model-research.md`, `ui-model-research-2.md`, `gks-in-the-window-call.md`,
`floats/README.md`. Where this document chooses something those do not settle, it says so; the
owner's answers to those are in section 16.

The call's description for other projects is NDInsight `Developer/MON/calls/175B_UserDef5.yaml`;
it is updated in the same piece of work as every change here.

## 1. What the call is

- **One monitor call, MON 175B** (UserDef5: free in SINTRAN III K, L and M), **not an ND call.**
- One **request block** in the program's memory carries every function. A **function code** in
  it says which job.
- The same call and the same bytes for **ND-100, ND-500 and native** programs.
- sintranx keeps everything: windows, elements, drawings, segments. A program never repaints
  and nothing ever calls back into a program. It only makes calls and waits for events.
- Model: fixed request and event messages as in X11; one wait for every kind of event, timers
  included, as in GEM; numbered element properties as in Amiga BOOPSI; a GKS-shaped drawing
  part (`research/ui-model-research.md` section 2).

## 2. How a program makes the call

| Program | How it names its request block | Address unit |
|---|---|---|
| ND-100 | register A holds the block's address **(decided; written into the YAML `calling:` block in W4)** | word address |
| ND-500 | `CALLG` to segment 31 offset 175B, argument 1 = the block address **(decided)** | byte address |
| native | `sx_mon175(block)` from the SDK; the same bytes | host pointer, never stored |

**ND-100 background programs use the call too** (owner, 2026-12-02): a program started from a
terminal, not only RT programs, may open windows and wait for events. In sintranx the call is
answered by sintranx through ndmonlib's ND-100 host hook (`mon_nd100_set_host_call`, ndmonlib
e8c55be), so the background program is not stopped. Measured on lane 2 (nd-lang
`docs/measurements/mon-175b-2026-12-02.md`): the real SINTRAN III ends a background program
that calls 175B with "ILLEGAL MONITOR CALL"; inside a booted SINTRAN (W9) the patch must
therefore cover background programs, not only RT programs.

**ND-500 programs use the call the same way** (owner, 2026-12-02), every program started from a
terminal included. In sintranx 175B is registered with ndmonlib's `mon_register` (confirmed by
nd-lang to replace the stub when the status is VALIDATED). Measured on lane 2: the real SINTRAN
gives an ND-500 program that calls 175B directly with CALLG the error return, code 1013B, and
the program goes on; the MONITOR_CALL route was not tried. Inside a booted SINTRAN (W9) the
call must therefore reach sintranx from ND-500 programs too.

The call copies the block in, checks it, does the job, and copies the outputs back into the
same block. The return: the status word in the block, and on the ND-100 also in A
**(decided)**. sintranx never keeps a pointer into a program's memory after a call.

## 3. Byte order and layout

- Every field is defined by its **byte offset** in the block, never by a C structure.
- **ND order:** a 16-bit word is high byte first. A 32-bit value is two words, high word first;
  that is the ND-100's own double word, and the ND-500's byte order.
- 16-bit fields sit at even offsets; 32-bit fields at offsets divisible by 4.
- Signed values are two's complement.
- **Addresses:** an address field is 32 bits. From an ND-100 program it is a word address (the
  high word 0); from an ND-500 program it is a byte address. A **length is always in bytes**.
- Native programs fill the same bytes through the graphics library (section 12).

## 4. The request block header (16 bytes, every function)

| Offset | Size | Field | In/out | Meaning |
|---|---|---|---|---|
| 0 | 2 | function | in | the function code (section 5) |
| 2 | 2 | version | in | the layout version the program was built for; 1 = this design |
| 4 | 4 | size | in | bytes in the whole block, header included |
| 8 | 2 | status | out | 0, or a negative error (section 11) |
| 10 | 2 | flags | in | per function; unknown bits refused |
| 12 | 2 | detail | out | on an error: the byte offset of the field at fault, else 0 |
| 14 | 2 | reserved | - | must be 0 |

The function's own fields follow at offset 16. `size` lets a newer program send a longer block
to an older sintranx (refused by name if the extra fields matter) and an older program a
shorter one (missing fields are taken as 0).

## 5. Function codes, by area (octal)

| Block | Area | First functions |
|---|---|---|
| 0-77 | general | 0 QUERY, 1 HELLO |
| 100-177 | windows | 100 OPEN-WINDOW, 101 CLOSE-WINDOW, 102 SET-TITLE, 103 MOVE-RESIZE, 104 SHOW-HIDE |
| 200-277 | elements | 200 CREATE-ELEMENT, 201 DESTROY-ELEMENT, 202 SET-PROPERTY, 203 GET-PROPERTY, 204 SET-TEXT, 205 GET-TEXT |
| 300-377 | events and timers | 300 WAIT-EVENT, 301 GET-EVENT-DATA, 302 SET-TIMER, 303 CANCEL-TIMER, 304 FLUSH-EVENTS |
| 400-477 | drawing core | 400 OPEN-DRAWING (an element kind), 401 SUBMIT-BATCH, 402 CLEAR, 403 QUERY-DRAWING |
| 500-577 | pixel areas | 500 OPEN-PIXELS, 501 SHOW-PIXELS, 502 CLOSE-PIXELS |
| 600-677 | images | reserved |
| 700-777 | fonts, colours, theme | reserved |
| 1000-1077 | clipboard, drag and drop | reserved |
| 1100-1177 | menus and dialogs | reserved |
| 1200-1377 | not yet given out | reserved |
| 1400-1477 | GKS workstation | reserved (`gks-in-the-window-call.md`) |
| 1500-1577 | GKS segments | reserved |
| 1600-1677 | GKS input | reserved |
| 1700-1777 | GKS inquiries, metafile | reserved |

Rules: a number is never reused or changed in meaning; an area grows only inside its block; a
code nobody has defined is refused (`BAD-FUNCTION`), never ignored.

## 6. General functions

**0 QUERY**: what this sintranx offers. Out, after the header:

| Offset | Size | Field |
|---|---|---|
| 16 | 2 | interface version (1) |
| 18 | 2 | lowest layout version still accepted |
| 20 | 4 | feature bits (bit 0 windows, 1 elements, 2 timers, 3 drawing, 4 pixel areas, 5 GKS; more later) |
| 24 | 2 | windows each program may hold |
| 26 | 2 | elements each program may hold |
| 28 | 2 | events queued for one program |
| 30 | 2 | largest text, bytes |
| 32 | 4 | largest drawing batch, bytes |
| 36 | 2 | screen width, pixels |
| 38 | 2 | screen height, pixels |

**1 HELLO**: in: the lowest interface version the program needs (offset 16, 2 bytes). Refused
with `TOO-OLD` when sintranx is older. A program that skips HELLO still works.

## 7. Handles

- A handle is **32 bits**: kind (8 bits) | generation (8 bits) | slot (16 bits) **(decided; the
  first research suggested 16-bit handles for ND-100 memory; 32 bits leaves room for the kind
  tag and many objects, at two words per handle)**.
- Kinds: 1 window, 2 element, 3 timer, 4 pixel area, 5 image; more later.
- Handles belong to one program. Another program's handle, a closed one and one that never
  existed all give the same answer, `NO-SUCH-HANDLE`, so nothing is learned about other
  programs. A wrong kind gives `WRONG-KIND`. 0 means "none".
- The generation changes each time a slot is reused, so a stale handle is refused.
- **GKS segment names are not handles:** the program chooses them, as GKS defines
  (`gks-in-the-window-call.md`).
- Everything a program holds is freed when it ends, by the process record (W3).

## 8. Windows and elements

**Coordinates:** pixels, **x first**, origin at the top left of the parent's content area
(ND's VTM library is row first; this is not).

**100 OPEN-WINDOW** in: width (16), height (16), flags (16: bit 0 resizable, bit 1 no close
box, bit 2 maximise button, bit 3 minimise button - both asked
for by the owner for the editor, 2026-12-02; maximise also needs resizable), title text (address 32 at offset 24, length 16 at 28). Out: window handle (32 at 32).

**Text** is always an address and a length in bytes, checked against the program's own memory,
copied in, never kept as an address. **Character set: 8-bit ISO 8859-1** (owner, 2026-12-02),
so Norwegian, Swedish and German letters have their own codes. Terminals and the console stay
7-bit ASCII; each terminal gets a setting for its national variant (international, Norwegian,
Swedish, German, and more where we can render them - which ones RetroTerm already handles is to
be checked), and that setting decides how 7-bit text from ND programs shows.

**Elements nest.** Every element has a parent: a window or a container element.

**200 CREATE-ELEMENT** in: kind (16), parent handle (32), x, y, width, height (16 each; width
or height 0 = the element's natural size), text (address, length). Out: element handle.

Element kinds, stage 1: 1 label, 2 button, 3 container (holds others, no look of its own);
then in later stages text field, list, tree, check box, scroll area, menu, drawing area (400).

**Properties** (202 SET-PROPERTY, 203 GET-PROPERTY): a property number (16) and a 32-bit value.
Numbered so new properties need no new function:

| Number | Property |
|---|---|
| 1 | visible (0/1) |
| 2 | enabled (0/1) |
| 3 | x | 
| 4 | y |
| 5 | width |
| 6 | height |
| 7 | text colour (colour field, section 10) |
| 8 | background colour |
| 9 | value (a check box, a list's chosen row) |
| 100-177 | per element kind |

An unknown property number is refused.

**Text fields** (a later kind): sintranx edits the text itself and sends one event when the
text changed or Enter was pressed; the program reads the text with 205 GET-TEXT.

## 9. Events and waiting

**300 WAIT-EVENT** in: timeout in milliseconds (32; 0 = answer at once, -1 = no limit), a mask
of event kinds wanted (32; 0 = all). Out: one event record. A wait that must block does not
hold the kernel thread: the program's own thread waits (the S6 model), and stopping the
program ends the wait.

**The event record** (32 bytes, at offset 24 of the block):

| Offset in record | Size | Field |
|---|---|---|
| 0 | 2 | kind |
| 2 | 2 | lost: events dropped because the queue was full, since the last delivered |
| 4 | 4 | window handle |
| 8 | 4 | element handle (0 when none) |
| 12 | 2 | x (in the element's or window's content) |
| 14 | 2 | y |
| 16 | 2 | mouse buttons and modifier keys |
| 18 | 2 | key code |
| 20 | 2 | character |
| 22 | 2 | reserved, 0 |
| 24 | 4 | value (a timer handle, a new list row, a text length...) |
| 28 | 4 | time, milliseconds since the program started |

Kinds: 1 click (a button), 2 close box, 3 key, 4 mouse down, 5 mouse up, 6 mouse move (merged:
only the latest waits in the queue), 7 resize, 8 focus in, 9 focus out, 10 timer, 11 value
changed, 12 text changed, 13 Enter in a text field. Later kinds are added at the end.

Data too big for the record (a stroke's points, long text) is fetched with 301 GET-EVENT-DATA.
GKS input maps onto this: request = a wait on one device, sample = read the current value,
event = this queue (`gks-in-the-window-call.md`).

## 10. Drawing

**Drawing areas** are an element kind. sintranx keeps what is drawn and redraws it on its own
(uncover, resize); a program never repaints.

**401 SUBMIT-BATCH** in: drawing area handle, the batch (address, length in bytes). One call
carries a whole batch of drawing records; there is never one call per line.

**The batch** starts with an 8-byte stream header:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | stream version (1) |
| 2 | 2 | coordinate space: 1 pixels, 2 GKS NDC |
| 4 | 2 | number form: 1 = 16-bit fixed (1.0 = 16384), 2 = 32-bit 16.16 fixed |
| 6 | 2 | reserved, 0 |

Then drawing records, each: opcode (16), length in bytes including these 4 bytes (16), then
its fields. **The opcodes are a table of their own**, not 175B function codes; 0 is never used
and a number is never reused. First opcodes: 1 move, 2 line to, 3 polyline (count, points),
4 polymarker, 5 fill area, 6 text (inline bytes), 7 set colour, 8 set line style, 9 set fill
style, 10 set clip rectangle, 11 clear; 100-177 GKS primitives and attributes (cell array,
bundles, text precision); 200-277 GKS GDP (ND's circle, ellipse, spline - numbered when ND's
manual turns up); 300-377 our own GDP.

**Numbers:** fixed point only, never floating point. 16-bit form: value / 16384 (range -2.0 to
just under +2.0). 16.16 form: value / 65536. A value too big for its form is refused by the
graphics library before sending; sintranx refuses a batch with one too (`BAD-ARGUMENT`, detail
= the offset in the batch).

**Colour field** (32 bits): kind in the high byte - 1 theme role, 2 GKS colour index, 3 exact
RGB - and the value in the low 24 bits. Elements use theme roles by default; exact colours are
allowed; GKS uses indexes into the workstation's colour table.

**Pixel areas** (500-502): a block of pixels the program draws itself and then shows. Native
programs share it with sintranx with no copy; for ND programs it is copied out of their memory
on each SHOW-PIXELS. It counts against the program's limits. A program can never read another
window's pixels.

**One drawing core** in sintranx draws everything - batches, pixel areas, and the Tektronix
terminal graphics (`plan-tektronix.md` step 3).

## 11. Errors

| Status | Name | Meaning |
|---|---|---|
| 0 | OK | |
| -1 | BAD-FUNCTION | no such function code |
| -2 | BAD-ARGUMENT | a field out of range; `detail` names its offset |
| -3 | NO-SUCH-HANDLE | closed, never made, or another program's |
| -4 | WRONG-KIND | a handle of the wrong kind |
| -5 | TOO-MANY | over a limit (QUERY says which limits) |
| -6 | NO-EVENT | WAIT-EVENT with timeout 0 and nothing queued, or the timeout ran out |
| -7 | WOKEN | the wait was ended because the program is being stopped |
| -8 | BAD-ADDRESS | an address and length outside the program's own memory |
| -9 | BAD-VERSION | a layout version sintranx does not know |
| -10 | TOO-OLD | HELLO asked for more than this sintranx has |
| -11 | RESERVED-NOT-ZERO | a reserved field or an unknown flag bit is set |
| -12 | BAD-SIZE | `size` too small for the function, or larger than allowed |

Nothing is ever cut down or guessed to keep going: every refusal names its reason.

## 12. The graphics library (one description, three builds)

Native C in the SDK; ND-100 and ND-500 libraries from one PLANC source built with the real
compilers. Each holds the same routines: one per function to fill the request block; the
float-to-fixed conversion (rounding to nearest, too-big values refused); the drawing batch
buffer that fills and sends itself. One shared test program proves all three produce the same
bytes. Later the thin GKS library sits on top.

## 13. Limits (first values; QUERY reports them)

16 windows, 256 elements, 64 queued events, 16 timers and 4 pixel areas per program; text up to
4096 bytes; a batch up to 65536 bytes. Over a limit: `TOO-MANY`, named in `detail`.

## 14. Remote programs, later

The request block is the message: the same bytes travel over XMSG from a program on another
machine, through the same checks. Its handles are kept apart from local programs' handles; a
lost link frees everything it held.

## 15. Moving from today's first version (W2)

| Today (`wincall.h`) | This design |
|---|---|
| a C structure, host order | bytes by offset, ND order |
| function codes 1-6 | 100, 101, 200 (label, button), 300, 204 |
| 80 bytes of text inside the record | text by address and length |
| 16-bit handles with a 7-bit generation, one pool | 32-bit handles with kind and generation |
| flat elements | elements nest (container kind) |
| WAIT with a poll flag | WAIT with timeout and kind mask |
| a 0/1 lost flag | a lost count |
| status at the end | the header |

The window demo and its tests are rewritten against the new layout. NDInsight's 175B YAML
gets the new tables.

## 16. Decided by the owner (2026-12-02)

1. **Handles 32 bits** (kind + generation + slot).
2. **ND programs pass the block** by its address in register A on the ND-100 (status also back
   in A) and as argument 1 of CALLG on the ND-500.
3. **Text is 8-bit ISO 8859-1**; terminals stay 7-bit with a national-variant setting per
   terminal (section 8).
4. **The first limits** in section 13 are taken.
