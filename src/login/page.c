/*
 * page.c - the log-in page (see page.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "page.h"
#include "wm.h"

#include <stdio.h>
#include <string.h>

#define PANEL_W   820
#define PANEL_PAD 30
#define HEAD_H    SX_WM_TITLE_H /* a title bar as the system question boxes have (J6) */
#define ROW_H     56 /* a field and the space below it */
#define FIELD_X   180
#define FIELD_H   40
#define BUTTON_W  180
#define BUTTON_H  40
#define LINE_H    26

static const SxTheme THEME = {
    .background = {92, 62, 44}, /* a plain warm brown */
    .panel = {238, 228, 212},
    .heading = {150, 84, 44},
    .heading_text = {255, 255, 255},
    .text = {40, 30, 24},
    .dim_text = {120, 104, 90},
    .selected = {200, 110, 40},
    .selected_text = {255, 255, 255},
    .line = {176, 156, 132},
    .scale = 2,
    .pad = 6,
};
static const SxColour WHITE = {255, 255, 255};
static const SxColour ERROR_TEXT = {176, 20, 20};

void sx_page_init(SxPage *p, const char *heading)
{
    memset(p, 0, sizeof *p);
    (void)snprintf(p->heading, sizeof p->heading, "%s", heading);
}

int sx_page_add_field(SxPage *p, const char *label, bool secret)
{
    if (p->field_count >= SX_PAGE_FIELDS_MAX)
    {
        return -1;
    }
    p->fields[p->field_count].label = label;
    p->fields[p->field_count].secret = secret;
    return p->field_count++;
}

int sx_page_add_button(SxPage *p, const char *label)
{
    if (p->button_count >= SX_PAGE_BUTTONS_MAX)
    {
        return -1;
    }
    p->buttons[p->button_count] = label;
    return p->button_count++;
}

/* The field with the keyboard, NULL when a button has it. */
static SxPageField *focus_field(SxPage *p)
{
    return (p->focus < p->field_count) ? &p->fields[p->focus] : NULL;
}

void sx_page_set_focus(SxPage *p, int focus)
{
    const int count = p->field_count + p->button_count;
    p->focus = (count > 0) ? ((focus % count) + count) % count : 0;
    const SxPageField *f = focus_field(p);
    p->caret = (f != NULL) ? strlen(f->text) : 0;
}

void sx_page_set_error(SxPage *p, const char *text)
{
    (void)snprintf(p->error, sizeof p->error, "%s", text);
}

void sx_page_wipe(SxPage *p, int field)
{
    if (field >= 0 && field < p->field_count)
    {
        SDL_memset(p->fields[field].text, 0, sizeof p->fields[field].text);
        if (p->focus == field)
        {
            p->caret = 0;
        }
    }
}

/* Take the character at a place out of the field with the keyboard. */
static void remove_at(SxPageField *f, size_t at)
{
    const size_t n = strlen(f->text);
    if (at < n)
    {
        memmove(&f->text[at], &f->text[at + 1], n - at);
    }
}

/* The keys that edit a field. */
static void edit_key(SxPage *p, SxPageField *f, SxPageKey key)
{
    const size_t n = strlen(f->text);
    switch (key)
    {
    case SX_PAGE_KEY_BACKSPACE:
        if (p->caret > 0)
        {
            p->caret--;
            remove_at(f, p->caret);
        }
        break;
    case SX_PAGE_KEY_DELETE:
        remove_at(f, p->caret);
        break;
    case SX_PAGE_KEY_LEFT:
        p->caret -= (p->caret > 0) ? 1u : 0u;
        break;
    case SX_PAGE_KEY_RIGHT:
        p->caret += (p->caret < n) ? 1u : 0u;
        break;
    case SX_PAGE_KEY_HOME:
        p->caret = 0;
        break;
    case SX_PAGE_KEY_END:
        p->caret = n;
        break;
    default:
        break;
    }
}

static int enter(SxPage *p)
{
    if (p->focus + 1 < p->field_count)
    {
        sx_page_set_focus(p, p->focus + 1);
        return -1;
    }
    if (p->button_count == 0)
    {
        return -1;
    }
    return (p->focus < p->field_count) ? 0 : p->focus - p->field_count;
}

int sx_page_key(SxPage *p, SxPageKey key)
{
    if (p->busy)
    {
        return -1;
    }
    SxPageField *f = focus_field(p);
    switch (key)
    {
    case SX_PAGE_KEY_ENTER:
        return enter(p);
    case SX_PAGE_KEY_TAB:
    case SX_PAGE_KEY_DOWN:
        sx_page_set_focus(p, p->focus + 1);
        break;
    case SX_PAGE_KEY_BACKTAB:
    case SX_PAGE_KEY_UP:
        sx_page_set_focus(p, p->focus - 1);
        break;
    default:
        if (f != NULL)
        {
            edit_key(p, f, key);
        }
        break;
    }
    return -1;
}

