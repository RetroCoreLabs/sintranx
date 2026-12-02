# Plan: native programs, log-in, the file browser and system settings

Outstanding work only; finished items are deleted. Owner's answers of 2026-12-02 are the
source of every decision written as decided below.

Next: W2, rebuild the window call to src/docs/window-call-design.md (confirmed by the owner
2026-12-02). Also open: which national variants a terminal can show (check RetroTerm).

## What the owner asked for (2026-12-02)

- A start menu that grows: "New terminal" first, then a visual file browser. (The menu is now
  one table of rows in `src/app/main.c`; a program is one row.)
- The file browser is a **native sintranx program**: it runs on the host CPU like the shell,
  not on an emulated ND-100 or ND-500, talks to the sintranx kernel, is fast, and uses screen
  elements SINTRAN III never had.
- It shows every user and every file and directory **its user has the right to see**; a click
  on a file shows its details in an info box on the right (rights, size, owner, more); a
  double-click on a program file starts it in a new terminal window.
- Native programs live in the file system as files of their own type, `.snx` (name open to a
  better convention), built outside with an SDK and run inside. The loader recognises every
  binary format - :BPUN, :PROG, :DOM, .snx - and hands each to its machine (ND-100, ND-500,
  sintranx itself).
- A log-in before the desktop, and user identities for the window and for telnet/ssh users.
- A central system configuration, like the Windows control panel.

## Decided

