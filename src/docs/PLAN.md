# sintranx plan

Next (owner, 2026-12-09): the phases run top to bottom; inside a phase, top to bottom.
A change to how a SINTRAN III command behaves also updates its section in nd-lang `docs/plan-sintran-commands.md`, in the same commit (fixed items deleted, never ticked).

Phase 1 - a test sintranx for the owner (now)
- [ ] one sintranx built from master, in its own folder with its own SINTRAN root and MCP port, that the owner
  starts himself: every ND-100 and ND-500 program from the ND archive in the root (src/tools/fill-run-root.sh),
  plus the COSMOS programs (CONNECT-TO = COS-CONN-TO-E02.PROG, the file server and file-transfer programs);
  a short page in the user guide saying which program is where and how to start it (owner 2026-12-09)
Phase 2 - CONNECT-TO and the COSMOS file server against real SINTRAN (the private D100 copy, HDLC)
- [ ] a message to a closed port ends the whole link: real SINTRAN answers XEIMA; needs a libxmsg change
  (requested from hdlcgw 2026-12-09; ndmonlib BUGS M79 item 6)
- [ ] sintranx link faults found in the RetroServer run (nd-lang docs/measurements/retroserver-sintranx-2026-12-08.md):
  a dropped TCP connection ends the listener for good (the closed-port fault is the item above); both
  sides answer the idle link poll forever
- [ ] COSMOS file server and client against real SINTRAN on nd100x (HDLC, then Ethernet), both directions,
  before RetroServer
- [ ] COSMOS file server: the built-in server is service FASERV (cosmos/fa.h, off by default); left:
  the cases it stops by name (BUGS S64, ndmonlib BUGS M90), a run against real SINTRAN on nd100x; switch to the
  real FSART/COS-FA-SERV; lane-2 capture when hdlcgw asks
  Also the COSMOS client side (owner 2026-12-09): sintranx as a client of a remote file server -
  COPY-FILE/LIST-FILES naming a remote system (D100(SYSTEM)NAME:TYPE), and the FILE-TRANSFER program
  (ND's own program, or ours on libxmsg fa_client), working against real SINTRAN on the D100 copy first
- [ ] TADADM's FD poll: sintranx sends FD every 57.00-57.07 s, lane 2 57.10-57.20 s (BUGS S63); the poll FD
  to a partner on this system is not built (which TADs the walk takes, 110006B, not read; ndmonlib BUGS M79)
- [ ] lane 2: role 80h/C4h; what sets role 40h/54h and frame flags 92h/96h (ndmonlib BUGS M79)
Phase 3 - directories, disc images and the file apps (owner 2026-12-09), in this order:
  1) ENTER-DIRECTORY / RELEASE-DIRECTORY: several host folders and .IMG disc images as SINTRAN directories
     (design: plan-directories.md; ndfs library needs partial writes W1-W14)
  2) LIST-DIRECTORIES-ENTERED, DIRECTORY-STATISTICS; then RESERVE-/UNRESERVE-DIRECTORY
  3) a menu bar (drop-down menus) inside app windows
  4) file browser: a selector for DIRECTORY (the entered directories and images) and COSMOS HOST (the
     systems XMSG knows); open, view and copy files through the same file layer and the COSMOS file transfer
  4a) ND Commander (owner 2026-12-09): a two-pane file manager, left and right, each pane a local directory or
     a COSMOS host, to copy files back and forth easily (model: RetroCommander); copy, view, open, delete,
     rename through the same SINTRAN commands and COSMOS calls as the file browser
  5) for .IMG directories: CREATE-, RENAME-, COPY-, SAVE-, TEST-, REGENERATE-DIRECTORY,
     DUMP-/CHANGE-DIRECTORY-ENTRY (owner: build them for images)
  6) UNLOCK-DIRECTORY, SET-DIRECTORY-UNAVAILABLE/-AVAILABLE: not in the manuals; measure on lane 2 first
