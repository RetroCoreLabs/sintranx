# Plan: one XMSG C library in two layers

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Next: nothing moves. This is a plan for the owner to read and answer (section 8). No XMSG code moves
without his go, and not before the chat runs end to end on sintranx (section 6).

Written 2026-12-09 from the code at these commits (read only, nothing changed):
ndmonlib `da95443` (its own repository), libxmsg as pinned in ndmonlib `6c47e5a` (the libxmsg
checkout is 25 commits further, `fd9fb36`), nd500x `a9868cb` (last change of `src/cpu/nd500_xmsg.c`),
sintranx `f343677` (pins ndmonlib `e5c9951`), nd-lang (this repository; pins ndmonlib `c811217`),
RetroIO `e3a2fa20`. Line numbers below are at those commits.

Proof words: **read** = seen in the code at file:line; **NOT VALIDATED** = a guess or a claim from a
comment or a doc, not checked in code or on a machine.

## 1. The owner's decisions this plan follows

- One C library in two layers. The **kernel layer**: ports, messages, XROUT names, taken out of
  ndmonlib and freed of SINTRAN details. The **wire layer** = libxmsg: HDLC framing, LAPB, the node,
  the wire format; its parts `src/libhdlc` and `src/libcosmos`.
- ndmonlib wraps the kernel for MON 200B, 512B and 513B. nd500x's NDIX stand-in
  (`src/cpu/nd500_xmsg.c`) and nd-lang's host server (`runtime/ndlibxmsg`) use it.
- A microcontroller build is only an idea: reusable if it falls out, no details.
- Owners: ndmonlib belongs to the sintranx session; libxmsg belongs entirely to the hdlcgw session;
  nd-lang never edits either. Each change goes to the owner as a request with the measurement and
  the test that should pass. sintranx only wires libraries together; a TCP transport for
  HDLC-over-TCP goes into a library.
