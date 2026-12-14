/*
 * snx.c - the .snx subsystem (see snx.h): a WebAssembly module on libwasmvm, its monitor calls
 * carried out by ndmonlib's ND-500 path.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The engine runs on the program's thread in slices of SX_SNX_SLICE instructions. The door's
 * host function only notes its arguments and PARKS the engine (wasmvm_host_resume); the program's
 * thread then hands the call to the kernel thread (sx_kernel_call), which builds an ND-500
 * MonContext whose memory callbacks read the module's memory at base + address, big-endian,
 * and calls mon_dispatch - the same entry the nd500x glue (nd500_mon_glue.c) uses for a :DOM.
 * The module's memory is not touched by the engine while it is parked, so the kernel thread may
 * read and write it.
 *
 * The run library steps around the calls (the program noted as loaded, the ESCAPE poll, the
 * input waits) follow nd500x's nd500_run.c, step for step, with the ndmonlib calls it makes.
 */
#include "snx.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#include "mon.h"
#include "mon_calling.h"
#include "mon_file_table.h"
#include "mon_session.h"
#include "mon_wait.h"
#include "program.h"
#include "sx_host.h"
#include "wasmvm/wasmvm_engine.h"
#include "wasmvm/wasmvm_module.h"
#include "wasmvm/wasmvm_snx.h"

/* What the door's host function noted for the program's thread (base, record), and what the
 * kernel thread read from the call record (snx-format.md B.3: 32-bit big-endian words, 0 header
 * size, 1 call number, 2 W1, 3 flags; the ND-500 CALL block at record + header size). */
typedef struct
{
    uint32_t number;
    uint32_t base;
    uint32_t record; /* program address of the call record */
    uint32_t block;  /* program address of the CALL block: record + header size */
} SnxDoorCall;

/* The call record's header size this sintranx knows (snx-format.md B.3); larger means newer
 * fields follow, which are skipped. */
#define SNX_RECORD_HEADER 16u

/* How one call through the door went (kernel thread -> program thread). */
typedef enum
{
    SNX_CALL_DONE = 0,   /* result holds the door's answer */
    SNX_CALL_ENDED,      /* the program's own end (MON 0B, or a call that ends it as 0B does) */
    SNX_CALL_STOP,       /* stopped by name; text says why */
    SNX_CALL_WAIT_INPUT, /* the call waits for typed input on wait_device; make it again after */
    SNX_CALL_WAIT_OWN    /* the call waits for something of its own (mon_wait.h); again after */
} SnxCallEnd;

/* One run of a .snx program. */
typedef struct
{
    SxProgram *program;
    WasmvmModule module;
    bool module_decoded;
    WasmvmInstance *inst;
    SnxDoorCall door;   /* the call the engine is parked on */
    WasmvmHostFunc door_fn; /* the door as the instance imports it: the engine keeps a pointer
                           * to it, so it lives as long as the instance */
    uint8_t *mem;       /* the module's memory while a call is carried out */
    uint64_t mem_size;
    uint32_t base;
    int outside;        /* a callback was given an address outside memory */
    uint32_t outside_at; /* the first such program address */
    MonWaitState wait;  /* a call's own wait (ndmonlib mon_wait.h) */
    MonInputWait input; /* a typed-input wait */
    uint32_t wait_device;
    MonTypedLine line;  /* a device-0 read: the typed line so far (mon_feed_typed_line) */
    int got;            /* what the wait before the feed step gave */
    int32_t result;     /* SNX_CALL_DONE: the door's answer */
    uint32_t w1;        /* the call's W1: from the record before, written back after */
    int k;              /* the call's K flag, written back as bit 0 of the flags word */
    SnxCallEnd end;
    char text[512];     /* SNX_CALL_STOP: why */
} SnxRun;

/* ---- Memory of the module, as ndmonlib's ND-500 callbacks see it ---------------------------
 * `cpu` is the SnxRun. A program address is relative to base. An access outside memory reads 0
 * and writes nothing, and marks the run: the call is then stopped by name (door answer -2),
 * never answered. */

static uint8_t *at(SnxRun *r, uint32_t addr, uint32_t n)
{
    const uint64_t a = (uint64_t)r->base + addr;
    if (a + n > r->mem_size || r->mem == NULL)
    {
        if (!r->outside)
        {
            r->outside = 1;
            r->outside_at = addr;
        }
        return NULL;
    }
    return r->mem + a;
}

