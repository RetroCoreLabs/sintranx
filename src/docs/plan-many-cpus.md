# Plan: several programs at the same time in one process

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

**Next:** step 16 (the hooks of sintranx).
The ND-500 steps 1 to 10 and the ND-100 steps 11 to 15 are built (15: sintranx 798a59f): `docs/measurements/many-cpus-2026-12-02.md`. Section 1's items 1 to 8, sections 2.1, 2.2
and 4 describe the code before them.

Facts are from nd500x 20b7edd, nd100x a702c38, ndmonlib 612c985 and sintranx e61df85 (2026-12-02), by reading the
code and the symbol lists of existing builds (`nm -S`, `readelf -sW`). Nothing was run. "Inference" marks
what was not seen directly. File and line are in the repository named; paths of nd500x and nd100x are under
`src/`. The nd500x list was checked: no source file is newer than the libraries. The nd100x libraries are 20
minutes older than the commit (its last change is the panel clock) and the ndmonlib library is older than its last commits.
ndmonlib and sintranx had uncommitted changes by another session; those were not analysed.

Words: the **kernel thread** is the one thread that makes every ndmonlib call (docs/plan-sintran-state.md 7). A
**program thread** runs one program's CPU. A **thread-local** variable is one copy per thread. The **booted machine** is
nd100x running SINTRAN III (lane 2). The **translation cache** (TLB) keeps finished address translations.

## 1. What is in the way

1. **A second ND-500 machine clears SINTRAN's tables.** `nd500_machine_init` calls `nd500_mon_files_init`
   (nd500x `machine/io.c` 157), which is `mon_file_table_init` (`mon/nd500_mon_glue.c` 430): all reservations of the
   system and the open files of the session served at that moment are set to 0 without closing them. `nd500_machine_free`
   calls the reset (`io.c` 231), which closes that session's files too. One machine per program run would do this at
   every start and end.
2. **The staged :DOM is one per process:** `ndlib/ndlib_dom.c` 38 `g_dom_file` (5,440 bytes and an open file; 87
   lines use it), 41-43 `g_old_segment_*`. Two starts at once mix their files.
3. **Growing segments:** `cpu/nd500_segment_alloc.c` 77 `g_growable`, 64 slots found by domain and segment, not by machine.
   Two machines both use low domain numbers (inference). Save and restore (806-823) copy the whole table, so the end of one
   program puts back another's old state.
4. **The translation caches are one set.** `cpu/nd500_tlb.c` 28, 38-41: one page map, one list of at most
   8 caches (`nd500_tlb.h` 88), one "any on" flag.
   - The list has no lock. A CPU freed on one thread while another walks the list reads freed memory.
   - `nd500_mmu_tlb_flush` writes the entries of every cache at once. Callers include the page allocator
     (`nd500_phys_alloc.c` 107), so a program that gets a page writes another running program's cache.
   - The page map is by physical page number only, and no code clears it. A data page in one machine with the number of
     a page table page in another makes **every** stored byte there set "flush" in all caches. Inference: several programs
     would slow each other badly, and the same happens today to a later program in one session.
   - A ninth CPU gets no cache and runs slowly, with one line on stderr.
5. **Trap state:** `cpu/cpu.c` 39-50. The default store is one per process. A thread can bind its own
   (`nd500_trap_bind_thread_state`), as nd100x does at every step of every ND-5000 (`machine/mfbus_bridge.c` 1044).
   `nd500_run` binds nothing. Binding alone is not enough: the monitor glue translates and reads memory on the
   kernel thread (`nd500_mon_glue.c` 77-203), and a trap there would go to the kernel thread's store.
   The repeated-trap guard `s_same_trap` (`cpu.c` 1313-1316) and the 256-entry address ring (139-146) are also per thread.
