/*
 * network_tool.c - "Network", the window on the XMSG network (network_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "network_tool.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "kernel.h"
#include "mon_session.h"
#include "mon_xmsg.h"
#include "initial_commands.h"
#include "wincalls.h"

typedef struct
{
    char (*rows)[SX_NETWORK_ROW_MAX];
    size_t max;
    size_t n;
} RowsJob;

static void add(RowsJob *j, const char *text)
{
    if (j->n < j->max)
    {
        (void)snprintf(j->rows[j->n++], SX_NETWORK_ROW_MAX, "%.*s",
                       SX_NETWORK_ROW_MAX - 1, text); /* a longer line is cut at the row */
    }
}

/* On the kernel thread: ndmonlib's XMSG records. */
static int rows_call(void *arg)
{
    RowsJob *j = arg;
    const MonSystem *sys = mon_system();
    char line[SX_NETWORK_ROW_MAX];
    if (sys->xmsg_system_number != 0u)
    {
        (void)snprintf(line, sizeof line, "System number: %u", (unsigned)sys->xmsg_system_number);
    }
    else
    {
        (void)snprintf(line, sizeof line, "System number: not given");
    }
    add(j, line);
    (void)snprintf(line, sizeof line, "System name:   %s",
                   (sys->xmsg_system_name[0] != '\0') ? sys->xmsg_system_name : "none");
    add(j, line);
    (void)snprintf(line, sizeof line, "XMSG:          %s, started %u time%s",
                   (sys->xmsg != NULL) ? "running" : "not running", (unsigned)sys->xmsg_starts,
                   (sys->xmsg_starts == 1u) ? "" : "s");
    add(j, line);
    add(j, "");
    add(j, "Remote systems (XROUT):");
    MonXroutNet *net = (sys->xmsg != NULL) ? mon_xmsg_xrout_net(sys->xmsg) : NULL;
    size_t remotes = 0;
    for (size_t i = 0; net != NULL && i < MON_XROUT_REMOTES; i++)
    {
        const MonXroutRemote *r = &net->remotes[i];
        if (r->used == 0u)
        {
            continue;
        }
        (void)snprintf(line, sizeof line, "  %-16.*s number %u%s", (int)r->len,
                       (const char *)r->name, (unsigned)r->number,
                       r->is_friend ? ", friend system" : "");
        add(j, line);
        remotes++;
    }
    if (remotes == 0u)
    {
        add(j, "  none");
    }
    add(j, "Routes (XROUT):");
    size_t routes = 0;
    for (size_t i = 0; net != NULL && i < MON_XROUT_ROUTES; i++)
    {
        const MonXroutRoute *r = &net->routes[i];
        if (r->used == 0u)
        {
            continue;
        }
        (void)snprintf(line, sizeof line, "  system %u via system %u", (unsigned)r->system,
                       (unsigned)r->via);
        add(j, line);
        routes++;
    }
    if (routes == 0u)
    {
        add(j, "  none");
    }
    return 0;
}

