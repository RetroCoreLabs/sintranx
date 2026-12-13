/*
 * services_tool.c - "Services", SYSTEM's tool for sintranx's services (services_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "services_tool.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "editdialogs.h"
#include "wincalls.h"

#define NAMES_MAX 512

/* ---- the actions ---- */

/* Stop now and wait: the host's way, or the manager's with no text for users. */
static int stop_now(const SxSvcHost *h, const char *name, const char *user, char *why,
                    size_t whyn)
{
    if (h->stop != NULL)
    {
        return h->stop(h->ctx, name, user, why, whyn);
    }
    if (sx_services_stop_begin(h->services, name, user, why, whyn) != 0)
    {
        return -1;
    }
    sx_services_stop_run(h->services, name, NULL);
    (void)snprintf(why, whyn, "service %s stopped", name);
    return 0;
}

/* The question before a stop: the services it stops too and who is connected to any of them.
 * false: nothing to ask. */
static bool stop_question(SxServices *s, const char *name, char *text, size_t n)
{
    char deps[NAMES_MAX];
    char users[NAMES_MAX] = "";
    const size_t nd = sx_services_dependants(s, name, deps, sizeof deps);
    size_t nu = sx_services_users(s, name, users, sizeof users);
    /* The users of the dependants: their names after the service's own. */
    char one[SX_SERVICE_NAME_MAX + 1];
    for (const char *p = deps; nd > 0 && *p != '\0';)
    {
        size_t len = strcspn(p, ",");
        (void)snprintf(one, sizeof one, "%.*s", (int)len, p);
        char more[NAMES_MAX];
        const size_t used = strlen(users);
        if (sx_services_users(s, one, more, sizeof more) > 0)
        {
            /* Cut when the list is full, on purpose: the question shows what fits. */
            const int k = snprintf(users + used, sizeof users - used, "%s%s",
                                   (used > 0) ? ", " : "", more);
            if (k < 0)
            {
                users[used] = '\0';
            }
            nu++;
        }
        p += len;
        p += (*p == ',') ? 2 : 0; /* ", " */
    }
    if (nd == 0 && nu == 0)
    {
        return false;
    }
    (void)snprintf(text, n, "Stop service %s?%s%s%s%s%s", name, (nd > 0) ? " It also stops: " : "",
                   (nd > 0) ? deps : "", (nd > 0) ? "." : "", (nu > 0) ? " Connected: " : "",
                   (nu > 0) ? users : "");
    if (nu > 0)
    {
        const size_t used = strlen(text);
        (void)snprintf(text + used, n - used, ". They are told and their connections end.");
    }
    return true;
}

/* Stop, or restart: stop when it runs, then start. */
static int stop_or_restart(const SxSvcHost *h, const char *user, SxSvcAction a, const char *name,
                           bool asked, char *why, size_t whyn)
{
    SxServiceState st = SX_SERVICE_STOPPED;
    if (sx_services_state(h->services, name, &st) != 0)
    {
        (void)snprintf(why, whyn, "no service %s", (name != NULL) ? name : "");
        return -1;
    }
    if (a == SX_SVC_RESTART && st == SX_SERVICE_STOPPED)
    {
        return sx_services_start(h->services, name, user, why, whyn);
    }
    if (st == SX_SERVICE_RUNNING && !asked && SDL_strcasecmp(user, SX_SERVICES_ADMIN) == 0 &&
        stop_question(h->services, name, why, whyn))
    {
        return SX_SVC_ASK;
    }
    if (stop_now(h, name, user, why, whyn) != 0)
    {
        return -1;
    }
    return (a == SX_SVC_STOP) ? 0 : sx_services_start(h->services, name, user, why, whyn);
}

/* Room for the Settings text of a record: every parameter as name=value and a space. */
#define SETTINGS_TEXT_MAX \
    (SX_SERVICE_PARAMS_MAX * (SX_SERVICE_PARAM_NAME_MAX + SX_SERVICE_PARAM_VALUE_MAX + 2))

/* "port=22 address=x": each pair set in turn; the first refusal stops (those before it are
 * saved). */
