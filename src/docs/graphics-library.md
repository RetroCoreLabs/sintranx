# The graphics library: one description, three builds

Built (W5): the native C build `src/gfx/gfx.h`, and the ND-100 and ND-500 build, one PLANC source
`src/gfx/nd/SXGFX.PLNC`. The bytes are those of `window-call-design.md`; what that document leaves
open is settled here, as a technical matter. A change here changes both sources,
the shared test and its expected bytes in one piece of work.

## Rules of every routine

- The ND entry names are 5 or 6 characters (a BRF export is told apart in 7).
- A **block** is the bytes of design section 4: in C an address and a room in bytes, in PLANC an
  `INTEGER2 ARRAY` with lower bound 0 (one 16-bit word an element on both machines).
- A **16-bit field** takes -32768 to 65535, else TOO-BIG. On the ND-100 an INTEGER is 16 bits, so
  values over 32767 are written as the negative number with the same bits.
- A **32-bit field** is `uint32_t` or `INTEGER4`.
- A text is its address in the program's memory and its length in bytes. `SGADDR` gives a BYTES'
  address (the ND-100: its word address, so pass a whole BYTES, not a part of one).

| Error | Value | |
|---|---|---|
| TOO-BIG | -101 | a value too big for its field or fixed-point form |
| TOO-LONG | -102 | a record that fits in no batch of this size |
| TOO-SMALL | -103 | the block or batch array is too small |
| NOT-OPEN | -104 | the batch was not begun |

BAD-ARGUMENT (-2) is also the library's own answer for a wrong space, form or count. Every other
status is the call's, handed on. The numbers -101 to -104 are settled technically (W7), not asked of the owner.

## The request blocks

Each writes the whole block, its reserved and output fields zero, and answers 0, TOO-BIG or
TOO-SMALL. After TOO-BIG the block's version is 0, so that sent by mistake it is BAD-VERSION; after
TOO-SMALL nothing is written. Arguments in this order, 16 bits unless said.

| Function (octal) | ND entry | C | Arguments | Bytes |
|---|---|---|---|---|
| 0 QUERY | `SGQURY` | `sx_gfx_query` | - | 40 |
| 1 HELLO | `SGHELO` | `sx_gfx_hello` | version | 20 |
| 100 OPEN-WINDOW | `SGOPNW` | `sx_gfx_open_window` | width, height, flags, address (32), length | 36 |
| 101 CLOSE-WINDOW | `SGCLSW` | `sx_gfx_close_window` | window (32) | 20 |
| 102 SET-TITLE | `SGTITL` | `sx_gfx_set_title` | window (32), address (32), length | 28 |
| 103 MOVE-RESIZE | `SGMOVE` | `sx_gfx_move_resize` | window (32), x, y, width, height | 28 |
| 104 SHOW-HIDE | `SGSHOW` | `sx_gfx_show_hide` | window (32), shown | 24 |
| 200 CREATE-ELEMENT | `SGMAKE` | `sx_gfx_create_element` | kind, parent (32), x, y, width, height, address (32), length | 44 |
| 201 DESTROY-ELEMENT | `SGDEST` | `sx_gfx_destroy_element` | element (32) | 20 |
| 202 SET-PROPERTY | `SGPUTP` | `sx_gfx_set_property` | element (32), number, value (32) | 28 |
| 203 GET-PROPERTY | `SGGETP` | `sx_gfx_get_property` | element (32), number | 28 |
| 204 SET-TEXT | `SGTEXT` | `sx_gfx_set_text` | element (32), address (32), length | 28 |
| 205 GET-TEXT | `SGGTXT` | `sx_gfx_get_text` | element (32), address (32), room | 28 |
| 206 REPLACE-TEXT | `SGREPL` | `sx_gfx_replace_text` | element (32), start (32), end (32), address (32), length | 36 |
| 207 READ-TEXT | `SGREAD` | `sx_gfx_read_text` | element (32), start (32), address (32), wanted | 32 |
| 210 INSERT-ROW | `SGIROW` | `sx_gfx_insert_row` | list (32), row (32), address (32), length | 32 |
| 211 REMOVE-ROWS | `SGRROW` | `sx_gfx_remove_rows` | list (32), row (32), count (32) | 28 |
| 212 EDIT-TEXT | `SGEDIT` | `sx_gfx_edit_text` | element (32), edit | 24 |
| 300 WAIT-EVENT | `SGWAIT` | `sx_gfx_wait_event` | ms (32), mask (32) | 56 |
| 302 SET-TIMER | `SGTIMR` | `sx_gfx_set_timer` | ms (32), flags | 28 |
| 303 CANCEL-TIMER | `SGCANC` | `sx_gfx_cancel_timer` | timer (32) | 20 |
| 304 FLUSH-EVENTS | `SGFLSH` | `sx_gfx_flush_events` | mask (32) | 20 |
| 401 SUBMIT-BATCH | `SGSUBM` | `sx_gfx_submit_batch` | area (32), address (32), length (32) | 28 |

C takes address and length of a text as one `SxGfxText`, and CREATE-ELEMENT's fields as one struct.

**SUBMIT-BATCH**: 16 area (32), 20 batch address (32), 24 batch length in bytes (32), as design
section 19.

**Not here:** 301, 402, 403 and 500 to 502 are not built in the service; 400 is no function (design
section 19).

| Other routine | ND entry | C |
|---|---|---|
| make the call; its status | `SGCALL(block)` | the program's own (`sx_win_mon175`) |
| a 32-bit output at a byte offset | `SGGET4(block, offset)` | `sx_win_get32` |
| a BYTES' address | `SGADDR(text)` | - |

## Float to fixed point

