/*
 * editor.c - the text editor (see editor.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "editor.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "editdialogs.h"
#include "native.h"
#include "nativetext.h"
#include "run.h"
#include "ui.h"
#include "wincalls.h"

#define CTRL_F  006
#define CTRL_N  016
#define CTRL_O  017
#define CTRL_S  023
#define TICK_MS 200 /* how often the cursor's place is looked at: moving it gives no event */

/* The menu items, in the order they are made. */
enum
{
    ITEM_NEW,
    ITEM_OPEN,
    ITEM_SAVE,
    ITEM_SAVE_AS,
    ITEM_EXIT,
    ITEM_UNDO, /* this and the next three in SxWinEdit's order */
    ITEM_CUT,
    ITEM_COPY,
    ITEM_PASTE,
    ITEM_SELECT_ALL,
    ITEM_FIND,
    ITEMS
};

typedef struct SxEditor
{
    SxRunner *runner;
    SxConsole *con; /* the session's console, never shown */
    SxSession *session;
    SxNative *door;
    SxCalls c;
    char me[SX_NATIVE_USER_MAX];
    char first[SX_NATIVE_SPEC_MAX]; /* the file to open at the start, "" none */

    uint32_t window;
    uint32_t bar;
    uint32_t item[ITEMS];
    uint32_t edits; /* the rows enabled now, as property SX_WIN_PROP_EDITS */
    uint32_t area;
    uint32_t status;
    int bar_h;

    SxNativeText file; /* number 0: a text with no file */
    uint8_t *text;     /* the area's text, as last read */
    size_t length;
    uint8_t *kept; /* the text as it was last opened or saved */
    size_t kept_length;
    char shown[SX_NATIVE_SPEC_MAX + 80]; /* the status line's text */
    char find[128];
    bool stopped;
} SxEditor;

/* ---- the text and the status line ---- */

static bool changed(const SxEditor *e)
{
    return e->length != e->kept_length ||
           (e->length > 0 && memcmp(e->text, e->kept, e->length) != 0);
}

/* False when it could not be read: then nothing may be saved from here. */
static bool read_text(SxEditor *e)
{
    uint8_t *now = NULL;
    size_t n = 0;
    if (sx_calls_read_area(&e->c, e->area, &now, &n) != 0)
    {
        return false;
    }
    SDL_free(e->text);
    e->text = now;
    e->length = n;
    return true;
}

static void show_status(SxEditor *e)
{
    const size_t at =
        SDL_min((size_t)sx_calls_get(&e->c, e->area, SX_WIN_PROP_SELECT_END), e->length);
    size_t line = 1;
    size_t column = 1;
    for (size_t i = 0; i < at; i++)
    {
        column = (e->text[i] == '\n') ? 1 : column + 1;
        line += (e->text[i] == '\n') ? 1u : 0u;
    }
    char now[sizeof e->shown];
    (void)snprintf(now, sizeof now, "%s  line %zu, column %zu%s",
                   (e->file.number != 0) ? e->file.spec : "new text", line, column,
                   changed(e) ? "  changed" : "");
    if (strcmp(now, e->shown) != 0)
    {
        (void)snprintf(e->shown, sizeof e->shown, "%s", now);
        sx_calls_set_text(&e->c, e->status, now);
    }
}

static void show_title(SxEditor *e)
{
    char title[SX_NATIVE_SPEC_MAX + 20];
    (void)snprintf(title, sizeof title, "Text editor%s%s", (e->file.number != 0) ? " - " : "",
                   (e->file.number != 0) ? e->file.spec : "");
    sx_calls_title(&e->c, e->window, title);
}

/* The text in the area is the file's now. */
static void keep(SxEditor *e)
{
    uint8_t *copy = SDL_malloc(e->length + 1);
    if (copy == NULL)
    {
        return; /* it stays "changed", so it is asked about: nothing is lost */
    }
    if (e->length > 0)
    {
        memcpy(copy, e->text, e->length);
    }
    SDL_free(e->kept);
    e->kept = copy;
    e->kept_length = e->length;
}

/* ---- dialogs: the text cannot be changed while one is open ---- */

static bool dialog_begin(SxEditor *e)
{
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_ENABLED, 0);
    return read_text(e); /* what was typed up to now, its events seen or not */
}

static void dialog_end(SxEditor *e, int answer)
{
    e->stopped = e->stopped || answer == SX_DLG_STOPPED;
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_ENABLED, 1);
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_KEYBOARD, 1);
}

