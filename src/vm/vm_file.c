/*
 * vm_file.c - the virtual machine definition file, JSON (vm_file.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Reading uses cJSON from ndmonlib's submodule (target cjson_objects, as the MCP server does).
 * Writing is done here, so the file keeps one fixed layout (vm_file.h).
 */
#include "sx_host.h"
#include "vm_file.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "cJSON.h"

static const char *const KIND_NAMES[] = {"SINTRAN-ND100", "SINTRAN-ND100-ND500", "NDIX-ND500"};
static const char *const CABLE_NAMES[] = {"NONE", "VM", "TCP-CLIENT", "TCP-SERVER", "SERIAL"};

const char *sx_vm_kind_name(SxVmKind k)
{
    return ((unsigned)k < sizeof KIND_NAMES / sizeof KIND_NAMES[0]) ? KIND_NAMES[k] : "?";
}

/* ---- small checks ---- */

bool sx_vm_name_ok(const char *name)
{
    if (name == NULL || name[0] == '\0' || strlen(name) > SX_VM_NAME_MAX)
    {
        return false;
    }
    for (const char *p = name; *p != '\0'; p++)
    {
        if (!isalnum((unsigned char)*p) && *p != '-')
        {
            return false;
        }
    }
    return true;
}

static void upper(char *s)
{
    for (; *s != '\0'; s++)
    {
        *s = (char)toupper((unsigned char)*s);
    }
}

/* CONTROLLER.N.N: letters, a dot, digits, a dot, digits. Into out in capitals. */
static bool unit_ok(const char *s, char *out)
{
    const size_t len = strlen(s);
    if (len == 0 || len > SX_VM_UNIT_MAX)
    {
        return false;
    }
    size_t i = 0;
    while (i < len && isalpha((unsigned char)s[i]))
    {
        i++;
    }
    for (int part = 0; part < 2; part++)
    {
        if (i == 0 || i >= len || s[i] != '.')
        {
            return false;
        }
        const size_t from = ++i;
        while (i < len && isdigit((unsigned char)s[i]))
        {
            i++;
        }
        if (i == from)
        {
            return false;
        }
    }
    if (i != len)
    {
        return false;
    }
    (void)snprintf(out, SX_VM_UNIT_MAX + 1, "%s", s);
    upper(out);
    return true;
}

/* Printable ASCII only (a space included). */
static bool printable(const char *s)
{
    for (; *s != '\0'; s++)
    {
        if ((unsigned char)*s < 0x20u || (unsigned char)*s > 0x7Eu)
        {
            return false;
        }
    }
    return true;
}

/* ---- reading: a walk over the object with a path for every refusal ---- */

typedef struct
{
    char *why;
    size_t whyn;
    bool failed;
} Judge;