| Question | Decision |
|---|---|
| How native programs reach the kernel | A **native call layer**: a C interface for native programs (list users, list a user's files, file details, start a program, ...). Many native programs run at once, so their calls go through **one kernel gateway**: a queue in front of the kernel thread, so no native program can damage the kernel's records directly. Every call is checked against the caller's user with ndmonlib's own rights checks, the same as a MON call. |
| Which user a native program runs as | The user of the session it runs in. Every session gets an identity: the main window's user from the log-in, each telnet/ssh user their own. **SYSTEM is the default user until the log-in exists.** |
| Log-in | First thing on start, before the desktop: a log-in screen with user name and password in the middle and a warm, colourful backdrop (configurable later, like Windows 11). A shortcut for now: user and optional password on the command line (auto log-in). |
| Screen elements | Our own, simple for now, written so the look can change once the UI style guide exists (colours, sizes and fonts in one place, not in each element). |
| After a program started from the browser ends | The window stays open at the @ prompt. Later a system setting (stay / close). |
| A native program in SINTRAN (2026-12-02) | It IS a SINTRAN program: a program record in its session (a background program of its terminal, or an RT program when it has none), in SINTRAN's program lists and the task manager, under the user's rights and quotas, stopped by ABORT. One new field: the machine it runs on (ND-100, ND-500, native). |
| What desktop actions need (2026-12-02) | SINTRAN file rights only: seeing a file needs read, deleting needs delete, under the owner / friend / public rules, the same check a MON call gets. System actions (shut down, make users, install for everyone) need SYSTEM. No per-app permission list. |
| Messages between programs (2026-12-02) | XMSG, local part first (named ports, send, receive, wait) inside sintranx; native and emulated programs and later the VMs all use it. The owner lifted the XMSG hold for this. |
| Where settings and logs live (2026-12-02) | As SINTRAN files: system settings owned by SYSTEM (all read, SYSTEM writes), each user's settings in their own directory, the system and audit logs the same way; file rights decide who changes what. |
| Windows and UI for every program (2026-12-02) | A kernel interface like the MON calls: windows, screen elements and their events (mouse, keys, close) through ONE new monitor call number with a function code saying which job, as XMSG's 200B works. ND-100, ND-500 and native programs use the same call; the native door's calls move under it. The number: MON 175B (UserDef5), chosen 2026-12-02. SINTRAN reserves 170B-177B for user-written calls; 175B has no handler in the K, L and M tables read from the carved images, and no product file or kernel code found calls it (NDInsight ND-60.128.5 and the release notes). 170B-174B are taken (COSMOS X.25 uses 170B-173B), the ND-500 code for 415B calls 176B, Telex installs 177B. Its description lives in NDInsight Developer/MON/calls/175B_UserDef5.yaml (emulation block: usage, and that the implementation is here); every change to the call - a function code, an argument record, an event - updates that file in the same piece of work. Limits: TPS reserves the range when installed; not yet checked on a running machine, nor called from an ND-500 program - nd-lang measures both on lane 2. |
| What a program owns (2026-12-02) | A sintranx process record per running program keeps everything it holds: memory, open files, windows, screen elements, event queue. When the program ends (normally, aborted or crashed) every one of them is released, and its windows close at once. |
| Window call design (2026-12-02) | Research: src/docs/research/ui-model-research.md. Decided: text is passed by address and length, not inside the record; elements nest from the start (every element has a parent, a window or a container). Decided after a second round (src/docs/research/ui-model-research-2.md): one record layout for every program, native ones too - ND order, high byte first, 32-bit values as two words high word first; a buffer address is a word address from an ND-100 program and a byte address from an ND-500 one, lengths always in bytes. Every program may get a pixel area it draws into and shows (shared with no copy for native programs, copied for ND programs) plus a kept list of drawing steps sintranx redraws; fuller drawing calls later when needed; no direct graphics card use for now. sintranx edits text input fields itself and tells the program when the text changed or Enter was pressed. Elements use theme colour roles; exact colours are allowed where a program needs them, and drawing areas always take exact colours. GKS: src/docs/research/gks-support.md, gks-tests.md. |
| GKS in the window call (2026-12-02) | src/docs/research/gks-in-the-window-call.md: what 175B must allow now so GKS fits later. Decided: segments and mouse-picking live in sintranx (it stores the shapes, redraws by itself, picks locally); Tektronix step 3 is written as the one shared drawing core. Numbers in drawing records (research/floats/, the same drawing run on the real ND-100, ND-500 and the host gave identical fixed-point numbers): fixed point only, never floats; two forms, 16-bit (1.0 = 16384) and 32-bit 16.16; a value too big for its form is refused with a named error, never clamped. The float-to-fixed conversion (rounding to nearest) lives in a graphics library per machine, with the record helpers, the drawing batch buffer and later the GKS layer: one description of every routine in sintranx, three builds - native in C (sintranx SDK), ND-100 and ND-500 as linkable ND library files (BRF / NRF) from one PLANC source, built with the real compilers - and one shared test program proving all three give the same records byte for byte. Segment names: as the GKS standard fixes it, the program chooses the name (CREATE SEGMENT takes it as its argument; FORTRAN binding GCRSG(SGNA)) and sintranx files it per program (taken from how GKS is documented, e.g. NCAR GKS; the ISO 7942 text itself is not read). |
| GKS and Tektronix (2026-12-02) | Hunt for ND GKS first (ND 210753 GKS 2D for ND-500, manuals ND-65.019.1 and ND-65.020.1). Searched, not found: research/gks-hunt.md (what was covered; ndwiki and bitsavers lists still to be read by hand). GKS implementation waits (owner); only its fit in the window call is settled now. The terminal window learns Tektronix 4010/4014 graphics now, ported from RetroTerm, which already has it. If we write GKS calls of our own: FORTRAN first, the ISO set only; ND extras when the manual shows how ND defined them. |
| Windows from other machines (2026-12-02) | Yes, later, on top: once local XMSG exists, a remote program's window requests arrive as XMSG messages and go through the same call and rights checks. |
| System settings | A central configuration, like the control panel: one place that holds settings such as the backdrop, what a program window does when it ends, the default user. |

## Steps, in order

### W. The window call (MON 175B) - the main track

What exists: `src/win/wincall` (one record, six function codes, ownership, limits, event
queues, waits), the desktop showing program windows, the native "Window demo"; all a first
version, written before the decisions above. Outstanding:

- **W1. The full design** - one document, from `research/ui-model-research.md`,
  `ui-model-research-2.md`, `gks-in-the-window-call.md`, `floats/` and the decisions above:
  the record header (function, size, version, status; 32-bit payload length), the version and
  feature query (function 0), function code blocks per area (drawing 400-477, GKS 1400-1777
  reserved), the record layout in ND byte order by word offsets, text by address and length,
  handles with their kind, nested elements, the event record and the wait (timeout, kinds),
  the drawing stream (its own opcode table, coordinate space, 16-bit and 16.16 fixed point,
  colour kind + value, bundles), pixel areas, segments and picking in sintranx, limits per
  program, refusal of unknown codes and bits. Shown to the owner before code changes.
- **W2. Rebuild `wincall` to the design**, tests first; the six first functions moved into
  their blocks; the window demo and its tests follow.
- **W3. The process record** that owns a program's windows, elements, queues and pixel areas
  (and later memory and files), freed when the program ends (decided above); owner numbers come
  from it instead of the desktop's counter.
- **W4. ND programs reach the call** - waits on nd-lang (agent started 2026-12-02): the
  ndmonlib host hook for an ND-100 entry, confirmation that a host may `mon_register` 175B for
  the ND-500, the name of the "wait requested" hook, and the lane-2 measurement of what 175B
  does today (ND-100 background program, ND-500 CALLG). Then the copy-in/copy-out of the
  record from ND memory (word addresses on the ND-100, byte addresses on the ND-500) and the
  175B YAML `calling:` block.
  Done by nd-lang 2026-12-02: the ND-100 host hook (ndmonlib e8c55be) and the lane-2
  measurement; the wait of a call's own is in ndmonlib ce1fcb5 (`ndmon/mon_wait.h`, `mon_request_wait`);
  the glue is in nd500x d3f6bf8 (+ b1b0119) and nd100x ff3e311 (+ ec6d261), pushed; sintranx
  moves its submodule pins to them in W4. nd100x ec6d261 also ends a program on an illegal
  instruction with SINTRAN's "ERROR 24 ... ILLEGAL INSTRUCTION" line (ND100_RUN_MON_STOP). Rules from nd-lang: read the queue counter in the same
  locked look that found no event; to stop, set stop_flag FIRST, then change the counter and
  wake; pass mon_glue with mon_handler; on a retry use wait_left_ms as the new timeout. **ND-100 background
  programs must be able to do UI through 175B** (owner, 2026-12-02): a W4 test runs a
  background program (started from a terminal) that opens a window, gets a click and closes.
  **The same for ND-500 programs** (owner, 2026-12-02): 175B registered with `mon_register`,
  and the same test as an ND-500 program started from a terminal.
- **W5. The graphics library**, one description, three builds: native C (SDK), ND-100 and
  ND-500 from one PLANC source with the real compilers; float-to-fixed rounding to nearest,
  too-big values refused; record helpers; the drawing batch buffer. One shared test program
  proves the three give the same records byte for byte.
- **W6. First ND programs using windows**: the window demo in PLANC on the ND-100 and ND-500,
  driven by tests (a click through the MCP server, ABORT while waiting).
- **W7. The drawing core** shared with Tektronix (`plan-tektronix.md` step 3), then the
  drawing stream and pixel areas on top of it.
- **W8. Later, in stages** (research/ui-model-research.md section 6): more element kinds,
  layout, text fields (sintranx edits), menus and dialogs, images, clipboard, GKS workstation
  service, windows from other machines over XMSG.
- **W9. After VM support exists** (whole SINTRAN III systems booted in nd100x/nd500x inside
  sintranx): programs inside a VM must
  reach the window call too, so the VM forwards MON 175B to sintranx (owner, 2026-12-02).
  - **nd100x as a VM:** the real SINTRAN in the VM answers monitor calls, not ndmonlib, so
    nd100x needs a compiled-in hook for exactly this call that hands it out to sintranx. The
    booted SINTRAN must also know 175B as a valid call: the untested L07 patch and its open
    points are in `research/mon-175b-in-sintran-vm.md`.
  - **nd500x as a VM:** the owner's assumption is that nd500x always goes through ndmonlib, so
    175B reaches sintranx with no extra hook. **Unverified:** inside a booted SINTRAN, an
    ND-500 program's monitor calls may go to the real SINTRAN on the ND-100 side (the 5MPM
    link) instead; to be checked when VM support is built, before relying on it.
  - Who may forward: only the VM's own sintranx; the window's owner is the VM's program, with
    the same ownership and limits as any program.
