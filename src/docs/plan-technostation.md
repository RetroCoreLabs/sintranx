# Plan: sintranx as a Technostation (owner's wish, 2026-12-06)

The owner would like sintranx to be able to act as a Norsk Data **Technostation**: the 1988
CAD/CAM workstation built to run Technovision. Too little is known yet, so this is a wish. The work
starts with research, and nothing is built until the research says what is needed. This file holds
what is known (with sources), what it would mean for sintranx, and the research to do.

Sources so far: the NDwiki drafts `NDInsight/History/ndwiki-drafts/Technostation.mediawiki` and
`Technovision.mediawiki`. Those in turn cite:

- the ND-161 product sheet;
- the Service Handbook ND-NDSH02-03-EN, chapter 13 "Workstations" (January 1990);
- the installation description ND-895496-1-EN (January 1990);
- the Technovision module product sheets, ND 210702-210917;
- the GPGS-F User's Guide;
- press articles.

The drafts were read; their own sources were not checked yet. Every line below is "as the drafts
say" until it is checked.

## 1. What a Technostation was

**The idea:** one cabinet with an ND-5000 computer and built-in graphics, plus a colour monitor and
a desk unit, for one or two working places. It replaced the older set-up: a central ND-500 and,
on every desk, four separate boxes.

| Part | What it was | What sintranx would need (proposal, not checked) |
|---|---|---|
| System CPU | ND-5000 (ND-5200 / 5500 / 5700 board) | nd500x runs ND-500 code; the ND-5000 instruction differences are the nd500x question |
| I/O processor | ND-120 CPU, 2 or 4 MB | nd100x, as now |
| Graphics: LEONARDO | 68020 + vector processor, 2 MB; planes 2048 x 1024, 1280 x 1024 shown at 60 Hz; 16 colours (256 of 16 million as an option); 100,000 vectors per second | a graphics window that understands what Technovision sends to LEONARDO. Unknown: the command set, the board interface, whether a driver ran on the ND side |
| Monitor | Sony GDM 1950/1952, 19-inch colour | the sintranx window |
| CLOU II desk unit | Aristo TAB 303 tablet with stylus (300 mm square, 0.05 mm); two Sharp 640 x 400 flat "dialogue displays"; a programmable keyboard, "NOTIS-compatible"; four RS-422 lines (one per screen, the tablet, the keyboard) | tablet = mouse or pen; two dialogue screens = two terminal windows; keyboard = TDV/NOTIS mapping through VTM (owner rule) |
| Options | RS-232 ports, X.21/X.25, Ethernet, Megalink/HDLC, SCSI tape | the XMSG links work (`analysis-xmsg-links.md`) |
| Software | SINTRAN III, Technovision, ND-COSMOS, TECHNET | Technovision under the user T2000-CAD (ND 211471 basic software, revision B01) |

Earlier workstations used the same pieces separately, which gives smaller first targets:

- a graphics controller on its own line (Sigmex 6145 in "Graphics Mode 6000", Ramtek 4225,
  Pericom MG 600);
- a Summagraphics MM 1201 tablet;
- a Tandberg TDV 2200/9 text terminal.

## 2. What it would mean for sintranx (proposal)

1. **Technovision runs on sintranx's ND-500 path** (nd500x + ndmonlib): it is ND-500/ND-5000
   software.
2. **The text side** goes to sintranx terminal windows: the two dialogue displays, or one TDV 2200
   on the older workstations.
3. **The graphics side** goes to a sintranx graphics window. It answers the commands Technovision
   sends, the same way the TDV 2200 Tektronix graphics are handled (`notis-bg-graphics-test.md`),
   at the device interface, not by emulating the board's 68020 (unless the research shows that is
   the only way).
4. **The tablet** is the mouse or a pen tablet, sending what the Aristo or Summagraphics tablet sent.
5. **One sintranx desktop** could show a whole working place: monitor window, dialogue windows, a
   tablet menu overlay.

## 3. Research needed before any plan to build

Each item names its answer, its evidence, and what it decides.

1. **The software.** Are Technovision (ND 211471 and the modules), TECH-GSU-A00 (the service test
   floppy ND 250386) and the T2000-CAD files on any image in the ND archive or NDInsight? Without
   the software nothing can run. Decides whether this goes ahead at all.
2. **The documents.** Find and read ND-161, ND-NDSH02-03-EN chapter 13, ND-895496-1-EN, the
   Technovision manuals, and the GPGS-F guide's driver 73 "ND Technostation". Check the drafts
   against them.