static void say(SxEditor *e, const char *title, const char *why)
{
    static const char *const OK[3] = {"OK", NULL, NULL};
    (void)dialog_begin(e);
    dialog_end(e, sx_dlg_ask(&e->c, title, why, OK));
}

/* ---- saving ---- */

static bool save_as(SxEditor *e);

/* Read the text for a save; false after saying that it cannot be. */
static bool text_to_save(SxEditor *e)
{
    if (!read_text(e))
    {
        say(e, "Not saved", "the window did not give the text");
        return false;
    }
    return true;
}

static bool save_to_file(SxEditor *e)
{
    char why[SX_NATIVE_WHY_MAX];
    if (sx_native_text_save(e->door, &e->file, e->text, e->length, why) == 0)
    {
        keep(e);
        return true;
    }
    show_title(e); /* the file may be closed now */
    say(e, "Not saved", why);
    return false;
}

/* True when the text is in the file now. */
static bool save(SxEditor *e)
{
    return text_to_save(e) && ((e->file.number != 0) ? save_to_file(e) : save_as(e));
}

/* The text is in this file now; the one before it is closed. */
static void change_file(SxEditor *e, SxNativeText f)
{
    sx_native_text_close(e->door, &e->file);
    e->file = f;
    keep(e);
    show_title(e);
}

/* Save as over a file that is there: asked first, then saved in that file's own form. */
static bool save_over(SxEditor *e, const char *spec)
{
    static const char *const BUTTONS[3] = {"Replace", "Cancel", NULL};
    char text[SX_NATIVE_SPEC_MAX + 60];
    (void)snprintf(text, sizeof text, "%s is there already. Replace its text?", spec);
    (void)dialog_begin(e);
    const int answer = sx_dlg_ask(&e->c, "Save as", text, BUTTONS);
    dialog_end(e, answer);
    if (answer != 0)
    {
        return false;
    }
    SxNativeText f;
    uint8_t *old = NULL;
    size_t n = 0;
    char why[SX_NATIVE_WHY_MAX];
    int rc = sx_native_text_open(e->door, spec, SX_WIN_AREA_MAX, &f, &old, &n, why);
    if (rc == 0)
    {
        SDL_free(old);
        rc = sx_native_text_save(e->door, &f, e->text, e->length, why);
        if (rc != 0)
        {
            sx_native_text_close(e->door, &f);
        }
    }
    if (rc != 0)
    {
        say(e, "Not saved", why);
        return false;
    }
    change_file(e, f);
    return true;
}

static bool save_as(SxEditor *e)
{
    char spec[SX_NATIVE_SPEC_MAX];
    (void)snprintf(spec, sizeof spec, "%s", (e->file.number != 0) ? e->file.spec : "");
    (void)dialog_begin(e);
    const int answer = sx_dlg_file(&e->c, e->door, e->me, "Save as", "Save", spec);
    dialog_end(e, answer);
    if (answer != 0)
    {
        return false;
    }
    if (e->file.number != 0 && SDL_strcasecmp(spec, e->file.spec) == 0)
    {
        return save_to_file(e);
    }
    SxNativeText f;
    bool exists = false;
    char why[SX_NATIVE_WHY_MAX];
    if (sx_native_text_create(e->door, spec, e->text, e->length, &f, &exists, why) == 0)
    {
        change_file(e, f);
        return true;
    }
    if (exists)
    {
        return save_over(e, spec);
    }
    say(e, "Not saved", why);
    return false;
}

/* Unsaved text: asked about. True when the text in the area may go. */
static bool may_lose(SxEditor *e)
{
    static const char *const BUTTONS[3] = {"Save", "Do not save", "Cancel"};
    int answer = 1;
    if (!dialog_begin(e) || changed(e))
    {
        char text[SX_NATIVE_SPEC_MAX + 40];
        (void)snprintf(text, sizeof text, "The text of %s is not saved.",
                       (e->file.number != 0) ? e->file.spec : "the new file");
        answer = sx_dlg_ask(&e->c, "Unsaved text", text, BUTTONS);
    }
    dialog_end(e, answer);
    return answer == 1 || (answer == 0 && save(e));
}

/* ---- the menus' work ---- */

/* A text in the area, with the cursor at its start. */
static bool put_text(SxEditor *e, const uint8_t *text, size_t n)
{
    const bool ok = sx_calls_put_area(&e->c, e->area, text, n) == 0;
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_SELECT_START, 0);
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_SELECT_END, 0);
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_UNDO_STEPS, 0);
    return read_text(e) && ok;
}

static void new_text(SxEditor *e)
{
    if (!may_lose(e))
    {
        return;
    }
    sx_native_text_close(e->door, &e->file);
    (void)put_text(e, NULL, 0);
    keep(e);
    show_title(e);
}

