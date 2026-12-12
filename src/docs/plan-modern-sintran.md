# Plan: sintranx, a modern SINTRAN on a host OS

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Next: finish steps 1 and 2 of `plan-sintran-state.md` (a record per running program, a record per user). Then, once the owner says go, create the sintranx repository and build phase 1 (section 6).

## 1. Goal

One app on Windows, Linux and macOS, and if it works also in the browser as WASM, that behaves like one SINTRAN III system:
- several users and several programs at the same time;
- users log in over TCP as terminals, as the shells allow today;
- a desktop UI in which every console window is one more terminal;
- a window that holds several terminals can open a new window, or start a program, as another user after giving that user's name and password.

## 2. Start point

| Part | Today | Limit |
|---|---|---|
| nd100x `--shell` | one program in one 2 x 64K word area; SINTRAN command emulation | one user, one program per process |
| nd500x `--shell` | one domain | the telnet server takes one client only |
| ndmonlib | MON calls, shared file layer, .xat rights and parity | state is being moved from globals into per-program and per-user records (`plan-sintran-state.md`) |
| Users | USERS.JSON, kept apart from RetroIO's user store (owner decision) | no login with a password check per terminal |

## 3. Shape (owner decisions 2026-12-01)

- **The SINTRAN part:** one owner of all shared state: the user list, the program table, terminals, the clock and reservations. MON calls are handed to it in a thread-safe way, one at a time, as SINTRAN does.
- **Program threads:** each running user program is a host thread with its own CPU state (an ND-100 area, or an ND-500 domain).
- **Terminals are background programs:** every terminal is what SINTRAN calls a background program (BAKnn): a terminal number, its terminal record, a login and its own command processor. A terminal can be a TCP login, a console window, or one terminal in a window that holds several.
- **The file system has its own thread** (section 8).
- **RT programs are services inside sintranx** (section 10).

## 4. Points to settle

1. **Logging in as another user uses SINTRAN's own login.** A new window or program as another user goes through the same login path as a TCP terminal: name and password, checked against the user list. Starting a program as another user WITHOUT the password is a SYSTEM right on real SINTRAN, and it is measured before anything is built.
2. **One command processor per terminal.** Each terminal keeps its own command state; nothing is shared between terminals.
3. **ND-100 and ND-500 in one app.** Design for both kinds of CPU; build ND-100 first.
4. **Time comes from the SINTRAN part.** Time slices, waiting for terminal input and the reservation queues are decided there, never by the host's scheduler.
5. **The UI is a client.** A window talks to the SINTRAN part through the same terminal interface a TCP user gets. The MCP server runs inside the app on a fixed TCP port (owner rule) and works on the same live state.
6. **Language and place (owner decision):**
   - A new repository, sintranx (WSL `~/repos/sintranx`), in C with an SDL3 user interface. It holds every user-facing part.
   - nd100x, and later nd500x, come in as git submodules. The SINTRAN layer is built on the nd100x shell mode.
   - **Every emulated MON call stays in ndmonlib.** sintranx holds no MON code.
   - Not verified: SDL3 on Windows, Linux, macOS and Emscripten. In the browser there are no host threads unless the page is built with thread support and served with the right headers, so the design must also work with one thread there. nd500x already has a WASM build in CI.

## 5. Measure on lane 2 first

Lane 2 is real SINTRAN III on nd100x.

| What | Why |
|---|---|
| Login sequence and failure codes | one login path for TCP, windows and other users |
| How terminal numbers and background programs are given out | terminal records |
| What one user may start as another (SYSTEM, other users) | starting programs as another user |
| Command processor state per terminal | what each terminal keeps |
| Time slices and the order of waiting for terminal input | fairness between threads |
| `HELP,,,` as SYSTEM and as a normal user | the command list (section 9) |

## 6. Phase 1: one console window

Waits for the owner's go before the repository is made.

1. Create `~/repos/sintranx`:
   - house layout: only README, LICENSE, .gitignore, .gitattributes and .github/ in the root, everything else under `src/`;
   - CMake, SDL3, nd100x as a submodule;
   - no GitHub repository is made without asking;
   - from the first commit, follow the RetroCore Labs GitHub standard (the github-ready skill and the repo-standards repository): README from the template, CONTRIBUTING and SECURITY in .github/, the documentation checker, CI, no machine paths.
2. Build one simple console window: keyboard in, text out.
3. Hook it to the SINTRAN command line through the nd100x shell's existing command emulation, not a second command processor.
4. The first commands: LIST-FILES, DELETE-FILE, and running :PROG and :BPUN files.
5. Then, through nd500x: ND-500 domains (:DOM), and the segment files (:PSEG/:DSEG with :LINK).
6. Phase 1 is done when the window gives the same output as the `nd100x --shell` console for the same commands.
7. Check the build on each target and write down what works.
8. Two windows with two programs on two threads in one process: the first test of the hand-over to the SINTRAN part.

## 7. TDV terminal, hotkeys, drawn keyboard

