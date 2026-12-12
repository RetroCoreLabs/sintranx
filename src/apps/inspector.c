/*
 * inspector.c - "Inspector", SYSTEM's read-only window on ndmonlib's records (inspector.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "inspector.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gfx.h"
#include "kernel.h"
#include "mon_device_records.h"
#include "mon_file_table.h"
#include "mon_session.h"
#include "mon_terminal_types.h"
#include "mon_xmsg.h"
#include "wincalls.h"

/* ---- the field tables: one a kind of record ---- */

/* One record as a walker found it: p the record, q a second record it belongs to (the session of
 * a file), i a number that is not in the record itself (a file's slot, a device, a port). */
typedef struct
{
    const void *p;
    const void *q;
    unsigned i;
} Rec;

typedef struct
{
    const char *name; /* the column's heading */
    int width;        /* characters */
    void (*get)(const Rec *r, char *out, size_t n);
} Field;

static const char *cpu_name(MonCpuKind c)
{
    return (c == MON_CPU_ND100) ? "ND-100" : (c == MON_CPU_ND500) ? "ND-500" : "-";
}

static const char *yes_no(bool b)
{
    return b ? "yes" : "no";
}

/* Sessions: r->p a MonSession. */
static void ses_terminal(const Rec *r, char *o, size_t n)
{
    const MonSession *m = r->p;
    if (m->terminal_no == 0u)
    {
        (void)snprintf(o, n, "-"); /* a batch process or an RT program: no terminal */
        return;
    }
    (void)snprintf(o, n, "%oB", (unsigned)m->terminal_no);
}
static void ses_user(const Rec *r, char *o, size_t n)
{
    const MonSession *m = r->p;
    (void)snprintf(o, n, "%s", m->logged_in ? m->user : "");
}
static void ses_logged_in(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", yes_no(((const MonSession *)r->p)->logged_in));
}
static void ses_background(const Rec *r, char *o, size_t n)
{
    const MonSession *m = r->p;
    if (m->background_no != 0u)
    {
        (void)snprintf(o, n, "BAK%02u", (unsigned)m->background_no);
    }
    else
    {
        o[0] = '\0';
    }
}
static void ses_link(const Rec *r, char *o, size_t n)
{
    const MonSession *m = r->p;
    (void)snprintf(o, n, "%s", (m->rt_program != NULL) ? "RT" : (m->link != NULL) ? "TAD" : "");
}
static void ses_open(const Rec *r, char *o, size_t n)
{
    const MonSession *m = r->p;
    unsigned c = 0;
    for (size_t i = 0; i < FILE_TABLE_SIZE; i++)
    {
        c += m->open_files[i].in_use ? 1u : 0u;
    }
    (void)snprintf(o, n, "%u", c);
}
static void ses_program(const Rec *r, char *o, size_t n)
{
    const MonSession *m = r->p;
    (void)snprintf(o, n, "%s", m->program.loaded ? m->program.name : "");
}

static const Field FIELDS_SESSION[] = {
    {"Terminal", 8, ses_terminal}, {"User", 12, ses_user},    {"Logged in", 9, ses_logged_in},
    {"Bkgnd", 6, ses_background},  {"Kind", 4, ses_link},     {"Files", 5, ses_open},
    {"Program", 40, ses_program}};

/* Programs: r->p a MonSession whose program a loader gave. */
static void prg_terminal(const Rec *r, char *o, size_t n)
{
    ses_terminal(r, o, n);
}
static void prg_cpu(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", cpu_name(((const MonSession *)r->p)->program.cpu));
}
static void prg_name(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", ((const MonSession *)r->p)->program.name);
}
static void prg_start(const Rec *r, char *o, size_t n)
{
    const MonProgram *p = &((const MonSession *)r->p)->program;
    if (p->cpu == MON_CPU_ND100)
    {
        (void)snprintf(o, n, "%oB", (unsigned)p->start_address);
    }
    else
    {
        o[0] = '\0'; /* ND-500: not set (mon_session.h MonProgram.start_address) */
    }
}
static void prg_instructions(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%llu",
                   (unsigned long long)((const MonSession *)r->p)->program.cpu_instructions);
}
static void prg_depth(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%u", ((const MonSession *)r->p)->caller_count);
}

static const Field FIELDS_PROGRAM[] = {{"Terminal", 8, prg_terminal},
                                       {"CPU", 6, prg_cpu},
                                       {"Program", 40, prg_name},
                                       {"Start", 8, prg_start},
                                       {"Instructions", 14, prg_instructions},
                                       {"Callers", 7, prg_depth}};