static int set_settings(const SxSvcHost *h, const char *user, const char *name, const char *value,
                        char *why, size_t whyn)
{
    const char *p = (value != NULL) ? value : "";
    int done = 0;
    while (*p != '\0')
    {
        while (*p == ' ')
        {
            p++;
        }
        const char *end = p;
        while (*end != ' ' && *end != '\0')
        {
            end++;
        }
        if (end == p)
        {
            break;
        }
        char pair[SX_SERVICE_PARAM_NAME_MAX + SX_SERVICE_PARAM_VALUE_MAX + 2];
        const size_t len = (size_t)(end - p);
        const char *eq = memchr(p, '=', len);
        if (eq == NULL || eq == p || len >= sizeof pair)
        {
            (void)snprintf(why, whyn, "settings are name=value with spaces between, such as "
                                      "port=2222 address=127.0.0.1");
            return -1;
        }
        memcpy(pair, p, len);
        pair[len] = '\0';
        pair[eq - p] = '\0';
        if (sx_services_set_param(h->services, name, user, pair, pair + (eq - p) + 1, why, whyn) !=
            0)
        {
            return -1;
        }
        done++;
        p = end;
    }
    if (done == 0)
    {
        (void)snprintf(why, whyn, "settings are name=value with spaces between, such as "
                                  "port=2222 address=127.0.0.1");
        return -1;
    }
    return 0;
}

void sx_svc_settings_text(const SxServiceRecord *r, char *out, size_t n)
{
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; r != NULL && i < r->param_count && used < n; i++)
    {
        const int w = snprintf(out + used, n - used, "%s%s=%s", (i > 0) ? " " : "",
                               r->params[i].name, r->params[i].value);
        used = (w > 0) ? used + (size_t)w : used;
    }
}

void sx_svc_detail(SxServices *s, const char *name, char *out, size_t n)
{
    SxServiceRecord r;
    out[0] = '\0';
    if (sx_services_record(s, name, &r) != 0)
    {
        return;
    }
    char problem[256] = "";
    char settings[SETTINGS_TEXT_MAX];
    SxServiceState st = SX_SERVICE_STOPPED;
    (void)sx_services_state(s, name, &st);
    (void)sx_services_problem(s, name, problem, sizeof problem);
    sx_svc_settings_text(&r, settings, sizeof settings);
    /* What it runs: SINTRANX:name is a part built into sintranx; any other name is an ND
     * program (service_file.h: those wait for the RT program loader). */
    const bool built_in = SDL_strncasecmp(r.program, "SINTRANX:", 9) == 0;
    (void)snprintf(out, n, "%s%s%sProgram: %s%s. Settings: %s. Comment: %s.",
                   (problem[0] != '\0' && st == SX_SERVICE_STOPPED) ? "FAILED: " : "",
                   (st == SX_SERVICE_STOPPED) ? problem : "",
                   (problem[0] != '\0' && st == SX_SERVICE_STOPPED) ? ". " : "",
                   (r.program[0] != '\0') ? r.program : "not given",
                   (r.program[0] == '\0') ? ""
                   : built_in             ? " (built into sintranx)"
                                          : " (an ND program)",
                   (settings[0] != '\0') ? settings : "none",
                   (r.comment[0] != '\0') ? r.comment : "none");
}

