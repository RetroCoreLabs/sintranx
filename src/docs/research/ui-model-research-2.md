# MON 175B window call, second round: more drawing for native programs, and byte order

Research only, no code or repo changes. The owner has already decided: text is passed by address and
length, and elements nest from the start.

**Marks used:** **[file:line]** = I read it in that file this session. **[own knowledge]** = not
checked this session. **[judgement]** = my own opinion. **[UNVERIFIED]** = I have not been able to
check it.

Repository paths: sintranx = WSL `~/repos/sintranx`, ndmonlib = `~/repos/ndmonlib`,
nd500x = `~/repos/nd500x`. NDInsight = `the NDInsight repository` (named, not located, when quoted).

---

# Part 2 first: byte order (facts)

## ND-100

- **16-bit words, word addressed.** "A double word is a 32 bit number which occupies two consecutive
  locations (n, n + 1)" - NDInsight `Reference-Manuals/ND-06.014.2A EN ND-100 Reference Manual.md:3856`.
- **Bytes in a word: the left (high) byte comes first.** "when two bytes are packed into a word, the
  even byte address points to the left half of the word" - same manual, line 3823 (NORD-10/S manual
  says the same, `Reference-Manuals/10/ND-06.008.01 NORD-10-S Reference Manual.md:891`).
- **32-bit values: high word first.** "A double word is always referred to by the address of its most
  significant part ... the most significant part is contained in the A register and the least
  significant in the D register", with a picture of the most significant half at n and the least at
  n + 1 - same manual, lines 3858-3866.
- **ndmonlib does the same.** `include/ndmon/mon_calling.h:31-32`: "a byte string starts on a word and
  its first byte is the left (high) half of the word". `src/core/mon_calling.c:43-66`: `mon_area_put`
  builds each word as `(src[k] << 8) | src[k+1]`, and `mon_area_get` takes `w >> 8` as the first byte.
  The ND-100 callbacks read and write 16-bit words by word address (`mon_calling.h:38-39`).
- So an ND-100 record in memory, read as a run of bytes, is **big-endian**: high byte first, and high
  word first for 32-bit values.

## ND-500

- **Byte addressed.** ndmonlib's ND-500 side has `read_byte`, `read_halfword` (16 bit) and `read_word`
  (32 bit), all on a 32-bit byte address (`include/ndmon/mon_types.h:83-88`). The `MonArea` comment says
  "ND-500: a byte address" (`mon_calling.h:47-48`).
- **Lowest address holds the most significant byte.** nd500x `src/mon/nd500_mon_glue.c:85-87`: "Read
  32-bit word (big-endian on ND-500)", reading the byte at the lowest address into bits 31-24; the same
  for 16-bit at lines 184 and 202. ndmonlib `mon_types.h`, comment above `read_phys_word`: "Word access is
  big-endian, matching ND-500 memory order."
  **Caveat [UNVERIFIED]:** this is what the emulator does. I did not find a sentence in an ND-500 manual
  in NDInsight that states the byte order outright. Supporting evidence: ND-500 code and the ND-100 share
  memory through the 5MPM, with "ND-500 byte address = (nd100_word << 1) - private" (`mon_types.h`,
  comment above `read_phys_word`). For an ND-100 word and the ND-500 bytes at the same place to agree,
  both must be big-endian, and the ND-500 compilers run on lane 2 against real ND-100 SINTRAN, which
  would fail if they did not.
- **Alignment: none required.** The ND-5000 hardware description says "The CPU architecture is byte
  oriented ... Two cache accesses must be done if unaligned data is encountered" and describes the logic
  that joins the two halves - NDInsight `Reference-Manuals/500/ND-05.020.01 EN ND-5000 Hardware
  Description.md:1755-1757`. That is the ND-5000. For the original ND-500, nd500x
  `src/ndbus/ndbus_pool.h:158` says "An UNALIGNED reference stays a byte at a time, as before and as on
  the hardware" - an emulator comment, not a manual **[ND-500 manual statement UNVERIFIED]**.
  Unaligned access is allowed but slower; aligning fields is still wise.

## Where they actually differ

Not in byte order: both are big-endian. They differ in:

1. **Addressing unit.** ND-100: a word address (16 bits, word count). ND-500: a byte address (32 bits).
   A pointer in a record means a different thing on each CPU.
2. **Address width.** ND-100 addresses fit 16 bits; ND-500 needs 32.
3. **Natural integer.** ND-100 INTEGER is 16 bits; ND-500 is 32 bits **[own knowledge, not checked in a
   manual this session]**.
4. **Odd byte positions.** ND-100 cannot start a byte string on an odd byte through word access
   (`mon_calling.h:31`); ND-500 can.

## Answer: one wire layout or one per CPU?

**One layout, defined as bytes, big-endian, every field on an even offset, 32-bit fields on offsets that
are a multiple of 4.** [judgement, based on the facts above]

- The ND-100 reads it as words, high byte first; the ND-500 reads the same bytes at byte addresses. Same
  bytes in memory, no conversion difference except how the service fetches them (words versus bytes),
  which ndmonlib's `MonArea` already hides (`mon_calling.h:44-48`).
- **32-bit fields on the ND-100 are two words, high word first** - exactly the ND-100's own double word
  (manual lines 3856-3866), so a PLANC INTEGER4 / NPL double word / MAC LDD loads it directly
  **[the PLANC/NPL type names are own knowledge, not checked]**.
- **Addresses in a record** (the text buffer pointer) are the only per-CPU field: one 32-bit field whose
  meaning is "word address" from an ND-100 caller and "byte address" from an ND-500 caller. The service
  knows which CPU the caller is on. Lengths are always in bytes.
