# The .snx door: how a program calls the system (analysis, 2026-12-04)

The owner asked for this before the door is fixed for good: "be a kernel designer expert - analyse
what sintranx MON and other kernels like Linux do - options that work well now, in the future,
don't have much overhead and are flexible."

## 1. What the door has to carry (measured in ndmonlib, 2026-12-04)

- On the ND-500 every input goes in through the CALL block (a count, then one address per
  operand). No ND-500 call takes a value in a register: ndmonlib has a `get_i1` callback, but no
  handler calls it.
- Coming back: the K flag (error) and W1. About 40 calls put an error code in W1 with K set;
  8 calls put a value in W1 on success (11B GetBasicTime, 114B GetTimeUsed, 151B GetRTAddress,
  162B OutString status, and others). No ND-500 call uses W2, W3, W4 or another register.
- A, T, X, D belong to the ND-100 call form. They are used only by ND-100 programs on nd100x,
  never by .snx.

## 2. How other systems do it

| System | Call number | Inputs | Outputs | Errors |
|---|---|---|---|---|
| SINTRAN ND-500 | the CALLG address | CALL block of addresses | written through the addresses, plus W1 | K flag, code in W1 |
| SINTRAN ND-100 | MON n | registers A, T, X, D | registers, or through addresses | skip return, code in A |
| Linux | a register | up to 6 registers; structures by pointer | through pointers; one return value | return value -1..-4095 = -errno |
| Windows NT | a register | arguments; structures by pointer | through pointers; IO_STATUS_BLOCK {Status, Information} for I/O | NTSTATUS return value |
| Linux io_uring | opcode in a record | a 64-byte record (SQE) in a shared ring | a 16-byte record (CQE): user tag, result, flags | result < 0 = -errno |
| WASI (WebAssembly) | one import per call | i32/i64 arguments, pointers into memory | written through pointers | return value = errno |
| Fuchsia | one call per function | arguments, pointers | through out-pointers | zx_status_t return |

What they all share:

1. **No registers at the boundary in the new systems.** A register is a CPU's private thing.
   Linux and NT pass the first values in registers only because their callers are machine code.
   For WebAssembly there are no machine registers at all, so "W1" is only a name for one more
   output value, which the compiler (nd-lang) keeps wherever it likes.
2. **Status in the return value, everything else through memory.** Each output gets a place
   in memory that the caller names. NT's IO_STATUS_BLOCK is exactly SINTRAN's K + W1: a status
   and one extra value.
3. **Records grow by a size or version field.** Linux's newer calls (clone3, openat2) pass
   `struct + size`, so a new field never needs a new call number.
4. **The expensive part is the crossing, not the bytes.** io_uring exists because the crossing
   costs far more than reading a record. In sintranx the crossing is the hand-over to the
   kernel thread (microseconds); reading a few words of memory is nanoseconds.

## 3. Options

**A. W1 word in front of the block** (nd-lang's proposal). Small and works today. It cannot
grow: a second value means another decision.

**B. W1 and K packed into a 64-bit answer.** Nothing in memory. Covers today's ND-500 fully,
but cannot carry an input, and cannot grow.

**C. One import per call, typed (the WASI way).** Fastest per call and self-describing, but
hundreds of imports, generated from the YAML; every new call changes the import list, and the
generic ND-500 block path in ndmonlib is not used.

**D. A call record (the clone3 / io_uring shape).** The door gets one address: a record with a
small fixed header, followed directly by the unchanged ND-500 CALL block.

    header (big-endian 32-bit words, like the block):
      0  size of the header in bytes (16 now; a larger value means newer fields follow)
      1  call number
      2  W1: in before the call, out after it
      3  flags, out: bit 0 = K
    then the ND-500 CALL block: operand count, then one address per operand

    import: snx.mon_call(i32 base, i32 record) -> i32
      0  done, K clear     >0  done, K set, the error code (also in W1)
      <0 stopped by name (-1 unknown call, -2 outside memory, -3 not built)

- Now: carries everything the ND-500 uses (K, W1 out), and W1 in if a call ever needs it.
- Future: new fields go after word 3 and raise the size; an old sintranx reads the words it
  knows, a new one checks the size. Our own calls (the window call 175B) use the same record.
  A batch or ring of records (io_uring style: many calls, one crossing) can come later with no
  format change, since each call is already a self-contained record.
- Overhead: four extra words read and two written per call, against a crossing that already
  costs a thread hand-over. The block itself is read by ndmonlib's ND-500 path as today.
- nd-lang's runtime already builds the block in its own memory; it writes the header in front.

## 4. Recommendation

D. It is what the newer kernels converged on (status in the answer, a sized record in memory),
it keeps the ND-500 CALL block the owner chose untouched, it takes W1 both ways, and it leaves
room for batching. Cost now: one routine at nd-lang and one in sintranx, both written today.

## 5. Debugging a .snx program (summary; the full guide is in libwasmvm)

The guide is libwasmvm's `src/docs/debugging.md`. Key points, checked 2026-12-04:

- Look inside a module with wabt (`wasm-objdump -h/-x/-d`, `wasm2wat`) and wasi-sdk's
  `llvm-dwarfdump` (`--debug-line`, `--lookup=ADDR` gives the PLANC file and line).
- PLANC lines in DWARF need `planc -g` and clang `-g`; nd-lang's `tools/snx/build-snx.sh`
  does not pass `-g` to clang yet, so its modules carry DWARF for wasi-libc only.
- Source-level stepping today runs OUTSIDE sintranx: wasmtime `-D debug-info` under gdb, with
  a stub module named `snx` for the door. Breakpoints, `next`, `bt` work on PLANC lines; the
  stub door stops the program at its first monitor call.
- In sintranx there is no per-call log yet: ndmonlib's `mon_log` is never turned on by
  sintranx, and snx.c prints nothing per door call. A switch for it is a small change here.
- libwasmvm has no API to read pc, frames, locals or the value stack, so a program on
  libwasmvm cannot be stepped. Recommended order: a small inspection API in the engine, then a
  DAP server through libdap like nd100x/nd500x (VS Code, the dap-debugger MCP, octal by
  default with B suffix, radix selectable); lldb's gdb-remote wasm protocol only if needed.