int sx_page_text(SxPage *p, const char *utf8)
{
    if (p->busy)
    {
        return -1;
    }
    SxPageField *f = focus_field(p);
    if (f == NULL)
    {
        return (utf8[0] == ' ') ? p->focus - p->field_count : -1;
    }
    for (const char *c = utf8; *c != '\0'; c++)
    {
        const size_t n = strlen(f->text);
        const unsigned char u = (unsigned char)*c;
        if (u >= 040 && u < 0177 && n < SX_PAGE_TEXT_MAX)
        {
            memmove(&f->text[p->caret + 1], &f->text[p->caret], n + 1 - p->caret);
            f->text[p->caret] = *c;
            p->caret++;
        }
    }
    return -1;
}

/* ---- where things are ---- */

static SxRect panel_rect(const SxPage *p, int w, int h)
{
    const int rows = (p->field_count * ROW_H) + BUTTON_H + (2 * LINE_H);
    const int ph = HEAD_H + (2 * PANEL_PAD) + rows;
    const int pw = (w < PANEL_W) ? w : PANEL_W;
    const int y = (h - ph) / 3; /* a little above the middle: names come below */
    return (SxRect){(w - pw) / 2, (y > 0) ? y : 0, pw, ph};
}

SxRect sx_page_field_rect(const SxPage *p, int w, int h, int field)
{
    const SxRect b = panel_rect(p, w, h);
    return (SxRect){b.x + FIELD_X, b.y + HEAD_H + PANEL_PAD + (field * ROW_H),
                    b.w - FIELD_X - PANEL_PAD, FIELD_H};
}

SxRect sx_page_button_rect(const SxPage *p, int w, int h, int button)
{
    const SxRect b = panel_rect(p, w, h);
    return (SxRect){b.x + FIELD_X + (button * (BUTTON_W + 20)),
                    b.y + HEAD_H + PANEL_PAD + (p->field_count * ROW_H), BUTTON_W, BUTTON_H};
}

/* The first line below the panel. */
static int below(const SxPage *p, int w, int h)
{
    const SxRect b = panel_rect(p, w, h);
    return b.y + b.h + PANEL_PAD;
}

SxRect sx_page_locked_rect(const SxPage *p, int w, int h, int index)
{
    const SxRect b = panel_rect(p, w, h);
    return (SxRect){b.x, below(p, w, h) + ((index + 1) * (LINE_H + 6)), b.w, LINE_H + 2};
}

