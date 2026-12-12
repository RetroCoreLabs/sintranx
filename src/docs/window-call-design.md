# MON 175B, the window call - design (W1)

**Status: confirmed by the owner (2026-12-02).** Built in `src/win/wincall` (W2, W2b) and `src/run/mon175` (W4, ND programs): the header and
its checks and every function of blocks 0-377 except 301 GET-EVENT-DATA (no event built has data
too big for its record); 401 SUBMIT-BATCH; the element kinds 1 to 10; events 1 to 15. Every
other function answers BAD-FUNCTION; what is left is in `plan-native-apps.md`. Section 17 holds
the details that had to be settled while building. Sources: the "Decided" rows of `plan-native-apps.md`, and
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
| ND-100 | register A holds the block's address **(decided)** | word address |
| ND-500 | `CALLG` to segment 31 offset 175B, argument 1 = the block address **(decided)** | byte address |
| native | `sx_win_mon175` (the SDK's `sx_mon175` later); the same bytes | byte offset into the memory the program hands over (section 17) |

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
| 100-177 | windows | 100 OPEN-WINDOW, 101 CLOSE-WINDOW, 102 SET-TITLE, 103 MOVE-RESIZE, 104 SHOW-HIDE, 105 REFUSE-CLOSE |
| 200-277 | elements | 200 CREATE-ELEMENT, 201 DESTROY-ELEMENT, 202 SET-PROPERTY, 203 GET-PROPERTY, 204 SET-TEXT, 205 GET-TEXT, 206 REPLACE-TEXT, 207 READ-TEXT, 210 INSERT-ROW, 211 REMOVE-ROWS, 212 EDIT-TEXT |
| 300-377 | events and timers | 300 WAIT-EVENT, 301 GET-EVENT-DATA, 302 SET-TIMER, 303 CANCEL-TIMER, 304 FLUSH-EVENTS |
| 400-477 | drawing core | 400 OPEN-DRAWING (an element kind: not a function, section 19), 401 SUBMIT-BATCH, 402 CLEAR, 403 QUERY-DRAWING |
| 500-577 | pixel areas | 500 OPEN-PIXELS, 501 SHOW-PIXELS, 502 CLOSE-PIXELS |
| 600-677 | images | 600 SET-PICTURE (section 20) |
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
| 20 | 4 | feature bits (bit 0 windows, 1 elements, 2 timers, 3 drawing, 4 pixel areas, 5 GKS, 6 menus, 7 text elements, 8 lists, 9 clipboard and undo; more later) |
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
for by the owner for the editor, 2026-12-02; maximise also needs resizable; bit 4 the program's
question box: it opens centred over the program's other window and moves with it; bit 5 a system
question: the middle of the screen, a title band of its own - bits 4 and 5 not together; owner,
2026-12-03), title text (address 32 at offset 24, length 16 at 28). Out: window handle (32 at 32).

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
stage 2: 4 menu bar, 5 menu, 6 menu item, 7 text area, 8 text field, 9 list (section 18); 10 drawing area (section 19); 11 picture (section 20); then in
later stages tree, check box, scroll area.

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
| 100-177 (octal) | per element kind (section 18) |

An unknown property number is refused.

**Text fields and areas:** sintranx edits the text itself and sends one event when the text
changed, or (field) Enter was pressed; the program reads it with 205 GET-TEXT or 207 READ-TEXT.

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
changed (a list), 12 text changed, 13 Enter in a text field, 14 row chosen in a list,
15 edit refused (section 18). Later kinds
are added at the end.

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
4096 bytes; a batch up to 65532 bytes (a multiple of 4 that the ND builds count as 32766 words), 16
drawing areas a program, 1048576 bytes stored for a drawing area. A text area holds up to 1048576 bytes, a text field 4096, a
list 4096 rows, a program 16 queued edits (212); QUERY's block has no room for these but the batch, so their `TOO-MANY` has detail 0.
Over a limit: `TOO-MANY`, named in `detail`.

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

Done in W2, with the window demo, its tests and NDInsight's 175B YAML.

