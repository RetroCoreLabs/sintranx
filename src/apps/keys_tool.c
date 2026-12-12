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

size_t sx_keys_colour_rows(char rows[][SX_KEYS_ROW_MAX], size_t max)
{
    if (rows == NULL)
    {
        return 0;
    }
    int count = 0;
    const RtColourSet *sets = rt_colours_sets(&count);
    size_t n = 0;
    if (n < max)
    {
        (void)snprintf(rows[n++], SX_KEYS_ROW_MAX, "Terminal's own colours");
    }
    for (int i = 0; i < count && n < max; i++)
    {
        (void)snprintf(rows[n++], SX_KEYS_ROW_MAX, "%s", sets[i].name);
    }
    return n;
}

int sx_keys_colour_choose(SxKeyboardUser *u, size_t row, const char *own)
{
    if (u == NULL)
    {
        return -1;
    }
    RtColours colours = u->colours;
    if (own != NULL && own[0] != '\0')
    {
        /* Own colours only: a set's name typed here is the list's job. */
        if (own[0] != '#' || rt_colours_take(&colours, own) != 0 || colours.set != RT_COLOURS_OWN)
        {
            return -1;
        }
        u->colours = colours;
        u->has_colours = true;
        return 0;
    }
    int count = 0;
    (void)rt_colours_sets(&count);
    if (row > (size_t)count)
    {
        return -1;
    }
    if (row == 0)
    {
        u->has_colours = false; /* no colours line: the model's look */
        return 0;
    }
    u->colours.set = (int)row - 1;
    u->has_colours = true;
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

/* The layouts' names, in RtLanguage's order (rt_keys.h: RT_LANG_NORWEGIAN ... RT_LANG_ICELANDIC).
 * SDS and FAO are named by their codes only: rt_keys.h does not say more. */
static const char *const LANGUAGE_NAME[RT_LANG_COUNT] = {
    "Norwegian", "Danish", "Swedish", "German", "US ASCII", "French",
    "SDS",       "FAO",    "English", "Swiss",  "Finnish",  "Icelandic"};

size_t sx_keys_language_rows(RtLanguage system_language, char rows[][SX_KEYS_ROW_MAX], size_t max)
{
    if (rows == NULL || max == 0u)
    {
        return 0;
    }
    const char *code = rt_keys_language_code(system_language);
    (void)snprintf(rows[0], SX_KEYS_ROW_MAX, "The system's layout (%s)",
                   (code != NULL) ? code : "?");
    size_t n = 1;
    for (int l = 0; l < (int)RT_LANG_COUNT && n < max; l++)
    {
        code = rt_keys_language_code((RtLanguage)l);
        (void)snprintf(rows[n++], SX_KEYS_ROW_MAX, "%-4s %s", (code != NULL) ? code : "?",
                       LANGUAGE_NAME[l]);
    }
    return n;
}

int sx_keys_language_choose(SxKeyboardUser *u, size_t row)
{
    if (u == NULL || row > (size_t)RT_LANG_COUNT)
    {
        return -1;
    }
    if (row == SX_KEYS_LANGUAGE_SYSTEM)
    {
        u->has_language = false; /* no LANGUAGE= line: (SYSTEM)KEYBOARD:SXCF's layout counts */
        return 0;
    }
    u->language = (RtLanguage)(row - 1u);
    u->has_language = true;
    return 0;
}

/* ---- what the windows share ---- */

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
    uint32_t colours;       /* Keyboard keys: the colour list */
    uint32_t own;           /* Keyboard keys: own colours as hex */
    uint32_t colour_button; /* Keyboard keys: "Set colours" */
    uint32_t note;
    uint32_t close_item;     /* File, Close: as the close box (both windows) */
    uint32_t key_item[3];    /* Keyboard keys: Key, an item a button, the same action */
    uint32_t colours_item;   /* Keyboard keys: Key, Set colours */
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
    SLOT_ROWS = 18,   /* rows the slot list shows */
    CHOICE_ROWS = 9,  /* rows the key choice list shows */
    COLOUR_ROWS = 6,  /* rows the colour list shows */
    NOTE_ROWS = 2,    /* the note wraps over this many rows */
    OWN_CHARS = 18    /* the own colours field: "#RRGGBB #RRGGBB" */
};
// clang-format on

static const char *const BUTTON_TEXT[3] = {"Set key", "None", "Default"};