int sx_svc_act(const SxSvcHost *h, const char *user, SxSvcAction a, const char *name,
               const char *value, bool asked, char *why, size_t whyn)
{
    if (h == NULL || h->services == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    switch (a)
    {
    case SX_SVC_START:
        return sx_services_start(h->services, name, user, why, whyn);
    case SX_SVC_STOP:
    case SX_SVC_RESTART:
        return stop_or_restart(h, user, a, name, asked, why, whyn);
    case SX_SVC_AUTOMATIC:
        return sx_services_set_start(h->services, name, user, SX_SERVICE_BOOT, why, whyn);
    case SX_SVC_MANUAL:
        return sx_services_set_start(h->services, name, user, SX_SERVICE_MANUAL, why, whyn);
    case SX_SVC_DISABLED:
        return sx_services_set_start(h->services, name, user, SX_SERVICE_DISABLED, why, whyn);
    case SX_SVC_DEPENDS:
        return sx_services_set_after(h->services, name, user, (value != NULL) ? value : "", why,
                                     whyn);
    case SX_SVC_SETTINGS:
        return set_settings(h, user, name, value, why, whyn);
    case SX_SVC_COMMENT:
        return sx_services_set_comment(h->services, name, user, (value != NULL) ? value : "",
                                       why, whyn);
    default:
        (void)snprintf(why, whyn, "an unknown action");
        return -1;
    }
}

/* The tool's word for a start. */
static const char *mode_word(SxServiceStart start)
{
    switch (start)
    {
    case SX_SERVICE_BOOT:
        return "Automatic";
    case SX_SERVICE_DISABLED:
        return "Disabled";
    default:
        return "Manual";
    }
}

/* "A,B" for a record's AFTER; "-" none. */
static void depends_text(const SxServiceRecord *r, char *out, size_t n)
{
    size_t used = 0;
    (void)snprintf(out, n, "-");
    for (size_t i = 0; i < r->after_count && used < n; i++)
    {
        const int w = snprintf(out + used, n - used, "%s%s", (i > 0) ? "," : "", r->after[i]);
        used = (w > 0) ? used + (size_t)w : used;
    }
}

size_t sx_svc_rows(SxServices *s, char rows[][SX_SVC_ROW_MAX], size_t max)
{
    static const char *const STATES[] = {"stopped", "running", "stopping"};
    size_t n = 0;
    SxServiceRecord r;
    while (rows != NULL && n < max && sx_services_record_at(s, n, &r) == 0)
    {
        SxServiceState st = SX_SERVICE_STOPPED;
        char problem[8] = "";
        (void)sx_services_state(s, r.name, &st);
        (void)sx_services_problem(s, r.name, problem, sizeof problem);
        char deps[SX_SERVICE_AFTER_MAX * (SX_SERVICE_NAME_MAX + 1) + 2];
        depends_text(&r, deps, sizeof deps);
        (void)snprintf(rows[n], SX_SVC_ROW_MAX, "%-8s %-9s %-10s %s",
                       r.name, (problem[0] != '\0' && st == SX_SERVICE_STOPPED) ? "failed"
                                                                                : STATES[st],
                       mode_word(r.start), deps);
        n++;
    }
    return n;
}

/* ---- the window ---- */

/* The list's columns, characters: Name, State, Start mode (sx_svc_rows writes them so), then
 * Depends on, which gets the rest of LIST_CHARS. */
static const int COLUMNS[] = {8, 9, 10, 0};
static const char *const HEADINGS[] = {"Name", "State", "Start mode", "Depends on"};

// clang-format off
enum
{
    LIST_CHARS = 48,  /* a row: 8 + 9 + 10 and the spaces, then 18 for Depends on */
    LIST_ROWS = 6,
    NOTE_ROWS = 3,    /* the note wraps over this many rows */
    FIELD_CHARS = 24, /* the Depends on field */
    ROWS_MAX = SX_SERVICES_MAX,
    REFRESH_MS = 1000
};
// clang-format on

/* The buttons, left to right: their texts and actions. */
static const struct
{
    const char *text;
    SxSvcAction action;
} BUTTONS[] = {{"Start", SX_SVC_START},         {"Stop", SX_SVC_STOP},
               {"Restart", SX_SVC_RESTART},     {"Automatic", SX_SVC_AUTOMATIC},
               {"Manual", SX_SVC_MANUAL},       {"Disabled", SX_SVC_DISABLED}};
#define BUTTON_COUNT (sizeof BUTTONS / sizeof BUTTONS[0])

typedef struct
{
    SxCalls c;
    SxSvcHost host;
    char user[SX_NATIVE_USER_MAX];
    uint32_t window;
    uint32_t bar;                     /* the menu bar: File and Service */
    uint32_t close_item;              /* File, Close: as the close box */
    uint32_t menu_item[BUTTON_COUNT]; /* Service: one item a button, the same action */
    uint32_t list;
    uint32_t button[BUTTON_COUNT];
    uint32_t field;
    uint32_t set;
    uint32_t settings;     /* the Settings field: name=value pairs */
    uint32_t settings_set; /* its Set button */
    uint32_t comment;      /* the Comment field */
    uint32_t comment_set;  /* its Set button */
    uint32_t note;
    char rows[ROWS_MAX][SX_SVC_ROW_MAX];
    size_t row_count;
    uint32_t chosen; /* the chosen row; SX_WIN_NO_ROW none */
} Tool;

/* The name of the chosen service; "" none. */
static void chosen_name(const Tool *t, char *out, size_t n)
{
    SxServiceRecord r;
    out[0] = '\0';
    if (t->chosen != SX_WIN_NO_ROW && sx_services_record_at(t->host.services, t->chosen, &r) == 0)
    {
        (void)snprintf(out, n, "%s", r.name);
    }
}

/* Put the rows in the list again when they changed; the chosen row stays chosen. */
static void refresh(Tool *t)
{
    char rows[ROWS_MAX][SX_SVC_ROW_MAX];
    const size_t n = sx_svc_rows(t->host.services, rows, ROWS_MAX);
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
    if (t->chosen != SX_WIN_NO_ROW && t->chosen < n)
    {
        (void)sx_calls_set(&t->c, t->list, SX_WIN_PROP_VALUE, t->chosen);
    }
}

/* A row was chosen: its depends-on into the field, why it was refused into the note. */
static void choose(Tool *t, uint32_t row)
{
    SxServiceRecord r;
    t->chosen = row;
    if (sx_services_record_at(t->host.services, row, &r) != 0)
    {
        return;
    }
    char deps[SX_SERVICE_AFTER_MAX * (SX_SERVICE_NAME_MAX + 1) + 2];
    depends_text(&r, deps, sizeof deps);
    sx_calls_set_text(&t->c, t->field, (strcmp(deps, "-") == 0) ? "" : deps);
    char settings[SETTINGS_TEXT_MAX];
    sx_svc_settings_text(&r, settings, sizeof settings);
    sx_calls_set_text(&t->c, t->settings, settings);
    sx_calls_set_text(&t->c, t->comment, r.comment);
    char detail[640];
    sx_svc_detail(t->host.services, r.name, detail, sizeof detail);
    sx_calls_set_text(&t->c, t->note, detail);
}

/* A button's action on the chosen service; a stop that ends more asks first. */
static void act(Tool *t, SxSvcAction a)
{
    char name[SX_SERVICE_NAME_MAX + 1];
    char value[SX_SERVICE_COMMENT_MAX + 8] = "";
    char why[640] = "";
    chosen_name(t, name, sizeof name);
    if (name[0] == '\0')
    {
        sx_calls_set_text(&t->c, t->note, "Choose a service in the list first.");
        return;
    }
    if (a == SX_SVC_DEPENDS || a == SX_SVC_SETTINGS || a == SX_SVC_COMMENT)
    {
        const uint32_t from = (a == SX_SVC_DEPENDS)    ? t->field
                              : (a == SX_SVC_SETTINGS) ? t->settings
                                                       : t->comment;
        sx_calls_get_text(&t->c, from, value, sizeof value);
    }
    int rc = sx_svc_act(&t->host, t->user, a, name, value, false, why, sizeof why);
    if (rc == SX_SVC_ASK)
    {
        static const char *const ASK[3] = {"Stop", "Cancel", NULL};
        rc = (sx_dlg_ask(&t->c, "Stop a service", why, ASK) == 0)
                 ? sx_svc_act(&t->host, t->user, a, name, value, true, why, sizeof why)
                 : 0;
        if (rc == 0 && SDL_strstr(why, "Stop service") == why)
        {
            (void)snprintf(why, sizeof why, "service %s: not stopped", name);
        }
    }
    /* The list first, then the note: the note's change says the action is done (as the Users
     * tool, users_tool.c act). */
    refresh(t);
    sx_calls_set_text(&t->c, t->note, why);
}

/* The menu bar: File (Close) and Service (an item for each button, in the buttons' order). */
static bool make_menus(Tool *t)
{
    static const SxRect NONE = {0, 0, 0, 0};
    t->bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "File");
    const uint32_t service = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "Service");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    bool ok = t->bar != 0 && file != 0 && service != 0 && t->close_item != 0;
    for (size_t i = 0; i < BUTTON_COUNT; i++)
    {
        t->menu_item[i] = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, service, NONE, BUTTONS[i].text);
        ok = ok && t->menu_item[i] != 0;
    }
    /* make_window placed everything one row down for it */
    return ok && (int)sx_calls_get(&t->c, t->bar, SX_WIN_PROP_H) == sx_calls_row_h();
}