size_t sx_network_rows(const SxNetworkHost *h, char rows[][SX_NETWORK_ROW_MAX], size_t max)
{
    if (h == NULL || h->runner == NULL || rows == NULL)
    {
        return 0;
    }
    RowsJob j = {rows, max, 0};
    if (sx_kernel_call(sx_runner_kernel(h->runner), rows_call, &j, NULL) != 0)
    {
        return 0;
    }
    /* the link, in the host's words, after the system lines (before the XROUT tables) */
    char link[2048] = "No link code in this build.";
    if (h->link_text != NULL)
    {
        h->link_text(h->ctx, link, sizeof link);
    }
    char rest[16][SX_NETWORK_ROW_MAX];
    size_t keep = (j.n > 3u) ? j.n - 3u : 0u;
    if (keep > 16u)
    {
        keep = 16u;
    }
    memcpy(rest, rows + 3, keep * sizeof rows[0]);
    j.n = (j.n < 3u) ? j.n : 3u;
    add(&j, "");
    char *save = NULL;
    for (char *t = SDL_strtok_r(link, "\n", &save); t != NULL; t = SDL_strtok_r(NULL, "\n", &save))
    {
        char line[SX_NETWORK_ROW_MAX];
        (void)snprintf(line, sizeof line, "%s", t);
        add(&j, line);
    }
    /* the COSMOS file server, as the service manager has it */
    add(&j, "");
    {
        char line[SX_NETWORK_ROW_MAX];
        SxServiceState st;
        if (h->svc == NULL || h->svc->services == NULL || h->fa_service == NULL)
        {
            (void)snprintf(line, sizeof line, "COSMOS file server: no service manager");
        }
        else if (sx_services_state(h->svc->services, h->fa_service, &st) != 0)
        {
            (void)snprintf(line, sizeof line, "COSMOS file server: no service %s", h->fa_service);
        }
        else
        {
            (void)snprintf(line, sizeof line, "COSMOS file server: %s (service %s)",
                           (st == SX_SERVICE_RUNNING) ? "running" : "stopped", h->fa_service);
        }
        add(&j, line);
    }
    for (size_t i = 0; i < keep; i++)
    {
        add(&j, rest[i]);
    }
    return j.n;
}

int sx_network_text(const SxNetworkHost *h, char *out, size_t n)
{
    if (out == NULL || n == 0u)
    {
        return -1;
    }
    static char rows[64][SX_NETWORK_ROW_MAX]; /* MCP tool calls run one at a time */
    const size_t c = sx_network_rows(h, rows, 64);
    if (c == 0u)
    {
        (void)snprintf(out, n, "the network records could not be read");
        return -1;
    }
    size_t at = 0;
    out[0] = '\0';
    for (size_t i = 0; i < c && at + 1u < n; i++)
    {
        const int w = snprintf(out + at, n - at, "%s\n", rows[i]);
        at += (w > 0) ? (size_t)w : 0u;
        if (at >= n)
        {
            at = n - 1u;
        }
    }
    return 0;
}

/* ---- the start-up job (sx_network_startup_add) ---- */

/* The whole file into a new buffer with a 0 after it. 1: read; 0: there is no such file; -1: it
 * could not be read. */
static int file_read(const char *path, char **text, size_t *len)
{
    *text = NULL;
    *len = 0;
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        return (errno == ENOENT) ? 0 : -1;
    }
    size_t room = 4096;
    char *buf = SDL_malloc(room + 1);
    size_t n = 0;
    while (buf != NULL)
    {
        n += fread(buf + n, 1, room - n, f);
        if (n < room)
        {
            break;
        }
        char *bigger = SDL_realloc(buf, (room * 2) + 1);
        if (bigger == NULL)
        {
            SDL_free(buf);
            buf = NULL;
            break;
        }
        buf = bigger;
        room *= 2;
    }
    const bool bad = ferror(f) != 0;
    (void)fclose(f);
    if (buf == NULL || bad)
    {
        SDL_free(buf);
        return -1;
    }
    buf[n] = '\0';
    *text = buf;
    *len = n;
    return 1;
}

/* Write the bytes as the whole file. */
static bool file_write(const char *path, const char *text, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return false;
    }
    const bool ok = fwrite(text, 1, len, f) == len;
    return (fclose(f) == 0) && ok;
}

/* Make the file with the text when there is no such file; true when it is there afterwards. */
static bool file_make(const char *path, const char *text)
{
    char *old = NULL;
    size_t n = 0;
    const int got = file_read(path, &old, &n);
    SDL_free(old);
    if (got != 0)
    {
        return got == 1;
    }
    return file_write(path, text, strlen(text));
}

/* Is one line of the text (CR, LF or CR LF between lines) exactly the line? */
static bool has_line(const char *text, const char *line)
{
    const size_t want = strlen(line);
    const char *at = text;
    while (*at != '\0')
    {
        size_t n = strcspn(at, "\r\n");
        if (n == want && memcmp(at, line, n) == 0)
        {
            return true;
        }
        at += n;
        at += strspn(at, "\r\n");
    }
    return false;
}

