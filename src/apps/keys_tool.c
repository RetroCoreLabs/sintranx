/*
 * keys_tool.c - the "Keyboard keys" and "Key list" windows (see keys_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "keys_tool.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "keyboard_setting.h"
#include "wincalls.h"

/* ---- the rows ---- */

/* The text of a TDV key for a row: rt_keymap_title, or "none". */
static void key_text(int key, RtLanguage language, char *out, size_t n)
{
    if (key < 0)
    {
        (void)snprintf(out, n, "none");
        return;
    }
    (void)rt_keymap_title(key, language, out, n);
}

size_t sx_keys_slot_rows(const RtKeymap *map, char rows[][SX_KEYS_ROW_MAX], size_t max)
{
    if (map == NULL || rows == NULL)
    {
        return 0;
    }
    int count = 0;
    const RtKeymapSlot *slots = rt_keymap_slots(&count);
    size_t n = 0;
    for (int i = 0; i < count && n < max; i++)
    {
        char key[96];
        /* An ALT slot: the key rt_keymap_alt gives. A plain slot (Home, F1, Shift+F1 ...): the
         * user's key, or when unchanged the key it has at the start (rt_keymap_first). */
        int sent = 0;
        if ((slots[i].mods & RT_MOD_ALT) != 0u)
        {
            sent = rt_keymap_alt(map, slots[i].host, false);
        }
        else
        {
            sent = rt_keymap_plain(map, slots[i].host, slots[i].mods);
            if (sent == RT_KEYMAP_DEFAULT)
            {
                sent = rt_keymap_first(i);
            }
        }
        key_text(sent, RT_LANG_NORWEGIAN, key, sizeof key);
        (void)snprintf(rows[n], SX_KEYS_ROW_MAX, "%-14s %s%s", slots[i].name, key,
                       (map->key[i] != RT_KEYMAP_DEFAULT) ? "  (changed)" : "");
        n++;
    }
    return n;
}

size_t sx_keys_choice_rows(RtLanguage language, char rows[][SX_KEYS_ROW_MAX], size_t max)
{
    if (rows == NULL)
    {
        return 0;
    }
    size_t n = 0;
    if (n < max)
    {
        (void)snprintf(rows[n++], SX_KEYS_ROW_MAX, "Default (the key it sends at the start)");
    }
    if (n < max)
    {
        (void)snprintf(rows[n++], SX_KEYS_ROW_MAX, "None (it sends no key)");
    }
    for (int key = 0; key < rt_keys_count() && n < max; key++)
    {
        (void)rt_keymap_title(key, language, rows[n], SX_KEYS_ROW_MAX);
        n++;
    }
    return n;
}

int sx_keys_choose(RtKeymap *map, int slot, size_t choice)
{
    if (map == NULL || slot < 0 || slot >= RT_KEYMAP_SLOTS ||
        choice >= (size_t)rt_keys_count() + SX_KEYS_CHOICE_FIRST_KEY)
    {
        return -1;
    }
    if (choice == SX_KEYS_CHOICE_DEFAULT)
    {
        map->key[slot] = RT_KEYMAP_DEFAULT;
    }
    else if (choice == SX_KEYS_CHOICE_NONE)
    {
        map->key[slot] = RT_KEYMAP_NONE;
    }
    else
    {
        map->key[slot] = (int)(choice - SX_KEYS_CHOICE_FIRST_KEY);
    }
    return 0;
}

size_t sx_keys_help_rows(const RtKeymap *map, RtLanguage language, char rows[][SX_KEYS_ROW_MAX],
                         size_t max)
{
    if (rows == NULL)
    {
        return 0;
    }
    size_t n = 0;
    for (int key = 0; key < rt_keys_count() && n < max; key++)
    {
        char title[64];
        char by[96];
        (void)rt_keymap_title(key, language, title, sizeof title);
        if (rt_keymap_sent_by(map, key, by, sizeof by) == 0)
        {
            (void)snprintf(by, sizeof by, "-");
        }
        (void)snprintf(rows[n], SX_KEYS_ROW_MAX, "%-30s %s", title, by);
        n++;
    }
    return n;
}

/* ---- what the two windows share ---- */