6. **One CPU lock:** `machine/machine.c` 62-114. `nd500_run_execute` holds it while stepping and through a monitor call, and
   gives it up every 4,096 instructions (`mon/nd500_run.c` 445-456). Two programs would run one at a time. Its
   depth counter and `g_cpu_external_driver` (36-43) are per process too; the first program to end clears the latter.
7. **First use is not safe.** `cpu/nd500_settings.c` 272 sets "ready" before it reads the environment;
   `cpu/cpu_instr.c` 331 makes the table pointer visible before it is filled (and builds the index in 320-329).
   A second thread can read half a table. The ND-5000 CPUs of the booted machine share this code.
8. **nd100x has one CPU** (section 3).
9. **sintranx** holds one machine per kind (`run/run.c` 74, 77) and keeps its job and result records `static`
   (`run_nd100`, `run_nd500`). These are that repository's own changes.

## 2. Every mutable global in the run libraries

Kinds: **P** per program; **L** per process, needs a lock or a one-time start; **H** per process and harmless (constant or set
once); **B** belongs to a booted machine only; **D** debug or trace only.

### 2.1 nd500x

| Where | What | Kind |
|---|---|---|
| ndlib_dom.c | `g_dom_file`, `g_old_segment_name/_owner/_set` | P |
| nd500_segment_alloc.c | `g_growable` | P |
| nd500_tlb.c | `g_nd500_xlat_bm`, `s_tlbs`, `s_tlb_count`, `g_nd500_tlb_active` | P (one set per memory; the booted ND-5000 CPUs share one) |
| cpu.c | `g_trap_state`; thread-local `t_trap_state`, `s_same_trap`, `g_pc_ring*` | P |
| cpu.c | `s_tset_lock_fn`, `s_tset_unlock_fn`, `s_tset_result_fn`, `s_ext_read_fn`, `s_ext_write_fn` | B (hooks of the shared memory) |
| cpu.c | `nd500_quiet`, `nd500_embedded`; ndlib.c `nd500_log_quiet` | H (set once by the host) |
| machine.c | `g_cpu_mutex`, `_once`, `_ready`, `g_cpu_depth`, `g_cpu_external_driver` | P (one lock per machine) |
| cpu_instr.c | `g_table`, `g_table_count`, `g_meta_index`, `g_meta_index_built` | L (one-time start) |
| cpu_instr.c | `g_fallback_unknown` | H |
| nd500_instructions.c | `g_instr_exec_table`, `g_nd500_instrs` | H |
| nd500_settings.c | `s_settings`, `s_ready` | L (one-time start) |
| nd500_mmu.c | `g_mmu_guest_tables`, `mmu_demand_segments` | L (read once; same value written) |
| nd500_mon_seam.c, nd500_mon_glue.c | `g_services` (H, set once before any thread), `g_glue_services` (H), `g_seam_console` (D) | see names |
| nd500_tlb.c, nd500_page_bits.c, nd500_fecall.c | counters (`g_tlb_hits/_misses/_flushes`, `g_query_*`, `g_marked_*`, `g_op_count`, `g_tick_*`) and `g_report_machine`, `g_op_name` | D (but written in normal runs, so ThreadSanitizer names them) |
| cpu.c, io.c, nd500_mmu.c, instruction_helpers.c, nd500_indirect.c, nd500_page_bits.c, nd500_segment_alloc.c, nd500_fecall.c, instructions/ (Ents, Entt, Comp2, Bp, Solo, Tset, Riom, Chain, Dctsb, Pctsb, Rphs, Wphs) | function statics: "read the environment once" flags and trace counters (`dbg`, `on`, `n`, `shown`, `saved_regs` ...) | D; `saved_regs` (cpu.c 696) is written only in trace mode. Entt `ndix_regime` and Chain `latch` are read in normal runs: read once, not checked further |
| io.c | `t_store_mode`, `t_xchg_bytes`, `t_xchg_old` are thread-local (io.c 304); `ptewatch_*`, `vwatch_*` and watch statics | P, already right; D |
| debug_api.c | `g_trace_*`, `g_call_stack*`, `g_profile*`, `g_memtrace_flags`, `g_mmu_log_level`, `g_radix`, `g_show_*`, `g_stdout_pending`, `g_out_at_line_start`, `g_demangle`, `g_profiling`, `g_total_instructions`, `g_trap_invalid` | D. The call-stack push and pop have no caller in `src` outside debug_api.c |
| breakpoints.c, machine_loader.c, memory_map.c, nd500_disasm.c | text buffers, `g_blocks`, `json_buffer`, `g_disasm_radix` | D |
| ndlib_domains.c | `ndlib_loaded_domains` (87,040 bytes; the loader writes it, ndlib_dom_loader.c 719; only debugger commands read it) | D, but two loaders write it: L |
| ndlib_symbols.c, ndlib_aout.c, ndlib_color.c | symbol tables, a.out sizes, colour | D; the :DOM run does not need them (inference) |
| nd500_xmsg.c, nd500_fecall.c (rest), nd500_host_posix.c, nd500_ndix_boot.c | XMSG, front-end calls, disks, NDIX boot | B |
| cJSON.c | hooks, error position | D |
| debugger library | `g_machine` (dap_adapter.c 210) and the server state | D, one attached machine per process |