/* Open a file in place of the text, which may go. */
static void open_file(SxEditor *e, const char *spec)
{
    SxNativeText f;
    uint8_t *text = NULL;
    size_t n = 0;
    char why[SX_NATIVE_WHY_MAX];
    /* The file the editor has is let go first, so File, Open of that same file reads it again
     * from the disc (owner, 2026-12-11, BUGS S78): the file layer refuses a second open of an
     * open file (FILE ALREADY OPEN). Unsaved text was asked about before (may_lose). When the
     * open fails, the file let go is opened again, so the editor keeps it. */
    char had[SX_NATIVE_SPEC_MAX] = "";
    if (e->file.number != 0)
    {
        (void)snprintf(had, sizeof had, "%s", e->file.spec);
        sx_native_text_close(e->door, &e->file);
    }
    if (sx_native_text_open(e->door, spec, SX_WIN_AREA_MAX, &f, &text, &n, why) != 0)
    {
        char said[(2 * SX_NATIVE_WHY_MAX) + (2 * SX_NATIVE_SPEC_MAX) + 48];
        (void)snprintf(said, sizeof said, "%s: %s", spec, why);
        uint8_t *again = NULL;
        size_t again_n = 0;
        char why2[SX_NATIVE_WHY_MAX];
        if (had[0] != '\0' &&
            sx_native_text_open(e->door, had, SX_WIN_AREA_MAX, &e->file, &again, &again_n,
                                why2) != 0)
        {
            /* The text stays in the window, now with no file: Save asks for a name. */
            show_title(e);
            (void)snprintf(said, sizeof said, "%s: %s; %s could not be opened again: %s", spec,
                           why, had, why2);
        }
        SDL_free(again);
        say(e, "Not opened", said);
        return;
    }
    if (put_text(e, text, n))
    {
        change_file(e, f);
    }
    else
    {
        sx_native_text_close(e->door, &f);
        sx_native_text_close(e->door, &e->file);
        (void)put_text(e, NULL, 0);
        keep(e);
        show_title(e);
        say(e, "Not opened", "the window would not take the text");
    }
    SDL_free(text);
}

static void open_dialog(SxEditor *e)
{
    if (!may_lose(e))
    {
        return;
    }
    char spec[SX_NATIVE_SPEC_MAX] = "";
    (void)dialog_begin(e);
    const int answer = sx_dlg_file(&e->c, e->door, e->me, "Open", "Open", spec);
    dialog_end(e, answer);
    if (answer == 0)
    {
        open_file(e, spec);
    }
}

/* The text at e->find from a place, capitals and small letters the same; e->length: none. */
static size_t find_from(const SxEditor *e, size_t from)
{
    const size_t n = strlen(e->find);
    for (size_t i = from; n > 0 && i + n <= e->length; i++)
    {
        if (SDL_strncasecmp((const char *)&e->text[i], e->find, n) == 0)
        {
            return i;
        }
    }
    return e->length;
}

static void find_next(SxEditor *e, const SxFindDialog *d)
{
    size_t at = find_from(e, sx_calls_get(&e->c, e->area, SX_WIN_PROP_SELECT_END));
    const bool round = at == e->length;
    at = round ? find_from(e, 0) : at;
    if (at == e->length)
    {
        sx_calls_set_text(&e->c, d->note, "Not found");
        return;
    }
    sx_calls_set_text(&e->c, d->note, round ? "From the start of the text" : "");
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_SELECT_START, (uint32_t)at);
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_SELECT_END, (uint32_t)(at + strlen(e->find)));
    show_status(e);
}

static void find(SxEditor *e)
{
    SxFindDialog d;
    int answer = SX_DLG_CANCEL;
    if (dialog_begin(e) && sx_dlg_find_open(&e->c, &d, e->find))
    {
        while ((answer = sx_dlg_find_wait(&e->c, &d, e->find, sizeof e->find)) == 0)
        {
            find_next(e, &d);
        }
        sx_calls_close(&e->c, d.window);
    }
    dialog_end(e, answer);
}

static void select_all(SxEditor *e)
{
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_SELECT_START, 0);
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_SELECT_END,
                       sx_calls_get(&e->c, e->area, SX_WIN_PROP_TEXT_LENGTH));
}

/* The Edit menu's row of an edit. */
static int item_of_edit(int edit)
{
    return ITEM_UNDO + (edit - SX_WIN_EDIT_UNDO);
}

