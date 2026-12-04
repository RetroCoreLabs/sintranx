# One debugger for sintranx: DAP and MCP on the same core

Analysis only, 2026-12-04. Nothing here is built. Every "today" claim names the file and line
it was read from (repositories in WSL `~/repos`; RetroCore on the Windows side). Things not
checked in code are marked **not checked**.

The question from the owner: should sintranx debug the way the RetroCore family does, over the
Debug Adapter Protocol (DAP), using libdap - and what must libdap gain to show the kernel thread,
ND-100 programs, ND-500 programs and `.snx` programs from one place? Added the same day: every
debugger function must also be an MCP tool on the same live state, so an AI can test everything
over MCP and DAP.

## 1. Short answer

- Yes, use DAP and libdap. Both emulators sintranx already links speak it, and VS Code, the
  libdap GUI and the dap-debugger MCP already talk to them.
- The hard part is not DAP. It is that **libdap holds ONE debuggee per server**: one stop state,
  one breakpoint list, one current command, one client socket, and its `threads` answer is
  always a single thread with id 1. Both emulator adapters are built on that: each keeps one
  global server and one "followed" program, chosen at attach time.
- So today sintranx would get **two separate debuggers on two ports** (one per emulator
  library), each able to follow one of up to 64 programs at a time, and **nothing** for `.snx`
  programs or the kernel thread.
- Recommendation: a **debug core in sintranx** (`sx_debug`) that owns every target, with one
  backend per kind of program (ND-100, ND-500, `.snx`, kernel), and **two thin front ends on it:
  DAP (libdap) and MCP (the existing `src/mcp`)**. In DAP, each running program is a DAP
  *thread* (option B below). libdap gets per-thread stop state and a few spec fields it is
  missing; it does not get a new design.

## 2. The pieces as they are today

### 2.1 libdap (`~/repos/libdap`, head 4ef8490 "Radix of shown numbers ...")

Size: about 14,500 lines of C in `libdap/src` and `libdap/include`.

- **One debuggee per server.** `struct DAPServer` (`libdap/include/dap_server.h:707-780`) holds
  one `DebuggerState debugger_state` (`:663-705`: one `program_counter`, one `has_stopped`,
  one `stop_reason`, one `current_thread_id`), one `breakpoints` array, one `current_command`
  union, one `transport`.
- **Threads is a constant.** `handle_threads` (`libdap/src/dap_server_cmds.c:4102-4160`) always
  answers one thread, `"id": 1`, `"name": "CPU thread"`, state from the single `has_stopped`.
- **Stopped event uses the one current thread** (`libdap/src/dap_server.c:1331`), no
  `allThreadsStopped` field set there.
- **Step / continue already parse `threadId` and `singleThread`** (`dap_server_cmds.c:1521`,
  `:1598`, `:1949`; context structs `dap_server.h:235-252`, `all_threads_continue`), and
  `stackTrace` reads `threadId` (`dap_server_cmds.c:2840`). So the wire side half-knows threads;
  the state behind it does not.
- **One client.** The transport keeps one `client_fd` (`libdap/src/dap_transport.c:90`, `:289`);
  `dap_server_run` accepts only when not connected (`dap_server.c:1087-1103`).
- **No locks inside libdap** (no `pthread`/mutex in `libdap/src/*.c`). The adapters lock around it.
- **No `startDebugging` reverse request** (not found in `dap_server.c` / `dap_server_cmds.c`).
- **Program choice already exists as custom attach arguments**: `program_level`,
  `program_context`, `program_from_first_stop` (`dap_server.h:684-691`) - "the program the
  session debugs, on a machine that runs several programs".