/* Terminals: r->i the place in MonSystem.terminals. */
static void ter_number(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%oB", (unsigned)mon_system()->terminals[r->i]);
}
/* The terminal's record in ndmonlib's logical-device database (mon_device_records.h). */
static const MonDeviceRecord *ter_record(const Rec *r)
{
    return mon_device_record(mon_system()->terminals[r->i]);
}
static void ter_mode(const Rec *r, char *o, size_t n)
{
    const MonDeviceRecord *d = ter_record(r);
    if (d != NULL)
    {
        (void)snprintf(o, n, "%oB", (unsigned)d->mode);
    }
    else
    {
        (void)snprintf(o, n, "no record");
    }
}
/* A terminal type word with its VTM name; 0 as "not set". */
static void type_name(int32_t t, char *o, size_t n)
{
    const char *name = (t != 0) ? mon_vtm_name((int)t) : NULL;
    if (t == 0)
    {
        (void)snprintf(o, n, "not set");
    }
    else if (name != NULL)
    {
        (void)snprintf(o, n, "%d %s", (int)t, name);
    }
    else
    {
        (void)snprintf(o, n, "%d", (int)t);
    }
}
static void ter_type(const Rec *r, char *o, size_t n)
{
    const MonDeviceRecord *d = ter_record(r);
    type_name((d != NULL) ? d->cttyp : 0, o, n);
}
static void ter_tad(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", yes_no(mon_terminal_is_tad(mon_system()->terminals[r->i])));
}

static const Field FIELDS_TERMINAL[] = {{"Number", 7, ter_number},
                                        {"Mode", 8, ter_mode},
                                        {"TAD", 3, ter_tad},
                                        {"Type", 34, ter_type}};

/* TADs: r->p a MonTad. */
static void tad_lu(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%oB", (unsigned)((const MonTad *)r->p)->lu);
}
static void tad_port(const Rec *r, char *o, size_t n)
{
    const MonTad *t = r->p;
    (void)snprintf(o, n, "%oB", (unsigned)t->portno);
}
static void tad_flagb(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%oB", (unsigned)((const MonTad *)r->p)->flagb);
}
static void tad_bstate(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%oB", (unsigned)((const MonTad *)r->p)->bstate);
}
static void tad_partner(const Rec *r, char *o, size_t n)
{
    const MonTad *t = r->p;
    if (t->partner_system == 0u)
    {
        o[0] = '\0';
        return;
    }
    (void)snprintf(o, n, "%u/%oB", (unsigned)t->partner_system, (unsigned)t->partner_port);
}
static void tad_user(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", ((const MonTad *)r->p)->user);
}
static void tad_system(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", ((const MonTad *)r->p)->system);
}

static const Field FIELDS_TAD[] = {
    {"Device", 7, tad_lu},         {"Port", 6, tad_port},     {"FLAGB", 7, tad_flagb},
    {"BSTATE", 6, tad_bstate},     {"Partner", 12, tad_partner}, {"User", 16, tad_user},
    {"System", 16, tad_system}};

/* Open files: r->p the OpenFileEntry, r->q its MonSession, r->i its slot. */
static void fil_terminal(const Rec *r, char *o, size_t n)
{
    const Rec s = {r->q, NULL, 0};
    ses_terminal(&s, o, n);
}
static void fil_number(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%oB", r->i + (unsigned)FILE_NUMBER_MIN); /* mon_file_table.c: slot + 100B */
}
static void fil_access(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%u", (unsigned)((const OpenFileEntry *)r->p)->access_mode);
}
static void fil_position(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%lu", (unsigned long)((const OpenFileEntry *)r->p)->current_position);
}
static void fil_kind(const Rec *r, char *o, size_t n)
{
    const OpenFileEntry *e = r->p;
    (void)snprintf(o, n, "%s",
                   e->is_terminal           ? "terminal"
                   : e->is_terminal_scratch ? "scratch"
                   : e->mapped_as_segment   ? "segment"
                   : e->job_file            ? "job"
                                            : "file");
}
static void fil_path(const Rec *r, char *o, size_t n)
{
    /* the path below the SINTRAN root: the root itself is the host's, not SINTRAN's */
    const OpenFileEntry *e = r->p;
    const char *root = mon_system()->sintran_root;
    const size_t rl = strlen(root);
    const char *p = e->host_path;
    if (rl > 0u && strncmp(p, root, rl) == 0)
    {
        p += rl;
        while (*p == '/')
        {
            p++;
        }
    }
    (void)snprintf(o, n, "%s", p);
}

