# Analysis: sintranx as an operating system

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

POSIX in the base, one kernel, many kinds of storage, three kinds of program.

Written 2026-12-11. This is planning only: no code was changed. It follows on from `docs/analysis-tools-as-snx.md` and `docs/analysis-tools-as-snx-review.md`.

**Labels used below:**
- **VALIDATED (where)** means it was read in the code or docs on 2026-12-11.
- **NOT VALIDATED** means it was not checked: memory, general knowledge or judgement.
- **IDEA** means a proposal, not a fact.

## 0. Short answer

The owner's direction fits what is already built:
- one kernel thread runs every system call;
- one file layer;
- one door for `.snx` programs.

The biggest gap is underneath the SINTRAN rules, not above them. Today ndmonlib's file layer:
- calls the host computer's files directly;
- has no shared storage interface and no mount table;
- cannot read NDFS disc images yet.

So the first real work is a **storage interface plus a mount table in the kernel**. POSIX, NFS, SMB, USB sticks and bare metal all hang off that one piece.

POSIX in the base is a good choice if it is a second front door into the **same** file layer. It is a bad choice if it becomes a second route around the file layer.

## 1. Facts this report rests on

| Fact | Label |
|---|---|
| sintranx is GPL-2. ndmonlib, libwasmvm and norskdata-ndfs are MIT. | VALIDATED: the LICENSE files |
| Every monitor call runs on one kernel thread. A program's thread puts the call in a queue and waits for the answer. | VALIDATED: sintranx `src/docs/os-design.md`; `src/kernel/kernel.h` |
| One ndmonlib and one SINTRAN core for every console, user and machine | VALIDATED: `os-design.md` |
| A `.snx` program may import only `snx.mon_call`; anything else is refused | VALIDATED: sintranx `src/subsys/snx/snx.c` lines 553-582 |
| libwasmvm runs WebAssembly 2.0 paused and resumed in time slices, each program in its own checked memory | VALIDATED: libwasmvm `README.md` |
| libwasmvm's engine uses no threads, file calls, dynamic loading or memory mapping | VALIDATED: grep in `src/lib` |
| Neither libwasmvm nor sintranx has any WASI | VALIDATED: grep |
| ndmonlib's file layer works only on PC folders, with `.xat` side files (small files next to each file that hold its SINTRAN fields) | VALIDATED: `src/support/mon_file_table.c` (5593 lines), `mon_path.c` (583 lines) |
| Those two files call host file functions directly | VALIDATED: about 70 lines match the host file functions |
| ndmonlib reads no NDFS images today; the plan is ENTER-DIRECTORY with `.IMG` images through norskdata-ndfs | VALIDATED: sintranx `src/docs/PLAN.md` I1, I6, I8; `plan-directories.md` |
| The owner wants images read-write, with users matched by name, not by number | VALIDATED: `plan-directories.md` |
| norskdata-ndfs reads and writes NDFS images, parity included. Versions before 0.0.5 damaged real SINTRAN discs on write. | VALIDATED: norskdata-ndfs `README.md` |
| The file layer can already be called by name (delete, rename, list, info, short-name lookup, copy, path translation) | VALIDATED: ndmonlib `include/ndmon/mon_file_table.h`, `mon_path.h` |
| Whether those named functions apply the same rights checks as the monitor-call handlers | NOT VALIDATED |
| ndmonlib holds the XMSG kernel and the COSMOS file client, but opens no network connections itself. The connections sit in sintranx `src/net/`. | VALIDATED: read and grep |
| The COSMOS file client is used only by the commands; a program cannot open a remote file | VALIDATED |
| Run libraries: nd100x `src/ndmon/nd100_run.h` (one :PROG or :BPUN, one CPU per program); nd500x `src/mon/nd500_run.h` (one :DOM) | VALIDATED |
| A hidden-Linux boot was tried in QEMU (an emulated PC): sintranx came up as the only program, drawing straight to the graphics card; keys and mouse worked; files lived only in memory | VALIDATED: sintranx `src/docs/research-bootable-os.md` |
| "Mounts" is an OS part not yet asked for | VALIDATED: `plan-native-apps.md`, item 12 |
| Owner's POSIX path form: `/DIR/PACK/USER/FILE.EXT`, `/REMOTE/SYS/...`, `~/`, `/mnt/...`; a name too long is refused, never cut | VALIDATED: `docs/analysis-tools-as-snx.md` section 6 |

