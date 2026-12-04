/*
 * vm_file.c - the virtual machine definition file (vm_file.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "vm_file.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define LINE 256 /* one line of a file; KEY= plus a 120-character value fits */

/* The keys, as bits for "seen"; DISK, TERMINAL and HDLC may repeat. */
enum
{
    K_NAME = 1u << 0,
    K_KIND = 1u << 1,
    K_CPU = 1u << 2,
    K_MEMORY = 1u << 3,
    K_DISK = 1u << 4,
    K_BOOT = 1u << 5,
    K_TERMINAL = 1u << 6,
    K_HDLC = 1u << 7,
    K_ETHERNET = 1u << 8,
    K_START = 1u << 9,
    K_STOP = 1u << 10,
    K_COMMENT = 1u << 11,
    K_REPEATS = K_DISK | K_TERMINAL | K_HDLC
};

static const struct
{
    const char *key;
    unsigned bit;
} KEYS[] = {{"NAME", K_NAME},         {"KIND", K_KIND},         {"CPU-NUMBER", K_CPU},
            {"MEMORY", K_MEMORY},     {"DISK", K_DISK},         {"BOOT", K_BOOT},
            {"TERMINAL", K_TERMINAL}, {"HDLC", K_HDLC},         {"ETHERNET", K_ETHERNET},
            {"START", K_START},       {"STOP", K_STOP},         {"COMMENT", K_COMMENT}};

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

/* A whole decimal number in [lo, hi] into out. */
static bool number(const char *s, long lo, long hi, long *out)
{
    if (s == NULL || !isdigit((unsigned char)s[0]) || strlen(s) > 9)
    {
        return false;
    }
    char *end = NULL;
    const long v = strtol(s, &end, 10);
    if (*end != '\0' || v < lo || v > hi)
    {
        return false;
    }
    *out = v;
    return true;
}

/* CONTROLLER.N.N: letters, a dot, digits, a dot, digits. Into out in capitals. */
static bool unit_ok(const char *s, size_t len, char *out)
{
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
    memcpy(out, s, len);
    out[len] = '\0';
    upper(out);
    return true;
}

/* Printable text with no comma at all, not empty, at most SX_VM_TEXT_MAX. */
static bool plain(const char *s)
{
    return s[0] != '\0' && strlen(s) <= SX_VM_TEXT_MAX && strchr(s, ',') == NULL;
}

/* "LINE,REST": the line number into line (0..max-1), rest after the comma. */
static const char *line_and(const char *v, unsigned max, unsigned *line)
{
    const char *comma = strchr(v, ',');
    if (comma == NULL || comma == v || (size_t)(comma - v) > 2)
    {
        return NULL;
    }
    char digits[3] = {0};
    memcpy(digits, v, (size_t)(comma - v));
    long n = 0;
    if (!number(digits, 0, (long)max - 1, &n))
    {
        return NULL;
    }
    *line = (unsigned)n;
    return comma + 1;
}

/* A cable as the file writes it into h. */
static bool cable(const char *c, SxVmHdlc *h)
{
    h->where[0] = '\0';
    if (strcasecmp(c, "NONE") == 0)
    {
        h->cable = SX_VM_CABLE_NONE;
        return true;
    }
    const char *colon = strchr(c, ':');
    if (colon == NULL || !plain(colon + 1))
    {
        return false;
    }
    const size_t klen = (size_t)(colon - c);
    const char *w = colon + 1;
    long port = 0;
    for (unsigned k = SX_VM_CABLE_VM; k <= SX_VM_CABLE_SERIAL; k++)
    {
        if (strlen(CABLE_NAMES[k]) != klen || strncasecmp(c, CABLE_NAMES[k], klen) != 0)
        {
            continue;
        }
        bool ok = false;
        if (k == SX_VM_CABLE_VM)
        {
            /* NAME.LINE, the line 0..3 */
            const char *dot = strrchr(w, '.');
            char name[SX_VM_NAME_MAX + 1];
            const size_t nlen = (dot != NULL) ? (size_t)(dot - w) : 0;
            ok = dot != NULL && nlen > 0 && nlen <= SX_VM_NAME_MAX &&
                 number(dot + 1, 0, SX_VM_HDLC_MAX - 1, &port);
            if (ok)
            {
                memcpy(name, w, nlen);
                name[nlen] = '\0';
                ok = sx_vm_name_ok(name);
            }
        }
        else if (k == SX_VM_CABLE_TCP_CLIENT)
        {
            const char *pc = strrchr(w, ':');
            ok = pc != NULL && pc != w && number(pc + 1, 1, 65535, &port);
        }
        else if (k == SX_VM_CABLE_TCP_SERVER)
        {
            ok = number(w, 1, 65535, &port);
        }
        else
        {
            ok = true; /* SERIAL: a device name as the host knows it */
        }
        if (!ok)
        {
            return false;
        }
        h->cable = (SxVmCable)k;
        (void)snprintf(h->where, sizeof h->where, "%s", w);
        if (k == SX_VM_CABLE_VM)
        {
            upper(h->where);
        }
        return true;
    }
    return false;
}