/* Undo, Cut, Copy and Paste can be pressed when they can be done. */
static void show_edits(SxEditor *e)
{
    const uint32_t now = sx_calls_get(&e->c, e->area, SX_WIN_PROP_EDITS);
    for (int edit = SX_WIN_EDIT_UNDO; now != e->edits && edit <= SX_WIN_EDIT_PASTE; edit++)
    {
        (void)sx_calls_set(&e->c, e->item[item_of_edit(edit)], SX_WIN_PROP_ENABLED,
                           (now >> (unsigned)edit) & 1u);
    }
    e->edits = now;
}

/* An edit could not be done. */
static void refused(SxEditor *e, const SxCallsEvent *ev)
{
    static const char *const TITLE[] = {"Not undone", "Not cut", "Not copied", "Not pasted"};
    char why[SX_DLG_REFUSED_MAX];
    sx_dlg_refused(ev, why);
    say(e, TITLE[SDL_clamp((int)ev->x, SX_WIN_EDIT_UNDO, SX_WIN_EDIT_PASTE) - SX_WIN_EDIT_UNDO],
        why);
}

/* A menu item's or a key's work. True: the program ends. */
static bool work(SxEditor *e, int item)
{
    switch (item)
    {
    case ITEM_NEW:
        new_text(e);
        break;
    case ITEM_OPEN:
        open_dialog(e);
        break;
    case ITEM_SAVE:
        (void)save(e);
        break;
    case ITEM_SAVE_AS:
        if (text_to_save(e))
        {
            (void)save_as(e);
        }
        break;
    case ITEM_EXIT:
        return may_lose(e);
    case ITEM_UNDO:
    case ITEM_CUT:
    case ITEM_COPY:
    case ITEM_PASTE:
        /* refused only when 16 are waiting: the user presses again */
        (void)sx_calls_edit(&e->c, e->area, (SxWinEdit)(item - ITEM_UNDO + SX_WIN_EDIT_UNDO));
        break;
    case ITEM_SELECT_ALL:
        select_all(e);
        break;
    case ITEM_FIND:
        find(e);
        break;
    default:
        break;
    }
    return false;
}

/* ---- the window ---- */

static SxRect area_place(const SxEditor *e, int w, int h)
{
    const int row = sx_ui_row_h(sx_ui_default_theme());
    const SxRect r = {0, e->bar_h, w, SDL_max(1, h - e->bar_h - row)};
    return r;
}

static void resize(SxEditor *e, int w, int h)
{
    const SxRect r = area_place(e, w, h);
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_W, (uint32_t)r.w);
    (void)sx_calls_set(&e->c, e->area, SX_WIN_PROP_H, (uint32_t)r.h);
    (void)sx_calls_set(&e->c, e->status, SX_WIN_PROP_Y, (uint32_t)(r.y + r.h));
}

static bool make_menus(SxEditor *e)
{
    static const SxRect NONE = {0, 0, 0, 0};
    static const char *const ITEM_TEXT[ITEMS] = {
        "New      Ctrl+N", "Open     Ctrl+O",   "Save     Ctrl+S",   "Save as",
        "Exit",            "Undo       Ctrl+Z", "Cut        Ctrl+X", "Copy       Ctrl+C",
        "Paste      Ctrl+V", "Select all Ctrl+A", "Find       Ctrl+F"};
    SxCalls *c = &e->c;
    e->bar = sx_calls_create(c, SX_WIN_MENU_BAR, e->window, NONE, "");
    const uint32_t file = sx_calls_create(c, SX_WIN_MENU, e->bar, NONE, "File");
    const uint32_t edit = sx_calls_create(c, SX_WIN_MENU, e->bar, NONE, "Edit");
    bool ok = e->bar != 0;
    for (int i = 0; i < ITEMS; i++)
    {
        e->item[i] = sx_calls_create(c, SX_WIN_MENU_ITEM, (i < ITEM_UNDO) ? file : edit,
                                     NONE, ITEM_TEXT[i]);
        ok = ok && e->item[i] != 0;
    }
    e->edits = UINT32_MAX; /* not set yet */
    e->bar_h = (int)sx_calls_get(c, e->bar, SX_WIN_PROP_H);
    return ok;
}