- **Requests implemented** (`libdap/include/dap_protocol.h:57-104`): initialize, launch,
  attach, disconnect, terminate, restart, setBreakpoints, setFunctionBreakpoints,
  setExceptionBreakpoints, continue, next, stepIn, stepOut, pause, stackTrace, scopes, variables,
  setVariable, source, threads, evaluate, setExpression, loadedSources, readMemory, writeMemory,
  disassemble, cancel, configurationDone, terminateThreads, completions, exceptionInfo,
  dataBreakpointInfo, setDataBreakpoints, setInstructionBreakpoints, modules, stepBack,
  reverseContinue, restartFrame, goto, setExceptionFilters; custom: consoleEnable, consoleWrite,
  symbolList, setCpuTracing, getCpuTraceRing, setRadix.
- **Radix** is already there: launch/attach argument `radix`, request `setRadix`, a
  `format_number` hook (`dap_server.h:714-717`; commit 4ef8490). Matches the owner rule
  (octal by default with B suffix, selectable).
- **Memory spaces** for data breakpoints: virtual, physical, ispace, dspace
  (`libdap/include/dap_types.h:466-469`).
- **MCP for AI**: `libdap/mcp-dap-server` is a separate Python program speaking MCP over stdio
  and DAP over TCP to the emulator (`mcp-dap-server/README.md`, "Architecture"). Note: the house
  MCP rule says an MCP server is TCP and lives inside the app; this bridge is the stdio client
  side used today, not a model for sintranx.

### 2.2 How nd500x and nd100x use it

- **nd500x** (`src/debugger/debugger.h:44-76`, `src/debugger/dap_adapter.c`, 2810 lines):
  `nd500_dap_start(m, port)` runs libdap on its own pthread (`dap_adapter.c:14`, `:2777`).
  `nd500_dap_add_machine(m, number, name)` / `nd500_dap_remove_machine(m, exit_code)` /
  `nd500_dap_add_dump(...)` keep a table of up to 64 programs (`dap_adapter.c:340-351`,
  `DAP_PROGRAMS_MAX 64`). The client picks one with attach argument `programContext`; **the
  chosen one is the only machine the debugger touches, the others run on**
  (`debugger.h:54-60`). It is one global `g_machine` (`dap_adapter.c:210`) and one global
  `g_server` (`:211`); changing program is guarded by `g_programs_lock` and an in-use count
  (`:356-394`, `:1319-1334`). Thread id is always 1 (`:1510`, `:1634`); continue sets
  `all_threads_continue = true` (`:1688`).
- **nd100x** (`src/debugger/debugger.h:200-225`): the same model -
  `debugger_serve(port)`, `debugger_add_program(cpu, number, name)` (table of 64), attach by
  `programContext`, "the debugger touches that CPU only: the others run on". One global
  `g_dap_server` (`src/debugger/debugger.c:229`). It also has `programLevel` (PIL) and
  `programFromFirstStop` (`debugger.c:5330-5334`).

So both libraries already solve "many programs, debug one without stopping the rest" - but each
as its own server, one followed program at a time, and the selection is by attach, not by DAP
threads.

### 2.3 RetroCore (C#)

- One machine per DAP server. `MachineBaseDAP.ListThreads`
  (`Emulated.HW/Common/Machine/MachineBaseDAP.cs:715-733`) returns one thread, comment
  "Emulators typically have single execution thread". `DapTcpServer.HandleStackTrace`
  (`Emulated.DAP/DapTcpServer.cs:698-702`) hard-codes `ThreadId = 1`.
- "Debugger spaces" (skill retrocore-debugger-spaces) is about **memory spaces** (virtual,
  physical, ispace, dspace with an `@N` PIL suffix such as `I:0x1000@5`) and a "Memory Spaces"
  scope - mirrored from libdap. It is not a multi-target design.
- MCP: `CliMcpBridge` (`Nuget/HackerCorpLabs.Cli.Mcp/src/CliMcpBridge.cs:11-26`) turns the
  same command dispatcher a human types at into MCP tools (`cli_run`, `cli_commands`,
  `cli_output`) and runs each command on the machine thread through a marshaller. That is the
  pattern to copy: **one command core, MCP is a front end on it**. DAP in RetroCore is a second
  front end (`IDapDebugger`) on the machine, not on the command core - two paths to the same
  machine, which is what the owner now wants avoided in sintranx.