static uint32_t snx_read_word(void *cpu, uint32_t addr)
{
    const uint8_t *p = at(cpu, addr, 4);
    return (p == NULL) ? 0u
                       : ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) |
                             (uint32_t)p[3];
}

static void snx_write_word(void *cpu, uint32_t addr, uint32_t val)
{
    uint8_t *p = at(cpu, addr, 4);
    if (p != NULL)
    {
        p[0] = (uint8_t)(val >> 24);
        p[1] = (uint8_t)(val >> 16);
        p[2] = (uint8_t)(val >> 8);
        p[3] = (uint8_t)val;
    }
}

static uint16_t snx_read_halfword(void *cpu, uint32_t addr)
{
    const uint8_t *p = at(cpu, addr, 2);
    return (p == NULL) ? 0u : (uint16_t)(((uint32_t)p[0] << 8) | (uint32_t)p[1]);
}

static void snx_write_halfword(void *cpu, uint32_t addr, uint16_t val)
{
    uint8_t *p = at(cpu, addr, 2);
    if (p != NULL)
    {
        p[0] = (uint8_t)(val >> 8);
        p[1] = (uint8_t)val;
    }
}

static uint8_t snx_read_byte(void *cpu, uint32_t addr)
{
    const uint8_t *p = at(cpu, addr, 1);
    return (p == NULL) ? 0u : *p;
}

static void snx_write_byte(void *cpu, uint32_t addr, uint8_t val)
{
    uint8_t *p = at(cpu, addr, 1);
    if (p != NULL)
    {
        *p = val;
    }
}

/* K and W1 live in the call record (snx-format.md B.3): W1 is read from word 2 before the call
 * and the final W1 is written there after it; K goes to bit 0 of word 3. In between they are
 * kept in the run. */
static void snx_set_k_flag(void *cpu, int value)
{
    SnxRun *r = cpu;
    r->k = (value != 0) ? 1 : 0;
}

static void snx_set_error_code(void *cpu, int32_t code)
{
    SnxRun *r = cpu;
    r->w1 = (uint32_t)code;
}

static void snx_set_i1(void *cpu, uint32_t value)
{
    SnxRun *r = cpu;
    r->w1 = value;
}

static uint32_t snx_get_i1(void *cpu)
{
    const SnxRun *r = cpu;
    return r->w1;
}

/* ---- The window call's view of the module's memory (MON 175B) ---------------------------
 * run/mon175.c gets the call's MonContext (the door's, above) and reads and writes the request
 * block through these. Unlike the callbacks above, an address outside memory does not mark the
 * run: the window call answers it with BAD-ADDRESS (window-call-design.md section 17), the
 * program goes on. Addresses are byte addresses relative to base, as for every other call. */

static uint8_t *window_at(const MonContext *ctx, uint32_t address, size_t length)
{
    const SnxRun *r = ctx->cpu;
    const uint64_t a = (uint64_t)r->base + address;
    if (r->mem == NULL || a + length > r->mem_size)
    {
        return NULL;
    }
    return r->mem + a;
}

static bool snx_window_read(void *context, uint32_t address, size_t length, uint8_t *to)
{
    const uint8_t *p = window_at(context, address, length);
    if (p == NULL)
    {
        return false;
    }
    if (length > 0)
    {
        memcpy(to, p, length);
    }
    return true;
}

static bool snx_window_write(void *context, uint32_t address, size_t length, const uint8_t *from)
{
    uint8_t *p = window_at(context, address, length);
    if (p == NULL)
    {
        return false;
    }
    if (length > 0)
    {
        memcpy(p, from, length);
    }
    return true;
}

/* SxSubsystem.window_memory: call is the MonContext of the monitor call (mon175.c nd500_entry). */
static SxWinMemory snx_window_memory(void *call)
{
    const SxWinMemory mem = {call, snx_window_read, snx_window_write};
    return mem;
}

/* ---- Steps on the kernel thread -------------------------------------------------------- */

/* Before the first instruction (nd500_run.c run_mon_begin): arguments, the program record, the
 * terminal, reads waited outside, the scratch file. */
