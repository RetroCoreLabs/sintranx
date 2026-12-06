# Plan: XMSG in sintranx's kernel

Next: RT loading (5b) for CHATSER from the real install files and the small test programs (5c); the
ND-100 and .snx chat builds against their servers; XECHO.SNX once nd-lang's .snx XMPOPNM passes -1 to
XFREL (row C7). The ND-500 chat runs end to end (row C8).

The owner, 2026-12-04: "start XMSG in the kernel now". NOTIS-DS-NO-D04, the chat server, server
monitor and chat client, and TADADM / CONNECT-TO all wait on it ([PLAN.md](PLAN.md)). This plan holds
outstanding work only; what is built is said once, in the section it belongs to.

The XMSG code itself lives in ndmonlib (owner, 2026-12-03: full XMSG in ndmonlib, serial and TCP,
tested with CONNECT-TO and TADADM). ndmonlib's own plan, `docs/plan-xmsg.md` there, holds the
kernel model, the network layer and its step list; this file says what sintranx needs, in which
order, and how it fits sintranx's threads.

## 1. What XMSG is inside SINTRAN III (every fact with its source)

| Fact | Source |
|---|---|
| XMSG is SINTRAN III's message system: a program opens a **port**, takes a **message buffer** from XMSG's memory, writes bytes into it and **sends** it to another port; the receiver reads it and may send the same buffer back. The two programs may be on one machine or on two | COSMOS Programmer Guide ND-60.164.3 (NDInsight `Operations/Cosmos/`), appendix A sections 1-2 |
| Every program reaches XMSG through one monitor call, MON 200B: T = the function (XF*) with option bits in its high byte, A, D, X the parameters; status back in T: >0 done, 0 not finished, <0 an XE error; A, D, X not kept | guide appendix A section 2; NDInsight `SINTRAN/XMSG/DOC/XMSG-API.md` section 1 |
| The function numbers: XFDUM 0, XFDCT 1, XFGET 2, XFREL 3, XFRHD 4, XFWHD 5, XFREA 6, XFWRI 7, XFSCM 8, XFMST 9, XFOPN 10, XFCLS 11, XFSND 12, XFRCV 13, XFPST 14, XFGST 15, XFSIN 16 ... XFP2M 23, XFPRV 30, XFRTN 31, XFRRH 32, XFSMC 36, XFALM 38, XFFRM 39, XFRRE 41, XFCPV 42, XFWRT 43, up to XFGSM 47 (decimal) | ND's own `XMSG-VALUES-L.SYMB` (NDInsight `SINTRAN/XMSG/`), version L, 87.01.05 |
| Option bits (bit numbers): XFSYS 7, XFTCM 8, XFSEC 9, XFROU/XFRDI 10, XFFWD 11, XFBNC/XFRES/XFRMR 12, XFHIP/XFRRO/XFEXC 13, XFWAK 14, XFWTF 15 (wait); the function decides what a shared bit means | same file |
| The ND-500 reaches XMSG through 512B and 513B, which re-issue 200B for its shadow task on the ND-100 | ndmonlib `docs/plan-xmsg.md` section 3 (carve folders `512B-XMSGCallA`, `513B-XMSGCallB`) |
| A port is known outside by a 32-bit **magic number**: A = system number, D = (port << 7) \| a 7-bit random part 1..126 drawn from an LCG | carved, XMSG kernel L03 `ZCRMG` 131055B, `ZRAND` 131152B (NDInsight `SINTRAN/XMSG/DOC/XMSG-MAGIC-NUMBER-LAYOUT-CARVED-2026-07-26.md`) |
| A port can get a **name** (`*TADADM`); names belong to **XROUT**, itself an XMSG program; a program that knows only a name sends a **letter** to XROUT, which forwards it. Letters: 4-byte header (serial, service, length), then parameter blocks | guide appendix B; `XMSG-API.md` section 4 |
| The kernel tables: a task block (XT) per user, a port block (XP, 7 words), a message element (3 words: XMCHN chain, XMHAB bank, XMHAW header address) pointing at a message header (XM block: status, size, length, current port) in the buffer space; table starts X8TSK, X8PRT, X8MES in XMSG's base field | ND's own `XMSG-POFTABS-L03.SYMB` (NDInsight `SINTRAN/XMSG/`), lines 130-200 and 400-430 |
| Sizes on a VSX L system: 200B ports, 400B messages, 120B tasks, the largest message 4704B (2500) bytes | release notes ND-210373L section 1 (NDInsight `Installation/Installation-Description/ND-210373L-EN.md`) |
| A user task is disconnected (its ports closed, its messages freed) when it returns to the command processor and at log-out; an RT program at its end | guide appendix A section 3.1.5 |
| A program that waits (XFWTF) is suspended until a message arrives; a "wake up" bit (XFWAK) lets a program wait for one of several ports | guide appendix A sections 3.1.3, 3.1.4 |
| On the lane-2 pack XMSG is running after the boot: XFDUM gives X 1 (one start) | nd-lang probe MONXA, `docs/measurements/xmsg-first-functions-2026-12-04.md` |

## 2. What is measured on lane 2 (SINTRAN III VSX/500 L, XMSG M00, nd100x)