Phase 4 - the Control Panel (owner 2026-12-09)
  Rule: every Control Panel window works through SINTRAN as SINTRAN
     works: what it changes is what the matching SINTRAN commands and tables change (printers and print
     queues through the spooling commands, users through the user commands and USERS.JSON, directories
     through ENTER/RELEASE-DIRECTORY, terminals through the terminal tables, and so on). A setting SINTRAN
     has no place for is named as sintranx's own.
     One Control Panel window with an icon per area (Directories & images,
     Network, Users, Services, Terminals, Printers, Desktop, Time & date, Keyboard, Sound);
     each icon opens its own small settings window.
     Today's users, services and keys tools become three of those icons (nothing thrown away).
     - Network window: this system's XMSG system number and name, the links to other machines (HDLC over
       TCP: listen/connect, host, port, partner system), later Ethernet, the COSMOS file server on/off with
       its settings, and remote log-in (ssh/telnet)
     - Users window (today's users tool, apps/users_tool.c): the SINTRAN users (USERS.JSON) - create/delete,
       password, page quota (reserved/used), per directory
     - Services window (today's Services tool, apps/services_tool.c): every service (SSH, XMSG services such
       as TADADM, the COSMOS file server, printing, chat...) - on/off, start at boot, its settings
       (services/NAME.json), built-in or the real ND program
     - Terminals window: the terminals (number, terminal type for VTM, which window/remote line or
       telnet/ssh port it is, the background program, its modes), the 80x25 console, keyboard and font
     - Desktop window: backdrop (picture/colour), theme and colours, fonts and text size, the Start menu
       entries, the task bar, window behaviour, the 80x25 console size/scale, which monitors (later)
     - Time & date window: the SINTRAN clock and date (the 30-year date shift stored at first open, owner
       answers 2026-12-02), time zone, following the host clock or set by hand, and how dates are shown
     - Keyboard window (today's keys tool, apps/keys_tool.c): keyboard layout and national character
       variant, how host keys map to the ND terminal's function keys (per terminal type, through VTM's
       tables, never hard-coded), repeat rate
     - Sound window: output device, volume, mute, test sound
Phase 5 - printing over XMSG/COSMOS, built in and switchable to the real ND programs; later in the emulators
  - print queue manager app and the Printers window of the Control Panel; commands APPEND-SPOOLING-FILE,
    LIST-SPOOLING-QUEUE, REMOVE-FROM-SPOOLING-QUEUE/DELETE-SPOOLING-FILE, MOVE-SPOOLING-QUEUE-ENTRY,
    SET-NUMBER-OF-PRINT-COPIES, STOP-/START-/ABORT-/RESTART-PRINT, START-/STOP-SPOOLING (the app uses the
    same commands); BACKSPACE-/FORWARD-SPACE-PRINT and spooling pages later; measure on lane 2 first
  - print output, per printer: saved as a file, or as a generated PDF, in an output folder (owner 2026-12-09).
    Existing code to learn from: RetroCore Emulation.Abstractions src/Printing (PdfFolderPrintOutput,
    PrinterPdf, TextPrinterCapture, Epson/LaserJet printers) and RetroTerm src/RetroTerm.Core/Terminal/Printing
    (C#; sintranx needs it in C)
Phase 6 - links further out
- [ ] sintranx <-> RetroServer (CONNECT-TO with a real SINTRAN on nd100x passes both ways, ctest link_real_app);
  after CONNECT-TO and the COSMOS file server work against real SINTRAN on nd100x (owner 2026-12-09)
- [ ] telnet log-in (MTAD terminals via the TCP/IP card mailbox; check the ndinsight brief first)
- [ ] Ethernet: XMSG over the COSMOS Ethernet hub (libxmsg has no Ethernet transport yet: request to hdlcgw)
Phase 7 - the other XMSG services: user environment, SIBAS, and every one found
Phase 8 - defects and desktop: ndmonlib M67-M80, M84 and M87 (named stops lane 2 cannot show: 503B and
  the ND-500 form of the handlers, a terminal other than 1), S41, S48, S50, S55-S59; S3-CONFIG and NOTIS-DS back on
  the screenshots page; the overview picture (NOTIS/Tektronix, layout); form controls, terminal emulation,
  Inspector, shell at 100%, RT programs
- [ ] S41 initial commands: ENTER-DIRECTORY and APPEND-BATCH (running the job (SYSTEM)LOAD-MODE:BATC) are not
  built and are refused by name at boot; what real SINTRAN does when an initial command fails is not measured
- [ ] LIST-RT-PROGRAMS, LIST-RT-ACCOUNT, LIST-SERVERS (bak_fourth, bak_fifth fail on them; wait for the RT work)
Later - several monitors, virtual ND machines, the .snx chat client, Technostation.
- [ ] Later (low priority): sound in the window/graphics MON call (175B): extend it with sound functions (play
  sample buffers on several channels, volume, pitch/rate) for ND-100, ND-500 and native programs. Goal: a tracker
  app in the style of the Amiga Soundtracker that plays and edits MOD files (format:
  en.wikipedia.org/wiki/MOD_(file_format)). Our own design, not a copy of any program. When the call is
  designed, update NDInsight Developer/MON/calls/175B_UserDef5.yaml (emulation: block + changes:) in the same
  piece of work (owner 2026-12-09). Plan only.
- [ ] Later (low priority): event sounds: sintranx plays a short sound ('jingle') on system events - e.g. log-in,
  log-out, start-up, shut-down, window open/close, error, message arrived. Steps: (1) make the full list of
  events; (2) brainstorm the jingles with another AI model from that list, then create them (our own sounds);
  (3) play them automatically on each event. The Control Panel Sound window gets: a master volume for all event
  sounds, a volume per event, and per event an 'off' (no sound for this event) (owner 2026-12-09).


Outstanding work only; finished items are deleted. The overall plan and its background are in
nd-lang `docs/plan-modern-sintran.md`.

## Desktop

- **Terminal windows can be resized**: the font scales automatically so the 80x25 screen always fills the
  window (the console stays 80x25 - only the text size changes) (owner 2026-12-09).
- **Task manager**: shows the task list (start menu, "Task manager"). Each new part adds
  itself to `system/tasks.h` when it starts: the kernel thread, the file system, COSMOS, XMSG,
  RT programs. The program a terminal runs replaces "shell" in its row. A list longer than
  25 rows needs scrolling.
- **Remote users**: ssh is there ([ssh-server.md](ssh-server.md)); left: telnet and public
  keys. Size (80 x 25) and national characters wait for the windows to have them.
- **The overview picture's missing window**: a program drawing NOTIS graphs or Tektronix output,
  added to `src/tools/scenes/overview.json` when the terminal has its Tektronix plotter
  ([plan-tektronix.md](plan-tektronix.md)) or the NOTIS-BG test runs.
- Ideas, to be refined as the system grows (owner, 2026-12-01).

## Standard form controls (owner, 2026-12-05)

The window service (MON 175B, `src/win/wincall.h` `SxWinElementKind`) has ten element kinds
today: label, button, container, menu bar, menu, menu item, text area, text field, list and
drawing. A field whose answer is a choice from a fixed list, a yes/no or a number is therefore a
typed text field. Example: "Kind" in the Virtual machine window.

**New element kinds**, drawn by the window manager in the theme, worked by keyboard (Tab order,
arrows, Space, Enter), mouse and MCP, with an event when the value changes:

- drop-down list (closed field + list that opens under it; optionally typed-in "combo" form);
- radio buttons (a group, one chosen);
- check box (on/off, and a third "mixed" state for a group);
- number field with up/down arrows (min, max, step; refuses other text);
- list box with several rows chosen at once;
- slider;
- tabs (pages in one window);
- group box (a frame with a title around related fields);
- progress bar;
- a disabled/greyed state and a tooltip for every control.

Each new kind is a 175B element: its function codes, properties (value, choices, min/max,
enabled) and events go into NDInsight `Developer/MON/calls/175B_UserDef5.yaml` in the same
piece of work, so ND-100, ND-500 and .snx programs get the same controls. The MCP tools read and
set them by element, like text fields today. Tests: each control from keys, mouse and MCP, and
the "text does not show whole" check covers the new kinds.

**Then switch the tool windows**, field by field (the labels are from the code; which values
each choice field takes is to be read from the code before building, not guessed):

| Window | Field | Control |
|---|---|---|
| Virtual machine (`apps/vm_tool.c`) | Kind | drop-down |
| | CPU no, Memory Kw, Terminals | number fields |
| | Disks | list with Add/Remove |
| | Boot | drop-down (from the disks listed) |
| | HDLC, Ethernet | check box each, with the settings beside it |
| | Start, Stop | drop-down or radio buttons (check the values the code accepts) |
| | Name, Comment | text fields (stay) |
| Services (`apps/services_tool.c`) | Run | check box |
| | Start mode | drop-down or radio buttons |
| | Depends on | list with several chosen |
| Users (`apps/users_tool.c`) | Pages | number field |
| Keys (`apps/keys_tool.c`) | Colours | drop-down or colour choice |

Also: the file browser, the text editor's dialogs (`apps/editdialogs.c`), the question boxes
and every later settings window use these controls from the start.

## Terminal emulation (after the editor and graphics; owner, 2026-12-02)

- The on-screen keyboard window (the K box in a terminal's title bar) has no test that clicks it:
  the window manager's part and the console's part are unit tested, the clicks in main.c are not.
- A VT100 window (an ssh line) has no on-screen keyboard: RetroTermWeb has only the TDV 2200's.
- TDV 1200 in the console windows' Terminal menu, after VT100 (owner, 2026-12-09: "and also later
  tdv 1200 when that is done"). Confirm the model with the owner first: the windows already are
  TDV 2200 terminals (RetroTermWeb's TDV 2200, the model RetroTerm emulates). A TDV 1200 exists:
  RetroTerm (C#) lists "TDV1200" as an emulator type (RetroTerm.Core TerminalControlCommands.cs,
  ConfigurationManager.cs), and DDBTABLES-G06:VTM has types 110 "Tandberg TDV 1200/1 ND-NET" and
  113 "Tandberg TDV 1200/1 ND-NOTIS". RetroTermWeb (the C terminal sintranx uses) has no TDV 1200;
  it would be ported there from RetroTerm first, with its tests.

## Inspector: the debugger tool for SYSTEM (owner, 2026-12-02)

"we shluld add some debug windows in sintranx for system, to list all structures and have a waut to
navigate the structure arrays or listings  - visually". After the subsystems and the log-in sessions, as their
records are among the things shown. Not designed yet; the first thoughts:

- A start menu row "Inspector" (owner: "should be a debugger tool available on on the start menu,
  maybe called Inspector"), for the admin group (first only SYSTEM); read only.
- A list of the structures on the left, the entries of the chosen one in the middle, the fields of
  the chosen entry on the right; a field that points at another entry leads to it, and back.
- Visually: the structures are drawn as boxes with lines to what they point at, an array as a row of
  numbered cells; a click on a box or cell goes into it, with a way back. The lists above are the
  same data as text. The drawing uses the drawing areas of the window call.
- Shown: the SINTRAN records of ndmonlib (system, sessions, programs, open files, reservations), the
  sintranx records (log-in sessions, program records, subsystems, task list, window call objects and
  event queues, kernel queue).
- The kernel's records are read on the kernel thread and copied out, never read from the window's
  thread. Numbers octal by default, as in the ND tools.
- Each structure describes its own fields in one table in its own folder; the window knows no
  structure by name. The same tables serve an MCP tool.

## Shell

- **TAB completion of programs** in the directory (commands complete already).
- **When a program runs** (:BPUN, :PROG, :PSEG/:DSEG, :DOM and other binaries), its terminal
  reads and writes behave as SINTRAN III's (ndmonlib's terminal driver), not as the shell's.
- Program completion needs the file system in the core; until then TAB completes commands only.

## TADADM and CONNECT-TO (as soon as XMSG is up; owner, 2026-12-02)

"we shoukd queue up that we need to het tadadm to work as soon as we have xmsg up and running, then
connect-to can connect to local machine or over the network, and we could probably learn what tadadm
running as a rt program needs to be able to work. maybe we should analyse tadadm and connect to and
thei mon usage asap afer xmsg is implemented."

In order:

1. What TADADM as an RT program says about RT programs in general goes into
   [plan-rt-services.md](plan-rt-services.md).
2. CONNECT-TO to the local machine with the real program (see Next), then to another machine over the
   network.

Test still to come: the same log-in between two machines.

## Chat server, server monitor and chat client (as soon as XMSG is in the kernel; owner, 2026-12-04)

"i want to bring in the chat server and server monitor and client applications as soon as possible after
we have xmsg into the kernel".

Straight after XMSG works in sintranx's kernel, beside TADADM and CONNECT-TO above: bring in the chat
server, the server monitor and the chat client. Which programs these are (nd-lang's PLANC chat
programs: ND-100, ND-500 and .snx builds), what each needs from XMSG and the system, and the order, is
worked out when XMSG is in. The end goal stays the same: the chat client and server run on the host,
emulated, and on real ND-5000 (nd-lang `docs/plan-modern-sintran.md`).

## Later phase: virtual ND machines

Full SINTRAN III machines inside sintranx, a VM manager, virtual cables for XMSG lines and
virtual switches for ethernet: `plan-virtual-machines.md`. Not early; the early work keeps room
for it (a VM console window kind, a start menu item, a task manager group).

## Kernel

- **A MON call that waits** (a terminal read with no key typed) must give the kernel thread
  back and be resumed when its key comes, as SINTRAN III sets a waiting program aside
  (BUGS.md S6).

## Waiting on the nd-lang session

- Next pin move (nd-lang, 2026-12-02; the ndmonlib and nd500x commits were not pushed then):
  `mon_session_remove(NULL)` once after `mon_init` frees terminal number 1, BAK01 and SCRATCH01 for the
  first window (BUGS S21); 30B and 27B know BAK01 to BAK99, BAK05 up from L07's symbol list only.
  nd500x `nd500_debugger`: `nd500_dap_start(NULL, port)`, `nd500_dap_add_machine(m, number, name)` a
  program, `nd500_dap_remove_machine` before the machine is freed and with no CPU lock held; dumps with
  `nd500_dump_load`. An ND-500 dump made before its MAP block version 2 is refused by name.

- The numbers of ND-100 and ND-500 machines are fixed (`SX_ND100_MACHINES`, `SX_ND500_MACHINES`, 16 each): a setting a system manager can
  change, with the scheduler the owner asked for (plan-rt-services.md Q2).
- nd500x inside nd100x is still built without its MON libraries (ND500X_WITH_NDMON=OFF);
  nd-lang to switch it on when the parent has a `mon` target.
- One library call in nd100x (and nd500x) that sets up the machine exactly as `--shell` does,
  so sintranx does not copy front-end code (asked 2026-12-01). Running :PROG/:BPUN/:DOM waits
  on it.

## Question boxes and log-out (owner, 2026-12-03) - what is left

- **Who asks**: the lock and the password change are fields on the log-in page, not boxes, so they have no
  title band yet; programs have no icons of their own yet, so every box shows a drawn question or warning
  mark.

## Services: the ssh server and the Services tool (owner, 2026-12-03) - what is left

The service manager (`src/services`) keeps each record as a JSON file `SINTRANX/services/NAME.json` in
the SINTRAN root, beside `USERS.JSON`, outside every user's folder (owner, 2026-12-04; `service_file.h`), starts services after the ones in their AFTER, and SYSTEM has the tool "Services"
(`src/apps/services_tool.c`, a start menu row for SYSTEM only). Left:

- The ssh server is the only service. Records of other programs (`PROGRAM=(SYSTEM)X:PROG`) wait for V3 of
  plan-rt-services.md; a `.json` record of a service sintranx does not have is not read.
- The question boxes (Stop / Cancel) are not clicked by a test; the MCP answer "stop" and the tool's
  actions (`sx_svc_act`) are tested. The tool's window is not drawn in a test.

## Users: what is left (owner, 2026-12-03)

CREATE-USER, DELETE-USER, LIST-USERS and GIVE-USER-SPACE are ndmonlib's commands; sintranx carries them
out at @ and over ssh, and SYSTEM has the tool "Users" (`src/apps/users_tool.c`, a start menu row for
SYSTEM only) that types the same commands, no second way. Left:

- **Soon (owner, 2026-12-04): password reset in the Users tool.** SYSTEM sets a new password for any
  user, or clears it, without knowing the old one; it asks first in a system question box naming
  the user. It goes through ndmonlib like the other actions, not a second way; if ndmonlib has no
  command for a reset by SYSTEM, measure SINTRAN's own way on lane 2 first and add it to ndmonlib.
- TAKE-USER-SPACE is not in the window (measured in one form only).
- The question box (Delete / Cancel) is not clicked by a test, and the window is not drawn in a test;
  the tool's actions (`sx_users_act`) and its list are tested.

## SINTRAN command parsing at 100% (owner, 2026-12-04)

Analysis: [analysis-bak-100.md](analysis-bak-100.md). Decided: the @ prompt gets SINTRAN's exact
parsing as a step-by-step port of the carved command processor code (segment S3CP, no source
exists), commands still carried out through ndmonlib on sintranx's files; one prompt, no separate
BAK program. Commands that need what sintranx lacks (RT programs, segments, accounting, devices)
parse and ask exactly as SINTRAN, then refuse plainly; each refusal is listed and tested. Batch
processors as on SINTRAN, inside sintranx, measured on lane 2 first. Proof: one corpus of command
lines and MODE files run on lane 2 and on sintranx, compared byte for byte, no allowed differences.
Order: finish the carve (main loop, name compare, ILLEGAL COMMAND, errors 341B/342B, MODE, BATCH,
APPEND-BATCH, program start); the comparison harness and first corpus; the command table as data;
lookup and dispatcher; the MODE engine; parameter reading command by command, most used first;
batch.

## Reentrant programs and RT programs (owner, 2026-12-03)

Now (quick): programs always run emulated on nd100x; around them a name table (name, program, start,
restart) shaped like SINTRAN's reentrant subsystem table, filled by DUMP-REENTRANT,
DUMP-PROGRAM-REENTRANT, DEFINE-REENTRANT-PROGRAM, DELETE-REENTRANT and shown by LIST-REENTRANT; found at @
after the commands and before :PROG files (abbreviations as SINTRAN). A program's pages are loaded once
and shared by every user's CPU; each run gets a private copy of the pages it writes (SINTRAN's
copy-on-write, Real Time Guide chapter 15). RT <name> and ABORT <name> start and stop RT programs by name.
The commands are C in ndmonlib (nd-lang). No segment numbers and no RT-LOADER yet: a program or mode file
that needs them stops with a named error.
Later (backfill): real segments, RT descriptions, RT-LOADER, MON 167B/212B, from the carve
(NDInsight re/command-processor/, carving started 2026-12-03) and lane-2 measurements (the six listed by
the research: LIST-REENTRANT, a DUMP/LIST/DELETE cycle, two users at once, name clashes, warm/cold start,
ND-500 standard domains). Open: whether nd100x can map one page into several CPUs.

## NOTIS-BG graphics test (owner, 2026-12-05) - when ndterm's TDV 2200 graphics are done

Come back to this as soon as the ndterm session reports that its C terminal library
(RetroTermWeb) supports TDV 2200 Tektronix graphics (the TD720 board). Then: run NOTIS-BG C04's
example charts inside sintranx and test them, following
[notis-bg-graphics-test.md](notis-bg-graphics-test.md): the library test against the xterm byte
streams first, then the install, the run, the comparison with the D102 captures, and an MCP test.

## Two sintranx talking XMSG to each other (owner, 2026-12-06)

The owner wants to start two sintranx, on one machine or on two, and connect them so XMSG
programs (chat first) talk between them, as two real ND machines did. Each link is chosen in the
sintranx settings (system name and number per machine, already a setting: XMSG.json, default 900),
and each sintranx shows its links in a window and over MCP.

Three ways to connect, all carrying the same XMSG datagrams:

1. **HDLC framing, byte-stuffed over TCP** - the same frames as a real HDLC line, the form nd100x's
   `--hdlc` bridge and the real machines use (ndmonlib `docs/plan-xmsg.md`, steps 7 and 8: the
   wire layer `libxmsg`, then the TCP and serial transports in the host). One sintranx listens, the
   other connects. The same link also reaches nd100x running a real SINTRAN III, which is the
   test that proves it.
2. **XMSG directly over Ethernet, as XMSG/COSMOS did originally.** The frame format and how a
   machine finds the others are to be read from the COSMOS manuals and measured (captures of the
   COSMOS Ethernet hub on TCP 5010 exist; skill xmsg-decode) before anything is built. How sintranx
   reaches a real or virtual Ethernet from a desktop program (raw sockets need rights; a TAP
   device; the virtual switch in `plan-virtual-machines.md`) is to be analysed first.
3. **Through a gateway: XMSG carried over TCP or UDP, via RetroServer** (the C# side, RetroIO).
   Which wire form RetroServer offers today is to be read from RetroIO before planning; RetroIO's
   XMSG server stays the only other XMSG server (owner rule), so this is a link to it, not a new
   server.

Order: after chat runs on one sintranx (owner's order), and together with the two-layer XMSG
library, since the wire layer is the library's second layer. Tests: two kernels joined by a byte
pipe in one unit test; two sintranx on one machine in the app test; sintranx to nd100x `--hdlc`
with real SINTRAN III; then two machines, by hand.

Added by the owner, same day:

- **XMSG-COMMAND**, SINTRAN's program that starts and configures the XMSG links, is likely to be
  needed: find out how it sets up HDLC links and the Ethernet links, then either run the real one
  in sintranx or port it.
- **The COSMOS Ethernet RT interface** (the driver interface COSMOS uses, which is different from
  the one ND TCP/IP uses) is to be found out from the manuals and the carve.
- **TCP/IP and COSMOS together.** ND TCP/IP software (telnet, ftp) should run beside COSMOS XMSG
  in sintranx. On a real ND that needed two Ethernet cards; sintranx should offer both on one host.
  How to share the host network is part of the analysis (`analysis-xmsg-links.md`).

Scope (owner, same day): **no HDLC or Ethernet controller and no driver is emulated.** sintranx
and ndmonlib carry XMSG datagrams over host transports. What is needed is how XMSG itself
behaves differently over an HDLC link and over a COSMOS Ethernet link (addressing and routing,
link start-up and finding other machines, the datagram format, sizes, acknowledgements and
retransmission, name look-up across machines, what XMSG-COMMAND sets for each), so that the
routing logic in ndmonlib's XMSG is right for each kind of link.

Lower priority (owner, same day): **ND TCP/IP over XMSG.** On a real ND, TCP/IP ran as firmware on
an Ethernet controller, and SINTRAN programs (telnet, ftp, the TCP-IP libraries) talked to it
through XMSG. Learn that XMSG interface (the messages, how the firmware is loaded and started) so
sintranx can answer it with host sockets at that interface, as the MON calls are answered, instead
of emulating the controller.

**The proof (owner, same day): chat across a trunk.** The links are done only when a chat server
in sintranx talks over a chat trunk to another chat server, and users on both sides see each
other's lines. Two far ends must work, each configured and tested:

| Far end | What runs there | Link |
|---|---|---|
| C# RetroServer with the chat installed | the C# chat server (ndchat, moved from RetroIO) on RetroIO's XMSG server | HDLC over TCP; later Ethernet or the gateway |
| nd100x running real SINTRAN III with the chat server installed | the real CHATSER, loaded from the install floppy (CHATRT:MODE), XMSG started with XMSG-COMMAND | HDLC over TCP (nd100x `--hdlc`); later Ethernet |

For each, the plan writes down the configuration on both sides (system names and numbers, the
link settings in sintranx, XMSG-COMMAND lines on the real SINTRAN, RetroServer's settings, the chat
trunk commands: CHAT-MON SET-NAME / START-TRUNK on each server), as a step-by-step guide in the
sintranx docs, and a test:

1. sintranx to nd100x with real SINTRAN III and CHATSER (scripted run, like the lane-2 runs).
2. sintranx to C# RetroServer with the chat (scripted run).
3. These two and two sintranx (one machine: ctest chat_app) across two machines, by hand, with settled screenshots of both sides.

**Where the code goes (owner, 2026-12-06):** all XMSG and communication code lives outside sintranx,
in reusable libraries:
- libxmsg (RetroCoreLabs/libxmsg) holds the HDLC framing, LAPB, the node and the wire format. Its
  folder `src/libhdlc` is the HDLC part; there is no separate libhdlc repository.
- ndmonlib holds the XMSG kernel (MON 200B, XROUT). It uses libxmsg as a submodule.
- The TCP listen/connect transport for HDLC over TCP also goes into a library, not sintranx.

sintranx only connects them and holds the settings.

## Later: several monitors (owner, 2026-12-07)

Not started. Think about how sintranx runs on a PC with more than one monitor: how it uses every screen,
and how a window is moved to another monitor. Drag and drop between monitors is not required; a way to
tell a window which monitor it should be shown on (a menu entry, a command, an MCP tool) is enough. Start
by finding out what SDL3 gives for several displays before choosing a design.

## A .snx chat client with a modern window (owner, 2026-12-06)

The owner wants a chat client built as a .snx program, so the chat gets a modern interface in a
sintranx window (MON 175B: windows, menus, buttons, text fields, lists) rather than a terminal
screen. The client itself is ndchat's (nd-lang); sintranx's part is the window call and the
standard form controls above, plus any control or event the client turns out to need, added
here when nd-lang asks.

Before it is built (owner, same day): **a brainstorm and drawn mock-ups to decide from.** The look
uses the new sintranx graphics elements (the 175B window elements and the planned form controls).
Steps:

1. Brainstorm the layouts: room list beside the messages, tabs per room and per private chat
   (`@NAME`), member list, input line with send button, unread counts, status bar (server,
   trunks), the settings window (nickname, server, colours).
2. Draw each option as a picture made from the real sintranx elements, in the sintranx look, at
   the desktop's real size: several options side by side.
3. The owner picks; the choice and the pictures go into the ndchat docs and this plan.
4. Only then: the list of 175B elements and events the chosen design needs, missing ones added to
   "Standard form controls", and nd-lang builds the client.

Owner answers (same day), see `analysis-xmsg-links.md`:

- **The Ethernet connection part** (one connection per pair of machines; working in C# RetroIO
  `NdLinkLayer`) is ported into libxmsg together with the HDLC work.
- **A direct 1:1 link** must also work: HDLC frames byte-stuffed over one TCP connection, straight
  to RetroCore running an ND-100 with SINTRAN, or to nd100x in WSL (`--hdlc`). sintranx can be
  either end: it listens as the server, or connects as the client. Both are set in its settings.
- **RetroServer** gets more than one peer machine and an HDLC link (work in the RetroServer
  repository, sent to its session). Its hub on TCP 5010 already joins many machines; what takes
  only one peer today is RetroServer's own XMSG machine (`--XmsgNode:PeerSystemNumber`, "the one
  machine it talks to", RetroServer `Program.cs` line 407).
- **XMSG-COMMAND:** the owner leans to the newest version even if it needs more work; the
  difference between the two copies is being measured before the choice.
- **ND TCP/IP:** not decided; first a deep analysis of NDInsight
  `SINTRAN/Network/COSMOS-XMSG-VS-TCPIP-ON-ETHERNET.md`.

## sintranx as a Technostation (owner's wish, 2026-12-06)

The owner would like sintranx to act as a Norsk Data Technostation, the 1988 CAD/CAM workstation
for Technovision, if possible. A wish: research first, nothing built until it says what is needed.
Plan, what is known and the research list: [plan-technostation.md](plan-technostation.md). Queued
after chat and the XMSG work; its first step is finding out whether the Technovision software
exists in the archive.

**ND TCP/IP: owner decision (2026-12-06).** Measure first, decide later. Run real ND TCP/IP under
real SINTRAN in an emulator with the emulated Ethernet card, record and decode the messages
between SINTRAN's programs and the card's program (`*TCP`, `*TCPDSERVER`), then choose how sintranx
supports it. First an analysis of which emulator makes that capture easiest: nd100x (C, its MON
200B trace and guest trace) or C# RetroCore (where real D02 TCP/IP already ran,
`Installation/Communication/TCP/RUNNING-TCPIP-ON-RETROCORE.md`, with its MON 200 trace). Queued
after chat and the XMSG links.

## The real ND-500 monitor (LOW PRIORITY; owner, 2026-12-09)

- Support the real ND-500 monitor (ND-500:PROG / `ND name`) in
  sintranx, as on real SINTRAN III. This needs the ND-100 side of the ND-500 link: MON 60B N500M and
  the monitor's own calls (carve: NDInsight .../re/ND500-SYSTEM-MONITOR/). sintranx already runs :DOM
  files directly on nd500x. sintranx is not an ND-100 with one to four ND-500/5000 CPUs attached: it
  runs as many virtual ND-5000 CPUs as it needs, one per :DOM program. So the monitor support must not
  load the swapper or microcode into emulated CPUs, and must not model the CPU-attach hardware. Only
  the user-visible monitor commands and calls matter.