static int step_begin(void *arg)
{
    SnxRun *r = arg;
    SxProgram *p = r->program;
    if (p->mon != NULL && p->mon->ended)
    {
        /* The session ended before the program began: refused by name, nothing opened (the
         * same case as nd100.c load_call). On the kernel thread, as the session's end. */
        return 1;
    }
    MonSession *before = mon_session_serve(p->mon);
    mon_set_command_buffer(p->args);
    mon_program_load(MON_CPU_ND500, p->name, 0);
    if (p->mon->console != NULL)
    {
        mon_file_table_set_console(p->mon->console);
    }
    mon_session()->reads_wait_outside = true;
    (void)mon_ensure_scratch_file();
    (void)mon_session_serve(before);
    return 0;
}

/* After the run (nd500_run.c run_mon_release). */
static int step_release(void *arg)
{
    SnxRun *r = arg;
    MonSession *before = mon_session_serve(r->program->mon);
    mon_session()->reads_wait_outside = false;
    (void)mon_session_serve(before);
    return 0;
}

/* Was ESCAPE pressed on the program's terminal? 1 yes. */
static int step_poll_break(void *arg)
{
    SnxRun *r = arg;
    MonSession *before = mon_session_serve(r->program->mon);
    const int brk = mon_console_poll_user_break() ? 1 : 0;
    (void)mon_session_serve(before);
    return brk;
}

/* A typed-input wait: note what to wait for. Never waits. */
static int step_wait_begin(void *arg)
{
    SnxRun *r = arg;
    MonSession *before = mon_session_serve(r->program->mon);
    mon_console_wait_begin(&r->input);
    (void)mon_session_serve(before);
    return 0;
}

/* A device-0 read after a wait (nd500_run.c run_mon_feed): take what has come of the typed
 * line; ndmonlib loads a whole line as the command buffer. When the line is not whole, note what
 * to wait for next. Answers MON_FEED_*. */
static int step_feed(void *arg)
{
    SnxRun *r = arg;
    MonSession *before = mon_session_serve(r->program->mon);
    const int f = mon_feed_typed_line(&r->line, r->got);
    if (f == MON_FEED_MORE)
    {
        mon_console_wait_begin(&r->input);
    }
    (void)mon_session_serve(before);
    return f;
}

static void stop_text(SnxRun *r, const char *fmt, ...) SX_PRINTF_FUNC(2, 3);

static void stop_text(SnxRun *r, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    r->end = SNX_CALL_STOP;
    (void)vsnprintf(r->text, sizeof r->text, fmt, ap);
    va_end(ap);
}