static const Field FIELDS_FILE[] = {{"Terminal", 8, fil_terminal}, {"File", 5, fil_number},
                                    {"Kind", 8, fil_kind},         {"Access", 6, fil_access},
                                    {"Position", 9, fil_position}, {"Path", 40, fil_path}};

/* Reservations: r->p the ReservationEntry, r->i its device number. */
static void res_device(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%oB", r->i);
}
static void holder(const MonSession *m, const void *rt, bool reserved, char *o, size_t n)
{
    if (!reserved)
    {
        o[0] = '\0';
    }
    else if (m != NULL)
    {
        const Rec s = {m, NULL, 0};
        char t[16];
        ses_terminal(&s, t, sizeof t);
        (void)snprintf(o, n, "terminal %s %s", t, m->logged_in ? m->user : "");
    }
    else if (rt != NULL)
    {
        (void)snprintf(o, n, "an RT program");
    }
    else
    {
        (void)snprintf(o, n, "yes");
    }
}
static void res_input(const Rec *r, char *o, size_t n)
{
    const ReservationEntry *e = r->p;
    holder(e->input_session, e->input_rt, e->reserved_input, o, n);
}
static void res_output(const Rec *r, char *o, size_t n)
{
    const ReservationEntry *e = r->p;
    holder(e->output_session, e->output_rt, e->reserved_output, o, n);
}

static const Field FIELDS_RESERVATION[] = {
    {"Device", 7, res_device}, {"Input held by", 30, res_input}, {"Output held by", 30, res_output}};

/* XMSG ports: r->i the port (1-based), r->p the kernel. */
static void xp_port(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%oB", r->i);
}
static void xp_owner(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%oB", (unsigned)mon_xmsg_port_owner(r->p, (uint16_t)r->i));
}
static void xp_nd500(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", yes_no(mon_xmsg_port_nd500(r->p, (uint16_t)r->i) == 1));
}
static void xp_names(const Rec *r, char *o, size_t n)
{
    /* the XROUT names the port holds: an entry's port_index is the port's index (port - 1) */
    MonXroutName *names = mon_xmsg_xrout_names((MonXmsg *)r->p);
    size_t at = 0;
    o[0] = '\0';
    for (size_t i = 0; names != NULL && i < MON_XROUT_NAMES && at + 2 < n; i++)
    {
        if (names[i].used == 0u || names[i].port_index + 1u != r->i)
        {
            continue;
        }
        const int w = snprintf(o + at, n - at, "%s%.*s%s", (at > 0u) ? " " : "",
                               (int)names[i].len, (const char *)names[i].name,
                               names[i].connection ? "(conn)" : "");
        at += (w > 0) ? (size_t)w : 0u;
        if (at >= n)
        {
            at = n - 1u;
        }
    }
}

static const Field FIELDS_XPORT[] = {{"Port", 6, xp_port},
                                     {"Owner task", 12, xp_owner},
                                     {"ND-500", 6, xp_nd500},
                                     {"Names held", 50, xp_names}};

/* ---- the walkers: the records of each group, in their own order ---- */

enum
{
    RECS_MAX = 512
};

static size_t walk_sessions(Rec *out, size_t max)
{
    size_t c = 0;
    for (const MonSession *m = mon_system()->sessions; m != NULL && c < max; m = m->next)
    {
        out[c++] = (Rec){m, NULL, 0};
    }
    return c;
}

static size_t walk_programs(Rec *out, size_t max)
{
    size_t c = 0;
    for (const MonSession *m = mon_system()->sessions; m != NULL && c < max; m = m->next)
    {
        if (m->program.loaded)
        {
            out[c++] = (Rec){m, NULL, 0};
        }
    }
    return c;
}

static size_t walk_terminals(Rec *out, size_t max)
{
    const MonSystem *sys = mon_system();
    size_t c = 0;
    for (size_t i = 0; i < sys->terminal_count && c < max; i++)
    {
        out[c++] = (Rec){NULL, NULL, (unsigned)i};
    }
    return c;
}

