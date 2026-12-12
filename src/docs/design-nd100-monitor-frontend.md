# Design: an ND-100 front end for ndmonlib (plan step M5)

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Status: written 2026-11-30 for `docs/plan-monitor-calls.md` step M5, read on ndmonlib d947a73, nd100x
321773a, nd500x and nd-lang as checked out that day. The same day the owner chose option A, built
for speed (generated code, no run-time lookup); section 4.2 and section 5 now describe that, and the
first three calls (2B, 22B, 162B) were built and measured that way (ndmonlib dd66d52,
`docs/measurements/moncalls-nd100-first-2026-11-30.md`).

How facts are marked in this document:

- **[manual p.N]** - *SINTRAN III Monitor Calls*, ND-860228.2 EN, as OCR'd in NDInsight
  (`Developer/MON/Monitor Calls.md`), or the per-call YAML made from it (`Developer/MON/calls/*.yaml`).
- **[NPL file:line]** - SINTRAN's NPL source in NDInsight (`SINTRAN/NPL-SOURCE/NPL/`). It is a
  *different revision* from the carved L07 image, so it shows how SINTRAN works, not byte-for-byte
  what L07 does.
- **[carve]** - the carved L-VSX-500 image in NDInsight
  (`tools/sintran-segment-carver/versions/L-VSX-500/re/`: `MON-CALL-INDEX.md`, `TASK-05-results.md`,
  `mon-analysis/<call>/README.md`).
- **[code repo:file]** - read in the source of ndmonlib, nd500x, nd100x or nd-lang.
- **[measured]** - a run under SINTRAN III (lane 2), with the measurement file named.
- **Inference:** marks a conclusion that is not read directly from any of these.

---

## 1. How the ND-100 calls the monitor

### 1.1 The instruction

- `MON n` is opcode `153000B` with the call number in bits 7-0, so `n` is 0..377B
  [code nd100x:src/cpu/cpu_instr.c, `opcode_mon_monitor_call`, registered for range 153000-153377].
- nd100x today: below level 14, it puts the number (sign-extended from bit 8) into **T of level 14**
  and raises internal interrupt 14 with bit 1 ("monitor call"). P is not changed; the calling level
  goes on at its own P+1 when level 14 gives control back, "unless the monitor changes the saved P"
  [code nd100x:cpu_instr.c, comment and `cpu_interrupt(14, 1 << 1)`].
- The "debugging shim" named in the plan is an empty `if (false) { ... intercepted ... }` block in
  that function [code nd100x:cpu_instr.c]. There is no other MON handling in nd100x outside the
  ND-5000 bridge (`mfbus_bridge.c`), which serves *ND-500* calls, not ND-100 ones.
- In SINTRAN: `MON N -> ENT14 072167B -> X := MEM[MGOTA+N] -> JMP ,X`; 32 of 256 slots are fast
  resident handlers, 224 go through `MFELL` to the real table `MCTAB` at `005620B` [carve
  MON-CALL-INDEX.md, "CORRECTION (2026-07-13)"]. The table has 256 slots, one per 8-bit number.
- **Open:** calls numbered 400B and above are listed in the manual for the ND-100 only in a few
  cases. The 8-bit field cannot hold them. How an ND-100 program reaches them is not known (none of
  the 22 calls in section 1.4 is above 377B).

### 1.2 Where the parameters are

SINTRAN keeps the caller's registers in a save area and its call workers read and write them by
name: `ZAREG`, `ZTREG`, `ZXREG`, `ZDREG`, `ZLREG`, `ZPREG` (and `ZSREG`) [NPL RP-P2-MONCALLS.NPL
:2785 `TRIPLE TRIP1=ZPREG,TRIP2=ZAREG,TRIP3=ZSREG`; carve TASK-05-results.md for 313B, GDEVTY, MEXIT].
So a monitor call's input and output on the ND-100 *are* the user's registers. The manual's MAC
examples show which register each parameter uses. Seen in the YAML files read for this design,
there are five forms:

| Form | What the register holds | Example (source) |
|---|---|---|
| R1 value in a register | the value itself (16 bits) | 1B: T = device; 2B: T = device, A = byte [manual 1B, 2B YAML `mac`] |
| R2 address in a register | a word address in the user's space; the data is there | 32B: X = address of the text; 50B: X = name, A = type [manual 32B, 50B] |
| R3 address of a parameter list | A = address of a list of addresses, one per parameter, as on the ND-500 | 162B: A -> {DEVNO, TEXT, COUNT}; 104B: A -> {NOTIM, TUNIT} [manual 162B; manual p.24 example] |
| R4 bytes packed into registers | the data itself spread over several registers | 22B: T = device, A,D = bytes 1-4, L = bytes 5-6, X = bytes 7-8 [manual 22B] |
| R5 fields packed into one register | bytes or bits of one register mean different things | 214B: X left byte = directory index, right byte = user index, bit 15 = remote; A = address of name; T = address of remote id [manual 214B] |