3. **How Technovision draws.** Through which device and protocol:
   - LEONARDO on the Technostation;
   - Sigmex 6145 / Ramtek / Pericom on the older stations;
   - GPGS-F device drivers (driver 73 for the Technostation; others for Sigmex or Tektronix?).

   If GPGS-F is the layer, the smallest first target is a GPGS driver whose device sintranx already
   draws, or the Sigmex protocol.
4. **The LEONARDO interface.** How the ND side talks to the board: bus, ND-120 I/O processor, the
   DOMINO architecture, the commands. This decides whether it can be answered at the interface.
5. **The CLOU II protocols.** The tablet's format (Aristo TAB 303 / Summagraphics MM 1201), the
   dialogue displays' terminal type, the keyboard's codes and its VTM terminal type.
6. **What runs on a plain ND-500 site.** If Technovision runs on a central ND-500 with a Sigmex or
   Tektronix-type workstation, that older set-up may be the realistic first goal, before the
   Technostation's own hardware.
7. **TECHNET.** What the "networking concept" for the Technostation was, and whether it is COSMOS
   XMSG (ties into `analysis-xmsg-links.md`).
8. **Who has knowledge or files:** the Norsk Teknisk Museum (NTM 20320: a complete Technostation 51
   with two floppies), the NORSIGD GPGS manual, the NDwiki article sources.

## 4. Order

- This research is queued after chat and the XMSG work; the owner calls it a wish.
- Item 1 (does the software exist) comes first, because it decides everything else.
- Results go into this file and `docs/measurements` in nd-lang, then a build plan is written here
  and the owner decides.

## 5. Research results (2026-12-06)

Five searches were run: the web, the norsk-data.com library read in full with every reference
followed, sources outside that library, NDInsight, and every ND disk image on this machine.
Library documents are at `http://norsk-data.com/library/<section>/<file>` (plain HTTP only).
"NDSH" is the Service Handbook ND-NDSH02-03-EN in NDInsight `Reference-Manuals/ServiceManuals/`.

### 5.1 The software: not found anywhere (research item 1)

- **Disk images on this machine:** 819 different ND images opened (72,487 users and files). There
  is no user T2000-CAD, no TECH file, no LEONARDO, PLUTO, CLOU, Sigmex or GPGS file, and no disk
  labelled with a Technovision product number.
  - The only related find: a floppy with a "FORTRAN interface, patch for T2000 HSTI Software" for
    users T2000-PROG / T2000-SAVE. Whether that T2000 is Technovision's is NOT VALIDATED.
  - Not covered: images under 100 KB or over 3 GB, images inside zip files, drives other than the
    archive drive and the development folder.