- **Kept in step:** every change to the call updates NDInsight
  `Developer/MON/calls/175B_UserDef5.yaml` in the same piece of work. Two 175B commits there
  are local; NDInsight is pushed only when the owner says so, after `git merge origin/main`.

### E. A text editor (native)

Its own plan: `plan-editor.md` (owner, 2026-12-02): Notepad-like, menus, files through the
monitor calls with parity, ISO 8859-1 on screen, cut and paste.

### 2. The kernel gateway and the native call layer - what is left

Built: the native door (`src/native/native.h`): users, files, rights, file details, every call
a job on the kernel thread. Left: "start a program file" as a door call (the browser goes
through the desktop today); the door's calls move under MON 175B's function codes (decided
above) once W1 has the blocks.

### 3. Screen elements - what is left

Built: the theme record, a list with a title, a text panel. Left: a tree, a list with
columns, a scroll bar; these become 175B element kinds in W8 rather than browser-only code.

### 4. The file browser - what is left

Built: users, files, the details box (owner, rights, size, pages, dates, times opened),
double-click starts :PROG / :BPUN / :DOM in a new terminal. Left: users and directories as a
tree; .snx files once step 6 exists; a test that the terminal stays at the @ prompt after the
program ends.

### 5. One loader for every binary format

`sx_program_kind` today knows .DOM from the rest by its name. To do: recognise each format by
its content where it has a mark (BPUN's preamble, the :PROG header, the domain header, the .snx
header), and hand it to nd100x, nd500x or the native loader.