16-bit against 32-bit: an INTEGER in the ND-100 forms is one 16-bit word. Where a call needs a
32-bit value on the ND-100 (for example a block number of 144B or 117B), it comes as a register
pair (A,D) or a double word at an address. Which one, per call, is in the manual's MAC example; it
was not read for every call for this design. **Inference** from the R1 and R4 rows: no general rule
can be assumed, it has to be written per call.

### 1.3 How results, errors and the skip return come back

- **Skip return.** SINTRAN gives a skip return by adding 1 to the saved P: `MIN ZPREG` (often
  written `MIN ZPREG; 0/\0`) and `ZPREG+1=:ZPREG` [NPL RP-P2-MONCALLS.NPL:626, :683 "SKIP-RETURN",
  :1424 area; RP-P2-CONFG.NPL:239 "SKIP RETURN."; MP-P2-PERF-CODE.NPL:815 "Skip return when ok"].
  313B: chars held in A, chars before break in X, skip return; error 240 in A, no skip [NPL
  RP-P2-MONCALLS.NPL:2938-2989 via carve TASK-05-results.md]. GDEVTY: T and D results, A = 0,
  skip; error 33 in A [same].
- **Which way round: measured.** Success skips to P+2; an error returns to P+1 with the code in A
  [measured, `docs/measurements/moncalls-nd100-first-2026-11-30.md`: 2B and 22B, probe MONP1]. The
  manual's MAC examples (`JMP ERROR` straight after the `MON`) [manual p.24 example, and 1B, 2B,
  16B, 22B, 50B, 66B, 214B, 327B YAML `mac`] and the NPL source are right; the prose on page 24
  ("Error codes different from 0 cause skip return") [manual p.24, line 948] is wrong for these calls.
- **Error code:** in A ("Error number in register A") [manual, every MAC example read].
- **Results:** in registers, mostly A (1B byte, 16B type, 50B file number, 66B count) [manual], but
  also X, T, D (313B, GDEVTY above) [NPL].
- **Not every call has an error return.** 162B returns a status in A with no `JMP ERROR` after it
  [manual 162B]; 32B shows no error return at all [manual 32B]; 0B does not come back. So "skip on
  success" is a property of each call, not of the instruction.