- Only one XMSG kernel each exists: ndmonlib (C) and RetroIO (C#). Align with RetroIO; on a
  difference, real SINTRAN on lane 2 decides.
- Relayed from the sintranx session: XMSG code moves only after the chat runs end to end on
  sintranx; until then new XMSG code stays in ndmonlib, written so it can be lifted out.

## 2. What exists today, file by file

### 2.1 ndmonlib (owner: sintranx session)

| File | Lines | What it is |
|---|---|---|
| `include/ndmon/mon_xmsg.h` | 482 | the kernel's interface: function codes, option bits, errors, ports, messages, send, receive, XROUT names, the net hooks |
| `src/support/mon_xmsg.c` | 1399 | the kernel: ports, magic numbers, buffers, queues, current message, wake |
| `src/support/mon_xrout.c` | 999 | XROUT services inside the kernel: names, letters, connection seats, remote systems, routes |
| `include/ndmon/mon_xmsg_net.h` | 102 | links from the kernel to other systems |
| `src/net/mon_xmsg_net.c` | 652 | one libxmsg node per link; the kernel decides about every datagram |
| `src/handlers/mon_200B_XMSGFunction.c` | 1036 | the ND-100 register door and the ND-500 door (`mon_xmsg_nd500_door`) |
| `src/handlers/mon_512B_XMSGCallA.c`, `mon_513B_XMSGCallB.c` | 15, 18 | both call `mon_xmsg_nd500_door` (513B: lines 13-18, read) |
| `src/tadadm/*` (6 files) | 1667 | TADADM service and TAD driver on the kernel |
| `src/cosmos/*` (4 files) | 1342 | COSMOS file server and client on the kernel and libxmsg's libcosmos |
| `test/unit/test_xmsg.c`, `test_xmsg_net.c`, `test_xmsg_wire.c` | 868, 1573, 124 | ctest `xmsg`, `xmsg_net`, `xmsg_wire` (`test/CMakeLists.txt:217,263,270`) |
| `external/libxmsg` | submodule | pinned `6c47e5a`; built when present (`CMakeLists.txt:102-155`) |
| `docs/plan-xmsg.md` | 212 | ndmonlib's own XMSG plan (its "Next" is step 3, the ND-100 door; NOT VALIDATED whether that step is already done - the door file exists) |

SINTRAN details the kernel files reach into today (read):

- `mon_xmsg.c:8-10` includes `mon_session.h`, `mon_rt.h`, `mon_clock.h`.
- `mon_xmsg.c:63, 92-98`: the first random seed comes from the SINTRAN cell 004137B (ATIM2) through
  a function pointer. Already a hook - good.
- `mon_xmsg.c:107-145`: START-XMSG and STOP-XMSG keep the kernel in the global `mon_system()->xmsg`.
- `mon_xmsg.c:148-160`: a SINTRAN program's task number = its RT description address, or its
  background number.
- `mon_xmsg.c:162-171, 921, 1169`: the kernel sets the background program's restart flag
  (`mon_system()->background_restart`) when a message arrives.
- `mon_xmsg.c:1161`: an RT program is woken through `mon_rt_woken`.
- `mon_xmsg.c:504` (`mon_xmsg_wait`) and `mon_xmsg.h:26` (`mon_types.h` for `MonWaitResult`): the
  program's wait uses ndmonlib's wait type.
- `mon_xmsg.h:244`: XROUT is a fixed task number `0xFFFF0001` inside the kernel.
- `mon_xrout.c:43` includes `mon_session.h` (what it uses from it: NOT VALIDATED).

### 2.2 libxmsg (owner: hdlcgw session)

Lines of the pinned copy, without tests and examples (counted without blank lines):

| Part | Lines | What |
|---|---|---|
| `src/libhdlc` (with `esp32s2/` 1,152) | 4,310 | byte framing, FCS, rings, an ESP32-S2 SPI line |
| `src/libxmsg/lapb` | 1,309 | LAPB |
| `src/libxmsg/xmsg` | 2,661 | the node (`xmsg_node.c` 1376), datagrams, Flags1, fragments, port word |
| `src/libxmsg/xrout` | 1,788 | letters, name and route tables, walks |
| `src/libxmsg/tad`, `term`, `console`, `auth`, `sintran`, `log`, `gen` | 10,690 | TAD asker/responder, terminal, console, login, SINTRAN header, generated wire tables |
| `src/libcosmos` | 4,761 | COSMOS file access client and server, Q-form |
| `src/libxmsg_tcp` | 427 | TCP listen/connect for an HDLC-over-TCP link (sintranx `src/net/xlink.c:21,265,314` uses it, read) |

libxmsg is already an Arduino library (`src/libxmsg.h:1-10`, `library.properties`), so the wire
layer builds for a microcontroller today (NOT VALIDATED: whether such a build was ever run).

The node keeps its own XROUT name table and route table (`xmsg_node.h:393-430`,
`xmsg_node_name_put`, `xmsg_node_route_put`). ndmonlib's kernel keeps another name table
(`mon_xmsg.h:269-278`, `MonXroutName`). Whether the two hold the same facts: NOT VALIDATED.

### 2.3 nd500x (owner: not named in the owner's decisions; see question Q5)

| File | Lines | What |
|---|---|---|
| `src/cpu/nd500_xmsg.c` | 1167 | answers NDIX's XMSG command ring for its Ethernet driver: its own port, its own "current message", XFOPN, XFGET, XFWRI, XFREL, XFSND with an XROUT letter unpacked by hand (read: lines 78-107, 279-541) |
| `src/cpu/nd500_xmsg.h` | 270 | its interface; the header comment (lines 40-46) says only XFOPN is answered, the code answers more - the comment is out of date (read) |
| `test/test_xmsg.c` | 835 | its tests |

Callers: `src/machine/nd500_ndix_boot.c:122-155`, `src/cpu/nd500_fecall.c:1395,1673,1891`,
`src/frontend/nd500x/uplink_tap.c:120-134` (read). It is a small XMSG kernel of its own, a third
C one.

### 2.4 nd-lang, `runtime/ndlibxmsg` (owner: nd-lang)

| File | Lines | What |
|---|---|---|
| `xmsg_kernel.c` / `.h` | 655 / 292 | `xmk_*`: ports, names, seats, magic numbers, queues of one host (header lines 1-20: "NOT MODELLED: messages between systems ...") |
| `xmsg_server.c` / `.h`, `xmsgd.c` | 572 / 70, 86 | the server process `ndxmsgd` on a local TCP port |
| `xmsg_client.c` / `.h`, `xmsg_net.c` / `.h`, `xmsg_wire.h`, `xmsg_status.h` | 411 / 166, 221 / 91, 92, 104 | client side and this library's own request/reply protocol ("THIS IS NOT THE REAL XMSG WIRE FORMAT", `xmsg_wire.h:4`) |
| `xmp_planc.c` / `.h` | 701 / 75 | the COSMOS XMP routines for PLANC programs on the host |
| `tests/host/test_xmsg.c` | 848 | ctest `host_unit_xmsg`; the chat on the host is ctest `e2e_chat_host` (`tests/host/CMakeLists.txt:107,156`) |

Last change 2026-10-19. `docs/PLAN.md:9` holds all ndlibxmsg work since 2026-10-12. **`xmk` is a
fourth XMSG kernel, and a second one in C.** It goes against "only one kernel each" (section 1).

### 2.5 RetroIO C# (the reference)

`src/RetroIO.Protocols.Xmsg.Api/src/Kernel/`: `XmsgKernel.cs` 2246 lines, `IXmsgKernel.cs` 643,
`IXmsgDatagramSink.cs` 52 (read). One kernel per system (`XmsgKernel.cs:1-25` comment); a send to
another system goes out through `IXmsgDatagramSink.Send(destination, sender, userData, flags)`
(`IXmsgDatagramSink.cs:46-50`) - the kernel never touches the wire. This is the same split this plan
proposes for C. XFWTF (wait) is treated as a poll (`XmsgKernel.cs:38-39`); ndmonlib really waits.
The router (XROUT) is attached as a port (`XmsgKernel.cs:1567`, `AttachRouter`).

### 2.6 RetroCore

`Emulated.HW/ND/CPU/ND100/Sintran/MON_200_XMSG.cs`, `ND500/Sintran/MON_200_XMSG.cs`,
`ND500/Sintran/MON_600_NDIX.cs` mention XMSG (found by name, not read). Which part is "the
RetroCore Ethernet card" the owner named, and whether C# can call a C library there: NOT VALIDATED
(question Q6).

## 3. The two layers

```
  ndmonlib MON 200B / 512B / 513B door   nd500x NDIX ring   ndlibxmsg host server   (users)
                 \                            |                   /
                  +------  KERNEL LAYER (xk_*): ports, messages, magic numbers,  -----+
                           queues, current message, XROUT names/letters/seats
                                        |  datagram out / in (one callback table)
                  +------  WIRE LAYER = libxmsg: node, datagrams, Flags1, LAPB,  -----+
                           libhdlc framing, libxmsg_tcp, libcosmos, tad
```

The kernel layer knows nothing of SINTRAN memory, registers, sessions, RT programs, threads or
sockets. It is called from one thread only (as `mon_xmsg.h:5-8` already says); it never waits; it
hands every "would wait" and "a task should wake" back to its host.

### 3.1 Kernel layer interface (proposed; names are placeholders)

Data types:

- `XkKernel` - one system's kernel (opaque).
- `XkTask` - a 32-bit number the host chooses for each user of XMSG. The kernel never looks inside.
- `XkHost` - a table of host functions, given once at start:
  - `uint16_t first_seed(void *ctx)` - the first random seed (ndmonlib: cell 004137B);
  - `void task_woken(void *ctx, XkTask task, uint16_t port)` - a message arrived for a task that
    waits or has wake set (ndmonlib: background restart flag, RT wake, event counter);
  - `int datagram_out(void *ctx, const XkDatagram *d)` - a message for another system (the wire
    layer's joint; same role as RetroIO's `IXmsgDatagramSink`);
  - `void why(void *ctx, const char *text)` - the name of a stop (no silent defaults).
- `XkDatagram` - destination magic, sender magic, flags, bytes (as `MonXmsgNetSend` today,
  `mon_xmsg.h:369`).
- The XF/XM/XE numbers and option bits, as `mon_xmsg.h:31-70` today, without the `MON_` prefix.

Functions (each one exists today under a `mon_xmsg_*` / `mon_xrout_*` name in `mon_xmsg.h:102-476`):

| Group | Functions |
|---|---|
| life | `xk_start(system_number, host, ctx)`, `xk_stop`, `xk_task_end(task)` |
| ports | `xk_open`, `xk_close`, `xk_port_owner`, `xk_p2m`, `xk_m2p`, `xk_port_status`, `xk_port_wake` |
| messages | `xk_get`, `xk_release_msg`, `xk_release`, `xk_set_current`, `xk_current`, `xk_status`, `xk_allocate` |
| bytes | `xk_write_header`, `xk_read_header`, `xk_write`, `xk_read` |
| send/receive | `xk_send`, `xk_reply_magic`, `xk_receive`, `xk_empty_port_wake` |
| XROUT | `xk_send_xrout`, `xk_xrout_serve`, `xk_xrout_define_remote`, `xk_xrout_start_link`, `xk_route_forward` |
| network | `xk_net_deliver`, `xk_net_returned`, `xk_net_letter`, `xk_net_port_open` |

Who calls what: the users call every group except "network"; the link glue (section 3.2) calls
"network" and gets `datagram_out`.

### 3.2 The joint between the layers

`src/net/mon_xmsg_net.c` (652 lines) is the joint today: one libxmsg node per link, kernel decides.
Its includes are only `mon_xmsg_net.h` and `libxmsg/xmsg.h` (`mon_xmsg_net.c:32-33`, read). It
moves with the kernel layer, as `xk_net_*` (create, link_add, input, tick, send_reach). The bytes
in and out stay a host-given table (`MonXmsgLinkIo`, `mon_xmsg_net.h:43`), so no sockets enter the
kernel layer.

### 3.3 What stays in ndmonlib's wrapper (the SINTRAN details)

- the MON 200B register door, the ND-500 door for 512B/513B, which registers mean what, stop by name;
- the task number of a program (RT description address or background number, `mon_xmsg.c:148-160`);
- START-XMSG / STOP-XMSG and the global kernel in `mon_system()` (`mon_xmsg.c:107-145`);
- the ATIM2 cell 004137B behind `first_seed`;
- the background restart flags and the RT wake behind `task_woken` (`mon_xmsg.c:162-171, 921, 1161, 1169`);
- the program's wait on its own thread and `MonWaitResult` (`mon_xmsg.c:504`);
- the TADADM and COSMOS services (`src/tadadm`, `src/cosmos`): they are XMSG users of the kernel,
  not kernel (question Q4 whether they move later).

## 4. Steps, in order

Each step is one small change in one owner's repository, with the test that proves it. nd-lang
writes the request; the owner session makes the change.

| # | Repo (owner) | Change | Test that proves it |
|---|---|---|---|
| 0 | ndmonlib (sintranx) | Until the gate in section 6: no new `mon_system()`, `MonSession` or `mon_rt_*` use inside `mon_xmsg.c` / `mon_xrout.c` / `mon_xmsg_net.c`; new SINTRAN needs go into the door | review of each XMSG commit; ctest as now |
| 1 | ndmonlib (sintranx) | Put the reach-ins of section 2.1 behind the `XkHost` table; the door fills it | ctest `xmsg`, `xmsg_net`, `xmsg_wire`, `tadadm`, `fa_service`, `fa_client` give the same results as before; a new test runs the kernel with a fake host table and no `mon_system()` - fails before the change (it cannot link) |
| 2 | ndmonlib (sintranx) | Split the header: the kernel header includes only `<stdint.h>`/`<stddef.h>`; a build target compiles the three kernel files with no ndmonlib header | that target builds; all ctest as before |
| 3 | where the kernel layer lives (Q1) | Add the three files and their three test files there, unchanged in behaviour, renamed `xk_*` | `test_xmsg`, `test_xmsg_net` pass there with the same checks |
| 4 | ndmonlib (sintranx) | Remove its own copies, link the kernel layer, keep thin `mon_xmsg_*` wrappers for the door | ndmonlib ctest the same count as before step 1 |
| 5 | sintranx (sintranx) | Move the ndmonlib pin (and libxmsg pin if the kernel layer lives there) | sintranx `make test` the same count; the chat on sintranx still runs end to end |
| 6 | nd-lang (nd-lang) | `runtime/ndlibxmsg`: the server uses the kernel layer in place of `xmk`; `xmk` removed only with the owner's yes (Q3) | `host_unit_xmsg`, `e2e_chat_host` pass |
| 7 | nd500x (Q5) | `nd500_xmsg.c` answers NDIX's ring through the kernel layer (its port, current message and XROUT letter go to the kernel) | nd500x `test/test_xmsg.c` passes; NDIX's Ethernet attach as today (which run proves it: NOT VALIDATED) |
| 8 | RetroCore (Q6) | only after Q6 | - |

Each step that changes kernel behaviour (none should) is checked against RetroIO's kernel; a
difference is settled on lane 2.

## 5. What each user changes

| User | Change |
|---|---|
| ndmonlib | loses about 3,050 lines of kernel and joint code (steps 1-4); keeps the doors and services; gets the kernel through a submodule or the libxmsg submodule it already has |
| nd500x | its private kernel in `nd500_xmsg.c` gives way to the kernel layer; the ring code (`nd500_xring.c`) stays; nd500x then needs the library as a submodule (it has none today, NOT VALIDATED) |
| ndlibxmsg (nd-lang) | `xmk` (947 lines) gives way to the kernel layer; its own TCP request protocol and `xmp_planc.c` stay unless Q3 says otherwise |
| sintranx | only pins; `src/net/xlink.c` already uses `libxmsg_tcp` (read), nothing else moves |
| RetroCore Ethernet card | unknown until Q6 |
| microcontroller | nothing; the kernel layer has no host calls, so it may build there - not planned |

## 6. How the order fits the sintranx rule

The sintranx rule says: XMSG code moves only after the chat runs end to end on sintranx; until then
new code stays in ndmonlib, written so it can be lifted out. This plan keeps that:

- step 0 is the "written so it can be lifted out" part and starts now;
- steps 1 and 2 change only ndmonlib, move nothing out, and may run before or after the gate - the
  owner decides (Q2);
- steps 3 onward move code and wait for both: the chat end to end on sintranx, and the owner's go.

## 7. Things found that the owner should know

1. There are four XMSG kernels in C-and-C#-land today, not two: ndmonlib, RetroIO, nd500x's NDIX
   stand-in (section 2.3) and nd-lang's `xmk` (section 2.4).
2. libxmsg's node keeps XROUT name and route tables, and ndmonlib's kernel keeps a name table too
   (section 2.2). One of them should own names; which: question Q1.
3. ndmonlib's own `docs/plan-xmsg.md` still says "Next: step 3, the ND-100 register door"; the door
   file is 1036 lines, so that plan looks out of date (NOT VALIDATED).
4. nd500x's `nd500_xmsg.h:40-46` says only XFOPN is answered; the code answers five functions.
5. ndmonlib pins libxmsg `6c47e5a`; the libxmsg checkout is 25 commits ahead (`fd9fb36`).

## 8. Owner decisions (2026-12-10) and questions still open

- **Q1, decided: the kernel layer is a new folder inside libxmsg**, owned by the hdlcgw session; it
  keeps the table of port names and the node asks it. libxmsg was checked first: it is shared
  messaging only (HDLC, LAPB, XMSG, XROUT, TAD, the COSMOS file client), except the chat protocol's
  format (`extras/protocols/chat-wire.json` and the generated `src/libxmsg/gen/chat_wire.h`; both left
  libxmsg in its commit e70fcbf, and ndchat now makes its own header from its copy of the format).
- **Chat format, decided: it moves to ndchat**, so libxmsg holds no chat at all.
- **Q2, decided: yes** - ndmonlib starts steps 1-2 (SINTRAN details behind a table of host
  functions, nothing moved out) now, before chat runs end to end on sintranx.
- **Q3, decided: (a)** - nd-lang's host message server (`runtime/ndlibxmsg`) moves onto the kernel
  layer and keeps its own TCP request protocol for PLANC programs on the host. Checked: it is plain
  XMSG; chat appears only in comments that cite the chat sources as evidence of real behaviour.
- **Q6, parked until the owner and Claude go through it:** the RetroCore Ethernet card is a 68000
  running its own code in shared memory (owner). What part of it, if any, this library would
  serve is not known.
- **Q4. The TADADM and COSMOS servers in ndmonlib are XMSG programs, not kernel.** Stay in ndmonlib,
  or move next to libcosmos later?
- **Q5. Who owns nd500x for this change, and does its NDIX Ethernet stand-in move onto the kernel
  layer at all?** It answers a different interface (NDIX's ring on the ND-500), today with its own
  port and message handling.
