# Review of `analysis-tools-as-snx.md`

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Written 2026-12-11. It reviews `docs/analysis-tools-as-snx.md`, called "the analysis" below. No code was changed.

Labels:
- **VALIDATED (where)**: read in code, build files or docs on 2026-12-11.
- **NOT VALIDATED**: not checked.
- **IDEA**: a proposal, not a fact.

The review is judged against four owner requirements:
1. sintranx's modernisation.
2. sintranx may one day run as a standalone operating system on a laptop.
3. NFS and SMB shares can be mounted into its file system.
4. USB memory sticks are supported, with FAT, exFAT and maybe Unix file systems.

## 1. Short answer

The goal is right. The way there costs more than it needs to.

The analysis offers a false choice:
- "our own library", which means two builds of every tool;
- or "WASI inside sintranx", where files are handled the Unix way.

There is a third way. Put a small adapter into each `.snx` when it is built, which turns the Unix-style file calls (WASI) into monitor calls. With it:
- sintranx keeps one door;
- every file still goes through ndmonlib's one file layer;
- the source of every tool stays as it is.

For a SINTRAN user, the real ND compilers already run inside sintranx. For a sintranx that one day boots on its own, `.snx` is the strongest format, because it needs nothing from a host except memory and the door.

## 2. Claim by claim

| Claim | Result |
|---|---|
| `.snx` = WebAssembly plus custom sections; the only door is `snx.mon_call` | VALIDATED: `docs/snx-format.md`; sintranx `src/subsys/snx/snx.c` lines 554-582 refuse any other import |
| "Own library now, WASI later" | VALIDATED: `docs/snx-format.md` line 34; sintranx `src/docs/plan-native-apps.md` |
| Licences: libwasmvm MIT, ndmonlib MIT, nd-lang MIT, sintranx GPL-2 | VALIDATED: the LICENSE file in each repository; libwasmvm `README.md` line 146 |
| `snx.c` has 846 lines; `test_snx.c` exists | VALIDATED |
| The memory limit is 64 MiB | VALIDATED: sintranx `src/subsys/snx/snx.h` line 31 |
| No WASI in libwasmvm or sintranx | VALIDATED: grep |
| CI job `wasm` builds planc, npl and mac | VALIDATED: `.github/workflows/build.yml` lines 101-141. "wasi-sdk 25" and "same bytes": NOT VALIDATED |
| The VS Code extension ships only native .exe files | VALIDATED: `vscode-npl/bin/win32-x64` |
| WebAssembly in the extension only after Linux works (TODO G1) | VALIDATED: `docs/TODO.md` line 129 |
| Tables 1.3 and 1.4 (WASI imports and file calls per tool) | NOT VALIDATED |
| 150 tutorial programs pass under a node stand-in | Partly: `tools/snx/run-snx.cjs` exists; the count is NOT VALIDATED |
| The remote file client is used only by commands | VALIDATED: only `mon_command.c` uses `mon_fa_client` |
| "Can the file layer be called by name: NOT VERIFIED" | Now answered, yes: ndmonlib `include/ndmon/mon_file_table.h` exports `mon_file_open(_ex)`, `mon_file_host_read`/`write`, `mon_file_delete`, `mon_file_rename`, `mon_file_list`, `mon_file_info`, `mon_resolve_abbrev`. Whether they apply the same rights and parity as the handlers: NOT VALIDATED |

Two weak points in the analysis:
- It treats "the CI `.wasm` imports WASI" as fixed. A call the module imports can instead be supplied inside the module when it is built.
- It says the own library means "two builds of every tool". That is only true if its C interface differs from WASI.

## 3. Options

- **A. Own library over the door.** Every tool's driver is ported to it, so each tool has two kinds of file code.
- **B. WASI served by sintranx.** sintranx answers about 15 Unix-style calls itself, on top of the file layer. The CI build loads unchanged, but today's "door only" rule must change.
- **C. Adapter inside the module (IDEA, recommended).** One file, `snx-wasi.c`, supplies the WASI calls the tools use, each through `snx.mon_call`:
  - open is 50B;
  - read is 117B or 7B;
  - seek is 74B;
  - delete is 54B;
  - exit is 0B.

  Path names follow the analysis, section 6. Whether wasi-libc lets its calls be replaced this way (it may need renamed imports or a merge step) is NOT VALIDATED; it is step 1 below.
- **D. Run the real ND compilers in sintranx.** sintranx already runs them on nd100x and nd500x (commit 5cd4b15b: a sweep of 798 programs). This is exact by definition but slow (NOT MEASURED).
- **E. Link our compilers into sintranx as native commands.** This is the fastest. But there is no sandbox, so a compiler crash takes sintranx down, and the compilers become tied to the sintranx build.

| | A | B | C | D | E |
|---|---|---|---|---|---|
| Work now | medium-high | medium | low-medium | almost none | low-medium |
| Changes to sintranx | none | new calls, rule change | none | none | large |
| Builds per tool | two kinds of file code | one file | one source, two link steps | none of ours | native per host |
| Fidelity to SINTRAN files | full | depends on layer | full | is the real tool | full |
| Debugging | own layer | sintranx side | sintranx's existing door trace | ND debugger | gdb |
| Crash safety | sandboxed | sandboxed | sandboxed | emulated CPU | none |
| Speed | interpreter | interpreter | interpreter | slowest (NOT MEASURED) | fastest |
| VS Code | separate build | same file | same object files | not relevant | not relevant |
| Bare metal | survives | survives, bigger core | survives, core unchanged | survives (NOT VALIDATED) | must be rebuilt for it |

C and D work together. D gives SINTRAN users the exact tools. C gives our own tools a home in sintranx.