int sx_network_startup_add(const char *root, unsigned system_number, const char *line, char *why,
                           size_t whyn)
{
    if (root == NULL || line == NULL || why == NULL || whyn == 0u || line[0] == '\0' ||
        strpbrk(line, "\r\n") != NULL)
    {
        if (why != NULL && whyn != 0u)
        {
            (void)snprintf(why, whyn, "No line to add.");
        }
        return -1;
    }
    char path[1024];
    /* 1. the mode file: the line before its EXIT */
    (void)snprintf(path, sizeof path, "%s/%s", root, SX_NETWORK_STARTUP_MODE);
    char *mode = NULL;
    size_t mode_len = 0;
    const int got = file_read(path, &mode, &mode_len);
    if (got < 0)
    {
        (void)snprintf(why, whyn, "%s could not be read.", SX_NETWORK_STARTUP_MODE);
        return -1;
    }
    if (got == 0)
    {
        char fresh[128];
        (void)snprintf(fresh, sizeof fresh, "@XMSG-COMMAND\r\nDEFINE-LOCAL-SYSTEM,%u\r\nEXIT\r\n",
                       system_number);
        mode = SDL_strdup(fresh);
        mode_len = (mode != NULL) ? strlen(mode) : 0u;
        if (mode == NULL)
        {
            (void)snprintf(why, whyn, "Out of memory.");
            return -1;
        }
    }
    if (has_line(mode, line))
    {
        SDL_free(mode);
        (void)snprintf(why, whyn, "The start-up job has %s already.", line);
        return 1;
    }
    /* the last line that is EXIT: the new line goes in front of it */
    const char *exit_at = NULL;
    for (const char *at = mode; *at != '\0';)
    {
        const size_t n = strcspn(at, "\r\n");
        if (n == 4u && memcmp(at, "EXIT", 4) == 0)
        {
            exit_at = at;
        }
        at += n;
        at += strspn(at, "\r\n");
    }
    if (exit_at == NULL)
    {
        SDL_free(mode);
        (void)snprintf(why, whyn, "%s has no EXIT line; it was not changed.",
                       SX_NETWORK_STARTUP_MODE);
        return -1;
    }
    const size_t head = (size_t)(exit_at - mode);
    const size_t add = strlen(line) + 2u;
    char *out = SDL_malloc(mode_len + add + 1u);
    if (out == NULL)
    {
        SDL_free(mode);
        (void)snprintf(why, whyn, "Out of memory.");
        return -1;
    }
    memcpy(out, mode, head);
    (void)snprintf(out + head, add + 1u, "%s\r\n", line);
    memcpy(out + head + add, exit_at, mode_len - head);
    const bool wrote = file_write(path, out, mode_len + add);
    SDL_free(out);
    SDL_free(mode);
    if (!wrote)
    {
        (void)snprintf(why, whyn, "%s could not be written.", SX_NETWORK_STARTUP_MODE);
        return -1;
    }
    /* 2. the batch job and its output file, when missing */
    (void)snprintf(path, sizeof path, "%s/%s", root, SX_NETWORK_STARTUP_BATC);
    if (!file_make(path, "@ENTER SYSTEM,,,\r@MODE (SYSTEM)XMSG-STARTEX:MODE,,\r\033\033"))
    {
        (void)snprintf(why, whyn, "%s could not be written.", SX_NETWORK_STARTUP_BATC);
        return -1;
    }
    (void)snprintf(path, sizeof path, "%s/%s", root, SX_NETWORK_STARTUP_OUTPUT);
    if (!file_make(path, ""))
    {
        (void)snprintf(why, whyn, "%s could not be written.", SX_NETWORK_STARTUP_OUTPUT);
        return -1;
    }
    /* 3. the initial commands that run the job at boot, each only once */
    (void)snprintf(path, sizeof path, "%s/%s", root, SX_INITIAL_COMMANDS_FILE);
    char *init = NULL;
    size_t init_len = 0;
    if (file_read(path, &init, &init_len) < 0)
    {
        (void)snprintf(why, whyn, "%s could not be read.", SX_INITIAL_COMMANDS_FILE);
        return -1;
    }
    static const char *const NEEDED[] = {"SET-ERROR-DEVICE 1", "BATCH", SX_NETWORK_STARTUP_APPEND};
    /* the file's own line end: CR LF when it has one, else LF */
    const char *end = (init != NULL && strstr(init, "\r\n") != NULL) ? "\r\n" : "\n";
    char tail[256] = "";
    size_t tail_len = 0;
    if (init_len > 0u && init[init_len - 1u] != '\n' && init[init_len - 1u] != '\r')
    {
        tail_len += (size_t)snprintf(tail + tail_len, sizeof tail - tail_len, "%s", end);
    }
    for (size_t i = 0; i < sizeof NEEDED / sizeof NEEDED[0]; i++)
    {
        if (init == NULL || !has_line(init, NEEDED[i]))
        {
            tail_len += (size_t)snprintf(tail + tail_len, sizeof tail - tail_len, "%s%s", NEEDED[i],
                                         end);
        }
    }
    bool init_ok = true;
    if (tail_len > 0u)
    {
        char *all = SDL_malloc(init_len + tail_len + 1u);
        init_ok = all != NULL;
        if (all != NULL)
        {
            if (init_len > 0u)
            {
                memcpy(all, init, init_len);
            }
            memcpy(all + init_len, tail, tail_len);
            (void)snprintf(path, sizeof path, "%s/SINTRANX", root);
            (void)SDL_CreateDirectory(path);
            (void)snprintf(path, sizeof path, "%s/%s", root, SX_INITIAL_COMMANDS_FILE);
            init_ok = file_write(path, all, init_len + tail_len);
            SDL_free(all);
        }
    }
    SDL_free(init);
    if (!init_ok)
    {
        (void)snprintf(why, whyn, "%s could not be written.", SX_INITIAL_COMMANDS_FILE);
        return -1;
    }
    (void)snprintf(why, whyn, "Added to the start-up job: %s. Takes effect at the next start.",
                   line);
    return 0;
}