**Insight:** nobody in the family has multi-target DAP yet. RetroCore is one-CPU-per-session;
nd100x/nd500x are many-programs-but-one-followed. sintranx would be the first real multi-target
debuggee - the design should be made here and then given back to libdap.

### 2.4 sintranx

- **No DAP today.** No `dap`/`DAP` in sintranx's own sources (`src/`, outside `src/external`),
  except an unrelated word in `src/tests/test_svcadmin.c:182`. The emulator libraries come in as
  submodules with their debuggers (`src/external/nd100x/src/debugger/debugger.c`, nd500x under
  it), but sintranx never starts them.
- Kernel thread: every ndmonlib call is queued and run there (`src/kernel/kernel.h:17-20`,
  `sx_kernel_call` `:56`, a counter `sx_kernel_calls_run` `:70`).
- Programs: each runs on a thread of its own while the shell waits; its MON calls go to the
  kernel thread (`src/run/run.h:20-21`). Machine pools: `SX_ND100_MACHINES 16`
  (`src/subsys/nd100/nd100.h:18`), `SX_ND500_MACHINES 16` (`src/subsys/nd500/nd500.h:18`),
  `SX_PLACES_MAX 16` (`src/subsys/subsys.h:30`).
- `.snx`: `src/subsys/snx/snx.c` runs `snxw_run(inst, SX_SNX_SLICE)` in slices (`:591`), each
  `SNXW_RUN_PARKED` is one door call (`:620`).
- Task list: groups user, RT, service, system (`src/system/tasks.h:36-43`); one mutex, any
  thread may change it (`:19-20`); ids "above 0, never reused" (`:70`). **This id is the
  natural DAP thread id** - stable, unique, already shown in the task manager.
- MCP server inside the app: HTTP on 127.0.0.1:5800 (`src/mcp/mcp.h:12`, `:29`), POST /mcp,
  no server-to-client stream (`src/mcp/mcp.c:11-13`). Tools (`src/mcp/mcp.c:207-299`):
  terminal_list, terminal_readscreen, terminal_output, terminal_send, terminal_waitfor,
  tasks_list, terminal_open, terminal_close, run, session_list, lock, logout, login, shutdown,
  service_list, service_set_mode, service_depends, service_start, service_stop, quit. Python
  client: `src/tools/sintranx_mcp.py` (class with `call`, `send`, `waitfor`, `screen`, `tasks`,
  `login`, ...; `:27-116`).

### 2.5 The WebAssembly engine (`~/repos/libwasmvm`)

From `src/docs/debugging.md` section 6 and `src/include/snxw/snxw_engine.h`: `snxw_run(inst,
budget)` (`:215`) runs at most `budget` instructions and returns `SNXW_RUN_BUDGET` (`:56`), so
budget 1 is single step. Between runs a host can read only linear memory
(`snxw_instance_memory`, `:235`) and globals (`snxw_global_get`, `:239`). PC, frames, locals and
value stack are internal (`snxw_engine_internal.h`, `SnxwFrame`); the engine does not read the
`name` or `.debug_*` sections. Its own plan: (a) a small inspection API first, (b) DAP via
libdap on top, (c) lldb gdb-remote left alone. Source lines need a `-g` build (planc `-g`
writes `#line`, debugging.md section 3); `build-snx.sh` has no `-g` switch yet.

## 3. How other debuggers model many processes and CPUs

- **gdb: inferiors and threads.** One gdb holds many *inferiors* (processes or programs), each
  with its threads; `info inferiors`, `inferior N`, `info threads` across all. Breakpoints are
  global by default and can be limited to an inferior or thread (`break X thread N`,
  `inferior N`). In *non-stop* mode one thread stops while the others run - exactly "stop one
  program, not the others". (General gdb knowledge, **not checked** against a manual here.)
- **lldb: targets.** Each target is one executable/process with its own breakpoints;
  `target select N` switches. Closer to "one session per program". (**not checked**)