static bool rect_has(SxRect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

int sx_page_click(SxPage *p, int w, int h, int x, int y)
{
    if (p->busy)
    {
        return -1;
    }
    for (int i = 0; i < p->field_count; i++)
    {
        if (rect_has(sx_page_field_rect(p, w, h, i), x, y))
        {
            sx_page_set_focus(p, i);
        }
    }
    for (int i = 0; i < p->button_count; i++)
    {
        if (rect_has(sx_page_button_rect(p, w, h, i), x, y))
        {
            sx_page_set_focus(p, p->field_count + i);
            return i;
        }
    }
    for (int i = 0; i < p->locked_count && p->field_count > 0; i++)
    {
        if (rect_has(sx_page_locked_rect(p, w, h, i), x, y))
        {
            (void)snprintf(p->fields[0].text, sizeof p->fields[0].text, "%s", p->locked[i]);
            sx_page_set_focus(p, (p->field_count > 1) ? 1 : 0);
        }
    }
    return -1;
}

/* ---- drawing ---- */

/* A box with a line around it, thicker when it has the keyboard. */
static void draw_box(SDL_Renderer *r, SxRect rc, SxColour inside, bool focus)
{
    const int t = focus ? 3 : 1;
    sx_ui_fill(r, (SxRect){rc.x - t, rc.y - t, rc.w + (2 * t), rc.h + (2 * t)},
               focus ? THEME.selected : THEME.line);
    sx_ui_fill(r, rc, inside);
}

static void draw_field(SDL_Renderer *r, const SxPage *p, int w, int h, int i, bool blink)
{
    const SxPageField *f = &p->fields[i];
    const SxRect rc = sx_page_field_rect(p, w, h, i);
    const bool focus = (p->focus == i) && !p->busy;
    const int ty = rc.y + ((rc.h - (8 * THEME.scale)) / 2);
    sx_ui_text(r, &THEME, rc.x - FIELD_X + PANEL_PAD, ty, THEME.text, f->label, 0);
    draw_box(r, rc, WHITE, focus);
    char shown[SX_PAGE_TEXT_MAX + 1];
    (void)snprintf(shown, sizeof shown, "%s", f->text);
    for (size_t n = 0; f->secret && shown[n] != '\0'; n++)
    {
        shown[n] = '*';
    }
    /* The part around the caret, when the text is longer than the box. */
    const size_t fit = (size_t)((rc.w - 20) / sx_ui_char_w(&THEME));
    const size_t from = (focus && p->caret > fit) ? p->caret - fit : 0;
    sx_ui_text(r, &THEME, rc.x + 10, ty, THEME.text, shown + from, fit);
    if (focus && blink)
    {
        const int cx = rc.x + 10 + ((int)(p->caret - from) * sx_ui_char_w(&THEME));
        sx_ui_fill(r, (SxRect){cx, rc.y + 6, 2, rc.h - 12}, THEME.text);
    }
}

static void draw_button(SDL_Renderer *r, const SxPage *p, int w, int h, int i)
{
    const SxRect rc = sx_page_button_rect(p, w, h, i);
    const bool focus = (p->focus == p->field_count + i) && !p->busy;
    draw_box(r, rc, (i == 0) ? THEME.heading : THEME.dim_text, focus);
    const int tw = (int)strlen(p->buttons[i]) * sx_ui_char_w(&THEME);
    sx_ui_text(r, &THEME, rc.x + ((rc.w - tw) / 2), rc.y + ((rc.h - (8 * THEME.scale)) / 2),
               THEME.heading_text, p->buttons[i], 0);
}

static void draw_names(SDL_Renderer *r, const SxPage *p, int w, int h)
{
    const SxRect b = panel_rect(p, w, h);
    int y = below(p, w, h);
    const size_t fit = (size_t)(b.w / sx_ui_char_w(&THEME));
    if (p->locked_count > 0)
    {
        sx_ui_text(r, &THEME, b.x, y, THEME.panel, "Locked sessions:", 0);
        for (int i = 0; i < p->locked_count; i++)
        {
            const SxRect rc = sx_page_locked_rect(p, w, h, i);
            sx_ui_fill(r, rc, THEME.heading);
            sx_ui_text(r, &THEME, rc.x + 10, rc.y + 6, THEME.heading_text, p->locked[i], fit);
            y = rc.y + rc.h;
        }
        y += 20;
    }
    for (int i = 0; i < SX_PAGE_NOTES_MAX; i++)
    {
        if (p->notes[i][0] != '\0')
        {
            sx_ui_text(r, &THEME, b.x, y, THEME.panel, p->notes[i], fit);
            y += LINE_H;
        }
    }
}

void sx_page_draw(SDL_Renderer *r, const SxPage *p, int w, int h, bool blink)
{
    sx_ui_fill(r, (SxRect){0, 0, w, h}, THEME.background);
    const SxRect b = panel_rect(p, w, h);
    draw_box(r, b, THEME.panel, false);
    /* The title bar of a system question box (main.c draw_window): its height, the system
     * band's colour, white text in the 8 x 8 font 6 pixels in. */
    sx_ui_fill(r, (SxRect){b.x, b.y, b.w, HEAD_H},
               (SxColour){SX_WM_BAND_R, SX_WM_BAND_G, SX_WM_BAND_B});
    SxTheme small = THEME;
    small.scale = 1;
    sx_ui_text(r, &small, b.x + 6, b.y + ((HEAD_H - 8) / 2), WHITE, p->heading,
               (size_t)((b.w - 12) / 8));
    for (int i = 0; i < p->field_count; i++)
    {
        draw_field(r, p, w, h, i, blink);
    }
    for (int i = 0; i < p->button_count; i++)
    {
        draw_button(r, p, w, h, i);
    }
    /* What went wrong, on two lines when it is long. */
    const size_t fit = (size_t)((b.w - (2 * PANEL_PAD)) / sx_ui_char_w(&THEME));
    const SxRect bt = sx_page_button_rect(p, w, h, 0);
    size_t first = strlen(p->error);
    if (first > fit)
    {
        first = fit;
        while (first > 0 && p->error[first] != ' ')
        {
            first--;
        }
        first = (first > 0) ? first : fit;
        sx_ui_text(r, &THEME, b.x + PANEL_PAD, bt.y + bt.h + 16 + LINE_H, ERROR_TEXT,
                   p->error + first + 1, fit);
    }
    sx_ui_text(r, &THEME, b.x + PANEL_PAD, bt.y + bt.h + 16, ERROR_TEXT, p->error, first);
    draw_names(r, p, w, h);
}