- Handles stay 16 bits (fits one ND-100 word); sizes, colours, times are 32-bit fields.
- **Native programs:** the SDK gives a C struct and helper functions; the native door converts big-endian
  to host order. Native calls could skip conversion, but then two layouts must be kept right, and a
  native record could not be sent over XMSG as it is. Cost of converting a 64-byte record is tiny
  [judgement].
- **XMSG:** the record bytes are the message body as they stand; only the address field is replaced by
  "payload follows". ND machines already exchange big-endian words over XMSG (nd500x
  `src/ndbus/ndbus_testproto.h:34`, "All payload words are big-endian" - that file is a test protocol,
  so this is only a hint).

**Decision for the owner (plain words):** Should every program - ND-100, ND-500 and native - lay out the
call record as the same bytes in the ND's own order (high byte first, 32-bit numbers as high word then
low word)? Yes means one description of the record, one set of tests, and messages from other machines
need no change; native programs pay a small conversion in the SDK. No means native programs use the
host computer's own order: slightly faster native calls, but two layouts to keep in step and a
conversion step before anything goes over XMSG. **Recommended: yes, one ND-order layout.**

---

# Part 1: should native programs draw far more?

## What the sintranx docs already say

- A native program "IS a SINTRAN program: a program record in its session ... under the user's rights and
  quotas, stopped by ABORT" (sintranx `src/docs/plan-native-apps.md`, Decided table, row "A native program
  in SINTRAN").
- How a .snx runs is still open: in the sintranx process as a shared library, its own host process, or a
  sandboxed byte code such as WebAssembly (`plan-native-apps.md`, "Open questions" item 1). It names a
  browser build (WASM) with no host processes. **This choice decides how much drawing power is safe**, so
  Part 1 depends on it.
- The UI is drawn by sintranx on the UI thread with SDL3; programs run on the kernel thread or their own
  thread (sintranx `src/win/wincall.h`, comment on threads at the top).

## Options for the drawing area

| Option | What the program does | Cost | Safety |
|---|---|---|---|
| A. Kept list of drawing steps (the GKS-style canvas from round 1) | sends lines, boxes, text, images as small records; sintranx keeps and redraws them | cheap for ND-100; poor for games or many changing pixels | full: every step checked |
| B. Pixel surface | owns a block of pixels (for example 32-bit RGBA); writes into it; calls "show these rectangles" | native: shared memory, near no copy. Emulated: the changed rows are copied out of guest memory on each "show", slow for big areas | good: sintranx only reads bytes; size checked against quota |
| C. Rich 2D calls (SDL-like: textures, blending, clipping, transforms) as more request codes | many requests per frame | fine for native, too many MON calls per frame for emulated | full: each call checked; the service holds the textures |
| D. GPU access (shaders, the program's own rendering through SDL3's GPU API or OpenGL/Vulkan) | program runs its own graphics code on the GPU | biggest power; a lot of work; does not exist in a browser build; ties the interface to one GPU API | weakest: a bad shader or driver bug can hang the GPU or the desktop; shaders must be checked [own knowledge that SDL3 has a GPU API; UNVERIFIED this session] |

## How it stays one interface

[judgement]
- **Feature groups, asked for.** The version query (function 0, round 1) lists feature groups. Add:
  `canvas-steps` (A), `pixel-surface` (B), `rich-2d` (C), `gpu` (D, later, maybe never).
- **Same call, same record, for every CPU.** An ND-100 program may create a pixel surface too; the service
  limits its size (for example by the program's memory and a quota) and copies only on "show". It is
  slower, not different.
- **Only the way the bytes move differs.** For a native program the surface may be shared memory (no copy);
  for an emulated program it is a buffer in its own memory, copied on "show". The program cannot tell the
  difference except by speed.
- **GPU is outside the common interface.** If ever added, it is a separate feature group that only native
  programs can get, granted per program, and must never be needed for a normal app.

## Safety

[judgement, built on the plan's "it IS a SINTRAN program" rule]
- Every surface, texture and image counts against the program's limits (the plan already has per-user
  limits on windows and native memory, `plan-native-apps.md` "OS parts" item 13) and is freed when the
  program ends (Decided table, "What a program owns").
- Shared memory for a native surface: sintranx maps it; the program never gets a pointer into sintranx's
  own data. With the in-process (shared library) way of running .snx, nothing protects sintranx from a bad
  program anyway (`plan-native-apps.md` open question 1 says so), so drawing rules do not change that risk.
- A program draws only into its own windows; it cannot read other windows' pixels (no screen grab) unless
  a later right allows it.
- The UI thread never waits for a program: "show" hands over a finished picture; a program that never
  shows just has an old picture.

## Recommendation

[judgement]
1. **Stage 5 (drawing): both A and B**, as two element kinds: a step-list canvas (good for ND programs and
   simple charts) and a pixel surface (good for images, emulator screens, games, anything a native
   program renders itself, with its own library inside its own memory). B gives native programs almost
   everything "their own fast rendering" needs, without giving them the GPU.
2. **C later, only as needed**, as more request codes in the drawing range.
3. **D not now.** Revisit after the .snx running decision; if .snx programs run as separate processes or in
   a sandbox, GPU access is a much bigger safety question.
4. Design now: reserve the feature bits and the code range; make "show these rectangles" part of the
   surface from day one.

## Decision for the owner (plain words)

Should native programs be able to get a block of pixels of their own to draw into freely (fast, they can
use any drawing library inside the program), while ND-100 and ND-500 programs get the same thing but
slower, because their pixels are copied each time they show a new picture? Direct use of the graphics card
by programs is left out for now, because one faulty program could freeze the whole desktop and it would not
work in a browser build. **Recommended: yes to the pixel block for all, no to the graphics card for now.**
