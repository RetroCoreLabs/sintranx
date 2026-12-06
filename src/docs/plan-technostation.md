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