- **DAP threads.** One session, many threads; `threads` lists them, `stopped` carries `threadId`
  and `allThreadsStopped` (false lets the others run on), `continue`/`next` carry `threadId`
  and `singleThread`, `thread` event (started/exited) adds and drops them, `stackTrace` is per
  thread. Breakpoints are per *source*, not per thread. A thread can be named anything - so a
  thread can be "ND-500 #3 (PLANC) user RONNY".
- **DAP processes and child sessions.** `process` event names the debuggee. For several
  processes, VS Code uses the reverse request `startDebugging`: the adapter asks the client to
  open a child session with given launch/attach arguments; the client shows them as a tree, each
  with its own threads, breakpoints view and stop state. For a TCP adapter each child is a new
  connection. (DAP spec knowledge, **not checked** against the spec page in this session.)
- **Memory:** `readMemory`/`disassemble` take a `memoryReference` string chosen by the adapter,
  so a reference can carry the program (`"p17:I:12345B"`); `instructionPointerReference` in a
  stack frame ties stepping to that space. Stepping `granularity`: `statement`, `line`,
  `instruction` - instruction steps for ND machine code, line steps for PLANC with DWARF or a
  listing.

## 4. Requirements for the sintranx debugger

1. Show every target: kernel thread, each ND-100 program, each ND-500 program, each `.snx`.
2. Attach to a running one; leave it running when detaching.
3. Stop one, the others run on (sintranx is a multi-user OS: a debugger must never freeze
   other users).
4. Breakpoints per program (two programs at the same address are different).
5. Source lines: DWARF for `.snx`; listings / symbol files for ND-100 and ND-500 (both
   adapters have their own today).
6. Octal by default, B suffix, radix selectable (libdap has it).
7. **Every function on DAP and as MCP tools on the same live state; one core, two front ends.**

## 5. Design options

### Option A - keep the per-library servers, add more ports

Start nd100x's `debugger_serve` on one port, nd500x's `nd500_dap_start(NULL, port)` on another,
register each machine with `debugger_add_program` / `nd500_dap_add_machine` at program start, and
write a third server for `.snx`. Kernel thread: none.

- libdap: nothing. Engine: the inspection API (needed in every option).
- Work: small for ND (calls already exist), medium for `.snx`.
- Against: three ports, three different debuggers; one followed program per server, so two ND-500
  programs cannot be watched at once; no single list of what can be debugged; MCP would need
  its own third path to each - exactly the "two implementations" the owner forbids. The globals
  in both adapters (`g_server`, `g_machine`, `g_dap_server`) also mean one per process, forever.
- Use it only as a quick first step to prove the ND machines debug inside sintranx.

### Option B - one DAP session, DAP threads = programs (recommended)

One port. A debug core in sintranx owns a table of targets keyed by the task-list id. `threads`
returns every debuggable task, named for people ("ND-500 #3 FOO:DOM - RONNY"). Stopping one
sends `stopped` with its `threadId` and `allThreadsStopped:false`; the rest run on. `continue`/
`step` act on the thread named. `stackTrace(threadId)` asks that target's backend. Memory and
disassembly use `memoryReference` strings that carry the target (`t17:`), plus the existing
space prefixes (`I:`, `D:`, `P:`) and `@N` PIL from the debugger-spaces grammar. Breakpoints:
source breakpoints go to every target that has that source (that is what DAP means); instruction
and data breakpoints carry the target in their reference/`dataId`; a custom attach-like request
"follow" chooses which targets get source breakpoints.

- **libdap must gain:**
  - per-thread stop state (a table of {thread id, stopped, reason, description} instead of the
    single `debugger_state` stop fields) and `handle_threads` asking the host for the list
    instead of answering id 1;
  - `threadId` passed to every callback (stackTrace, scopes via frame ids, variables,
    readMemory, disassemble, evaluate) - frame ids must encode the thread;
  - `stopped` with `threadId` + `allThreadsStopped`, `continued` event, `thread` started/exited
    events (`dap_server_send_thread_event` exists, `dap_server.c:1310`);
  - breakpoint list per target (or a target field on each breakpoint) and stable ids across them;
  - thread safety: events come from many program threads; one send lock in libdap (today it
    has none) or all events marshalled to the DAP thread;
  - keep it backward compatible: one-thread hosts (nd100x, nd500x, RetroCore-style) get a
    default thread table of one entry, so their adapters change nothing.