nd-lang probes `tools/image/nd100-probes/MONXA.MAC`, `MONXB.MAC`, `MONXC.MAC`; the numbers are in
nd-lang `docs/measurements/xmsg-first-functions-2026-12-04.md`. Every call came back at P+1.

| Function | Answer |
|---|---|
| XFDUM (T 0) | T 1, A 010214B (the password), D 006707B (the configuration mask), X 1; inputs do not matter |
| XFGET (T 2, A bytes) | T 1, A the message id, D X kept. Ids 161610B, 161613B, 161616B, ... (3-word elements); a released id comes back; over 4704B: XEILM (-21), A kept |
| XFREL (T 3, A id) | T 1, A kept; A 0: XEIBP (-6) |
| XFOPN (T 10) | T 1, A the port: 7, then 10B, on a fresh boot |
| XFP2M (T 23, A port) | T 1, A 144B (the system number, 100), D (port << 7) \| random; A 0: XEIPN (-22) |
| XFCLS (T 11, A port) | T 1, A kept; a closed port: XEIPN (-22) |
| XFSND (T 12, AD magic, X port) | T 1 (to its own port) |
| XFRCV (T 13, A port) | T 1 (XMTNO), A 021666B (the hashed magic), D the message id, X the length |
| XFDCT (T 1) | T 1, A 0 |
| XFSND with XFSEC + XFROU + XFRRO (T 023014B), A 0, X the own port | T 1, A 1, D kept, X not fixed (0 once, kept once); the letter goes to the local XROUT (probe MONXE) |
| XFRCV of XROUT's answer | T 2 (XMROU), A 020000B \| port << 7 \| random part (the sender's own port), D the letter's own id, X its length; there at the next call (MONXE) |
| XFRCV with XFWAK (T 040015B, D 1777B, X 1) with a message waiting | received as with no option: T 2, A 021666B, D 161610B, X 132B (MONXE F, 2026-12-05) |
| XFRCV on an empty port, no option or XFWAK | T 0, A D X as loaded, back at once (MONXK, MONXL, MONXM, MONXN); XFWAK sets the port's wake-up bit (guide) |
| XFSND (no option) from port P2 to the magic number of P1, then XFRCV on P1 | XFSND T 1, A 1, D X as loaded; the receive, with or without XFWAK: T 1, A 020000B \| 10B << 7 \| random, D the id, X the length (MONXK, MONXL) |
| The system number in a magic number | the host's: sintranx's setting `SINTRANX/settings/XMSG.json` in the root (`system_number`, default 900, with a comment; owner 2026-12-05), given to ndmonlib (`mon_xmsg_system_set_number`) at the core start; lane 2 is system 100 |
| The hashed magic number XFRCV gives in A | (system << 11) XOR the low word, 16 bits: XMSG kernel L03 MFRCV 126217B LDD 140,B; 126220B SHA ZIN 13; 126221B REXO SD DA (carved 2026-12-05). With system 100 it is 020000B XOR the low word, the 020000B seen on lane 2; 900 gives 020000B too. Only system 100 was measured |
| The random part of a magic number | ZRAND seeded, whenever its seed is 0, from SINTRAN cell 004137B = ATIM2, the low word of ATIME, the 20 ms clock since the system start (L07 SYMBOL-1-LIST, NPL MP-P2-2 ENT13); consecutive ports got 071B/146B, 066B/107B (ndmonlib BUGS M58, fixed) |

The 2026-12-05 numbers are in nd-lang `docs/measurements/xmsg-receive-wake-2026-12-05.md`.

XROUT's answer to XSLET for a name nobody holds: the same buffer, byte 1 = 2 (XRUNN). Lane 2's names
(XMSG-COMMAND `LIST-NAMES,,`): port 3 `*XM-FIDO`, 4 `*BOPCOM-CONTROL`, 5 `*BOPCOM-DATA`; ports 1, 2, 6
have none. nd-lang `docs/measurements/xmsg-xroute-letter-2026-12-04.md`.

## 3. What sintranx has today

- ndmonlib's MON 200B register door for ND-100 programs: XFDUM, XFGET, XFREL, XFOPN, XFWRI, XFREA,
  XFRHD, XFMST, XFRCV (no option, XFWAK, XFWTF alone), XFCLS (a port, -1, -2) and XFSND to XROUT
  (T 023014B, A 0) as measured; every other function stops by name
  (ndmonlib `src/handlers/mon_200B_XMSGFunction.c`, BUGS M59).