`mon/nd500_run.c` has no mutable global.

### 2.2 nd100x (debugger build; sintranx builds without it)

| Where | What | Kind |
|---|---|---|
| cpu.c | `g_reg` (620 bytes, `s_cpu_regs`), `g_volatile_memory` (16 MB), `g_operand`, `g_instr_counter`, `s_cpu_jmp_buf`, `s_cpu_run_mode`, `s_cpu_stop_reason`, `s_lvlcnt`, `s_activate_sleep`, `last_device_irq_bits`, `g_cpu_exit_code`, `s_watch_hit_*`, the statics of `limit_fetch_faults` | P |
| cpu.c | `g_current_cpu_type`, `g_current_fpp_type`, `g_nd_memsize` (cpu_mms.c `g_mms_type`), `g_cpu_max_instr`, `g_start_addr` | H for sintranx (one setting for all); the loader writes the start address: P |
| cpu.c | idle and throttle settings (`s_idle_*`, `s_host_cpu_*`, `cpu_throttle_*`, throttle statics) | H; the two throttle counters are P |
| cpu.c | `g_disasm`, `g_cpu_trace`, `g_bsd_debug`, `s_bsd_kstk_min`, `nd110_trace_*`, `g_cpu_breakpoint_*`, ring (`ring_buf` 1.3 MB, `ring_idx`, `ring_count`, `s_ring_*`, `g_cpu_ring_dump_size`), `dbg_poll_ctr`, `s_debugger_*` | D |
| cpu_instr.c | `s_mon_handler`, `s_mon_handler_ctx`, `s_mon_context`, `s_priv_*`, `s_illegal_*`, `s_bcd_d1/d2` | P |
| cpu_instr.c | `g_instr_funcs` (dispatch), `g_versn`, cpu_model.c `g_models` | H (set at start, from the CPU type) |
| cpu_instr.c | `g_guest_mon_*`, `dump_*`, `clpt_calls`, `guest_trace`, `s_ring_at_clpt` | D; `g_guest_mon_number` is read at every instruction |
| cpu_mms.c | `g_paging_tables` (shadow memory), `g_ecc_latch`, `s_memory_banks`, `s_memory_bank_count`, `g_dma_access`, `s_tset_lock_held`, `s_tset_old*` | P |
| cpu_mms.c | `s_tset_lock_fn`, `s_tset_unlock_fn` | B |
| cpu_mms.c | counters (`degrade_count`, `ring_mpv`, `pf_calls`, `mpv_count`, `s_ring_at_pf`), `debug_info` | D |
| cpu_bkpt.c, cpu_disasm.c | breakpoints, watchpoints, disassembly tables | D; names are constant |
| load_prog.c, load_bpun.c | `s_last_prog_header/_valid`, `s_last_error`, `s_last_bpun_header/_valid` | P (safe today: loads run on the kernel thread, sintranx `load_call`) |
| devicemanager.c, device.c | `device_manager`, `s_tick_list*`, `s_irq_bits`, `g_dev_irq_dirty`, `g_dev_tick_wanted` | B, but `cpu_run` ticks them after every instruction (cpu.c 1273): see section 3 |
| machine.c, mfbus_bridge.c, all other devices, panel, musashi glue | drives, ND-5000 bridge, terminals, floppy, SCSI, Ethernet, RTC | B |
| log.c (`s_log_lock`, `s_sink`), telnetserver.c, keyboard.c, ndlib.c `s_saved_tty`, printjob.c, floppydb.c, download.c, gunzip tables | host services | log: L, has its lock; rest B |
| nd100x_ndmon.c | `s_console`, `s_input_ended`, `s_starter`, `s_started` | shell only, except `s_started`: read by the glue (211), must be in the glue: P |
| nd100x_ndmon.c | `s_trace`, `s_summary_registered` | D |
| debugger library | all `s_` and `g_` state | D, one per process |

