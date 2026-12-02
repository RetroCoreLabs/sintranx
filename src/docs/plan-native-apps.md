# Plan: native programs, log-in, the file browser and system settings

Outstanding work only; finished items are deleted. Owner's answers of 2026-12-02 are the
source of every decision written as decided below.

Next: step 1, the default user SYSTEM and log-in from the command line.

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
| System settings | A central configuration, like the control panel: one place that holds settings such as the backdrop, what a program window does when it ends, the default user. |

## Steps, in order

### 1. The default user SYSTEM and log-in from the command line

Today every session is GUEST (ndmonlib's session default). Change: a session starts as the
desktop's user; `--user NAME [--password TEXT]` on the command line sets it; with neither,
SYSTEM. The user must be in the root's USERS.JSON, else sintranx says so and does not start
the desktop. Password check: not measured how SINTRAN III stores or checks passwords; until it
is, a given password is refused by name rather than ignored (no silent acceptance).

### 2. The kernel gateway and the native call layer

- One queue of native calls in front of the kernel thread (the same thread MON calls use);
  each call carries its caller's session. A native program never touches MonSystem, a
  MonSession or the file table itself.
- First calls, for the browser: list the users the caller may see; list a user's directories
  and files; one file's details (user, name, type, version, size in bytes and pages, rights for
  owner / friend / public, created and changed dates, the .xat side-file facts); start a
  program file in a new terminal.
- Every call answers from ndmonlib's file layer (`mon_file_table`, `mon_path`, `mon_xat`,
  `mon_file_rights`) - no host file I/O in the native programs.
- Open: a call that has no ndmonlib function yet (all users' files at once, dates) is added to
  ndmonlib by nd-lang, measured where SINTRAN III has the same thing.

### 3. Screen elements

A small set in C on SDL3: a tree, a list with columns, a text panel, a scroll bar, buttons,
selection and double-click. One theme record holds the colours, sizes and font, so the style
guide can change them later in one place. Content kind in the window manager for a native
program's window.

### 4. The file browser

Tree of users and directories on the left, files in the middle, the info box on the right.
Start menu row "File browser". Double-click on :BPUN / :PROG / :DOM / .snx starts it in a new
terminal window that stays at the @ prompt afterwards.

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
3. Where system settings are stored.