### 6. The native program format `.snx` and its SDK

To be designed; the questions that decide it are below. Whatever the format, it carries a mark
and a version, the entry point, and what the program needs from the kernel.

### 7. The log-in screen

User name and password in the middle of the screen, a warm colourful backdrop; replaces the
command-line shortcut as the normal way in. Telnet/ssh users get the same identity model.

### 8. System settings

One settings store (where: open - a file under the SINTRAN root is the first candidate) and a
settings window in the start menu. First settings: the backdrop, what a program window does
when its program ends, the default user.

## Open questions for the owner (to be asked when the step is reached)

1. **How a .snx program runs.** (a) Loaded into the sintranx process as a shared library:
   fastest and simplest, but a bad .snx can crash all of sintranx, whatever the gateway does.
   (b) A host process of its own talking to the gateway over a socket: a crash takes only that
   program down; slower calls, and no host processes in the browser build (WASM). (c) A
   sandboxed byte code (for example WebAssembly) run by sintranx: safe and the same file on
   every host CPU, but slower and a bigger job. The answer decides the format.
2. The name and suffix for native programs (`.snx` or another).

## OS parts not asked for yet (planner, 2026-12-02)

Each built on SINTRAN III's own model. Order after the steps above, roughly as listed:

1. **Crash wrapper:** a fault in a native program ends that program only and frees its files and
   reservations as ABORT does; watchdogs log a kernel call that takes too long and offer "end
   program" for a hung window.
2. **Native call table:** versioned, new calls only at the end; a `.snx` states the oldest
   version it needs. Handles are small numbers into the session's own table (never pointers);
   calls answer through the gateway without holding the kernel thread (BUGS S6).
3. **Events:** one queue a program (keys, mouse, window closed, file changed, log-in), sent as
   XMSG letters, each checked against the receiver's rights; notices in a corner of the desktop.
4. **Audit log:** log-ins, failed passwords, rights changes, program starts as another user,
   shutdowns; read by SYSTEM only.
5. **Boot order:** kernel, file system and images, settings, the start-up mode file as SYSTEM
   (starts RT programs: print, batch, telnet), log-in screen, desktop, the user's log-in mode
   file. A failing step names itself on a text screen.
6. **Packages:** an archive of `.snx` files, a manifest and an install mode file, installed the
   way SINTRAN products are (a product user, pages, start menu rows); for everyone needs SYSTEM.
7. **Batch and timed jobs:** SINTRAN's batch queue and the RT time queue, not a new scheduler.
8. **Scripts:** the SINTRAN command language and mode files, extended as XCOM did (measure XCOM
   first).
9. **Remote log-in:** telnet, then ssh; each line a terminal with its own session and log-in;
   what SINTRAN does with a hung-up user's programs is to be measured.
10. **Printing:** a print server as an RT program over SINTRAN spool queues; out to PDF, a host
    printer or a VM's line printer.
11. **Clipboard and drag-and-drop:** paste into terminal programs as typed keys; a dragged file
    passes its SINTRAN name and is opened with the receiver's rights.
12. **Mounts:** host folders, disk and floppy images, later COSMOS directories, all as SINTRAN
    directories; mounting needs SYSTEM or the image's owner.
13. **Limits:** page quotas as now, plus per-user limits on sessions, programs, windows and
    native memory in USERS.JSON; a refusal names the limit.
14. **Clock:** the core clock follows the host clock, time zone in settings; setting it needs
    SYSTEM; a VM may run a shifted clock.
15. **Shutdown:** warn sessions, close programs with a time limit, flush files, save window
    layouts; a restart brings back layouts and settings, not running programs.
16. **SDK and debugging:** the call-table header, a build template, a packager, a test kernel;
    the MCP server lists native programs, their handles and queues.

Still open for the owner: how a `.snx` runs (question 1 above, which is also how much a crash
takes down), batch on SINTRAN's queue or a new scheduler, what survives a restart, and whether
remote users get the same limits from the start.