### 2.3 ndmonlib

Everything below is touched only on the kernel thread if every ndmonlib call is made there, so it needs no lock.

| What | Verdict |
|---|---|
| `s_system` (mon_session.c), `serving` | right: one thread |
| `g_halt_reason` (mon_params.c 326), the static `why`/`reason` texts in 8 handlers, `g_log_buffer` (mon_log.c 20) | right on one thread. mon_log must not be called on a program thread |
| `g_registry*`, `mon_nd100_calls`, `host_calls`, `g_unimpl_behavior`, `g_inprogress_behavior` | set before the threads start |
| `g_exec_cmd` (317B), `g_call_cmd` (70B), `g_start_program` (mon_command.c) | one hook per process: the hook must find the session served, then start on that session's program thread. **Open work** |
| `MonSession.program` (mon_session.h): one record per session | a program started by 317B or 70B shares it (plan-sintran-state 5.3). **Open work** |
| `g_queued_console*`, `g_stdio_console`, `g_orig_termios`, cleanup flag | shell and tests only; sintranx gives a console per session |
| `mon_console_wait_block` and `mon_wait.h` on the program thread | meant for that thread (nd500x `docs/RUN-PROGRAM-LIBRARY.md`); step 1's test checks it |
| `strtok` in mon_file_rights.c 99 | right on one thread |

No thread-local variable exists in ndmonlib. Not checked: reservations between two sessions opening one file.

## 3. The ND-500: one machine and one CPU per run

**What a run needs.** `sizeof` read from the built program:

| Part | Bytes |
|---|---|
| Nd500Machine | 88 |
| Nd500Cpu | 25,728 |
| translation cache | 49,280 |
| segment table (8192 x 8) | 65,536 |
| domain table (256 x 208) | 53,248 |
| page owner map (16 MB / 2 KB x 4) | 32,768 |
| breakpoint manager | 20,504 |
| trap store | 344 |
| growable table (64 x 24), when moved | 1,536 |
| **sum** | **about 250 KB**, plus the used pages of 16 MB (allocated with `calloc`: untouched pages cost nothing, inference) |

During a run `place` also keeps copies of the segment and domain tables (about 119 KB) and of the
growable table. A run needs its own machine because the PST, the domain numbers and the physical pages are one
set each. Two domains in one machine would share the stop reason, the run flag and the breakpoints.

