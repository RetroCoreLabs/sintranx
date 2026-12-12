# Where the COSMOS file client and the XMSG kernel should live

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Architecture analysis, written 2026-12-11. This is planning only: no code was changed.

Checked at these commits: ndmonlib `5031138`, libxmsg `f1a95e0`, sintranx `294d83a`, nd-lang `59f0660f`.

**Proof words used below:**
- **VALIDATED (where)**: read in the code at that place.
- **DOC**: a comment or document says so, and it was not checked further.
- **NOT VALIDATED**: a guess or an inference.

## 0. Terms

- **XMSG kernel**: the part of SINTRAN that owns XMSG ports, message buffers, queues, port addresses and the XROUT name and route tables. MON 200B, 512B and 513B call it.
- **Wire side**: getting a message to another machine. This is HDLC framing, LAPB (the link protocol), datagram numbering and acknowledgements. In libxmsg this part is the "node".
- **COSMOS file client / server**: the file-access conversation (reserve, open, read block, close, release) with `*FA-SERVER` on another machine.
- **Host**: the program ndmonlib runs inside. There are three: sintranx, nd100x/nd500x in shell mode, and a future bare-metal sintranx.
- **Kernel thread**: sintranx's single thread that runs every MON call in turn.
- **Pump**: a loop that reads incoming bytes and ticks the link until a job is done.

## 1. Today's layering

```mermaid
flowchart TB
  subgraph SX["sintranx (GPL-2)"]
    KT["Kernel thread<br/>runs every MON call, one at a time"]
    XL["net/xlink.c<br/>own thread, every 20 ms<br/>queues a poll on the kernel thread"]
    FA_S["cosmos/fa.c<br/>file server service after each kernel call"]
  end
  subgraph NM["ndmonlib (MIT)"]
    D200["200B / 512B / 513B door"]
    K["mon_xmsg.c + mon_xrout.c<br/>THE XMSG kernel"]
    NET["mon_xmsg_net.c<br/>one libxmsg node per link"]
    FAC["mon_fa_client.c<br/>remote LIST-FILES / COPY-FILE<br/>BLOCKING loop, 10 min limit"]
    FAV["mon_fa_service.c<br/>*FA-SERVER on the file layer"]
    FT["mon_file_table.c<br/>file layer"]
  end
  subgraph LX["libxmsg (MIT)"]
    NODE["xmsg node, LAPB, HDLC"]
    COS["libcosmos: fa_client, fa_server"]
    TCP["libxmsg_tcp: owns the TCP socket"]
    KF["kernel/ folder: PLANNED ONLY"]
  end
  XL --> KT
  KT --> D200 --> K
  K --> NET --> NODE
  NODE --> TCP
  KT --> FAC -->|straight to the node,<br/>bypasses the port table| NODE
  FAC --> COS
  FA_S --> FAV --> COS
  FAV --> FT
```

