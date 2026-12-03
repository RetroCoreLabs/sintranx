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

#include "gfx.h"
#include "ui.h"

#define ESC        033
#define CR         015
#define FILES_MAX  1024
#define USERS_MAX  64
#define TEXT_LINES 5 /* lines of text in the question box */
#define RGB(v)     (SX_WIN_COLOUR_RGB | (uint32_t)(v))

/* The icon's batch is built in the call text's room: it is sent before any other text. */
#define ICON_AT   SX_CALLS_TEXT_AT
#define ICON_ROOM 1024u

static SxRect place(int x, int y, int w, int h)
{
    const SxRect r = {x, y, w, h};
    return r;
}

/* A button's natural width: as wincall.c gives an element of that text (ASCII texts here). */
static int button_width(const char *text)
{
    const SxTheme *t = sx_ui_default_theme();
    return ((int)strlen(text) * sx_ui_char_w(t)) + (2 * t->pad);
}

SxRect sx_dlg_button_rect(int window_w, int window_h, const char *const texts[], size_t count,
                          size_t index)
{
    SxRect r = {0, 0, 0, 0};
    if (texts == NULL || index >= count)
    {
        return r;
    }
    int right = window_w - SX_DLG_BUTTON_X;
    for (size_t i = count; i > index + 1; i--)
    {
        right -= button_width(texts[i - 1]) + SX_DLG_BUTTON_GAP;
    }
    r.w = button_width(texts[index]);
    r.x = right - r.w;
    r.y = window_h - SX_DLG_BUTTON_FROM_BOTTOM;
    r.h = sx_ui_row_h(sx_ui_default_theme());
    return r;
}

/* Where a button is made: its width 0, so it follows its text. */
static SxRect button_place(int window_w, int window_h, const char *const texts[], size_t count,
                           size_t index)
{
    const SxRect r = sx_dlg_button_rect(window_w, window_h, texts, count, index);
    return place(r.x, r.y, 0, 0);
}

void sx_dlg_title(const SxCalls *c, const char *title, char *out, size_t size)
{
    if (c->who != NULL && c->who[0] != '\0')
    {
        (void)snprintf(out, size, "%s: %s", c->who, title);
    }
    else
    {
        (void)snprintf(out, size, "%s", title);
    }
}

/* The flags of a question box's window: the program's own, or the caller's system kind. */
static uint16_t box_flags(const SxCalls *c)
{
    return ((c->box_flags & SX_WIN_FLAG_SYSTEM) != 0) ? SX_WIN_FLAG_SYSTEM : SX_WIN_FLAG_QUESTION;
}

static int icon_call(void *context, uint32_t block)
{
    const SxCalls *c = context;
    return sx_win_mon175(c->w, c->number, c->mem, block);
}

/* A question mark on a blue disc, or a warning mark on an amber triangle, in NDC (0..1). */
static int icon_marks(SxGfxBatch *b, bool question)
{
    static const SxGfxPoint TRIANGLE[] = {{0.5, 0.97}, {0.97, 0.06}, {0.03, 0.06}};
    SxGfxPoint disc[24];
    for (int i = 0; i < 24; i++)
    {
        const double a = (SDL_PI_D * 2.0 * i) / 24.0;
        disc[i] = (SxGfxPoint){0.5 + (0.46 * SDL_cos(a)), 0.5 + (0.46 * SDL_sin(a))};
    }
    int st = sx_gfx_colour(b, RGB(question ? 0x3070D0 : 0xE0A020));
    st = (st == 0) ? sx_gfx_fill_area(b, question ? 24 : 3, question ? disc : TRIANGLE) : st;
    st = (st == 0) ? sx_gfx_colour(b, RGB(question ? 0xFFFFFF : 0x000000)) : st;
    const uint8_t *mark = (const uint8_t *)(question ? "?" : "!");
    st = (st == 0) ? sx_gfx_text(b, (SxGfxPoint){0.42, 0.3}, mark, 1) : st;
    return (st == 0) ? sx_gfx_batch_send(b) : st;
}