void sx_vm_cable_text(const SxVmHdlc *h, char *out, size_t n)
{
    if (h == NULL || out == NULL || n == 0)
    {
        return;
    }
    if (h->cable == SX_VM_CABLE_NONE || (unsigned)h->cable > SX_VM_CABLE_SERIAL)
    {
        (void)snprintf(out, n, "NONE");
        return;
    }
    (void)snprintf(out, n, "%s:%s", CABLE_NAMES[h->cable], h->where);
}

/* ---- reading ---- */

typedef enum
{
    BAD_VALUE = 0,
    BAD_TWICE,     /* a key that may not repeat */
    BAD_UNKNOWN,
    BAD_UNIT_TWICE,
    BAD_LINE_TWICE,
    BAD_TOO_MANY
} Bad;

/* One line KEY=VALUE into d. 0, or -1 with why. */
static int take_line(const char *line, SxVmDef *d, unsigned *seen, char *why, size_t whyn)
{
    const char *eq = strchr(line, '=');
    unsigned bit = 0;
    const char *key = "";
    for (size_t i = 0; eq != NULL && i < sizeof KEYS / sizeof KEYS[0]; i++)
    {
        const size_t n = strlen(KEYS[i].key);
        if ((size_t)(eq - line) == n && strncasecmp(line, KEYS[i].key, n) == 0)
        {
            bit = KEYS[i].bit;
            key = KEYS[i].key;
        }
    }
    const char *v = (eq != NULL) ? eq + 1 : "";
    Bad bad = BAD_VALUE;
    bool ok = false;
    long n = 0;
    if (bit == 0)
    {
        bad = BAD_UNKNOWN;
    }
    else if ((*seen & bit) != 0u && (bit & K_REPEATS) == 0u)
    {
        bad = BAD_TWICE;
    }
    else if (bit == K_NAME)
    {
        ok = sx_vm_name_ok(v);
        if (ok)
        {
            (void)snprintf(d->name, sizeof d->name, "%s", v);
            upper(d->name);
        }
    }
    else if (bit == K_KIND)
    {
        for (size_t k = 0; k < sizeof KIND_NAMES / sizeof KIND_NAMES[0]; k++)
        {
            if (strcasecmp(v, KIND_NAMES[k]) == 0)
            {
                d->kind = (SxVmKind)k;
                ok = true;
            }
        }
    }
    else if (bit == K_CPU)
    {
        ok = number(v, 0, 65535, &n);
        d->cpu_number = ok ? n : -1;
    }
    else if (bit == K_MEMORY)
    {
        ok = number(v, 1, SX_VM_MEMORY_MAX, &n);
        d->memory = ok ? (unsigned)n : 0u;
    }
    else if (bit == K_DISK)
    {
        const char *comma = strchr(v, ',');
        SxVmDisk disk;
        ok = comma != NULL && unit_ok(v, (size_t)(comma - v), disk.unit) && plain(comma + 1);
        if (ok && d->disk_count >= SX_VM_DISKS_MAX)
        {
            ok = false;
            bad = BAD_TOO_MANY;
        }
        for (size_t i = 0; ok && i < d->disk_count; i++)
        {
            if (strcmp(d->disks[i].unit, disk.unit) == 0)
            {
                ok = false;
                bad = BAD_UNIT_TWICE;
            }
        }
        if (ok)
        {
            (void)snprintf(disk.image, sizeof disk.image, "%s", comma + 1);
            d->disks[d->disk_count++] = disk;
        }
    }
    else if (bit == K_BOOT)
    {
        ok = unit_ok(v, strlen(v), d->boot);
    }
    else if (bit == K_TERMINAL)
    {
        SxVmTerminal t = {0};
        const char *type = line_and(v, SX_VM_LINES_MAX, &t.line);
        ok = type != NULL && (strcasecmp(type, "TDV2200") == 0 || strcasecmp(type, "VT100") == 0);
        t.vt100 = ok && strcasecmp(type, "VT100") == 0;
        if (ok && d->terminal_count >= SX_VM_TERMINALS_MAX)
        {
            ok = false;
            bad = BAD_TOO_MANY;
        }
        for (size_t i = 0; ok && i < d->terminal_count; i++)
        {
            if (d->terminals[i].line == t.line)
            {
                ok = false;
                bad = BAD_LINE_TWICE;
            }
        }
        if (ok)
        {
            d->terminals[d->terminal_count++] = t;
        }
    }
    else if (bit == K_HDLC)
    {
        SxVmHdlc h = {0};
        const char *c = line_and(v, SX_VM_HDLC_MAX, &h.line);
        ok = c != NULL && cable(c, &h);
        for (size_t i = 0; ok && i < d->hdlc_count; i++)
        {
            if (d->hdlc[i].line == h.line)
            {
                ok = false;
                bad = BAD_LINE_TWICE;
            }
        }
        if (ok) /* lines 0..3, none twice: never more than SX_VM_HDLC_MAX */
        {
            d->hdlc[d->hdlc_count++] = h;
        }
    }
    else if (bit == K_ETHERNET)
    {
        if (strcasecmp(v, "NONE") == 0)
        {
            d->ethernet[0] = '\0';
            ok = true;
        }
        else if (strncasecmp(v, "SWITCH:", 7) == 0 && sx_vm_name_ok(v + 7))
        {
            (void)snprintf(d->ethernet, sizeof d->ethernet, "%s", v + 7);
            upper(d->ethernet);
            ok = true;
        }
    }
    else if (bit == K_START)
    {
        ok = strcasecmp(v, "MANUAL") == 0 || strcasecmp(v, "AUTOMATIC") == 0;
        d->start = (strcasecmp(v, "AUTOMATIC") == 0) ? SX_VM_START_AUTOMATIC : SX_VM_START_MANUAL;
    }
    else if (bit == K_STOP)
    {
        ok = strcasecmp(v, "ASK") == 0 || strcasecmp(v, "POWER-OFF") == 0;
        d->stop = (strcasecmp(v, "POWER-OFF") == 0) ? SX_VM_STOP_POWER_OFF : SX_VM_STOP_ASK;
    }
    else /* K_COMMENT */
    {
        ok = strlen(v) <= SX_VM_TEXT_MAX;
        (void)snprintf(d->comment, sizeof d->comment, "%s", ok ? v : "");
    }
    if (!ok)
    {
        static const char *const SAY[] = {"a bad value",      "a key twice",     "an unknown key",
                                          "the unit twice",   "the line twice",  ""};
        if (bad == BAD_TOO_MANY)
        {
            (void)snprintf(why, whyn, "more than %d %s lines: %s",
                           (bit == K_DISK) ? SX_VM_DISKS_MAX : SX_VM_TERMINALS_MAX, key, line);
        }
        else
        {
            (void)snprintf(why, whyn, "%s: %s", SAY[bad], line);
        }
        return -1;
    }
    *seen |= bit;
    return 0;
}

