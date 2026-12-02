# GKS and the window call: what the MON 175B design must allow now

**Purpose (owner, 2026-12-02):** GKS itself is built later. This note fixes how GKS will fit into
the sintranx UI, so the window call (MON 175B) is not designed in a way that blocks it. All of it
is design judgement; nothing was measured. Sources: `gks-support.md`, `gks-tests.md`,
`gks-hunt.md`, `ui-model-research.md` (record header R1, code ranges R3),
`ui-model-research-2.md`, `../plan-tektronix.md`.

## Where GKS sits: split between the program and sintranx

**In the program** (a thin GKS library, FORTRAN first, then PLANC and C):
- the GKS state list and error checks; most GKS inquiries answered with no call;
- the normalization transforms (world coordinates to NDC). The standard puts them before segment
  storage, so segments hold NDC: the natural cut. ND floats are not IEEE and differ between the
  ND-100 and ND-500, so float maths stays where the CPU already has it;
- a buffer of drawing records, sent to 175B in one call when it fills or when GKS must
  (update, deferral mode, input).

**In sintranx** (a GKS workstation service reached through 175B):
- the workstation: its window and viewport (NDC to pixels), colour table, bundle tables, kept
  drawing list;
- segments: stored geometry, transform, visibility, highlight, priority, detectability;
- pick hit-testing, the logical input devices and their echo (crosshair, rubber band).

Why: one call per buffer (hundreds of lines) instead of one per GKS call; windows redraw on
resize or uncover without the program; pick works locally even for a remote program; one
service serves many programs. Tektronix output costs about 5 terminal bytes per vector through
SINTRAN's terminal output; a batched record stream is the fast path the owner asked for - but
only if batching is in the design from day one.

## What the drawing part of 175B must provide

- **Coordinates:** every drawing stream states its space (pixels or NDC) and number format.
  No floats in any record. NDC as fixed point: a 16-bit form with 1.0 = 16384 (range -2.0 to
  +2.0, the ND-100 default) and a 32-bit 16.16 form (ND-500, native). Segment transforms: a 2x3
  matrix of 16.16 values (two words each, high word first).
- **Primitives** as opcodes inside the stream (not 175B function codes): polyline, polymarker,
  fill area (count, then points inline); text (bytes inline, with text precision, up vector and
  path); cell array (inline indices, or an image handle); GDP (id + points + data) with an id
  range reserved for ND's circle, ellipse and spline - numbered once ND's manual turns up - and
  one for our own.
- **Attributes and bundles:** set-attribute records in the same stream; polyline, polymarker,
  text, fill and pattern bundle tables and the colour table per workstation in sintranx. A drawn
  item keeps bundle index, individual values and aspect source flags - not resolved values - so
  changing a bundle or colour entry redraws what is there, as GKS requires. A colour field has a
  kind tag: workstation colour index, theme role, or exact RGB.
- **Clipping:** the clip rectangle (NDC) and clip flag are stream state; the workstation window
  clips again.
- **Segments:** create, close, rename, delete; transform, visibility, highlight, priority
  (fixed point 0..1), detectability, pick id; associate with or copy to a workstation, insert.
  A segment belongs to the program, not to a window (one segment can show on several
  workstations).
- **Deferral and update:** the library maps the deferral modes (ASAP, BNIG, BNIL, ASTI) to
  flushes; sintranx provides update workstation, redraw all segments and the
  regeneration-allowed flag. sintranx's own redraw (uncover, resize) keeps everything; a GKS
  regeneration drops primitives outside segments. Two separate operations.
- **Input:** logical devices keyed by (workstation, class, device number), six classes
  (locator, stroke, valuator, choice, pick, string), each with mode, echo type, echo area,
  initial value. Request = a blocking wait on one device; sample = read the current value
  without the queue; event = the 175B queue, whose fixed-size record names workstation, class
  and device, with the value fetched by a second call (as GKS's own AWAIT EVENT + GET). Queue
  overflow = the existing "lost" flag. Locator and stroke come back in NDC; pick as segment name
  plus pick id.
- **Metafile:** the versioned record stream can be written to a file as it stands; GKSM or CGM
  becomes a converter, not a new path.

## Tektronix and GKS share one drawing core

One core in integer device pixels with clipping: lines with dash patterns and phase, points,
filled rectangles, polygons, circles and ellipses, text, writing modes (overlay, erase,
complement). Front end 1: the Tektronix decoder with its own 1024x780 plane and storage-tube
behaviour. Front end 2: the 175B drawing list, replayed by sintranx onto the window. GKS is never
routed through Tektronix codes (slow, loses segments), nor Tektronix through GKS records
(complement mode and the storage tube are pixel operations). The Tektronix crosshair and the
GKS locator echo share code. A real ND GKS, if found, still runs unchanged through the Tektronix
terminal window.

**Consequence now:** `../plan-tektronix.md` step 3 (the pixel plane) and the ND circle and
filled rectangle of step 9 are written as the general drawing core, used by both.

## Function code blocks and handles

R3 gives drawing only 400-477 (octal), too small for GKS. Reserve:

| Octal | Use |
|---|---|
| 400-477 | drawing core: open drawing or pixel area, submit batch, show, clear, query |
| 1400-1477 | GKS workstation: open, close, clear, update, window/viewport, bundle and colour representations, escape, regeneration flag |
| 1500-1577 | GKS segments |
| 1600-1677 | GKS input: initialise, set mode, request, sample, await event, get event data, flush |
| 1700-1777 | GKS inquiries sintranx must answer; metafile |

The record header (R1) must allow a 32-bit payload length (a batch can be large) and a version
that also covers the stream's opcode table. A handle carries its kind (window, element, drawing
area or workstation, image); a wrong kind is refused. Segments are named by the program (GKS
integers, 32-bit, per owner), not handles; bundle and colour entries are table indices. Separate
per-owner limits for segments and drawing records (the one shared pool of 512 objects in today's
wincall.h cannot hold them).

## Rules for the 175B design

1. Drawing goes in batches: one call carries a length-prefixed stream of drawing records; never
   one call per primitive.
2. The stream has its own opcode table, separate from 175B function codes.
3. Every stream states its coordinate space (pixels or NDC) and number format (16-bit fixed,
   1.0 = 16384, or 32-bit 16.16). No floating point in any record.
4. Drawn items keep colour as kind + value (index, role or RGB) and attributes as bundle index
   + aspect flags; sintranx resolves them only when drawing.
5. sintranx keeps the drawing list and the workstation transform and redraws without the program.
6. Segments belong to the program, are named by it, can be on several drawing areas; their
   transform, visibility, highlight, priority and detectability live in sintranx.
7. Pick hit-testing is done in sintranx against stored geometry.
8. Events are fixed-size and carry (area, class, device); variable data is fetched by a second
   call; sample mode reads the current value without the queue.
9. Points and text inside a batch are inline; "address and length" applies to the batch buffer.
10. Expose redraw (sintranx's own) and GKS regeneration are separate operations.
11. Tektronix and 175B drawing share one drawing core in integer device pixels.
12. The stream format is versioned, so it can be stored as a file (the metafile) and sent over
    XMSG as it stands.
13. Blocks 400-477 and 1400-1777 are reserved for drawing and GKS.