- Every console window emulates a TDV terminal (the Tandberg TDV 2200 family).
- The drawn (virtual) keyboard is supported. Every TDV key, the function keys above all, also gets a hotkey (Alt + key, or similar), so the drawn keyboard is seldom needed.
- One key table, kept as data, drives the hotkeys and the drawn keyboard, and is shared by the C and TypeScript code.
- The TDV emulator in C goes into RetroCoreLabs/RetroTermWeb, next to its TypeScript TDV code, with a test program that runs the same test cases. sintranx takes it in as a submodule.
  - Not verified yet: RetroTermWeb's layout, its TS TDV code and its tests.
  - Not started; waits for the owner's go.

## 8. File system, users, networking

- **The file system has its own thread:** one owner of all directories, open files and reservations. Everything else asks it; nothing else touches files.
- **Directory kinds:**
  - a host folder mapped as a SINTRAN directory, as ndmonlib and RetroServer do;
  - a mounted .IMG file, either a hard-disk or a floppy image, read and written in SINTRAN's own format.
- **Users:** a user list with logins and rights, like RetroServer's. It is kept apart from RetroIO's own user store. File rights stay in .xat side files, with users by name.
- **Networking, planning only:** XMSG and COSMOS with real ND machines, RetroServer and other sintranx instances. XMSG development stays on HOLD until the owner is deeply involved.
- **Learn from RetroIO and RetroServer** (C#). They already have:
  - NDFS image read and write;
  - folder mapping;
  - .xat files;
  - users and TNFS logins;
  - COSMOS file serving.

  Before writing any of these in C:
  - read RetroIO's design for each, its known faults and its tests;
  - decide per part whether to port the design, share test data (the same disk images and expected results), or call across languages;
  - keep one rule set between the two code bases (the .xat keys, the access word).

## 9. Every SINTRAN command

1. Get the full list on lane 2 with `HELP,,,`, as SYSTEM and as a normal user. Save it in docs/measurements.
2. For each command, record:
   - its parameters and prompts (HELP and the SINTRAN III Reference Manual in NDInsight);
   - the MON calls or SINTRAN parts it uses;
   - whether the shells have it today.
3. Keep the command table as data, one YAML file per command, in the style of the MON call YAML: name, abbreviations, parameters, defaults, prompts, who may run it. The command reader is driven by the table, and each command is checked against lane-2 output.
4. Order:
   1. file commands;
   2. user and terminal commands;
   3. program commands;
   4. RT and segment commands;
   5. system and operator commands last.

   A command that cannot work in the emulator stops with a clear message naming it.
5. Make a status page from the YAML, like the MON call status page.

## 10. RT programs and segments

- **RT programs are services ONLY inside sintranx (owner decision):**
  - they are started by the system or by a command, run with no terminal, and keep running until stopped;
  - they are listed, started, stopped and restarted through sintranx's commands, its UI and its MCP server;
  - they are never Windows services or systemd units. sintranx itself may be installed as one host service.
- **RT programs must be schedulable.** The thread mapping is open: all on one thread, a thread pool, or one thread each. Decide when RT work starts.
- **What to cover:**
  - the RT description (`plan-sintran-state.md` step 1);
  - starting, stopping, aborting and time scheduling (RT, ABORT, SET, CLOCK, INTV, the time queue);
  - priorities;
  - waiting and resuming (RTWT/RTON, reservations);
  - the RT loader (`@RT-LOADER`).
- **Segments:**
  - the segment table and segment file;
  - reentrant segments shared by several users (PLANC-100-A uses one);
  - the segment MON calls (27B, 412B);
  - ND-500 :PSEG/:DSEG/:LINK loading.
- **Method:** carve each part of SINTRAN first (sintran-carving skill), measure on lane 2, build in ndmonlib (MON calls) and the SINTRAN part (queues, scheduling), then test against lane 2.
- **Order:**
  1. the RT description;
  2. the time queue and RT start/stop;
  3. reentrant segments;
  4. the RT loader.

## 11. Later: graphical windows

- At first the windows inside sintranx are only TDV console terminals.
- Once everything above works, new MON calls of our own (not ND's) let ND-100 and ND-500 programs:
  - open graphical windows and draw in them;
  - get mouse, keyboard and other events back, like a modern UI program.

  Only new programs written for these calls use them; old programs are unchanged.
- **Design rules:**
  - the calls live in ndmonlib, in their own number range, so they never clash with ND's calls;
  - they are marked as NOT ND's in the YAML and the docs;
  - events reach the program through the SINTRAN part.
- The window layer is built from the start so a window can hold either a terminal or a drawing surface.

## 12. Settled (owner, 2026-12-01)

- A NEW SESSION, in its own window, builds phase 1 starting from this plan. It talks to the nd-lang session about changes to ndmonlib and nd100x.
- GitHub: RetroCoreLabs/sintranx, PRIVATE first. It is made public when phase 1 works and the README is real.
- Disk images: in C (use or extend the norskdata-ndfs C library; check it first), tested on the same disk images and expected results as RetroIO so the rules cannot drift.
- TDV: start with the model RetroTermWeb's TypeScript code already emulates.

## 13. Open questions

- How sintranx and RetroServer share users.
- The thread mapping for RT programs.
- The number range for the new graphics MON calls (check SINTRAN's unused MON numbers first).