static bool make_window(SxEditor *e)
{
    SxCalls *c = &e->c;
    e->window = sx_calls_open(
        c, SX_EDITOR_W, SX_EDITOR_H,
        SX_WIN_FLAG_RESIZABLE | SX_WIN_FLAG_MAXIMISE | SX_WIN_FLAG_MINIMISE, "Text editor");
    if (e->window == 0 || !make_menus(e))
    {
        return false;
    }
    const SxRect r = area_place(e, SX_EDITOR_W, SX_EDITOR_H);
    e->area = sx_calls_create(c, SX_WIN_TEXT_AREA, e->window, r, "");
    const SxRect s = {0, r.y + r.h, 0, 0};
    e->status = sx_calls_create(c, SX_WIN_LABEL, e->window, s, "");
    (void)sx_calls_set(c, e->area, SX_WIN_PROP_KEYBOARD, 1);
    sx_calls_timer(c, TICK_MS);
    return e->area != 0 && e->status != 0;
}

/* The menu item of an event, ITEMS when it is none. */
static int item_of(const SxEditor *e, const SxCallsEvent *ev)
{
    if (ev->kind == SX_WIN_EV_CLOSE)
    {
        return ITEM_EXIT;
    }
    if (ev->kind == SX_WIN_EV_KEY)
    {
        return (ev->character == CTRL_N)   ? ITEM_NEW
               : (ev->character == CTRL_O) ? ITEM_OPEN
               : (ev->character == CTRL_S) ? ITEM_SAVE
               : (ev->character == CTRL_F) ? ITEM_FIND
                                           : ITEMS;
    }
    int i = (ev->kind == SX_WIN_EV_CLICK) ? 0 : ITEMS;
    while (i < ITEMS && e->item[i] != ev->element)
    {
        i++;
    }
    return i;
}

static void run(SxEditor *e)
{
    if (!make_window(e) || !read_text(e))
    {
        return; /* refused; what was made is released with the program */
    }
    keep(e);
    if (e->first[0] != '\0')
    {
        open_file(e, e->first);
    }
    SxCallsEvent ev;
    bool end = false;
    while (!end && !e->stopped)
    {
        show_status(e);
        show_edits(e);
        if (!sx_calls_wait(&e->c, &ev))
        {
            break; /* the program is being stopped */
        }
        if (ev.kind == SX_WIN_EV_RESIZE && ev.window == e->window)
        {
            resize(e, ev.x, ev.y);
        }
        else if (ev.kind == SX_WIN_EV_TEXT && ev.element == e->area)
        {
            (void)read_text(e); /* for the status line; a save reads again */
        }
        else if (ev.kind == SX_WIN_EV_REFUSED && ev.element == e->area)
        {
            refused(e, &ev);
        }
        else if (ev.window == e->window)
        {
            end = work(e, item_of(e, &ev));
            if (!end && ev.kind == SX_WIN_EV_CLOSE)
            {
                sx_calls_refuse_close(&e->c, e->window); /* its question was cancelled */
            }
        }
    }
    sx_calls_close(&e->c, e->window);
}

/* ---- start and stop ---- */

static void editor_destroy(void *program)
{
    SxEditor *e = program;
    if (e->door != NULL)
    {
        sx_native_text_close(e->door, &e->file);
    }
    sx_native_close(e->door);
    if (e->con != NULL)
    {
        sx_console_close(e->con);
    }
    if (e->session != NULL)
    {
        sx_session_destroy(e->runner, e->session);
    }
    sx_console_destroy(e->con);
    SDL_free(e->text);
    SDL_free(e->kept);
    SDL_free(e);
}

static void *editor_create(SxProgram *p, void *host)
{
    SxRunner *r = host;
    SxEditor *e = (r != NULL) ? SDL_calloc(1, sizeof *e) : NULL;
    if (e == NULL)
    {
        return NULL;
    }
    e->runner = r;
    (void)snprintf(e->me, sizeof e->me, "%.*s", (int)sizeof e->me - 1, p->user);
    (void)snprintf(e->first, sizeof e->first, "%.*s", (int)sizeof e->first - 1, p->args);
    e->con = sx_console_create();
    e->session = (e->con != NULL) ? sx_session_create_plain(r, e->con, p->user, p->session) : NULL;
    e->door = (e->session != NULL) ? sx_native_open(r, e->session) : NULL;
    if (e->door == NULL)
    {
        editor_destroy(e);
        return NULL;
    }
    return e;
}

static void editor_run(void *program, SxProgram *p)
{
    SxEditor *e = program;
    e->c.w = sx_procs_win(p->procs);
    e->c.number = p->number;
    e->c.mem = sx_proc_memory(p->procs, p->number, &e->c.memory);
    e->c.who = "Text editor";
    run(e);
}

const SxNativeProgram *sx_editor_program(void)
{
    static const SxNativeProgram ROW = {.name = "Text editor",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 16,
                                        .create = editor_create,
                                        .run = editor_run,
                                        .destroy = editor_destroy};
    return &ROW;
}