static size_t walk_tads(Rec *out, size_t max)
{
    const MonSystem *sys = mon_system();
    size_t c = 0;
    for (size_t i = 0; i < sys->tad_count && c < max; i++)
    {
        out[c++] = (Rec){&sys->tads[i], NULL, (unsigned)i};
    }
    return c;
}

static size_t walk_files(Rec *out, size_t max)
{
    size_t c = 0;
    for (const MonSession *m = mon_system()->sessions; m != NULL; m = m->next)
    {
        for (size_t i = 0; i < FILE_TABLE_SIZE && c < max; i++)
        {
            if (m->open_files[i].in_use)
            {
                out[c++] = (Rec){&m->open_files[i], m, (unsigned)i};
            }
        }
    }
    return c;
}

static size_t walk_reservations(Rec *out, size_t max)
{
    const MonSystem *sys = mon_system();
    size_t c = 0;
    for (size_t i = 0; i < MAX_DEVICES && c < max; i++)
    {
        if (sys->reservations[i].reserved_input || sys->reservations[i].reserved_output)
        {
            out[c++] = (Rec){&sys->reservations[i], NULL, (unsigned)i};
        }
    }
    return c;
}

static size_t walk_xports(Rec *out, size_t max)
{
    const MonXmsg *k = mon_system()->xmsg; /* NULL while XMSG does not run */
    size_t c = 0;
    for (unsigned port = 1; k != NULL && port <= MON_XMSG_PORTS && c < max; port++)
    {
        if (mon_xmsg_port_owner(k, (uint16_t)port) != 0u)
        {
            out[c++] = (Rec){k, NULL, port};
        }
    }
    return c;
}

/* ---- sintranx's own records (PLAN O10): the task list and the kernel thread ---- */

/* The task list (system/tasks.h), given by the app (sx_inspect_set_tasks); NULL: none. It has a
 * mutex of its own, so it is read from the kernel thread like any other thread may. */
static SxTasks *s_tasks;
/* The kernel of the read now in progress: set by rows_call on the kernel thread, one at a time. */
static SxKernel *s_walk_kernel;

void sx_inspect_set_tasks(SxTasks *tasks)
{
    s_tasks = tasks;
}

/* Tasks: r->p an SxTaskInfo (copied out of the list under its mutex). */
static void tsk_id(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%d", ((const SxTaskInfo *)r->p)->id);
}
static void tsk_group(const Rec *r, char *o, size_t n)
{
    static const char *const SHORT[SX_TASK_GROUPS] = {"user", "RT", "service", "system"};
    const SxTaskGroup g = ((const SxTaskInfo *)r->p)->group;
    (void)snprintf(o, n, "%s", ((int)g >= 0 && g < SX_TASK_GROUPS) ? SHORT[g] : "?");
}
static void tsk_login(const Rec *r, char *o, size_t n)
{
    const SxTaskInfo *t = r->p;
    if (t->login == 0u)
    {
        o[0] = '\0';
        return;
    }
    (void)snprintf(o, n, "%u", (unsigned)t->login);
}
static void tsk_name(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", ((const SxTaskInfo *)r->p)->name);
}
static void tsk_owner(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", ((const SxTaskInfo *)r->p)->owner);
}
static void tsk_what(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%s", ((const SxTaskInfo *)r->p)->what);
}

static const Field FIELDS_TASK[] = {{"Id", 4, tsk_id},         {"Group", 7, tsk_group},
                                    {"Log-in", 6, tsk_login},  {"Name", 20, tsk_name},
                                    {"Owner", 12, tsk_owner},  {"What", 60, tsk_what}};

static size_t walk_tasks(Rec *out, size_t max)
{
    static SxTaskInfo infos[RECS_MAX]; /* the kernel thread runs one call at a time */
    const size_t c = sx_tasks_copy(s_tasks, infos, (max < RECS_MAX) ? max : RECS_MAX);
    for (size_t i = 0; i < c; i++)
    {
        out[i] = (Rec){&infos[i], NULL, (unsigned)i};
    }
    return c;
}

/* Kernel: one record, r->p the SxKernel. Its counters (kernel.h): calls run since the start,
 * and news (sx_kernel_news) given. How many calls wait in its queue is not given by kernel.h. */
static void ker_calls(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%lu", sx_kernel_calls_run((SxKernel *)r->p));
}
static void ker_news(const Rec *r, char *o, size_t n)
{
    (void)snprintf(o, n, "%llu", (unsigned long long)sx_kernel_news_count((SxKernel *)r->p));
}
static const Field FIELDS_KERNEL[] = {{"Calls run", 12, ker_calls}, {"News", 12, ker_news}};

