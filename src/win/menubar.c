/*
 * menubar.c - a menu bar for the windows the desktop draws itself (see menubar.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "menubar.h"
#include "sx_host.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* A title or an item: its text's width plus the theme's padding on both sides (as wincall.c
 * natural_width). */
static int natural_width(const char *text)
{
    const SxTheme *t = sx_ui_default_theme();
    return ((int)strlen(text) * sx_ui_char_w(t)) + (2 * t->pad);
}

static bool inside(SxRect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

int sx_menubar_h(void)
{
    return sx_ui_row_h(sx_ui_default_theme());
}

void sx_menubar_init(SxMenuBar *b, const SxMenuDef *menus, size_t count)
{
    b->menus = menus;
    b->count = count;
    b->open = -1;
}

SxRect sx_menubar_title_rect(const SxMenuBar *b, SxRect bar, size_t i)
{
    SxRect r = {bar.x, bar.y, 0, bar.h};
    for (size_t k = 0; b != NULL && k < b->count; k++)
    {
        r.w = natural_width(b->menus[k].title);
        if (k == i)
        {
            return r;
        }
        r.x += r.w;
    }
    r.w = 0;
    return r;
}

SxRect sx_menubar_popup_rect(const SxMenuBar *b, SxRect bar, size_t i)
{
    const SxRect title = sx_menubar_title_rect(b, bar, i);
    if (title.w == 0)
    {
        return title;
    }
    const SxMenuDef *m = &b->menus[i];
    SxRect r = {title.x, bar.y + bar.h, 0, (int)m->count * sx_ui_row_h(sx_ui_default_theme())};
    for (size_t k = 0; k < m->count; k++)
    {
        r.w = SDL_max(r.w, natural_width(m->items[k]));
    }
    r.x = SDL_max(bar.x, SDL_min(r.x, bar.x + bar.w - r.w));
    return r;
}

bool sx_menubar_press(SxMenuBar *b, SxRect bar, int x, int y, int *menu, int *item)
{
    *menu = -1;
    *item = -1;
    if (b == NULL)
    {
        return false;
    }
    const int open = b->open;
    if (inside(bar, x, y))
    {
        b->open = -1;
        for (size_t i = 0; i < b->count; i++)
        {
            if (inside(sx_menubar_title_rect(b, bar, i), x, y) && (int)i != open)
            {
                b->open = (int)i;
            }
        }
        return true;
    }
    if (open < 0)
    {
        return false;
    }
    b->open = -1;
    const SxRect box = sx_menubar_popup_rect(b, bar, (size_t)open);
    if (inside(box, x, y))
    {
        *menu = open;
        *item = (y - box.y) / sx_ui_row_h(sx_ui_default_theme());
    }
    return true;
}

/* One title or item: its background, then its text. */
static void draw_part(SDL_Renderer *r, SxRect rc, const char *text, bool open)
{
    const SxTheme *t = sx_ui_default_theme();
    sx_ui_fill(r, rc, open ? t->selected : t->panel);
    sx_ui_text(r, t, rc.x + t->pad, rc.y + (t->pad / 2), open ? t->selected_text : t->text, text,
               0);
}

void sx_menubar_draw(SDL_Renderer *r, const SxMenuBar *b, SxRect bar)
{
    const SxTheme *t = sx_ui_default_theme();
    if (b == NULL || bar.w <= 0)
    {
        return;
    }
    sx_ui_fill(r, bar, t->panel);
    for (size_t i = 0; i < b->count; i++)
    {
        draw_part(r, sx_menubar_title_rect(b, bar, i), b->menus[i].title, (int)i == b->open);
    }
    if (b->open < 0 || (size_t)b->open >= b->count)
    {
        return;
    }
    const SxMenuDef *m = &b->menus[b->open];
    const SxRect box = sx_menubar_popup_rect(b, bar, (size_t)b->open);
    const int row_h = sx_ui_row_h(t);
    for (size_t k = 0; k < m->count; k++)
    {
        draw_part(r, (SxRect){box.x, box.y + ((int)k * row_h), box.w, row_h}, m->items[k], false);
    }
    /* A line around the box, as the window call draws one. */
    sx_ui_fill(r, (SxRect){box.x, box.y, box.w, 1}, t->line);
    sx_ui_fill(r, (SxRect){box.x, box.y + box.h - 1, box.w, 1}, t->line);
    sx_ui_fill(r, (SxRect){box.x, box.y, 1, box.h}, t->line);
    sx_ui_fill(r, (SxRect){box.x + box.w - 1, box.y, 1, box.h}, t->line);
}

/* Add a formatted line part to out at *at; out stays NUL ended, a part that does not fit is
 * cut. */
static void put(char *out, size_t n, size_t *at, const char *fmt, ...) SX_PRINTF_FUNC(4, 5);

static void put(char *out, size_t n, size_t *at, const char *fmt, ...)
{
    if (*at + 1u >= n)
    {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    const int k = vsnprintf(out + *at, n - *at, fmt, ap);
    va_end(ap);
    *at = (k > 0) ? SDL_min(n - 1u, *at + (size_t)k) : *at;
}

size_t sx_menubar_read(const SxMenuBar *b, SxRect bar, SxRect origin, char *out, size_t n)
{
    size_t at = 0;
    if (out == NULL || n == 0)
    {
        return 0;
    }
    out[0] = '\0';
    if (b == NULL)
    {
        return 0;
    }
    put(out, n, &at, "menubar %d,%d,%d,%d \"\"\n", bar.x - origin.x, bar.y - origin.y, bar.w,
        bar.h);
    const int row_h = sx_ui_row_h(sx_ui_default_theme());
    for (size_t i = 0; i < b->count; i++)
    {
        const SxRect t = sx_menubar_title_rect(b, bar, i);
        put(out, n, &at, "menu %d,%d,%d,%d%s \"%s\"\n", t.x - origin.x, t.y - origin.y, t.w, t.h,
            ((int)i == b->open) ? " open" : "", b->menus[i].title);
        const SxRect box = sx_menubar_popup_rect(b, bar, i);
        for (size_t k = 0; k < b->menus[i].count; k++)
        {
            put(out, n, &at, "item %d,%d,%d,%d \"%s\"\n", box.x - origin.x,
                box.y + ((int)k * row_h) - origin.y, box.w, row_h, b->menus[i].items[k]);
        }
    }
    return at;
}