int sx_network_startup_remove(const char *root, const char *start, char *why, size_t whyn)
{
    const size_t want = (start != NULL) ? strlen(start) : 0u;
    if (root == NULL || why == NULL || whyn == 0u || want < 9u ||
        strncmp(start, "DEFINE-", 7) != 0 || strncmp(start, "DEFINE-LOCAL-SYSTEM", 19) == 0 ||
        start[want - 1u] != ',' || strpbrk(start, "\r\n") != NULL)
    {
        if (why != NULL && whyn != 0u)
        {
            (void)snprintf(why, whyn, "No line to take out.");
        }
        return -1;
    }
    char path[1024];
    (void)snprintf(path, sizeof path, "%s/%s", root, SX_NETWORK_STARTUP_MODE);
    char *mode = NULL;
    size_t mode_len = 0;
    const int got = file_read(path, &mode, &mode_len);
    if (got < 0)
    {
        (void)snprintf(why, whyn, "%s could not be read.", SX_NETWORK_STARTUP_MODE);
        return -1;
    }
    if (got == 0)
    {
        (void)snprintf(why, whyn, "The start-up job has no line %s...", start);
        return 1;
    }
    /* copy every line that does not begin with start, with its own line end */
    char *out = SDL_malloc(mode_len + 1u);
    if (out == NULL)
    {
        SDL_free(mode);
        (void)snprintf(why, whyn, "Out of memory.");
        return -1;
    }
    size_t out_len = 0;
    unsigned taken = 0;
    for (const char *at = mode; *at != '\0';)
    {
        const size_t n = strcspn(at, "\r\n");
        const size_t ends = strspn(at + n, "\r\n");
        if (n >= want && memcmp(at, start, want) == 0)
        {
            taken++;
        }
        else
        {
            memcpy(out + out_len, at, n + ends);
            out_len += n + ends;
        }
        at += n + ends;
    }
    bool wrote = true;
    if (taken > 0u)
    {
        wrote = file_write(path, out, out_len);
    }
    SDL_free(out);
    SDL_free(mode);
    if (!wrote)
    {
        (void)snprintf(why, whyn, "%s could not be written.", SX_NETWORK_STARTUP_MODE);
        return -1;
    }
    if (taken == 0u)
    {
        (void)snprintf(why, whyn, "The start-up job has no line %s...", start);
        return 1;
    }
    (void)snprintf(why, whyn, "Taken out of the start-up job: %s... Takes effect at the next start.",
                   start);
    return 0;
}