/* Make the window; false when a part of it was refused. */
static bool make_window(Tool *t)
{
    /* Every size from the texts (wincalls.h layout): the list fits LIST_CHARS, the window fits
     * the list, each row of controls starts after the widest row label. */
    const int m = SX_CALLS_MARGIN;
    const int gap = SX_CALLS_GAP;
    const int rh = sx_calls_row_h();
    const int list_w = sx_calls_list_w(LIST_CHARS);
    const int win_w = list_w + (2 * m);
    /* The menu bar lies along the top of the content (window-call-design.md, Menus); a bar made
     * with height 0 is one row high (wincall.c), so everything else starts one row lower. */
    const int head_y = rh + m;
    const int list_y = head_y + rh;
    const int list_h = (LIST_ROWS * rh) + 2;
    const int run_y = list_y + list_h + gap + 4;
    const int mode_y = run_y + SX_CALLS_LINE;
    const int deps_y = mode_y + SX_CALLS_LINE;
    const int settings_y = deps_y + SX_CALLS_LINE;
    const int comment_y = settings_y + SX_CALLS_LINE;
    const int note_y = comment_y + SX_CALLS_LINE + 4;
    const int win_h = note_y + (NOTE_ROWS * rh) + m;
    const int controls_x = m + sx_calls_label_w("Start mode:") + (2 * gap);
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Services");
    if (t->window == 0 || !make_menus(t))
    {
        return false;
    }
    char heading[SX_SVC_ROW_MAX];
    sx_calls_columns(heading, sizeof heading, COLUMNS, HEADINGS, 4);
    /* The heading lines up with the rows: the list's frame and padding before them. */
    const uint32_t head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                          (SxRect){m + 7, head_y, 0, 0}, heading);
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window,
                              (SxRect){m, list_y, list_w, list_h}, "");
    static const char *const ROW_LABELS[5] = {"Run:", "Start mode:", "Depends on:", "Settings:",
                                              "Comment:"};
    const int row_y[5] = {run_y, mode_y, deps_y, settings_y, comment_y};
    bool ok = t->window != 0 && head != 0 && t->list != 0;
    for (int i = 0; i < 5; i++)
    {
        ok = ok && sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                   (SxRect){m, row_y[i] + ((i >= 2) ? 4 : 0), 0, 0},
                                   ROW_LABELS[i]) != 0;
    }
    int x = controls_x;
    for (size_t i = 0; i < BUTTON_COUNT; i++)
    {
        x = (i == 3) ? controls_x : x; /* Start / Stop / Restart, then the start modes */
        t->button[i] = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                       (SxRect){x, (i < 3) ? run_y : mode_y, 0, 0},
                                       BUTTONS[i].text);
        x += sx_calls_button_w(BUTTONS[i].text) + gap;
    }
    const int field_w = sx_calls_list_w(FIELD_CHARS);
    t->field = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                               (SxRect){controls_x, deps_y, field_w, 0}, "");
    t->set = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                             (SxRect){controls_x + field_w + gap, deps_y, 0, 0}, "Set");
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, win_w - (2 * m), NOTE_ROWS * rh},
                              "Choose a service. Changes are saved in SINTRANX/services/NAME.json.");
    /* Settings and Comment: a field as wide as the room left after its Set button. */
    const int wide_w = win_w - m - controls_x - gap - sx_calls_button_w("Set");
    t->settings = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                                  (SxRect){controls_x, settings_y, wide_w, 0}, "");
    t->settings_set = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                      (SxRect){controls_x + wide_w + gap, settings_y, 0, 0}, "Set");
    t->comment = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                                 (SxRect){controls_x, comment_y, wide_w, 0}, "");
    t->comment_set = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                     (SxRect){controls_x + wide_w + gap, comment_y, 0, 0}, "Set");
    ok = ok && t->field != 0 && t->set != 0 && t->note != 0 && t->settings != 0 &&
         t->settings_set != 0 && t->comment != 0 && t->comment_set != 0;
    for (size_t i = 0; i < BUTTON_COUNT; i++)
    {
        ok = ok && t->button[i] != 0;
    }
    return ok;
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
        else if ((ev.kind == SX_WIN_EV_VALUE || ev.kind == SX_WIN_EV_ROW) && ev.element == t->list)
        {
            choose(t, ev.value);
        }
        else if ((ev.kind == SX_WIN_EV_CLICK && ev.element == t->set) ||
                 (ev.kind == SX_WIN_EV_ENTER && ev.element == t->field))
        {
            act(t, SX_SVC_DEPENDS);
        }
        else if ((ev.kind == SX_WIN_EV_CLICK && ev.element == t->settings_set) ||
                 (ev.kind == SX_WIN_EV_ENTER && ev.element == t->settings))
        {
            act(t, SX_SVC_SETTINGS);
        }
        else if ((ev.kind == SX_WIN_EV_CLICK && ev.element == t->comment_set) ||
                 (ev.kind == SX_WIN_EV_ENTER && ev.element == t->comment))
        {
            act(t, SX_SVC_COMMENT);
        }
        for (size_t i = 0; ev.kind == SX_WIN_EV_CLICK && i < BUTTON_COUNT; i++)
        {
            if (ev.element == t->button[i] || ev.element == t->menu_item[i])
            {
                act(t, BUTTONS[i].action);
            }
        }
    }
    sx_calls_close(&t->c, t->window);
}

static void *tool_create(SxProgram *p, void *host)
{
    const SxSvcHost *h = host;
    if (h == NULL || h->services == NULL)
    {
        return NULL;
    }
    Tool *t = SDL_calloc(1, sizeof *t);
    if (t == NULL)
    {
        return NULL;
    }
    t->host = *h;
    t->chosen = SX_WIN_NO_ROW;
    (void)snprintf(t->user, sizeof t->user, "%.*s", (int)sizeof t->user - 1, p->user);
    return t;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Services";
    t->c.box_flags = SX_WIN_FLAG_SYSTEM; /* its questions in the system's box, with its band */
    tool_loop(t);
}

const SxNativeProgram *sx_services_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Services",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = true, /* it changes the whole system */
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = SDL_free};
    return &ROW;
}