- XROUT as an XMSG task of its own in ndmonlib (`src/support/mon_xrout.c`, owner 2026-12-03 "own
  task, real hooks"), run on the kernel thread right after a letter is sent to it: XSLET to a name
  nobody holds is answered XRUNN, as lane 2 answers. Its name table is empty: XSNAM is not built.
- The XMSG tables are in ndmonlib's MonSystem (`MonSystem.xmsg`), owned by the kernel thread.
- `sx_core_start` starts XMSG (`mon_xmsg_system_start`), as the lane-2 pack does at boot.
- When a program is back at the @ prompt, sintranx disconnects its XMSG task on the kernel thread
  (`run.c`, `xmsg_end_call` -> `mon_xmsg_session_end`), as SINTRAN III does (section 1).

## 3a. Every XMSG function and where it stands

The user functions and XROUT services are the ones the SINTRAN III Communication Guide ND-60.134.2
lists (NDInsight `Reference-Manuals/`, contents pages 10-11, sections 4.3 and 4.4.2); the numbers are
from `XMSG-VALUES-L.SYMB` (section 1). State is ndmonlib's MON 200B door
(`src/handlers/mon_200B_XMSGFunction.c`) and XROUT task (`src/support/mon_xrout.c`) as pinned now.
"Built" = answered as measured on lane 2; "stops" = the program is halted by name; "not looked at" =
neither measured nor in the door (the door stops it by name like every function it does not know).

| No. | Function | Guide | State |
|---|---|---|---|
| 0 | XFDUM | appendix A | built (no option bits; with one: stops) |
| 1 | XFDCT disconnect | 4.3.1.5 | built (T 1, A D X as loaded, MONXO; ndmonlib 68b0c62) |
| 2 | XFGET reserve buffer | 4.3.2.1 | built |
| 3 | XFREL release | 4.3.2.3 | built; after any XFREL the task has no current message (MONXR K L); a message not the program's: stops |
| 4 | XFRHD read header | 4.3.2.7 | built, also A -1 (current message) |
| 5 | XFWHD write header | 4.3.2.5 | kernel core only; door stops |
| 6 | XFREA read | 4.3.2.6 | built |
| 7 | XFWRI write | 4.3.2.4 | built, with and without XFRES |
| 8 | XFSCM set current message | 4.3.2.13 | built: T 1, A D X as loaded, the message current (and the port's with D >= 0); XEIBP, XEBFC, XEIPN (nd-lang probes MONXP, MONXR; ndmonlib a235237); another program's message and D 0 with no port: stop |
| 9 | XFMST message status | 4.3.2.12 | built for an own XFGET buffer and for -1 (the current message; none XENDM); of a received message: stops |
| 10 | XFOPN open port | 4.3.1.1 | built without options; XFPRM (permanent port): not looked at |
| 11 | XFCLS close port | 4.3.1.2 | built: a port, -1, -2 (no permanent ports, so -1 = -2); a port of another program: stops |
| 12 | XFSND send | 4.3.2.8 | built: the letter to XROUT (XFSEC+XFROU+XFRRO, A 0) and no option to a local magic number (T 1, A 1, D X as loaded; MONXA J, MONXK, MONXL; ndmonlib d4a9a6e); to another system, a stale magic number, -1 (reply) and every other option form stop |
| 13 | XFRCV receive | 4.3.2.10 | built: no option, XFWAK, XFWTF alone (wait on the program's thread); A the hashed magic number, (system << 11) XOR the low word (XMSG kernel L03 MFRCV 126217B-126221B, carved); XFWTF+XFWAK: stops |
| 14 | XFPST port status | 4.3.1.3 | not looked at |
| 15 | XFGST general status | 4.3.1.4 | not looked at |
| 16-22 | XFSIN, XFSRL, XFABR, XFABW, XFMLK, XFMUL, XFM2P | not in the guide's user list | not looked at (XFM2P in the kernel core only) |
| 23 | XFP2M port to magic | appendix A | built: T 1, A the system number, D port << 7 \| random; A 0 XEIPN (MONXA E F, MONXC I J; ndmonlib d4a9a6e); a port the program does not hold, and no system number set: stops |
| 24-29 | XFRIN, XFCRD, XFSTD, XFDIB, XFRIB, XFWIB | 4.3.3 (XFDIB, XFRIB/XFWIB) | not looked at |
| 30 | XFPRV | - | not looked at |
| 31 | XFRTN return message | 4.3.2.9 | not looked at |
| 32 | XFRRH receive and read | 4.3.2.11 | not looked at |
| 33 | XFDUB define user buffer | 4.3.2.2 | not looked at |
| 34-47 | XFWDF ... XFGSM | not in the guide's user list | not looked at |

| XROUT service | Guide | State |
|---|---|---|
| XSLET send letter | 4.4.2.4 | built for a name nobody holds (answer XRUNN); a held name: stops |
| XSNAM name a port | 4.4.2.1 | not built (stops) |
| XSCRS create connection port | 4.4.2.2 | built for the XMPOPCN letter (MONYB); a letter with no seat left comes back XRBUS, not secure (MONYC) |
| XSNSP more seats | 4.4.2.3 | built: XRSOK on the connection port, the count added; XRMMP without parameter 1 (MONYC); a count of 0 or less stops |
| XSNUL, XSGNM, XSGNI, XSCNM, XSREM, XSGMG, XSCMG | 4.4.2.5-4.4.2.11 | not looked at |
| XSDRN, XSDMC, XSGMC, XSLKI | 4.4.2.12-4.4.2.15 | network: after one machine |
| XSTIN, XSTCL, XSDTC (trace) | 4.4.2.16-4.4.2.18 | not looked at |

Open defects with it: ndmonlib BUGS **M59** (what the kernel core does not have measured: MESAD and
RPORT values, port and message choice, XFM2P 2 vs 3, errors per wrong argument, buffer space, the
displacement after XFRCV; XFWTF+XFWAK; a send to a port with the wake-up bit; 135B WaitForRestart;
ESCAPE while waiting; the system number, which gates XFP2M and XFSND with a magic number - section 8).
M65 is fixed and case L settled (ndmonlib 677011a, nd-lang `docs/measurements/xmsg-second-port-2026-12-05.md`):
an empty XFRCV leaves A D X as loaded, with or without XFWAK, and a message from a program's second
port to its first arrives there; MONXE, MONXF and MONXG had received on port 0 by a probe fault.

## 4. Which functions NOTIS-DS-NO-D04 calls first

From the monitor-call log of a headless sintranx run (MON-LOG), root of its own, the three installer
commands typed as SYSTEM first (`LOAD-REENTRANT-SEGMENT (SYSTEM)DS-SEG1-D04 DS1D`, the same for
DS2D, `DUMP-PROGRAM-REENTRANT NOTIS-DS (SYSTEM)NOTIS-DS-NO-D04 DSD`), then `NOTIS-DS-NO-D04`.
All XMSG calls go through one wrapper in segment DS1D (132B), at 153424B-153434B: `LDF ,B -172`
(T A D), `LDX ,B -167`, `MON 200`, `STF`, `STX` - the function comes from its caller, as in
XMSG-COMMAND (NDInsight `SINTRAN/XMSG/DOC/XMSG-COMMAND-MON200-CARVE-2026-07-27.md`).

| Call (log no.) | Registers in | What |
|---|---|---|
| 21 | T 0, A D X 0 | XFDUM |
| 22 | T 2, A 2000B, D 070672B, X 063170B | XFGET 1024 bytes; gets 161610B |
| 23 | T 12B, A 161610B, D X as before | XFOPN; gets port 1 |
| 24 | T 7, A 61770B, D 132B, X 0 | XFWRI the 90-byte letter: XSLET (101B) to the name `*UEXPM`, user parameters 8, -9, -10 (`USERNAME AUTHORIZ LANGUAGE`), -11 to -13 |
| 25 | T 023014B, A 0, D 132B, X 1 | XFSND with XFSEC + XFROU + XFRRO: the letter to the local XROUT, from its own port 1; XROUT answers XRUNN, as lane 2 does (no `*UEXPM` there either) |
| 26 | T 040015B, A 1, D 1777B, X 1 | XFRCV with XFWAK on port 1: receives XROUT's XRUNN answer, out T 2, A 020275B, D 161610B, X 132B (re-run 2026-12-05, sintranx pins ndmonlib 36dc9c5, nd100x 76e4853) |
| 27 | T 4, A 177777B, D 020323B, X 161610B | XFRHD of -1, the current message (nd-lang probe MONXH on lane 2): out T 1, A 000002B, D 000126B, X 177406B, the answer's bytes 0-5 (byte 1 = 2, XRUNN) |
| 28 | T 3, A 161610B, D 1, X 1 | XFREL of the answer: T 1, A D X as loaded |
| 29 | T 13B, A 1, D 072114B, X 063170B | XFCLS of port 1 (nd-lang probe MONXJ on lane 2: T 1, A D X as loaded, also with messages queued or kept, and for -1 and -2; a closed port XEIPN): out T 1, A 000001B, D 072114B, X 063170B (re-run 2026-12-05, sintranx pins ndmonlib e22384c, nd100x a07295b) |
| 30 | MON 323B | SegmentOverlay, back in the main segment |
| 31-96 | MON 2B | OutByte: `Error occured when trying to communicate with UE server: 16962` |
| 97 | MON 0B | the program ends by itself (picture `images/programs-2026-12-05/notis-ds-no-d04-6.png`) |

The XMSG calls all run now. NOTIS-DS-NO-D04 ends at once because its letter (XSLET to `*UEXPM`)
was answered XRUNN: no program holds the name `*UEXPM`, in sintranx as on lane 2 (lane 2 holds only
`*XM-FIDO`, `*BOPCOM-CONTROL`, `*BOPCOM-DATA`). The next blocker is not XMSG: a User Environment
server program that registers `*UEXPM` (section 8). What 16962 (041102B) stands for, and whether the
real NOTIS-DS-NO-D04 prints the same line on lane 2, is not measured.

DS2D (segment 133B) holds 15 more MON 200 instructions (words 26566B-62550B of `SEGMENTS/133.SEG`);
what they do is seen as the run gets further.

## 5. What the chat programs and TADADM need

| Program | Source | What it uses |
|---|---|---|
| chat client `CHAT`, server `CHATSV`, control `CHATMON` (PLANC, ND-100 and ND-500 builds) | nd-lang `tests/corpus/ndinsight/CHAT*.PLNC`, `docs/chat/status.md` | the XMP library: XMPFRCV, XMPFWRI, XMPFGET, XMPFREA, XMPFSND, XMPFREL, XMPFOPN, XMPFMST, XMPFCLS, XMPFFRE, XMPFWDF (each one XF function), XMPOPNM (open + XROUT XSNAM), XMPOPCN (XROUT XSCRS, a connection port with seats), XMPINFC (XSNSP, a seat back), XMPROUT and XMPSEND (letters through XROUT), XMPBLET (builds a letter, no call). The server runs as an RT program (`@RT CHATSER`) |
| On the ND-500 | nd-lang `docs/chat/status.md` | the same through MON 513B: all six domains stop at their first 513B under nd500x today |
| CONNECT-TO | NDInsight `SINTRAN/XMSG/COS-CONN-TO-E02.PROG` | a letter to `*TADADM` on the named system (the name in the letter body, measured on the wire, `XMSG-API.md` section 5); its MON 200B list is not carved |
| TADADM | NDInsight `SINTRAN/XMSG/COS-TADADM.BPUN` | the TAD server, an RT program; wire side measured (libxmsg `tad/`); its MON 200B list and its other calls are not carved |

To learn the exact lists: run each one in sintranx with MON-LOG, as NOTIS-DS above, and on lane 2
where sintranx stops on an unmeasured case.

## 5a. Chat (owner, 2026-12-05: "can we get the chat app running")

Goal: the server CHATSER running, CHAT in two terminal windows as two users who see each other's
lines, CHAT-MON showing the server. From now on the XMSG functions are built in the order chat
needs them.

How the server is loaded, read from the install floppy (NDInsight
`SINTRAN/XMSG/dist/NDCHAT-INSTALL-2026-09-02.img`, `CHATRT:MODE`, `CHATBOOT:MODE`, `README:TEXT`)
and the admin manual section 3.3: ND's RT-LOADER links `CHATSV:BRF`, `CHATLIB:BRF`,
`XMP-100-1-B02:BRF`, `MON-CALL-1B-A00:BRF` and `PLANC-1BANK-F00:BRF` into a new segment
(`RELEASE-SEGMENT`, `NEW-SEGMENT n,2,,,`, five `LOAD`, `END-LOAD`), sets the RT description
(`CHANGE-RT-DESCRIPTION`: CHATSER, priority 75, the segment, start address blank, ring 2), then
`@RT CHATSER` starts it. On a later boot `@RT CHATSER`, then CHAT-MON `SET-NAME` and
`START-TRUNK`.

Blockers, in the order chat meets them:

| # | Blocker | State |
|---|---|---|
| C1 | Loading CHATSER: sintranx has no segments, no RT descriptions and no RT-LOADER | owner 2026-12-05: build real RT loading (section 5b); after XFSCM and 513B |
| C2 | `RT` and `ABORT` by name, RT program start on its own thread | section 5b |
| C3 | The client needs `DDBTABLES-D:VTM` (the terminal table) or it ends with `'DDBTABLES-D :VTM' FILE DOES NOT EXIST` before any XMSG call | run 2026-12-05 with NDInsight `SINTRAN/XMSG/DDBTABLES-D11.VTM` copied as `(SYSTEM)DDBTABLES-D:VTM`; which version the lab machines hold is not checked |
| C4 | The real client `CHAT:PROG` (install floppy), run in sintranx with `--mon-log`: prints `joining (LOBBY) as SYSTEM`, makes MON 200B XFOPN, XFGET 310B, XFWRI 14B and 30B bytes (the letter: XSLET to `*CHAT`, `SYSTEM`, `LOBBY\|B02-1340`), XFSCM (T 10B, A 161610B, D 1, X 110B: built, ndmonlib a235237, nd-lang probes MONXP and MONXR), then stops at **XFSND with XFROU alone** (T 002014B, A 0, D 0, X 1) | Built (ndmonlib 25dd53e): T 1, A 1, D X as loaded, and a letter sent without XFSEC to a name nobody holds is released, not returned (nd-lang probe MONXS; COSMOS Programmer Guide ND-60.164.3, XFSEC). Run 2026-12-05 on pins nd100x 23ece9e, ndmonlib e04e8f3: CHAT draws its screen (`[1 no room yet]`), polls XFRCV (empty, as nobody holds `*CHAT`) and stops at **MON 267B TimeOut**: no ND-100 entry (no work part `mon_work_267B`). Next: measure 267B from an ND-100 program on lane 2, build it as 104B's wait. CHAT-MON:PROG makes no XMSG call at start: it prints its banner and waits at `C-M:` for a command, so "only its first XFOPN answered" is not what this run shows; its XMSG calls come with a command |
| C6 | ND-500 chat builds (nd-lang's OCHATSV, OCHAT, OCHAT-MON, OCHATKT, OCHATVT) stop at their first XMSG call: MON 513B, not in ndmonlib's name table, 2 arguments, Arg[0] 10 (decimal), Arg[1] 0 / 5060 / 5000. NDInsight `513B_XMSGCallB.yaml` (from MP-P2-N500.NPL `A5XMSG`/`B5XMSG`, one body for 512B and 513B): the function is masked with 77B, so 10 = 12B = LFOPN, open port, the same first function as the ND-100 client. That Arg[1] is the magic number to open with is a reading, not measured | 513B and 512B built (ndmonlib 4f153d5, probe G513A). With three parameters XFGET, XFREL and XFP2M answer as with six (ndmonlib e04e8f3; probe G513B, [measurements-xmsg-513b-three-2026-12-05.md](measurements-xmsg-513b-three-2026-12-05.md)); with two the answer is not settled and stops by name. Run 2026-12-05 on pins nd100x 23ece9e, ndmonlib e04e8f3: OCHAT prints `joining (LOBBY) as SYSTEM` and stops, as do OCHATSV, OCHATKT and OCHATVT, at **512B XFWRI**, a buffer in ND-500 memory (not measured: G513A did no buffer function). OCHAT-MON waits at `C-M:`. Next: measure XFWRI/XFREA through 512B/513B on lane 2 |
| C7 | Runs 2026-12-05 on ndmonlib 840cc75 (nd100x d96b82b), root a copy of nd-lang `/tmp/ndchat-sx`, one terminal each | PING/PONG: ND-100 RXECHO + RXPING print `XPING DONE` (earlier run, `images/programs-2026-12-05/pingpong-nd100-*.png`). ND-500 XECHO.DOM + XPING.DOM: all three PONGs and `XPING DONE` (513B XFCLS with two parameters built, nd-lang probe G513J). XPING.SNX against XECHO.DOM: `XPING DONE`. XECHO.SNX stops at "513B XFREL of 000077B" inside its XMPOPNM: nd-lang's .snx runtime (`runtime/xmp_snx.c`, XMPFREL(own flags, 63)) passes 63 where the real XMP-500-B02 in XECHO.DOM passes -1 at the same call (#7 of both MON-LOGs); reported to nd-lang, not ours. OCHATKT `passed 49 failed 0`, OCHATVT `passed 48 failed 0`, both end. OCHATSV: stopped at 513B XFM2P (26B) with five parameters, now built (nd-lang probe G513K); prints `CHATSV: room open, port 1 command 2 trunk 3` and waits. Next: XECHO.SNX after nd-lang's fix; OCHAT and OCHAT-MON against OCHATSV |
| C8 | ND-500 chat end to end, 2026-12-05, pins ndmonlib 8fd8130, nd100x d01a3a3; root a copy of nd-lang `/tmp/ndchat-sx` with `ndfs.pages_reserved` / `ndfs.pages_used` added for SYSTEM and GUEST in its USERS.JSON (OCHATSV creates `(SYSTEM)CHATH1:DATA` with 200 pages, and ndmonlib refuses a create with a page count for a user without them, by name) | OCHATSV:DOM in terminal 1 (SYSTEM), OCHAT:DOM in terminal 2 (SYSTEM) and in terminal 3 (GUEST: desktop locked, GUEST logged in), OCHAT-MON:DOM in terminal 4. The second OCHAT joined as `SYSTEM` too and was refused "nickname 'SYSTEM' is taken": nd-lang's OCHAT asks MON 214B GetUserName for directory 0 user 0, which is SYSTEM on any machine (lane 2 G2: (0,0) SYSTEM'), not for its own user - nd-lang's program, reported. The server then stopped at XROUT service 121B (XSNSP, its XMPINFC giving the refused seat back): measured (nd-lang probe MONYC, `docs/measurements/xmsg-xsnsp-2026-12-05.md`) and built (ndmonlib 8fd8130), with the letter to a connection port with no seat left (comes back XRBUS). Then `/nick GUEST` joined; each client shows the other's lines; OCHAT-MON `STATUS` gives `SEATS 2/16`, `LIST-MEMBER` lists SYSTEM and GUEST in LOBBY. Pictures `images/programs-2026-12-05/chat-nd500-ochatsv.png`, `chat-nd500-ochat-system.png`, `chat-nd500-ochat-guest.png`, `chat-nd500-ochat-mon.png` |
| C5 | The server's calls, found with MON-LOG once C1 and C2 run: expected from section 5 XROUT XSNAM, XSCRS, XSNSP, letters through XROUT; nd-lang's reading of the sources (ndchat `src/docs/MON-CALLS.md`) adds XMPFM2P and XMPINFC | not run yet |


## 5b. RT loading (owner, 2026-12-05: "build real RT loading")

Goal: the real install files `CHATRT:MODE`, `CHATBOOT:MODE` and `CHATSV:BRF` (install floppy, 5a)
work unchanged in sintranx, as on a real machine.

Measured on lane 2, 2026-12-05 (nd-lang `docs/measurements/rt-loading-lane2-2026-12-05.md`, three runs):
the loader prompt `*`; the prompts of CHANGE-RT-DESCRIPTION (eight, in order), DECLARE-PROGRAM
(`RT-DESCRIPTION ADDRESS:`), WRITE-PROGRAMS / WRITE-REFERENCES / LIST-FREE-SEGMENTS (`OUTPUT FILE:`),
HELP (`COMMAND:`); `NEW SEGMENT NO:`, `NO PRIORITY IN:  CHATSER` (LOAD of a PLANC BRF makes the RT
program), `NO SUCH RT-PROGRAM NAME`, `THIS COMMAND IS NOT ALLOWED NOW` (before END-LOAD), `WARNING;
ALLOCATING AN EMPTY SEGMENT!`, `SEGMENT NOT USED`; priority read in octal; the LIST-RT-DESCRIPTION
screen (PASSIVE / IN TIME QUEUE, segments, NPIT, APIT, RING, priority, start address, last started,
CPU time, registers); ILLEGAL PARAMETER for an RT name that does not exist; ABORT silent; CHAT-MON
SET-NAME / START-TRUNK / LIST-TRUNKS / STATUS answers. **CHATRT:MODE as written puts its `2` on INITIAL
PAGE TABLE (NPIT 2B), not RING**, and that CHATSER died at start (page fault for non-demand, page 220B);
with RING 2 at the RING prompt (as on D100) it started. Reported, not changed: the install file is
nd-lang's/ndchat's. Not measured yet: what NEW-SEGMENT does with its first parameter, RELEASE-SEGMENT of
a used segment, the "REPLACING?" question of a second LOAD, LIST-RT-PROGRAMS.

Measured and built 2026-12-06 (nd-lang `docs/measurements/rt-brf-load-lane2-2026-12-06.md` and
`rt-commands-lane2-2026-12-06.md`, runs RTL2-RTL4): LOAD of the five CHATSER files gives lane 2's 24644
words and 124 symbols (ndmonlib af09cde, BUGS M73); the sintranx shell hands lines to the loader, also
the lines of a MODE job (echo `LINE` CR LF; ndmonlib 1c505f1); RT, ABORT and LIST-RT-DESCRIPTION of an
unknown name give ILLEGAL PARAMETER, LIST-RT-DESCRIPTION of a program never started prints its PASSIVE
screen (ndmonlib 3af8dc9, BUGS M74). CHATRT:MODE (with PLANC-1BANK-I01 for F00) ran on lane 2 through to
CHAT-MON. In sintranx (run 2026-12-06, pins ndmonlib 1c505f1, root a copy of `/tmp/ndchat-sx` with the
five BRF files) it gives `@ABORT CHATSER` ILLEGAL PARAMETER as lane 2, starts the loader, and stops by
name at `RELEASE-SEGMENT 2529`: lane 2 answered `SEGMENT NAME NOT DEFINED` and then let 2529 stand for
the segment NEW-SEGMENT 2529 made (LOAD ...,2529 and SEGMENT ONE 2529 went to 132B), which ndmonlib's
loader does not have (it reads octal numbers only). After the stop the job's next loader line ran as a
command (ILLEGAL COMMAND, BATCH JOB ABORTED). Next after that in the file: the `Y` line after the first
LOAD (lane 2 printed nothing; what Y is to the loader is not known), then RT CHATSER (step 5). The job's
long `@cc` lines also give "CC: not done: more or longer parameters than were measured".

Build plan, each step with the test that proves it (build nothing until the step before is green):

1. **MonSystem records** (ndmonlib): segments (number, pages, the BRF loaded) and RT descriptions (name,
   address, priority, segment one/two, start address, ring, NPIT, APIT, state). Test: unit test that
   creates, lists and frees them; the numbers WRITE-PROGRAMS printed on lane 2 are not copied (sintranx's
   table is its own) - only the forms.
2. **RT-LOADER dialogue** as a command program in ndmonlib's command layer, prompt `*`, the commands
   measured above with their exact prompts and answers; an unmeasured command or form stops by name.
   Test: a dialogue test that types run 3's lines and compares every answer byte for byte with the
   transcript in the measurement, and run 1/2's error answers.
4. **RT, ABORT, LIST-RT-DESCRIPTION of a started program**: RT hands the program to the host (step 5);
   the screens after RT and after ABORT (rt-commands-lane2-2026-12-06.md section 3) need the running
   program's state. Test: those screens field by field.
5. **sintranx: an RT program runs** on its own thread through `subsys/program.h`, user RT, no terminal;
   its device-1 output goes to the console window (terminal 1) and to its log marked as a sintranx
   addition, device-1 input gives error 5 (plan-rt-services.md). Test: DEV1A and DEV1B RT-loaded in
   sintranx print `S 000101 N 000005` and `177777 177777 S 000102 N 000005` as on lane 2.
6. **CHATSER from the real files**, with run 3's lines (and CHATRT:MODE through @MODE once that is
   measured); then OCHAT/CHAT clients against it (C5). Test: `CHATSV: room open, port ...` on the
   console and LIST-RT-DESCRIPTION IN TIME QUEUE, as on lane 2.

## 5c. The small XMSG test programs (owner, 2026-12-05)

Agreed with nd-lang (same names and wire text as its PLANC versions in ndchat `src/tests`); each
fits on one screen and runs on lane 2 too, so its output is compared, never guessed. Sources and
expected output go in `src/tests/xmsg/` with ctest entries. ND-100 MAC first, then ND-500.

- **XECHO** (RT program, needs 5b): names its port `XECHO` (XSNAM, as XMPOPNM), prints
  `XECHO READY`; for each message prints `XECHO GOT <text>`; "PING ..." goes back as "PONG ..."
  to the sender's magic number, anything else as "ERR <text>"; "STOP" answers "STOPPED", prints
  `XECHO STOPPED`, closes, ends.
- **XPING** (ordinary program): n = 1..count (3, or 1-99 from the command line, device 0); the
  first "PING n" as a letter through XROUT (XMPBLET + XMPROUT form), the rest by send to the magic
  number from the reply; prints `XPING <n> SENT`, `XPING <n> GOT PONG <n>`, then `XPING DONE`;
  closes its port.
- On any XMSG error: `<PROG> ERROR <function> <status octal>B`, then end. CR LF line ends.
  Optional **XSTOP**: sends STOP, prints the reply.
- Then two XPINGs at once in two terminal windows through one XECHO, and XPING built for ND-500
  (through 513B).
- Needs before it runs in sintranx: XSNAM and a held name in XROUT (section 3a), XSLET to a held
  name, XFSND with XFROU alone (C4), XFRCV of a letter, and 5b for XECHO.

## 5d. XMSG tests beyond these (owner, 2026-12-05): to plan when 5c runs

Unit tests per function in ndmonlib (now: test_calling, test_xmsg); performance (messages per
second between two programs on the kernel thread); volume (all ports and message buffers in use,
the largest message, a full queue); and across subsystems: ND-100 to ND-100, ND-100 to ND-500,
ND-500 to ND-500, each to a .snx program, each pair both ways.


One machine first: ports and messages between programs on sintranx's kernel thread. The network
(HDLC, serial, TCP) comes after, as ndmonlib's plan steps 7 and 8.

1. NOTIS-DS-NO-D04: build each XMSG function it calls, in order, each measured on lane 2 where the
   register answer is not already known (section 2). Calls 21 to 29 run (XFCLS built in ndmonlib
   e22384c, nd-lang probe MONXJ); the program then ends with "Error occured when trying to
   communicate with UE server: 16962" because nobody holds `*UEXPM`. Needs the owner: which program
   serves `*UEXPM` and whether it is run in sintranx (section 8).
2. XFWAK's RT wake-up of a program (no call waits for it: 135B WaitForRestart is not built), and
   XFWTF with XFWAK. XFWTF alone is built (ndmonlib 25569d9): a queued message at once; with none
   the program waits on its own thread (the run library's call wait, as 104B) until a message is
   queued on a port, then the call is made again (section 7).
3. XROUT as its own task in sintranx (owner, 2026-12-03, "own task, real hooks"): XSNAM, XSCNM,
   XSLET, XSGIN, XSCRS, XSNSP; the port-close kick (5PKOC).
4. The chat server (RT program) and client on ND-100 in sintranx, then the ND-500 builds through
   512B/513B, then the .snx builds.
5. TADADM as an RT service and CONNECT-TO to the local machine ([PLAN.md](PLAN.md), TADADM and
   CONNECT-TO); a TAD with a log-in session of its own ([plan-sessions.md](plan-sessions.md)).
6. The network layer (ndmonlib with libxmsg), then CONNECT-TO to another machine.

## 7. How it fits sintranx's threads

- The XMSG tables are part of MonSystem and belong to the kernel thread, like every other ndmonlib
  record (skill `sintranx`, kernel thread). Every MON 200B is run there by `sx_kernel_call`, as
  every other monitor call is.
- A call that must wait (XFRCV with XFWTF and nothing queued) must not hold the kernel thread. The
  way already built for a terminal read (BUGS S6: ndmonlib sets `ctx->wait_requested`, the call
  returns on the kernel thread, the wait is made on the program's thread, then the call is made
  again) is the one to use: the program's thread waits on a wake that the kernel thread gives when
  a message is queued on one of the program's ports (XFSND to it, a port close for secure
  messages). Built in ndmonlib 25569d9: the 200B door asks for a call wait (mon_request_wait, as
  104B), the nd100x run library makes it on the program's thread (mon_xmsg_wait), and the kernel
  moves MonSystem.xmsg_events whenever a message is queued on any port; the call is then made
  again. A secure return on a port close does not exist yet, so it moves nothing.
- An RT program (the chat server, TADADM) is a program with no terminal; it needs an XMSG task of
  its own (today a program's task is its session's background program, BAKnn) - with
  [plan-rt-services.md](plan-rt-services.md).
- Native programs (`subsys/native`) reach the same tables through the same door, on the kernel
  thread ([plan-native-apps.md](plan-native-apps.md)).

## 8. Open questions (not measured)

- Which programs hold lane 2's ports 1, 2 and 6 (no name; LIST-PORTS and LIST-TASKS do not exist
  in XMSG 210373M). Port 3 is `*XM-FIDO`, 4 and 5 `*BOPCOM-CONTROL` and `*BOPCOM-DATA`.
- `*UEXPM` is held by UEXPS, User Environment's profile server (RT program,
  `(USER-ENVIRONMENT)UE-PSERVER-C02:PROG`), on port 9: User Environment C02 installed on a copy of the
  lane-2 pack, `UE-FUNC-C START`, then XMSG-COMMAND `LIST-NAMES,,` (nd-lang
  `docs/measurements/user-environment-lane2-2026-12-05.md`). NOTIS-DS-NO-D04 on that pack: logged in
  at the plain SINTRAN log-in it prints `You must be logged in thru User Environment to use NOTIS-DS.`;
  logged in through the UE log-in form it prints `000056B: No such file name` (its database was not
  installed). Open: the XSNAM letter UEXPS sends and what NOTIS-DS asks `*UEXPM` (no XMSG trace taken);
  UEXPS in sintranx - it is an RT program started with `RT UEXPS` by `UE-FUNC-C START`, and it was not
  tried in sintranx in this round.
- The local system number sintranx should have (lane 2: 100); until it is settled, no function that
  gives a program a magic number (XFP2M) is open. Whether the 020000B in the hashed magic number
  depends on it is not known.
- What MON 200B answers with XMSG not started.