/* The menu bar along the top of the content (window-call-design.md, Menus): File (Close) and, with
 * keys true, Key (an item for each button, then Set colours). A bar made with height 0 is one row
 * high (wincall.c), so the window makers put everything one row lower. */
static bool make_menus(Tool *t, bool keys)
{
    static const SxRect NONE = {0, 0, 0, 0};
    const uint32_t bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, bar, NONE, "File");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    bool ok = bar != 0 && file != 0 && t->close_item != 0;
    if (keys)
    {
        const uint32_t key = sx_calls_create(&t->c, SX_WIN_MENU, bar, NONE, "Key");
        ok = ok && key != 0;
        for (int i = 0; i < 3; i++)
        {
            t->key_item[i] = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, key, NONE, BUTTON_TEXT[i]);
            ok = ok && t->key_item[i] != 0;
        }
        t->colours_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, key, NONE, "Set colours");
        ok = ok && t->colours_item != 0;
    }
    return ok && (int)sx_calls_get(&t->c, bar, SX_WIN_PROP_H) == sx_calls_row_h();
}

static char s_rows[512][SX_KEYS_ROW_MAX]; /* Keyboard keys runs once at a time (most = 1) */

/* The longest of n rows, characters; a list is made this wide so no row is cut. */
static size_t longest(const char rows[][SX_KEYS_ROW_MAX], size_t n)
{
    size_t most = 0;
    for (size_t i = 0; i < n; i++)
    {
        const size_t len = sx_ui_chars(rows[i]); /* characters, not UTF-8 bytes */
        most = (len > most) ? len : most;
    }
    return most;
}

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

static void save(Tool *t, const SxKeyboardUser *in);

/* A button: the chosen slot gets the chosen key, none or the default; the file is saved. */
static void act(Tool *t, int button)
{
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
    save(t, &next);
}

/* "Set colours": the typed own colours (not for a double press on a row), else the chosen row of the colour list; saved. */
static void act_colours(Tool *t, bool from_row)
{
    char own[64] = "";
    if (!from_row)
    {
        sx_calls_get_text(&t->c, t->own, own, sizeof own);
    }
    const uint32_t row = sx_calls_get(&t->c, t->colours, SX_WIN_PROP_VALUE);
    if (own[0] == '\0' && row == SX_WIN_NO_ROW)
    {
        sx_calls_set_text(&t->c, t->note, "Choose colours in the list, or type #RRGGBB #RRGGBB.");
        return;
    }
    SxKeyboardUser next = t->keys;
    if (sx_keys_colour_choose(&next, row, own) != 0)
    {
        sx_calls_set_text(&t->c, t->note,
                          "Own colours are two colours as #RRGGBB #RRGGBB: text, then background.");
        return;
    }
    save(t, &next);
}

/* The user's file written with next; on success the windows are told. */
static void save(Tool *t, const SxKeyboardUser *in)
{
    char why[512] = "";
    SxKeyboardUser next = *in;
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
    if (t->slots != 0) /* the Keyboard window has no slot list */
    {
        show_slots(t);
    }
    sx_calls_set_text(&t->c, t->note, "Saved. Terminal windows use it at once.");
    if (t->host->changed != NULL)
    {
        t->host->changed(t->host->ctx, t->user);
    }
}