static size_t walk_kernel(Rec *out, size_t max)
{
    if (s_walk_kernel == NULL || max == 0u)
    {
        return 0;
    }
    out[0] = (Rec){s_walk_kernel, NULL, 0};
    return 1;
}

typedef struct
{
    const char *name;
    const Field *fields;
    size_t count;
    size_t (*walk)(Rec *out, size_t max);
} Group;

#define GROUP(name, f, w) {name, f, sizeof f / sizeof f[0], w}
static const Group GROUPS[] = {GROUP("Sessions", FIELDS_SESSION, walk_sessions),
                               GROUP("Programs", FIELDS_PROGRAM, walk_programs),
                               GROUP("Terminals", FIELDS_TERMINAL, walk_terminals),
                               GROUP("TADs", FIELDS_TAD, walk_tads),
                               GROUP("Open files", FIELDS_FILE, walk_files),
                               GROUP("Reservations", FIELDS_RESERVATION, walk_reservations),
                               GROUP("XMSG ports", FIELDS_XPORT, walk_xports),
                               GROUP("Tasks", FIELDS_TASK, walk_tasks),
                               GROUP("Kernel", FIELDS_KERNEL, walk_kernel)};
#undef GROUP
#define GROUP_COUNT (sizeof GROUPS / sizeof GROUPS[0])

size_t sx_inspect_group_count(void)
{
    return GROUP_COUNT;
}

const char *sx_inspect_group_name(size_t i)
{
    return (i < GROUP_COUNT) ? GROUPS[i].name : NULL;
}

/* A row (or with heading true the heading) of a group's fields, each padded to its width. */
static void line_of(const Group *g, const Rec *r, bool heading, char *out, size_t n)
{
    size_t at = 0;
    out[0] = '\0';
    for (size_t f = 0; f < g->count && at + 1u < n; f++)
    {
        char cell[SX_INSPECT_ROW_MAX];
        if (heading)
        {
            (void)snprintf(cell, sizeof cell, "%s", g->fields[f].name);
        }
        else
        {
            g->fields[f].get(r, cell, sizeof cell);
        }
        const bool last = f + 1u == g->count;
        const int w = last ? snprintf(out + at, n - at, "%s%s", (f > 0u) ? " " : "", cell)
                           : snprintf(out + at, n - at, "%s%-*.*s", (f > 0u) ? " " : "",
                                      g->fields[f].width, g->fields[f].width, cell);
        at += (w > 0) ? (size_t)w : 0u;
        if (at >= n)
        {
            at = n - 1u;
        }
    }
}

void sx_inspect_heading(size_t group, char *out, size_t n)
{
    if (out == NULL || n == 0u)
    {
        return;
    }
    out[0] = '\0';
    if (group < GROUP_COUNT)
    {
        line_of(&GROUPS[group], NULL, true, out, n);
    }
}

typedef struct
{
    size_t group;
    char (*rows)[SX_INSPECT_ROW_MAX];
    size_t max;
    size_t n;
    SxKernel *kernel;
} RowsJob;

/* On the kernel thread: walk the group and make its rows. */
static int rows_call(void *arg)
{
    RowsJob *j = arg;
    s_walk_kernel = j->kernel;
    static Rec recs[RECS_MAX]; /* the kernel thread runs one call at a time */
    const Group *g = &GROUPS[j->group];
    const size_t c = g->walk(recs, (j->max < RECS_MAX) ? j->max : RECS_MAX);
    for (size_t i = 0; i < c; i++)
    {
        line_of(g, &recs[i], false, j->rows[i], SX_INSPECT_ROW_MAX);
    }
    j->n = c;
    return 0;
}

size_t sx_inspect_rows(SxRunner *r, size_t group, char rows[][SX_INSPECT_ROW_MAX], size_t max)
{
    RowsJob j = {group, rows, max, 0, (r != NULL) ? sx_runner_kernel(r) : NULL};
    if (r == NULL || rows == NULL || group >= GROUP_COUNT ||
        sx_kernel_call(j.kernel, rows_call, &j, NULL) != 0)
    {
        return 0;
    }
    return j.n;
}