## 2. The layered picture

```mermaid
flowchart TB
  subgraph P["Programs"]
    P1["ND-100 programs<br/>:PROG, :BPUN on nd100x"]
    P2["ND-500 programs<br/>:DOM on nd500x"]
    P3[".snx programs<br/>WebAssembly on libwasmvm"]
    P4["Native sintranx apps"]
  end
  subgraph F["Front doors"]
    F1["SINTRAN monitor calls<br/>ndmonlib"]
    F2["POSIX face<br/>WASI preview 1 for .snx"]
  end
  subgraph K["sintranx kernel"]
    K0["Kernel queue + kernel thread"]
    K1["SINTRAN rules: users, rights,<br/>reservations, parity, open files, names"]
    K2["Mount table"]
    K3["Storage interface"]
    K4["Threads and scheduling"]
    K5["Network clients:<br/>XMSG/COSMOS, NFS, SMB"]
  end
  subgraph S["Storage back ends"]
    S1["PC folder + .xat"]
    S2["NDFS image"]
    S3["FAT / exFAT / ext<br/>disc or USB stick"]
    S4["NFS share"]
    S5["SMB share"]
    S6["Remote SINTRAN (COSMOS)"]
  end
  subgraph H["Underneath"]
    H1["Today: Linux/Windows + SDL3"]
    H2["Later: hidden Linux,<br/>unikernel or own kernel"]
  end
  P1 --> F1
  P2 --> F1
  P3 --> F1
  P3 --> F2
  P4 --> F1
  P4 --> F2
  F1 --> K0
  F2 --> K0
  K0 --> K1 --> K2 --> K3
  K3 --> S1
  K3 --> S2
  K3 --> S3
  K3 --> S4
  K3 --> S5
  K3 --> S6
  S4 --> K5
  S5 --> K5
  S6 --> K5
  K4 --- K0
  K5 --> H1
  K5 --> H2
  S1 --> H1
  S3 --> H1
  S3 --> H2
```

How to read it, from top to bottom:

1. **Programs.** ND programs run on emulated CPUs, `.snx` programs in the WebAssembly engine, and native apps on the host CPU.

2. **Front doors.** These are the two ways a program asks the system for something:
   - the SINTRAN monitor calls, which exist;
   - a POSIX face (IDEA). "POSIX" is the Unix standard set of calls: open a file, read it, list a folder, and so on. "WASI preview 1" is the WebAssembly copy of a POSIX subset.

   Both doors only translate. They turn a request into one kernel job.