## 16. Decided by the owner (2026-12-02)

1. **Handles 32 bits** (kind + generation + slot).
2. **ND programs pass the block** by its address in register A on the ND-100 (status also back
   in A) and as argument 1 of CALLG on the ND-500.
3. **Text is 8-bit ISO 8859-1**; terminals stay 7-bit with a national-variant setting per
   terminal (section 8).
4. **The first limits** in section 13 are taken.

## 17. Details settled while building

Choices the sections above left open. Native addresses as byte offsets: kept by the owner
(2026-12-02). The others are not confirmed one by one.

**Blocks, byte offsets after the header** (a `-` field is reserved and must be 0; handles and
addresses are 32 bits, the rest 16 unless said):

| Function | Fields | Size |
|---|---|---|
| 1 HELLO | 16 version needed, 18 - | 20 |
| 100 OPEN-WINDOW | 16 width, 18 height, 20 flags, 22 -, 24 title address, 28 title length, 30 -, 32 handle (out) | 36 |
| 101 CLOSE-WINDOW | 16 window | 20 |
| 105 REFUSE-CLOSE | 16 window: the program keeps a window it was asked to close (a CLOSE event), as after Cancel in its own question; a log-out waiting on it stops | 20 |
| 102 SET-TITLE | 16 window, 20 title address, 24 title length, 26 - | 28 |
| 103 MOVE-RESIZE | 16 window, 20 x, 22 y (the window's corner on the desktop, signed), 24 width, 26 height of the content | 28 |
| 104 SHOW-HIDE | 16 window, 20 shown (1 or 0), 22 - | 24 |
| 200 CREATE-ELEMENT | 16 kind, 18 -, 20 parent, 24 x, 26 y, 28 width, 30 height, 32 text address, 36 text length, 38 -, 40 handle (out) | 44 |
| 201 DESTROY-ELEMENT | 16 element (what is inside it goes too) | 20 |
| 202 SET-PROPERTY | 16 element, 20 number, 22 -, 24 value (32) | 28 |
| 203 GET-PROPERTY | the same; value out | 28 |
| 204 SET-TEXT | 16 element, 20 text address, 24 text length, 26 - | 28 |
| 205 GET-TEXT | 16 element, 20 address to write to, 24 room there in bytes (0: only tell the length), 26 length (out) | 28 |
| 300 WAIT-EVENT | 16 timeout (32), 20 mask (32), 24 event record (out, 32 bytes) | 56 |
| 302 SET-TIMER | 16 milliseconds (32, above 0), 20 flags (bit 0 repeat), 22 -, 24 handle (out) | 28 |
| 303 CANCEL-TIMER | 16 timer | 20 |
| 304 FLUSH-EVENTS | 16 mask (32, as WAIT-EVENT's) | 20 |

- **Native addresses.** A host pointer does not fit a 32-bit address field, so a native program
  hands over one piece of memory and its addresses are byte offsets into it, checked like any
  program's.
- **Size.** Under the function's size above, or over 256: BAD-SIZE. Extra bytes must be 0, else
  RESERVED-NOT-ZERO with their offset. Section 4's "missing fields are taken as 0" has no case
  while there is one layout version.
- **Header flags** (offset 10) are 0 for every function built; OPEN-WINDOW's flags are its own
  field at 20.
- **Detail for TOO-MANY** is QUERY's offset of the limit: 24 windows, 26 elements, 30 text. QUERY has no field for timers; their TOO-MANY has detail 0.
- **Outputs** are written only when the status is 0; otherwise only the header's status and detail.
- **Window size** 32 to 2000 pixels each way. **32 programs** may use windows at once.
- **Text** refuses bytes that are no ISO 8859-1 character (0-37, 177, 200-237 octal):
  BAD-ARGUMENT. A length of 0 needs no address. A title bar shows as much of a title as fits.
- **A container** needs a width and a height and has no text. An element starts inside its
  parent; what reaches outside the parent is not drawn and not clicked. Of overlapping
  elements the one made last is on top.
- **Click:** x and y are in the button. The close box event has element 0.
- **The mask** in WAIT-EVENT: bit n = event kind n. Bit 0 and bits over 15 are refused.
- **A program is made known** before its first call (`sx_win_add_program`; the process record in
  W3) and event times count from there. A call by a program not known, or released, answers
  WOKEN.
- **Flags:** the maximise button without resizable: BAD-ARGUMENT. MOVE-RESIZE works on every
  window; only the user needs the resizable flag.
- **Properties** 1 to 8, of elements only; 9 is a list's chosen row (section 18). A refused value changes
  nothing. Hiding or disabling a container covers what is inside it. Width 0 makes the width
  natural again. Colour 0 is allowed as a background: none.
- **Theme roles:** 1 background, 2 panel, 3 heading, 4 heading text, 5 text, 6 dim text,
  7 selected, 8 selected text, 9 line. A GKS colour index is refused: there is no GKS table yet.
- **GET-TEXT** with too little room: BAD-ARGUMENT, nothing written.
- **Timers:** a timer that was due more than once gives one event. A one-time timer's handle is
  gone when it is due. Cancelling takes away its waiting event.
- **Keys:** a key with a character (control characters included) gives the character and key
  code 0; else key codes 1 up, 2 down, 3 left, 4 right, 5 home, 6 end, 7 page up, 8 page down,
  9 insert, 10 delete, 21 to 32 F1 to F12. A character outside ISO 8859-1 gives no event.
- **Buttons and modifiers:** 1 left, 2 right, 4 middle; 400 shift, 1000 ctrl, 2000 alt (octal).
- **RESIZE:** x and y are the content's new width and height; only the latest waits.
- **Click and mouse down** both come for a press on a button, mouse down first.
- **ND-100 return:** one return, at P+1, the status in A, never the skip return.
- **ND-500 return:** K is cleared; the status is in the block and also in W1. A block that
  cannot be read or written leaves the status in A or W1 only.
- **Addresses of ND programs** are looked up without a trap first; one that is not there, or on
  the ND-500 may not be written, gives BAD-ADDRESS.
- **A program being aborted** in its wait does not get an answer; one stopped by its process
  record gets WOKEN.

## 18. Menus, text elements and lists

Not confirmed by the owner one by one. Function codes and properties 100-177 are octal.

| Function | Fields | Size |
|---|---|---|
| 206 REPLACE-TEXT | 16 element, 20 start (32), 24 end (32), 28 text address, 32 text length, 34 - | 36 |
| 207 READ-TEXT | 16 element, 20 start (32), 24 address to write to, 28 bytes wanted, 30 bytes read (out) | 32 |
| 210 INSERT-ROW | 16 list, 20 the row it becomes (32; the number of rows: last), 24 text address, 28 text length, 30 - | 32 |
| 211 REMOVE-ROWS | 16 list, 20 first row (32), 24 how many (32) | 28 |
| 212 EDIT-TEXT | 16 text element, 20 edit (1 undo, 2 cut, 3 copy, 4 paste), 22 - | 24 |

**Menus.** A menu bar (4) has a window as parent, at most one each (a second: TOO-MANY, detail
0); a menu (5) has a bar; a menu item (6) has a menu. x, y, width and height of all three must be
0, and properties 3 to 6 of them cannot be set. A bar has no text; a menu and an item have some.
The bar lies along the top of the content, over the other elements; property 6 of the bar is its
height, and the program puts its other elements below that. Menus and items show in the order
they were made. A left press on a menu opens it, a second one closes it; an open menu lies on top
of everything and shows what fits in the window. A press on a working item closes the menu and
gives CLICK with the item's handle; on an item that is disabled nothing happens. A press anywhere
else in the content closes the menu and does nothing more. ESC closes it, and so does the window
losing the keyboard. While a menu is open the window's keys go nowhere else. A press on the bar or
on an open menu, or anywhere while a menu is open, gives no mouse events, nor its release.

**Text elements.** Text area (7): several lines, a line ends with 12 octal, TAB 11 octal goes to
the next column divisible by 8; no other control character. Text field (8): one line, no control
character. Both need a width; an area also a height. An area is created with no text. 204 and 205
work on a field, not an area. 206 replaces the bytes from start up to end (0 <= start <= end <=
length, else BAD-ARGUMENT); 207 reads from start (<= length) as many as are there, at most the bytes
wanted. Neither 204 nor 206 gives event 12; both work on a read-only text. A position behind the
replaced piece moves with the text, one inside it goes to the end of the new text. Over the limit
of section 13 a call is refused whole; a typed character that would go over it changes nothing.

| Property (octal) | Of | |
|---|---|---|
| 9 (decimal) | list | chosen row from 0; -1 (FFFFFFFF hex) none |
| 100 | text | length in bytes; cannot be set |
| 101 | text | selection start: where the selection was begun |
| 102 | text | selection end: where the cursor is; equal to 101 when nothing is selected; may be before it |
| 103 | text | read only (0/1): the user cannot change it |
| 104 | list | how many rows; cannot be set |
| 105 | text, list | has the window's keyboard (0/1) |
| 106 | text | the edits of 212 that can be done now, bit n = edit n; cannot be set |
| 107 | text | how many steps undo can take back; only 0 can be set: they are forgotten |

Setting a property that cannot be set, or a value out of range: BAD-ARGUMENT. Setting 102 scrolls
the cursor into view. Background colour 0 is allowed.

**Keyboard inside a window.** At most one text element or list has it: the one last pressed on, or
set with property 105, or reached by TAB (shift TAB backwards), in the order they were made; TAB
goes first to the first of them. In a text area that can be changed TAB is typed, and TAB with
ctrl goes on. TAB in a window with none of these elements is an ordinary key. A hidden or disabled
element does not get it and loses it.

**Keys.** A key that the element with the keyboard takes gives no KEY event, even when it
changes nothing; every other key gives KEY as before.
- Text takes: characters 40 octal and up (with AltGr too), TAB as above, BACKSPACE (10 octal),
  CR, DELETE, arrows, HOME, END, PAGE UP and DOWN. CR is a new line in an area and event 13 in a
  field. Shift with a moving key selects; HOME and END with ctrl go to the whole text's ends.
- A list takes: the arrows up and down, HOME, END, PAGE UP and DOWN (event 11 when the row
  changes) and CR (event 14 when a row is chosen).
- Text also takes, with ctrl and neither shift nor alt: X cut, C copy, V paste, Z undo, A select all
  (the cursor at the end). Alt is left out because AltGr comes as ctrl and alt.
- Other control characters with ctrl (except TAB) go to the program, so it can have Ctrl+S.

**Clipboard.** It is the host's, reached through SDL on the UI thread only (SDL_clipboard.h: "should
only be called on the main thread"). Outside it is UTF-8, inside ISO 8859-1. The keys do their edit
at once. 212 queues it and answers OK (over 16 queued for a program: TOO-MANY, detail 0); the desktop
does the queued edits in order, before the next key. The program's own calls are not held up and the
clipboard is never touched with the service's lock held.
- Copy puts the selection on the clipboard, cut also takes it out, once the host has it; with nothing
  selected both do nothing. Copy works on a read-only text, the other edits do not.
- Paste puts the clipboard's text in place of the selection. CR LF and CR become 12 octal. The whole
  paste is refused, with nothing changed, when a character is not in ISO 8859-1, is a control character
  the element does not hold (a field: any, line ends too), or the text goes over the limit.
- The line end given to SDL is 12 octal alone. SDL's headers do not say what a host expects; its 3.4.22
  source adds the CR for Windows (`SDL_windowsclipboard.c`, read). What it does on X11, Wayland and
  macOS is unverified, and so is what WSL's desktop passes on to Windows.
- A cut, paste or undo that changes the text gives event 12, whether from a key or from 212.
- An edit that cannot be done gives event 15: the element, x the edit, y the reason (1 no text on the
  clipboard, or the host would not give it: SDL does not tell these apart; 2 a character not in
  ISO 8859-1, its Unicode number in value; 3 a control character, its number in value; 4 over the
  limit; 5 read only; 6 the host did not take the text; 7 the text or selection changed while the text
  was on its way; 8 out of memory).
- Property 106: undo and cut are there when the text can be changed and there is something to undo or
  selected; copy when something is selected; paste when the text can be changed and the clipboard had
  text when the desktop last looked (its change, the host window getting the keyboard).

**Undo.** Covered: every change of the bytes by the user (typed, deleted, typed over a selection, cut,
pasted) and by 206, also on a text that was read only then. A run of typed characters is one step; a
line end, a move elsewhere or another change ends it. An undo puts the bytes, the selection and the
cursor back as they were before the step. 204 begins a new text: the steps are forgotten, as they are
by setting property 107 to 0 (a program does it after filling a text with 206). Kept for one text: 100
steps, and in them at most as many removed bytes as the text may hold (a text area 1048576, a field
4096); the oldest are dropped first, so the last change can always be undone. There is no redo.

**Mouse.** A left press in a text puts the cursor there (with shift it selects to there), dragging
selects; a press on a list row chooses it, a double press also gives event 14. The wheel scrolls
the text area or list under the mouse, three lines a step. Mouse events come as for other elements.

**Events.** 11, 12 and 14 have the element; 11 and 14 the row in value, 12 and 13 the text's length
in value. Of 11 and 12 only the latest an element waits. A change made by the program gives none.

**Lists.** A list needs a width and a height and has no text of its own; a row is at most 4096
bytes, shown in one line. Rows put in or taken out before the chosen row move it; taking the
chosen row out leaves none chosen.

## 19. Drawing areas

Built. The record layouts are those of `graphics-library.md`; the points below are technical choices,
not asked of the owner one by one.

| Function | Fields | Size |
|---|---|---|
| 401 SUBMIT-BATCH | 16 drawing area, 20 batch address (32), 24 batch length in bytes (32) | 28 |

**The element.** Kind 10: no text, a width and a height, at most 16 a program (TOO-MANY, detail 0).
Properties 1 to 8 as other elements; mouse events come as for other elements. 400 is not a function:
CREATE-ELEMENT makes the area. 402 and 403 are not built: record 11 clears, 203 tells the size.
500 to 502 are not built. All of them answer BAD-FUNCTION.

**The check.** The whole batch is checked before anything is stored or drawn; a refused batch changes
nothing. Block faults: length under 8 BAD-SIZE (detail 24), over the limit TOO-MANY (detail 32, QUERY's
offset), memory BAD-ADDRESS (detail 20), handle (detail 16). Faults in the batch have the **offset in the
batch** as detail: BAD-VERSION (the stream version, 0), RESERVED-NOT-ZERO, and BAD-ARGUMENT for an unknown
space, form, opcode (its offset), length (its offset), count, colour, style or character. A length
must be exactly the record's own; a record is never split over two batches. **Space 1 (pixels) in form
1 is refused** (BAD-ARGUMENT, 4): form 1 holds -2 to +2 only.

**The store.** The records are kept as sent, at most 1048576 bytes an area with 8 bytes a batch; a
batch that would go over is refused whole with TOO-MANY, detail 0. CLEAR empties the store, so a
program that draws on and on clears now and then. The area is redrawn from it when it is uncovered,
shown again, gets a new size or a new text colour.

**What stays from batch to batch:** the current position, colour, line style, fill style, clip
rectangle and the place in the line pattern, each position with the space it was given in. There is no
RESET; CLEAR does not change them (the line pattern begins anew). At first: position 0,0 of space 1,
line style 1, fill style 1, no clip rectangle, colour 0 of no kind, which is the element's text colour.

**Pixels.** Space 1: x to the right, y downwards, 0,0 the top left pixel of the area. Space 2: the unit
square lies on the largest square in the lower left of the area, 0 on its first and 1 on its last pixel,
y upwards. A coordinate goes to the nearest pixel, a half upwards. Drawing is cut by the area.

| Record | Drawn |
|---|---|
| 2, 3 | one pixel wide, both ends drawn; each column (row, when steep) the nearest pixel, a tie to the side of the later end, the same from either end |
| 4 | an asterisk, 7 by 7 pixels, solid |
| 5 | even-odd, its outline included; the last point is joined to the first. Style 0: the outline only, solid |
| 6 | the point is the top left of the first character; the labels' font (16 by 16 pixels), only its set pixels. ISO 8859-1 as other text |
| 8 | 1 solid, 2 dashed (4 drawn, 4 not), 3 dotted (every other), 4 dash and dot (8 drawn, 3 not, 2 drawn, 3 not). The pattern goes on over LINE-TOs and over a polyline's lines; it begins anew at MOVE, at 8, at CLEAR and for each polyline |
| 9 | 0 hollow, 1 filled; pattern and hatch are refused |
| 10 | both corners are inside; cuts 2 to 6, not 11 |
| 11 | the area becomes empty: the background, or what lies under it when there is none |

The line styles and hollow and solid are meant as GKS's line types and interior styles (unverified:
ISO 7942 is not read). A pattern in a line runs from its left end (upright: from the top) whichever way
it was drawn, as in RetroTerm.

**Threads.** The call checks and stores. The UI thread copies the new records out with the lock held,
plays them into pixels without it (`src/win/picture.c`), and gives the pixels to SDL as a texture. A
frame plays at most about 8 million pixels and edges an area; the rest follows in the next frames.

## 20. Picture elements

Built 2026-12-11 for the Control Panel icons (PLAN J1).

| Function | Fields | Size |
|---|---|---|
| 600 SET-PICTURE | 16 picture element (32), 20 format (16), 22 zero (16), 24 pixels address (32), 28 length in bytes (32) | 32 |

**The element.** Kind 11: no text, a width and a height of 1 to 256 pixels each, given at
CREATE-ELEMENT and fixed (setting property 5 or 6 is refused, BAD-ARGUMENT). Before SET-PICTURE it
draws nothing. A click on it goes to the button under it, if there is one, as clicks on labels do.

**The pixels.** Format 1, the only one: 4 bytes a pixel, R G B A, row by row from the top left. The
length must be exactly width x height x 4 (BAD-SIZE, detail 28); another format is BAD-ARGUMENT
(detail 20). A pixel with A 0 is not drawn, so what lies below shows; any other A draws the colour
whole, with no blending. The pixels are copied in; the program may change its memory afterwards.
QUERY feature bit 10 says the call has pictures. window_read gives `picture x,y,w,h ""`.

**The call description (pending).** NDInsight `Developer/MON/calls/175B_UserDef5.yaml` is to get
these lines. They are written in that file but not committed yet, because the same file holds
another piece of work that is not committed either. In `emulation.function_codes`, the line for
code 200 and a new line after code 401:

```yaml
      - {code: 200, name: Create-Element, description: 'in 16 kind (1 label, 2 button, 3 container, 4 menu bar, 5 menu, 6 menu item, 7 text area, 8 text field, 9 list, 10 drawing area, 11 picture: no text, 1 to 256 pixels each way, its size fixed - width and height cannot be set later), 20 parent (32), 24 x, 26 y, 28 width, 30 height (0 = natural), 32 text address (32), 36 text length; out 40 handle; size 44', status: implemented}
      - {code: 600, name: Set-Picture, description: 'in 16 picture element (32), 20 format (1 = 4 bytes a pixel R G B A, row by row from the top left), 22 zero, 24 pixels address (32), 28 length in bytes (32, exactly width * height * 4, else bad size with detail 28); a pixel with A 0 is not drawn, what is below shows; any other A draws its colour whole, no blending; size 32. Feature bit 10 (pictures). Clicks on a picture go to the button under it, if any', status: implemented}
```

At the end of `changes:`:

```yaml
  - date: '2026-12-11'
    field: emulation.function_codes
    old: element kinds 1 to 10; no function 600
    new: element kind 11 (picture), function 600 Set-Picture (RGBA pixels), feature bit 10 (pictures)
    why: built in sintranx for the Control Panel's icons (PLAN J1, window-call-design.md section 20)
```