/* The icon at the box's left. A refusal leaves the box without it. */
static void put_icon(SxCalls *c, uint32_t window, bool question)
{
    const uint32_t area =
        sx_calls_create(c, SX_WIN_DRAWING, window,
                        place(SX_DLG_BUTTON_X, SX_DLG_LISTS_Y, SX_DLG_ICON, SX_DLG_ICON), "");
    SxGfxBatch b = {.call = icon_call,
                    .context = c,
                    .bytes = c->memory + ICON_AT,
                    .address = ICON_AT,
                    .room = ICON_ROOM};
    if (area != 0 && sx_gfx_batch_begin(&b, area, SX_GFX_SPACE_NDC, SX_GFX_FORM_16) == 0)
    {
        (void)icon_marks(&b, question); /* refused: the area stays empty */
    }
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
                              place(SX_DLG_TEXT_X, SX_DLG_LISTS_Y + (i * row), 0, 0), line);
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
    char full[SX_WM_TITLE_MAX + 1];
    sx_dlg_title(c, title, full, sizeof full);
    const uint32_t window = sx_calls_open(c, SX_DLG_ASK_W, SX_DLG_ASK_H, box_flags(c), full);
    if (window == 0)
    {
        return SX_DLG_CANCEL; /* no window to ask in: nothing is lost by taking it as Cancel */
    }
    size_t count = 0;
    while (count < 3 && buttons[count] != NULL)
    {
        count++;
    }
    put_icon(c, window, count > 1);
    const int columns =
        (SX_DLG_ASK_W - SX_DLG_TEXT_X - SX_DLG_BUTTON_X) / sx_ui_char_w(sx_ui_default_theme());
    put_lines(c, window, text, (size_t)columns - 1);
    uint32_t made[3] = {0, 0, 0};
    for (size_t i = 0; i < count; i++)
    {
        made[i] = sx_calls_create(c, SX_WIN_BUTTON, window,
                                  button_place(SX_DLG_ASK_W, SX_DLG_ASK_H, buttons, count, i),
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
        if (e.kind == SX_WIN_EV_KEY && e.character == CR && count > 0)
        {
            answer = 0; /* Enter: the usual choice, the first button */
        }
        for (size_t i = 0; e.kind == SX_WIN_EV_CLICK && i < count; i++)
        {
            answer = (made[i] != 0 && e.element == made[i]) ? (int)i : answer;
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
    const char *const buttons[2] = {accept, "Cancel"};
    char full[SX_WM_TITLE_MAX + 1];
    sx_dlg_title(c, title, full, sizeof full);
    d->window = sx_calls_open(c, SX_DLG_FILE_W, SX_DLG_FILE_H, box_flags(c), full);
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
    d->accept = sx_calls_create(c, SX_WIN_BUTTON, d->window,
                                button_place(SX_DLG_FILE_W, SX_DLG_FILE_H, buttons, 2, 0), accept);
    d->cancel = sx_calls_create(c, SX_WIN_BUTTON, d->window,
                                button_place(SX_DLG_FILE_W, SX_DLG_FILE_H, buttons, 2, 1),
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
    static const char *const BUTTONS[2] = {"Find next", "Close"};
    char full[SX_WM_TITLE_MAX + 1];
    sx_dlg_title(c, "Find", full, sizeof full);
    f->window = sx_calls_open(c, SX_DLG_FIND_W, SX_DLG_FIND_H, 0, full);
    if (f->window == 0)
    {
        return false;
    }
    f->field = sx_calls_create(
        c, SX_WIN_TEXT_FIELD, f->window,
        place(SX_DLG_BUTTON_X, SX_DLG_LISTS_Y, SX_DLG_FIND_W - (2 * SX_DLG_BUTTON_X), 0), text);
    f->note = sx_calls_create(c, SX_WIN_LABEL, f->window,
                              place(SX_DLG_BUTTON_X, SX_DLG_LISTS_Y + 36, 0, 0), "");
    f->next = sx_calls_create(c, SX_WIN_BUTTON, f->window,
                              button_place(SX_DLG_FIND_W, SX_DLG_FIND_H, BUTTONS, 2, 0), BUTTONS[0]);
    f->close = sx_calls_create(c, SX_WIN_BUTTON, f->window,
                               button_place(SX_DLG_FIND_W, SX_DLG_FIND_H, BUTTONS, 2, 1),
                               BUTTONS[1]);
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