/* ---- the window ---- */

// clang-format off
enum
{
    LIST_CHARS = 72,
    LIST_ROWS = 18,
    ROWS_MAX = 64,
    REFRESH_MS = 2000
};
// clang-format on

typedef struct
{
    SxCalls c;
    const SxNetworkHost *host;
    bool system;        /* started by SYSTEM: the fields and buttons that add to the start-up job */
    uint32_t window;
    uint32_t bar;
    uint32_t close_item;
    uint32_t list;
    uint32_t name;      /* the system's name */
    uint32_t number;    /* its decimal number (Add system) or the name of the system between (Add route) */
    uint32_t add_system;
    uint32_t add_route;
    uint32_t remove_system;
    uint32_t remove_route;
    uint32_t fa_start; /* the COSMOS file server's Start and Stop (SYSTEM, with a service manager) */
    uint32_t fa_stop;
    uint32_t note;
    char rows[ROWS_MAX][SX_NETWORK_ROW_MAX];
    size_t row_count;
} Tool;

static void refresh(Tool *t)
{
    static char rows[ROWS_MAX][SX_NETWORK_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_network_rows(t->host, rows, ROWS_MAX);
    if (n == t->row_count && memcmp(rows, t->rows, n * sizeof rows[0]) == 0)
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
}

/* On the kernel thread: this system's XMSG number, for DEFINE-LOCAL-SYSTEM. */
static int number_call(void *arg)
{
    *(unsigned *)arg = (unsigned)mon_system()->xmsg_system_number;
    return 0;
}

/* A system name as XMSG-COMMAND's DEFINE- commands take it: letters, digits and -, 1 to 16. The
 * 16 is the most the window lets through; XMSG-COMMAND checks the name again when the job runs. */
static bool good_name(const char *s)
{
    const size_t n = strlen(s);
    return n > 0u && n <= 16u && strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") == n;
}

/* Upper case, spaces before and after taken off. */
static void field_text(Tool *t, uint32_t field, char *out, size_t n)
{
    char raw[64] = "";
    sx_calls_get_text(&t->c, field, raw, sizeof raw);
    const char *a = raw + strspn(raw, " ");
    size_t len = strlen(a);
    while (len > 0u && a[len - 1u] == ' ')
    {
        len--;
    }
    size_t i = 0;
    for (; i < len && i + 1u < n; i++)
    {
        out[i] = (char)SDL_toupper((unsigned char)a[i]);
    }
    out[i] = '\0';
}

/* Remove system or Remove route was clicked: only the name is needed. */
static void remove_line(Tool *t, bool route)
{
    char name[64];
    field_text(t, t->name, name, sizeof name);
    if (!good_name(name))
    {
        sx_calls_set_text(&t->c, t->note, "Type a system name: letters, digits and -, at most 16.");
        return;
    }
    char start[96];
    (void)snprintf(start, sizeof start, "%s,,%s,",
                   route ? "DEFINE-SYSTEM-ROUTE" : "DEFINE-REMOTE-NAME", name);
    char why[256];
    if (sx_network_startup_remove(sx_runner_root(t->host->runner), start, why, sizeof why) == 0)
    {
        sx_calls_set_text(&t->c, t->name, "");
        sx_calls_set_text(&t->c, t->number, "");
    }
    sx_calls_set_text(&t->c, t->note, why);
}

/* Start file server or Stop file server was clicked: the service manager does it, as the Services
 * window's Start and Stop do; a stop that would end other services asks first there, so here the
 * question is shown in the note and nothing is stopped. */
static void file_server(Tool *t, bool start)
{
    char why[256] = "";
    const int r = sx_svc_act(t->host->svc, "SYSTEM", start ? SX_SVC_START : SX_SVC_STOP,
                             t->host->fa_service, "", false, why, sizeof why);
    if (r == 0 && why[0] == '\0')
    {
        (void)snprintf(why, sizeof why, "COSMOS file server %s.", start ? "started" : "stopped");
    }
    else if (r == SX_SVC_ASK)
    {
        char q[320];
        (void)snprintf(q, sizeof q, "Not stopped: %s Stop it in the Services window.", why);
        sx_calls_set_text(&t->c, t->note, q);
        return;
    }
    sx_calls_set_text(&t->c, t->note, why);
    refresh(t);
}

/* Add system or Add route was clicked: the line into the start-up job, the answer into the note. */
static void add_line(Tool *t, bool route)
{
    char name[64];
    char other[64];
    field_text(t, t->name, name, sizeof name);
    field_text(t, t->number, other, sizeof other);
    char line[160];
    char why[256];
    if (!good_name(name))
    {
        sx_calls_set_text(&t->c, t->note, "Type a system name: letters, digits and -, at most 16.");
        return;
    }
    if (route)
    {
        if (!good_name(other))
        {
            sx_calls_set_text(&t->c, t->note, "Type the name of the system the route goes via.");
            return;
        }
        (void)snprintf(line, sizeof line, "DEFINE-SYSTEM-ROUTE,,%s,%s", name, other);
    }
    else
    {
        const size_t digits = strspn(other, "0123456789");
        if (digits == 0u || digits > 5u || other[digits] != '\0')
        {
            sx_calls_set_text(&t->c, t->note, "Type the system's number, in decimal.");
            return;
        }
        (void)snprintf(line, sizeof line, "DEFINE-REMOTE-NAME,,%s,%s", name, other);
    }
    unsigned number = 0;
    if (sx_kernel_call(sx_runner_kernel(t->host->runner), number_call, &number, NULL) != 0)
    {
        sx_calls_set_text(&t->c, t->note, "The kernel did not answer; nothing was written.");
        return;
    }
    if (sx_network_startup_add(sx_runner_root(t->host->runner), number, line, why, sizeof why) ==
        0)
    {
        sx_calls_set_text(&t->c, t->name, ""); /* ready for the next one */
        sx_calls_set_text(&t->c, t->number, "");
    }
    sx_calls_set_text(&t->c, t->note, why);
}

static bool make_window(Tool *t)
{
    static const SxRect NONE = {0, 0, 0, 0};
    const int m = SX_CALLS_MARGIN;
    const int gap = SX_CALLS_GAP;
    const int rh = sx_calls_row_h();
    const int list_w = sx_calls_list_w(LIST_CHARS);
    const int win_w = list_w + (2 * m);
    const int list_y = rh + m; /* the menu bar takes the first row */
    const int list_h = (LIST_ROWS * rh) + 2;
    const int fields_y = list_y + list_h + gap;
    const int buttons_y = fields_y + SX_CALLS_LINE;
    const bool fa = t->system && t->host->svc != NULL && t->host->fa_service != NULL;
    const int fa_y = buttons_y + SX_CALLS_LINE;
    const int note_y = t->system ? (fa ? fa_y : buttons_y) + SX_CALLS_LINE + 4 : fields_y;
    const int win_h = note_y + (2 * rh) + m;
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Network");
    if (t->window == 0)
    {
        return false;
    }
    t->bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "File");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){m, list_y, list_w, list_h},
                              "");
    bool ok = true;
    if (t->system)
    {
        int x = m;
        const uint32_t l1 = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                            (SxRect){x, fields_y + 4, 0, 0}, "Name:");
        x += sx_calls_label_w("Name:") + gap;
        const int name_w = sx_calls_list_w(16);
        t->name = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                                  (SxRect){x, fields_y, name_w, 0}, "");
        x += name_w + (3 * gap);
        const char *l2_text = "Number, or via:";
        const uint32_t l2 = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                            (SxRect){x, fields_y + 4, 0, 0}, l2_text);
        x += sx_calls_label_w(l2_text) + gap;
        t->number = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                                    (SxRect){x, fields_y, name_w, 0}, "");
        t->add_system = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                        (SxRect){m, buttons_y, 0, 0}, "Add system");
        t->add_route = sx_calls_create(
            &t->c, SX_WIN_BUTTON, t->window,
            (SxRect){m + sx_calls_button_w("Add system") + gap, buttons_y, 0, 0}, "Add route");
        int bx = m + sx_calls_button_w("Add system") + gap + sx_calls_button_w("Add route") +
                 (3 * gap);
        t->remove_system = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                           (SxRect){bx, buttons_y, 0, 0}, "Remove system");
        bx += sx_calls_button_w("Remove system") + gap;
        t->remove_route = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                          (SxRect){bx, buttons_y, 0, 0}, "Remove route");
        ok = l1 != 0 && l2 != 0 && t->name != 0 && t->number != 0 && t->add_system != 0 &&
             t->add_route != 0 && t->remove_system != 0 && t->remove_route != 0;
        if (fa)
        {
            t->fa_start = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                          (SxRect){m, fa_y, 0, 0}, "Start file server");
            t->fa_stop = sx_calls_create(
                &t->c, SX_WIN_BUTTON, t->window,
                (SxRect){m + sx_calls_button_w("Start file server") + gap, fa_y, 0, 0},
                "Stop file server");
            ok = ok && t->fa_start != 0 && t->fa_stop != 0;
        }
    }
    t->note = sx_calls_create(
        &t->c, SX_WIN_LABEL, t->window, (SxRect){m, note_y, win_w - (2 * m), 2 * rh},
        t->system ? "Add and Remove change XMSG-COMMAND lines in the start-up job; "
                    "they take effect at the next start."
                  : "Read only. Settings: SINTRANX/settings/XMSG.json in the root.");
    return ok && t->bar != 0 && file != 0 && t->close_item != 0 && t->list != 0 && t->note != 0;
}

