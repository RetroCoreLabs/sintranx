# What sintranx needs from nd100x and nd500x: "run one program" as a library call

Owner decisions, 2026-12-01:

- the nd-lang session makes these changes in nd100x and nd500x;
- sintranx has ONE console interface and its OWN shell. The sintranx shell reads the commands,
  and when a command runs a program it picks the machine from the file type: :PROG and :BPUN
  run on nd100x (ND-100), :DOM runs on nd500x (ND-500). nd500x is brought in early, next to
  nd100x.

So what is asked is not the nd100x or nd500x shell. It is one call in each emulator that runs
one program on a console sintranx hands it.

## What is there today (counted at the commits sintranx's submodules point at)

| | nd100x 859a1b5 | nd500x 6469a3c (nd100x's `external/nd500x`) |
|---|---|---|
| Libraries | `cpu`, `machine`, `devices`, `ndlib` (has `load_prog.c`), `debugger` | `nd500_cpu`, `nd500_machine`, `nd500_ndlib` (has `ndlib_dom_loader.c`), `nd500_ndbus`, `nd500_disasm`, `nd500_debugger` |
| Loading and running one program in shell mode | in the `nd100x` executable only: `src/frontend/nd100x/nd100x_shell.c` (`run_program_file`, `SHELL_RESULT_RUN`) and the run loop in `nd100x.c` | in the `nd500x` executable only: `src/frontend/nd500x/nd500x_shell.c` and `nd500x.c` |
| Terminal I/O of the running program | ndmonlib `ConsoleIO` (`mon_file_table_set_console`) | ndmonlib `ConsoleIO` |

The program's own terminal I/O already goes through ndmonlib's `ConsoleIO`, so sintranx can give
it the window. What cannot be reached from another program is the load-and-run step.

## What is asked, for each emulator

1. **One library call that runs one program to its end:** given the program file (:PROG or :BPUN
   for nd100x, :DOM for nd500x), its arguments, the SINTRAN root, and a `ConsoleIO`. It loads
   the program, runs it, answers its MON calls through ndmonlib, and returns when the program
   ends (with how it ended: normal exit, a stop by name for a MON call not handled, a fault).
2. **No host terminal use inside that call:** no `printf`/`fgets` on standard input or output;
   everything the program reads and writes goes through the `ConsoleIO` given.
3. **The emulator's own shell uses the same call**, so `nd100x --shell` and `nd500x --shell`
   keep behaving exactly as today. Their existing tests stay green and their shell output is
   byte-equal before and after.
4. **A way to stop it from outside** (ESCAPE from the window, closing the window), so the call
   returns instead of running on.

## One ndmonlib, one SINTRAN core

Both emulators must make their MON calls into ONE ndmonlib and ONE SINTRAN core (`MonSystem`)
that sintranx starts once and keeps running across all consoles, users and both machines; the
file system is part of that core (owner decision, 2026-12-01; `os-design.md`). So:

5. **The ndmonlib to use is given from outside.** When sintranx builds nd100x and nd500x, both
   link the one ndmonlib sintranx provides (its submodule `src/external/ndmonlib`), not each
   its own submodule copy (at the commits sintranx pins, nd100x carries `f77cdbd` and
   nd500x `c8052ad`). Those two are NOT on ndmonlib's `main`: they belong to an older history
   of ndmonlib that `main` no longer contains (`main` was rewritten; its root is `fa4e599`, the
   old one `38bcaf2`, same date and message). No branch on GitHub holds them, so GitHub may
   drop them. The local checkouts `~/repos/nd100x` and `~/repos/nd500x` already have `097c039`
   in their working tree, not yet committed as the new submodule pin.

How ndmonlib changes travel (owner rule, 2026-12-01): ndmonlib code is changed, committed and
pushed ONLY in the ndmonlib repository itself (RetroCoreLabs/ndmonlib). Never inside a
submodule copy. Every repository that carries it (nd100x, nd500x, sintranx) then moves its
submodule to the pushed commit.
6. **The run call takes the core it runs in** (the `MonSystem`, and the session the program
   belongs to); it never makes a SINTRAN state of its own and never resets the shared one when a
   program starts or ends.

## The CPU gets a MON handler from whoever creates it (owner proposal, 2026-12-01)

So that there is one ndmonlib in memory, neither CPU library calls ndmonlib itself. The
program that creates the CPU hands it a MON handler, and sintranx's handler sends every call
into the one shared core.

What is there today (read in `~/repos/nd100x` and `~/repos/nd500x`, 2026-12-01):

- **nd100x already works this way, almost.** `cpu_set_mon_handler(CpuMonHandler)`
  (`src/cpu/cpu_types.h`), where the handler is `void (*)(uint16_t mon_number)`. The CPU knows
  nothing of ndmonlib; the front end (`src/frontend/nd100x/nd100x_ndmon.c`) calls
  `mon_nd100_dispatch`. What is missing: a context pointer. There is one global handler and it
  is not told which program or session made the call.
- **nd500x does not.** The `nd500_cpu` library compiles `nd500_mon_sintran.c` in (CMake
  `MON_SEAM_SOURCE`, or a stub file when built without ndmonlib), and that file calls
  `mon_dispatch` directly. So the ND-500 CPU library links ndmonlib itself. It also holds
  host-side extras that are not MON emulation (a `carve_bout` trace that walks the frame chain
  at WFILE 120B).

Asked:

7. **Both CPUs take a MON handler with a context pointer**, set when the CPU is created:
   `handler(void *context, <cpu>, mon_number)`. The context is whatever the creator passes:
   in sintranx, the program record (`MonProgram`) in the shared core. Neither CPU library links
   ndmonlib.
   In sintranx the handler does not run the call: it queues it for the one kernel thread and
   waits for the answer (`os-design.md`). So the handler must be allowed to block, and the
   CPU's registers must not be read or changed by anyone else while it waits.
8. **The ND-100 and ND-500 glue** (turning the CPU's registers into ndmonlib's call context,
   `nd100x_ndmon.c` and `nd500_mon_sintran.c`) becomes a small library of its own, usable by
   nd100x, nd500x and sintranx alike.

One ndmonlib in memory then follows from the build: ndmonlib is one CMake target, linked once,
and both handlers call into it.

## What stays in sintranx

- The command line: reading and checking commands (LIST-FILES, DELETE-FILE, running programs
  by name), as data (one YAML file per command, nd-lang `docs/plan-modern-sintran.md` section 9).
- Choosing the emulator by file type.
- The console window and, later, the TCP terminals.

MON calls stay in ndmonlib, as before: sintranx holds no MON code.

## One build question for the nd-lang session

nd100x already carries nd500x as `external/nd500x` and builds both into one program. sintranx
should use that same copy rather than a second nd500x submodule of its own, because two copies
of the shared submodules (libdap, cJSON) clash in one CMake build (nd100x `CMakeLists.txt`
explains the libdap case). Unverified until the libraries above exist: whether nd100x's
CMake exposes nd500x's targets to a project that includes nd100x with `add_subdirectory`.

## Not asked now

Several programs at once in one process. That needs the per-program and per-user state of
nd-lang `docs/plan-sintran-state.md` (steps 1 and 2) and is phase 1 step 8, later.