- **sintranx needs:** the debug core (target table, backends, the stop/run state machine, a
  queue so a program's own thread stops itself at a safe point), backends wrapping the nd100x
  and nd500x CPU debug functions per machine (not their global DAP adapters), a `.snx` backend
  on the engine API, a kernel backend (read-only: queue depth, calls run, current call).
- **Emulator libraries need:** their breakpoint/step/register/disassemble code callable per
  machine without their global server. Both adapters already keep the per-machine work separate
  from the server ("the others run on and have none of its breakpoints"), but it sits behind
  `g_machine`; the work is to lift it into functions that take the machine. Size **not
  measured** - has to be read function by function.
- Work: libdap medium (state table, ids, events, lock, tests); sintranx core + ND backends
  medium-large; `.snx` backend medium after the engine API; kernel small.
- Risks: VS Code shows all threads in one call-stack view - with 30 programs it is long but
  usable; source breakpoints in shared files (libplanc routines) hit in every program unless
  limited by "follow"; the emulators' CPU-local debug hooks may assume the global
  (`dap_adapter.c:369` reads `g_machine` in hooks).
- Gains: one port, one list, works with every DAP client today (VS Code, libdap GUI,
  dap-debugger MCP), and the MCP front end can call the same core.

### Option C - one port, child sessions per program via `startDebugging`

The parent session lists targets (as threads or a custom request); attaching to one makes the
adapter send `startDebugging` and the client opens a child session (a second TCP connection)
bound to that one target. Each child is a normal one-debuggee libdap session.

- **libdap must gain:** reverse requests (`startDebugging`, and handling its response), and
  several clients at once on one listener (today one `client_fd`), each with its own
  `DAPServer` - so the library must be free of process-wide state and safe across threads.
- Pros: each program has its own breakpoints, its own stop state and its own view in VS Code;
  libdap's one-debuggee model stays per session.
- Against: only VS Code-like clients do `startDebugging`; the libdap GUI and the dap-debugger
  MCP do not (**not checked** in their code) and would see only the parent. Multi-client
  transport and reverse requests are new code in libdap. Two levels of session make the MCP
  mapping harder.
- Worth doing later on top of B (the child just says "thread 17 only").

### Option D - gdb-remote / lldb for `.snx` only

As libwasmvm's own option (c). Gives lldb's DWARF for free but a second debugger, hex, no ND
view. Not recommended (agrees with `libwasmvm/src/docs/debugging.md` section 6).

## 6. One core, two front ends: DAP and MCP

```
                 +------------------------------+
  DAP client --> | libdap  (port, e.g. 5801)   |--+
                 +------------------------------+  |      +-------------------+
                                                   +----> | sx_debug core     | -> backends:
  MCP client --> | src/mcp (127.0.0.1:5800)     |--+      | targets, stops,   |    nd100, nd500,
                 +------------------------------+         | breakpoints, mem  |    snx, kernel
                                                          +-------------------+
```

- The core has a plain C API (`sx_debug_targets`, `sx_debug_attach`, `sx_debug_pause`,
  `sx_debug_step(target, granularity)`, `sx_debug_set_breakpoints`, `sx_debug_registers`,
  `sx_debug_read_memory`, `sx_debug_disassemble`, `sx_debug_source_line`, `sx_debug_stack`,
  ...). Names are suggestions.
- libdap callbacks call the core and turn results into DAP JSON. MCP tools in `src/mcp/mcp.c`
  call the same functions and return JSON text. Neither front end touches a machine directly.
- State is shared: a breakpoint set by MCP shows up in VS Code (libdap then sends a `breakpoint`
  event); a stop caused by a VS Code step is visible to `debug_status` over MCP.
- Stops for MCP: MCP here has no server-to-client stream (`mcp.c:13`), so MCP gets a
  `debug_wait_stop(target, timeout_ms)` tool, like `terminal_waitfor`. The core keeps the stop
  history so neither front end misses a stop the other caused.
- Number format: the core returns numbers; each front end formats them with the session radix
  (DAP `setRadix`, an MCP `radix` argument defaulting to octal).
- This copies RetroCore's `CliMcpBridge` idea (one command core, MCP on it, commands marshalled
  to the owner thread) but goes one step further: DAP too goes through the core, so there is
  never a second implementation.