size_t sx_inspect_box(size_t group, const char *row, char lines[][SX_INSPECT_ROW_MAX], size_t max)
{
    if (group >= GROUP_COUNT || row == NULL || lines == NULL)
    {
        return 0;
    }
    const Group *g = &GROUPS[group];
    const size_t len = strlen(row);
    size_t at = 0; /* where the field starts in the row: line_of's widths, one space between */
    size_t n = 0;
    for (size_t f = 0; f < g->count && n < max; f++)
    {
        const bool last = f + 1u == g->count;
        size_t w = last ? ((at < len) ? len - at : 0u) : (size_t)g->fields[f].width;
        if (at >= len)
        {
            w = 0;
        }
        else if (at + w > len)
        {
            w = len - at;
        }
        while (w > 0u && row[at + w - 1u] == ' ')
        {
            w--;
        }
        (void)snprintf(lines[n++], SX_INSPECT_ROW_MAX, "%s: %.*s", g->fields[f].name, (int)w,
                       (at < len) ? row + at : "");
        at += (size_t)g->fields[f].width + 1u;
    }
    return n;
}

/* Text appended at out + *at, never past n. */
static void put(char *out, size_t n, size_t *at, const char *text)
{
    const int w = snprintf(out + *at, n - *at, "%s\n", text);
    *at += (w > 0) ? (size_t)w : 0u;
    if (*at >= n)
    {
        *at = n - 1u;
    }
}

int sx_inspect_text(SxRunner *r, const char *group, char *out, size_t n)
{
    if (out == NULL || n == 0u)
    {
        return -1;
    }
    out[0] = '\0';
    const bool all = group == NULL || group[0] == '\0';
    static char rows[RECS_MAX][SX_INSPECT_ROW_MAX]; /* MCP tool calls run one at a time */
    size_t at = 0;
    bool found = false;
    for (size_t g = 0; g < GROUP_COUNT; g++)
    {
        if (!all && SDL_strcasecmp(group, GROUPS[g].name) != 0)
        {
            continue;
        }
        found = true;
        char head[SX_INSPECT_ROW_MAX];
        put(out, n, &at, GROUPS[g].name);
        sx_inspect_heading(g, head, sizeof head);
        put(out, n, &at, head);
        const size_t c = sx_inspect_rows(r, g, rows, RECS_MAX);
        for (size_t i = 0; i < c; i++)
        {
            put(out, n, &at, rows[i]);
        }
        if (c == 0u)
        {
            put(out, n, &at, "(none)");
        }
    }
    if (!found)
    {
        at = 0;
        (void)snprintf(out, n, "no group is called %s; the groups:", group);
        at = strlen(out);
        for (size_t g = 0; g < GROUP_COUNT; g++)
        {
            const int w = snprintf(out + at, n - at, "%s %s", (g > 0u) ? "," : "", GROUPS[g].name);
            at += (w > 0) ? (size_t)w : 0u;
            if (at >= n)
            {
                at = n - 1u;
            }
        }
        return -1;
    }
    return 0;
}

/* ---- the window ---- */

// clang-format off
enum
{
    LIST_CHARS = 88, /* the widest row: Sessions, 50 and the program name */
    LIST_ROWS = 10,
    ROWS_MAX = 256,
    BOXES_H = 300,      /* the drawing of the boxes, pixels high */
    BATCH_ROOM = 8192,  /* the drawing's batch, after the window call's block */
    REFRESH_MS = 2000
};
// clang-format on

typedef struct
{
    SxCalls c;
    SxRunner *runner;
    uint32_t window;
    uint32_t bar;
    uint32_t close_item;
    uint32_t button[GROUP_COUNT];
    uint32_t head;
    uint32_t list;
    uint32_t boxes; /* the drawing: a box a record, its fields inside */
    int boxes_w;
    SxGfxBatch batch;
    uint32_t note;
    size_t group; /* the group shown */
    char rows[ROWS_MAX][SX_INSPECT_ROW_MAX];
    size_t row_count;
} Tool;

static int batch_call(void *context, uint32_t block)
{
    const SxCalls *c = context;
    return sx_win_mon175(c->w, c->number, c->mem, block);
}

/* Draw each record as a box with its fields inside (0, or the status of the step refused), left to right, a new line of boxes where the
 * next would pass the right edge; what does not fit is counted at the bottom. Pixel space: 0,0
 * the top left, text placed by its first cell's top left (drawing.c pixel, raster.h). */
