/*
 * editdialogs.c - the text editor's dialogs (see editdialogs.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "editdialogs.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "ui.h"

#define ESC        033
#define FILES_MAX  1024
#define USERS_MAX  64
#define TEXT_LINES 5 /* lines of text in the question box */

static SxRect place(int x, int y, int w, int h)
{
    const SxRect r = {x, y, w, h};
    return r;
}

static SxRect button_place(int height, int index)
{
    return place(SX_DLG_BUTTON_X + (index * SX_DLG_BUTTON_STEP),
                 height - SX_DLG_BUTTON_FROM_BOTTOM, 0, 0);
}

/* The text on lines of so many characters, cut at blanks where there are any. */
static void put_lines(SxCalls *c, uint32_t window, const char *text, size_t columns)
{
    char line[128];
    const int row = sx_ui_row_h(sx_ui_default_theme());
    for (int i = 0; i < TEXT_LINES && *text != '\0'; i++)
    {
        size_t n = strnlen(text, columns);
        if (n == columns)
        {
            size_t cut = n;
            while (cut > 0 && text[cut] != ' ')
            {
                cut--;
            }
            n = (cut > 0) ? cut : n;
        }
        (void)snprintf(line, sizeof line, "%.*s", (int)n, text);
        (void)sx_calls_create(c, SX_WIN_LABEL, window,
                              place(SX_DLG_BUTTON_X, SX_DLG_LISTS_Y + (i * row), 0, 0), line);
        text += n;
        text += (*text == ' ') ? 1 : 0;
    }
}

void sx_dlg_refused(const SxCallsEvent *e, char out[SX_DLG_REFUSED_MAX])
{
    const char *why = "";
    switch (e->y)
    {
    case SX_WIN_REASON_NO_TEXT:
        why = "The clipboard has no text, or the host did not give it.";
        break;
    case SX_WIN_REASON_NOT_LATIN:
        (void)snprintf(out, SX_DLG_REFUSED_MAX,
                       "The text has U+%04X, a character not in ISO 8859-1.", (unsigned)e->value);
        return;
    case SX_WIN_REASON_CONTROL:
        (void)snprintf(out, SX_DLG_REFUSED_MAX,
                       "The text has control character %o octal, not allowed here.",
                       (unsigned)e->value);
        return;
    case SX_WIN_REASON_LIMIT:
        why = "The text would be too long.";
        break;
    case SX_WIN_REASON_READ_ONLY:
        why = "The text cannot be changed.";
        break;
    case SX_WIN_REASON_HOST:
        why = "The host's clipboard did not take the text.";
        break;
    case SX_WIN_REASON_CHANGED:
        why = "The text changed meanwhile.";
        break;
    default:
        why = "Out of memory.";
        break;
    }
    (void)snprintf(out, SX_DLG_REFUSED_MAX, "%s", why);
}

/* A refused edit of a dialog's field, named in its note. */
static void note_refused(SxCalls *c, uint32_t note, const SxCallsEvent *e)
{
    char why[SX_DLG_REFUSED_MAX];
    sx_dlg_refused(e, why);
    sx_calls_set_text(c, note, why);
}

int sx_dlg_ask(SxCalls *c, const char *title, const char *text, const char *const buttons[3])
{
    const uint32_t window = sx_calls_open(c, SX_DLG_ASK_W, SX_DLG_ASK_H, 0, title);
    if (window == 0)
    {
        return SX_DLG_CANCEL; /* no window to ask in: nothing is lost by taking it as Cancel */
    }
    const int columns =
        (SX_DLG_ASK_W - (2 * SX_DLG_BUTTON_X)) / sx_ui_char_w(sx_ui_default_theme());
    put_lines(c, window, text, (size_t)columns - 1);
    uint32_t made[3] = {0, 0, 0};
    for (int i = 0; i < 3 && buttons[i] != NULL; i++)
    {
        made[i] = sx_calls_create(c, SX_WIN_BUTTON, window, button_place(SX_DLG_ASK_H, i),
                                  buttons[i]);
    }
    int answer = SX_DLG_STOPPED;
    SxCallsEvent e;
    while (answer == SX_DLG_STOPPED && sx_calls_wait(c, &e))
    {
        if (e.window != window)
        {
            continue;
        }
        if (e.kind == SX_WIN_EV_CLOSE || (e.kind == SX_WIN_EV_KEY && e.character == ESC))
        {
            answer = SX_DLG_CANCEL;
        }
        for (int i = 0; e.kind == SX_WIN_EV_CLICK && i < 3; i++)
        {
            answer = (made[i] != 0 && e.element == made[i]) ? i : answer;
        }
    }
    sx_calls_close(c, window);
    return answer;
}

