<!-- nav: 6 -->
# XMP library routines

PLANC programs (the chat, XECHO, XPING) do not call MON 200B themselves: they call the routines of
ND's **XMP library** (`XMP-100-1-B02:BRF` on the ND-100), each of which makes one or more XMSG calls.
The library's own description is `Developer/Languages/Application/COSMOS-XMP-LIBRARY.md` in the
NDInsight repository.

## Routine to function - from the sources

The routines the chat programs use and what each is for, as read from the sources
([XMSG plan](../sintranx/docs/plan-xmsg.md) section 5). The one-to-one rows follow the routine names;
the library code itself (`XMSG-LIBRARY-L03.BRF`) has not been read, so the inside of each routine is
**not validated**.

| Routine | What it does | XMSG work |
|---|---|---|
| XMPFOPN | open a port | XFOPN |
| XMPFCLS | close a port | XFCLS |
| XMPFGET | take a message buffer | XFGET |
| XMPFREL | give a buffer back | XFREL |
| XMPFWRI | write into a buffer | XFWRI |
| XMPFREA | read from a buffer | XFREA |
| XMPFSND | send | XFSND |
| XMPFRCV | receive | XFRCV |
| XMPFMST | message status (the sender's magic number) | XFMST |
| XMPOPNM | open a port and give it a name | XFOPN, then a letter to XROUT with XSNAM |
| XMPOPCN | a connection port with seats | XROUT XSCRS |
| XMPINFC | give a seat back | XROUT XSNSP |
| XMPROUT, XMPSEND | send through XROUT / to a magic number | letters through XROUT; XMPSEND also straight to a magic number (XPING) |
| XMPBLET | build a letter in the program's memory | no call |

## What the log shows

From the MON-LOG of the real CHAT-MON and CHAT programs in sintranx (ndchat
`src/docs/XMP-ROUTINE-CALLS.md`, 2026-12-05). The order matches the source (CHAT-MON's sendAdmin:
XMPFOPN, XMPBLET, XMPFGET, XMPFWRI header, XMPFWRI text, XMPROUT):

| Calls seen | Read as |
|---|---|
| XFOPN | XMPFOPN |
| XFGET (200 bytes) | XMPFGET |
| XFWRI, XFWRI | XMPFWRI, XMPFWRI (header, text) |
| XFSCM | the first call of XMPROUT - a **guess** from the source order, until the library code is read or the log shows the calls after it |

Still to measure: XMPROUT after XFSCM, XMPSEND, XMPFRCV, XMPFREA, XMPFMST, XMPFREL, XMPOPNM, XMPFCLS,
XMPINFC, XMPFM2P/P2M, and how XMSG errors are mapped to the library's own status codes.