/* The call the engine is parked on, through ndmonlib's ND-500 entry. */
static int step_call(void *arg)
{
    SnxRun *r = arg;
    SnxDoorCall *d = &r->door;
    r->end = SNX_CALL_DONE;
    r->text[0] = '\0';
    r->result = 0;
    r->outside = 0;
    r->base = d->base;
    r->mem = wasmvm_instance_memory(r->inst, &r->mem_size);

    if ((uint64_t)d->base > r->mem_size)
    {
        stop_text(r, "the door: base %u lies outside the program's memory (door answer -2)",
                  (unsigned)d->base);
        return 0;
    }
    /* The call record: header size, call number, W1 before the call. */
    const uint32_t header = snx_read_word(r, d->record);
    d->number = snx_read_word(r, d->record + 4u);
    r->w1 = snx_read_word(r, d->record + 8u);
    r->k = 0;
    if (r->outside)
    {
        stop_text(r, "the door: the call record at %u lies outside the program's memory "
                     "(door answer -2)", (unsigned)d->record);
        return 0;
    }
    if (header < SNX_RECORD_HEADER)
    {
        stop_text(r, "the door: the call record at %u has header size %u, below %u "
                     "(door answer -2)", (unsigned)d->record, (unsigned)header,
                  (unsigned)SNX_RECORD_HEADER);
        return 0;
    }
    d->block = d->record + header;
    if (d->number >= MON_ND500_CALLS || mon_get_entry(d->number) == NULL)
    {
        stop_text(r, "MON %oB: not a monitor call SINTRAN III has (door answer -1)", (unsigned)d->number);
        return 0;
    }

    MonContext ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.session = r->program->mon;
    ctx.cpu = r;
    ctx.mon_number = d->number;
    /* No program counter: the CALL block's address names the call for the wait's retry
     * (mon_wait_enter compares number and address). */
    ctx.instruction_address = d->block;
    ctx.return_address = d->block;
    ctx.read_word = snx_read_word;
    ctx.write_word = snx_write_word;
    ctx.read_halfword = snx_read_halfword;
    ctx.write_halfword = snx_write_halfword;
    ctx.read_byte = snx_read_byte;
    ctx.write_byte = snx_write_byte;
    ctx.set_k_flag = snx_set_k_flag;
    ctx.set_error_code = snx_set_error_code;
    ctx.set_i1 = snx_set_i1;
    ctx.get_i1 = snx_get_i1;
    /* Physical memory, segments and files connected as segments have no meaning for a module:
     * NULL callbacks, so a call that needs one stops in ndmonlib by name. */

    const uint32_t count = snx_read_word(r, d->block);
    if (count > SX_SNX_OPERANDS_MAX || count > MON_MAX_ARGS)
    {
        stop_text(r, "MON %oB: %u operands in the CALL block, at most 16 (door)", (unsigned)d->number,
                  (unsigned)count);
        return 0;
    }
    ctx.arg_count = count;
    for (uint32_t i = 0; i < count; i++)
    {
        ctx.arg_addresses[i] = snx_read_word(r, d->block + 4u + 4u * i);
    }
    if (r->outside)
    {
        stop_text(r, "MON %oB: the CALL block at %u lies outside the program's memory "
                     "(door answer -2)", (unsigned)d->number, (unsigned)d->block);
        return 0;
    }

    MonSession *before = mon_session_serve(ctx.session);
    mon_wait_enter(&r->wait, &ctx);
    (void)mon_dispatch(&ctx);
    const int own_wait = mon_wait_note(&r->wait, &ctx);
    (void)mon_session_serve(before);

    if (r->outside)
    {
        stop_text(r, "MON %oB: an operand at %u lies outside the program's memory "
                     "(door answer -2)", (unsigned)d->number, (unsigned)r->outside_at);
    }
    else if (ctx.wait_requested)
    {
        if (own_wait < 0)
        {
            stop_text(r, "MON %oB: the call waits for something of its own, and nobody makes "
                         "the wait", (unsigned)d->number);
        }
        else if (own_wait > 0)
        {
            r->end = SNX_CALL_WAIT_OWN;
        }
        else
        {
            r->end = SNX_CALL_WAIT_INPUT;
            r->wait_device = ctx.wait_device;
        }
    }
    else if (ctx.halt_requested)
    {
        if (ctx.program_ended)
        {
            r->end = SNX_CALL_ENDED;
        }
        else
        {
            r->end = SNX_CALL_STOP;
            (void)snprintf(r->text, sizeof r->text, "MON %oB: %s", (unsigned)d->number,
                           (ctx.halt_reason != NULL) ? ctx.halt_reason : "stopped by ndmonlib");
        }
    }
    else if (ctx.break_requested)
    {
        const char *name = mon_get_name(d->number);
        r->end = SNX_CALL_STOP;
        (void)snprintf(r->text, sizeof r->text,
                       "MON %oB (%s): known, but not built in ndmonlib (door answer -3)",
                       (unsigned)d->number, (name != NULL) ? name : "?");
    }
    else if (ctx.error_flag && ctx.error_code <= 0)
    {
        stop_text(r, "MON %oB: K set with error code %d, which the door cannot carry",
                  (unsigned)d->number, (int)ctx.error_code);
    }
    else
    {
        /* Done: the final W1 and the flags go back into the record (B.3). With K the answer and
         * W1 are the error code. */
        if (ctx.error_flag)
        {
            r->result = ctx.error_code;
            r->w1 = (uint32_t)ctx.error_code;
            r->k = 1;
        }
        snx_write_word(r, d->record + 8u, r->w1);
        snx_write_word(r, d->record + 12u, (r->k != 0) ? 1u : 0u);
        if (r->outside)
        {
            stop_text(r, "MON %oB: the call record at %u lies outside the program's memory "
                         "(door answer -2)", (unsigned)d->number, (unsigned)d->record);
        }
    }
    r->mem = NULL;
    return 0;
}

/* ---- The door ------------------------------------------------------------------------- */