static bool make_keys_window(Tool *t, const char *note)
{
    /* Every size from the texts (wincalls.h layout): each list as wide as its longest row.
     * Left: the slots. Right: the key choices, then the colours, each with its heading. */
    const int m = SX_CALLS_MARGIN;
    const int gap = SX_CALLS_GAP;
    const int rh = sx_calls_row_h();
    const int slots_w = sx_calls_list_w(longest(s_rows, sx_keys_slot_rows(&t->keys.keys, s_rows, 512)));
    const size_t choice_chars = longest(s_rows, sx_keys_choice_rows(t->language, s_rows, 512));
    const size_t colour_chars = longest(s_rows, sx_keys_colour_rows(s_rows, 512));
    const int right_w = sx_calls_list_w(SDL_max(choice_chars, colour_chars));
    const int right_x = m + slots_w + (2 * gap);
    const int win_w = right_x + right_w + m;
    const int top = rh + m; /* below the menu bar */
    const int list_y = top + rh;
    const int slots_h = (SLOT_ROWS * rh) + 2;
    const int choices_h = (CHOICE_ROWS * rh) + 2;
    const int chead_y = list_y + choices_h + gap;
    const int colours_y = chead_y + rh;
    const int colours_h = (COLOUR_ROWS * rh) + 2;
    const int own_y = colours_y + colours_h + gap;
    const int buttons_y = SDL_max(list_y + slots_h, own_y + rh) + gap + 4;
    const int note_y = buttons_y + SX_CALLS_LINE + 4;
    const int win_h = note_y + (NOTE_ROWS * rh) + m;
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Keyboard keys");
    if (t->window == 0 || !make_menus(t, true))
    {
        return false;
    }
    const uint32_t head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                          (SxRect){m + 7, top, 0, 0}, "Key            sends");
    const uint32_t khead = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                           (SxRect){right_x, top, 0, 0}, "Choose a key:");
    t->slots = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){m, list_y, slots_w, slots_h},
                               "");
    t->choices = sx_calls_create(&t->c, SX_WIN_LIST, t->window,
                                 (SxRect){right_x, list_y, right_w, choices_h}, "");
    bool ok = t->window != 0 && head != 0 && khead != 0 && t->slots != 0 && t->choices != 0;
    int x = m;
    for (int i = 0; i < 3; i++)
    {
        t->button[i] = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window, (SxRect){x, buttons_y, 0, 0},
                                       BUTTON_TEXT[i]);
        x += sx_calls_button_w(BUTTON_TEXT[i]) + gap;
        ok = ok && t->button[i] != 0;
    }
    const uint32_t chead = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                           (SxRect){right_x, chead_y, 0, 0}, "Colours:");
    t->colours = sx_calls_create(&t->c, SX_WIN_LIST, t->window,
                                 (SxRect){right_x, colours_y, right_w, colours_h}, "");
    const int own_w = sx_calls_list_w(OWN_CHARS);
    t->own = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window, (SxRect){right_x, own_y, own_w, 0},
                             "");
    t->colour_button = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                       (SxRect){right_x + own_w + gap, own_y, 0, 0}, "Set colours");
    ok = ok && chead != 0 && t->colours != 0 && t->own != 0 && t->colour_button != 0;
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, win_w - (2 * m), NOTE_ROWS * rh}, note);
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
    const size_t nc = sx_keys_colour_rows(s_rows, 512);
    for (size_t i = 0; i < nc; i++)
    {
        sx_calls_add_row(&t->c, t->colours, s_rows[i]);
    }
    if (t->keys.has_colours && t->keys.colours.set >= 0)
    {
        (void)sx_calls_set(&t->c, t->colours, SX_WIN_PROP_VALUE, (uint32_t)t->keys.colours.set + 1u);
    }
    else if (t->keys.has_colours)
    {
        char own[48] = "";
        (void)rt_colours_text(&t->keys.colours, own, sizeof own);
        sx_calls_set_text(&t->c, t->own, own);
    }
    else
    {
        (void)sx_calls_set(&t->c, t->colours, SX_WIN_PROP_VALUE, 0u);
    }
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
        if (ev.kind == SX_WIN_EV_ROW && ev.element == t->choices)
        {
            act(t, 0); /* a double press on a key sets it */
        }
        if (ev.kind == SX_WIN_EV_ROW && ev.element == t->colours)
        {
            act_colours(t, true); /* a double press on a row sets those colours */
        }
        if (ev.kind == SX_WIN_EV_CLICK &&
            (ev.element == t->colour_button || ev.element == t->colours_item))
        {
            act_colours(t, false);
        }
        for (int i = 0; ev.kind == SX_WIN_EV_CLICK && i < 3; i++)
        {
            if (ev.element == t->button[i] || ev.element == t->key_item[i])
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

/* ---- Keyboard: the layout (PLAN J5) ---- */

// clang-format off
enum
{
    LANGUAGE_ROWS = 13 /* rows the layout list shows: all of them */
};
// clang-format on

/* "Set layout", or a double press on a row: the chosen row into the user's file. */
static void act_language(Tool *t)
{
    const uint32_t row = sx_calls_get(&t->c, t->list, SX_WIN_PROP_VALUE);
    SxKeyboardUser next = t->keys;
    if (row == SX_WIN_NO_ROW || sx_keys_language_choose(&next, row) != 0)
    {
        sx_calls_set_text(&t->c, t->note, "Choose a layout in the list first.");
        return;
    }
    save(t, &next);
}

static void keyboard_run(void *program, SxProgram *p)
{
    Tool *t = program;
    char why[512];
    tool_begin(t, p, "Keyboard");
    read_keys(t, why, sizeof why);
    const RtLanguage system =
        (t->host->system_language != NULL) ? *t->host->system_language : SX_KEYBOARD_DEFAULT;
    const size_t n = sx_keys_language_rows(system, s_rows, 512);
    const int m = SX_CALLS_MARGIN;
    const int gap = SX_CALLS_GAP;
    const int rh = sx_calls_row_h();
    static const char HEADING[] = "Keyboard layout of your terminal windows:";
    const int list_w = sx_calls_list_w(SDL_max(longest(s_rows, n), sizeof HEADING - 1));
    const int list_h = (LANGUAGE_ROWS * rh) + 2;
    const int top = rh + m; /* below the menu bar (make_menus) */
    const int list_y = top + rh;
    const int button_y = list_y + list_h + gap + 4;
    const int note_y = button_y + SX_CALLS_LINE + 4;
    const int win_w = list_w + (2 * m);
    t->window = sx_calls_open(&t->c, win_w, note_y + (NOTE_ROWS * rh) + m, SX_WIN_FLAG_MINIMISE,
                              "Keyboard");
    if (t->window == 0 || !make_menus(t, false))
    {
        return;
    }
    const uint32_t head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){m, top, 0, 0},
                                          HEADING);
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){m, list_y, list_w, list_h},
                              "");
    t->button[0] = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window, (SxRect){m, button_y, 0, 0},
                                   "Set layout");
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, win_w - (2 * m), NOTE_ROWS * rh},
                              (why[0] != '\0') ? why
                                               : "Choose a layout, then Set layout. Kept in your "
                                                 "KEYBOARD:SXCF.");
    if (head == 0 || t->list == 0 || t->button[0] == 0 || t->note == 0)
    {
        return;
    }
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->list, s_rows[i]);
    }
    (void)sx_calls_set(&t->c, t->list, SX_WIN_PROP_VALUE,
                       t->keys.has_language ? (uint32_t)t->keys.language + 1u
                                            : (uint32_t)SX_KEYS_LANGUAGE_SYSTEM);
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
        if ((ev.kind == SX_WIN_EV_ROW && ev.element == t->list) ||
            (ev.kind == SX_WIN_EV_CLICK && ev.element == t->button[0]))
        {
            act_language(t);
        }
    }
    sx_calls_close(&t->c, t->window);
}

