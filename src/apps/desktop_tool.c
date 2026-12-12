/*
 * desktop_tool.c - the "Desktop settings" window (see desktop_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "desktop_tool.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "wincalls.h"

/* True when the text has nothing but blanks. */
static bool blank(const char *text)
{
    for (; *text != '\0'; text++)
    {
        if (*text != ' ')
        {
            return false;
        }
    }
    return true;
}

const char *sx_desktop_tool_keys_field(SxDesktopKeys keys)
{
    if (keys == SX_DESKTOP_KEYS_PC)
    {
        return "pc";
    }
    return (keys == SX_DESKTOP_KEYS_SINTRAN) ? "sintran" : "";
}

int sx_desktop_tool_take(SxDesktopUser *u, const char *backdrop, const char *taskbar,
                         const char *keys, char *why, size_t whyn)
{
    if (u == NULL || backdrop == NULL || taskbar == NULL || keys == NULL || why == NULL ||
        whyn == 0)
    {
        return -1;
    }
    SxDesktopUser next = *u;
    char word[16] = "";
    {
        while (*keys == ' ')
        {
            keys++;
        }
        size_t len = strlen(keys);
        while (len > 0 && keys[len - 1] == ' ')
        {
            len--;
        }
        if (len >= sizeof word)
        {
            len = sizeof word - 1; /* too long for either word: refused below */
            word[0] = '?';
        }
        if (word[0] != '?')
        {
            (void)memcpy(word, keys, len);
            word[len] = '\0';
        }
    }
    if (word[0] == '\0')
    {
        next.keys = SX_DESKTOP_KEYS_SYSTEM;
    }
    else if (SDL_strcasecmp(word, "sintran") == 0)
    {
        next.keys = SX_DESKTOP_KEYS_SINTRAN;
    }
    else if (SDL_strcasecmp(word, "pc") == 0)
    {
        next.keys = SX_DESKTOP_KEYS_PC;
    }
    else
    {
        (void)snprintf(why, whyn, "Keys at @: type sintran or pc, or leave it empty.");
        return -1;
    }
    const struct
    {
        const char *text;
        const char *name;
        uint32_t *colour;
        bool *set;
        uint32_t builtin;
    } fields[2] = {
        {backdrop, "Backdrop", &next.backdrop, &next.has_backdrop, SX_DESKTOP_BACKDROP},
        {taskbar, "Task bar", &next.taskbar, &next.has_taskbar, SX_DESKTOP_TASKBAR}};
    for (int i = 0; i < 2; i++)
    {
        if (blank(fields[i].text))
        {
            *fields[i].colour = fields[i].builtin;
            *fields[i].set = false;
        }
        else if (sx_desktop_colour_take(fields[i].text, fields[i].colour) == 0)
        {
            *fields[i].set = true;
        }
        else
        {
            (void)snprintf(why, whyn, "%s: type a colour as #RRGGBB, or leave it empty.",
                           fields[i].name);
            return -1;
        }
    }
    *u = next;
    return 0;
}

void sx_desktop_tool_field(bool set, uint32_t colour, char *out, size_t n)
{
    if (out == NULL || n == 0)
    {
        return;
    }
    if (set)
    {
        (void)snprintf(out, n, "#%06X", (unsigned)(colour & 0xFFFFFFu));
    }
    else
    {
        out[0] = '\0';
    }
}

typedef struct
{
    SxCalls c;
    const SxDesktopHost *host;
    char user[40];
    uint32_t login;
    SxDesktopUser desk; /* the user's file as read or last saved */
    uint32_t window;
    uint32_t backdrop; /* the fields */
    uint32_t taskbar;
    uint32_t keys;
    uint32_t save;    /* the buttons */
    uint32_t builtin;
    uint32_t note;
    uint32_t close_item; /* File, Close: as the close box */
} Tool;

// clang-format off
enum
{
    FIELD_CHARS = 9, /* "#RRGGBB" and room for the cursor */
    NOTE_ROWS = 3    /* the note wraps over this many rows */
};
// clang-format on

static void show_fields(Tool *t)
{
    char text[16];
    sx_desktop_tool_field(t->desk.has_backdrop, t->desk.backdrop, text, sizeof text);
    sx_calls_set_text(&t->c, t->backdrop, text);
    sx_desktop_tool_field(t->desk.has_taskbar, t->desk.taskbar, text, sizeof text);
    sx_calls_set_text(&t->c, t->taskbar, text);
    sx_calls_set_text(&t->c, t->keys, sx_desktop_tool_keys_field(t->desk.keys));
}

/* The user's file written with next; on success the desktop is told. */
static void save(Tool *t, const SxDesktopUser *in)
{
    char why[512] = "";
    SxConsole *con = sx_console_create();
    SxSession *s = (con != NULL) ? sx_session_create_plain(t->host->runner, con, t->user, t->login)
                                 : NULL;
    const int rc = (s != NULL) ? sx_desktop_user_save(t->host->runner, s, t->user, in, why,
                                                      sizeof why)
                               : -1;
    if (s != NULL)
    {
        sx_session_destroy(t->host->runner, s);
    }
    sx_console_destroy(con);
    if (rc != 0)
    {
        char note[600];
        (void)snprintf(note, sizeof note, "Not saved: %s", (why[0] != '\0') ? why : "no session");
        sx_calls_set_text(&t->c, t->note, note);
        return;
    }
    t->desk = *in;
    show_fields(t);
    sx_calls_set_text(&t->c, t->note, "Saved. The desktop uses it at once.");
    if (t->host->changed != NULL)
    {
        t->host->changed(t->host->ctx, t->user);
    }
}