- The K flag is not used on the ND-100 for this (the manual's MAC text never tests K). **Inference.**

### 1.4 The 22 calls real programs use

The list is from `docs/measurements/ndmonlib-status-2026-11-30.md` section 3. Registers from the
manual's MAC example in each YAML unless marked. "-" = the manual's MAC example was not read for this
design (to do in step D1 of section 5).

| Call | Name | ND-100 input | ND-100 output | Error return | Form |
|---|---|---|---|---|---|
| 2B | OutByte | T device, A byte | - | JMP after MON, code in A | R1 |
| 1B | InByte | T device | A byte | JMP after MON, code in A | R1 |
| 50B | OpenFile | X address of name, A address of type, T access | A file number | JMP after MON, code in A | R1+R2 |
| 66B | InBufferSpace | A device (not T) | A count | JMP after MON, code in A | R1 |
| 3B | SetEcho | - | - | - | - |
| 72B | EnableEscape | - | - | - | - |
| 267B | TimeOut | - | - | - | - |
| 43B | CloseFile | T file number [manual p.24 example] | - | - | R1 |
| 16B | GetTerminalType | T device | A type | JMP after MON, code in A | R1 |
| 221B | CreateFile | - | - | - | - |
| 71B | DisableEscape | - | - | - | - |
| 36B | NoWaitSwitch | - | - | - | - |
| 214B | GetUserName | A address of name buffer, X dir/user index (bit 15 remote), T address of remote id | name at A | JMP after MON, code in A | R2+R5 |
| 307B | TerminalNoWait | - | - | - | - |
| 0B | ExitFromProgram | none | does not return | none | - |
| 32B | OutMessage | X address of text | - | none shown | R2 |
| 143B | ExecutionInfo | - | - | - | - |
| 44B | GetUserEntry | - | - | - | - |
| 70B | CallCommand | - | - | - | - |
| 100B | StartRTProgram | - | - | - | - |
| 151B | GetRTAddress | - | - | - | - |
| 330B | TerminalStatus | - | - | - | - |

Also read, outside the 22: 22B (R4, above), 162B (R3: A -> {device, text, count}, status in A, no
error return), 327B (T function, A file number, X buffer address, result in A; "Only function 1 is
available on ND-100") [manual 327B], 104B (R3) [manual p.24].

None of these ND-100 forms has been measured on SINTRAN III. Everything measured so far (lane 2)
ran PLANC-500 programs on the emulated ND-5000, which is the **ND-500** call form
(`tools/image/lane2-probes.sh`, header).

### 1.5 Strings and buffers on the ND-100

- A string parameter ends with an apostrophe `'` [manual p.24 "All string parameters must be
  terminated with an '"]. The same terminator as the ND-500 helper uses (0x27).
- Addresses in registers are **word** addresses, 16 bits, in the user's virtual space. A string
  starts on a word; byte 0 is the left (high) half of the word. **Inference** from MAC string
  layout; not checked against a call for this design.
- 162B has a third parameter, the byte count, on the ND-100; the ND-500 form has two [manual 162B,
  `mac` against `assembly_500`]. So parameter lists can differ in length between the two CPUs.
- 327B's ND-100 buffer is "26 words" [manual 327B]. Buffer sizes in the manual are in words on the
  ND-100 and in bytes on the ND-500 for some calls. **Inference**; must be written per call.
- The user's memory: SINTRAN reaches the caller's space through the *alternative page table*
  (`CALL DALTON`, "the user's alternative page table must be set before copying", `MOVUS` with
  `OLDPAGE`) [NPL RP-P2-MONCALLS.NPL:1255-1263, :1443, :3726]. A front end running *instead of*
  SINTRAN reads the user's space with the page table the program runs on.

---

## 2. What in ndmonlib assumes the ND-500

From `include/ndmon/mon.h`, `mon_types.h` and `src/core/mon_params.c` [code ndmonlib]:

| Place | ND-500 assumption |
|---|---|
| `MonContext.arg_addresses[]` | every parameter is reached through an address (the CALLG list). No way to say "this parameter is a value in a register". |
| `mon_read_param_word` / `mon_write_param_word` | a word is 32 bits, read with `read_word` at the parameter address. |
| `mon_read_param_dword` | two 32-bit words at `addr` and `addr + 4`: byte addresses. |
| `mon_read_sintran_string` / `mon_write_string` | the parameter address is a *byte* address and bytes follow at `addr + i`. `mon_write_string` ends with 0x00, not `'`. |
| `mon_read_descriptor_string` | `[Length:4][Pointer:4]` at the parameter address - the ND-500 PLANC/FORTRAN descriptor. |
| `read_phys_*` / `write_phys_*` | ND-500 fecall packets addressed by ND-100 word address (comment in `mon_types.h`). |
| `set_i1` / `get_i1` | the result register is W1 (I1). |
| `set_k_flag`, `error_flag` | the error is signalled by K. On the ND-100 it is "no skip" plus the code in A. |
| `mon_set_error` comment | already says "For ND-100: error_flag -> K flag, error_code -> A register (typically)" - the K part does not match section 1.3. |
| `wait_requested` | "rewinds PC to the CALLG"; on the ND-100 it would be the MON instruction. The mechanism fits; the comment and nd500x's use are ND-500. |
| `allocate_segment`, `connect_file_as_segment`, `writeback_file_segment`, `release_file_segment` | ND-500 domains and segments (412B, 413B, 422B, 43B). |
| `mon.h` header | "Public API for MON call handling in ND-500 emulators"; dispatch is "called when CALL/CALLG targets segment 31". |
| `ND500X_*` environment names | an emulator's names inside a shared library (nd-lang `docs/host/ndmonlib-review.md` N5). |

The ND-500 front end (nd500x `src/cpu/nd500_mon_sintran.c`, `nd500_mon_sintran_call`) copies the
CALLG argument addresses into `arg_addresses`, sets the callbacks, calls `mon_dispatch`, then puts
`error_code` in W1 itself and handles `wait_requested` and `halt_requested` [code nd500x]. The PC
binding (nd-lang `runtime/planc_mon_ndmon.c`, `monitor()`) does the same over a byte array, with its
"ADAPTER" for W1 [code nd-lang]. Both are ND-500 call forms.

---

## 3. Handlers that go past the helper layer

Counted with a search over `src/handlers/*.c` at ndmonlib d947a73 for each raw access, then 1B, 22B,
66B and 162B read by hand. "Needs" says what an ND-100 front end needs from that handler.

| What the handler touches | Handlers | Needs |
|---|---|---|
| `ctx->read_word` / `write_word` directly (32-bit word at an address it computes) | 113B 21B 22B 24B 256B 257B 30B 317B 327B 3B 4B | a helper that reads "parameter n as a value" whatever the CPU. 22B and 24B read the ND-500 `[count][address]` record; on the ND-100 the bytes are *in registers* (R4) - a different reader, not a different address. |
| `ctx->read_byte` / `write_byte` at an address it computes | 117B 120B 144B 162B 214B 21B 22B 24B 256B 257B 262B 317B 327B 336B 41B 503B 504B | a "buffer of parameter n" helper: start address, length unit (byte or word), byte order. 162B also reads 16 bytes for a log line. |
| `ctx->arg_addresses[i]` directly | 113B 117B 120B 144B 162B 214B 21B 22B 24B 256B 257B 262B 317B 327B 336B 3B 41B 4B 503B 504B 511B | same as above: on the ND-100 a parameter may have no address at all (R1, R4, R5). |
| `set_i1` / `get_i1` (result in W1) | 114B 11B 122B 162B 256B 30B 321B 66B 67B | a "result" helper that the front end maps: W1 on the ND-500, A (or the call's register) on the ND-100. |
| `set_error_code` used to deliver a *result* | 1B (puts the byte read into W1 through the error-code callback) | 1B should say "result = byte"; on the ND-100 the byte goes to A after a skip. |
| writes a result both to W1 and to a parameter "if arg_count >= n" | 1B, 66B, 162B, 122B | the result's place must come from the call's layout, not from how many parameters the caller passed. |
| `mon_read_param_dword` | 263B | a 32-bit value helper that knows the ND-100 has it as two 16-bit words. |
| `mon_read_descriptor_string` | 12B 221B 256B 317B 32B 50B 54B 70B | on the ND-100 a string is "address of text, ends with `'`" (32B X, 50B X/A); no descriptor. |
| `mon_read_sintran_string` | 12B 256B 317B 54B 70B | works if the front end gives byte addresses (section 4.1). |
| `mon_write_string` | 35B | ends with 0x00; SINTRAN's end mark is `'` (to check per call). |
| segment callbacks | 412B 413B 422B 43B | ND-500 only; 43B (CloseFile, one of the 22) calls `writeback_file_segment` when the file was connected as a segment - with no callback set it must skip that path. |

Count: 21 handlers reach `arg_addresses` or raw memory directly; 9 use W1. Of the 22 calls real
programs use, the ones in these lists are 1B, 3B, 32B, 43B, 50B, 66B, 214B, 221B and 70B.

---

## 4. Proposed design

### 4.1 What an ND-100 front end supplies

*Superseded by section 4.2 (2026-11-30):* the front end fills one `MonNd100` struct (registers, the skip,
word reads and writes) and calls `mon_nd100_dispatch`; there is no `MonCpuOps` and no new field in
`MonContext`. The first sketch is kept below for the record.

The ND-100 front end does not pretend to be an ND-500. It gives ndmonlib two things: memory as a
**byte** address space (so the string and buffer helpers work unchanged), and **registers**.

```c
/* include/ndmon/mon_cpu.h (new) */
typedef enum { MON_CPU_ND500 = 0, MON_CPU_ND100 = 1, MON_CPU_HOST = 2 } MonCpuKind;

typedef enum {                    /* ND-100 register names, the order of the ND-100 register file */
    MON_REG_D = 1, MON_REG_P = 2, MON_REG_B = 3, MON_REG_L = 4,
    MON_REG_A = 5, MON_REG_T = 6, MON_REG_X = 7
} MonReg;

typedef struct MonCpuOps {
    MonCpuKind kind;
    unsigned   word_bits;         /* 16 on the ND-100, 32 on the ND-500 */
    /* Memory of the calling program, byte addressed. ND-100: byte address = 2 * word address,
     * byte 0 = left half. Reads go through the page table the program runs on. Returns 0 on a
     * page that is not there and sets *fault, so the dispatcher can stop the call by name. */
    int      (*read_byte)(void *cpu, uint32_t byte_addr, uint8_t *out);
    int      (*write_byte)(void *cpu, uint32_t byte_addr, uint8_t val);
    /* ND-100 only (NULL on the ND-500): the caller's registers as saved at the MON instruction. */
    uint16_t (*get_reg)(void *cpu, MonReg r);
    void     (*set_reg)(void *cpu, MonReg r, uint16_t val);
    /* Return: n = 0 normal (P+1), n = 1 skip (P+2). */
    void     (*set_return)(void *cpu, int skip);
} MonCpuOps;
```

`MonContext` gets one new pointer, `const MonCpuOps *ops`, and a `MonCpuKind`. The present fields
stay, so nd500x and the PC binding go on as they are until they move (step D7).

nd100x would supply (M6, not now): `read_byte` from `mms_read_virtual_memory(addr >> 1,
use_apt=false)` and the half-word select; `get_reg` / `set_reg` on the register set of the level
that executed MON; `set_return` by setting P. nd100x's debugger already has page-table reads that do
not fault (`Dbg_ReadVirtualMemoryDSpace_PIL`) [code nd100x:cpu_mms.c]; the MON path needs the
faulting one, because a page fault is part of what the call does. **Inference** for all of this
paragraph: it is the plan for M6, not a reading of existing code.

### 4.2 Generated code per call and CPU (owner decision 2026-11-30: option A, built for speed)

The owner chose option A and asked for speed in the CPU hot path: **no lookup by name, no string
and no search at run time**. So the `calling:` block is not read at run time at all. A generator
turns it into plain C, and each call is three parts:

| Part | Written by | What it does |
|---|---|---|
| `MonArgs_<n>B` | generator | a plain C struct with one field per parameter either CPU passes (32-bit values; a byte array plus a length for texts and packed bytes) |
| fetch | generator, one per CPU, `static inline` | reads the parameters where that CPU puts them into the struct: ND-100 registers, an ND-100 list of addresses, ND-500 CALLG addresses, descriptors |
| work | hand-written, once, shared | `mon_work_<n>B_<Name>(ctx, &args)`: does the call; never sees a register, a CALLG list or a memory layout |
| return | generator, one per CPU, `static inline` | puts results and the error back: ND-100 skip (P+2) on success or P+1 with the code in A, or a status register; ND-500 K and W1, written parameters |

Entries for each CPU are arrays indexed directly by the call number:

```c
/* include/ndmon/mon_calling.h (hand-written) */
typedef struct MonNd100 {
    void *cpu;
    uint16_t a, d, t, x, l, b;  /* registers at the MON; the return writes the results here */
    int skip;                   /* set by the return: 1 = go on at P+2                       */
    uint16_t (*read_word)(void *cpu, uint16_t word_addr);       /* the program's own space  */
    void (*write_word)(void *cpu, uint16_t word_addr, uint16_t val);
} MonNd100;

extern MonNd100Entry const mon_nd100_calls[256];   /* src/core/mon_calling_gen.c (generated) */
extern MonNd500Entry const mon_nd500_calls[512];

static inline MonResult mon_nd100_dispatch(MonContext *ctx, MonNd100 *cpu)
{
    if (ctx->mon_number >= 256) return mon_nd100_no_form(ctx, cpu);
    MonNd100Entry e = mon_nd100_calls[ctx->mon_number];
    return e ? e(ctx, cpu) : mon_nd100_no_form(ctx, cpu);   /* no form: stopped by name */
}
```

What the generator writes for 22B (ndmonlib dd66d52, `include/ndmon/mon_calling_gen.h`):

```c
static inline int mon_fetch_nd100_22B(MonNd100 *c, MonArgs_22B *a)
{
    a->DeviceNo = c->t;
    a->OutData[0] = (uint8_t)(c->a >> 8);  a->OutData[1] = (uint8_t)c->a;
    a->OutData[2] = (uint8_t)(c->d >> 8);  a->OutData[3] = (uint8_t)c->d;
    a->OutData[4] = (uint8_t)(c->l >> 8);  a->OutData[5] = (uint8_t)c->l;
    a->OutData[6] = (uint8_t)(c->x >> 8);  a->OutData[7] = (uint8_t)c->x;
    a->OutData_len = 8u;
    return 0;
}
static inline void mon_return_nd100_22B(MonContext *ctx, MonNd100 *c, const MonArgs_22B *a, MonResult r)
{
    (void)a;
    if (r == MON_SUCCESS) {
        c->skip = 1;                       /* success: P+2 */
    } else {
        c->skip = 0;                       /* error: P+1, the code in A */
        c->a = (uint16_t)ctx->error_code;
    }
}
```

The ND-500 fetch of the same call reads the CALLG argument count (157B below 2), the device word
and the `[count:4][address:4]` descriptor, and copies min(count, 8) bytes into the same struct.

**How this lines up with the existing ND-500 handlers.** The work part keeps using `MonContext`
for everything that is not a parameter: `mon_set_error` / `mon_set_success` (which still call
`set_k_flag` and `set_error_code`, so nd500x puts `error_code` in W1 as before), the file table,
the console, `mon_request_halt`. The ND-500 fetch reads `arg_count` and `arg_addresses[]` exactly
as the handlers did, and the ND-500 return writes W1 through `set_i1` and output parameters
through `write_word` where the handler did. The registered handler `mon_<n>B_<Name>(ctx)` stays
the ND-500 entry point that `mon_dispatch` (already an array indexed by number) calls; for a moved
call it is one line, `return mon_nd500_<n>B(ctx);`. nd500x and the nd-lang host binding change
nothing.

**How the other handlers move over, one call at a time.** For each call: write its `calling:`
block in NDInsight (sources, the ND-500 part checked against the handler), import, run
`tools/gen_mon_calling.py`, split the handler into the one-line entry and `mon_work_*`, and run
ndmonlib's tests, nd500x's tests and a lane-1 console probe of the call before and after (the
answers must not change). A call that has no `calling.nd100` part has no ND-100 entry; the
ND-100 front end stops it by name. 2B, 22B and 162B were moved this way (section 5).

**What the generator knows.** Only the forms the three calls need: ND-100 `reg` (a value),
`reg_bytes` (bytes packed in registers), `list` (a list of addresses in a register, values and a
text with a count); ND-500 words, a descriptor, and 162B's "descriptor with two arguments, text
and count with more"; returns `skip_on_ok`, `none` with a status register, `k_flag` with W1. Any
other form in a block stops the generator with the file and field named; it is added when the
first call that needs it is moved, never guessed.

### 4.3 Where the layout comes from: a `calling:` block in each call's YAML (owner decision)

The owner decided (2026-11-30) that each YAML in NDInsight `Developer/MON/calls/` gets a structured
`calling:` block with an `nd100` and an `nd500` part, read by a program and checked by the schema.
The YAML is already the source ndmonlib imports (`tools/import_mon_calls.py` copies it into
`metadata/`) [code ndmonlib]. Proposed block, next to `emulation:`, never changing the manual
fields:

```yaml
calling:
  nd100:
    available: true                 # the manual's "100" column
    list_reg: null                  # A when the parameters come as a list (R3)
    params:
      - name: DeviceNo              # must be a name in `parameters:`
        loc: reg                    # reg | reg_addr | reg_bytes | reg_field | list
        regs: [T]
        kind: int16                 # int16 | int32 | text | buffer
        source: {doc: manual, page: <p>, example: mac}
      - name: OutData
        loc: reg_bytes
        regs: [A, D, L, X]          # bytes 1-2, 3-4, 5-6, 7-8, left byte first
        kind: buffer
        bytes: 8
        source: {doc: manual, page: <p>, example: mac, note: "LDD BYTES; LDX BYTES+2; COPY SX DL; LDX BYTES+3"}
    result: []                      # registers that carry results: [{name: ..., reg: A}]
    return:
      form: skip_on_ok              # skip_on_ok | none | no_return
      error_reg: A
      source: {doc: manual, page: 24, example: mac, note: "JMP ERROR after MON"}
    verified: []                    # [{claim, evidence}] - a lane-2 ND-100 probe, when there is one
  nd500:
    available: true
    params:
      - {name: DeviceNo, pass: address, kind: int32}
      - {name: OutData, pass: address, kind: descriptor}   # [count:4][address:4]
    result: []
    return: {form: k_flag, error_reg: W1}
    source: {doc: manual, example: assembly_500}
    measured:
      - {what: "OutData is [count][address of the bytes]", evidence: "docs/measurements/power-and-moncalls-2026-11-29.md section 4 (nd-lang)"}
    handler_check: {ndmonlib: mon_22B_OutUpTo8Bytes.c, agrees: true, checked: 'YYYY-MM-DD'}
```

Example for a list call with a text (162B OutString):

```yaml
calling:
  nd100:
    available: true
    list_reg: A
    params:
      - {name: DeviceNo,  loc: list, index: 0, kind: int16}
      - {name: TextWrite, loc: list, index: 1, kind: text}
      - {name: NoOfBytes, loc: list, index: 2, kind: int16, note: "ND-100 only; not in `parameters:`"}
    result: [{name: Status, reg: A}]
    return: {form: none, error_reg: A, source: {doc: manual, example: mac, note: "STA STAT straight after MON 162, no JMP ERROR"}}
  nd500:
    params:
      - {name: DeviceNo,  pass: address, kind: int32}
      - {name: TextWrite, pass: address, kind: descriptor}
    result: [{name: ReturnStatus, reg: W1}]
    return: {form: k_flag, error_reg: W1}
```

Rules for the block: every entry has a `source` (manual page and which example, an NPL line, or a
carve address); anything inferred carries `inferred: true`; a parameter the manual's `parameters:`
list does not have (162B's count on the ND-100) is allowed and named in a `note`. The schema
(`mon-call.schema.json`) gets the block as optional, so files without it still pass.

**How ndmonlib uses it.** `tools/gen_mon_calling.py` in ndmonlib (beside `import_mon_calls.py`)
reads the imported YAML and writes the code of section 4.2: `include/ndmon/mon_calling_gen.h`
and `src/core/mon_calling_gen.c`. The files are generated and checked in, so a build needs no
Python (`--check` says whether they are up to date). A call with no `calling:` part for a CPU has
no entry in that CPU's array, and is stopped by name ("MON 221B: no ND-100 calling form") - never
a guess.

**How the ND-500 check works.** A second tool (`tools/check_nd500_calling.py`) and a unit test:

1. For each call with an `nd500` part, the test runs the handler under a fake ND-500 memory with
   the parameters laid out as the YAML says (addresses or descriptors), and records what the handler
   read and wrote: which parameter addresses, how many bytes, whether it set W1, whether it wrote a
   parameter.
2. It compares that with the YAML: a parameter read as a word where the YAML says descriptor, a
   result put in W1 where the YAML says a parameter, a parameter count that does not match - each is
   one line in a report.
3. The report also lists the measured answers of tonight's lane-2 runs (`docs/measurements/
   moncalls-*-2026-11-30.md` in nd-lang) against the YAML's `nd500.measured` entries, so a YAML that
   says what SINTRAN III did not do is caught as well.
4. A difference is not fixed by editing the YAML to fit the handler. It is written into ndmonlib
   `docs/BUGS.md` by call number, and the side that is wrong is decided by the manual and the
   measurement (RULE: the spec is the authority, two implementations agreeing is not proof).

**Fill order.** The 22 calls of section 1.4 first, most used first (2B, 1B, 50B, 66B, 3B, 72B, 267B,
43B, 16B, 221B, 71B, 36B, 214B, 307B, 0B, 32B, 143B, 44B, 70B, 100B, 151B, 330B); then 22B, 24B,
162B, 313B, 122B, 327B, 144B (measured on the ND-500 already); then the rest by the manual's MAC
examples. The `nd500` part of each comes from the handler check, the `nd100` part from the MAC
example, then an ND-100 probe (section 6).

### 4.4 How ndmonlib tells which form a call uses

It does not guess from the call: the front end of each CPU calls its own array
(`mon_nd100_calls[]` through `mon_nd100_dispatch`, or the ND-500 registry `mon_dispatch`), and the
entry there is the generated fetch and return for that call on that CPU. On the ND-100 nothing
goes through `arg_addresses`; a list call (R3) reads the list at the address in the register the
YAML names. **One exception to keep in mind:** some ND-100 calls take *either* a value or a list
depending on the caller's language (the FORTRAN `IERR=PASET(APAR)` form next to MAC registers [NPL
RP-P2-MONCALLS.NPL:1247]). Inference: the MON instruction itself is the MAC form; FORTRAN goes
through library routines that load the registers. This is to be checked (U4).
### 4.5 How the PC binding fits

nd-lang's `runtime/planc_mon_ndmon.c` is an ND-500 form over a byte array (it runs PLANC-500's
`#MON_P` semantics). It stays an ND-500 caller of `mon_dispatch` (byte array reads, W1 in a
C variable). Nothing in it changes for M5. When the helpers of 4.2 exist, its "ADAPTER" for W1
(`if (ctx.error_flag ...) planc_w1 = ...`) can go, because the dispatcher does that. A native
*ND-100* program (PLANC-100 or NPL compiled for the host) would be a fourth user with
`MON_CPU_ND100` over a word array; not planned now.

### 4.6 Options for the front end (owner request: 2 to 4 real choices)

**Option A (chosen by the owner 2026-11-30, as section 4.2: generated code, no run-time tables or names) - Layout tables generated from the YAML `calling:` block; handlers use named-parameter
helpers (recommended).**
What it means: section 4.2 and 4.3 as written. One handler per call for all CPUs; the
difference between CPUs is data.
Cost: the schema block and generator (small), filling 22 YAML entries with sources (a day of
reading), moving 21 handlers off raw access (section 3) one at a time.
Risks: a wrong YAML entry is wrong for every user at once - offset by the ND-500 check (4.3) and by
ND-100 probes; NDInsight becomes a build input of ndmonlib (it already is, through the import).

**Option B - Hand-written layout tables in ndmonlib C, no YAML block.**
What it means: the same helpers and tables, but `mon_layouts.c` written by hand from the manual.
Cost: lower at the start (no schema work); the knowledge stays in C.
Risks: two sources of truth (YAML and C) drift; this goes against the owner's decision of
2026-11-30, and the ND-500 check has nothing independent to compare with.

**Option C - A separate ND-100 front-end file per call ("ND-100 shims"), handlers unchanged.**
What it means: for each call an ND-100 function reads the registers, builds a fake ND-500 CALLG
list in a scratch area, calls the ND-500 handler, and copies the result back to registers.
Cost: fastest to a first running MON 2B in nd100x.
Risks: this is the "stand-in" the global rules forbid: the ND-500 form is imitated, 16-bit values go
through 32-bit slots, and a handler bug in the ND-500 form is hidden behind the shim. Not offered as
a real choice for the long run; listed so it is clear why not.

**Option D - Split ndmonlib into a CPU-free "service" layer and two thin per-CPU handler sets.**
What it means: the work of each call (open a file, write bytes to a device) moves into service
functions with C arguments; `mon_<n>B_*.c` becomes two small files per call, one ND-500 and one
ND-100, that only fetch parameters and call the service.
Cost: the largest change - 234 files become about 470; every handler is touched.
Risks: much churn in a library three programs use; per-CPU files drift. Its one gain over A is that
a call whose ND-100 meaning is really different (327B: "only function 1 on ND-100") can have its own
code; A covers that with a check of `ctx->ops->kind` inside the one handler.

Recommendation: **Option A.** It is the owner's decision for the YAML, it keeps one handler per
call as decided on 2026-10-12, it turns every ND-500 assumption of section 2 into a row of data
that can be checked, and it can be built in small steps that do not change what nd500x does.

---

## 5. Steps

Done 2026-11-30 (the quick ND-100 test the owner asked for before any large change):

- U1 measured with the first ND-100 lane-2 runner (`tools/image/lane2-nd100.sh`, probe
  `tools/image/nd100-probes/MONP1.MAC`; `docs/measurements/moncalls-nd100-first-2026-11-30.md`).
- `calling:` blocks for 2B, 22B and 162B in NDInsight (6a24a142) and ndmonlib's copy; the schema
  takes the block as optional.
- ndmonlib dd66d52: `mon_calling.h`, the generator `tools/gen_mon_calling.py`, the generated
  `mon_calling_gen.h` / `mon_calling_gen.c`, 2B, 22B and 162B split into entry and work, a fake
  ND-100 in `test/unit/test_calling.c`. ND-500 answers unchanged (section 6 of the measurement).

Next, each small and with its tests before and after:

1. **The ND-500 error codes for the M10 cases** (ndmonlib `docs/BUGS.md` M10): a lane-2 PLANC-500
   probe with ON ROUTINEERROR for 2B, 22B, 162B to devices 777B and 100B. Then the work part is
   fixed once for both CPUs, or the difference is a property of the CPU and goes in the return.
2. **The `calling:` blocks of the 22 calls real programs use** (section 1.4), the manual's MAC
   example first, then one MONP-style ND-100 probe per block. The ND-500 part checked against the
   handler, differences into ndmonlib `docs/BUGS.md`.
3. **Move the handlers one call per commit** (section 4.2, "How the other handlers move over"),
   1B, 3B, 32B, 43B, 50B, 66B, 214B, 221B, 70B first (section 3).
4. **M6 in nd100x**: its MON instruction (console mode only) fills `MonNd100` and calls
   `mon_nd100_dispatch`; under SINTRAN the MON instruction still traps to level 14 (U10).

---

## 6. Risks and unknowns

| # | What is not known | How to settle it |
|---|---|---|
| U1 | **Settled 2026-11-30**: success skips, an error returns to P+1 with the code in A (2B, 22B); 143B and 162B never skip (1.3). | Measured: `docs/measurements/moncalls-nd100-first-2026-11-30.md`, probe MONP1 under SINTRAN III with `tools/image/lane2-nd100.sh`. |
| U2 | Registers for the 13 calls marked "-" in 1.4. | Read the manual MAC examples (D1); then one ND-100 probe per call. |
| U3 | Calls above 377B on the ND-100 (8-bit MON field). | **Carve:** how `ENT14` / `MGOTA` handles numbers above 377B, or the manual's ND-100 notes for 400B+ calls. Not needed for the 22. |
| U4 | Whether any ND-100 call takes a parameter list in a register for one language and registers for another (4.4). | Read the MON-CALL-LIB (ND-100) routines for 56B/57B and 104B; **carve** of `GETP0` (in commoncode, not in the NPL files read here). |
| U5 | String byte order and alignment on the ND-100 (1.5): left byte first, start on a word. | ND-100 probe with an odd-length text to 32B and 162B. |
| U6 | 32-bit values on the ND-100 (register pair or double word at an address) per call. | Manual MAC examples of 117B, 120B, 144B; then probes. |
| U7 | 162B's count on the ND-100 is a third list entry the ND-500 does not have; other calls may differ in length the same way. | The `calling:` blocks make each difference visible; one probe for 162B. |
| U8 | Results in registers other than A (313B X; GDEVTY T and D) are from NPL source of another revision. | Carve the L07 worker for 313B (MCTAB slot) or an ND-100 probe. |
| U9 | Page faults while a handler reads the caller's memory: under the console mode no swapper exists. | Design point for M6: stop the call by name on a missing page. No measurement. |
| U10 | Under real SINTRAN the MON instruction must still trap to level 14; ndmonlib is only for the console mode with no SINTRAN. | Design point for M6 (nd100x chooses by mode). |
| U11 | `MON 0` and the console mode: what "back to SINTRAN" means with no SINTRAN. | As nd500x `--monitor`: stop the run. |
| R1 | A wrong `calling:` row breaks a call on every user at once. | ND-500 check (4.3) plus ND-100 probes; a row is used only with a `source`. |
| R2 | Moving 21 handlers changes ND-500 behaviour by accident. | One handler per commit, all three test sets before and after (section 5). |

Measurements need lane 2 for U1, U2, U5, U6, U7 (and U8 as an alternative to a carve). A carve or a
library read is needed for U3, U4 and U8.
