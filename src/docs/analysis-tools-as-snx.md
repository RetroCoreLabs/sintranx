# Analysis: our compilers and tools as `.snx` programs, and POSIX calls in `.snx`

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Written 2026-12-11 for the owner. No code was changed. Two questions:

- **A.** If planc, npl, mac, ndlink, the linter and the other tools are built as WebAssembly for the VS Code
  extension, can the same builds run as `.snx` programs inside sintranx (the modern SINTRAN app), doing their
  file and terminal work through monitor calls? What would a better editor there need?
- **B.** Should `.snx` get POSIX-style calls (open, read, write, close, stat, readdir), carried out by
  sintranx on local files and on remote files over XMSG (the COSMOS file server)?

Every fact names where it was read or the command that measured it. Anything not checked is marked NOT VERIFIED.

## 1. Facts

### 1.1 What `.snx` is (decided)

| Decision | Written source |
|---|---|
| A `.snx` program is a standard WebAssembly module plus custom sections `snx.<name>` | `docs/snx-format.md`; libwasmvm `src/docs/snx-format.md` Part B |
| sintranx runs it in its own clean-room C engine, libwasmvm (MIT), paused and resumed in time slices | libwasmvm `README.md`; `docs/snx-format.md` |
| One door to SINTRAN: import `snx.mon_call(base, record)`; the record holds the monitor call number, W1, flags, then the ND-500 CALL block; sintranx carries the call out with ndmonlib (the shared C library of monitor calls) on its kernel thread | `docs/snx-format.md` |
| "Our own small library over the door; WASI later, as a second layer. Nothing of wasi-libc that a `.snx` uses may import a WASI function" | `docs/snx-format.md`; sintranx `src/docs/plan-native-apps.md` line 141 |
| REAL is IEEE in `.snx` by default; memory 64 MiB by default | `docs/snx-format.md`; sintranx `src/subsys/snx/snx.h` |

WASI is the WebAssembly System Interface: the standard set of POSIX-like calls a WebAssembly program imports
(module `wasi_snapshot_preview1`: `path_open`, `fd_read`, `fd_write`, ...).

### 1.2 What runs today

- sintranx has a `.snx` subsystem on libwasmvm (`src/subsys/snx/snx.c`, 846 lines; test suite `snx`,
  `src/tests/test_snx.c`, with three of our tutorial programs as `.snx`). The header comment in `snx.h` still
  describes the older three-number door; `snx.c` reads the call record. Only a comment.
- nd-lang builds PLANC programs as `.snx` (`tools/snx/build-snx.sh`, `runtime/planc_mon_snx.c`); gate
  `snx_tutorial`: 150 tutorial programs equal to the real compiler, under a node stand-in that serves monitor
  calls 0B and 2B only (BUGS W1).
- libwasmvm and sintranx have no WASI: `grep -i wasi` over libwasmvm `src/lib`, `src/include`, `src/addons`,
  `src/docs/PLAN.md`, `src/docs/design.md` and sintranx `src/subsys`, `src/docs/PLAN.md` finds nothing.

### 1.3 WebAssembly builds of our tools today

- CI job `wasm` (`.github/workflows/build.yml`, `tools/wasm/check-wasm.sh`) builds planc, mac, npl with
  wasi-sdk 25 and checks they write the same bytes as the native builds. They are WASI programs.
- The extension ships no WebAssembly tools yet: `vscode-npl/bin/win32-x64` holds mac.exe, npl.exe, planc.exe,
  planc-run.exe. Owner 2026-11-22: WebAssembly in the extension only after everything works on Linux
  (`docs/TODO.md` G1).
- nd100-as and nd500-as are not ours (repositories nd100-tools and pcc-nd500); not looked at here.

Measured 2026-12-11 (wasi-sdk 25, the flags of `check-wasm.sh`, a throw-away build, imports listed with node
`WebAssembly.Module.imports`):

| Tool | Builds | WASI calls it imports |
|---|---|---|
| planc (compiler, `--lint`, `--lsp`) | yes, 1.35 MB | args, environ, clock_time_get, fd_close/fdstat/prestat/read/seek/write, path_open, path_remove_directory, path_unlink_file, proc_exit |
| npl | yes, 483 KB | args, fd_*, path_open, proc_exit |
| mac | yes, 361 KB | args, environ, fd_*, path_open, proc_exit |
| ndlink | yes, 334 KB | args, fd_*, path_open, path_remove_directory, path_unlink_file, proc_exit |
| aout2brf | yes, 264 KB | as ndlink |
| brfdump | yes, 250 KB | args, fd_*, path_open, proc_exit |
| planc-run | no: `signal.h`, `termios.h` missing (links ndmonlib, starts other programs) | - |

No tool needs a directory listing, `stat` or a socket. The same `.wasm` files cannot load as `.snx` today:
they import WASI functions, which the `.snx` rule forbids.

### 1.4 How the tools do I/O in the source

grep over `src/<tool>` without test folders (2026-12-11):