Proposed MCP tools (all on the core): `debug_targets`, `debug_attach`, `debug_detach`,
`debug_pause`, `debug_continue`, `debug_step` (granularity instruction/line, over/in/out),
`debug_wait_stop`, `debug_breakpoints_set` (source line, address, data), `debug_registers`,
`debug_stack`, `debug_read_memory`, `debug_write_memory`, `debug_disassemble`,
`debug_source_line`, `debug_radix`.

## 7. What an AI cannot drive or check over MCP today, and how to close it

From the tool list in `src/mcp/mcp.c:207-299` against the source folders `src/apps`,
`src/session`, `src/services`, `src/net`, `src/win`.

| Feature (folder) | MCP today | Proposal |
|---|---|---|
| Debugger | nothing | section 6 tools |
| Programs on machines: which of the 16 ND-100 / 16 ND-500 / `.snx` slots are busy, by whom, state | only `tasks_list` text | `machine_list` with kind, slot, program, user, state, MON calls made |
| `.snx` runs: trap text and place, door calls | nothing; snx.c prints no per-call line (libwasmvm `debugging.md` section 5) | `snx_last_trap` (text + pc + source line), door-call log behind `log_*` |
| MON-call log (ndmonlib `mon_log_enable`, never turned on in sintranx per debugging.md section 5) | nothing | `log_enable(level, filter)`, `log_read(start)` |
| Kernel thread: queue, calls run (`sx_kernel_calls_run`, kernel.h:70) | nothing | `kernel_status` |
| Windows other than terminals: editor, files, users tool, services tool, keys tool, notice, wincall windows (`src/apps/*.c`, `src/win/wincall.c`) | only terminal_* | `window_list` (id, kind, title, owner), `window_read` (the text/rows it shows), `window_command` (named UI commands, the same ones a menu or key runs - never mouse coordinates), `window_close` |
| Users (`src/apps/users_tool.c`, `src/session/admin.c`, `password.c`) | login/logout only | `user_list`, `user_create`, `user_set_password`, `user_delete` - through the same functions the users tool calls |
| Files in the SINTRAN root (`src/apps/files.c`) | nothing (only via a terminal) | `file_list`, `file_read`, `file_write` through ndmonlib's file layer, so rights and `.xat` apply |
| Task manager actions (stop a task) | list only | `task_stop(id)` |
| SSH server (`src/net/ssh*.c`) | nothing | `ssh_status` (port, sessions); tests connect with a real ssh client |
| Settings (keyboard, ssh, system file: `src/session/*_setting.c`, `system_file.c`) | nothing | `setting_get/set` by name |
| Screen pictures | nothing | `window_picture` returning a PNG of one window from its own drawing surface (not a screen grab), for checks the text cannot make |