static int draw_boxes(Tool *t, char rows[][SX_INSPECT_ROW_MAX], size_t n)
{
    const int cw = sx_calls_list_w(1) - sx_calls_list_w(0); /* one character */
    const int lh = sx_calls_row_h();
    const int pad = 4;
    const int gap = 8;
    SxGfxBatch *b = &t->batch;
    int st = sx_gfx_batch_begin(b, t->boxes, SX_GFX_SPACE_PIXELS, SX_GFX_FORM_32);
    st = (st == 0) ? sx_gfx_clear(b) : st;
    int x = gap;
    int y = gap;
    int line_h = 0; /* the tallest box of this line of boxes */
    size_t shown = 0;
    for (size_t i = 0; i < n && st == 0; i++)
    {
        static char lines[32][SX_INSPECT_ROW_MAX];
        const size_t k = sx_inspect_box(t->group, rows[i], lines, 32);
        size_t widest = 0;
        for (size_t j = 0; j < k; j++)
        {
            const size_t l = strlen(lines[j]);
            widest = (l > widest) ? l : widest;
        }
        widest = (widest > 40u) ? 40u : widest; /* longer values are cut at the box's edge */
        const int bw = ((int)(widest + 1u) * cw) + (2 * pad); /* one cell more: the last glyph keeps off the frame */
        const int bh = ((int)k * lh) + (2 * pad);
        if (x > gap && x + bw > t->boxes_w - gap)
        {
            x = gap;
            y += line_h + gap;
            line_h = 0;
        }
        if (y + bh > BOXES_H - lh - gap)
        {
            break; /* no room: counted below */
        }
        const SxGfxPoint frame[] = {
            {x, y}, {x + bw, y}, {x + bw, y + bh}, {x, y + bh}, {x, y}};
        st = sx_gfx_colour(b, SX_WIN_COLOUR_RGB | 0x60A0E0u);
        st = (st == 0) ? sx_gfx_polyline(b, 5, frame) : st;
        st = (st == 0) ? sx_gfx_clip(b, (SxGfxPoint){x, y}, (SxGfxPoint){x + bw - 1, y + bh - 1}) : st;
        for (size_t j = 0; j < k && st == 0; j++)
        {
            st = sx_gfx_colour(b, SX_WIN_COLOUR_RGB | ((j == 0u) ? 0xFFFFFFu : 0xC8C8C8u));
            st = (st == 0) ? sx_gfx_text(b, (SxGfxPoint){x + pad, y + pad + ((int)j * lh)},
                                         (const uint8_t *)lines[j], strlen(lines[j]))
                           : st;
        }
        st = (st == 0) ? sx_gfx_clip(b, (SxGfxPoint){0, 0},
                                     (SxGfxPoint){t->boxes_w - 1, BOXES_H - 1})
                       : st;
        x += bw + gap;
        line_h = (bh > line_h) ? bh : line_h;
        shown++;
    }
    if (st == 0 && shown < n)
    {
        char more[64];
        (void)snprintf(more, sizeof more, "%zu more: see the list above.", n - shown);
        st = sx_gfx_colour(b, SX_WIN_COLOUR_RGB | 0xC8C8C8u);
        st = (st == 0) ? sx_gfx_text(b, (SxGfxPoint){gap, BOXES_H - lh - 2}, (const uint8_t *)more,
                                     strlen(more))
                       : st;
    }
    if (st == 0)
    {
        st = sx_gfx_batch_send(b); /* refused: the drawing stays as it was */
    }
    return st;
}

/* Show the group's rows again; all of them when shown_new (another group was chosen). */
static void refresh(Tool *t, bool shown_new)
{
    static char rows[ROWS_MAX][SX_INSPECT_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_inspect_rows(t->runner, t->group, rows, ROWS_MAX);
    if (!shown_new && n == t->row_count && memcmp(rows, t->rows, n * sizeof rows[0]) == 0)
    {
        return;
    }
    memcpy(t->rows, rows, n * sizeof rows[0]);
    t->row_count = n;
    sx_calls_clear_rows(&t->c, t->list);
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->list, rows[i]);
    }
    const int drawn = draw_boxes(t, rows, n);
    if (drawn != 0)
    {
        char note[128];
        (void)snprintf(note, sizeof note, "The boxes could not be drawn: status %d.", drawn);
        sx_calls_set_text(&t->c, t->note, note);
        return;
    }
    if (shown_new)
    {
        char head[SX_INSPECT_ROW_MAX];
        sx_inspect_heading(t->group, head, sizeof head);
        sx_calls_set_text(&t->c, t->head, head);
        char note[128];
        (void)snprintf(note, sizeof note, "%s: %zu record%s, as ndmonlib has them. Read only.",
                       GROUPS[t->group].name, n, (n == 1u) ? "" : "s");
        sx_calls_set_text(&t->c, t->note, note);
    }
}