static void tool_loop(Tool *t)
{
    if (!make_window(t))
    {
        return; /* refused; what was made is released with the program */
    }
    refresh(t);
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
            refresh(t);
        }
        if (t->system && ev.kind == SX_WIN_EV_CLICK &&
            (ev.element == t->add_system || ev.element == t->add_route))
        {
            add_line(t, ev.element == t->add_route);
        }
        if (t->system && ev.kind == SX_WIN_EV_CLICK &&
            (ev.element == t->remove_system || ev.element == t->remove_route))
        {
            remove_line(t, ev.element == t->remove_route);
        }
        if (t->fa_start != 0 && ev.kind == SX_WIN_EV_CLICK &&
            (ev.element == t->fa_start || ev.element == t->fa_stop))
        {
            file_server(t, ev.element == t->fa_start);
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
    const SxNetworkHost *h = host;
    Tool *t = (h != NULL && h->runner != NULL) ? SDL_calloc(1, sizeof *t) : NULL;
    if (t != NULL)
    {
        t->host = h;
        /* only SYSTEM may change XMSG's systems, as XMSG-COMMAND's DEFINE- commands are
         * SYSTEM's only (guide 08-xmsg-systems.md) */
        t->system = SDL_strcasecmp(p->user, "SYSTEM") == 0;
    }
    return t;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Network";
    tool_loop(t);
}

const SxNativeProgram *sx_network_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Network",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
