# Plan: TADADM, COSMOS file server, printing, user environment, SIBAS

Status: analysis, 2026-12-07. Owner decisions 2026-12-07: TADADM copies BOTH parts (TADADM and SINTRAN's
TAD driver) in a new ndmonlib library, libxmsg's tad_responder only as a test partner; every XMSG service found
is supported, printing included (built in, switchable to the real ND programs). Every fact names its source. NOT FOUND or NOT MEASURED means it was not in
the sources read. The owner's goal (2026-12-07): sintranx is a TADADM server (CONNECT-TO over XMSG,
local and remote) and a COSMOS file server, as close to real SINTRAN as possible. Printing, the user
environment and SIBAS are wanted too.

## 1. TADADM in real SINTRAN

- TADADM is an RT program built into SINTRAN: RT description `TADAD`
  (NDInsight `SINTRAN/NPL-SOURCE-2/NPL-CLEAN/03-SIN3-GEN.NPL:273`), segment 36B (`04-SIN4-GEN.NPL:460`),
  loaded by `READ-BINARY COS-TADADM 36` (COSMOS Operator Guide ND-30.025.02, appendix F).
- It writes TAD datafields in SINTRAN memory through the alternative page table: PORTNO, DERROR,
  DFLAG, TADTYP, DRIVER, FLAGB and -45B (NDInsight `SINTRAN/TAD/TADADM-CARVE.md` section 3a). It also
  starts the level-10 TAD driver. So the real binary cannot run on MON calls alone
  (`analysis-tadadm-connect-to.md`).
- **TADs:** a table of up to 96 datafields, TAD number = 768 + index, free when PORTNO = 0
  (TADADM-CARVE.md section 4). Each TAD is a TADnn RT description in the generation source
  (`03-SIN3-GEN.NPL:444-491`). Which generation parameter sets the count: NOT FOUND. Lane 2 has 10 TADs
  (768-777).
- **CONNECT-TO** as measured on lane 2: see `analysis-tadadm-connect-to.md`. After the bind, SINTRAN's
  level-10 driver (INIBDR, INISND, BDRINP; STOTAD and BDDSCN for stop and disconnect;
  `MP-P2-TAD.NPL:307,382,398`) carries every character.
- **Log-in through a TAD:** NOT MEASURED. On lane 2 ESCAPE gave "SYSTEM UNAVAILABLE".
- **Listing:** `@TADADM` (TAD/TYP RESERV ESCAP PORTNO TERMNO USER SYSTEM), `@START-TADADM`,
  `@STOP-TADADM` (Operator Guide 3.2.1-3.2.3). Also CONNECT-TO's RECONNECT-TAD, TERMINAL-STATUS, and
  `SINTRAN-SERVICE *DUMP-DATAFIELD`.
- **Telnet over TCP does NOT use TADADM:** a telnet log-in sits on an MTAD terminal (1029), measured
  2026-12-07 (TADADM-CARVE.md section 5).

## 2. COSMOS

- **File server:** FSART "uses TADADM to allocate one TAD" and runs the file server on it as a
  terminal, up to 4 servers with 29 open files each (Operator Guide, around line 2581). So the real
  `*FA-SERVER` needs TADADM.
- **RT programs:** XROUT, XTRACE, XFTRA (file transfer), COSPO (spooling), FSART, TADADM, the
  COS-FA-USER client parts, and SPRTn per printer.
- **On the ND packs** (scan of the ND archive, file names only): COS-TADADM, COS-CONN-TO, COS-FA-SERV,
  COS-FSART, COS-XFTRA, COS-SPOO-SER, COS-COSP, COS-DEF-PRIN and others in (COSMOS-BASIC) E02/E04/F03.
- **Printing** (Operator Guide chapter 7):
  1. The user writes to a local peripheral file `COSMOS-SPOOLING` (device 1731B).
  2. COSPO sends it with XFTRA to the remote printer's queue.
  3. SPRTn prints it.
  4. COS-SPOOL-SERVIC defines printers.
  MON 240B, 40B and 55B are involved; their contracts have not been read.
- **What exists to build on:** RetroIO has no print server. libxmsg has an FA client only.

## 3. User environment

- **Calls:** 317B ExecuteCommand, 320B UELogin, 321B UEAdministrator, 342B UELAMUFunction (432B is
  SIBAS, not user environment), from `Operations/SINTRAN/USER-ENVIRONMENT-GUIDE.md:334-380`, a
  secondary write-up. The real manual ND-60.194 is not in the repository.