**Who reads "the" machine:** no CPU code. The machine and CPU are passed as arguments (checked by the
list above; the only machine pointers in globals are `g_report_machine` and the debugger's `g_machine`). What lacks a
CPU argument is the trap query: 323 uses of `nd500_trap_occurred` in 162 files.

**Alternatives**

| Design | For | Against |
|---|---|---|
| A. Pass a pointer everywhere | nothing hidden | 323 trap queries in 162 files change, all in the CPU the lanes run |
| **B. Machine and CPU by argument as today; remaining state moved into them; the trap store stays bound per thread** | the smallest change; the bridge has run this way; no new cost per instruction (the pointer is read already) | a thread that touches a CPU must bind first; forgetting it is silent, so a debug check is added |
| C. One process per program | a crash of the emulator ends one program only | the owner decided one process; every memory access of a monitor call would cross processes |

**Recommendation: B.**

- `Nd500Cpu` owns its trap store and the repeated-trap guard. `nd500_run_execute` binds at its start and puts the old
  binding back at its end. `nd500_mon_glue_call` does the same around itself, for whatever thread it runs on.
- A `Nd500MemoryShare` record (page map, list of caches, lock) is made by `nd500_machine_init`;
  `nd500_machine_init_shared` takes the pool's one, so the ND-5000 CPUs keep sharing. Only
  `io.c` 386 and the bulk flushes use it. Another CPU's cache is only ever marked (flush pending), never written.
- `g_growable` moves into the machine.
- Staging gives a `Nd500StagedDom` the caller owns; the old functions keep one default object for the shell and debugger.
- One lock per machine. `nd500_cpu_lock` has 10 uses in 5 files.
- `nd500_mon_files_init` leaves the machine start and end; the shell and the booted machine call it once themselves.

## 4. The ND-100: one context per run

**Today.** `g_reg` is a pointer, used through macros (`cpu_types.h` 600-680): 1,299 uses in 9 files in `cpu/`, 117
in the debugger, 72 in the front ends, 36 in `ndmon/`, 12 in devices, 8 in `machine/`. Memory is a 16 MB array used in
cpu.c and cpu_mms.c only (cpu_mms.c 1456, 1545, 1647, 1656). Instruction functions take only the opcode
(`InstrFunc`, cpu_types.h 159). A fault jumps to `s_cpu_jmp_buf` (cpu.c 519, 1183).

**Points found**

- `cpu_reset` clears all 16 MB at every program load (cpu.c 1425, 1498), so a context must clear only its installed memory.
- Memory per run: 620 bytes of registers, 4 KB of page tables (2,048 words), 4 MB of memory (the shell's setting), up to 2 MB of ECC
  latch (`g_nd_memsize` bytes, allocated only on first use; cpu_mms.c 1304). A program itself uses 2 x 64K words.
- The glue reads registers and memory on the kernel thread. A memory fault there would jump to another thread's jump
  buffer, which C does not define. A :PROG maps all 64 pages read, write and run, so inference: it does not happen today. The glue must
  not rely on it: the fault is noted and raised on the program thread.
- `cpu_run` ticks the device manager at every instruction. A run library program cannot reach a device (IOX is privileged and stops
  it). Inference: the tick can be left out when the context has no device manager; the RTC's timing must be checked, since the
  settings ask for a wall-clock RTC.
- Device interrupts (`cpu_device_interrupt`) and the booted machine's threads touch the one machine only.

**Alternatives**

| Design | For | Against |
|---|---|---|
| A. A CPU pointer argument in every function | no thread rule | about 1,300 uses, every instruction function and the dispatch table; also the devices that raise interrupts; conflicts with all other CPU work; cost not known |
| **B. One struct `Nd100Cpu`, one pointer, the pointer thread-local only when the build asks** | the macros change, the code does not; the host binds a context, so kernel and debugger threads can use it | two build forms; a thread that touches a CPU must bind first |
| B2. Every variable thread-local | fewest edits | kernel and debugger threads cannot reach another thread's program; 16 MB per thread. Rejected |
| C. One process per program | isolation | as for the ND-500 |

**Cost of a thread-local pointer** (compiled to assembly for this plan, one small function, `-O2`):

| Compiler | Result |
|---|---|
| gcc 11.4 Linux | one instruction, `%fs:` address. Same length as a global |
| gcc 16.2 w64devkit (the Windows compiler sintranx names, `cmake/platform.cmake` 11) | three extra loads |
| gcc 10 mingw cross compiler | a call to `__emutls_get_address` at every use. Too slow: not to be used for this build |

**Recommendation: B.** `ND100X_CPU_LOCAL` is empty by default and `_Thread_local` when sintranx sets it. In the default form
the struct is one static object and the macros name it directly, so nd100x, its WASM build and the booted machine keep plain
addresses. Reads of the register pointer may even be shorter (inference). The instruction loop can take the
pointer once per slice if step 1 shows a cost.

**What breaks, and what is done**

| Part | Effect |
|---|---|
| Kernel thread (glue, loader) | binds the program's context for the call, puts the old one back |
| Debugger thread | binds the context it is attached to |
| Devices, MFbus bridge, panel | default form: none. They are not in the run library form |
| WASM | no thread support asked for, so default form |
| setjmp buffer | in the context; a jump never leaves its thread |

## 5. Steps

Sizes: S up to half a day, M one to two days, L three to five days (guesses).

| # | Step | Repo | Size | Test, failing first where it can |
|---|---|---|---|---|
| 16 | 317B and 70B per session: ndmonlib (9c64654: `mon_session_set_hooks`, `mon_program_push`/`pop`), the nd500x and the nd100x pin are built; left: sintranx registering its hooks | nd100x, sintranx | S | two sessions each start a program from a program; each comes back to its own (in ndmonlib: test `sessions`) |

Each step moves the pins and can be tested alone.

**Tests that cover the whole, run at steps 9 and 15:** two programs on two threads; ThreadSanitizer clean; one stopped (stop flag, and waiting
for input) while the other computes; one that faults without end; one killed by the caller; the same :DOM twice; a debugger
on one of two. nd500x `test/test_run_mon_thread.c` is the model for "no ndmonlib call on a program thread".

## 6. Speed, and proof that the booted machine is unchanged

**Speed.** `perf` and `taskset` are on the WSL machine. The script runs one fixed
program, pinned to one core, 20 times before and 20 after, in turn (before, after, before, ...), and reports user time per
instruction (`Nd500RunResult.steps`; `g_instr_counter`). Before-against-before is run first and gives the noise. A step
is accepted when the medians differ by less than that noise. Programs: a PLANC-500 and a PLANC-100 compile, and a compute-only loop for each
CPU. The number of instructions must be equal to the last one.

**Booted lanes.** Lane 2 uses both emulators' CPUs, so each step that touches shared code shows one of:

- *same object code* (best): `objdump -d` of every library member that the step should not change, before and after, is identical;
  step 11 in the default form changes addresses, so it cannot use this proof for the CPU files;
- *same run:* lane 2 boots, PLANC-500 compiles, links and runs BE01, as earlier commits did; the ND-500 and ND-100
  ctest suites pass; `test_mfbus_bridge` passes; nd500x NDIX boot unchanged. Steps 3, 6, 7 and 8 need this, and
  a run with the ND-5000 CPUs on.

RetroCore: these steps change where state lives, not what an instruction does, so inference: no RetroCore change is due. If
any step changes an instruction, the rule in force applies (RetroCore and its variant tests).

## 7. Conflicts with work in progress

| Work | Touches | Order |
|---|---|---|
| Crash dumps (built; plan-crash-dump.md) | `nd100_run.c` endings | step 11 keeps them. The address ring of the ND-500 stays per thread |
| Shared command list (next; analysis-shell-commands.md) | ndmonlib `mon_command`, the shells | step 16 waits for it |

## 8. Found on the way

nd500x: BUGS.md P24. nd100x: BUGS.md I3 (`run_end_tests` failed once).

## 9. Not known

- Opens of one file by two sessions: ndmonlib does not check across sessions.
- Whether the WASM builds of nd500x stay as they are; they have no threads, so the thread-local binding has one thread.
