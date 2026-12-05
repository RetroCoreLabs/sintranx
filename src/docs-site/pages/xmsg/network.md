<!-- nav: 8 -->
# Network - HDLC and Ethernet

XMSG was made for networks: the same XFSND reaches a port on another machine when the magic number
names another system. **In sintranx none of this is built yet.** A send to another system stops the
program by name ([API reference](api-200B.md), XFSND). The order is one machine first, then the
network ([XMSG plan](../sintranx/docs/plan-xmsg.md) section 6, steps 5 and 6).

## How real ND machines are joined

| Link | What carries XMSG | Where it is described |
|---|---|---|
| HDLC line | XMSG frames on a synchronous HDLC line between ND-100s; on the emulator, nd100x's HDLC card bridged over TCP | NDInsight `SINTRAN/XMSG/DOC/protocols/` (the envelope, TAD, FA and XROUT registries) |
| Ethernet | COSMOS frames over the ND link layer on Ethernet | the same registries; RetroIO's Ethernet package |

## RetroIO: the C# XMSG node

RetroIO already speaks XMSG to real and emulated ND machines. Its packages, all under `src/` in the
RetroIO repository:

| Package | What it holds |
|---|---|
| `RetroIO.Protocols.Xmsg` | constants, XROUT letter framing, the magic-number generator |
| `RetroIO.Protocols.Xmsg.Api` | the kernel (`IXmsgKernel`), XROUT and its name directory |
| `RetroIO.Protocols.Xmsg.Hdlc` | HDLC framing (`HdlcDeframer`, `Fcs16`) and capture readers |
| `RetroIO.Protocols.Xmsg.Ethernet` | the ND link layer (`NdLinkLayer`, `NdLinkHeader`) over TCP or UDP back ends |
| `RetroIO.Protocols.Xmsg.Node`, `.Servers`, `.Chat`, `.Hub` | a whole node, servers, the chat, a hub |

RetroIO is a separate program; nothing joins it to sintranx today.

## How sintranx will attach - not built

| Piece | State |
|---|---|
| ndmonlib's network layer: XMSG frames to and from other machines over serial, HDLC and TCP | not built (ndmonlib's own plan, steps 7 and 8) |
| A send to another system number (XFSND) and the XROUT network services (XSDRN, XSDMC, XSGMC, XSLKI) | not built; "network: after one machine" (XMSG plan section 3a) |
| CONNECT-TO to another machine, TADADM as a service | after the network layer (XMSG plan section 6) |

When it is built, the picture on the [Architecture](architecture.md) page gets its dashed network row
drawn solid.
