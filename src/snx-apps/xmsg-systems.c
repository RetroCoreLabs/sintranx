/*
 * xmsg-systems.c - XMSG-SYSTEMS:SNX, a .snx program with a window: the XMSG systems this machine
 * knows and the routes to them, as a table that can be refreshed and sorted by any column.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Built by build-snx-apps.sh (this folder) with wasi-sdk, no C library: a WebAssembly module that
 * imports only the door snx.mon_call and exports _start and its memory (libwasmvm
 * src/docs/snx-format.md B.3, B.4).
 *
 * The data comes the way a real program gets it: XMSG letters to the local XROUT through the
 * ND-500 XMSG monitor call 513B, the same letters the real COSMOS programs send.
 *   - Systems: the XSGNI walk (XROUT service 69) of the real COS-CONN-TO-E02's C-T: LIST-SYSTEMS
 *     (nd-lang docs/measurements/xmsg-command-lane2-2026-12-09.md section 5): from 0/0, each row's
 *     system and port + 1 the next question; a row with port word 1 is a system name; the end is
 *     01 02 00 00.
 *   - Status: the same LIST-SYSTEMS's secure XSLET to *TADADM on the system with parameter 4 = 1
 *     (section 5 item 3): returned with byte 1 = 0Ch (XRNRO) printed "UNAVAIL.", 2Eh (XRNCO)
 *     printed empty. Any other answer is shown as its number; no answer at all as "no answer".
 *     The local system is not asked: its row is marked LOCAL from the route walk below.
 *   - Routes: the XSGSY walk (XROUT service 75, "get routing info for system N"), measured on lane
 *     2 (nd-lang docs/measurements/xmsg-xsgsy-lane2-2026-12-09.md): ask N, the answer is the first
 *     system at or above N with routing, its type (4 local, 2 via a relay) and the via system;
 *     N := that system + 1; all zeros is the end.
 * Changes, only for the user SYSTEM (MON 143B for the user index, 214B for its name): as the real
 * XMSG-COMMAND (210373M) on lane 2 does them (nd-lang docs/measurements/xmsg-command-lane2-2026-12-09.md
 * sections 4 and 8): DEFINE-REMOTE-NAME is XSDRN (-1 the name, 2 the number); DEFINE-SYSTEM-ROUTE
 * looks both names up with XSGIN and sends XSDSY (1 the system, 2 the via system); REMOVE-SYSTEM
 * looks the name up and sends XSDSY with parameter 1 only, which removes the route (the name stays:
 * XMSG-COMMAND has no command that removes a name). The refusals are XROUT's answers, shown with
 * XMSG-COMMAND's texts. Another user gets the tables only: on lane 2 XMSG-COMMAND run by a user
 * who is not SYSTEM answered "** Command not recognised **" to every DEFINE- and REMOVE- command.
 * "Save as mode file" writes the tables as XMSG-COMMAND lines (the form of the sintranx guide's
 * XMSG-STARTEX:MODE) with MON 50B, 2B and 43B.
 * The window: MON 175B, sintranx's window call (src/docs/window-call-design.md), ND-500 form: the
 * request block's address is the call's one operand.
 */
#include <stdint.h>

/* ---- The door ---------------------------------------------------------------------------- */

__attribute__((import_module("snx"), import_name("mon_call"))) int32_t snx_mon_call(uint32_t base,
                                                                                     uint32_t record);

/* clang may call these for struct copies and clears; there is no C library. */
void *memset(void *d, int c, unsigned long n)
{
    uint8_t *p = d;
    for (unsigned long i = 0; i < n; i++)
    {
        p[i] = (uint8_t)c;
    }
    return d;
}