static int door_mon_call(void *user, WasmvmInstance *inst, const uint64_t *args, uint64_t *results)
{
    SnxRun *r = user;
    (void)inst;
    (void)results;
    r->door.base = (uint32_t)args[0];
    r->door.record = (uint32_t)args[1];
    r->door.number = 0;
    r->door.block = 0;
    return WASMVM_HOST_PARK;
}

static const uint8_t DOOR_PARAMS[2] = {WASMVM_I32, WASMVM_I32};
static const uint8_t DOOR_RESULTS[1] = {WASMVM_I32};

/* ---- The run, on the program's thread ------------------------------------------------- */

static int kernel(SnxRun *r, int (*fn)(void *), char *msg, size_t msgn)
{
    int res = -1;
    if (sx_kernel_call(r->program->kernel, fn, r, &res) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        return -1;
    }
    return res;
}

static bool stop_asked(const SxProgram *p)
{
    return __atomic_load_n(&p->stop, __ATOMIC_ACQUIRE) != 0;
}

/* Decode, validate, instantiate. 0, or -1 with msg. */
static int load(SnxRun *r, char *msg, size_t msgn)
{
    size_t size = 0;
    uint8_t *bytes = SDL_LoadFile(r->program->path, &size);
    if (bytes == NULL)
    {
        /* the file name only, never SDL_GetError: it names the host path (SDL_iostream.c; BUGS S76) */
        (void)snprintf(msg, msgn, "%s: the file could not be read", r->program->name);
        return -1;
    }
    WasmvmError err;
    memset(&err, 0, sizeof err);
    int rc = wasmvm_module_decode(bytes, size, &r->module, &err);
    /* The module keeps spans into the bytes: they stay until the run's end (run_snx frees). */
    r->module_decoded = true;
    r->program->instance = bytes;
    if (rc == WASMVM_OK)
    {
        rc = wasmvm_module_validate(&r->module, &err);
    }
    if (rc != WASMVM_OK)
    {
        (void)snprintf(msg, msgn, "%s: not a valid WebAssembly module: %s at byte %zu",
                       r->program->name, wasmvm_result_text(rc), err.offset);
        return -1;
    }
    /* snx-format.md B.2: the version section is required; B.3, B.4: the door and the entry. */
    WasmvmSnxInfo info;
    rc = wasmvm_snx_info(&r->module, &info);
    if (rc != WASMVM_OK)
    {
        (void)snprintf(msg, msgn, "%s: not a .snx program: %s", r->program->name,
                       wasmvm_snx_result_text(rc));
        return -1;
    }
    WasmvmSnxEntry entry;
    if (wasmvm_snx_check_entry(&r->module, &entry) != WASMVM_OK || !entry.has_start ||
        !entry.has_memory || entry.other_import_count != 0 || entry.mon_call_wrong_type)
    {
        (void)snprintf(msg, msgn,
                       "%s: not a .snx program: it must import only snx.mon_call "
                       "(i32, i32) -> i32 and export _start () -> () and \"memory\"",
                       r->program->name);
        return -1;
    }
    r->door_fn = (WasmvmHostFunc){.module = "snx",
                               .field = "mon_call",
                               .params = DOOR_PARAMS,
                               .param_count = 2,
                               .results = DOOR_RESULTS,
                               .result_count = 1,
                               .fn = door_mon_call,
                               .user = r};
    WasmvmHostTable host;
    memset(&host, 0, sizeof host);
    host.funcs = &r->door_fn;
    host.func_count = 1;
    WasmvmConfig cfg;
    wasmvm_config_default(&cfg);
    cfg.max_memory_pages = SX_SNX_MEMORY_DEFAULT / 65536u;
    rc = wasmvm_instance_new(&r->module, &host, &cfg, &r->inst, &err);
    if (rc != WASMVM_OK)
    {
        (void)snprintf(msg, msgn, "%s: not started: %s%s", r->program->name,
                       wasmvm_result_text(rc),
                       (rc == WASMVM_ERR_IMPORT) ? " (a .snx module imports only snx.mon_call)" : "");
        return -1;
    }
    uint32_t mem_index = 0;
    if (wasmvm_instance_find_export(r->inst, "memory", 6, WASMVM_KIND_MEMORY, &mem_index) != WASMVM_OK)
    {
        (void)snprintf(msg, msgn, "%s: exports no memory named \"memory\"", r->program->name);
        return -1;
    }
    return 0;
}