## 4. For and against

For:
- The compiler core does no file I/O (analysis, section 1.4).
- Programs run in a sandbox.
- One set of build outputs can serve both VS Code and sintranx.

Against:
- libwasmvm is an interpreter (`README.md` line 37), and its speed has not been measured.
- XMSG and G1 are ordered first.
- There is no SINTRAN form yet for a program's exit status.
- planc-run and the language server do not fit.

## 5. sintranx as its own operating system

What is already written:
- sintranx `src/docs/research-bootable-os.md` ("an idea, not a decision", 2026-12-04) gives three ways: a hidden Linux (weeks of work), a unikernel (months), or our own kernel (years).
- It lists what sintranx needs underneath: threads, memory, a clock, SDL3, host files, TCP and a C library.
- `os-design.md` puts every monitor call through one kernel thread.

What each option needs from the machine underneath:

| | Host file system | Threads | Dynamic loading | C toolchain on the machine | Compiles to machine code at run time |
|---|---|---|---|---|---|
| A/B/C `.snx` | none in the program | none (runs in time slices) | none | none | none: libwasmvm interprets |
| D | none in the program | the emulator's | none | none | none |
| E | through ndmonlib | sintranx's | none if linked in | needed to rebuild the image | none |

VALIDATED: libwasmvm `src/lib` uses no threads, file calls, dynamic loading or memory mapping. So a `.snx` survives moving to bare metal unchanged.

How each option fares there:
- Option C keeps the core smallest.
- With option B, the WASI calls would have to stay in the core on bare metal too.
- Native code is weakest under a unikernel or our own kernel.

## 6. Storage: folders, NDFS images, NFS, SMB, USB sticks, FAT, exFAT, ext

What the file layer does today (VALIDATED):
- `mon_file_table.c` (5593 lines) and `mon_path.c` (583 lines) work on PC folders only, with `.xat` side files.
- They make about 25 direct host calls (`fopen`, `open`, `opendir`, `stat`).
- There is no common storage interface, no NDFS-image storage and no mount table.
- Remote files exist only for commands, through the COSMOS client.

Proposal (IDEA): one storage interface inside ndmonlib's file layer, roughly open, read, write, seek, stat, readdir, delete and rename. The SINTRAN rules (rights, parity, the open-file table, name lookup) sit above it, so every kind of storage gets them for free. Behind it:
- a PC folder (today's code, moved behind the interface);
- an NDFS image (the norskdata-ndfs C library);
- NFS and SMB shares;
- remote SINTRAN through XMSG/COSMOS;
- FAT, exFAT or ext on a disc or USB stick.

The mount table is a setting, as the analysis decided in section 6.

How the tools reach files on these:
- Options A, B and C: only through the door and the file layer, so the tools need no change.
- Option D: the same, through the emulator's monitor calls.
- Option E: only if the native commands also go through the file layer.

Under a host operating system, Windows or Linux can mount NFS, SMB and USB sticks and show them to sintranx as a folder. On bare metal there is no host to mount them, so everything sits under the interface:
- NFS and SMB need a network card driver, a TCP/IP stack and a client library.
- A USB stick needs a USB host controller driver and a mass-storage driver, then a FAT or exFAT reader.

File-system code belongs in ndmonlib (MIT). Drivers belong to whatever kernel sits under sintranx.

The libraries and licences in this table are from memory, NOT VALIDATED. Each needs a check before use.

| File system | Existing code (NOT VALIDATED) | Read-only | Read-write |
|---|---|---|---|
| FAT12/16/32 | FatFs (BSD-style) | easy | easy-medium |
| exFAT | FatFs exFAT part; exfat-fuse (GPL-2) | medium | medium; check patent and licence terms |
| ext2/3/4 | lwext4 (mixed BSD and GPL) | medium | hard: journal, damage on power loss |
| NFS | libnfs (mixed LGPL and BSD) | medium | medium |
| SMB2/3 | libsmb2 (LGPL-2.1) | medium | medium, plus security |

On bare metal, read-only is much safer. Read-write needs careful writing and cache flushing, plus a way to repair damage after power is lost.

Licence limits:
- LGPL code inside MIT ndmonlib changes what ndmonlib can promise its users. Keep it in a separate library or in sintranx (GPL-2).
- GPL-2-only code (exfat-fuse) cannot go into ndmonlib.

## 7. Recommendation

Use option C for our tools and option D as the exact path for SINTRAN users. Build the storage interface inside ndmonlib as the shared base: every option needs it, and it is what lets sintranx boot on bare metal.

First three steps:
1. **Prove the adapter on npl.**
   - Link `snx-wasi.c` and check that the only import is `snx.mon_call`.
   - Run it in sintranx's test suite and compare the output with native npl.
   - Stop after one day. If it fails, fall back to option A.
2. **Settle how a program ends and starts.** Decide how a program reports failure when it ends, and how a SINTRAN command line becomes its argument list. Measure real SINTRAN first.
3. **Measure speed.** Run npl and planc, native against `.snx`, on the largest source we have.

Decisions for the owner:
1. May a `.snx` carry its own translator from Unix-style file calls to monitor calls?
2. Should sintranx itself ever accept Unix-style calls, or keep only the monitor-call door?
3. Inside sintranx, which compiler runs by default: the real ND one or ours?
4. Does this wait for XMSG and G1, or may the one-day npl test happen now?
5. Should "runs unchanged on a bare-metal sintranx" be a rule for new sintranx programs?
6. Should the storage interface go into ndmonlib now, before more file code is added?
7. On bare metal, should FAT, exFAT and ext be read-only to start with?
8. May LGPL code (NFS, SMB) be used, and where?