| Item | Owner today | Proof |
|---|---|---|
| TCP sockets | libxmsg `libxmsg_tcp/xmsg_tcp.c`, called only by sintranx | VALIDATED. ndmonlib makes no socket, thread or address-lookup calls (grep) |
| Threads | sintranx: the kernel thread, plus one link thread per link | VALIDATED: `xlink.c:375-412` |
| Time | The host. sintranx passes the time in; ndmonlib keeps no timer of its own | VALIDATED |
| Waking a wait-for-message | ndmonlib `mon_xmsg_wait`, on the program's thread, checking every 2 ms | DOC: `mon_xmsg.h:200-225` |
| XMSG ports, buffers, XROUT | ndmonlib `mon_xmsg.c` (1454 lines), `mon_xrout.c` (1163 lines) | VALIDATED |
| Per-link state | ndmonlib `mon_xmsg_net.c` (652 lines) on a libxmsg node | VALIDATED |
| COSMOS client protocol | libxmsg `libcosmos/fa/fa_client.c`, MIT | VALIDATED |
| COSMOS client sessions and the command side | ndmonlib `mon_fa_client.c` (473 lines). It runs a blocking loop with a 10-minute limit | VALIDATED: lines 197-215, 311-322 |
| Where that loop runs | **On the sintranx kernel thread** | VALIDATED: `xlink.c:196-235` |
| COSMOS file server | ndmonlib `mon_fa_service.c`. It does not block | VALIDATED |
| The client and the kernel's port table | The client goes straight to the node and bypasses the port table | DOC: `mon_fa_client.h` |
| nd100x/nd500x shell modes | No network link and no COSMOS host. XMSG there is local only | VALIDATED (grep) |
| nd500x NDIX XMSG stand-in | `nd500x/src/cpu/nd500_xmsg.c`, outside ndmonlib | VALIDATED that it exists; not read |
| "Kernel folder in libxmsg" | Decided and planned, not built (`extras/PLAN-KERNEL-LAYER.md`) | VALIDATED |
| RetroIO (the C# twin) | Its kernel sends remote messages through a separate sink interface. Its COSMOS client is offered to the system as a **file source** (`CosmosFileSource : IFileSource`) | VALIDATED: file headers |

**The main defect found.** A remote LIST-FILES or COPY-FILE in sintranx holds the one kernel thread for as long as the server takes, up to 10 minutes. Meanwhile every MON call from every other user and program waits. This is VALIDATED from the code path above, but was not measured on a running sintranx.

## 2. What a correct split means

| Kind | What it is | Owner | Why |
|---|---|---|---|
| Protocol state | XMSG kernel tables, per-link state, COSMOS conversation steps | Shared MIT code that knows nothing of its host: libxmsg, wrapped by ndmonlib | Every host needs the same behaviour, matching RetroIO. It can be tested with no sockets |
| SINTRAN door | Registers, task numbers, command text, error numbers, file rights | ndmonlib | It is SINTRAN, shared by all hosts |
| Transport | Bytes to a TCP peer, an HDLC card, later an Ethernet driver | A host-chosen helper (`libxmsg_tcp` today) | It depends on the host OS |
| OS resources | Threads, the clock, waiting and waking, the mount table and VFS, credentials | The host | Each host has its own |

**The rule that follows.** Protocol code never opens a socket, never sleeps and never loops waiting. It takes bytes and the time in, and gives back "send these bytes", "this task can wake" and "this job is done".

The libxmsg node, libcosmos, ndmonlib's XMSG kernel and `mon_xmsg_net.c` all follow the rule. **Only `mon_fa_client.c` breaks it.**

## 3. The options

- **Option 1: keep both in ndmonlib.** This is roughly today, plus the non-blocking fix.
- **Option 2a: move them into sintranx (GPL-2).**
- **Option 2b: move them into libxmsg.** The kernel goes into the planned kernel folder. ndmonlib keeps the SINTRAN door.
- **Option 3 (recommended): 2b, plus one host-services table, plus COSMOS as a file-system back end.**
  - **The table.** ndmonlib defines one table of host functions: send bytes on a link, the time now, wake a task, start a job off the kernel thread. Pieces of it already exist.
  - **Non-blocking client.** The COSMOS client becomes a job the kernel steps without waiting, and the waiting moves to the program's own thread.
  - **Hosts.** sintranx fills the table. The shell modes fill it or get a clean stop. Bare metal fills it with its own driver.
  - **Programs.** Later, COSMOS machines are mounted as a file-system back end, the way RetroIO's `CosmosFileSource` works.

| | Option 1 | Option 2a | Option 2b | Option 3 |
|---|---|---|---|---|
| Licence | MIT | GPL-2: MIT users lose it | MIT | MIT protocol code; GPL-2 only for wiring |
| Testable without sockets | yes | only inside sintranx | yes | yes |
| Shell modes | local only | lose it | same as today | can gain remote access, or a clean stop |
| Bare metal | fine once the loop is gone | tied to SDL/sintranx | fine | fine: only the table is new per host |
| Kernel thread safety | broken today until fixed | depends on the rewrite | broken until fixed | fixed by design |
| Code moved | none | ~3,050 + ~1,100 lines into GPL | ~3,050 kernel lines into libxmsg (already planned) | as 2b, plus a small table |
| Risk to working XMSG and COSMOS | lowest | high | medium | medium, in steps behind tests |
| Matches RetroIO | partly | no | the kernel matches | yes |
| Fits the owner's rules | yes | conflicts with "sintranx only wires" | yes | yes |

Option 2a is not recommended.

## 4. Recommendation and order

**Recommendation: Option 3.** Protocol state stays MIT and host-free: in ndmonlib first, then in libxmsg's kernel folder. ndmonlib keeps the SINTRAN door. The sintranx kernel owns sockets, threads, the clock and the VFS, and talks to ndmonlib through one table.

Order. Each step starts with a test that fails first, and existing tests stay green.

1. **Fix the kernel-thread hold first.** The COSMOS client becomes a stepped job, and the program waits on its own thread. Test: a second console's MON call is answered while a remote LIST-FILES waits on a quiet server.
2. **The host-services table** (sintranx PLAN F1, steps 1-2).
3. **Send the COSMOS client through the kernel's port table.** Measure real SINTRAN first (NOT VALIDATED that it works this way).
4. **Move the kernel into libxmsg's kernel folder** (PLAN F8). This waits for the chat to run end to end, and for the owner's go.
5. **COSMOS as a file back end** (PLAN G5).
6. **Optional:** a small host loop for the shell modes.

## 5. Decisions for the owner

1. **Fix first?** Today a remote LIST-FILES or COPY-FILE can freeze every other user for up to 10 minutes.
2. **"Only one XMSG kernel, in ndmonlib":** after the move, the one C copy lives in libxmsg and ndmonlib wraps it. Is that what is meant?
3. **Where the directory and mount table lives:** sintranx (the owner's answer of 2026-12-11), ndmonlib (`plan-directories.md` §5), or the middle way?
4. **Remote files in shell mode:** add a small host loop, or a clear "not available" stop?
5. **The nd500x NDIX XMSG stand-in:** should it use the shared kernel later?