/* A typed-input wait on the program's thread (nd500_run.c run_wait_input, device not 0).
 * 1 make the call again, 0 no input can come, -1 stopped. */
static int wait_input(SnxRun *r, char *msg, size_t msgn)
{
    if (kernel(r, step_wait_begin, msg, msgn) < 0)
    {
        return -1;
    }
    if (r->wait_device != 0)
    {
        const int got = mon_console_wait_block(&r->input);
        if (stop_asked(r->program))
        {
            return -1;
        }
        return got ? 1 : 0;
    }
    /* Device 0, the command buffer, used up: the next typed line becomes the command buffer and
     * the read is made again, as for a :DOM (nd500_run.c run_wait_input; ndmonlib
     * mon_feed_typed_line, echo and ESCAPE included). */
    memset(&r->line, 0, sizeof r->line);
    for (;;)
    {
        r->got = mon_console_wait_block(&r->input);
        if (stop_asked(r->program))
        {
            return -1;
        }
        const int f = kernel(r, step_feed, msg, msgn);
        if (f == MON_FEED_LINE)
        {
            return 1;
        }
        if (f == MON_FEED_ENDED)
        {
            return 0;
        }
        if (f != MON_FEED_MORE)
        {
            return -1; /* ESCAPE: aborted, msg left empty */
        }
    }
}

/* Run until DONE, a trap or a stop, carrying out each door call. */
static SxProgramEnd drive(SnxRun *r, char *msg, size_t msgn)
{
    for (;;)
    {
        const int st = wasmvm_run(r->inst, SX_SNX_SLICE);
        if (st == WASMVM_RUN_DONE || st == WASMVM_RUN_IDLE)
        {
            return SX_END_ENDED;
        }
        if (st == WASMVM_RUN_TRAP)
        {
            (void)snprintf(msg, msgn, "the program trapped: %s",
                           wasmvm_trap_text(wasmvm_trap_code(r->inst)));
            return SX_END_FAULT;
        }
        if (stop_asked(r->program))
        {
            (void)snprintf(msg, msgn, "aborted");
            return SX_END_ABORTED;
        }
        if (st == WASMVM_RUN_BUDGET)
        {
            const int brk = kernel(r, step_poll_break, msg, msgn);
            if (brk != 0)
            {
                if (brk > 0)
                {
                    (void)snprintf(msg, msgn, "aborted");
                }
                return SX_END_ABORTED;
            }
            continue;
        }
        /* WASMVM_RUN_PARKED: the door. */
        for (;;)
        {
            if (r->program->room != NULL)
            {
                r->program->room(r->program->room_ctx, &r->program->stop);
            }
            if (kernel(r, step_call, msg, msgn) < 0)
            {
                return SX_END_ABORTED;
            }
            if (r->end == SNX_CALL_WAIT_OWN)
            {
                const MonWaitResult w = mon_wait_make(&r->wait);
                if (stop_asked(r->program) || (w != MON_WAIT_WOKEN && w != MON_WAIT_TIMEOUT))
                {
                    (void)snprintf(msg, msgn, "aborted");
                    return SX_END_ABORTED;
                }
                continue;
            }
            if (r->end == SNX_CALL_WAIT_INPUT)
            {
                const int w = wait_input(r, msg, msgn);
                if (w > 0)
                {
                    continue;
                }
                if (w == 0)
                {
                    (void)snprintf(msg, msgn, "the program waits for input and none can come");
                    return SX_END_MON_STOP;
                }
                if (msg[0] == '\0')
                {
                    (void)snprintf(msg, msgn, "aborted");
                    return SX_END_ABORTED;
                }
                return SX_END_MON_STOP;
            }
            break;
        }
        if (r->end == SNX_CALL_ENDED)
        {
            return SX_END_ENDED;
        }
        if (r->end == SNX_CALL_STOP)
        {
            (void)snprintf(msg, msgn, "%s", r->text);
            wasmvm_host_trap(r->inst);
            return SX_END_MON_STOP;
        }
        const uint64_t res = (uint32_t)r->result;
        if (wasmvm_host_resume(r->inst, &res, 1) != WASMVM_OK)
        {
            (void)snprintf(msg, msgn, "the engine did not take the door's answer");
            return SX_END_FAULT;
        }
    }
}