int sx_vm_text(const char *text, size_t n, SxVmDef *out, char *why, size_t whyn)
{
    if (text == NULL || out == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    if (n > SX_VM_FILE_MAX)
    {
        (void)snprintf(why, whyn, "the file is longer than %d bytes", SX_VM_FILE_MAX);
        return -1;
    }
    SxVmDef *dp = calloc(1, sizeof *dp); /* large for a stack; out only changes when taken */
    if (dp == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    dp->cpu_number = -1;
    unsigned seen = 0;
    char line[LINE];
    size_t len = 0;
    int rc = 0;
    for (size_t i = 0; i <= n && rc == 0; i++)
    {
        const char c = (i < n) ? (char)((unsigned char)text[i] & 0x7Fu) : '\n'; /* parity off */
        if (c != '\r' && c != '\n')
        {
            if (c < ' ' || c > '~' || len + 1 >= sizeof line)
            {
                (void)snprintf(why, whyn, "a line is too long or not text");
                rc = -1;
            }
            line[len++] = c;
            continue;
        }
        line[len] = '\0';
        if (len != 0 && take_line(line, dp, &seen, why, whyn) != 0)
        {
            rc = -1;
        }
        len = 0;
    }
    if (rc == 0 && (seen & (K_NAME | K_KIND)) != (K_NAME | K_KIND))
    {
        (void)snprintf(why, whyn, "%s is missing", ((seen & K_NAME) == 0u) ? "NAME" : "KIND");
        rc = -1;
    }
    if (rc == 0 && dp->boot[0] != '\0')
    {
        bool found = false;
        for (size_t i = 0; i < dp->disk_count; i++)
        {
            found = found || strcmp(dp->disks[i].unit, dp->boot) == 0;
        }
        if (!found)
        {
            (void)snprintf(why, whyn, "BOOT=%s is not one of the DISK units", dp->boot);
            rc = -1;
        }
    }
    if (rc == 0)
    {
        *out = *dp;
    }
    free(dp);
    return rc;
}

/* ---- writing ---- */

/* Add printf text at *used; false when it does not fit. */
static bool add(char *text, size_t n, size_t *used, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

static bool add(char *text, size_t n, size_t *used, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int w = vsnprintf(text + *used, n - *used, fmt, ap);
    va_end(ap);
    if (w < 0 || (size_t)w >= n - *used)
    {
        return false;
    }
    *used += (size_t)w;
    return true;
}

int sx_vm_format(const SxVmDef *d, char *text, size_t n)
{
    if (d == NULL || text == NULL || n == 0)
    {
        return -1;
    }
    size_t u = 0;
    bool ok = add(text, n, &u, "NAME=%s\r\nKIND=%s\r\n", d->name, sx_vm_kind_name(d->kind));
    if (ok && d->cpu_number >= 0)
    {
        ok = add(text, n, &u, "CPU-NUMBER=%ld\r\n", d->cpu_number);
    }
    if (ok && d->memory != 0u)
    {
        ok = add(text, n, &u, "MEMORY=%u\r\n", d->memory);
    }
    for (size_t i = 0; ok && i < d->disk_count && i < SX_VM_DISKS_MAX; i++)
    {
        ok = add(text, n, &u, "DISK=%s,%s\r\n", d->disks[i].unit, d->disks[i].image);
    }
    if (ok && d->boot[0] != '\0')
    {
        ok = add(text, n, &u, "BOOT=%s\r\n", d->boot);
    }
    for (size_t i = 0; ok && i < d->terminal_count && i < SX_VM_TERMINALS_MAX; i++)
    {
        ok = add(text, n, &u, "TERMINAL=%u,%s\r\n", d->terminals[i].line,
                 d->terminals[i].vt100 ? "VT100" : "TDV2200");
    }
    for (size_t i = 0; ok && i < d->hdlc_count && i < SX_VM_HDLC_MAX; i++)
    {
        char c[SX_VM_TEXT_MAX + 16];
        sx_vm_cable_text(&d->hdlc[i], c, sizeof c);
        ok = add(text, n, &u, "HDLC=%u,%s\r\n", d->hdlc[i].line, c);
    }
    if (ok)
    {
        ok = (d->ethernet[0] != '\0') ? add(text, n, &u, "ETHERNET=SWITCH:%s\r\n", d->ethernet)
                                      : add(text, n, &u, "ETHERNET=NONE\r\n");
    }
    if (ok)
    {
        ok = add(text, n, &u, "START=%s\r\nSTOP=%s\r\n",
                 (d->start == SX_VM_START_AUTOMATIC) ? "AUTOMATIC" : "MANUAL",
                 (d->stop == SX_VM_STOP_POWER_OFF) ? "POWER-OFF" : "ASK");
    }
    if (ok && d->comment[0] != '\0')
    {
        ok = add(text, n, &u, "COMMENT=%s\r\n", d->comment);
    }
    if (!ok)
    {
        text[0] = '\0';
        return -1;
    }
    return (int)u;
}

/* ---- the files ---- */

/* "<root>/SINTRANX/vms" into out; 0, or -1 when it does not fit. */
static int dir_path(const char *root, char *out, size_t n)
{
    const int w = snprintf(out, n, "%s/%s", root, SX_VM_DIR);
    return (w < 0 || (size_t)w >= n) ? -1 : 0;
}

/* "<root>/SINTRANX/vms/NAME.VM" with NAME in capitals; 0, or -1. */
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
    char path[1100];
    if (!sx_vm_name_ok(name))
    {
        (void)snprintf(why, whyn, "%s is not a machine name (1 to 16 letters, digits or -)",
                       (name != NULL) ? name : "");
        return -1;
    }
    if (file_path(root, name, path, sizeof path) != 0)
    {
        (void)snprintf(why, whyn, "the path is too long");
        return -1;
    }
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
    {
        (void)snprintf(why, whyn, (errno == ENOENT) ? "no machine %s" : "%s cannot be read",
                       name);
        return -1;
    }
    char *b = malloc(SX_VM_FILE_MAX + 1); /* one byte more than a file may hold: too long */
    size_t got = 0;
    if (b != NULL)
    {
        got = fread(b, 1, SX_VM_FILE_MAX + 1, fp);
    }
    (void)fclose(fp);
    if (b == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    SxVmDef d;
    char fault[256] = "";
    int rc = sx_vm_text(b, got, &d, fault, sizeof fault);
    free(b);
    if (rc != 0)
    {
        (void)snprintf(why, whyn, "%.16s.VM is refused: %s", name, fault);
        return -1;
    }
    if (strcasecmp(d.name, name) != 0)
    {
        (void)snprintf(why, whyn, "%.16s.VM is refused: it says NAME=%s", name, d.name);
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
    if ((mkdir(top, 0755) != 0 && errno != EEXIST) || (mkdir(dir, 0755) != 0 && errno != EEXIST))
    {
        (void)snprintf(why, whyn, "the folder %s cannot be made", SX_VM_DIR);
        return -1;
    }
    char text[SX_VM_FILE_MAX];
    const int n = sx_vm_format(d, text, sizeof text);
    if (n < 0)
    {
        (void)snprintf(why, whyn, "the definition does not fit in %d bytes", SX_VM_FILE_MAX);
        return -1;
    }
    FILE *fp = fopen(tmp, "wb");
    if (fp == NULL)
    {
        (void)snprintf(why, whyn, "%s.VM cannot be written", d->name);
        return -1;
    }
    const size_t put = fwrite(text, 1, (size_t)n, fp);
    const int closed = fclose(fp);
    if (put != (size_t)n || closed != 0 || rename(tmp, path) != 0)
    {
        (void)remove(tmp);
        (void)snprintf(why, whyn, "%s.VM cannot be written", d->name);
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
    if (remove(path) != 0)
    {
        (void)snprintf(why, whyn, (errno == ENOENT) ? "no machine %s" : "%s cannot be deleted",
                       name);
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
            continue; /* not NAME.VM (NAME.VM.new has more after the type) */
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
        "NAME", "KIND",     "CPU-NUMBER", "MEMORY", "DISK",  "BOOT",
        "TERMINAL", "HDLC", "ETHERNET",   "START",  "STOP",  "COMMENT"};
    return ((unsigned)f < SX_VM_F_COUNT) ? K[f] : "";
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
    (void)snprintf(values[SX_VM_F_NAME], SX_VM_FIELD_MAX, "%s", d->name);
    (void)snprintf(values[SX_VM_F_KIND], SX_VM_FIELD_MAX, "%s", sx_vm_kind_name(d->kind));
    if (d->cpu_number >= 0)
    {
        (void)snprintf(values[SX_VM_F_CPU_NUMBER], SX_VM_FIELD_MAX, "%ld", d->cpu_number);
    }
    if (d->memory != 0u)
    {
        (void)snprintf(values[SX_VM_F_MEMORY], SX_VM_FIELD_MAX, "%u", d->memory);
    }
    size_t u = 0;
    for (size_t i = 0; i < d->disk_count; i++)
    {
        (void)add(values[SX_VM_F_DISKS], SX_VM_FIELD_MAX, &u, "%s%s,%s", (i > 0) ? "; " : "",
                  d->disks[i].unit, d->disks[i].image);
    }
    (void)snprintf(values[SX_VM_F_BOOT], SX_VM_FIELD_MAX, "%s", d->boot);
    u = 0;
    for (size_t i = 0; i < d->terminal_count; i++)
    {
        (void)add(values[SX_VM_F_TERMINALS], SX_VM_FIELD_MAX, &u, "%s%u,%s", (i > 0) ? "; " : "",
                  d->terminals[i].line, d->terminals[i].vt100 ? "VT100" : "TDV2200");
    }
    u = 0;
    for (size_t i = 0; i < d->hdlc_count; i++)
    {
        char c[SX_VM_TEXT_MAX + 16];
        sx_vm_cable_text(&d->hdlc[i], c, sizeof c);
        (void)add(values[SX_VM_F_HDLC], SX_VM_FIELD_MAX, &u, "%s%u,%s", (i > 0) ? "; " : "",
                  d->hdlc[i].line, c);
    }
    if (d->ethernet[0] != '\0')
    {
        (void)snprintf(values[SX_VM_F_ETHERNET], SX_VM_FIELD_MAX, "SWITCH:%s", d->ethernet);
    }
    else
    {
        (void)snprintf(values[SX_VM_F_ETHERNET], SX_VM_FIELD_MAX, "NONE");
    }
    (void)snprintf(values[SX_VM_F_START], SX_VM_FIELD_MAX, "%s",
                   (d->start == SX_VM_START_AUTOMATIC) ? "AUTOMATIC" : "MANUAL");
    (void)snprintf(values[SX_VM_F_STOP], SX_VM_FIELD_MAX, "%s",
                   (d->stop == SX_VM_STOP_POWER_OFF) ? "POWER-OFF" : "ASK");
    (void)snprintf(values[SX_VM_F_COMMENT], SX_VM_FIELD_MAX, "%s", d->comment);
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

int sx_vm_form_text(const char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX], char *text, size_t n)
{
    if (values == NULL || text == NULL || n == 0)
    {
        return -1;
    }
    size_t u = 0;
    text[0] = '\0';
    for (int f = 0; f < SX_VM_F_COUNT; f++)
    {
        const char *v = values[f];
        if (memchr(v, '\0', SX_VM_FIELD_MAX) == NULL || strpbrk(v, "\r\n") != NULL)
        {
            return -1;
        }
        const bool repeats = f == SX_VM_F_DISKS || f == SX_VM_F_TERMINALS || f == SX_VM_F_HDLC;
        const char *p = v;
        do
        {
            const char *end = repeats ? strchr(p, ';') : NULL;
            if (end == NULL)
            {
                end = p + strlen(p);
            }
            char one[SX_VM_FIELD_MAX];
            if (f == SX_VM_F_COMMENT)
            {
                (void)snprintf(one, sizeof one, "%s", p); /* kept as typed */
            }
            else
            {
                trimmed(p, end, one, sizeof one);
            }
            if (one[0] != '\0' &&
                !add(text, n, &u, "%s=%s\r\n", sx_vm_field_key((SxVmField)f), one))
            {
                return -1;
            }
            p = (*end == ';') ? end + 1 : end;
        } while (*p != '\0');
    }
    return (int)u;
}