void *memcpy(void *d, const void *s, unsigned long n)
{
    uint8_t *p = d;
    const uint8_t *q = s;
    for (unsigned long i = 0; i < n; i++)
    {
        p[i] = q[i];
    }
    return d;
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static uint32_t get32(const uint8_t *p)
{
    return (get16(p) << 16) | get16(p + 2);
}

static uint32_t addr(const void *p)
{
    return (uint32_t)(uintptr_t)p;
}

/* The call record (snx-format.md B.3): header size 16, call number, W1, flags; then the ND-500
 * CALL block: the count and the operand addresses. Base 0: a program address is a memory offset. */
static uint8_t record[16 + 4 + 4 * 8];

/* One monitor call; returns W1 after it. */
static uint32_t mon(uint32_t number, uint32_t count, const uint32_t *ops)
{
    put32(record, 16u);
    put32(record + 4, number);
    put32(record + 8, 0u);
    put32(record + 12, 0u);
    put32(record + 16, count);
    for (uint32_t i = 0; i < count; i++)
    {
        put32(record + 20 + 4 * i, ops[i]);
    }
    (void)snx_mon_call(0u, addr(record));
    return get32(record + 8);
}

static void program_end(void)
{
    (void)mon(0u, 0u, 0);
}

/* ---- MON 175B, the window call --------------------------------------------------------------- */

enum
{
    MON_WINDOW = 0175,
    F_OPEN_WINDOW = 0100,
    F_CLOSE_WINDOW = 0101,
    F_GET_TEXT = 0205,
    K_FIELD = 8,
    E_FIELD_ENTER = 13,
    W_QUESTION = 16, /* OPEN-WINDOW flag bit 4: the program's question box */
    F_CREATE = 0200,
    F_SET_TEXT = 0204,
    F_INSERT_ROW = 0210,
    F_REMOVE_ROWS = 0211,
    F_SET_PROPERTY = 0202,
    F_GET_PROPERTY = 0203,
    F_WAIT = 0300,
    K_LABEL = 1,
    K_BUTTON = 2,
    K_LIST = 9,
    E_CLICK = 1,
    E_CLOSE = 2,
    E_KEY = 3,
    P_ROWS = 0104,
    P_CHOSEN = 9,
    ST_NO_EVENT = -6
};

static uint8_t blk[64];

/* Fill the header of a request block of size bytes for function f; the fields follow at 16. */
static uint8_t *block(uint32_t f, uint32_t size)
{
    memset(blk, 0, sizeof blk);
    put16(blk, f);
    put16(blk + 2, 1u);
    put32(blk + 4, size);
    return blk;
}

/* Make the call; returns the status in the block (0 or a negative error). */
static int win(void)
{
    const uint32_t op = addr(blk);
    (void)mon(MON_WINDOW, 1u, &op);
    const uint32_t st = get16(blk + 8);
    return (st >= 0x8000u) ? (int)st - 0x10000 : (int)st;
}

static uint32_t text_len(const char *s)
{
    uint32_t n = 0;
    while (s[n] != '\0')
    {
        n++;
    }
    return n;
}

static uint32_t open_window_flags(uint32_t w, uint32_t h, uint32_t flags, const char *title)
{
    uint8_t *b = block(F_OPEN_WINDOW, 36u);
    put16(b + 16, w);
    put16(b + 18, h);
    put16(b + 20, flags);
    put32(b + 24, addr(title));
    put16(b + 28, text_len(title));
    return (win() == 0) ? get32(blk + 32) : 0u;
}

static uint32_t open_window(uint32_t w, uint32_t h, const char *title)
{
    return open_window_flags(w, h, 0u, title);
}

static void close_window(uint32_t w)
{
    uint8_t *b = block(F_CLOSE_WINDOW, 20u);
    put32(b + 16, w);
    (void)win();
}

/* The text of a field into out (room bytes with the ending 0), upper case, blanks taken out. */
static void get_text(uint32_t element, char *out, uint32_t room)
{
    static char raw[64];
    uint8_t *b = block(F_GET_TEXT, 28u);
    put32(b + 16, element);
    put32(b + 20, addr(raw));
    put16(b + 24, sizeof raw);
    uint32_t n = (win() == 0) ? get16(blk + 26) : 0u;
    if (n > sizeof raw)
    {
        n = sizeof raw;
    }
    uint32_t o = 0;
    for (uint32_t i = 0; i < n && o + 1u < room; i++)
    {
        char c = raw[i];
        if (c == ' ')
        {
            continue;
        }
        if (c >= 'a' && c <= 'z')
        {
            c = (char)(c - 'a' + 'A');
        }
        out[o++] = c;
    }
    out[o] = '\0';
}

static uint32_t create(uint32_t kind, uint32_t parent, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                       const char *text)
{
    uint8_t *b = block(F_CREATE, 44u);
    put16(b + 16, kind);
    put32(b + 20, parent);
    put16(b + 24, x);
    put16(b + 26, y);
    put16(b + 28, w);
    put16(b + 30, h);
    if (text != 0)
    {
        put32(b + 32, addr(text));
        put16(b + 36, text_len(text));
    }
    return (win() == 0) ? get32(blk + 40) : 0u;
}

static void set_text(uint32_t element, const char *text)
{
    uint8_t *b = block(F_SET_TEXT, 28u);
    put32(b + 16, element);
    put32(b + 20, addr(text));
    put16(b + 24, text_len(text));
    (void)win();
}

static int32_t get_property(uint32_t element, uint32_t number)
{
    uint8_t *b = block(F_GET_PROPERTY, 28u);
    put32(b + 16, element);
    put16(b + 20, number);
    return (win() == 0) ? (int32_t)get32(blk + 24) : -1;
}

static void set_property(uint32_t element, uint32_t number, uint32_t value)
{
    uint8_t *b = block(F_SET_PROPERTY, 28u);
    put32(b + 16, element);
    put16(b + 20, number);
    put32(b + 24, value);
    (void)win();
}

static void list_clear(uint32_t list)
{
    const int32_t rows = get_property(list, P_ROWS);
    if (rows > 0)
    {
        uint8_t *b = block(F_REMOVE_ROWS, 28u);
        put32(b + 16, list);
        put32(b + 20, 0u);
        put32(b + 24, (uint32_t)rows);
        (void)win();
    }
}

static void list_add(uint32_t list, uint32_t row, const char *text)
{
    uint8_t *b = block(F_INSERT_ROW, 32u);
    put32(b + 16, list);
    put32(b + 20, row);
    put32(b + 24, addr(text));
    put16(b + 28, text_len(text));
    (void)win();
}

typedef struct
{
    uint32_t kind;
    uint32_t window;
    uint32_t element;
    uint32_t key;
    uint32_t character;
} Event;

/* Wait for an event of the kinds in mask (0: all) for at most ms (-1: no limit). 1 got one, 0 not. */
static int wait_event(int32_t ms, uint32_t mask, Event *e)
{
    uint8_t *b = block(F_WAIT, 56u);
    put32(b + 16, (uint32_t)ms);
    put32(b + 20, mask);
    if (win() != 0)
    {
        return 0;
    }
    const uint8_t *r = blk + 24;
    e->kind = get16(r);
    e->window = get32(r + 4);
    e->element = get32(r + 8);
    e->key = get16(r + 18);
    e->character = get16(r + 20);
    return 1;
}

/* ---- XMSG: letters to the local XROUT (MON 513B, the ND-500 XMSG call) ----------------------- */

enum
{
    MON_XMSG = 0513,
    MON_XMSG_W =
        0512, /* XFWRI goes through 512B, as the real XMP-500-B02 XMPFWRI (runtime/xmp_snx.c) */
    XFGET = 2,
    XFREL = 3,
    XFREA = 6,
    XFWRI = 7,
    XFOPN = 10,
    XFPRV = 30,
    XFSND = 12,
    XFRCV = 13,
    /* XFSND to XROUT as the real programs send their letters: T 023014B on the ND-100
     * (XFSEC, XFROU, XFRRO; nd-lang probes MONZI, MONZK). */
    SEND_XROUT = 023000,
    XFWTF = 0100000, /* XFRCV: wait for the answer (the real C-T's XFRCV waits) */
    XMSG_OK = 1
};

static uint32_t c_fn, c_a, c_b, c_c, c_d;
static uint32_t xport;
static uint8_t letter[128];
static uint8_t back[128];

static uint32_t xmsg(uint32_t mon_no, uint32_t fn, uint32_t n, const uint32_t *more)
{
    uint32_t ops[6];
    put32((uint8_t *)&c_fn, fn); /* operands are big-endian in memory, as the door reads them */
    ops[0] = addr(&c_fn);
    for (uint32_t i = 0; i < n; i++)
    {
        ops[1 + i] = more[i];
    }
    return mon(mon_no, 1u + n, ops);
}

/* XFPRV with A -1, before XFOPN, as XMSG-COMMAND does it: XROUT answers XSDRN (DEFINE-REMOTE-NAME,
 * the Add system dialog) only for a privileged port and gives any other XRPRV 10 (ndmonlib
 * mon_xmsg.h mon_xmsg_set_privileged; nd-lang probes MONZL and MONZM on lane 2,
 * docs/measurements/xsdrn-take-away-lane2-2026-12-13.md). XFPRV is refused (XEPVR) to a user other
 * than SYSTEM; the program is for SYSTEM only. Returns 1 when XFPRV answered 1. */
static int xmsg_privileged(void)
{
    const uint32_t ops[3] = {addr(&c_a), addr(&c_b), addr(&c_c)};
    put32((uint8_t *)&c_a, 0xFFFFu); /* A -1 (TADADM's and XMSG-COMMAND's form) */
    put32((uint8_t *)&c_b, 0u);
    put32((uint8_t *)&c_c, 0u);
    return xmsg(MON_XMSG, XFPRV, 3u, ops) == XMSG_OK;
}

/* XFOPN: one port for the program's life. */
static int xmsg_open(void)
{
    const uint32_t ops[1] = {addr(&c_a)};
    if (!xmsg_privileged())
    {
        return 0;
    }
    put32((uint8_t *)&c_a, 0u);
    if (xmsg(MON_XMSG, XFOPN, 1u, ops) != XMSG_OK)
    {
        return 0;
    }
    xport = get32((const uint8_t *)&c_a);
    return 1;
}

/* Send letter[0..n) to XROUT and read its answer into back. Returns the answer's length, 0 none. */
static uint32_t ask_xrout(uint32_t n)
{
    uint32_t ops[4];
    /* XFGET 2000B bytes, as the probes and COS-CONN-TO-E02 take. */
    put32((uint8_t *)&c_a, 02000u);
    ops[0] = addr(&c_a);
    ops[1] = addr(&c_b);
    if (xmsg(MON_XMSG, XFGET, 2u, ops) != XMSG_OK)
    {
        return 0;
    }
    /* XFWRI (count, address, displacement 0, written) */
    put32((uint8_t *)&c_a, n);
    put32((uint8_t *)&c_c, 0u);
    ops[0] = addr(&c_a);
    ops[1] = addr(letter);
    ops[2] = addr(&c_c);
    ops[3] = addr(&c_d);
    if (xmsg(MON_XMSG_W, XFWRI, 4u, ops) != XMSG_OK)
    {
        return 0;
    }
    /* XFSND (magic 0, port) */
    put32((uint8_t *)&c_a, 0u);
    put32((uint8_t *)&c_b, xport);
    ops[0] = addr(&c_a);
    ops[1] = addr(&c_b);
    if (xmsg(MON_XMSG, XFSND | SEND_XROUT, 2u, ops) != XMSG_OK)
    {
        return 0;
    }
    /* XFRCV with wait on the port; W1 > 0 is the message type */
    uint32_t rops[5];
    put32((uint8_t *)&c_a, xport);
    rops[0] = addr(&c_a);
    rops[1] = addr(&c_b);
    rops[2] = addr(&c_c);
    rops[3] = addr(&c_d);
    static uint32_t type;
    rops[4] = addr(&type);
    const uint32_t got = xmsg(MON_XMSG, XFRCV | XFWTF, 5u, rops);
    if ((int32_t)got <= 0)
    {
        return 0;
    }
    /* XFREA 4 bytes first for the length, then the whole letter */
    memset(back, 0, sizeof back);
    put32((uint8_t *)&c_a, 4u);
    put32((uint8_t *)&c_c, 0u);
    ops[0] = addr(&c_a);
    ops[1] = addr(back);
    ops[2] = addr(&c_c);
    ops[3] = addr(&c_d);
    if (xmsg(MON_XMSG, XFREA, 4u, ops) != XMSG_OK)
    {
        return 0;
    }
    uint32_t len = 4u + get16(back + 2);
    if (len > sizeof back)
    {
        len = sizeof back;
    }
    put32((uint8_t *)&c_a, len);
    if (xmsg(MON_XMSG, XFREA, 4u, ops) != XMSG_OK)
    {
        return 0;
    }
    /* XFREL of the current message (-1) */
    put32((uint8_t *)&c_a, 0xFFFFFFFFu);
    ops[0] = addr(&c_a);
    (void)xmsg(MON_XMSG, XFREL, 1u, ops);
    return len;
}

/* A letter's parameter `code` (1..: positive, 0xFE: -2, 0xFF: -1): its bytes and length. */
static const uint8_t *param(uint32_t len, uint8_t code, uint32_t *n)
{
    uint32_t at = 4u;
    while (at + 2u <= len)
    {
        const uint8_t c = back[at];
        const uint32_t l = back[at + 1u];
        if (c == code)
        {
            *n = l;
            return back + at + 2u;
        }
        at += 2u + l + (l & 1u);
    }
    *n = 0;
    return 0;
}

/* ---- The tables ---------------------------------------------------------------------------- */

#define MAX_ROWS 64
#define NAME_MAX 16

typedef struct
{
    uint32_t number;
    char name[NAME_MAX + 1];
    char status[16];
} System;

typedef struct
{
    uint32_t system;
    uint32_t via;
} Route;

static System systems[MAX_ROWS];
static uint32_t nsystems;
static Route routes[MAX_ROWS];
static uint32_t nroutes;
static uint32_t local_number;

static void copy_text(char *to, const uint8_t *from, uint32_t n, uint32_t room)
{
    uint32_t i = 0;
    for (; i < n && i + 1u < room; i++)
    {
        const uint8_t c = from[i];
        to[i] = (c >= 32u && c < 127u) ? (char)c : '?';
    }
    to[i] = '\0';
}

static void read_systems(void)
{
    uint32_t sys = 0, port = 0;
    nsystems = 0;
    for (int guard = 0; guard < 512 && nsystems < MAX_ROWS; guard++)
    {
        const uint8_t q[10] = {0, 0105, 0, 6, 1, 4, (uint8_t)(sys >> 8), (uint8_t)sys,
                               (uint8_t)(port >> 8), (uint8_t)port};
        memcpy(letter, q, sizeof q);
        const uint32_t len = ask_xrout(sizeof q);
        if (len == 0u || back[1] != 0u)
        {
            return;
        }
        uint32_t n = 0;
        const uint8_t *p1 = param(len, 1u, &n);
        if (p1 == 0 || n != 4u)
        {
            return; /* 01 02 00 00: past the last row */
        }
        sys = get16(p1);
        port = get16(p1 + 2);
        if (port == 1u)
        {
            uint32_t nn = 0;
            const uint8_t *nm = param(len, 0xFEu, &nn);
            if (nm == 0)
            {
                nm = param(len, 0xFFu, &nn);
            }
            System *s = &systems[nsystems++];
            s->number = sys;
            copy_text(s->name, nm, nn, sizeof s->name);
            s->status[0] = '\0';
        }
        port++;
    }
}

static void read_routes(void)
{
    uint32_t n = 0;
    nroutes = 0;
    local_number = 0;
    for (int guard = 0; guard < MAX_ROWS * 2 && n <= 0xFFFFu; guard++)
    {
        const uint8_t q[8] = {0, 0113, 0, 4, 1, 2, (uint8_t)(n >> 8), (uint8_t)n};
        memcpy(letter, q, sizeof q);
        const uint32_t len = ask_xrout(sizeof q);
        if (len < 20u || back[1] != 0u)
        {
            return;
        }
        uint32_t l1 = 0, l2 = 0, l3 = 0;
        const uint8_t *s = param(len, 1u, &l1);
        const uint8_t *t = param(len, 2u, &l2);
        const uint8_t *x = param(len, 3u, &l3);
        if (s == 0 || t == 0 || x == 0 || get16(s) == 0u)
        {
            return; /* all zeros: the end */
        }
        const uint32_t sys = get16(s);
        if (get16(t) == 4u)
        {
            local_number = sys;
        }
        else if (nroutes < MAX_ROWS)
        {
            routes[nroutes].system = sys;
            routes[nroutes].via = (get16(t) == 2u) ? get16(x) : 0u;
            nroutes++;
        }
        n = sys + 1u;
    }
}

/* LIST-SYSTEMS's status: a secure XSLET to *TADADM on the system, parameter 4 = 1. */
static void read_status(System *s)
{
    if (s->number == local_number)
    {
        memcpy(s->status, "LOCAL", 6);
        return;
    }
    static const uint8_t head[14] = {0, 0101, 0, 0, 0377, 7, '*', 'T', 'A', 'D', 'A', 'D', 'M', 0};
    uint32_t at = 14;
    memcpy(letter, head, sizeof head);
    const uint32_t nl = text_len(s->name);
    letter[at++] = 0376;
    letter[at++] = (uint8_t)nl;
    memcpy(letter + at, s->name, nl);
    at += nl + (nl & 1u);
    if (nl & 1u)
    {
        letter[at - 1u] = 0;
    }
    letter[at++] = 4;
    letter[at++] = 2;
    letter[at++] = 0;
    letter[at++] = 1;
    put16(letter + 2, at - 4u);
    const uint32_t len = ask_xrout(at);
    if (len == 0u)
    {
        memcpy(s->status, "no answer", 10);
    }
    else if (back[1] == 014u)
    {
        memcpy(s->status, "UNAVAIL.", 9);
    }
    else if (back[1] == 056u)
    {
        s->status[0] = '\0';
    }
    else
    {
        /* not measured: the answer code, in octal as the ND tools print */
        char *p = s->status;
        uint32_t v = back[1];
        *p++ = 'c';
        *p++ = 'o';
        *p++ = 'd';
        *p++ = 'e';
        *p++ = ' ';
        *p++ = (char)('0' + ((v >> 6) & 7u));
        *p++ = (char)('0' + ((v >> 3) & 7u));
        *p++ = (char)('0' + (v & 7u));
        *p++ = 'B';
        *p = '\0';
    }
}

static const char *name_of(uint32_t number)
{
    for (uint32_t i = 0; i < nsystems; i++)
    {
        if (systems[i].number == number)
        {
            return systems[i].name;
        }
    }
    return "";
}

/* ---- Sorting and the rows ------------------------------------------------------------------ */

static int cmp_text(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b)
    {
        a++;
        b++;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

static int cmp_num(uint32_t a, uint32_t b)
{
    return (a < b) ? -1 : (a > b) ? 1 : 0;
}

static uint32_t sys_col, sys_down, route_col, route_down;

static int sys_before(const System *a, const System *b)
{
    int c = (sys_col == 0)   ? cmp_num(a->number, b->number)
            : (sys_col == 1) ? cmp_text(a->name, b->name)
                             : cmp_text(a->status, b->status);
    if (c == 0)
    {
        c = cmp_num(a->number, b->number);
    }
    return sys_down ? (c > 0) : (c < 0);
}

static int route_before(const Route *a, const Route *b)
{
    int c = 0;
    switch (route_col)
    {
    case 0:
        c = cmp_num(a->system, b->system);
        break;
    case 1:
        c = cmp_text(name_of(a->system), name_of(b->system));
        break;
    case 2:
        c = cmp_num(a->via, b->via);
        break;
    default:
        c = cmp_text(name_of(a->via), name_of(b->via));
        break;
    }
    if (c == 0)
    {
        c = cmp_num(a->system, b->system);
    }
    return route_down ? (c > 0) : (c < 0);
}

static void sort_tables(void)
{
    for (uint32_t i = 1; i < nsystems; i++)
    {
        for (uint32_t j = i; j > 0 && sys_before(&systems[j], &systems[j - 1u]); j--)
        {
            const System t = systems[j];
            systems[j] = systems[j - 1u];
            systems[j - 1u] = t;
        }
    }
    for (uint32_t i = 1; i < nroutes; i++)
    {
        for (uint32_t j = i; j > 0 && route_before(&routes[j], &routes[j - 1u]); j--)
        {
            const Route t = routes[j];
            routes[j] = routes[j - 1u];
            routes[j - 1u] = t;
        }
    }
}

static char row[128];

/* row := text padded with blanks to width columns */
static uint32_t pad(uint32_t at, const char *text, uint32_t width)
{
    uint32_t i = 0;
    for (; text[i] != '\0' && i < width && at + 1u < sizeof row; i++)
    {
        row[at++] = text[i];
    }
    for (; i < width && at + 1u < sizeof row; i++)
    {
        row[at++] = ' ';
    }
    row[at] = '\0';
    return at;
}

static void number_text(uint32_t v, char *out)
{
    char t[12];
    uint32_t n = 0;
    do
    {
        t[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && n < sizeof t);
    for (uint32_t i = 0; i < n; i++)
    {
        out[i] = t[n - 1u - i];
    }
    out[n] = '\0';
}

/* ---- Changes through XROUT, as XMSG-COMMAND makes them ------------------------------------- */

static uint32_t answer_len;

/* Put parameter code (0xFF: -1) with the text s; returns the next place. */
static uint32_t put_name(uint32_t at, uint8_t code, const char *s)
{
    const uint32_t n = text_len(s);
    letter[at++] = code;
    letter[at++] = (uint8_t)n;
    memcpy(letter + at, s, n);
    at += n;
    if (n & 1u)
    {
        letter[at++] = 0;
    }
    return at;
}

static uint32_t put_number(uint32_t at, uint8_t code, uint32_t v)
{
    letter[at++] = code;
    letter[at++] = 2;
    letter[at++] = (uint8_t)(v >> 8);
    letter[at++] = (uint8_t)v;
    return at;
}

/* Send letter[0..at) with serial 1 and the service; XROUT's status, or -1 for no answer. */
static int xrout_status(uint32_t service, uint32_t at)
{
    letter[0] = 1;
    letter[1] = (uint8_t)service;
    put16(letter + 2, at - 4u);
    answer_len = ask_xrout(at);
    return (answer_len == 0u) ? -1 : (int)back[1];
}

/* XSGIN (122B): the number of a system name; XROUT's status (2, XRUNN: not known). */
static int lookup(const char *name, uint32_t *number)
{
    const int st = xrout_status(0122u, put_name(4u, 0xFFu, name));
    if (st == 0)
    {
        uint32_t n = 0;
        const uint8_t *p = param(answer_len, 2u, &n);
        if (p == 0 || n != 2u)
        {
            return -1;
        }
        *number = get16(p);
    }
    return st;
}

static char message[96];

static void message_add(uint32_t *at, const char *t)
{
    for (uint32_t i = 0; t[i] != '\0' && *at + 1u < sizeof message; i++)
    {
        message[(*at)++] = t[i];
    }
    message[*at] = '\0';
}

/* What XMSG-COMMAND prints for XROUT's status (lane 2, the measurement named at the top). */
static const char *status_text(int st)
{
    uint32_t at = 0;
    message[0] = '\0';
    switch (st)
    {
    case 3:
        message_add(&at, "XMSG Routing/Naming error: Another port already has this name");
        break;
    case 11:
        message_add(&at, "XMSG Routing/Naming error: Illegal system number parameter");
        break;
    case 26:
        message_add(&at, "XMSG Routing/Naming error: Local system number already defined");
        break;
    case -1:
        message_add(&at, "No answer from XROUT");
        break;
    default:
    {
        /* not measured: the answer code, in octal as the ND tools print */
        char o[6] = {'0', '0', '0', 'B', '\0', '\0'};
        o[0] = (char)('0' + ((st >> 6) & 7));
        o[1] = (char)('0' + ((st >> 3) & 7));
        o[2] = (char)('0' + (st & 7));
        message_add(&at, "XROUT answered code ");
        message_add(&at, o);
        break;
    }
    }
    return message;
}

static const char *not_known(const char *name)
{
    uint32_t at = 0;
    message_add(&at, "System name ");
    message_add(&at, name);
    message_add(&at, " is not known");
    return message;
}

static int parse_number(const char *t, uint32_t *v)
{
    uint32_t n = 0;
    if (t[0] == '\0')
    {
        return 0;
    }
    for (uint32_t i = 0; t[i] != '\0'; i++)
    {
        if (t[i] < '0' || t[i] > '9' || n > 6553u)
        {
            return 0;
        }
        n = n * 10u + (uint32_t)(t[i] - '0');
    }
    *v = n;
    return n <= 0xFFFFu;
}

/* DEFINE-REMOTE-NAME,,NAME,NUMBER: XSDRN. 0 done, else the text to show. */
static const char *define_name(const char *name, const char *number_text_in)
{
    uint32_t v = 0;
    if (name[0] == '\0')
    {
        return "Give a system name";
    }
    if (text_len(name) > NAME_MAX)
    {
        return "The name is longer than 16 characters";
    }
    if (!parse_number(number_text_in, &v))
    {
        return "Give the system number in decimal (0 to 65535)";
    }
    const int st = xrout_status(0111u, put_number(put_name(4u, 0xFFu, name), 2u, v));
    return (st == 0) ? 0 : status_text(st);
}

/* DEFINE-SYSTEM-ROUTE,,SYSTEM,VIA: XSGIN of both, then XSDSY. */
static const char *define_route(const char *system, const char *via)
{
    uint32_t s = 0, v = 0;
    if (system[0] == '\0' || via[0] == '\0')
    {
        return "Give both system names";
    }
    int st = lookup(system, &s);
    if (st == 2)
    {
        return not_known(system);
    }
    if (st != 0)
    {
        return status_text(st);
    }
    st = lookup(via, &v);
    if (st == 2)
    {
        return not_known(via);
    }
    if (st != 0)
    {
        return status_text(st);
    }
    st = xrout_status(0112u, put_number(put_number(4u, 1u, s), 2u, v));
    return (st == 0) ? 0 : status_text(st);
}

/* REMOVE-SYSTEM: XSDSY with parameter 1 only, the system's number. */
static const char *remove_route(uint32_t system)
{
    const int st = xrout_status(0112u, put_number(4u, 1u, system));
    return (st == 0) ? 0 : status_text(st);
}

/* ---- The user: MON 143B (the owner's user index), MON 214B (its name) ----------------------- */

static uint32_t w_mode, w_in, w_out, w_user, w_dir, w_uix;
static char user_name[20];

static int user_is_system(void)
{
    const uint32_t ops[4] = {addr(&w_mode), addr(&w_in), addr(&w_out), addr(&w_user)};
    (void)mon(0143u, 4u, ops);
    const uint32_t u = get32((const uint8_t *)&w_user);
    put32((uint8_t *)&w_dir, (u >> 8) & 0xFFu);
    put32((uint8_t *)&w_uix, u & 0xFFu);
    memset(user_name, 0, sizeof user_name);
    const uint32_t o2[3] = {addr(user_name), addr(&w_dir), addr(&w_uix)};
    (void)mon(0214u, 3u, o2);
    /* 214B writes the name and an apostrophe */
    const char want[8] = "SYSTEM'";
    for (uint32_t i = 0; i < 7u; i++)
    {
        if (user_name[i] != want[i])
        {
            return 0;
        }
    }
    return 1;
}

/* ---- Save as mode file: MON 50B, 2B, 43B ----------------------------------------------------- */

static uint32_t f_no, f_access, f_byte;
static char f_name[48], f_type[8];
/* A STRING operand of the ND-500 form is a descriptor: the byte count, then the address (ndmonlib
 * mon_calling_gen.h, MON 50B FileName and FileType). */
static uint8_t d_name[8], d_type[8];
static char mode_text[2048];
static uint32_t mode_len;

static void mode_put(const char *t)
{
    for (uint32_t i = 0; t[i] != '\0' && mode_len + 1u < sizeof mode_text; i++)
    {
        mode_text[mode_len++] = t[i];
    }
}

/* The tables as XMSG-COMMAND lines, CR LF line ends; 0 or the text to show. */
static const char *mode_lines(void)
{
    char num[12];
    mode_len = 0;
    mode_put("@XMSG-COMMAND\r\n");
    number_text(local_number, num);
    mode_put("DEFINE-LOCAL-SYSTEM,");
    mode_put(num);
    mode_put("\r\n");
    for (uint32_t i = 0; i < nsystems; i++)
    {
        if (systems[i].number == local_number)
        {
            continue; /* the local name is this machine's setting, not an XSDRN name */
        }
        number_text(systems[i].number, num);
        mode_put("DEFINE-REMOTE-NAME,,");
        mode_put(systems[i].name);
        mode_put(",");
        mode_put(num);
        mode_put("\r\n");
    }
    for (uint32_t i = 0; i < nroutes; i++)
    {
        const char *a = name_of(routes[i].system);
        const char *b = name_of(routes[i].via);
        if (a[0] == '\0' || b[0] == '\0')
        {
            return "A route has a system with no name; DEFINE-SYSTEM-ROUTE takes names";
        }
        mode_put("DEFINE-SYSTEM-ROUTE,,");
        mode_put(a);
        mode_put(",");
        mode_put(b);
        mode_put("\r\n");
    }
    mode_put("EXIT\r\n");
    return 0;
}

static const char *save_mode(const char *name)
{
    if (name[0] == '\0')
    {
        return "Give a file name";
    }
    const uint32_t n = text_len(name);
    if (n + 8u > sizeof f_name)
    {
        return "The file name is too long";
    }
    const char *bad = mode_lines();
    if (bad != 0)
    {
        return bad;
    }
    /* "NAME:MODE"' - the quotes make a new file, the apostrophe ends the text */
    uint32_t at = 0;
    f_name[at++] = '"';
    memcpy(f_name + at, name, n);
    at += n;
    int has_type = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        has_type |= (name[i] == ':');
    }
    if (!has_type)
    {
        memcpy(f_name + at, ":MODE", 5);
        at += 5u;
    }
    f_name[at++] = '"';
    f_name[at++] = '\'';
    f_name[at] = '\0';
    memcpy(f_type, "MODE'", 6);
    put32((uint8_t *)&f_no, 0u);
    put32((uint8_t *)&f_access, 0u); /* sequential write */
    put32(d_name, at);
    put32(d_name + 4, addr(f_name));
    put32(d_type, 5u);
    put32(d_type + 4, addr(f_type));
    const uint32_t o[4] = {addr(&f_no), addr(&f_access), addr(d_name), addr(d_type)};
    (void)mon(050u, 4u, o);
    if (get32(record + 12) != 0u || get32((const uint8_t *)&f_no) == 0u)
    {
        return "The file could not be made (it may be there already)";
    }
    const uint32_t ob[2] = {addr(&f_no), addr(&f_byte)};
    for (uint32_t i = 0; i < mode_len; i++)
    {
        put32((uint8_t *)&f_byte, (uint8_t)mode_text[i]);
        (void)mon(02u, 2u, ob);
    }
    (void)mon(043u, 1u, ob);
    return 0;
}

/* ---- Dialogs: the program's question box, OK and Cancel in Windows order, Enter and Esc ------ */

enum
{
    DLG_ADD_SYSTEM = 1,
    DLG_ADD_ROUTE,
    DLG_REMOVE_ROUTE,
    DLG_SAVE
};

static char dlg_question[96];

/* Run one dialog until it is done or cancelled. 1: done (the tables changed or the file is made). */
static int dialog(int which, uint32_t route_system, uint32_t route_via)
{
    const char *title = (which == DLG_ADD_SYSTEM)   ? "Add system"
                        : (which == DLG_ADD_ROUTE)  ? "Add route"
                        : (which == DLG_SAVE)       ? "Save as mode file"
                                                    : "Remove route";
    const char *l0 = (which == DLG_ADD_SYSTEM) ? "System name:"
                     : (which == DLG_ADD_ROUTE) ? "System name:"
                     : (which == DLG_SAVE)      ? "File name (type MODE):"
                                                : 0;
    const char *l1 = (which == DLG_ADD_SYSTEM) ? "System number:" : (which == DLG_ADD_ROUTE) ? "Via system:" : 0;
    const uint32_t d = open_window_flags(560u, 200u, W_QUESTION, title);
    if (d == 0u)
    {
        return 0;
    }
    uint32_t f0 = 0, f1 = 0;
    if (l0 != 0)
    {
        (void)create(K_LABEL, d, 16u, 20u, 0u, 0u, l0);
        f0 = create(K_FIELD, d, 240u, 16u, 300u, 28u, 0);
    }
    if (l1 != 0)
    {
        (void)create(K_LABEL, d, 16u, 60u, 0u, 0u, l1);
        f1 = create(K_FIELD, d, 240u, 56u, 300u, 28u, 0);
    }
    if (which == DLG_REMOVE_ROUTE)
    {
        uint32_t at = 0;
        char num[12];
        message[0] = '\0';
        message_add(&at, "Remove the route to ");
        number_text(route_system, num);
        message_add(&at, num);
        message_add(&at, " ");
        message_add(&at, name_of(route_system));
        message_add(&at, " via ");
        number_text(route_via, num);
        message_add(&at, num);
        message_add(&at, "?");
        memcpy(dlg_question, message, sizeof dlg_question);
        (void)create(K_LABEL, d, 16u, 20u, 0u, 0u, dlg_question);
        (void)create(K_LABEL, d, 16u, 48u, 0u, 0u, "The system keeps its name.");
    }
    const uint32_t msg = create(K_LABEL, d, 16u, 104u, 0u, 0u, "");
    const uint32_t ok = create(K_BUTTON, d, 280u, 152u, 120u, 32u, (which == DLG_REMOVE_ROUTE) ? "Remove" : "OK");
    const uint32_t cancel = create(K_BUTTON, d, 416u, 152u, 120u, 32u, "Cancel");
    if (f0 != 0u)
    {
        set_property(f0, 0105u, 1u); /* the first field has the keyboard */
    }
    int done = 0;
    for (;;)
    {
        Event e;
        if (!wait_event(-1, 0u, &e) || e.window != d)
        {
            continue;
        }
        int go = 0;
        if (e.kind == E_CLOSE || (e.kind == E_CLICK && e.element == cancel) ||
            (e.kind == E_KEY && e.character == 27u))
        {
            break;
        }
        if ((e.kind == E_CLICK && e.element == ok) || e.kind == E_FIELD_ENTER ||
            (e.kind == E_KEY && e.character == 13u))
        {
            go = 1;
        }
        if (!go)
        {
            continue;
        }
        static char t0[40], t1[40];
        t0[0] = '\0';
        t1[0] = '\0';
        if (f0 != 0u)
        {
            get_text(f0, t0, sizeof t0);
        }
        if (f1 != 0u)
        {
            get_text(f1, t1, sizeof t1);
        }
        const char *bad = (which == DLG_ADD_SYSTEM)  ? define_name(t0, t1)
                          : (which == DLG_ADD_ROUTE) ? define_route(t0, t1)
                          : (which == DLG_SAVE)      ? save_mode(t0)
                                                     : remove_route(route_system);
        if (bad == 0)
        {
            done = 1;
            break;
        }
        set_text(msg, bad);
    }
    close_window(d);
    return done;
}

/* ---- The window ---------------------------------------------------------------------------- */

/* Columns in characters of the list font (16 pixels wide, window-call-design.md section 19). */
enum
{
    CW = 16,
    S_NUM = 9, /* "Number ^" and its button margin */
    S_NAME = 18,
    S_STAT = 12,
    R_SYS = 9,
    R_NAME = 18,
    R_VIA = 8,
    R_VNAME = 18,
    LEFT = 8
};

static uint32_t window, sys_list, route_list, info, refresh_button;
static uint32_t add_system_button, add_route_button, remove_route_button, save_button;
static int may_change;
static uint32_t sys_head[3], route_head[4];
static const char *const SYS_TITLES[3] = {"Number", "Name", "Status"};
static const char *const ROUTE_TITLES[4] = {"System", "Name", "Via", "Via name"};
static char heads[7][24];

static void show_heads(void)
{
    for (uint32_t i = 0; i < 3u; i++)
    {
        char *h = heads[i];
        const uint32_t n = text_len(SYS_TITLES[i]);
        memcpy(h, SYS_TITLES[i], n);
        if (i == sys_col)
        {
            h[n] = ' ';
            h[n + 1u] = sys_down ? 'v' : '^';
            h[n + 2u] = '\0';
        }
        else
        {
            h[n] = '\0';
        }
        set_text(sys_head[i], h);
    }
    for (uint32_t i = 0; i < 4u; i++)
    {
        char *h = heads[3u + i];
        const uint32_t n = text_len(ROUTE_TITLES[i]);
        memcpy(h, ROUTE_TITLES[i], n);
        if (i == route_col)
        {
            h[n] = ' ';
            h[n + 1u] = route_down ? 'v' : '^';
            h[n + 2u] = '\0';
        }
        else
        {
            h[n] = '\0';
        }
        set_text(route_head[i], h);
    }
}

static char info_text[96];

static void show_tables(void)
{
    char num[12];
    sort_tables();
    show_heads();
    list_clear(sys_list);
    for (uint32_t i = 0; i < nsystems; i++)
    {
        number_text(systems[i].number, num);
        uint32_t at = pad(0, num, S_NUM);
        at = pad(at, systems[i].name, S_NAME);
        (void)pad(at, systems[i].status, S_STAT);
        list_add(sys_list, i, row);
    }
    list_clear(route_list);
    for (uint32_t i = 0; i < nroutes; i++)
    {
        number_text(routes[i].system, num);
        uint32_t at = pad(0, num, R_SYS);
        at = pad(at, name_of(routes[i].system), R_NAME);
        number_text(routes[i].via, num);
        at = pad(at, num, R_VIA);
        (void)pad(at, name_of(routes[i].via), R_VNAME);
        list_add(route_list, i, row);
    }
    /* "<n> systems, <m> routes. This system: <number>" */
    uint32_t at = 0;
    number_text(nsystems, num);
    for (uint32_t i = 0; num[i] != '\0'; i++)
    {
        info_text[at++] = num[i];
    }
    const char *a = (nsystems == 1u) ? " system, " : " systems, ";
    for (uint32_t i = 0; a[i] != '\0'; i++)
    {
        info_text[at++] = a[i];
    }
    number_text(nroutes, num);
    for (uint32_t i = 0; num[i] != '\0'; i++)
    {
        info_text[at++] = num[i];
    }
    a = (nroutes == 1u) ? " route. This system: " : " routes. This system: ";
    for (uint32_t i = 0; a[i] != '\0'; i++)
    {
        info_text[at++] = a[i];
    }
    number_text(local_number, num);
    for (uint32_t i = 0; num[i] != '\0'; i++)
    {
        info_text[at++] = num[i];
    }
    info_text[at] = '\0';
    set_text(info, info_text);
}

static void refresh(void)
{
    set_text(info, "Reading from XMSG ...");
    read_systems();
    read_routes();
    for (uint32_t i = 0; i < nsystems; i++)
    {
        read_status(&systems[i]);
    }
    show_tables();
}

static void sort_systems(uint32_t col)
{
    sys_down = (sys_col == col) ? !sys_down : 0u;
    sys_col = col;
    show_tables();
}

static void sort_routes(uint32_t col)
{
    route_down = (route_col == col) ? !route_down : 0u;
    route_col = col;
    show_tables();
}

static void build_window(void)
{
    /* the routes headings are the widest row: 52 columns of 16 pixels, and a margin */
    const uint32_t width = LEFT * 2u + (R_SYS + R_NAME + R_VIA + R_VNAME) * CW + 48u;
    window = open_window(width, 572u, "XMSG systems and routes");
    if (window == 0u)
    {
        program_end();
    }
    (void)create(K_LABEL, window, LEFT, 8u, 0u, 0u, "Systems (as LIST-SYSTEMS shows them)");
    uint32_t x = LEFT;
    const uint32_t sw[3] = {S_NUM, S_NAME, S_STAT};
    for (uint32_t i = 0; i < 3u; i++)
    {
        sys_head[i] = create(K_BUTTON, window, x, 32u, sw[i] * CW, 28u, SYS_TITLES[i]);
        x += sw[i] * CW;
    }
    sys_list = create(K_LIST, window, LEFT, 64u, width - 2u * LEFT, 176u, 0);
    (void)create(K_LABEL, window, LEFT, 252u, 0u, 0u, "Routes (a system reached through another)");
    x = LEFT;
    const uint32_t rw[4] = {R_SYS, R_NAME, R_VIA, R_VNAME};
    for (uint32_t i = 0; i < 4u; i++)
    {
        route_head[i] = create(K_BUTTON, window, x, 276u, rw[i] * CW, 28u, ROUTE_TITLES[i]);
        x += rw[i] * CW;
    }
    route_list = create(K_LIST, window, LEFT, 308u, width - 2u * LEFT, 160u, 0);
    refresh_button = create(K_BUTTON, window, LEFT, 480u, 128u, 28u, "Refresh");
    if (may_change)
    {
        add_system_button = create(K_BUTTON, window, LEFT + 136u, 480u, 176u, 28u, "Add system");
        add_route_button = create(K_BUTTON, window, LEFT + 320u, 480u, 160u, 28u, "Add route");
        remove_route_button = create(K_BUTTON, window, LEFT + 488u, 480u, 208u, 28u, "Remove route");
        save_button = create(K_BUTTON, window, LEFT + 704u, 480u, 160u, 28u, "Save mode");
    }
    info = create(K_LABEL, window, LEFT, 518u, 0u, 0u, "");
    (void)create(K_LABEL, window, LEFT, 546u, 0u, 0u,
                 may_change ? "A system, T route, Del remove, S save, 1-7 sort, Esc"
                            : "Read only (only SYSTEM may change). F5/R, 1-7 sort, Esc");
}

/* WebAssembly start: the program. */
__attribute__((export_name("_start"))) void start(void)
{
    if (!xmsg_open())
    {
        program_end();
    }
    may_change = user_is_system();
    build_window();
    refresh();
    set_property(sys_list, P_CHOSEN, 0u);
    for (;;)
    {
        Event e;
        if (!wait_event(-1, 0u, &e))
        {
            continue;
        }
        int act = 0;
        if (may_change && e.kind == E_CLICK)
        {
            act = (e.element == add_system_button)     ? DLG_ADD_SYSTEM
                  : (e.element == add_route_button)    ? DLG_ADD_ROUTE
                  : (e.element == remove_route_button) ? DLG_REMOVE_ROUTE
                  : (e.element == save_button)         ? DLG_SAVE
                                                       : 0;
        }
        if (may_change && e.kind == E_KEY)
        {
            const uint32_t c = e.character;
            act = (c == 'a' || c == 'A')   ? DLG_ADD_SYSTEM
                  : (c == 't' || c == 'T') ? DLG_ADD_ROUTE
                  : (e.key == 10u)         ? DLG_REMOVE_ROUTE
                  : (c == 's' || c == 'S') ? DLG_SAVE
                                           : 0;
        }
        if (act != 0)
        {
            uint32_t rs = 0, rv = 0;
            if (act == DLG_REMOVE_ROUTE)
            {
                const int32_t chosen = get_property(route_list, P_CHOSEN);
                if (chosen < 0 || (uint32_t)chosen >= nroutes)
                {
                    set_text(info, "Choose a route in the list first");
                    continue;
                }
                rs = routes[chosen].system;
                rv = routes[chosen].via;
            }
            if (dialog(act, rs, rv))
            {
                if (act == DLG_SAVE)
                {
                    set_text(info, "Saved.");
                }
                else
                {
                    refresh();
                }
            }
            continue;
        }
        if (e.kind == E_CLOSE)
        {
            program_end();
        }
        if (e.kind == E_CLICK)
        {
            if (e.element == refresh_button)
            {
                refresh();
            }
            for (uint32_t i = 0; i < 3u; i++)
            {
                if (e.element == sys_head[i])
                {
                    sort_systems(i);
                }
            }
            for (uint32_t i = 0; i < 4u; i++)
            {
                if (e.element == route_head[i])
                {
                    sort_routes(i);
                }
            }
        }
        if (e.kind == E_KEY)
        {
            const uint32_t c = e.character;
            if (e.key == 25u || c == 'r' || c == 'R')
            {
                refresh(); /* key code 25: F5 (window-call-design.md section 17) */
            }
            else if (c == 27u)
            {
                program_end();
            }
            else if (c >= '1' && c <= '3')
            {
                sort_systems(c - '1');
            }
            else if (c >= '4' && c <= '7')
            {
                sort_routes(c - '4');
            }
        }
    }
}