/* _start came back: the program ends as MON 0B ends it (ndmonlib closes its files). */
static int step_leave(void *arg)
{
    SnxRun *r = arg;
    r->door.number = 0;
    r->door.base = 0;
    r->door.record = 0;
    r->door.block = 0;
    /* MON 0B takes no operands; a block of count 0 at address 0 needs 4 bytes of memory. */
    MonContext ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.session = r->program->mon;
    ctx.cpu = r;
    ctx.mon_number = 0;
    ctx.set_k_flag = snx_set_k_flag;
    ctx.set_error_code = snx_set_error_code;
    ctx.set_i1 = snx_set_i1;
    ctx.get_i1 = snx_get_i1;
    MonSession *before = mon_session_serve(ctx.session);
    (void)mon_dispatch(&ctx);
    (void)mon_session_serve(before);
    return 0;
}

static SxProgramEnd run_snx(void *state, SxProgram *p, char *msg, size_t msgn)
{
    (void)state;
    SnxRun *r = SDL_calloc(1, sizeof *r);
    if (r == NULL)
    {
        (void)snprintf(msg, msgn, "no memory for a .snx program");
        return SX_END_NOT_LOADED;
    }
    r->program = p;
    r->wait.makes_waits = 1;
    r->wait.stop = &p->stop;
    msg[0] = '\0';
    SxProgramEnd end = SX_END_NOT_LOADED;
    int begun = -1;
    if (load(r, msg, msgn) == 0 && (begun = kernel(r, step_begin, msg, msgn)) == 0)
    {
        /* wasmvm_instance_new prepared the module's start function, if it has one, as the first
         * call; it runs before _start (spec 4.5.4). */
        end = drive(r, msg, msgn);
        if (end == SX_END_ENDED && r->end != SNX_CALL_ENDED)
        {
            const int64_t start = wasmvm_instance_find_func(r->inst, "_start");
            if (start < 0)
            {
                (void)snprintf(msg, msgn, "%s: exports no function _start", p->name);
                end = SX_END_NOT_LOADED;
            }
            else if (wasmvm_call(r->inst, (uint32_t)start, NULL, 0) != WASMVM_OK)
            {
                (void)snprintf(msg, msgn, "%s: _start is not a function () -> ()", p->name);
                end = SX_END_NOT_LOADED;
            }
            else
            {
                end = drive(r, msg, msgn);
                if (end == SX_END_ENDED && r->end != SNX_CALL_ENDED)
                {
                    (void)kernel(r, step_leave, msg, msgn);
                }
            }
        }
        (void)kernel(r, step_release, msg, msgn);
    }
    else if (begun == 1)
    {
        (void)snprintf(msg, msgn, "%s: session ended", p->name);
    }
    wasmvm_instance_free(r->inst);
    if (r->module_decoded)
    {
        wasmvm_module_free(&r->module);
    }
    SDL_free(p->instance);
    p->instance = NULL;
    SDL_free(r);
    return end;
}

static SxClaim snx_claims(void *state, const char *path)
{
    (void)state;
    const char *dot = strrchr(path, '.');
    return (dot != NULL && strcasecmp(dot, ".snx") == 0) ? SX_CLAIM_TYPE : SX_CLAIM_NO;
}

static void *snx_bring_up(SxKernel *k, char *why, size_t whyn)
{
    static int up; /* each run makes its own instance: there is no state */
    (void)k;
    (void)why;
    (void)whyn;
    return &up;
}

static void snx_take_down(void *state)
{
    (void)state;
}

/* SxSubsystem.stop: the window call's wait, and ndmonlib's waits for time (104B, 267B: mon_wait_time
 * ends early only when woken; mon_wait.h, sintranx PLAN D8). sx_program_stop has set the stop flag. */
static void stop_run(SxProgram *p)
{
    sx_program_wake_window(p);
    mon_wait_wake();
}

static const SxSubsystem SUBSYSTEM = {.name = ".snx",
                                      .engine = "libwasmvm",
                                      .machine = SX_MACHINE_SNX,
                                      .places = SX_SNX_PLACES,
                                      .claims = snx_claims,
                                      .bring_up = snx_bring_up,
                                      .take_down = snx_take_down,
                                      .run = run_snx,
                                      .stop = stop_run,
                                      .window_memory = snx_window_memory};

const SxSubsystem *sx_snx_subsystem(void)
{
    return &SUBSYSTEM;
}