/* ---- Open and Save as ---- */

typedef struct
{
    SxCalls *c;
    SxNative *door;
    uint32_t window;
    uint32_t users;
    uint32_t files;
    uint32_t field;
    uint32_t note; /* why the list of files is empty */
    uint32_t accept;
    uint32_t cancel;
    size_t user_count;
    size_t file_count;
    size_t user; /* whose files are listed */
    char user_names[USERS_MAX][SX_NATIVE_USER_MAX];
    SxNativeFile file_names[FILES_MAX];
} FileDialog;

static void list_files(FileDialog *d, size_t user)
{
    char why[SX_NATIVE_WHY_MAX] = "";
    sx_calls_clear_rows(d->c, d->files);
    d->user = user;
    size_t count = 0;
    if (sx_native_files(d->door, d->user_names[user], d->file_names, FILES_MAX, &count, why,
                        sizeof why) != 0)
    {
        count = 0;
    }
    d->file_count = count;
    for (size_t i = 0; i < count; i++)
    {
        sx_calls_add_row(d->c, d->files, d->file_names[i].name_type);
    }
    sx_calls_set_text(d->c, d->note, why);
}

static void list_users(FileDialog *d, const char *me)
{
    char why[SX_NATIVE_WHY_MAX] = "";
    size_t count = 0;
    if (sx_native_users(d->door, d->user_names, USERS_MAX, &count, why, sizeof why) != 0)
    {
        sx_calls_set_text(d->c, d->note, why);
        return;
    }
    if (count > USERS_MAX)
    {
        (void)snprintf(why, sizeof why, "the first %d of %zu users", USERS_MAX, count);
    }
    d->user_count = SDL_min(count, (size_t)USERS_MAX);
    size_t mine = 0;
    for (size_t i = 0; i < d->user_count; i++)
    {
        sx_calls_add_row(d->c, d->users, d->user_names[i]);
        mine = (SDL_strcasecmp(d->user_names[i], me) == 0) ? i : mine;
    }
    if (d->user_count > 0)
    {
        (void)sx_calls_set(d->c, d->users, SX_WIN_PROP_VALUE, (uint32_t)mine);
        list_files(d, mine);
    }
    if (why[0] != '\0')
    {
        sx_calls_set_text(d->c, d->note, why);
    }
}

static bool file_window(FileDialog *d, const char *title, const char *accept, const char *spec)
{
    SxCalls *c = d->c;
    d->window = sx_calls_open(c, SX_DLG_FILE_W, SX_DLG_FILE_H, 0, title);
    if (d->window == 0)
    {
        return false;
    }
    const int users_w = SX_DLG_FILES_X - SX_DLG_USERS_X - SX_DLG_BUTTON_X;
    const int files_w = SX_DLG_FILE_W - SX_DLG_FILES_X - SX_DLG_BUTTON_X;
    d->users = sx_calls_create(c, SX_WIN_LIST, d->window,
                               place(SX_DLG_USERS_X, SX_DLG_LISTS_Y, users_w, SX_DLG_LISTS_H),
                               "");
    d->files = sx_calls_create(c, SX_WIN_LIST, d->window,
                               place(SX_DLG_FILES_X, SX_DLG_LISTS_Y, files_w, SX_DLG_LISTS_H),
                               "");
    d->field = sx_calls_create(
        c, SX_WIN_TEXT_FIELD, d->window,
        place(SX_DLG_USERS_X, SX_DLG_FIELD_Y, SX_DLG_FILE_W - (2 * SX_DLG_USERS_X), 0), spec);
    d->note = sx_calls_create(c, SX_WIN_LABEL, d->window,
                              place(SX_DLG_USERS_X, SX_DLG_FIELD_Y + 34, 0, 0), "");
    d->accept = sx_calls_create(c, SX_WIN_BUTTON, d->window, button_place(SX_DLG_FILE_H, 0),
                                accept);
    d->cancel = sx_calls_create(c, SX_WIN_BUTTON, d->window, button_place(SX_DLG_FILE_H, 1),
                                "Cancel");
    (void)sx_calls_set(c, d->field, SX_WIN_PROP_KEYBOARD, 1);
    return d->users != 0 && d->files != 0 && d->field != 0 && d->accept != 0 && d->cancel != 0;
}

/* The file of a row to the name field. */
static void take_row(FileDialog *d, uint32_t row)
{
    if (row < d->file_count)
    {
        char spec[SX_NATIVE_SPEC_MAX];
        (void)snprintf(spec, sizeof spec, "(%s)%s", d->user_names[d->user],
                       d->file_names[row].name_type);
        sx_calls_set_text(d->c, d->field, spec);
    }
}

