# Plan: a text editor as a native sintranx program

Outstanding work only; finished items are deleted.

**Next:** E4 (clipboard and undo) or E2 (national variants). Open, edit and save of 7-bit text is
built (`native/nativetext.h`, `apps/editor.h`); the menus have no Cut, Copy, Paste or Undo yet.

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

### E1. File in and out: what is left

- The file is held open with access code 2 while it is edited, which keeps out only opens of the
  same session: ndmonlib has no check between sessions (BUGS S17). Until it has, a save refuses
  when the file is no longer what was opened.
- A save writes in place (sequential write open, the one whose close sets the length): the file
  layer has no "replace when complete". A failed write puts the old text back; a crash of
  sintranx in the middle of a save can leave the file half written.
- Refused by name: a raw file whose bytes do not show if they have parity (saving text that
  would differ), line ends of more than one kind, control characters other than TAB, over 1 MiB,
  a new file in another user's directory, a scratch file, a version in the name.
- A file the user may read but not write cannot be opened: a read only open is not built.

### E2. Characters: 7-bit file, 8-bit window

- Shown as ISO 8859-1. Bytes 0-127 from the file are translated through a **national variant**
  (international, Norwegian, Swedish, German, ...): for Norwegian `[ \ ] { | }` become
  `Æ Ø Å æ ø å` on screen and back on save. The variant comes from the user's setting and the View menu (decided below).
- A character the variant cannot write in 7 bits is refused on save, by name and with its
  line and column - never replaced silently.

### E4. Cut, copy, paste

The sintranx clipboard (`plan-native-apps.md` OS part 11): Ctrl+X, Ctrl+C, Ctrl+V and the Edit
menu; text copied to and from the host clipboard through SDL, translated between ISO 8859-1
and UTF-8 there. Undo of the last change (Ctrl+Z), at least one step.

### E5. Safety

- Closing sintranx itself stops the editors without asking: unsaved text is lost.
- A recovery copy written to the user's scratch file while editing, offered on the next start
  after a crash (PED and LED's `@`).

### E6. Start and tests

- Which more file types open in the editor from the file browser (now :SYMB, :TEXT, :PLNC).
- Tests: a Norwegian file read and saved unchanged; a file opened by another program refused by
  its reservation (S17); the recovery copy after a killed editor; cut and paste through the
  clipboard; the editor driven through the MCP server (it has no tools for mouse and keys on a
  program window; the tests use the window call service).

## Depends on

- The `.snx` format (step 6 of `plan-native-apps.md`); until then the editor is a native
  program inside sintranx, like the file browser.

## Decided (owner, 2026-12-02)

- National variant: each user has a default in their settings; a View menu switches it for the
  open file and redraws. Not stored with the file.
