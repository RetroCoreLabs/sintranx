/*
 * nd500_domain.c - the ND-500 domain an ND-100 program places and runs through 60B (see nd500_domain.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Threads: place, run and poll are called by ndmonlib's 60B on the kernel thread. The domain runs on a
 * thread of its own (nd500_run_execute); its monitor calls and the run library's own ndmonlib steps are
 * handed to the kernel thread (sx_kernel_call), as for an ND-500 program started by name (nd500.c).
 *
 * The register block place gives (lane 2, the ND-500 lane, nd-lang docs/measurements/
 * nd500-registers-2026-12-23.md section 15: the 10B after 56B of ND FORTRAN-500-K02 and of ND COBOL):
 * P and THA as the domain's header has them, OTE1 and OTE2 from its trap enable word, TEMM1 FFFFFA00 and
 * TEMM2 1F, PS 4C48xxxx, every other register 0. nd500x's staging writes all of these into the staged
 * header (ndlib_dom.c ndlib_staged_load_old for a DESCRIPTION-FILE entry; a :DOM has them in its own
 * header), so they are read from there.
 */
#include "nd500_domain.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL3/SDL.h>

#include "mon_path.h"
#include "mon_session.h"
#include "mon_wait.h"
#include "nd500_dom.h"
#include "nd500_run.h"
#include "nd500.h"

/* Byte offsets in a staged domain's header (nd500x src/ndlib/ndlib_dom.c OFF_STADDR, OFF_THA and the
 * words ndlib_staged_load_old writes; all big-endian). */
#define HDR_STADDR 0xD8u
#define HDR_THA    0xE0u
#define HDR_OTE2   0xECu
#define HDR_OTE1   0xF0u
#define HDR_TEMM2  0xFCu
#define HDR_TEMM1  0x100u

/* Register numbers in the block (mon_nd500_domain.h). */
enum
{
    REG_P = 0,
    REG_PS = 18,
    REG_THA = 22,
    REG_OTE1 = 29,
    REG_OTE2 = 30,
    REG_TEMM1 = 35,
    REG_TEMM2 = 36
};

/* PS, measured on lane 2 (the ND-500 lane, section 15): 4C48000A at the first domain placed after
 * SINTRAN started; the low half goes up by 3 for each domain placed. A place that failed leaves it
 * as it was (the ND-500 lane, 2026-12-23, ~/n500-lane ps1-11, ps2-19, ps3-15; it was +1 here before).
 * The +3 counts each place, run or not (the ND-500 lane, 2026-12-23, ~/n500-lane ps4-0 and ps4-22: two
 * PLACE-DOMAIN (ADA-COMMON)ADA with no run, then ND ADA, gave 4C480010 at Ada's 12B). It belongs to the
 * machine, not to a session, so it is kept here for as long as sintranx runs. */
#define PS_HIGH        0x4C480000u
#define PS_FIRST       0x0Au
#define PS_STEP_PLACED 3u
#define PS_STEP_FAILED 0u

typedef struct
{
    struct MonSession *session; /* NULL: the slot is free */
    SxKernel *kernel;
    Nd500Machine machine;
    Nd500Cpu cpu;
    Nd500StagedDom *staged;
    MonDomainInfo info;
    Nd500Placed placed;
    Nd500MonGlue glue;
    Nd500RunResult result;
    volatile int stop;
    SDL_Thread *thread;
    SDL_AtomicInt done; /* 1: the run on the thread has ended */
    char name[80];
    uint32_t given[MON_ND500_REGS]; /* the block place gave */
} Domain;

/* One domain at a time per session, as many sessions as the ND-500 has machines. */
static Domain *s_domains[SX_ND500_MACHINES];
static SxKernel *s_kernel;
static uint32_t s_ps_low = PS_FIRST;