typedef struct
{
    SxCalls c;
    const SxKeysHost *host;
    char user[40];
    uint32_t login;
    SxKeyboardUser keys; /* the user's file as read */
    RtLanguage language; /* the file's language, else the system's */
    uint32_t window;
    uint32_t slots;   /* Keyboard keys: the slot list */
    uint32_t choices; /* Keyboard keys: the choice list */
    uint32_t list;    /* Key list: the rows */
    uint32_t button[3];
    uint32_t note;
} Tool;

/* The user's file into t->keys; a refused file is named in the note text. */
static void read_keys(Tool *t, char *why, size_t whyn)
{
    sx_keyboard_user_defaults(&t->keys);
    why[0] = '\0';
    if (sx_keyboard_user_load(sx_runner_kernel(t->host->runner), t->user, &t->keys, why, whyn) !=
        0)
    {
        sx_keyboard_user_defaults(&t->keys); /* refused: the library's keys are shown */
    }
    t->language = t->keys.has_language
                      ? t->keys.language
                      : ((t->host->system_language != NULL) ? *t->host->system_language
                                                            : SX_KEYBOARD_DEFAULT);
}

static void tool_destroy(void *program)
{
    SDL_free(program);
}

static void *tool_create(SxProgram *p, void *host)
{
    const SxKeysHost *h = host;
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

static void tool_begin(Tool *t, SxProgram *p, const char *who)
{
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = who;
}

/* ---- Keyboard keys ---- */

// clang-format off
enum
{
    WIN_W = 640, WIN_H = 420,
    HEAD_Y = 12, SLOTS_X = 12, LIST_Y = 32, SLOTS_W = 300, LIST_H = 300,
    CHOICES_X = 324, CHOICES_W = 304,
    BUTTON_Y = 344, BUTTON_W = 110, BUTTON_GAP = 8, NOTE_Y = 384
};
// clang-format on

static const char *const BUTTON_TEXT[3] = {"Set key", "None", "Default"};

static char s_rows[512][SX_KEYS_ROW_MAX]; /* Keyboard keys runs once at a time (most = 1) */

/* The slot list again, the chosen row kept. */
static void show_slots(Tool *t)
{
    const uint32_t chosen = sx_calls_get(&t->c, t->slots, SX_WIN_PROP_VALUE);
    const size_t n = sx_keys_slot_rows(&t->keys.keys, s_rows, 512);
    sx_calls_clear_rows(&t->c, t->slots);
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->slots, s_rows[i]);
    }
    if (chosen != SX_WIN_NO_ROW)
    {
        (void)sx_calls_set(&t->c, t->slots, SX_WIN_PROP_VALUE, chosen);
    }
}

/* A button: the chosen slot gets the chosen key, none or the default; the file is saved. */
static void act(Tool *t, int button)
{
    char why[512] = "";
    const uint32_t slot = sx_calls_get(&t->c, t->slots, SX_WIN_PROP_VALUE);
    size_t choice = (button == 1) ? SX_KEYS_CHOICE_NONE : SX_KEYS_CHOICE_DEFAULT;
    if (button == 0)
    {
        const uint32_t row = sx_calls_get(&t->c, t->choices, SX_WIN_PROP_VALUE);
        if (row == SX_WIN_NO_ROW)
        {
            sx_calls_set_text(&t->c, t->note, "Choose a key in the right-hand list first.");
            return;
        }
        choice = row;
    }
    if (slot == SX_WIN_NO_ROW || slot >= RT_KEYMAP_SLOTS)
    {
        sx_calls_set_text(&t->c, t->note, "Choose an ALT key in the left-hand list first.");
        return;
    }
    SxKeyboardUser next = t->keys;
    if (sx_keys_choose(&next.keys, (int)slot, choice) != 0)
    {
        sx_calls_set_text(&t->c, t->note, "That choice is not a key.");
        return;
    }
    SxConsole *con = sx_console_create();
    SxSession *s = (con != NULL) ? sx_session_create_plain(t->host->runner, con, t->user, t->login)
                                 : NULL;
    const int rc = (s != NULL) ? sx_keyboard_user_save(t->host->runner, s, t->user, &next, why,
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
    t->keys = next;
    show_slots(t);
    sx_calls_set_text(&t->c, t->note, "Saved. Console windows use it at once.");
    if (t->host->changed != NULL)
    {
        t->host->changed(t->host->ctx, t->user);
    }
}

static bool make_keys_window(Tool *t, const char *note)
{
    t->window = sx_calls_open(&t->c, WIN_W, WIN_H, SX_WIN_FLAG_MINIMISE, "Keyboard keys");
    const uint32_t head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                          (SxRect){SLOTS_X, HEAD_Y, 0, 0},
                                          "ALT key        sends              Choose a key:");
    t->slots = sx_calls_create(&t->c, SX_WIN_LIST, t->window,
                               (SxRect){SLOTS_X, LIST_Y, SLOTS_W, LIST_H}, "");
    t->choices = sx_calls_create(&t->c, SX_WIN_LIST, t->window,
                                 (SxRect){CHOICES_X, LIST_Y, CHOICES_W, LIST_H}, "");
    bool ok = t->window != 0 && head != 0 && t->slots != 0 && t->choices != 0;
    for (int i = 0; i < 3; i++)
    {
        const int x = SLOTS_X + i * (BUTTON_W + BUTTON_GAP);
        t->button[i] = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                       (SxRect){x, BUTTON_Y, BUTTON_W, 0}, BUTTON_TEXT[i]);
        ok = ok && t->button[i] != 0;
    }
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){SLOTS_X, NOTE_Y, 0, 0},
                              note);
    return ok && t->note != 0;
}