const SxNativeProgram *sx_keyboard_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Keyboard",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = false, /* the user's own file only */
                                        .create = tool_create,
                                        .run = keyboard_run,
                                        .destroy = tool_destroy};
    return &ROW;
}

/* ---- Key list ---- */

// clang-format off
enum
{
    HELP_ROWS = 16 /* rows the key list shows */
};
// clang-format on

static void list_run(void *program, SxProgram *p)
{
    Tool *t = program;
    char why[512];
    tool_begin(t, p, "Key list");
    read_keys(t, why, sizeof why);
    static char rows[512][SX_KEYS_ROW_MAX]; /* Key list runs once at a time (most = 1) */
    const size_t n = sx_keys_help_rows(&t->keys.keys, t->language, rows, 512);
    /* The list as wide as its longest row (wincalls.h layout). */
    const int m = SX_CALLS_MARGIN;
    const int rh = sx_calls_row_h();
    static const char HEADING[] = "TDV 2200 key                   PC keys that send it";
    const int list_w = sx_calls_list_w(SDL_max(longest(rows, n), sizeof HEADING - 1));
    const int list_h = (HELP_ROWS * rh) + 2;
    const int top = rh + m; /* below the menu bar (make_menus) */
    t->window = sx_calls_open(&t->c, list_w + (2 * m), top + rh + list_h + m, SX_WIN_FLAG_MINIMISE,
                              "Key list");
    if (t->window == 0 || !make_menus(t, false))
    {
        return;
    }
    const uint32_t head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                          (SxRect){m + 7, top, 0, 0}, HEADING);
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window,
                              (SxRect){m, top + rh, list_w, list_h}, "");
    if (head == 0 || t->list == 0)
    {
        return;
    }
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->list, rows[i]);
    }
    SxCallsEvent ev;
    while (sx_calls_wait(&t->c, &ev))
    {
        if (ev.window == t->window &&
            (ev.kind == SX_WIN_EV_CLOSE ||
             (ev.kind == SX_WIN_EV_CLICK && ev.element == t->close_item)))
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