- **How it works:** ESC on a UE terminal logs in as USER-ENVIRONMENT and runs UE-LOGIN, which shows
  menus. The server is the RT program UEXPS.
- **On the packs:** the files are there, in (USER-ENVIRONMENT).

## 4. SIBAS

- **What it is:** database processes SIB2A..SIB2X as RT programs; on the ND-500, SERV2A. Started with
  SIBAS-SERVICE (SIBAS II Operator Manual ND-30.009.3).
- **How programs talk to it:** MON 304B, 305B and 506B, over RT-common, not XMSG. How a remote SIBAS
  is reached: NOT FOUND.
- **On the packs:** (DIALOG-SYS), (FLOPPY-USER) and (SIBAS-TEST).

## 5. What exists for sintranx

| Piece | Where | What it is |
|---|---|---|
| CONNECT-TO answering side | libxmsg `tad/tad_responder.c` (1301 lines) | Answers the TAD protocol itself and gives a shell, checked byte for byte against real D102. Not SINTRAN's split into TADADM plus a level-10 driver. |
| TAD and FA servers in C# | RetroIO `Xmsg.Servers` `TadServer.cs` (2663 lines), `FaServer.cs` (2855 lines) | A file server on one folder. |
| RT in ndmonlib | ndmonlib | RT hand-off to the host; TADADM's XMSG calls built. Open: M74, M75, M78 (152B), M79. |

**Missing:** TAD datafields, a TAD driver, and a background program per TAD.

## 6. Options

- **A. libtadadm in ndmonlib, modelled on TADADM plus SINTRAN's TAD driver,** from the J/L NPL source
  and lane-2 measurements:
  - TAD records in MonSystem;
  - a TADnn background session that reaches ENTER;
  - the `*TADADM` port;
  - the commands `@TADADM`, START-TADADM and STOP-TADADM.
  This is the base for remote log-in and for the real file server.
- **B. Run the real TADADM binary:** not workable. It writes SINTRAN memory and level-10 registers
  directly.
- **COSMOS file server:** built-in C, from RetroIO's FaServer on libcosmos. A setting switches it off
  so the real FSART, COS-FA-SERV and XFTRA run on TADs instead; that path needs Option A first.

## 7. Order of work

1. Measure on lane 2: log-in through a TAD (CONNECT-TO to lane 2 itself, then ESC), and the open
   TADADM fields (word 22B, -45B, the other type bytes).
2. In ndmonlib: TAD records and a TAD background session that reaches ENTER.
3. libtadadm and its commands. Test: CONNECT-TO from this machine, and WHO-IS-ON shows 768.
4. The built-in C `*FA-SERVER`, ported from RetroIO.
5. The real FSART, COS-FA-SERV and XFTRA behind the switch.
6. Printing: spool files (240B, 40B, 55B), COSPO, XFTRA, SPRTn. Then printing in nd100x, RetroCore
   and nd-120 once the requirements are known.
7. The user environment (optional): 317B, 320B, 321B, 342B, and the log-in hook at ESC.
8. SIBAS: 304B, 305B, 506B, and SIB2x as RT.
9. Telnet over TCP: it does not go through TADADM. A telnet log-in lands on an MTAD terminal (1029,
   MTDFTYP 11). From the ndinsight session, 2026-12-07; a peer claim, to be checked against the NPL
   source before it is built on:
   - the TCP/IP card and SINTRAN share one memory mailbox per session (request word 1 = connect,
     2 = disconnect; answer 0 done, 1 no free datafield, 316B line not connected);
   - the input and output are byte rings (input at word 40B with 64 bytes, output at word 100B with
     384 bytes, measured on the TCP/IP machine);
   - the card wakes SINTRAN through the PIOC ring.
   Sources: NDInsight SINTRAN/Network/COSMOS-XMSG-VS-TCPIP-ON-ETHERNET.md item 10, NPL MP-P2-PIOC-DRIV
   and MP-P2-TERM-DRIV (MTMBINI, PIOMMTAD, MTG00/MTP00); RetroIO Xmsg.Node/src/Tad/MtadMailbox.cs and
   its tests. For sintranx this means MTAD terminals in ndmonlib fed by a telnet server on the host side
   (nd100x already emulates the card).

Not read yet: RetroIO `Xmsg.Ndfs`, the COSMOS user and programmer guides' print commands, and the
Supervisor manual's TAD lines.