All columns besides "MCP today" are proposals; the exact functions each tool would call are
**not checked**. Rule for every row: the tool calls the function the UI calls, on the thread the
UI uses (as `CliMcpBridge`'s marshaller does), so MCP and a person always do the same thing.

## 8. How tests use both

- Python, beside `src/tools/sintranx_mcp.py`: a small DAP client (libdap already has Python test
  scripts, `~/repos/libdap/test_address_space.py`; reuse its framing, **not checked** how
  reusable).
- One test drives both front ends on one running sintranx:
  1. MCP `login`, `run` a PLANC `.snx` built with `-g` and an ND-500 `:DOM` in two terminals.
  2. DAP: `threads` lists both; set a source breakpoint in the `.snx`; it stops with
     `allThreadsStopped:false`.
  3. MCP: `debug_targets` shows the `.snx` stopped, the ND-500 one running; `terminal_output` of
     the ND-500 terminal keeps growing (proves "the others run on").
  4. MCP `debug_step` (line); DAP gets `stopped` on the next PLANC line - same state seen from both.
  5. DAP `continue`; MCP `terminal_waitfor` the program's last line; DAP gets `thread` exited.
- C unit tests for the core and each backend, with no window (sintranx already runs without one
  for tests), and libdap's own tests extended for the thread table.

## 9. Recommendation and phases

1. **Engine inspect API** in libwasmvm (frames, function index, pc in DWARF numbering, locals,
   value stack, pc breakpoints) - small, needed by every option (libwasmvm's own plan item a).
2. **`sx_debug` core + MCP tools first**, with the ND-100 and ND-500 backends. MCP first because
   it needs no libdap change and gives an AI-testable debugger at once.
3. **libdap thread table** (option B changes, backward compatible, tests) and the DAP front end
   on the core, one port.
4. **`.snx` backend**: instruction stepping first, then a DWARF line table reader (line
   breakpoints, line steps), variables last. Needs `build-snx.sh -g` on the nd-lang side.
5. **Kernel backend** (read-only) and the MCP gap tools of section 7, most useful first:
   machine_list, log_*, snx_last_trap, window_list/read, users, files.
6. Later, only if wanted: option C child sessions for VS Code users who want one window per
   program.

Sizes are rough judgement, not measured: phase 1 a few hundred lines; phase 2 the largest
(the per-machine split of the emulator debug code is the unknown); phase 3 medium; phase 4
medium; phase 5 many small tools.

Biggest risks: (1) the emulator debug code may be harder to lift off its globals than it looks -
read it before promising; (2) stopping one program at a safe point while its MON call sits on the
kernel thread (a program stopped in the middle of a kernel call must not hold the kernel);
(3) libdap changes ripple to nd100x, nd500x and the GUI - keep the one-thread default.

## 10. Questions for the owner

1. **Port:** one DAP port for everything in sintranx (option B) - or first the quick two-port
   step (option A) to see ND programs debug inside sintranx sooner?
2. **Who may debug what:** may a user attach to another user's program, or only SYSTEM? (A
   multi-user OS needs a rule; the debugger can read all memory.)
3. **Kernel thread:** look only (queue, current call), or also stop it? Stopping it stops every
   program's MON calls.
4. **libdap changes:** may the thread table go into libdap itself (used by nd100x, nd500x too),
   or should sintranx keep it in its own layer on top of an unchanged libdap?
5. **Order:** MCP debugger tools before the DAP port (recommended, testable at once), or DAP
   first for VS Code?

## Decided by the owner, 2026-12-04

- **One debug port, every running program a DAP thread** (option B): ND-100, ND-500, .snx and the
  kernel; stopping one program leaves the others running.
- **DAP first.** The DAP layer is the core and MCP hooks into it, so nothing is built twice: the
  MCP debugger tools call the same core functions the DAP requests call.
- **Thread support goes into libdap itself**, in its server-side hooks: the callbacks the host
  answers for threads, stack traces, scopes, variables, stepping and breakpoints carry the thread
  id, and the host (sintranx) answers them per program. Single-program users (nd100x, nd500x, the
  GUI) keep working unchanged.
- **The kernel thread is look-only**: its queues and records are shown, it is never paused.
- **The WebAssembly engine** (libwasmvm) gets debug hooks only (inspect API, breakpoints,
  single-step, a stopped event); a DWARF source-line reader and a DAP adapter on libdap are
  optional add-ons in its repository, reused by sintranx's debugger.
- Still to ask when the work starts: who may attach to another user's program.
