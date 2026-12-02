# Plan: a text editor as a native sintranx program

Outstanding work only; finished items are deleted.

**Next:** now (owner, 2026-12-02), before the graphics library: first the window call's menu bar,
text area and dialogs (W8, only these), then E1.

## What the owner asked for (2026-12-02)

- A native (.snx) program for editing text files, as simple as Windows Notepad, with visual
  menus: File (New, Open, Save, Save as, Exit), Edit (Cut, Copy, Paste, Select all, Find).
- Files are read and written **through monitor calls, with parity** - the same path an ND
  program takes, so SINTRAN's file rights, reservations and parity flags apply.
- Text is shown as **8-bit ISO 8859-1**, as decided for the window call
  (`window-call-design.md` section 8).
- Cut and paste included.
- Learn from ND's own editors (PED, LED, QED) how they keep and save changes.

## What PED, LED and QED do (manuals in NDInsight `Reference-Manuals/`)

| Editor | What it does | Source |
|---|---|---|
| PED | Asks "Save edited text to <file> (Y/N)" before any command that would lose the buffer | ND-60.121.4, section "Save edited text..." (line 1006) |
| PED | Keeps the text in the terminal's scratch file (file 100); after an abort or exit, `@PED @` recovers it, unless file 100 was used since | ND-60.121.4 section 2.6 |
| LED | The same recovery: `@LED @` reads back the scratch file; must be the first thing done; each terminal has its own scratch file | ND-60.266.2, "Error recovery" (line 895) |
| LED | Asks whether to save before EXIT | ND-60.266.2 line 483 |
| LED | UPDATE-FILE: like READ-FILE, but holds exclusive access to the file until LED exits | ND-60.266.2 line 1589 |
| QED | Nothing kept: the text is lost if not written with W before a new program starts | ND-60.031.04 lines 209, 433 |

What we take: ask before losing unsaved text (PED, LED); hold the file reserved while it is
open for editing (LED UPDATE-FILE); a recovery copy that survives a crash (PED, LED).

## Steps

### E1. File in and out through the monitor calls

- Open with the caller's rights through ndmonlib's file layer (the same open check a MON call
  gets); reserve the file while it is open for editing, as LED UPDATE-FILE does; a refused open
  or reservation is shown with SINTRAN's own error text.
- Read: bytes as the monitor calls give them: a flagged file (`"ndfs.parity": true` in its .xat)
  is plain text on the host and the call **adds** even parity in bit 7, a raw file is read as it
  is (ndmonlib `docs/parity.md`, `mon_file_table.h`). So the editor, like an ND program, takes bit
  7 off what it reads and puts even parity on what it writes; a byte with odd parity written to a
  flagged file takes the flag off the file.
- Save: written back through the same calls, so a flagged file keeps its flag. **To check
  first:** how a monitor call makes a file shorter when the new text is shorter than the old
  (the SINTRAN way to set the end of file); measured on lane 2 by nd-lang if ndmonlib has no
  call for it yet. No host file I/O in the editor.
- Line ends: SINTRAN text files end lines with CR LF or CR; read both, write what the file had
  (to check on real files from the disc images before deciding the default for a new file).

### E2. Characters: 7-bit file, 8-bit window

- Shown as ISO 8859-1. Bytes 0-127 from the file are translated through a **national variant**
  (international, Norwegian, Swedish, German, ...): for Norwegian `[ \ ] { | }` become
  `Æ Ø Å æ ø å` on screen and back on save. The variant comes from the user's setting and the View menu (decided below).
- A character the variant cannot write in 7 bits is refused on save, by name and with its
  line and column - never replaced silently.

### E3. The window

Built on the window call (MON 175B) as a native program, so it is the first real user of the
element kinds the call does not have yet (`plan-native-apps.md` W8). The window has maximise
and minimise buttons beside the close box (owner, 2026-12-02), and is resizable. Elements: a menu bar, a multi-line
text area (sintranx edits it, as decided for text fields), a file dialog (users and
directories the caller may see, from the native door), a yes/no box, a status line (file name,
line, column, "changed").

### E4. Cut, copy, paste

The sintranx clipboard (`plan-native-apps.md` OS part 11): Ctrl+X, Ctrl+C, Ctrl+V and the Edit
menu; text copied to and from the host clipboard through SDL, translated between ISO 8859-1
and UTF-8 there. Undo of the last change (Ctrl+Z), at least one step.

### E5. Safety

- Unsaved text: asked before New, Open, Exit and closing the window (PED, LED).
- A recovery copy written to the user's scratch file while editing, offered on the next start
  after a crash (PED and LED's `@`).
- The program's process record frees the reservation and the window when the editor ends or
  crashes.

### E6. Start and tests

- Start menu row "Text editor"; in the file browser, double-click on a text file (:SYMB, :TEXT,
  :PLNC, ...) opens it in the editor.
- Tests: read and save round trip on flagged and raw files (bytes equal); a Norwegian file
  read and saved unchanged; a refused character named; a file opened by another program
  refused by its reservation; the recovery copy after a killed editor; cut and paste through
  the clipboard; all driven through the MCP server, no desktop automation.

## Depends on

- W2 (the rebuilt window call) and W8 (menu bar, text area, dialogs): the editor is built after
  them, on 175B (owner, 2026-12-02).
- The `.snx` format (step 6 of `plan-native-apps.md`); until then the editor is a native
  program inside sintranx, like the file browser.

## Decided (owner, 2026-12-02)

- National variant: each user has a default in their settings; a View menu switches it for the
  open file and redraws. Not stored with the file.
- Built after W2 and the menus / text area / dialogs of the window call, not before.
- Maximise and minimise buttons on the editor window.