static bool make_window(Tool *t)
{
    static const SxRect NONE = {0, 0, 0, 0};
    const int m = SX_CALLS_MARGIN;
    const int rh = sx_calls_row_h();
    const int list_w = sx_calls_list_w(LIST_CHARS);
    const int win_w = list_w + (2 * m);
    const int buttons_y = rh + m; /* the menu bar takes the first row */
    /* The group buttons go left to right and start a new line where the next would pass the
     * list's right edge. */
    int bx[GROUP_COUNT];
    int by[GROUP_COUNT];
    int x = m;
    int y = buttons_y;
    for (size_t i = 0; i < GROUP_COUNT; i++)
    {
        const int bw = sx_calls_button_w(GROUPS[i].name);
        if (x > m && x + bw > m + list_w)
        {
            x = m;
            y += SX_CALLS_LINE;
        }
        bx[i] = x;
        by[i] = y;
        x += bw + SX_CALLS_GAP;
    }
    const int head_y = y + SX_CALLS_LINE;
    const int list_y = head_y + rh;
    const int list_h = (LIST_ROWS * rh) + 2;
    const int boxes_y = list_y + list_h + SX_CALLS_GAP;
    const int note_y = boxes_y + BOXES_H + SX_CALLS_GAP;
    const int win_h = note_y + rh + m;
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Inspector");
    if (t->window == 0)
    {
        return false;
    }
    t->bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "File");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    bool ok = t->bar != 0 && file != 0 && t->close_item != 0;
    for (size_t i = 0; i < GROUP_COUNT; i++)
    {
        t->button[i] = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                       (SxRect){bx[i], by[i], 0, 0}, GROUPS[i].name);
        ok = ok && t->button[i] != 0;
    }
    t->head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m + 7, head_y, list_w - 7, rh}, "");
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){m, list_y, list_w, list_h},
                              "");
    t->boxes_w = list_w;
    t->boxes = sx_calls_create(&t->c, SX_WIN_DRAWING, t->window,
                               (SxRect){m, boxes_y, list_w, BOXES_H}, "");
    t->batch = (SxGfxBatch){.call = batch_call, .context = &t->c,
                            .bytes = t->c.memory + SX_CALLS_MEMORY, .address = SX_CALLS_MEMORY,
                            .room = BATCH_ROOM};
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, win_w - (2 * m), rh}, "");
    return ok && t->head != 0 && t->list != 0 && t->boxes != 0 && t->note != 0;
}

static void tool_loop(Tool *t)
{
    if (!make_window(t))
    {
        return; /* refused; what was made is released with the program */
    }
    refresh(t, true);
    sx_calls_timer(&t->c, REFRESH_MS);
    SxCallsEvent ev;
    while (sx_calls_wait(&t->c, &ev)) /* false: the program is being stopped */
    {
        /* A timer's event names no window (wincall.c run_timers): it is let through. */
        if (ev.window != t->window && ev.kind != SX_WIN_EV_TIMER)
        {
            continue;
        }
        if (ev.kind == SX_WIN_EV_CLOSE ||
            (ev.kind == SX_WIN_EV_CLICK && ev.element == t->close_item))
        {
            break;
        }
        if (ev.kind == SX_WIN_EV_TIMER)
        {
            refresh(t, false);
            continue;
        }
        for (size_t i = 0; ev.kind == SX_WIN_EV_CLICK && i < GROUP_COUNT; i++)
        {
            if (ev.element == t->button[i])
            {
                t->group = i;
                refresh(t, true);
            }
        }
    }
    sx_calls_close(&t->c, t->window);
}

static void tool_destroy(void *program)
{
    SDL_free(program);
}

static void *tool_create(SxProgram *p, void *host)
{
    (void)p;
    SxRunner *r = host;
    Tool *t = (r != NULL) ? SDL_calloc(1, sizeof *t) : NULL;
    if (t != NULL)
    {
        t->runner = r;
    }
    return t;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Inspector";
    tool_loop(t);
}

const SxNativeProgram *sx_inspector_program(void)
{
    static const SxNativeProgram ROW = {.name = "Inspector",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY + BATCH_ROOM,
                                        .most = 1,
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