3. **The kernel.** It runs one job at a time.
   - The SINTRAN rules part checks who asks and what they may do. It exists in ndmonlib.
   - The mount table says which storage holds a name. It is not built.
   - The storage interface is the small set of operations every kind of storage offers. It is not built.
   - The network clients sit in the kernel, not in ndmonlib (the owner's rule).

4. **Storage back ends.** These are one small piece of code per kind of storage.

5. **Underneath.** Today this is the host OS plus SDL3. Later it is one of the three ways to boot (section 6).

Open question: is "the kernel" the sintranx C code, or ndmonlib's core records plus sintranx? The SINTRAN rules live in ndmonlib (MIT), and the kernel thread lives in sintranx (GPL-2). See section 9.

## 3. POSIX in the base

### 3.1 What it would mean concretely (IDEA; call names NOT VALIDATED)

| Group | Calls | WASI preview 1 | Maps onto |
|---|---|---|---|
| Files | open, close, read, write, lseek, fsync, ftruncate | `path_open`, `fd_close`, `fd_read`, `fd_write`, `fd_seek`, `fd_sync`, `fd_filestat_set_size` | the open-file table, block read and write, byte position |
| File facts | stat, fstat, utimes | `path_filestat_get`, `fd_filestat_get` | file info: size, dates, owner |
| Folders | mkdir, rmdir, readdir, rename, unlink | `path_create_directory`, `fd_readdir`, `path_rename`, `path_unlink_file` | directory lists, delete (54B), rename (232B) |
| Rights | access, chmod (limited) | WASI has no real rights model | SINTRAN's owner/friend/public access word, never Unix modes |
| Process | exit, args, environment; spawn later | `proc_exit`, `args_get`, `environ_get` | 0B ends a program; the command line |
| Time | clock, sleep | `clock_time_get`, `poll_oneoff` | the core clock |
| Threads | pthread | not in preview 1 | later, if ever |
| Sockets | socket, connect | very limited in preview 1 | the kernel's network part; later |

A sensible first set is files, file facts, folders, exit, arguments and time. Our own tools import about 15 WASI functions (from the analysis; the measurement is NOT VALIDATED).

### 3.2 One file system, one mount table, one set of rights

The POSIX face never touches storage itself. Each call becomes the same kernel job a monitor call uses:
- **One open-file table.** Reservations, "file in use" and clean-up stay the same.
- **One mount table.** POSIX paths and SINTRAN names resolve through the same table.
- **One set of rights.** The SINTRAN user and the access word.

**Can a SINTRAN name and a POSIX path name the same file?** Yes:

| SINTRAN name | POSIX path |
|---|---|
| `(PACK-ONE:RONNY)PROG:SYMB` | `/DIR/PACK-ONE/RONNY/PROG.SYMB` |
| on another system, D100 | `/REMOTE/D100/PACK-ONE/RONNY/PROG.SYMB` |
| own user, main pack | `~/PROG.SYMB` |

Both forms go through one name parser into one internal name, then one lookup. Short forms are resolved the SINTRAN way.

Still to measure before building:
- whether a SINTRAN name may contain a `.`;
- how stat and readdir fields map onto SINTRAN's file fields;
- the version suffix.

Host folders under `/mnt/...` may hold names SINTRAN cannot write. That is an owner decision (section 9).

### 3.3 Pros and cons

| | POSIX in the base | Monitor calls only |
|---|---|---|
| Outside programs (C, Rust, Go via wasi-sdk) | load with little or no change | each needs a port |
| Our tools | the CI WebAssembly builds load unchanged | a second file layer in each tool |
| SINTRAN fidelity | the same, if every call goes through the file layer | full |
| Kernel size | bigger: about 20-30 more entry points (NOT VALIDATED) | smallest |
| Two vocabularies | yes; the meanings must match | no |
| Bare metal | the POSIX face moves with the kernel | nothing extra |
| Native sintranx apps | get a familiar interface | native door only |
| Risk | a second path around the rules, if anyone takes the shortcut | none new |

## 4. `.snx` and WebAssembly: reaching both faces

**Today (VALIDATED).** One import, `snx.mon_call`, carried out on the kernel thread.

**The "translator inside the program" (IDEA, from the review).** A small C file linked into each of our tools provides the WASI functions inside the program, and each calls the monitor-call door. sintranx stays unchanged, but the mapping is copied into every program. Whether wasi-libc allows this is NOT VALIDATED.

**POSIX in the base for `.snx` (IDEA).** sintranx serves the WASI imports itself, next to `snx.mon_call`. The "one import" rule becomes "one door plus the WASI list". libwasmvm's import table already takes a list (VALIDATED in `snx.c`).

| | Translator inside the program | POSIX served by the kernel |
|---|---|---|
| Where the mapping lives | in every program | once, in the kernel |
| A fix | rebuild every program | fix the kernel once |
| Owner's "POSIX as an OS service" | does not meet it | meets it |
| Native and non-WASM programs | no POSIX | the same POSIX |
| Programs built elsewhere | must be re-linked | load as they are |
| Calls monitor calls lack | not possible | call the file layer directly |

Conclusion: POSIX in the base matches what the owner asked for, and is the better design for programs not built by us.

## 5. ND-100 and ND-500 programs

| | As an SDL app (today) | On bare metal |
|---|---|---|
| ND-100 | one CPU per program on its own thread; monitor calls on the kernel queue (VALIDATED) | unchanged C; needs threads and a clock |
| ND-500 | stage, place, run, release (VALIDATED) | the same |
| POSIX | not needed: they speak SINTRAN | not needed |

The emulators only see monitor calls, so the design choice does not affect them. Two things must hold:
1. The storage change keeps the same answers, codes and pages. The nd-lang probes and lane-2 measurements guard this.
2. Anything in nd100x or nd500x that opens host files directly must also go through the kernel on bare metal. `nd100_run_load(path, ...)` takes a host path (VALIDATED), which points to a direct host open. This must be checked.

## 6. Native OS on x86 and ARM

| | A. Hidden small Linux | B. Unikernel | C. Our own kernel |
|---|---|---|---|
| What boots | minimal Linux, sintranx the only program | sintranx plus a library kernel in one image | our kernel, sintranx on top |
| Proven | booted in QEMU on x86 (VALIDATED) | nothing | nothing |
| x86 and ARM | Linux on both; ARM laptops vary (NOT VALIDATED) | depends (NOT VALIDATED) | everything twice |
| Screen | SDL3 KMSDRM, as tried | new SDL3 frame-buffer back end | the same |
| Network | Linux | limited | own drivers plus lwIP or similar |
| Storage | Linux drivers and file systems | virtio disc only, in practice | own AHCI/NVMe/USB drivers plus libraries |
| USB sticks | Linux | unlikely | XHCI and mass-storage drivers |
| Work (NOT VALIDATED) | weeks | months | years |

**Where WebAssembly helps.** A `.snx` file contains no machine code, so the same file runs on x86 and ARM and on all three ways. Only sintranx, ndmonlib, the emulators and libwasmvm are compiled per CPU. ND programs travel the same way, as emulated machine code.

**What this means for storage.** Under A, Linux can do the mounts. Under B and C, nothing does. To keep C possible, put the clients and file systems behind the kernel's storage interface **now**, and use Linux's mounts only as an extra "host folder" back end (IDEA, owner decision).

## 7. Storage and servers

### 7.1 The kernel's storage interface (IDEA)

The interface is about 12 operations, each with a mount and a path:
- open, close, read at an offset, write at an offset, set size, flush;
- stat, readdir, mkdir, rmdir, delete, rename;
- plus "space free" and "read-only?".

Each back end says which SINTRAN fields it keeps. NDFS images keep them natively; the others use `.xat` side files, as today.

The mount table is a list of mount point, back end, settings, owner and read-only flag, held in a settings file under the SINTRAN root. Mounting needs SYSTEM or the image's owner.

The SINTRAN rules sit above the interface, so every back end gets them for free.

The first step is pure moving: today's ~70 host calls become the "PC folder" back end, with every existing test unchanged.

### 7.2 FAT, exFAT, ext read-write: the risks

| Risk | Where | What reduces it (IDEA) |
|---|---|---|
| A power cut damages the table or a folder | FAT, exFAT | write the data, then the folder entry, then the table, flushing at each step; a "dirty" flag; check on mount |
| A stick pulled without eject | USB | write-through for metadata; a "safe to remove" step; flush when idle |
| The ext journal is not replayed, or is written wrong | ext3/4 | refuse a volume whose journal needs a replay; start with ext2-style writes |
| Two writers on one image | images, folders | lock on mount |
| Library bugs | all | norskdata-ndfs already had one (VALIDATED); a test corpus per back end; Linux fsck in CI after write tests |
| Name rules (8.3 names, case) | FAT | "refuse, never cut" |
| SINTRAN fields lost by host copies | non-NDFS | document it; COPY-FILE carries the `.xat` |

The owner chose read-write from the start. The safe way is read-write behind these steps, plus a test corpus that fails loudly.

### 7.3 NFS, SMB and COSMOS as kernel clients

- **COSMOS/XMSG.** The protocol code is in ndmonlib, and the connections are in sintranx (VALIDATED). The owner's rule "ndmonlib never holds network clients" means one of two things, which is an owner decision:
  - **(a)** move the COSMOS file client (and perhaps the XMSG kernel) to the kernel side;
  - **(b)** keep only the connections out of ndmonlib, which is already true.
- **NFS and SMB.** Each is a storage back end in the kernel, with its own thread so a slow server never holds the kernel thread.
- **Credentials.** Kept in a SYSTEM-only file. Mounting needs SYSTEM.

### 7.4 Licences and candidate libraries

**Licences.** LGPL code may go into GPL-2 sintranx, but not into MIT ndmonlib (NOT VALIDATED as legal advice). GPL-3-only code cannot go into GPL-2 sintranx.

| Need | Candidate | Licence (NOT VALIDATED unless marked) | Notes |
|---|---|---|---|
| NDFS images | norskdata-ndfs | MIT (VALIDATED) | read-write exists; partial writes still planned (PLAN I1) |
| FAT, exFAT | FatFs | BSD-style | small; exFAT patent status NOT VALIDATED |
| exFAT alternative | libexfat | GPL-2 | sintranx side only |
| ext2/3/4 | lwext4 | mixed BSD/GPL | journal support NOT VALIDATED |
| NFS | libnfs | LGPL/BSD | user space |
| SMB2/3 | libsmb2 | LGPL-2.1 | user space |
| TCP/IP on bare metal | lwIP | BSD | ways B and C only |
| C library on bare metal | newlib, mlibc | mixed | way C only |

## 8. Choices, risks and order of work

### 8.1 Where POSIX lives

| | In the base (owner) | Translator in each `.snx` | No POSIX |
|---|---|---|---|
| Pros | one mapping; outside programs load unchanged; native apps get it | sintranx unchanged | smallest |
| Cons | bigger kernel; two vocabularies to keep in step | the owner rejected it; a fix means rebuilding every program | every tool ported by hand |

### 8.2 Where the storage interface lives

| | Inside ndmonlib (MIT) | In sintranx (GPL-2) |
|---|---|---|
| Pros | nd100x and nd500x shell modes see mounts too; one copy | LGPL clients sit next to it |
| Cons | LGPL back ends must live outside, so it needs a plug-in hook | the emulators' shell modes would not see mounts |

**Middle way (IDEA).** Define the interface in ndmonlib, together with the PC-folder and NDFS back ends (both MIT). sintranx registers its NFS, SMB, FAT and ext back ends at start.

### 8.3 The way to boot

| | Hidden Linux | Unikernel | Own kernel |
|---|---|---|---|
| Pros | proven in QEMU; all drivers; ARM possible | small image | full control |
| Cons | Linux underneath; ARM laptops vary | no graphics; VMs only | years; drivers for every laptop |

### 8.4 Linux mounts or our own clients, under the hidden Linux

| | Linux mounts, shown as folders | Our clients behind the interface |
|---|---|---|
| Pros | fastest; mature code | the same code later under our own kernel; sintranx decides rights |
| Cons | lost again on the way to our own kernel | more work now |

### 8.5 Risks

1. The storage refactor changes a monitor-call answer. Guard: every test, probe and e2e run before and after.
2. The POSIX face drifts from the monitor calls. Guard: tests that do the same work through both doors.
3. Write damage (section 7.2).
4. A slow server holds the kernel thread. Guard: park the call; a thread per back end.
5. Licences.
6. ARM laptop boot support (NOT VALIDATED).
7. libwasmvm speed has not been measured.
8. Time drawn away from XMSG and the agreed phase order.

### 8.6 Rough order of work (IDEA)

1. Measure what the ND loaders open directly on the host. List every host call outside SDL.
2. Storage interface, step 1: move the folder code behind it with no behaviour change.
3. Mount table plus NDFS back end (PLAN I1, I6, I8).
4. POSIX path parser in the file layer.
5. POSIX face for native apps, then WASI preview 1 in `snx.c`. First test: an unchanged npl build runs.
6. COSMOS file access for programs (PLAN G5) at `/REMOTE/...`.
7. FAT/exFAT with safe writes, then NFS and SMB, then ext.
8. A hidden-Linux image with a real disc and a USB stick; then ARM.
9. Only then: unikernel or own-kernel research.

## 9. Decisions left for the owner

1. **What counts as "the kernel".** Should the storage interface and mount table live in ndmonlib, in sintranx, or the middle way: the interface in ndmonlib, with network back ends plugged in from sintranx?
2. **The COSMOS file client and XMSG.** Do they move out of ndmonlib, or is "ndmonlib opens no connections" (already true) enough?
3. **Under the hidden Linux:** Linux mounts, or our own clients behind the interface?
4. **Host names SINTRAN cannot write:** POSIX only, or refused everywhere?
5. **WASI for `.snx`:** accept the standard WASI imports next to `snx.mon_call`?
6. **POSIX groups first:** files, folders, time and exit only, or process start and sockets too?
7. **ARM:** which laptop or board is the target?
8. **Licences:** may LGPL network libraries and a GPL-2 exFAT library be used on the sintranx side?