static void act_save(Tool *t)
{
    char backdrop[64] = "";
    char taskbar[64] = "";
    char keys[64] = "";
    char why[160] = "";
    sx_calls_get_text(&t->c, t->backdrop, backdrop, sizeof backdrop);
    sx_calls_get_text(&t->c, t->taskbar, taskbar, sizeof taskbar);
    sx_calls_get_text(&t->c, t->keys, keys, sizeof keys);
    SxDesktopUser next = t->desk;
    if (sx_desktop_tool_take(&next, backdrop, taskbar, keys, why, sizeof why) != 0)
    {
        sx_calls_set_text(&t->c, t->note, why);
        return;
    }
    save(t, &next);
}

static bool make_window(Tool *t, const char *note)
{
    static const SxRect NONE = {0, 0, 0, 0};
    const int m = SX_CALLS_MARGIN;
    const int gap = SX_CALLS_GAP;
    const int rh = sx_calls_row_h();
    static const char BACKDROP[] = "Backdrop:";
    static const char TASKBAR[] = "Task bar:";
    static const char KEYS[] = "Keys at @:";
    static const char SAVE[] = "Save";
    static const char BUILTIN[] = "Built-in colours";
    const int label_w = SDL_max(SDL_max(sx_calls_label_w(BACKDROP), sx_calls_label_w(TASKBAR)),
                                sx_calls_label_w(KEYS));
    const int field_w = sx_calls_list_w(FIELD_CHARS);
    const int fields_w = label_w + gap + field_w;
    const int buttons_w = sx_calls_button_w(SAVE) + gap + sx_calls_button_w(BUILTIN);
    const int inner_w = SDL_max(SDL_max(fields_w, buttons_w), sx_calls_list_w(36));
    const int win_w = inner_w + (2 * m);
    const int top = rh + m; /* below the menu bar */
    const int row2 = top + SX_CALLS_LINE;
    const int row3 = row2 + SX_CALLS_LINE;
    const int button_y = row3 + SX_CALLS_LINE + 4;
    const int note_y = button_y + SX_CALLS_LINE + 4;
    t->window = sx_calls_open(&t->c, win_w, note_y + (NOTE_ROWS * rh) + m, SX_WIN_FLAG_MINIMISE,
                              "Desktop settings");
    if (t->window == 0)
    {
        return false;
    }
    const uint32_t bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, bar, NONE, "File");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    const uint32_t l1 = sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){m, top + 4, 0, 0},
                                        BACKDROP);
    t->backdrop = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                                  (SxRect){m + label_w + gap, top, field_w, 0}, "");
    const uint32_t l2 = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                        (SxRect){m, row2 + 4, 0, 0}, TASKBAR);
    t->taskbar = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                                 (SxRect){m + label_w + gap, row2, field_w, 0}, "");
    const uint32_t l3 = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                        (SxRect){m, row3 + 4, 0, 0}, KEYS);
    t->keys = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                              (SxRect){m + label_w + gap, row3, field_w, 0}, "");
    t->save = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window, (SxRect){m, button_y, 0, 0}, SAVE);
    t->builtin = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                 (SxRect){m + sx_calls_button_w(SAVE) + gap, button_y, 0, 0},
                                 BUILTIN);
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, inner_w, NOTE_ROWS * rh}, note);
    return bar != 0 && file != 0 && t->close_item != 0 && l1 != 0 && l2 != 0 && l3 != 0 &&
           t->backdrop != 0 && t->taskbar != 0 && t->keys != 0 && t->save != 0 && t->builtin != 0 && t->note != 0;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Desktop settings";
    char why[512] = "";
    sx_desktop_user_defaults(&t->desk);
    if (sx_desktop_user_load(sx_runner_kernel(t->host->runner), t->user, &t->desk, why,
                             sizeof why) != 0)
    {
        sx_desktop_user_defaults(&t->desk); /* refused: the built-in colours are shown */
    }
    if (!make_window(t, (why[0] != '\0') ? why
                                         : "Colours as #RRGGBB; empty is the built-in colour. "
                                           "Keys at @: sintran or pc, empty is the system's. "
                                           "Kept in your DESKTOP:SXCF."))
    {
        return; /* refused; what was made is released with the program */
    }
    show_fields(t);
    SxCallsEvent ev;
    while (sx_calls_wait(&t->c, &ev)) /* false: the program is being stopped */
    {
        if (ev.window != t->window)
        {
            continue;
        }
        if (ev.kind == SX_WIN_EV_CLOSE ||
            (ev.kind == SX_WIN_EV_CLICK && ev.element == t->close_item))
        {
            break;
        }
        if (ev.kind == SX_WIN_EV_CLICK && ev.element == t->save)
        {
            act_save(t);
        }
        else if (ev.kind == SX_WIN_EV_CLICK && ev.element == t->builtin)
        {
            SxDesktopUser next;
            sx_desktop_user_defaults(&next);
            next.keys = t->desk.keys; /* the colours only; the keys line stays */
            save(t, &next);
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
    const SxDesktopHost *h = host;
    Tool *t = (h != NULL && h->runner != NULL) ? SDL_calloc(1, sizeof *t) : NULL;
    if (t == NULL)
    {
        return NULL;
    }
    t->host = h;
    (void)snprintf(t->user, sizeof t->user, "%s", p->user);
    t->login = p->session;
    return t;
}

const SxNativeProgram *sx_desktop_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Desktop settings",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = false, /* the user's own file only */
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