static void keys_run(void *program, SxProgram *p)
{
    Tool *t = program;
    char why[512];
    tool_begin(t, p, "Keyboard keys");
    read_keys(t, why, sizeof why);
    char note[600];
    (void)snprintf(note, sizeof note, "%s",
                   (why[0] != '\0') ? why : "Choose an ALT key, then a key, then Set key.");
    if (!make_keys_window(t, note))
    {
        return; /* refused; what was made is released with the program */
    }
    show_slots(t);
    const size_t n = sx_keys_choice_rows(t->language, s_rows, 512);
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->choices, s_rows[i]);
    }
    SxCallsEvent ev;
    while (sx_calls_wait(&t->c, &ev)) /* false: the program is being stopped */
    {
        if (ev.window != t->window)
        {
            continue;
        }
        if (ev.kind == SX_WIN_EV_CLOSE)
        {
            break;
        }
        if (ev.kind == SX_WIN_EV_ROW && ev.element == t->choices)
        {
            act(t, 0); /* a double press on a key sets it */
        }
        for (int i = 0; ev.kind == SX_WIN_EV_CLICK && i < 3; i++)
        {
            if (ev.element == t->button[i])
            {
                act(t, i);
            }
        }
    }
    sx_calls_close(&t->c, t->window);
}

const SxNativeProgram *sx_keys_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "KeyboardKeys",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = false, /* the user's own file only */
                                        .create = tool_create,
                                        .run = keys_run,
                                        .destroy = tool_destroy};
    return &ROW;
}

/* ---- Key list ---- */

// clang-format off
enum
{
    HELP_W = 640, HELP_H = 440, HELP_LIST_H = 380
};
// clang-format on

static void list_run(void *program, SxProgram *p)
{
    Tool *t = program;
    char why[512];
    tool_begin(t, p, "Key list");
    read_keys(t, why, sizeof why);
    t->window = sx_calls_open(&t->c, HELP_W, HELP_H, SX_WIN_FLAG_MINIMISE, "Key list");
    const uint32_t head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                          (SxRect){SLOTS_X, HEAD_Y, 0, 0},
                                          "TDV 2200 key                   PC keys that send it");
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window,
                              (SxRect){SLOTS_X, LIST_Y, HELP_W - 2 * SLOTS_X, HELP_LIST_H}, "");
    if (t->window == 0 || head == 0 || t->list == 0)
    {
        return;
    }
    static char rows[512][SX_KEYS_ROW_MAX]; /* Key list runs once at a time (most = 1) */
    const size_t n = sx_keys_help_rows(&t->keys.keys, t->language, rows, 512);
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->list, rows[i]);
    }
    SxCallsEvent ev;
    while (sx_calls_wait(&t->c, &ev))
    {
        if (ev.window == t->window && ev.kind == SX_WIN_EV_CLOSE)
        {
            break;
        }
    }
    sx_calls_close(&t->c, t->window);
}

const SxNativeProgram *sx_key_list_program(void)
{
    static const SxNativeProgram ROW = {.name = "KeyList",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = false,
                                        .create = tool_create,
                                        .run = list_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