/* One event of the dialog. 0 accepted, SX_DLG_CANCEL, 1 goes on. */
static int file_event(FileDialog *d, const SxCallsEvent *e)
{
    switch (e->kind)
    {
    case SX_WIN_EV_CLOSE:
        return SX_DLG_CANCEL;
    case SX_WIN_EV_KEY:
        return (e->character == ESC) ? SX_DLG_CANCEL : 1;
    case SX_WIN_EV_CLICK:
        return (e->element == d->accept) ? 0 : (e->element == d->cancel) ? SX_DLG_CANCEL : 1;
    case SX_WIN_EV_ENTER:
        return 0;
    case SX_WIN_EV_REFUSED:
        note_refused(d->c, d->note, e);
        return 1;
    case SX_WIN_EV_VALUE:
        if (e->element == d->users && e->value < d->user_count)
        {
            list_files(d, e->value);
        }
        else if (e->element == d->files)
        {
            take_row(d, e->value);
        }
        return 1;
    case SX_WIN_EV_ROW:
        if (e->element == d->files)
        {
            take_row(d, e->value);
            return 0;
        }
        return 1;
    default:
        return 1;
    }
}

int sx_dlg_file(SxCalls *c, SxNative *door, const char *me, const char *title, const char *accept,
                char spec[SX_NATIVE_SPEC_MAX])
{
    FileDialog *d = SDL_calloc(1, sizeof *d);
    if (d == NULL)
    {
        return SX_DLG_CANCEL;
    }
    d->c = c;
    d->door = door;
    int answer = SX_DLG_CANCEL;
    if (file_window(d, title, accept, spec))
    {
        list_users(d, me);
        answer = SX_DLG_STOPPED;
        SxCallsEvent e;
        while (answer == SX_DLG_STOPPED && sx_calls_wait(c, &e))
        {
            const int did = (e.window == d->window) ? file_event(d, &e) : 1;
            answer = (did == 1) ? answer : did;
        }
        if (answer == 0)
        {
            sx_calls_get_text(c, d->field, spec, SX_NATIVE_SPEC_MAX);
            answer = (spec[0] != '\0') ? 0 : SX_DLG_CANCEL;
        }
    }
    sx_calls_close(c, d->window);
    SDL_free(d);
    return answer;
}

/* ---- Find ---- */

bool sx_dlg_find_open(SxCalls *c, SxFindDialog *f, const char *text)
{
    f->window = sx_calls_open(c, SX_DLG_FIND_W, SX_DLG_FIND_H, 0, "Find");
    if (f->window == 0)
    {
        return false;
    }
    f->field = sx_calls_create(
        c, SX_WIN_TEXT_FIELD, f->window,
        place(SX_DLG_BUTTON_X, SX_DLG_LISTS_Y, SX_DLG_FIND_W - (2 * SX_DLG_BUTTON_X), 0), text);
    f->note = sx_calls_create(c, SX_WIN_LABEL, f->window,
                              place(SX_DLG_BUTTON_X, SX_DLG_LISTS_Y + 36, 0, 0), "");
    f->next = sx_calls_create(c, SX_WIN_BUTTON, f->window, button_place(SX_DLG_FIND_H, 0),
                              "Find next");
    f->close = sx_calls_create(c, SX_WIN_BUTTON, f->window, button_place(SX_DLG_FIND_H, 1),
                               "Close");
    (void)sx_calls_set(c, f->field, SX_WIN_PROP_KEYBOARD, 1);
    if (f->field == 0 || f->next == 0 || f->close == 0)
    {
        sx_calls_close(c, f->window);
        return false;
    }
    return true;
}

int sx_dlg_find_wait(SxCalls *c, SxFindDialog *f, char *text, size_t size)
{
    SxCallsEvent e;
    while (sx_calls_wait(c, &e))
    {
        if (e.window != f->window)
        {
            continue;
        }
        if (e.kind == SX_WIN_EV_CLOSE || (e.kind == SX_WIN_EV_KEY && e.character == ESC) ||
            (e.kind == SX_WIN_EV_CLICK && e.element == f->close))
        {
            return SX_DLG_CANCEL;
        }
        if (e.kind == SX_WIN_EV_REFUSED)
        {
            note_refused(c, f->note, &e);
        }
        if (e.kind == SX_WIN_EV_ENTER || (e.kind == SX_WIN_EV_CLICK && e.element == f->next))
        {
            sx_calls_get_text(c, f->field, text, size);
            return 0;
        }
    }
    return SX_DLG_STOPPED;
}
