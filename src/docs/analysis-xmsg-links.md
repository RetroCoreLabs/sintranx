# Analysis: XMSG links between machines

The owner's goal (2026-12-06): start two sintranx, on one machine or two, and connect them so
XMSG programs talk. The proof is chat across a trunk: to a C# RetroServer with the chat installed,
and to nd100x running real SINTRAN III with CHATSER installed (PLAN.md, "Two sintranx talking XMSG
to each other").

Scope (owner): sintranx does not emulate the HDLC or Ethernet controller or their drivers.
ndmonlib's XMSG carries datagrams over host transports. This file finds how XMSG behaves on each
kind of link, so the routing in ndmonlib is right.

Facts cite their source. **NOT VALIDATED** marks anything not checked. "Proposal" and
"recommended" mark design suggestions, not facts. Paths starting `NDInsight/` are in the
NDInsight repository. `libxmsg`, `RetroIO`, `RetroServer`, `nd100x` and `nd500x` are the
repositories of those names.

## 0. Summary

| | HDLC over TCP | COSMOS Ethernet | RetroServer |
|---|---|---|---|
| Frame | ND's own version of LAPB, byte-stuffed, FCS-16 | 802.3 length + LLC `A8 A8 03`, then an 11-byte ND link header | today: Ethernet frames through the TCP 5010 hub |
| How the link starts | one SABM or UA, then any other frame | a connection per pair of machines: CR `0x0F`, CC `0x1F`, DT `0x20`, AK `0x3F`, DR `0x6F` | `RETH` + role byte, then Ethernet |
| How the peer is known | one cable = one neighbour; SABM/UA carry the system number | MAC `08:00:26` + system number (low byte first); named by DEF-NETWORK-CONN | one peer system, set in RetroServer's settings |
| What XMSG-COMMAND sends | START-LINK -> XSLKI | START-NETWORK-SERVER -> XSLEK/XSNAM/XSNET; DEF-NETWORK-CONN -> XSLET + XSDSY via 9800 | nothing extra |
| The same on both kinds of link | SINTRAN header + checksum, Flags1 per (sender, peer), 594-byte body fragments, end-to-end ACK, reachability, relay marker `0x12` | | |
| Rights needed on the host | none | raw frames need them; the RETH hub over TCP needs none | none |

Recommended order (proposal):

1. Build the layer that is the same on every link once (section 4).
2. HDLC under it, tested against nd100x on lane 2.
3. The ND Ethernet link over the RETH hub (no rights needed).
4. TAP or Npcap last.
5. ND TCP/IP answered at its XMSG port with host sockets (section 7), so ND TCP/IP never needs a
   host Ethernet card of its own.

## 1. HDLC over TCP

### What exists today

- **nd100x `--hdlc`**: forms `N:PORT` (listen), `N:HOST:PORT` (connect), `N:serial:DEV[:BAUD]`
  (`src/devices/hdlc/hdlc_link_spec.h` lines 15-20). The default port is **1362**
  (`hdlc_constants.h` line 52). The xmsg-decode skill says 10362/10364; the code says 1362.
- **libxmsg** (GitHub RetroCoreLabs/libxmsg):
  - `src/libhdlc/byte_frame.h`: escapes 7E/7D only (`ACCM_NONE`), as nd100x and real ND machines do.
  - `src/libxmsg/lapb/`: the LAPB code.
  - `xmsg/xmsg_node.h`: "one link to a peer machine": Flags1, fragments, ACK duty, reachability.
    It has no threads.
  - `xrout/xrout_route.h`: answers XSGSY.
- **RetroIO (C#)**: `RetroIO.Hdlc`, `RetroIO.Lapb`, `Protocols.Xmsg.Hdlc`, `Hosting` (`LapbLayerAdapter`).

### Framing (xmsg-decode skill, layers 1-2)

- Byte-stuffed with `7E`/`7D`, FCS-16 with polynomial 0x8408.
- On I-frames the address byte is window*2+1, plus 0x80 when the info length is odd. A real ND
  silently drops an odd-length frame sent as 0x09.
- SABM, UA and RR carry the sender's system number in the info field.
- Window: at most 4 frames before waiting.

### How the link starts

Sources: `NDInsight/SINTRAN/XMSG/DOC/HDLC-LINK-BRINGUP-STATES-2026-11-10.md`, the kernel carve.

- States: INIT -> CALLING -> (SABM or UA received) CONNECT -> (any other frame) RUN.
- A SABM received in RUN kills the link. DISC and polls are never answered.
- XROUT starts the link with XSLKI (114B = 76). Parameters: LU, timeout in tenths of a second,
  frames (window+1), repeats (COSMOS Programmer Guide ND-60.164.3, section 3.16, pages 312-313).
  On RUN "the routing table will be updated".
- Lab form: `START-LINK,1360,,,-1,,` (`captures/ND-TO-ND-2026-08-08/RIG.md` line 41).

### How two kernels introduce themselves

1. The system number comes in the SABM/UA info field.
2. A reachability exchange (0x19/0x13 with Flags1 FFFF) starts the per-peer counter at 0 (the
   Flags1 law, TRIO-SEQUENCE-2026-08-11).
3. XROUT marks the neighbour as reachable.
4. Names stay local to each machine: DEF-REMOTE is XSDRN and never crosses the wire
   (`COSMOS-RE/ENNS0-DEF-NETWORK-CONN-MESSAGE-SEMANTICS-2026-08-10.md` section A).
5. A letter to a remote name goes to the remote XROUT. The remote machine must hold us as a friend
   system, or it refuses in silence. Order: DEF-REMOTE first, then DEFINE-FRIEND-SYSTEM.
6. LIST-ROUTING-INFO asks XSGSY of every XROUT; a node that does not answer leaves it hanging for
   ever (`xrout_route.h` lines 6-10).

### Restart

- On Ethernet, a restart without saved counters worked: D100 went back to 0/0 (RetroServer
  `src/docs/PLAN-XMSG-X25.md`).
- On HDLC: **NOT VALIDATED**; it is that plan's open "Next" item.
- Until it is measured, sintranx keeps its counter per remote system on disk (proposal).

### Build steps, each with its test

1. Replace the stop at ndmonlib `src/support/mon_xmsg.c` line 556 (`/* network layer: plan step 7 */`)
   with a call into a network layer. Test: a send to system 901 reaches a fake link with the right
   header.
2. Bring in libxmsg as the wire layer. Test: two ndmonlib systems on an in-memory byte pipe
   exchange a message.
3. Add the XROUT services XSDRN, XSDSY, XSGSY, XSLKI, XSLIN and XSDAT. Test: each letter and its
   reply as measured on lane 2.
4. TCP listen/connect in sintranx, handed to ndmonlib as a function table. Test: two sintranx in
   the app test.
5. sintranx to nd100x `--hdlc`. Test: a letter both ways, and LIST-ROUTING-INFO on lane 2 lists
   sintranx without hanging.
6. Restart test on HDLC.

## 2. XMSG over Ethernet (COSMOS)

### Frame layout

Sources: `COSMOS-ETHERNET-TRANSPORT-FRAMING-2026-08-01.md` sections 2/2a; libxmsg
`gen/sintran_wire.h` lines 55-268.

1. MAC, MAC, 802.3 length, then LLC A8 A8 03 with no SNAP.
2. The 11-byte ND link header:
   - `0B`, the header's own length; then `02`;
   - the kind (high nibble = ISO transport NPDU type); then `00`;
   - a 1-byte sequence (an AK carries it +1);
   - the destination's reference, then the sender's reference;
   - a last field: the payload length on DT, the sender's system number on CR, `0101` on DR.
3. The SINTRAN header, unchanged. Its checksum verifies.

### Measured in this analysis

Every frame of `captures/ND-TO-ND-WRITE-2026-08-10/nd-to-nd-write.pcapng` (D100 and D102) was
decoded with that folder's `decode_hub.py`:

- 136 DT and 128 AK.
- SINTRAN subtypes: 0x0E 62 times, 0x03 66 times, 0x0A 4 times, 0x0C 4 times.
- The largest DT is 622 bytes = 14 + 14 + a 594-byte body. So fragmentation at 594 body bytes is
  the same on Ethernet as on HDLC.
- There are fewer AKs than DTs. Why is **NOT VALIDATED** (the ENCOS trace shows "AK credit 15").

### Addressing

- The MAC holds the system number low byte first (ND-60.197.01 section 2.4); the HDLC header holds
  it high byte first.
- No discovery was found. Peers are named with `start-net-server,enns0,,,N` and
  `DEF-NETWORK-CONN D102 ENNS0,,0,0,0,0` (`COSMOS-RE/COSMOS-MULTI-NODE-NETWORK-2026-07-25.md` section 3).
- Whether COSMOS uses broadcast: **NOT VALIDATED**.
- Whether our side can open a link (send CR and get CC from a real ND), rather than only answer
  one: **NOT VALIDATED**. RetroIO's `NdLinkLayer.cs` lines 928 and 1065 have a reopen.

### The key difference for XROUT: Ethernet is a network server, not a link

- An HDLC link is started by XSLKI with an LU. Ethernet is started by XSNET with a server port's
  magic number. The manual (section 3.17) says the server "takes the frames that would have been
  sent ... over HDLC".
- START-NETWORK-SERVER sends XSLEK to `*XM-ENNS0`, then XSNAM, then XSNET (`SAA 85` at 0o72546 in
  210373M). The server gets the virtual system number **9800**.
- DEF-NETWORK-CONN sends XSLET to the server, then XSDSY "reach 102 via 9800". The route shows as
  type 3 (`WAN?` until a round trip).
- The kernel sends to the server with function 45, XFSFM (the NDIX cross-check, section 2).
- **NOT VALIDATED:**
  - how the server hands received frames back;
  - which side builds the link header, the ND-100 ENNS0 program or the card firmware.

### Reaching Ethernet from a desktop program

| Option | Rights | Cost |
|---|---|---|
| RETH hub over TCP (`RETH` + role, 2-byte length + frame; RetroIO `Protocols.Xmsg.Hub/README.md`) | none | only hub members; nd100x, RetroCore and nd500x `uplink_tcp.c` already speak it |
| TAP on Linux (nd500x `uplink_tap.c` line 160 already opens `/dev/net/tun`) | create once as root | bridging is untested |
| AF_PACKET | CAP_NET_RAW | Linux only |
| Npcap on Windows | admin install | foreign MACs on Wi-Fi: **NOT VALIDATED** |
| UDP multicast | none | cannot be captured on one Windows host (framing doc section 5) |

## 3. RetroServer gateway

What it offers today (RetroServer README lines 53-54; `Program.cs` lines 378-417):

- **The hub** on TCP 5010.
- **A node:** `SystemNumber`, `PeerSystemNumber` (only one peer), and `Ethernet` (default
  `tcp:127.0.0.1:5010`).
- **A program port** on TCP 5011, speaking gRPC (RetroIO `docfx/xmsg/protocol-reference.md` line 9).
  It is for programs, not machines.
- **XMSG over UDP** exists only as an Ethernet backend (`UdpEthernetBackend`).
- **HDLC over TCP is already built in the node** (corrected 2026-12-06; the first version of this
  file said there was none). It is in RetroIO, which holds the node's code; RetroServer hosts and
  configures it.
  - Options `HdlcTcpEnabled` and `HdlcTcpMode`: `tcp_client` dials `HdlcHost:HdlcPort` (default
    127.0.0.1:10362), `tcp_server` listens on `HdlcPort`. There is also an HDLC serial line.
  - It is set through RetroIO's management API (`XmsgNodeController.cs` lines 101-105) and
    RetroServer's admin tool, but not from the command line: `Program.cs` has no `--XmsgNode` Hdlc
    key.
  - Tests: `XmsgNodeHdlcTests`, `XmsgNodeMultiLinkTests`.
  - Whether its framing matches nd100x `--hdlc` byte for byte: **NOT VALIDATED**.
- **Several links today means several links to the same single peer**: Ethernet, HDLC over TCP and
  serial at once (RetroIO BUGS.md line 58, `MultiPathLink`).
- **Several peers are not built** (RetroIO BUGS.md line 35: "`EthernetLink` binds a single peer").
  RetroServer `src/docs/PLAN-XMSG-X25.md`, Phase 5 "many links on one node", plans the work:
  - an HDLC listener that keeps accepting;
  - a link per peer on one Ethernet backend;
  - peers known by the system number they send;
  - relay between links.

**How sintranx connects (proposal):** it joins the hub on 5010 as an Ethernet machine.
RetroIO's XMSG server stays the only other XMSG server, as the owner requires.

- It needs the Ethernet link part from section 4.
- RetroServer would need more than one peer only if several machines must reach it.

## 4. Where the logic goes (proposal)

From the top down:

1. **The kernel** (`mon_xmsg.c`): decides only local or remote, at line 556.
2. **ndmonlib's XROUT** (`mon_xrout.c`): the route table, with two kinds of entry.
   - HDLC link: XSLKI, XSGSY type 1.
   - Network server: XSNET, type 3.
3. **libxmsg, the part shared by every link:** the SINTRAN header, Flags1 per peer, fragments,
   ACK 0x03, reachability, relay.
4. **The link parts:**
   - HDLC = LAPB + byte_frame.
   - Ethernet = the ND link header state machine. libxmsg has only the field reads so far; it
     would be ported from RetroIO's `NdLinkLayer`.
5. **Host transports** in sintranx, handed down as function tables.

Today `XmsgNode` is one link to one peer, so relaying needs the per-peer state lifted above the
link.

## 5. XMSG-COMMAND

- **The binaries:** both in
  `NDInsight/SINTRAN/XMSG/DOC/COSMOS-RE/ENNS0-Startup-RE-2026-07-23/xmsg-L-binaries/`.
  - `XMSG-COMMAND.PROG`: 111103 bytes, 210373M, 1988.04.12.
  - `XMSG-COMMAND-L03.PROG`: 90112 bytes.
- **Its XMSG door:** only three MON 200B instructions: XFDCT, XFDUM and one general wrapper
  (`XMSG-COMMAND-MON200-CARVE-2026-07-27.md`).
- **Its link work is all XROUT letters:**

| Command | XROUT service |
|---|---|
| START-LINK | XSLKI 76 |
| START-NETWORK-SERVER | XSLEK 84 + XSNET 85 |
| DEF-NETWORK-CONN | XSLET 65 + XSDSY 74 |
| DEF-REMOTE | XSDRN 73 |
| DEFINE-SYSTEM-ROUTE | XSDSY |
| DEFINE-FRIEND-SYSTEM | XSDAT 88 (which sub-service: **NOT VALIDATED**) |
| LIST-LINKS, LIST-SYSTEMS, LIST-ROUTING-INFO, LIST-NAMES | XSLIN, XSLSY, XSGSY, XSGNI |

- **Recommended:** run the real program in sintranx and build those services in ndmonlib. A second
  command processor is not allowed in sintranx, and ndmonlib `plan-xmsg.md` step 10 already plans
  this.
- **ndmonlib needs:** the ND-100 MON 200B door, XFPRV/XFDUM/XFDCT, the services above, and a
  sintranx setting mapping an LU to a transport (proposal).
- Which calls each command makes beyond those listed: **NOT VALIDATED**. Measure it with the
  MON 200B trace on lane 2.

## 6. ND TCP/IP beside COSMOS on one host network

- The TCP/IP Gateway 211185 runs on the same Ethernet II card; the protocol is chosen by the image
  loaded into it. Whether one card could do both at once is stated nowhere
  (`COSMOS-RE/HOW-ND-SHIPPED-TCPIP-PRODUCT-EVIDENCE-2026-07-26.md`).
- On the wire they are easy to tell apart: COSMOS = 802.3 length + LLC A8; TCP/IP = DIX EtherTypes.
- **Options:**
  - **A (recommended):** answer ND TCP/IP at its XMSG port with host sockets (section 7). Only
    COSMOS then needs raw Ethernet.
  - **B:** one interface, with frames sorted by type.
  - **C:** two virtual cards (two MACs via the physical-user byte) on one switch or bridge.
  - **D:** sintranx's own switch with an uplink.

## 7. ND TCP/IP over XMSG (lower priority: sources and open questions)

### Known

- Clients find the stack by XMSG name: `*TCP0`, `*TCPGATE` and `*TCP` are in the recovered D02
  card image (`TCPIP-D02-SEGMENT-RECOVERY-2026-07-30.md` lines 135-141).
- The card registers `*TCP`; the ND-100 only looks it up
  (`HANDOFF-TCPIP-FIRMWARE-AND-D02-2026-08-04.md`, settled 2026-08-08).
- The card is an XMSG client of the kernel, as NDIX is (the NDIX cross-check, section 1).
- nd500x already answers NDIX's `*ENUM0` this way (`src/cpu/nd500_xmsg.c` lines 352-522). That is
  the pattern to copy.

### Sources not yet read

All in `Installation/Communication/TCP/x/D02-gateway-and-clients/TCP-IP/` unless named otherwise:

- `SLIB.DEFS` (errors from 20225);
- `ND0106.PDF`;
- the install transcripts `TCP-IP-LO-D02.LIST` and `IN-TCP-IP-XX-D02.LOGG`;
- `AIP-CONFIG.SYMB` and `DEFINE-FTPRT-D02.MODE`.

### Open (NOT VALIDATED)

- The message layouts on `*TCP`.
- Whether TCP runs on the ND-100 or on the card: the product evidence says on the host, but the D02
  image holds TCP strings.
- Whether telnet and ftp use SLIB.

## 8. Configuring and testing chat over a trunk

### Known from lane 2

Source: nd-lang `docs/measurements/xmsg-chat-chain-lane2-2026-12-06.md`.

- CHATSER names CHAT-ADMIN and CHAT-TRUNK.
- `START-TRUNK 102` makes CHATSER send an XSLET to `-1 CHAT-TRUNK -2 D102`, carrying the server
  name ("FJELL").
- With no remote system defined, the letter came back XRUKS (33). The trunk needs the remote
  system name (`D102`) known to XROUT.

### Far end (a): C# RetroServer with chat

- **RetroServer:**
  - node `SystemNumber` = R, `PeerSystemNumber` = the sintranx number (default 900), `Ethernet` =
    its hub;
  - chat runs as a gRPC plug-in (`XMSG-PLUGIN-SERVERS.md`);
  - the C# trunk configuration verb exists (`ChatMessageKind.cs` line 251), but how to set it up
    was not read: **NOT VALIDATED**.
- **sintranx:**
  - an Ethernet link to the hub, and the remote name R defined;
  - the friend entry, if RetroServer checks it (**NOT VALIDATED**);
  - then `SET-NAME` and `START-TRUNK <R name>`.
- **Tests:**
  1. LIST-ROUTING-INFO in sintranx shows R.
  2. START-TRUNK no longer comes back XRUKS.
  3. A user in each room sees the other's lines.

### Far end (b): nd100x with real SINTRAN III and CHATSER

- **On the real SINTRAN, in XMSG-COMMAND:**
  - `DEF-REMOTE,,<sintranx name> 900`;
  - `START-LINK,1360,,,-1,,`;
  - `DEFINE-FRIEND-SYSTEM`, after DEF-REMOTE.

  nd100x runs with `--hdlc 1:HOST:PORT`, or over Ethernet via the hub with `START-NET-SERVER` +
  `DEF-NETWORK-CONN`.
- **In sintranx:** the matching link, and the remote name for lane 2's system number.
- **CHAT-MON on each side:** `SET-NAME`, then `START-TRUNK <other system name>`.
- **Tests:**
  1. LIST-LINKS shows State Run.
  2. LIST-TRUNKS no longer shows "unknown".
  3. Lines cross both ways.
  4. Restart sintranx and check that the trunk comes back (Flags1).
- Whether the later trunk letters (the 26-byte form) work across machines: **NOT VALIDATED**.

## 9. Follow-up analysis (2026-12-06)

### XMSG-COMMAND: the two copies

- **Version M (`XMSG-COMMAND.PROG`) is the newer one.** Its banner says "XMSG command program
  (210373M)"; a console capture shows it built 88.08.18 for kernel Release M 1988.04.12
  (`SINTRAN/XMSG/DOC/COSMOS-RE/ennS0-exchange/hle-exchange.json` line 8).
- **Lane 2 runs XMSG 210373M** (nd-lang `docs/measurements/user-environment-lane2-2026-12-05.md`
  line 7). So M is the one to run in sintranx; this matches the owner's lean to the newest.
- **The commands are the same.** Both files hold four dispatch tables from word 0o21756: advanced
  117 commands, normal 59, restricted 15, debug 24. Names and order are identical; only the handler
  addresses move.
- **MON calls:** the same numbers in both (0, 1, 2, 7, 11, 12, 43, 50, 64, 65, 70, 74, 76, 104, 117,
  143, 152, 200, 214, 220 octal). L03's few extra call sites sit in its dump-file code.
- **Open:** four sites in M carry a service-sized constant 77 that L03 lacks; what they are is
  **NOT VALIDATED**.
- **A trap:** the M file's tail (after "bank 1 last" = 0o125223) is not loaded and holds a second
  copy of the error strings.

### ND TCP/IP (`NDInsight/SINTRAN/Network/COSMOS-XMSG-VS-TCPIP-ON-ETHERNET.md`, checked against its sources)

- **The stack runs in the card's program**, not on the ND-100. The card is a 68000 with no ROM;
  the ND-100 loads ENCOS (COSMOS) or the TCP/IP program into it (`TELNET-XMSG-SIN.md` lines 27-29).
  - D02 has on the card: the network chip driver, ARP/IP/ICMP, TCP, UDP, a copy of the socket
    library and the telnet server (same file, sections 1-5).
  - The ND-100 side has TCPP (holds the card), FTPRT (the FTP server), TADADM and POPWR.
- **The manual is wrong twice for D02.** ND-860284-1 line 265 puts TCP and the telnet/FTP servers on
  the ND-100. D02 puts TCP and telnet on the card; FTP really is on the ND-100.
- **One card holds one program.** COSMOS and TCP/IP share the cable, never shown to share a card.
- **Answering `*TCP` with host sockets is not ruled out, but cannot be built yet:**
  - the messages on `*TCP` and `*TCPDSERVER` (fixed 80-byte in / 79-byte out) are not decoded;
  - incoming telnet would need a telnet-to-TAD server of our own;
  - TCPP and FTPRT expect the card.
- **Another path exists already:** nd100x emulates the whole Ethernet II card (68000 + network chip
  + pcap; `src/devices/ethernet/device_ethernet.h`), and the real D02 TCP/IP runs on it on RetroCore
  (`Installation/Communication/TCP/RUNNING-TCPIP-ON-RETROCORE.md`). What sintranx lacks for that path
  is SINTRAN's driver side of the card: the message rings and the level-12 handshake.
- **Recommended:**
  1. Run real D02 TCP/IP on lane 2 with nd100x's emulated card.
  2. Capture and decode the `*TCP` / `*TCPDSERVER` XMSG traffic there.
  3. Then choose between answering `*TCP` with host sockets and putting the emulated card into
     sintranx.