/* Refuse: "<path>: <what>". The first refusal is kept. */
static void say(Judge *j, const char *path, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(Judge *j, const char *path, const char *fmt, ...)
{
    if (j->failed)
    {
        return;
    }
    j->failed = true;
    char what[200];
    va_list ap;
    va_start(ap, fmt);
    (void)vsnprintf(what, sizeof what, fmt, ap);
    va_end(ap);
    (void)snprintf(j->why, j->whyn, "%s%s%s", path, (path[0] != '\0') ? ": " : "", what);
}

static void say_missing(Judge *j, const char *path)
{
    if (!j->failed)
    {
        j->failed = true;
        (void)snprintf(j->why, j->whyn, "%s is missing", path);
    }
}

/* "<base>.<key>" or "<key>" into out. */
static void path_of(const char *base, const char *key, char *out, size_t n)
{
    (void)snprintf(out, n, "%s%s%s", base, (base[0] != '\0') ? "." : "", key);
}

/* Every member of o must be one of keys, and none twice. */
static void only(Judge *j, const cJSON *o, const char *base, const char *const keys[],
                 const char *what)
{
    for (const cJSON *c = o->child; c != NULL && !j->failed; c = c->next)
    {
        char path[96];
        path_of(base, (c->string != NULL) ? c->string : "?", path, sizeof path);
        bool known = false;
        for (size_t k = 0; keys[k] != NULL; k++)
        {
            known = known || (c->string != NULL && strcmp(c->string, keys[k]) == 0);
        }
        if (!known)
        {
            say(j, path, "not a member of %s", what);
        }
        for (const cJSON *d = o->child; d != c && !j->failed; d = d->next)
        {
            if (d->string != NULL && c->string != NULL && strcmp(d->string, c->string) == 0)
            {
                say(j, path, "given twice");
            }
        }
    }
}

/* A string member: NULL when missing (required: refused). Refused when not a string, not
 * printable or longer than max. */
static const char *str(Judge *j, const cJSON *o, const char *base, const char *key, size_t max,
                       bool required)
{
    char path[96];
    path_of(base, key, path, sizeof path);
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (v == NULL)
    {
        if (required)
        {
            say_missing(j, path);
        }
        return NULL;
    }
    if (!cJSON_IsString(v) || v->valuestring == NULL)
    {
        say(j, path, "not a string");
        return NULL;
    }
    if (!printable(v->valuestring))
    {
        say(j, path, "not printable ASCII");
        return NULL;
    }
    if (strlen(v->valuestring) > max)
    {
        say(j, path, "longer than %zu characters", max);
        return NULL;
    }
    return v->valuestring;
}

/* A whole-number member in [lo, hi] into *out. false when missing or refused. */
static bool num(Judge *j, const cJSON *o, const char *base, const char *key, long lo, long hi,
                bool required, long *out)
{
    char path[96];
    path_of(base, key, path, sizeof path);
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (v == NULL)
    {
        if (required)
        {
            say_missing(j, path);
        }
        return false;
    }
    const double d = cJSON_IsNumber(v) ? v->valuedouble : -1e300;
    if (!cJSON_IsNumber(v) || d != floor(d) || d < (double)lo || d > (double)hi)
    {
        say(j, path, "not a whole number from %ld to %ld", lo, hi);
        return false;
    }
    *out = (long)d;
    return true;
}

/* A word member out of words (any case) into *out (its index). false when missing or refused. */
static bool word(Judge *j, const cJSON *o, const char *base, const char *key,
                 const char *const words[], size_t count, bool required, unsigned *out)
{
    char path[96];
    path_of(base, key, path, sizeof path);
    const char *s = str(j, o, base, key, SX_VM_TEXT_MAX, required);
    if (s == NULL)
    {
        return false;
    }
    for (size_t i = 0; i < count; i++)
    {
        if (strcasecmp(s, words[i]) == 0)
        {
            *out = (unsigned)i;
            return true;
        }
    }
    say(j, path, "a bad value \"%s\"", s);
    return false;
}

/* An array member: NULL when missing; refused when not an array or longer than max. */
static const cJSON *array(Judge *j, const cJSON *o, const char *key, int max)
{
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(o, key);
    if (a == NULL)
    {
        return NULL;
    }
    if (!cJSON_IsArray(a))
    {
        say(j, key, "not an array");
        return NULL;
    }
    if (cJSON_GetArraySize(a) > max)
    {
        say(j, key, "more than %d", max);
        return NULL;
    }
    return a;
}

/* Element i of an array must be an object; its path "key[i]" into path. */
static bool element(Judge *j, const cJSON *e, const char *key, int i, char *path, size_t n)
{
    (void)snprintf(path, n, "%s[%d]", key, i);
    if (!cJSON_IsObject(e))
    {
        say(j, path, "not an object");
        return false;
    }
    return true;
}

static void take_disks(Judge *j, const cJSON *o, SxVmDef *d)
{
    static const char *const KEYS[] = {"unit", "image", NULL};
    const cJSON *a = array(j, o, "disks", SX_VM_DISKS_MAX);
    int i = 0;
    for (const cJSON *e = (a != NULL) ? a->child : NULL; e != NULL && !j->failed; e = e->next, i++)
    {
        char path[48];
        if (!element(j, e, "disks", i, path, sizeof path))
        {
            return;
        }
        only(j, e, path, KEYS, "a disk");
        const char *unit = str(j, e, path, "unit", SX_VM_UNIT_MAX + 8, true);
        const char *image = str(j, e, path, "image", SX_VM_TEXT_MAX, true);
        if (j->failed)
        {
            return;
        }
        SxVmDisk disk;
        char up[96];
        path_of(path, "unit", up, sizeof up);
        if (!unit_ok(unit, disk.unit))
        {
            say(j, up, "a bad value \"%s\" (CONTROLLER.N.N, as SMD.0.0)", unit);
            return;
        }
        for (size_t k = 0; k < d->disk_count; k++)
        {
            if (strcmp(d->disks[k].unit, disk.unit) == 0)
            {
                say(j, up, "the unit twice \"%s\"", disk.unit);
                return;
            }
        }
        if (image[0] == '\0')
        {
            say(j, path, "image is empty");
            return;
        }
        (void)snprintf(disk.image, sizeof disk.image, "%s", image);
        d->disks[d->disk_count++] = disk;
    }
}

static void take_terminals(Judge *j, const cJSON *o, SxVmDef *d)
{
    static const char *const KEYS[] = {"line", "type", NULL};
    static const char *const TYPES[] = {"TDV2200", "VT100"};
    const cJSON *a = array(j, o, "terminals", SX_VM_TERMINALS_MAX);
    int i = 0;
    for (const cJSON *e = (a != NULL) ? a->child : NULL; e != NULL && !j->failed; e = e->next, i++)
    {
        char path[48];
        if (!element(j, e, "terminals", i, path, sizeof path))
        {
            return;
        }
        only(j, e, path, KEYS, "a terminal");
        long line = 0;
        unsigned type = 0;
        (void)num(j, e, path, "line", 0, SX_VM_LINES_MAX - 1, true, &line);
        (void)word(j, e, path, "type", TYPES, 2, true, &type);
        for (size_t k = 0; k < d->terminal_count && !j->failed; k++)
        {
            if (d->terminals[k].line == (unsigned)line)
            {
                char lp[96];
                path_of(path, "line", lp, sizeof lp);
                say(j, lp, "the line twice (%ld)", line);
            }
        }
        if (j->failed)
        {
            return;
        }
        d->terminals[d->terminal_count].line = (unsigned)line;
        d->terminals[d->terminal_count].vt100 = type == 1u;
        d->terminal_count++;
    }
}

static void take_hdlc(Judge *j, const cJSON *o, SxVmDef *d)
{
    /* The members each cable takes, after line and cable. */
    static const char *const KEYS[5][5] = {
        {"line", "cable", NULL},
        {"line", "cable", "machine", "machine_line", NULL},
        {"line", "cable", "host", "port", NULL},
        {"line", "cable", "port", NULL},
        {"line", "cable", "device", NULL}};
    const cJSON *a = array(j, o, "hdlc", SX_VM_HDLC_MAX);
    int i = 0;
    for (const cJSON *e = (a != NULL) ? a->child : NULL; e != NULL && !j->failed; e = e->next, i++)
    {
        char path[48];
        if (!element(j, e, "hdlc", i, path, sizeof path))
        {
            return;
        }
        SxVmHdlc h;
        memset(&h, 0, sizeof h);
        long line = 0;
        unsigned cable = 0;
        (void)num(j, e, path, "line", 0, SX_VM_HDLC_MAX - 1, true, &line);
        (void)word(j, e, path, "cable", CABLE_NAMES, 5, true, &cable);
        if (j->failed)
        {
            return;
        }
        char what[40];
        (void)snprintf(what, sizeof what, "a %s cable", CABLE_NAMES[cable]);
        only(j, e, path, KEYS[cable], what);
        h.line = (unsigned)line;
        h.cable = (SxVmCable)cable;
        long v = 0;
        const char *s = NULL;
        switch (h.cable)
        {
        case SX_VM_CABLE_VM:
            s = str(j, e, path, "machine", SX_VM_TEXT_MAX, true);
            if (s != NULL && !sx_vm_name_ok(s))
            {
                char mp[96];
                path_of(path, "machine", mp, sizeof mp);
                say(j, mp, "a bad value \"%s\"", s);
            }
            if (s != NULL && !j->failed)
            {
                (void)snprintf(h.machine, sizeof h.machine, "%s", s);
                upper(h.machine);
            }
            if (num(j, e, path, "machine_line", 0, SX_VM_HDLC_MAX - 1, true, &v))
            {
                h.machine_line = (unsigned)v;
            }
            break;
        case SX_VM_CABLE_TCP_CLIENT:
            s = str(j, e, path, "host", SX_VM_TEXT_MAX, true);
            if (s != NULL && s[0] == '\0')
            {
                say(j, path, "host is empty");
            }
            if (s != NULL)
            {
                (void)snprintf(h.host, sizeof h.host, "%s", s);
            }
            if (num(j, e, path, "port", 1, 65535, true, &v))
            {
                h.port = (unsigned)v;
            }
            break;
        case SX_VM_CABLE_TCP_SERVER:
            if (num(j, e, path, "port", 1, 65535, true, &v))
            {
                h.port = (unsigned)v;
            }
            break;
        case SX_VM_CABLE_SERIAL:
            s = str(j, e, path, "device", SX_VM_TEXT_MAX, true);
            if (s != NULL && s[0] == '\0')
            {
                say(j, path, "device is empty");
            }
            if (s != NULL)
            {
                (void)snprintf(h.device, sizeof h.device, "%s", s);
            }
            break;
        default:
            break;
        }
        for (size_t k = 0; k < d->hdlc_count && !j->failed; k++)
        {
            if (d->hdlc[k].line == h.line)
            {
                char lp[96];
                path_of(path, "line", lp, sizeof lp);
                say(j, lp, "the line twice (%u)", h.line);
            }
        }
        if (j->failed)
        {
            return;
        }
        d->hdlc[d->hdlc_count++] = h;
    }
}

static void take_ethernet(Judge *j, const cJSON *o, SxVmDef *d)
{
    static const char *const KEYS[] = {"switch", NULL};
    const cJSON *a = array(j, o, "ethernet", SX_VM_ETHERNET_MAX);
    int i = 0;
    for (const cJSON *e = (a != NULL) ? a->child : NULL; e != NULL && !j->failed; e = e->next, i++)
    {
        char path[48];
        if (!element(j, e, "ethernet", i, path, sizeof path))
        {
            return;
        }
        only(j, e, path, KEYS, "an ethernet card");
        const char *s = str(j, e, path, "switch", SX_VM_TEXT_MAX, true);
        if (s != NULL && !sx_vm_name_ok(s))
        {
            char sp[96];
            path_of(path, "switch", sp, sizeof sp);
            say(j, sp, "a bad value \"%s\" (1 to 16 letters, digits or -)", s);
        }
        if (j->failed)
        {
            return;
        }
        (void)snprintf(d->ethernet[d->ethernet_count], SX_VM_NAME_MAX + 1, "%s", s);
        upper(d->ethernet[d->ethernet_count]);
        d->ethernet_count++;
    }
}

/* The whole object into d. */
static void take_machine(Judge *j, const cJSON *o, SxVmDef *d)
{
    static const char *const KEYS[] = {"name",  "kind",      "cpu_number", "memory_kw",
                                       "disks", "boot",      "terminals",  "hdlc",
                                       "ethernet", "start",  "stop",       "comment", NULL};
    static const char *const STARTS[] = {"MANUAL", "AUTOMATIC"};
    static const char *const STOPS[] = {"ASK", "POWER-OFF"};
    only(j, o, "", KEYS, "a machine");
    const char *name = str(j, o, "", "name", SX_VM_TEXT_MAX, true);
    if (name != NULL && !sx_vm_name_ok(name))
    {
        say(j, "name", "a bad value \"%s\" (1 to 16 letters, digits or -)", name);
    }
    if (j->failed)
    {
        return;
    }
    (void)snprintf(d->name, sizeof d->name, "%s", name);
    upper(d->name);
    unsigned w = 0;
    if (word(j, o, "", "kind", KIND_NAMES, 3, true, &w))
    {
        d->kind = (SxVmKind)w;
    }
    long v = 0;
    if (num(j, o, "", "cpu_number", 0, 65535, false, &v))
    {
        d->cpu_number = v;
    }
    if (num(j, o, "", "memory_kw", 1, SX_VM_MEMORY_MAX, false, &v))
    {
        d->memory = (unsigned)v;
    }
    take_disks(j, o, d);
    const char *boot = str(j, o, "", "boot", SX_VM_UNIT_MAX + 8, false);
    if (boot != NULL && !j->failed)
    {
        char unit[SX_VM_UNIT_MAX + 1];
        bool found = unit_ok(boot, unit);
        bool listed = false;
        for (size_t k = 0; found && k < d->disk_count; k++)
        {
            listed = listed || strcmp(d->disks[k].unit, unit) == 0;
        }
        if (!listed)
        {
            say(j, "boot", "\"%s\" is not the unit of one of the disks", boot);
        }
        else
        {
            (void)snprintf(d->boot, sizeof d->boot, "%s", unit);
        }
    }
    take_terminals(j, o, d);
    take_hdlc(j, o, d);
    take_ethernet(j, o, d);
    if (word(j, o, "", "start", STARTS, 2, false, &w))
    {
        d->start = (SxVmStart)w;
    }
    if (word(j, o, "", "stop", STOPS, 2, false, &w))
    {
        d->stop = (SxVmStop)w;
    }
    const char *comment = str(j, o, "", "comment", SX_VM_TEXT_MAX, false);
    if (comment != NULL)
    {
        (void)snprintf(d->comment, sizeof d->comment, "%s", comment);
    }
}

int sx_vm_text(const char *text, size_t n, SxVmDef *out, char *why, size_t whyn)
{
    if (text == NULL || out == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (n > SX_VM_FILE_MAX)
    {
        (void)snprintf(why, whyn, "the file is longer than %d bytes", SX_VM_FILE_MAX);
        return -1;
    }
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(text, n, &end, false);
    if (root == NULL)
    {
        const size_t at = (end != NULL && end >= text) ? (size_t)(end - text) : 0;
        (void)snprintf(why, whyn, "not JSON: it goes wrong near byte %zu", at);
        return -1;
    }
    /* Only white space may follow the object. */
    const size_t used = (end != NULL) ? (size_t)(end - text) : n;
    for (size_t i = used; i < n; i++)
    {
        if (!isspace((unsigned char)text[i]) && text[i] != '\0')
        {
            (void)snprintf(why, whyn, "not JSON: more after the object, at byte %zu", i);
            cJSON_Delete(root);
            return -1;
        }
    }
    if (!cJSON_IsObject(root))
    {
        (void)snprintf(why, whyn, "not one JSON object");
        cJSON_Delete(root);
        return -1;
    }
    SxVmDef *d = calloc(1, sizeof *d); /* large for a stack; out only changes when taken */
    if (d == NULL)
    {
        cJSON_Delete(root);
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    d->cpu_number = -1;
    Judge j = {why, whyn, false};
    take_machine(&j, root, d);
    if (!j.failed && cJSON_GetObjectItemCaseSensitive(root, "kind") == NULL)
    {
        say_missing(&j, "kind");
    }
    cJSON_Delete(root);
    if (!j.failed)
    {
        *out = *d;
    }
    free(d);
    return j.failed ? -1 : 0;
}

/* ---- writing ---- */

typedef struct
{
    char *text;
    size_t n;
    size_t used;
    bool ok;
} Out;

static void put(Out *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(Out *o, const char *fmt, ...)
{
    if (!o->ok)
    {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    const int w = vsnprintf(o->text + o->used, o->n - o->used, fmt, ap);
    va_end(ap);
    if (w < 0 || (size_t)w >= o->n - o->used)
    {
        o->ok = false;
        return;
    }
    o->used += (size_t)w;
}

/* A JSON string: quotes, with " and \ escaped (the text is printable ASCII). */
static void put_str(Out *o, const char *s)
{
    put(o, "\"");
    for (; *s != '\0' && o->ok; s++)
    {
        put(o, (*s == '"' || *s == '\\') ? "\\%c" : "%c", *s);
    }
    put(o, "\"");
}

static void put_cable(Out *o, const SxVmHdlc *h)
{
    put(o, "{ \"line\": %u, \"cable\": \"%s\"", h->line,
        ((unsigned)h->cable <= SX_VM_CABLE_SERIAL) ? CABLE_NAMES[h->cable] : "NONE");
    switch (h->cable)
    {
    case SX_VM_CABLE_VM:
        put(o, ", \"machine\": ");
        put_str(o, h->machine);
        put(o, ", \"machine_line\": %u", h->machine_line);
        break;
    case SX_VM_CABLE_TCP_CLIENT:
        put(o, ", \"host\": ");
        put_str(o, h->host);
        put(o, ", \"port\": %u", h->port);
        break;
    case SX_VM_CABLE_TCP_SERVER:
        put(o, ", \"port\": %u", h->port);
        break;
    case SX_VM_CABLE_SERIAL:
        put(o, ", \"device\": ");
        put_str(o, h->device);
        break;
    default:
        break;
    }
    put(o, " }");
}

int sx_vm_format(const SxVmDef *d, char *text, size_t n)
{
    if (d == NULL || text == NULL || n == 0)
    {
        return -1;
    }
    Out o = {text, n, 0, true};
    put(&o, "{\n  \"name\": ");
    put_str(&o, d->name);
    put(&o, ",\n  \"kind\": \"%s\"", sx_vm_kind_name(d->kind));
    if (d->cpu_number >= 0)
    {
        put(&o, ",\n  \"cpu_number\": %ld", d->cpu_number);
    }
    if (d->memory != 0u)
    {
        put(&o, ",\n  \"memory_kw\": %u", d->memory);
    }
    if (d->disk_count > 0)
    {
        put(&o, ",\n  \"disks\": [\n");
        for (size_t i = 0; i < d->disk_count && i < SX_VM_DISKS_MAX; i++)
        {
            put(&o, "%s    { \"unit\": ", (i > 0) ? ",\n" : "");
            put_str(&o, d->disks[i].unit);
            put(&o, ", \"image\": ");
            put_str(&o, d->disks[i].image);
            put(&o, " }");
        }
        put(&o, "\n  ]");
    }
    if (d->boot[0] != '\0')
    {
        put(&o, ",\n  \"boot\": ");
        put_str(&o, d->boot);
    }
    if (d->terminal_count > 0)
    {
        put(&o, ",\n  \"terminals\": [\n");
        for (size_t i = 0; i < d->terminal_count && i < SX_VM_TERMINALS_MAX; i++)
        {
            put(&o, "%s    { \"line\": %u, \"type\": \"%s\" }", (i > 0) ? ",\n" : "",
                d->terminals[i].line, d->terminals[i].vt100 ? "VT100" : "TDV2200");
        }
        put(&o, "\n  ]");
    }
    if (d->hdlc_count > 0)
    {
        put(&o, ",\n  \"hdlc\": [\n");
        for (size_t i = 0; i < d->hdlc_count && i < SX_VM_HDLC_MAX; i++)
        {
            put(&o, "%s    ", (i > 0) ? ",\n" : "");
            put_cable(&o, &d->hdlc[i]);
        }
        put(&o, "\n  ]");
    }
    if (d->ethernet_count > 0)
    {
        put(&o, ",\n  \"ethernet\": [\n");
        for (size_t i = 0; i < d->ethernet_count && i < SX_VM_ETHERNET_MAX; i++)
        {
            put(&o, "%s    { \"switch\": ", (i > 0) ? ",\n" : "");
            put_str(&o, d->ethernet[i]);
            put(&o, " }");
        }
        put(&o, "\n  ]");
    }
    put(&o, ",\n  \"start\": \"%s\",\n  \"stop\": \"%s\"",
        (d->start == SX_VM_START_AUTOMATIC) ? "AUTOMATIC" : "MANUAL",
        (d->stop == SX_VM_STOP_POWER_OFF) ? "POWER-OFF" : "ASK");
    if (d->comment[0] != '\0')
    {
        put(&o, ",\n  \"comment\": ");
        put_str(&o, d->comment);
    }
    put(&o, "\n}\n");
    if (!o.ok)
    {
        text[0] = '\0';
        return -1;
    }
    return (int)o.used;
}

void sx_vm_cable_text(const SxVmHdlc *h, char *out, size_t n)
{
    if (h == NULL || out == NULL || n == 0)
    {
        return;
    }
    switch (h->cable)
    {
    case SX_VM_CABLE_VM:
        (void)snprintf(out, n, "VM %s.%u", h->machine, h->machine_line);
        break;
    case SX_VM_CABLE_TCP_CLIENT:
        (void)snprintf(out, n, "TCP-CLIENT %s:%u", h->host, h->port);
        break;
    case SX_VM_CABLE_TCP_SERVER:
        (void)snprintf(out, n, "TCP-SERVER %u", h->port);
        break;
    case SX_VM_CABLE_SERIAL:
        (void)snprintf(out, n, "SERIAL %s", h->device);
        break;
    default:
        (void)snprintf(out, n, "NONE");
        break;
    }
}

/* ---- the files ---- */

static int dir_path(const char *root, char *out, size_t n)
{
    const int w = snprintf(out, n, "%s/%s", root, SX_VM_DIR);
    return (w < 0 || (size_t)w >= n) ? -1 : 0;
}

/* "<root>/SINTRANX/vms/NAME.json" with NAME in capitals; 0, or -1. */
static int file_path(const char *root, const char *name, char *out, size_t n)
{
    char up[SX_VM_NAME_MAX + 1];
    (void)snprintf(up, sizeof up, "%s", name);
    upper(up);
    const int w = snprintf(out, n, "%s/%s/%s.%s", root, SX_VM_DIR, up, SX_VM_FILE_TYPE);
    return (w < 0 || (size_t)w >= n) ? -1 : 0;
}

int sx_vm_load(const char *root, const char *name, SxVmDef *out, char *why, size_t whyn)
{
    if (root == NULL || out == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    if (!sx_vm_name_ok(name))
    {
        (void)snprintf(why, whyn, "%s is not a machine name (1 to 16 letters, digits or -)",
                       (name != NULL) ? name : "");
        return -1;
    }
    char up[SX_VM_NAME_MAX + 1];
    (void)snprintf(up, sizeof up, "%s", name);
    upper(up);
    char path[1100];
    if (file_path(root, name, path, sizeof path) != 0)
    {
        (void)snprintf(why, whyn, "the path is too long");
        return -1;
    }
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
    {
        (void)snprintf(why, whyn, (errno == ENOENT) ? "no machine %s" : "%s cannot be read", up);
        return -1;
    }
    char *b = malloc(SX_VM_FILE_MAX + 1); /* one byte more than a file may hold: too long */
    const size_t got = (b != NULL) ? fread(b, 1, SX_VM_FILE_MAX + 1, fp) : 0;
    (void)fclose(fp);
    if (b == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    SxVmDef d;
    char fault[256] = "";
    const int rc = sx_vm_text(b, got, &d, fault, sizeof fault);
    free(b);
    if (rc != 0)
    {
        (void)snprintf(why, whyn, "%s.%s is refused: %s", up, SX_VM_FILE_TYPE, fault);
        return -1;
    }
    if (strcmp(d.name, up) != 0)
    {
        (void)snprintf(why, whyn, "%s.%s is refused: its name is \"%s\"", up, SX_VM_FILE_TYPE,
                       d.name);
        return -1;
    }
    *out = d;
    return 0;
}

int sx_vm_save(const char *root, const SxVmDef *d, char *why, size_t whyn)
{
    if (root == NULL || d == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    char dir[1024];
    char top[1024];
    char path[1100];
    char tmp[1110];
    const int a = snprintf(top, sizeof top, "%s/SINTRANX", root);
    if (!sx_vm_name_ok(d->name) || a < 0 || (size_t)a >= sizeof top ||
        dir_path(root, dir, sizeof dir) != 0 || file_path(root, d->name, path, sizeof path) != 0)
    {
        (void)snprintf(why, whyn, "not a machine name, or the path is too long");
        return -1;
    }
    (void)snprintf(tmp, sizeof tmp, "%s.new", path);
    if ((sx_mkdir(top, 0755) != 0 && errno != EEXIST) || (sx_mkdir(dir, 0755) != 0 && errno != EEXIST))
    {
        (void)snprintf(why, whyn, "the folder %s cannot be made", SX_VM_DIR);
        return -1;
    }
    char *text = malloc(SX_VM_FILE_MAX);
    const int n = (text != NULL) ? sx_vm_format(d, text, SX_VM_FILE_MAX) : -1;
    if (n < 0)
    {
        free(text);
        (void)snprintf(why, whyn, "the definition does not fit in %d bytes", SX_VM_FILE_MAX);
        return -1;
    }
    FILE *fp = fopen(tmp, "wb");
    const size_t put_n = (fp != NULL) ? fwrite(text, 1, (size_t)n, fp) : 0;
    const int closed = (fp != NULL) ? fclose(fp) : -1;
    free(text);
    if (fp == NULL || put_n != (size_t)n || closed != 0 || rename(tmp, path) != 0)
    {
        (void)remove(tmp);
        (void)snprintf(why, whyn, "%s.%s cannot be written", d->name, SX_VM_FILE_TYPE);
        return -1;
    }
    return 0;
}

int sx_vm_remove(const char *root, const char *name, char *why, size_t whyn)
{
    if (root == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    char path[1100];
    if (!sx_vm_name_ok(name) || file_path(root, name, path, sizeof path) != 0)
    {
        (void)snprintf(why, whyn, "%s is not a machine name", (name != NULL) ? name : "");
        return -1;
    }
    char up[SX_VM_NAME_MAX + 1];
    (void)snprintf(up, sizeof up, "%s", name);
    upper(up);
    if (remove(path) != 0)
    {
        (void)snprintf(why, whyn, (errno == ENOENT) ? "no machine %s" : "%s cannot be deleted",
                       up);
        return -1;
    }
    return 0;
}

static int by_name(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

size_t sx_vm_names(const char *root, char names[][SX_VM_NAME_MAX + 1], size_t max)
{
    char dir[1024];
    if (root == NULL || names == NULL || dir_path(root, dir, sizeof dir) != 0)
    {
        return 0;
    }
    DIR *dp = opendir(dir);
    if (dp == NULL)
    {
        return 0;
    }
    size_t count = 0;
    const struct dirent *e;
    while (count < max && (e = readdir(dp)) != NULL)
    {
        const char *dot = strrchr(e->d_name, '.');
        const size_t len = (dot != NULL) ? (size_t)(dot - e->d_name) : 0;
        if (dot == NULL || len == 0 || len > SX_VM_NAME_MAX ||
            strcmp(dot + 1, SX_VM_FILE_TYPE) != 0)
        {
            continue; /* not NAME.json (NAME.json.new ends in .new) */
        }
        memcpy(names[count], e->d_name, len);
        names[count][len] = '\0';
        if (sx_vm_name_ok(names[count]))
        {
            upper(names[count]);
            count++;
        }
    }
    (void)closedir(dp);
    qsort(names, count, sizeof names[0], by_name);
    return count;
}

/* ---- the edit form ---- */

const char *sx_vm_field_key(SxVmField f)
{
    static const char *const K[SX_VM_F_COUNT] = {
        "name",      "kind", "cpu_number", "memory_kw", "disks", "boot",
        "terminals", "hdlc", "ethernet",   "start",     "stop",  "comment"};
    return ((unsigned)f < SX_VM_F_COUNT) ? K[f] : "";
}

/* Add printf text to a form field at *used. */
static void add(char *field, size_t *used, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void add(char *field, size_t *used, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int w = vsnprintf(field + *used, SX_VM_FIELD_MAX - *used, fmt, ap);
    va_end(ap);
    if (w > 0 && (size_t)w < SX_VM_FIELD_MAX - *used)
    {
        *used += (size_t)w;
    }
}

void sx_vm_fields(const SxVmDef *d, char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX])
{
    if (d == NULL || values == NULL)
    {
        return;
    }
    for (int f = 0; f < SX_VM_F_COUNT; f++)
    {
        values[f][0] = '\0';
    }
    size_t u = 0;
    add(values[SX_VM_F_NAME], &u, "%s", d->name);
    u = 0;
    add(values[SX_VM_F_KIND], &u, "%s", sx_vm_kind_name(d->kind));
    if (d->cpu_number >= 0)
    {
        u = 0;
        add(values[SX_VM_F_CPU_NUMBER], &u, "%ld", d->cpu_number);
    }
    if (d->memory != 0u)
    {
        u = 0;
        add(values[SX_VM_F_MEMORY], &u, "%u", d->memory);
    }
    u = 0;
    for (size_t i = 0; i < d->disk_count; i++)
    {
        add(values[SX_VM_F_DISKS], &u, "%s%s,%s", (i > 0) ? "; " : "", d->disks[i].unit,
            d->disks[i].image);
    }
    u = 0;
    add(values[SX_VM_F_BOOT], &u, "%s", d->boot);
    u = 0;
    for (size_t i = 0; i < d->terminal_count; i++)
    {
        add(values[SX_VM_F_TERMINALS], &u, "%s%u,%s", (i > 0) ? "; " : "", d->terminals[i].line,
            d->terminals[i].vt100 ? "VT100" : "TDV2200");
    }
    u = 0;
    for (size_t i = 0; i < d->hdlc_count; i++)
    {
        const SxVmHdlc *h = &d->hdlc[i];
        add(values[SX_VM_F_HDLC], &u, "%s%u,", (i > 0) ? "; " : "", h->line);
        switch (h->cable)
        {
        case SX_VM_CABLE_VM:
            add(values[SX_VM_F_HDLC], &u, "VM:%s.%u", h->machine, h->machine_line);
            break;
        case SX_VM_CABLE_TCP_CLIENT:
            add(values[SX_VM_F_HDLC], &u, "TCP-CLIENT:%s:%u", h->host, h->port);
            break;
        case SX_VM_CABLE_TCP_SERVER:
            add(values[SX_VM_F_HDLC], &u, "TCP-SERVER:%u", h->port);
            break;
        case SX_VM_CABLE_SERIAL:
            add(values[SX_VM_F_HDLC], &u, "SERIAL:%s", h->device);
            break;
        default:
            add(values[SX_VM_F_HDLC], &u, "NONE");
            break;
        }
    }
    u = 0;
    for (size_t i = 0; i < d->ethernet_count; i++)
    {
        add(values[SX_VM_F_ETHERNET], &u, "%s%s", (i > 0) ? "; " : "", d->ethernet[i]);
    }
    u = 0;
    add(values[SX_VM_F_START], &u, "%s",
        (d->start == SX_VM_START_AUTOMATIC) ? "AUTOMATIC" : "MANUAL");
    u = 0;
    add(values[SX_VM_F_STOP], &u, "%s", (d->stop == SX_VM_STOP_POWER_OFF) ? "POWER-OFF" : "ASK");
    u = 0;
    add(values[SX_VM_F_COMMENT], &u, "%s", d->comment);
}

/* The text between from and to without the blanks at both ends, into out. */
static void trimmed(const char *from, const char *to, char *out, size_t n)
{
    while (from < to && *from == ' ')
    {
        from++;
    }
    while (to > from && to[-1] == ' ')
    {
        to--;
    }
    const size_t len = (size_t)(to - from);
    (void)snprintf(out, n, "%.*s", (int)((len < n) ? len : n - 1), from);
}

/* A number when the text is digits only (at most 9), else the text: sx_vm_text then refuses
 * it with its place. */
static cJSON *number_or_text(const char *s)
{
    const size_t len = strlen(s);
    bool digits = len > 0 && len <= 9;
    for (size_t i = 0; digits && i < len; i++)
    {
        digits = isdigit((unsigned char)s[i]) != 0;
    }
    return digits ? cJSON_CreateNumber((double)strtol(s, NULL, 10)) : cJSON_CreateString(s);
}

/* "A,B" split at the first comma (b NULL when there is none). */
static void split(char *s, char sep, char **a, char **b)
{
    char *c = strchr(s, sep);
    *a = s;
    *b = NULL;
    if (c != NULL)
    {
        *c = '\0';
        *b = c + 1;
    }
}

/* One form entry of an array field as its JSON object. */
static cJSON *entry(SxVmField f, char *one)
{
    cJSON *o = cJSON_CreateObject();
    char *a = NULL;
    char *b = NULL;
    if (f == SX_VM_F_ETHERNET)
    {
        cJSON_AddStringToObject(o, "switch", one);
        return o;
    }
    split(one, ',', &a, &b);
    if (f == SX_VM_F_DISKS)
    {
        cJSON_AddStringToObject(o, "unit", a);
        if (b != NULL)
        {
            cJSON_AddStringToObject(o, "image", b);
        }
        return o;
    }
    cJSON_AddItemToObject(o, "line", number_or_text(a));
    if (b == NULL)
    {
        return o; /* the missing member is refused with its place */
    }
    if (f == SX_VM_F_TERMINALS)
    {
        cJSON_AddStringToObject(o, "type", b);
        return o;
    }
    /* HDLC: KIND:REST */
    char *kind = NULL;
    char *rest = NULL;
    split(b, ':', &kind, &rest);
    cJSON_AddStringToObject(o, "cable", kind);
    if (rest == NULL)
    {
        return o;
    }
    if (strcasecmp(kind, "VM") == 0)
    {
        char *m = NULL;
        char *ml = NULL;
        char *dot = strrchr(rest, '.');
        m = rest;
        if (dot != NULL)
        {
            *dot = '\0';
            ml = dot + 1;
        }
        cJSON_AddStringToObject(o, "machine", m);
        if (ml != NULL)
        {
            cJSON_AddItemToObject(o, "machine_line", number_or_text(ml));
        }
    }
    else if (strcasecmp(kind, "TCP-CLIENT") == 0)
    {
        char *colon = strrchr(rest, ':');
        if (colon != NULL)
        {
            *colon = '\0';
            cJSON_AddItemToObject(o, "port", number_or_text(colon + 1));
        }
        cJSON_AddStringToObject(o, "host", rest);
    }
    else if (strcasecmp(kind, "TCP-SERVER") == 0)
    {
        cJSON_AddItemToObject(o, "port", number_or_text(rest));
    }
    else if (strcasecmp(kind, "SERIAL") == 0)
    {
        cJSON_AddStringToObject(o, "device", rest);
    }
    else
    {
        cJSON_AddStringToObject(o, "where", rest); /* a bad cable is refused first */
    }
    return o;
}

int sx_vm_form_text(const char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX], char *text, size_t n)
{
    if (values == NULL || text == NULL || n == 0)
    {
        return -1;
    }
    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
    {
        return -1;
    }
    bool ok = true;
    for (int f = 0; f < SX_VM_F_COUNT && ok; f++)
    {
        const char *v = values[f];
        if (memchr(v, '\0', SX_VM_FIELD_MAX) == NULL || strpbrk(v, "\r\n") != NULL)
        {
            ok = false;
            break;
        }
        const char *key = sx_vm_field_key((SxVmField)f);
        const bool many = f == SX_VM_F_DISKS || f == SX_VM_F_TERMINALS || f == SX_VM_F_HDLC ||
                          f == SX_VM_F_ETHERNET;
        char one[SX_VM_FIELD_MAX];
        if (!many)
        {
            if (f == SX_VM_F_COMMENT)
            {
                (void)snprintf(one, sizeof one, "%s", v); /* kept as typed */
            }
            else
            {
                trimmed(v, v + strlen(v), one, sizeof one);
            }
            if (one[0] == '\0')
            {
                continue;
            }
            const bool numeric = f == SX_VM_F_CPU_NUMBER || f == SX_VM_F_MEMORY;
            cJSON_AddItemToObject(root, key,
                                  numeric ? number_or_text(one) : cJSON_CreateString(one));
            continue;
        }
        cJSON *arr = NULL;
        const char *p = v;
        while (*p != '\0')
        {
            const char *end = strchr(p, ';');
            end = (end != NULL) ? end : p + strlen(p);
            trimmed(p, end, one, sizeof one);
            if (one[0] != '\0' && !(f == SX_VM_F_ETHERNET && strcasecmp(one, "NONE") == 0))
            {
                if (arr == NULL)
                {
                    arr = cJSON_AddArrayToObject(root, key);
                }
                cJSON_AddItemToArray(arr, entry((SxVmField)f, one));
            }
            p = (*end == ';') ? end + 1 : end;
        }
    }
    char *printed = ok ? cJSON_Print(root) : NULL;
    cJSON_Delete(root);
    if (printed == NULL)
    {
        return -1;
    }
    const size_t len = strlen(printed);
    if (len + 1 > n)
    {
        cJSON_free(printed);
        return -1;
    }
    memcpy(text, printed, len + 1);
    cJSON_free(printed);
    return (int)len;
}