- **Internet:** nothing on archive.org, bitsavers (403), ndwiki, eBay or Usenet.
- **Who may still hold media or manuals** (public routes only; contacting them is the owner's call):
  - Norsk Teknisk Museum, NTM 20320: paper brochures and a user manual in its object archive;
  - Musee Bolo, EPFL Lausanne: a Technostation given in 2006, without software;
  - Hexagon (Intergraph bought the Technovision division in 1992);
  - the norsk-data.com maintainer;
  - the ND historian Tore Bekkedal, who wrote in 2006 of a collector with every part except the desk.

### 5.2 LEONARDO

- **Board:** 16.5 MHz MC68020, a 20 MHz "VLSI Vector Processor", 2 MB (ND-161-A1 p.3); the German
  price list adds "2,5 MB Pixelspeicher und 8 Planes" (ND-SID037-A1-GE p.2).
- **The vector chip is not named in any source.** NDSH p.751 shows an "AM 95C60" label on the board
  sketch; that it is the vector processor is NOT VALIDATED.
- **On the bus:** a Multi-Function Bus card (the ND-5000 side), slot 12, DOMINO module "GRAP"
  (NDSH pp.753-755; ND-820026.1 scan p.30).
  - Contradiction, open: NDSH gives station 36B, the ND-5000 maintenance manual lists stations 30-33.
- **It runs server code loaded by the host:** the LEO-SERVER image is copied to
  `(UTILITY)PMA-GRAP-GRAP` (ND-895089-3 p.6), the DOMINO image naming rule.
- **The host talks to it through NUCLEUS and XMSG:** SINTRAN K needs LEO-SERVER 211330A01 plus
  XMSG 210373L03; on SINTRAN L both are built in (ND-895174-1 p.4). Each Technostation has a NUCLEUS
  library domain `TV-NK-LIB` on user LEO-DOMAIN.
- **Graphic Server for Leonardo (ND 211476D, ND-895089-3, 1989):** one ND-500 process, 0-9 MTADs,
  3-5 NUCLEUS ports; installer `LEO-INSTALL-D`, RT program FGISER, mode files `LEO-FGI-STAR:MODE`
  and `LEO-FGI-LOAD:MODE`; "Manual(s): None".
- **The server's commands look like GKS:** "Set Fill Area Style Index", "Set Interior Style",
  "Inquire Color Table", "Read Image", "Store Flatscreen Data" (ND-895089-3 p.7). GPGS-F driver 73
  refers to "ASAP"/"ASTI" modes "see Leonardo documentation" (GPGS-F guide appendix E).
- **Known fault:** "Polygon fill does not work on the Technostation" (ND-895519-1, TECHPPG
  known errors).
- **Not found:** the command or display-list format at byte level, the "Leonardo documentation",
  the LEO-SERVER internals, the manual 865036 "Flatscreen Graphics".

### 5.3 How Technovision draws on the older workstations

- **Sigmex 6145:** MC68000, 1 MB display list, "128 Kbyte EPROM GKS firmware", RS-232 up to
  19,200 or RS-422 at 51,200 baud (ND-9752-A1 p.2).
  - Set-up for Technovision: "Graphics Mode 6000", 7 bits even parity, XON/XOFF, "Tek Options $20"
    (NDSH pp.697-698).
  - What "Mode 6000" is at byte level: not found.
- **TWS-12 (a PC):** looks to the host like a NOTIS terminal (type 83); graphics and text on one
  line (ND-30084-1).
- **GPGS-F** is one client of the Leonardo server, not the layer Technovision itself uses.

### 5.4 Desk unit, tablet, installation, TECHNET

- **CLOU = "CAD Local Operation Unit"** (ND-SID037).
  - CLOU II: two Sharp flat screens, tablet, keyboard (NDSH p.738).
  - Cable ND 325718 carries four RS-422 lines with a pin list (pp.738, 748).
  - The flat screens are SINTRAN terminals over MTAD, devices 52-55 (p.760).
  - CTRL+HELP gives a main menu; CTRL+X three times gives a supervisor menu (p.757).
- **Tablet:** the Aristo TAB 303 emulates the Summagraphics MM series: 9600 baud, 8N1, packed
  binary, stream mode, 70 points/s (NDSH p.699).
- **Installation (ND-895496-1):**
  - user T2000-CAD, config file `(SYSTEM)TECH-CONF:CONF`, installer
    `@(TECH-INSTALL)TECH-ST-INST-I03`;
  - about 20 users (TECH-SIB, T2000-PLOT, TECH-CAD-GE/EN and others);
  - the plotter on device 52B "new plug carrier for Leonardo/MTAD";
  - manuals listed in the 865xxx series: none of them found.
- **TECHNET:** COSMOS + SIBAS; the installer loads RT program TNSSER and starts TECHNET-SERVER;
  a remote archive uses SIBAS process 100 (ND-161 p.2, ND-895496 p.8). No manual found.

### 5.5 History (for the NDwiki articles)

- **Origins:** Dietz Technovision got its CAD know-how from a Swiss company (Computer Weekly,
  3 May 1979; the NDwiki draft names Heinz Hossdorf). First systems in 1981 on Perkin-Elmer 3200
  with Tektronix vector-refresh workstations; on the ND-500 from late 1984 (ND-TECH-02-EN, 1985).
- **Autokon:** ND took over Autokon CAD/CAM in Kongsberg, which then developed Technovision.
  Sources give October 1986 and February 1987.
- **Award:** Norsk Data won the "Norsk Designbedrift-pris 1988" for the Technostation (Nationen,
  8 November 1988 p.14, at nb.no).
- **The museum's Technostation 51:** 58 kg, adapted ND-100 boards; its software floppies are
  OCE plotter drivers (DigitaltMuseum NTM 20320).

### 5.6 What it means for this plan

- **Nothing can run without the software,** so building stays parked.
- **The graphics side is reachable in principle:** the host talks to the LEONARDO server through
  XMSG/NUCLEUS ports, which sintranx already has.
  - Unknown: the message contents.
  - They could be recorded if the software ever turns up, or read from the LEO-SERVER image.
- **NDSH pages 682 (the TECHNOSTATION section) and 688 (Sigmex) are missing** from NDInsight's text:
  the conversion refused them. The page images should be converted again.