| Folder | fopen | read/write calls | seek | remove | getenv | time | other |
|---|---|---|---|---|---|---|---|
| fe | 0 | 0 | 0 | 0 | 1 (`SOURCE_DATE_EPOCH`) | 1 (`fe/lexer.c`, listing date) | - |
| be-c, be-nd100, ir | 0 | 0 | 0 | 0 | 0 | 0 | - |
| be-nd500 | 0 | 0 | 0 | 0 | 1 (debug switch) | 0 | setjmp (`emit.c`) |
| driver (planc) | 2 | 4 | 0 | 1 | 0 | 0 | - |
| lint / lsp / npl_lsp | 1 / 0 / 0 | few | 0 | 0 | 0 | 0 | lsp: stdin/stdout |
| npl | 5 | 5 | 0 | 0 | 0 | 0 | `npl -` reads stdin |
| mac | 14 | 21 | 0 | 0 | 2 (`MACTRACE`) | 0 | - |
| ndlink | 4 | 7 | 3 | 5 | 0 | 0 | - |
| brf | 4 | 4 | 0 | 3 | 0 | 0 | - |
| run (planc-run) | 13 | 7 | 11 | 3 | 5 | 2 | fork, execvp, waitpid, system, socket |

The compiler core (front end and back ends) does no file I/O; the file work sits in the planc driver, npl's
main, mac, ndlink and brf.

### 1.5 Monitor calls and the file layer in ndmonlib

- Handlers exist in ndmonlib `src/handlers` for: open 50B, close 43B, byte in/out 1B/2B, block 7B/10B, file
  117B/120B, byte position 74B/75B, bytes in file 62B, delete 54B, create 221B, rename 232B, full name 256B,
  file name 273B, file indexes 274B, directory entry 244B, terminal string 161B/162B, call command 70B, exit 0B.
- Handlers whose source says "not built" or NOT_IMPLEMENTED somewhere: 1B, 66B, 67B, 104B, 144B, 151B, 200B,
  217B, 220B, 241B, 315B, 321B, 325B, 327B, 343B, 511B. Whether the missing part is what a tool needs:
  NOT VERIFIED.
- All file work goes through `src/support/mon_file_table.c` and `mon_path.c` (owner rule 2026-11-30: no host
  file I/O in handlers).
- Remote files: `src/cosmos/mon_fa_client.c` is used by the commands only (`mon_command.c`); ndmonlib BUGS M91:
  LIST-FILES and COPY-FILE with a remote name built, the rest stop by name; sintranx PLAN G3/G5 open. Opening a
  remote file from a program is not built.

### 1.6 Owner rules that bear on this

- XMSG client side open; only two XMSG kernels (ndmonlib, RetroIO); every XMSG service wanted (`CLAUDE.md`).
- NDIX only in the sintranx virtual-machine phase (owner 2026-12-04).
- "A modern OS wrapped around old ideas": map old machinery onto what we have (owner 2026-12-02).
- sintranx `src/docs/plan-editor.md`: a Notepad-like `.snx` editor, files through monitor calls with parity,
  ISO 8859-1, cut and paste, ideas from PED/LED/QED.

## 2. Path A: the tools as `.snx` over monitor calls

### 2.1 What maps

| A tool needs | SINTRAN has | Fit |
|---|---|---|
| open / create | 50B, 221B | good; names differ (2.3) |
| read / write | 117B/120B or 7B/10B (1B/2B per byte too slow) | good |
| seek / tell | 74B/75B | good |
| file size | 62B | good |
| delete on failure | 54B | good |
| messages to the terminal | 162B, 2B | good |
| exit status | 0B ends the program; no Unix exit code | gap; the right SINTRAN form NOT VERIFIED |
| arguments | the command line, one string | partial: the runtime splits it |
| environment variables | none | drop them or turn them into options |
| clock | 113B | good |
| temporary files (mac, ndlink) | 235B, 233B | NOT VERIFIED that they behave like `tmpfile` |
| directory listing | 217B (partly not built), 244B, 273B, 274B | no tool needs it today |
| start another program (planc-run) | 70B, RT programs | does not fit; becomes a mode file or a sintranx command |

### 2.2 Work per tool (estimates, NOT VERIFIED)

One small C library over the door (open/read/write/seek/close/remove, stderr, exit, time, SINTRAN names,
parity stripped, block reads), then:

- planc and npl: small (driver and main only);
- mac: small to medium;
- ndlink: medium (seeks, removes, temporary files, reads the real ND libraries);
- aout2brf and brfdump: small;
- planc-run: replaced, not ported;
- `--lsp`: skipped;
- nd100-as and nd500-as: NOT VERIFIED (other repositories).

### 2.3 Risks

- File names: `(USER)NAME:TYPE;VERSION` against `prog.mac`; the tools must write SINTRAN names, not hide a
  mapping.