`SGFX16` / `sx_gfx_fix16` times 16384 into 16 bits; `SGFX32` / `sx_gfx_fix32` times 65536 into 32
bits. **To the nearest, a half upwards** (0.5 to 1, -0.5 to 0; `research/floats`). Refused with
TOO-BIG, never clamped: under the form's lowest value (-2.0, -32768.0), or rounded over its highest.
The result is worked out with steps that are exact in the machine's own REAL (48-bit on the ND-100,
32-bit on the ND-500, double in C); no float ever goes from one machine to another.

PLANC-100 F, run in SINTRAN III on nd100x: `-2147483648.0 CONVERT INTEGER4` gives 0 (a probe;
-2147483647.0 gives -2147483647). Whether the compiler's runtime or nd100x's float unit does that is
not measured. SGFX32 converts in two parts instead.

In the ND-100's inline code a variable must not be named as an assembler symbol: `STA st` took
`ST` (60 octal) and stored outside the frame, without a message. `GFXSEND` found it.

## The drawing batch

`SGBEG` / `sx_gfx_batch_begin` (array, area, space, form) begins it; record routines add to it;
`SGSEND` / `sx_gfx_batch_send` sends it with 401 and leaves an empty batch. A record that does not
fit any more sends the batch first. With no record in it no call is made. **A refused batch is kept**
and the record that caused the sending is not put.

The array holds the SUBMIT-BATCH block at byte 0 and the stream from byte 32 (the PLANC build keeps
its own state in words 14 and 15). A stream is at most 65532 bytes.

### Drawing records

After opcode (16) and length (16, with these 4 bytes), by design section 10. `c` is a coordinate:
2 bytes in form 1, 4 in form 2. The layouts keep 32-bit fields at offsets
divisible by 4, and every record's length is a multiple of 4.

| Opcode | Record | ND entry | C | Fields | Bytes, form 1 / 2 |
|---|---|---|---|---|---|
| 1 | move | `SGMOV` | `sx_gfx_move` | c x, c y | 8 / 12 |
| 2 | line to | `SGLIN` | `sx_gfx_line` | c x, c y | 8 / 12 |
| 3 | polyline | `SGPLIN` | `sx_gfx_polyline` | count (16), 0 (16), count times c x, c y | 8+4n / 8+8n |
| 4 | polymarker | `SGPMRK` | `sx_gfx_polymarker` | as 3 | as 3 |
| 5 | fill area | `SGFILL` | `sx_gfx_fill_area` | as 3 | as 3 |
| 6 | text | `SGTXT` | `sx_gfx_text` | c x, c y, length (16), 0 (16), the bytes, zero bytes to a multiple of 4 | 12+t / 16+t |
| 7 | set colour | `SGCOL` | `sx_gfx_colour` | colour field (32) | 8 |
| 8 | set line style | `SGLSTY` | `sx_gfx_line_style` | style (16), 0 (16) | 8 |
| 9 | set fill style | `SGFSTY` | `sx_gfx_fill_style` | style (16), 0 (16) | 8 |
| 10 | set clip rectangle | `SGCLIP` | `sx_gfx_clip` | c x1, c y1, c x2, c y2: two opposite corners | 12 / 20 |
| 11 | clear | `SGCLR` | `sx_gfx_clear` | - | 4 |

A count or text length is 1 to 32767. A record is never split over two batches.

What the records draw, the style numbers and what stays from one batch to the next: design section 19.
Form 1 holds -2.0 to +2.0, so space 1 (pixels) needs form 2; the service refuses the other.

## Building and testing

`src/gfx/nd/build.sh <nd-lang checkout> <work folder>` compiles with the real PLANC-100 F and
PLANC-500 G, gives `SXGFX.BRF` and `SXGFX.NRF`, links each with the shared test `GFXTEST` (the
library loaded as its own file after the program, then PLANC-1BANK-F00 or PLANC-LIB-F00), runs it
and compares the two outputs. PLANC programs `$INCLUDE` the imports, `SXGFX.IMPT`.

The objects have no library mark: `$LIBRARY-MODE ON` objects are not loaded by a plain LOAD of the
ND-500 linker (nd-lang measured it), so the whole library is loaded.

| Output | Lane |
|---|---|
| `nd/output-nd100.txt` | `GFXTEST:PROG` in SINTRAN III booted on nd100x, 48-bit float unit |
| `nd/output-nd500.txt` | `GFXTEST:DOM` in the nd500x shell |
| the test itself | native, gcc |

`src/tests/test_gfx.c` (suite `gfx`) has the expected bytes, fills the same blocks and batches
natively, and compares all three. It also runs `GFXSEND` (a window, a
drawing area, batches that fill and are sent, a refused batch) on both machines inside sintranx, so through
`run/mon175.c`, and compares the window's pixels with one picture written by hand, the native build's too: `GFXSEND.PROG` from the same tools, and
`GFXSEND.DOM` linked by nd-lang's ndlink in the compressed layout because the real linker's domain
file is 6 million bytes:

    ndlink --compress -o GFXSEND.DOM GFXSEND.NRF SXGFX.NRF -l <SINTRAN root>/SYSTEM/PLANC-LIB.NRF

Those runs are out of the build since 2026-12-05: the built files (`GFXSEND.PROG`, `GFXSEND.DOM`,
`SXGFX.BRF`, `SXGFX.NRF`) were made with Norsk Data's compilers, linkers and libraries and are not in
the repository. `src/gfx/nd/build.sh` makes them again where those tools are at hand; BUGS S55-S57
say what our own tools still lack.

Not run: a real ND-100 or ND-500; the ND-100 32-bit float unit; the ND-100 library loaded in
BRF-LINKER's library mode.
