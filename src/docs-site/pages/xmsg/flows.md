<!-- nav: 4 -->
# How messages flow

## One message, start to end

![The life of one message](images/xmsg-message-life.svg)

Every step in this picture is a MON 200B function ndmonlib answers today, with the registers lane 2
gave (the [API reference](api-200B.md) has each measured case and its evidence). Two programs on one
sintranx can do this now: a message from a program's second port to its first arrives there, with or
without the wake-up option (nd-lang probes MONXK, MONXL on lane 2).

## A letter to XROUT

A program that knows only a name writes a **letter** into a buffer - byte 0 a serial number, byte 1
the service (XSLET 101B: send a letter), bytes 2 and 3 the length of the rest, then parameter blocks
(the name, the text) - and sends it with XFSND and the options XFSEC + XFROU + XFRRO (T 023014B), A 0.
XROUT answers in the **same buffer**, with its status written over byte 1, and the program receives it
as message type XMROU (T 2).

NOTIS-DS-NO-D04 does exactly this as its first XMSG work: a letter to the name `*UEXPM`. No program
holds that name on lane 2 or in sintranx, so XROUT answers 2 (XRUNN, unknown name) in both
([XMSG plan](../sintranx/docs/plan-xmsg.md) section 4, calls 21 to 29).

## Ping and echo

![Ping and echo - XPING and XECHO](images/xmsg-ping-echo.svg)

XECHO and XPING are the smallest server and client, written to check the XMSG design before the full
chat. The spec was agreed between the sintranx and nd-lang sessions on 2026-12-05; the PLANC versions
are `src/tests/XECHO.PLNC` and `XPING.PLNC` in the ndchat repository (the ND-100 and ND-500 assembly
versions belong in sintranx `src/tests` once they land).

- **XECHO** names its port `XECHO` (XMPOPNM), then for each message: receive, read, find the
  sender's magic number (XMPFMST), send the answer back (XMPSEND). `PING ...` comes back as
  `PONG ...`; `STOP` is answered `STOPPED` and XECHO ends.
- **XPING** sends `PING 1` as a letter routed by XROUT to the name XECHO, learns XECHO's magic number
  from the answer, then sends `PING 2` and `PING 3` straight to it.

**State:** both compile for the ND-100 and the ND-500 with nd-lang's planc and with the real
PLANC-100. The exchange does **not** run end to end in sintranx yet: XSNAM (naming a port) is not
built in XROUT, and the ND-500 builds stop at their first MON 513B (ndchat `src/tests/README.md`).

## The chat client starting up - measured

![Chat client start-up](images/xmsg-chat-start.svg)

The real `CHAT:PROG` (ND-100, real PLANC-100 build, from the install floppy) run in sintranx with
`--mon-log` makes these XMSG calls first. The registers are from the log (ndchat
`src/docs/XMP-ROUTINE-CALLS.md`):

| Log no. | Function | A in | D in | X in | Out |
|---|---|---|---|---|---|
| 1 | XFOPN (12B) | 12B | 0 | 57B | T 1, A 1 (port 1) |
| 59 | XFGET (2B) | 310B (200 bytes) | 0 | 74B | T 1, A 161610B (the message) |
| 60 | XFWRI (7B) | 1777B | 14B (12 bytes) | 0 | T 1: the letter header, name `*CHAT` |
| 61 | XFWRI (7B) | 2037B | 30B (24 bytes) | 14B | T 1: the letter text |
| 62 | XFSCM (10B) | 161610B | 1 | 110B | the run stopped here on 2026-12-05: XFSCM was not built then |

XFSCM (set current message) has since been measured on lane 2 and built in ndmonlib (commit
a235237); the [API reference](api-200B.md) shows the state of the ndmonlib commit this site was
built from. What the client does after it is not measured yet. Which XMP library routine made which of
these calls is **not validated** - see [XMP library routines](xmp-library.md).