- Sizes in pages; seek past the end and truncate NOT VERIFIED for ndlink.
- Parity bits in text files (`mon_parity`): strip them on read or the lexers see wrong bytes.
- Speed: every call is a trip to the kernel thread; use blocks.
- Two builds of one tool; `check-wasm.sh` proves only the WASI one.

### 2.4 A better editor

On top of sintranx `plan-editor.md`:

- run a build from a menu and wait for the end (needs the exit status);
- an error list that jumps to the line (needs the messages in a scratch file; SINTRAN has no pipe);
- colouring and outline by linking the front end into the editor (a second `.snx` build of the front end);
- several files and find across files (needs a directory listing).

## 3. Path B: POSIX (WASI) calls in `.snx`

### 3.1 What it means

sintranx serves the WASI imports beside `snx.mon_call`; the CI builds of our tools load unchanged.

### 3.2 For and against

| For | Against |
|---|---|
| The extension build and the sintranx build are the same file; one CI check proves both | A WASI program sees a Unix-like tree, not SINTRAN names, rights, reservations, parity, pages |
| WASI is the standard form; Go, Rust and C come free (the owner already said "WASI later") | Two ways into the files, unless built on one layer |
| No own stdio library to keep | WASI semantics to honour and test |
| Our tools need about 15 WASI calls, no directory listing | A remote system must be put into the path somehow |

### 3.3 Routing

Folders handed to the program: the user's SINTRAN directory (through ndmonlib's file layer); a remote system
over XMSG (the COSMOS client, not built for programs yet); a plain host folder only if the owner wants it.

### 3.4 One layer or two

- **On top (one layer):** every WASI call becomes the same file-layer routine as the monitor call; rights,
  parity, the open-file table and the clean-up when a window dies stay the same.
- **Beside (two layers):** straight to host files; faster to write, but it breaks the 2026-11-30 rule.

Only one layer fits the rules. How much of ndmonlib's file layer can be called by name today: NOT VERIFIED.

## 4. Recommendation

1. The own small library over the door (already decided); port npl first, then planc, mac and ndlink; a gate
   per tool comparing the `.snx` output with the native one.
2. Settle the exit status and the argument passing early.
3. Remote file opening for programs in ndmonlib (the COSMOS client behind 50B), in the sintranx plan (G5).
4. WASI later, as decided, and only on top of the file layer.
5. The editor's build menu and error list after 1 and 2 work.

## 5. Decisions only the owner can make

1. Which comes first: our own file library over the monitor door (decided 2026-12-04), or WASI now? The first
   is faithful to SINTRAN but means two builds of every tool; WASI gives one file for VS Code and sintranx but
   treats files the Unix way.
2. When WASI comes, must it go through the same SINTRAN file rules as ND programs (one file layer), or may it
   reach host folders directly?
3. May a `.snx` program see plain host folders at all?
4. How does a finished program tell the next step that it failed, since SINTRAN has no Unix exit code?
5. Should the compilers inside sintranx accept only SINTRAN file names, or host paths too?
6. Is a build family inside sintranx wanted before the VS Code WebAssembly work (TODO G1), or after?
7. Is the editor's build menu and error list part of the editor plan now, or later?

## 6. POSIX paths in sintranx (owner decisions 2026-12-11)

The POSIX (WASI) door goes into ndmonlib's one file layer, beside the MON door, never around it.
How a SINTRAN file looks as a POSIX path:

| Decision | What it means |
|---|---|
| One true name, full tree | `/DIR/PACK-ONE/USER/FILE.EXT` for `(PACK-ONE:USER)FILE:EXT`; remote `/REMOTE/D100/PACK-ONE/USER/FILE.EXT` for `D100.(PACK-ONE:USER)FILE:EXT`. `getcwd`, `readdir` and error messages always give this form. |
| Short forms on top | `~/FILE.EXT` (own user, main pack), `/USER/FILE.EXT` (main pack), a bare `FILE.EXT` in the current directory. |
| Abbreviations | Resolved the SINTRAN way: the file layer looks the name up as SINTRAN does and finds the file's full name; the program then works on, and is told, the full name. |
| Mount points, as on Unix | Packs, disk images and remote systems are mounted into one tree. Examples: a SINTRAN pack at `/DIR/PACK-ONE`, an NDFS hard-disk image at `/mnt/hdd/HDD1.IMG`, a floppy image at `/mnt/floppy/FLOPP1.IMG`, a remote system at `/REMOTE/D100`. The layout is flexible and modern: where things are mounted is a setting, not fixed in code. |
| Type and version | The last `.` of the last part is the type (`:`). The newest version by default; `FILE.EXT;2` names an older one. |
| Case and length | Shown in upper case, any case accepted. A name too long for SINTRAN is refused ("name too long"), never cut. |

Still to measure before building: that ndmonlib's file layer can be called from such a door; what it
uses as storage today; how `stat` and `readdir` map onto SINTRAN's file fields; whether a SINTRAN
name may contain a `.` (if so, it needs an escape in a path); how a mounted NDFS image and SINTRAN's
own pack directories (ENTER-DIRECTORY) relate.