void sx_nd500_domain_set_kernel(SxKernel *k)
{
    s_kernel = k;
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static Domain *domain_of(const struct MonSession *s)
{
    for (int i = 0; i < SX_ND500_MACHINES; i++)
    {
        if (s_domains[i] != NULL && s_domains[i]->session == s)
        {
            return s_domains[i];
        }
    }
    return NULL;
}

/* Gives back the domain's machine and slot. Its run must have ended (or never started). */
static void domain_free(Domain *d)
{
    if (d->thread != NULL)
    {
        SDL_WaitThread(d->thread, NULL);
        d->thread = NULL;
    }
    if (d->placed.domain >= 0 && d->placed.mmu_backup != NULL)
    {
        Nd500RunRequest req;
        memset(&req, 0, sizeof req);
        req.machine = &d->machine;
        req.cpu = &d->cpu;
        req.session = d->session;
        nd500_run_release(&req, &d->placed);
    }
    nd500_run_machine_stop(&d->machine, &d->cpu);
    ndlib_staged_free(d->staged);
    for (int i = 0; i < SX_ND500_MACHINES; i++)
    {
        if (s_domains[i] == d)
        {
            s_domains[i] = NULL;
        }
    }
    SDL_free(d);
}

/* The host path of a file named "<name>:<TYPE>" in a standard domain's record. 0, or -1 with why set. */
static int std_file(const char *file, const char *type, char *out, size_t n, char *why, size_t whyn)
{
    char base[256];
    const char *colon = strrchr(file, ':');
    const size_t len = (colon != NULL) ? (size_t)(colon - file) : strlen(file);
    if (len >= sizeof base || colon == NULL || SDL_strcasecmp(colon + 1, type) != 0)
    {
        (void)snprintf(why, whyn, "%s: not a :%s file name", file, type);
        return -1;
    }
    memcpy(base, file, len);
    base[len] = '\0';
    if (mon_translate_path(base, type, out, n) != 0 || !file_exists(out))
    {
        (void)snprintf(why, whyn, "%s: no such file", file); /* the SINTRAN name only (BUGS S76) */
        return -1;
    }
    return 0;
}

/* A standard domain (60B 127B or 161B), as its record names it: one :DOM file (dom), or one :PSEG and
 * :DSEG pair at segment P >> 27 (nd500x ndlib_staged_load_pair; lane 2: Ada, COBOL, FORTRAN, PLANC,
 * nd-lang nd500-registers-2026-12-23.md sections 16, 19, 20). 0 staged; -1 not, why says why. */
static int stage_standard(Domain *d, struct MonSession *s, const char *name,
                          const MonNd500StandardDomain *std, char *why, size_t whyn)
{
    char path[1024];
    if (std->dom != NULL)
    {
        if (std_file(std->dom, "DOM", path, sizeof path, why, whyn) != 0 ||
            nd500_run_stage_dom_as(d->staged, path, s->user, &d->info, why, whyn) != 1)
        {
            return -1;
        }
        /* Lane 2 started PLANC-500 G00 with the record's P and THA, which are its file's. A record
         * that differs from its file is not measured: which one SINTRAN takes is not known. */
        const uint8_t *h = ndlib_staged_header(d->staged)->raw;
        if (be32(&h[HDR_STADDR]) != std->p || be32(&h[HDR_THA]) != std->tha)
        {
            (void)snprintf(
                why, whyn,
                "%s: the standard domain's P %08X and THA %08X are not its file's (%08X, "
                "%08X); which one SINTRAN takes is not measured",
                std->dom, std->p, std->tha, be32(&h[HDR_STADDR]), be32(&h[HDR_THA]));
            return -1;
        }
    }
    else
    {
        char dpath[1024];
        char err[512] = "";
        if (std->pseg == NULL || std->dseg == NULL)
        {
            (void)snprintf(why, whyn, "%s: the standard domain names no file", name);
            return -1;
        }
        if (std_file(std->pseg, "PSEG", path, sizeof path, why, whyn) != 0 ||
            std_file(std->dseg, "DSEG", dpath, sizeof dpath, why, whyn) != 0)
        {
            return -1;
        }
        if (ndlib_staged_load_pair(d->staged, std->name, path, dpath, std->p, std->tha, err,
                                   sizeof err) != 0)
        {
            (void)snprintf(why, whyn, "%s", err);
            return -1;
        }
    }
    if (ndlib_staged_segment_count(d->staged) != 1)
    {
        (void)snprintf(why, whyn, "%s has %d segments; only standard domains of one were measured",
                       name, ndlib_staged_segment_count(d->staged));
        return -1;
    }
    /* A standard domain staged from its :DOM keeps what nd500_run_stage_dom_as gave it: new format
     * (old_format 0), the :DOM's own directory as owner. Writing "old format, owner = the logged-in
     * user" over it made ndmonlib count the domain through (owner)DESCRIPTION-FILE:DESC, and when that
     * file was not there every later 215B walk entry stopped (MON lane high, test 93 on m16,
     * ~/mh-keep *-20261225-21*). The :PSEG/:DSEG pair keeps the old reading: which format and owner
     * SINTRAN gives such a domain is not measured. */
    if (std->dom == NULL)
    {
        nd500_run_domain_info_of(d->staged, s->user, name, 1, &d->info);
    }
    return 0;
}

/* The user of a name with a directory: "(DOMAIN-USER)X" gives DOMAIN-USER, "(PACK-ONE:ADA-COMMON)X"
 * gives ADA-COMMON (the part after the pack name). Measured, lane 2 boot 199 (MON lane low, ND
 * COBOL-85-K01 typed without and with "PACK-ONE:"): both times 50B opened the description file and
 * answered file number 101B, once as "(SYSTEM)DESCRIPTION-FILE" and once as
 * "(PACK-ONE:SYSTEM)DESCRIPTION-FILE". The segment files open as "(PACK-ONE:SYSTEM)..." either
 * way: the run without the pack name opened "(PACK-ONE:SYSTEM)COBOL-85-K01:DSEG" (its 50B with
 * D 42B comes before the second run's domain look-up in the MON trace), the run with it
 * "(PACK-ONE:SYSTEM)COBOL-85-K01:PSEG". Where SINTRAN takes the pack name from is not measured.
 * Empty when the name has no directory. */
static void named_desc_owner(const char *name, char *out, size_t n)
{
    out[0] = '\0';
    const char *open = strchr(name, '(');
    const char *close = strchr(name, ')');
    if (open == NULL || close == NULL || close <= open)
    {
        return;
    }
    const char *from = open + 1;
    for (const char *c = from; c < close; c++)
    {
        if (*c == ':')
        {
            from = c + 1;
        }
    }
    (void)snprintf(out, n, "%.*s", (int)(close - from), from);
}

/* A name with a directory and no :DOM of it, "(DOMAIN-USER)FORTRAN-500-K02": the entry of that name
 * in the named directory's DESCRIPTION-FILE:DESC, staged into d->staged. Lane 2, boot 17 (nd-lang
 * docs/measurements/nd500-s125-domain-place-2026-12-25.md sections 7 and 7a): with no FORTRAN-500-K02:DOM
 * the compiler started; the ND-500 monitor first opened (DOMAIN-USER)FORTRAN-500-K02:DOM (56B, no such
 * file name), then (DOMAIN-USER)DESCRIPTION-FILE:DESC, which worked and was read before the place (the
 * names measured in boot 22 from a dump at the second open). A directory with no
 * DESCRIPTION-FILE (the carve reads a fall-back to SYSTEM's) is not measured either: it stops by
 * name (BUGS S125). 0 staged; -1 not, why says why. */
static int stage_named_desc(Domain *d, const char *name, char *why, size_t whyn)
{
    const char *close = strrchr(name, ')');
    if (close == NULL || close[1] == '\0')
    {
        (void)snprintf(why, whyn, "%s: not a domain name with a directory", name);
        return -1;
    }
    char desc[300];
    (void)snprintf(desc, sizeof desc, "%.*sDESCRIPTION-FILE", (int)(close - name + 1), name);
    char path[1024];
    if (mon_translate_path(desc, "DESC", path, sizeof path) != 0 || !file_exists(path))
    {
        (void)snprintf(why, whyn,
                       "%s: there is no %s:DOM and no %s:DESC; what SINTRAN then does (SYSTEM's "
                       "DESCRIPTION-FILE, by the carve) is not measured (BUGS S125)",
                       name, name, desc);
        return -1;
    }
    char err[512] = "";
    const int rc = ndlib_staged_load_old(d->staged, path, close + 1, err, sizeof err);
    if (rc < 0)
    {
        (void)snprintf(why, whyn, "%s", err);
        return -1;
    }
    if (rc != 0)
    {
        (void)snprintf(why, whyn, "%s is not in %s:DESC and there is no %s:DOM", name, desc, name);
        return -1;
    }
    return 0;
}

/* Stages `name` for session s into d->staged: a standard domain from its record (std); a name with a
 * directory from its :DOM, else from the named directory's DESCRIPTION-FILE (stage_named_desc); a
 * bare name from its entry in the user's own DESCRIPTION-FILE:DESC, else in SYSTEM's, or a :DOM of
 * the name (own, then SYSTEM's). 0 staged; -1 not, why says why. */
static int stage(Domain *d, struct MonSession *s, const char *name,
                 const MonNd500StandardDomain *std, char *why, size_t whyn)
{
    if (std != NULL)
    {
        return stage_standard(d, s, name, std, why, whyn);
    }
    char own[1024] = "";
    char sys[1024] = "";
    char dom[1024] = "";
    if (mon_translate_path("DESCRIPTION-FILE", "DESC", own, sizeof own) != 0)
    {
        own[0] = '\0';
    }
    if (mon_translate_path("(SYSTEM)DESCRIPTION-FILE", "DESC", sys, sizeof sys) != 0)
    {
        sys[0] = '\0';
    }
    const int have_dom =
        mon_translate_path_lookup(name, "DOM", dom, sizeof dom) == 0 && file_exists(dom);
    char err[512] = "";
    int found = 0;
    int from_dom = 0;          /* staged from a :DOM: d->info is the one the :DOM gave */
    char desc_owner[32] = "";  /* staged from a DESCRIPTION-FILE: the directory (user) it is in */
    /* A name with a directory, "(PACK-ONE:ADA-COMMON)ADA-COMPILER-A00", is a file name: ndmonlib's 10B
     * gives the domain so after 130B found a standard domain (ndmonlib 9b6d685). Its :DOM is looked
     * for first, then the entry in that directory's DESCRIPTION-FILE (stage_named_desc), not the
     * caller's DESCRIPTION-FILEs. A standard domain comes with its record (std, stage_standard). */
    const int file_form = strchr(name, '(') != NULL;
    if (file_form && !have_dom)
    {
        if (stage_named_desc(d, name, why, whyn) != 0)
        {
            return -1;
        }
        named_desc_owner(name, desc_owner, sizeof desc_owner);
        found = 1;
    }
    const char *descs[2] = {own, sys};
    for (int i = 0; i < 2 && !found && !file_form; i++)
    {
        if (descs[i][0] == '\0' || !file_exists(descs[i]) || (i == 1 && strcmp(own, sys) == 0))
        {
            continue;
        }
        const int rc = ndlib_staged_load_old(d->staged, descs[i], name, err, sizeof err);
        if (rc < 0)
        {
            (void)snprintf(why, whyn, "%s", err);
            return -1;
        }
        found = (rc == 0);
        if (found)
        {
            (void)snprintf(desc_owner, sizeof desc_owner, "%s", i == 0 ? s->user : "SYSTEM");
        }
    }
    if (found && have_dom)
    {
        /* Which one SINTRAN takes is not measured. */
        (void)snprintf(
            why, whyn,
            "%s is both an entry of a DESCRIPTION-FILE and a :DOM; which one SINTRAN places "
            "is not measured",
            name);
        return -1;
    }
    if (!found && have_dom)
    {
        if (nd500_run_stage_dom_as(d->staged, dom, s->user, &d->info, why, whyn) != 1)
        {
            return -1;
        }
        from_dom = 1;
        found = 1;
    }
    if (!found)
    {
        (void)snprintf(why, whyn, "%s is in no DESCRIPTION-FILE:DESC and there is no %s:DOM", name,
                       name);
        return -1;
    }
    if (ndlib_staged_segment_count(d->staged) != 1)
    {
        /* Only domains of one program and one data segment were measured (FORTRAN-500-K02 and
         * COBOL-85-K01 on lane 2). */
        (void)snprintf(why, whyn,
                       "%s has %d segments; only a domain of one program and one data segment was "
                       "measured",
                       name, ndlib_staged_segment_count(d->staged));
        return -1;
    }
    /* A :DOM (new format) keeps the owner and old_format 0 nd500_run_stage_dom_as gave it; an entry of
     * a DESCRIPTION-FILE is old format, owned by the directory of that DESCRIPTION-FILE (the caller's,
     * SYSTEM's, or the one the name gives), which ndmonlib counts the domain through. Before this both
     * were "old format, owner = the logged-in user" (MON lane high, test 93's 215B stop on m16). */
    if (!from_dom)
    {
        nd500_run_domain_info_of(d->staged, desc_owner, name, 1, &d->info);
    }
    return 0;
}

int sx_nd500_domain_info(const struct MonSession *s, MonDomainInfo *info)
{
    const Domain *d = domain_of(s);
    if (d == NULL || info == NULL)
    {
        return -1;
    }
    *info = d->info;
    return 0;
}

static int place_domain(void *ctx, struct MonSession *s, const char *name, uint32_t start,
                        const MonNd500StandardDomain *std, uint32_t regs[MON_ND500_REGS], char *why,
                        size_t whyn)
{
    (void)ctx;
    (void)start; /* ndmonlib compares it with P */
    if (s_kernel == NULL)
    {
        (void)snprintf(why, whyn, "the ND-500 subsystem is not started");
        return -1;
    }
    Domain *old = domain_of(s);
    if (old != NULL)
    {
        if (SDL_GetAtomicInt(&old->done) == 0 && old->thread != NULL)
        {
            (void)snprintf(why, whyn, "the domain %s of this session still runs", old->name);
            return -1;
        }
        domain_free(old);
    }
    int slot = -1;
    for (int i = 0; i < SX_ND500_MACHINES && slot < 0; i++)
    {
        if (s_domains[i] == NULL)
        {
            slot = i;
        }
    }
    if (slot < 0)
    {
        (void)snprintf(why, whyn, "every ND-500 machine is in use");
        return -1;
    }
    Domain *d = SDL_calloc(1, sizeof *d);
    if (d == NULL)
    {
        (void)snprintf(why, whyn, "no memory for an ND-500 machine");
        return -1;
    }
    d->session = s;
    d->kernel = s_kernel;
    d->placed.domain = -1;
    (void)snprintf(d->name, sizeof d->name, "%s", name);
    SDL_SetAtomicInt(&d->done, 0);
    s_domains[slot] = d;
    d->staged = ndlib_staged_new();
    nd500_run_machine_start(&d->machine, &d->cpu, &d->glue, 0);
    if (d->staged == NULL || d->machine.memory == NULL || d->cpu.mmu == NULL)
    {
        (void)snprintf(why, whyn, "no memory for an ND-500 machine");
        domain_free(d);
        s_ps_low += PS_STEP_FAILED;
        return -1;
    }
    if (stage(d, s, name, std, why, whyn) != 0)
    {
        domain_free(d);
        s_ps_low += PS_STEP_FAILED;
        return -1;
    }
    Nd500RunRequest req;
    memset(&req, 0, sizeof req);
    req.machine = &d->machine;
    req.cpu = &d->cpu;
    req.staged = d->staged;
    req.domain = &d->info;
    req.session = s;
    req.program_name = d->name;
    /* On the kernel thread already: mon_enter NULL calls the steps here. */
    if (nd500_run_place(&req, &d->placed) != 0)
    {
        (void)snprintf(why, whyn, "%s could not be placed", name);
        d->placed.domain = -1;
        domain_free(d);
        s_ps_low += PS_STEP_FAILED;
        return -1;
    }
    const uint8_t *h = ndlib_staged_header(d->staged)->raw;
    memset(regs, 0, MON_ND500_REGS * sizeof regs[0]);
    regs[REG_P] = be32(&h[HDR_STADDR]);
    regs[REG_THA] = be32(&h[HDR_THA]);
    regs[REG_OTE1] = be32(&h[HDR_OTE1]);
    regs[REG_OTE2] = be32(&h[HDR_OTE2]);
    regs[REG_TEMM1] = be32(&h[HDR_TEMM1]);
    regs[REG_TEMM2] = be32(&h[HDR_TEMM2]);
    regs[REG_PS] = PS_HIGH | (s_ps_low & 0xFFFFu);
    memcpy(d->given, regs, sizeof d->given);
    s_ps_low += PS_STEP_PLACED;
    return 0;
}

/* ---- The run, on the domain's own thread ------------------------------------------------------ */

typedef struct
{
    Domain *d;
    Nd500Cpu *cpu;
    const Nd500MonCall *call;
    uint32_t *out_resolved;
    int result;
} MonJob;

static int mon_job(void *arg)
{
    MonJob *j = arg;
    j->result = nd500_mon_glue_call(&j->d->glue, j->cpu, j->call, j->out_resolved);
    return 0;
}

static int mon_handler(void *context, Nd500Cpu *cpu, const Nd500MonCall *call,
                       uint32_t *out_resolved)
{
    MonJob j = {.d = context, .cpu = cpu, .call = call, .out_resolved = out_resolved};
    if (sx_kernel_call(j.d->kernel, mon_job, &j, NULL) != 0)
    {
        (void)snprintf(j.d->glue.stop_text, sizeof j.d->glue.stop_text,
                       "MON %oB: the kernel thread is stopping\n", (unsigned)call->mon_number);
        return 0;
    }
    return j.result;
}

static int mon_enter(void *mon_host, int (*fn)(void *arg), void *arg)
{
    const Domain *d = mon_host;
    int res = -1;
    if (sx_kernel_call(d->kernel, fn, arg, &res) != 0)
    {
        return -1;
    }
    return res;
}

static int run_thread(void *arg)
{
    Domain *d = arg;
    Nd500RunRequest req;
    memset(&req, 0, sizeof req);
    req.machine = &d->machine;
    req.cpu = &d->cpu;
    req.staged = d->staged;
    req.domain = &d->info;
    req.session = d->session;
    req.console = d->session->console;
    req.stop_flag = &d->stop;
    req.mon_handler = mon_handler;
    req.mon_context = d;
    req.mon_glue = &d->glue;
    req.mon_enter = mon_enter;
    req.mon_host = d;
    req.program_name = d->name;
    (void)nd500_run_execute(&req, &d->result);
    SDL_SetAtomicInt(&d->done, 1);
    mon_wait_wake(); /* the ND-100 program's 60B 12B looks again */
    return 0;
}

/* The registers of the block that are named CPU registers (mon_nd500_domain.h), written into the
 * CPU before it starts and read back at the stop. 37 to 52 are not the CPU's (ndmonlib keeps them). */
static uint32_t *cpu_reg(Nd500Cpu *c, unsigned n)
{
    static uint32_t none;
    switch (n)
    {
    case 0:
        return &c->PC;
    case 1:
        return &c->L;
    case 2:
        return &c->B;
    case 3:
        return &c->R;
    case 4:
    case 5:
    case 6:
    case 7:
        return &c->I[n - 4u];
    case 8:
    case 9:
    case 10:
    case 11:
        return &c->A[n - 8u];
    case 12:
    case 13:
    case 14:
    case 15:
        return &c->E[n - 12u];
    case 16:
        return &c->ST1;
    case 17:
        return &c->ST2;
    case 18:
        return &c->PS;
    case 19:
        return &c->TOS;
    case 20:
        return &c->LL;
    case 21:
        return &c->HL;
    case 22:
        return &c->THA;
    case 23:
        return &c->CED;
    case 24:
        return &c->CAD;
    case 29:
        return &c->OTE1;
    case 30:
        return &c->OTE2;
    case 31:
        return &c->CTE1;
    case 32:
        return &c->CTE2;
    case 33:
        return &c->MTE1;
    case 34:
        return &c->MTE2;
    case 35:
        return &c->TEMM1;
    case 36:
        return &c->TEMM2;
    default:
        return &none; /* 25 CES, 26 CAS, 27 MIC1, 28 MIC2: no field in nd500x's CPU */
    }
}

static int run_domain(void *ctx, struct MonSession *s, const uint32_t regs[MON_ND500_REGS],
                      char *why, size_t whyn)
{
    (void)ctx;
    Domain *d = domain_of(s);
    if (d == NULL)
    {
        (void)snprintf(why, whyn, "no domain is placed for this session");
        return -1;
    }
    if (d->thread != NULL)
    {
        (void)snprintf(why, whyn, "the domain %s was started already", d->name);
        return -1;
    }
    /* The block place gave is SINTRAN's view (lane 2); nd500x's CPU has its own values for some of the same
     * registers after the place (CED and CAD hold the domain nd500x placed it in, PS its own process segment).
     * So only a register the program changed (60B 1B) is written into the CPU. Changing CED, CAD, PS or one
     * nd500x has no field for is not measured and stops by name. */
    for (unsigned n = 0; n < 37u; n++)
    {
        if (regs[n] == d->given[n])
        {
            continue;
        }
        if (n == REG_PS || n == 23u || n == 24u || (n >= 25u && n <= 28u))
        {
            (void)snprintf(why, whyn,
                           "register %u set to %08lX: what that does on the ND-500 is not measured",
                           n, (unsigned long)regs[n]);
            return -1;
        }
        *cpu_reg(&d->cpu, n) = regs[n];
    }
    d->glue.session = s;
    d->glue.collect_stop = 1;
    d->thread = SDL_CreateThread(run_thread, "ND-500 domain", d);
    if (d->thread == NULL)
    {
        (void)snprintf(why, whyn, "no thread for the domain: %s", SDL_GetError());
        return -1;
    }
    return 0;
}

static int is_done(void *ctx)
{
    Domain *d = ctx;
    return SDL_GetAtomicInt(&d->done);
}

static MonWaitResult wait_for_end(void *context, uint64_t ticket, int64_t timeout_ms)
{
    (void)ticket;
    return (mon_wait_for(is_done, context, timeout_ms) != 0) ? MON_WAIT_WOKEN : MON_WAIT_TIMEOUT;
}

static MonNd500DomainState poll_domain(void *ctx, struct MonSession *s,
                                       uint32_t regs[MON_ND500_REGS], MonNd500DomainEnd *how,
                                       MonCallWait *wait, char *why, size_t whyn)
{
    (void)ctx;
    Domain *d = domain_of(s);
    if (d == NULL || d->thread == NULL)
    {
        (void)snprintf(why, whyn, "no domain was started for this session");
        return MON_ND500_DOMAIN_FAILED;
    }
    if (SDL_GetAtomicInt(&d->done) == 0)
    {
        wait->wait = wait_for_end;
        wait->context = d;
        wait->ticket = 0;
        wait->reason = "an ND-500 domain to stop";
        wait->timeout_ms = -1;
        return MON_ND500_DOMAIN_RUNNING;
    }
    SDL_WaitThread(d->thread, NULL);
    d->thread = NULL;
    for (unsigned n = 0; n < 37u; n++)
    {
        if (n != REG_PS && n != 23u && n != 24u && !(n >= 25u && n <= 28u))
        {
            regs[n] = *cpu_reg(&d->cpu, n);
        }
    }
    *how = (d->result.end == ND500_RUN_ENDED) ? MON_ND500_END_PROGRAM : MON_ND500_END_OTHER;
    if (*how != MON_ND500_END_PROGRAM)
    {
        (void)snprintf(why, whyn, "%s", d->result.text);
    }
    domain_free(d);
    return MON_ND500_DOMAIN_STOPPED;
}

static const MonNd500DomainHost HOST = {
    .ctx = NULL, .place = place_domain, .run = run_domain, .poll = poll_domain};

const MonNd500DomainHost *sx_nd500_domain_host(void)
{
    return &HOST;
}
