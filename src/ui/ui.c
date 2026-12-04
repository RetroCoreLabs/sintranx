/*
 * ui.c - screen elements for native sintranx programs (see ui.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "ui.h"

#include <string.h>

static const SxTheme DEFAULT_THEME = {
    .background = {28, 32, 40},
    .panel = {38, 44, 56},
    .heading = {60, 70, 110},
    .heading_text = {255, 255, 255},
    .text = {225, 225, 225},
    .dim_text = {140, 140, 150},
    .selected = {200, 120, 40},
    .selected_text = {255, 255, 255},
    .line = {20, 22, 28},
    .scale = 2,
    .pad = 6,
};

const SxTheme *sx_ui_default_theme(void)
{
    return &DEFAULT_THEME;
}

int sx_ui_char_w(const SxTheme *t)
{
    return 8 * t->scale;
}

int sx_ui_row_h(const SxTheme *t)
{
    return (8 * t->scale) + t->pad;
}

int sx_ui_list_visible(const SxTheme *t, SxRect area)
{
    const int rows = (area.h - sx_ui_row_h(t)) / sx_ui_row_h(t);
    return (rows > 0) ? rows : 0;
}

int sx_ui_list_hit(const SxTheme *t, SxRect area, int scroll, size_t count, int x, int y)
{
    if (t == NULL || x < area.x || x >= area.x + area.w || y < area.y || y >= area.y + area.h)
    {
        return -1;
    }
    const int below_title = y - area.y - sx_ui_row_h(t);
    if (below_title < 0)
    {
        return -1;
    }
    const int row = scroll + (below_title / sx_ui_row_h(t));
    return (row >= 0 && (size_t)row < count) ? row : -1;
}

int sx_ui_list_follow(const SxTheme *t, SxRect area, int scroll, int selected)
{
    const int visible = sx_ui_list_visible(t, area);
    if (selected < 0 || visible <= 0)
    {
        return (scroll > 0) ? scroll : 0;
    }
    if (selected < scroll)
    {
        return selected;
    }
    if (selected >= scroll + visible)
    {
        return selected - visible + 1;
    }
    return scroll;
}

void sx_ui_fill(SDL_Renderer *r, SxRect rc, SxColour c)
{
    const SDL_FRect f = {(float)rc.x, (float)rc.y, (float)rc.w, (float)rc.h};
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
    SDL_RenderFillRect(r, &f);
}

void sx_ui_text(SDL_Renderer *r, const SxTheme *t, int x, int y, SxColour c, const char *s,
                size_t max_chars)
{
    if (s == NULL || s[0] == '\0')
    {
        return;
    }
    char buf[256];
    size_t n = strlen(s);
    if (max_chars > 0 && n > max_chars)
    {
        n = max_chars;
    }
    if (n >= sizeof buf)
    {
        n = sizeof buf - 1;
    }
    memcpy(buf, s, n);
    buf[n] = '\0';
    const float sc = (float)t->scale;
    SDL_SetRenderScale(r, sc, sc);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
    SDL_RenderDebugText(r, (float)x / sc, (float)y / sc, buf);
    SDL_SetRenderScale(r, 1.0f, 1.0f);
}

/* Characters that fit in a width, after the padding on both sides. */
static size_t fit_chars(const SxTheme *t, int width)
{
    const int w = width - (2 * t->pad);
    return (w > 0) ? (size_t)(w / sx_ui_char_w(t)) : 0;
}

static void title_row(SDL_Renderer *r, const SxTheme *t, SxRect area, const char *title)
{
    const SxRect head = {area.x, area.y, area.w, sx_ui_row_h(t)};
    sx_ui_fill(r, head, t->heading);
    if (fit_chars(t, area.w) > 0)
    {
        sx_ui_text(r, t, area.x + t->pad, area.y + (t->pad / 2), t->heading_text, title,
                   fit_chars(t, area.w));
    }
}

void sx_ui_list(SDL_Renderer *r, const SxTheme *t, SxRect area, const char *title,
                const char *const *rows, size_t count, int selected, int scroll,
                const char *empty)
{
    sx_ui_fill(r, area, t->panel);
    title_row(r, t, area, title);
    const size_t fit = fit_chars(t, area.w);
    if (fit == 0)
    {
        return;
    }
    const int rh = sx_ui_row_h(t);
    if (count == 0 && empty != NULL)
    {
        sx_ui_text(r, t, area.x + t->pad, area.y + rh + (t->pad / 2), t->dim_text, empty, fit);
        return;
    }
    const int visible = sx_ui_list_visible(t, area);
    for (int i = 0; i < visible; i++)
    {
        const int row = scroll + i;
        if (row < 0 || (size_t)row >= count)
        {
            break;
        }
        const int y = area.y + rh + (i * rh);
        SxColour c = t->text;
        if (row == selected)
        {
            sx_ui_fill(r, (SxRect){area.x, y, area.w, rh}, t->selected);
            c = t->selected_text;
        }
        sx_ui_text(r, t, area.x + t->pad, y + (t->pad / 2), c, rows[row], fit);
    }
}

void sx_ui_panel(SDL_Renderer *r, const SxTheme *t, SxRect area, const char *title,
                 const char *const *lines, size_t count)
{
    sx_ui_fill(r, area, t->panel);
    title_row(r, t, area, title);
    const size_t fit = fit_chars(t, area.w);
    const int rh = sx_ui_row_h(t);
    for (size_t i = 0; i < count && fit > 0; i++)
    {
        const int y = area.y + rh + ((int)i * rh);
        if (y + rh > area.y + area.h)
        {
            break;
        }
        sx_ui_text(r, t, area.x + t->pad, y + (t->pad / 2), t->text, lines[i], fit);
    }
}

size_t sx_ui_wrap(const uint8_t *s, size_t len, size_t cols, size_t *starts, size_t *lens,
                  size_t max)
{
    size_t lines = 0;
    size_t at = 0;
    if (s == NULL || cols == 0)
    {
        return 0;
    }
    while (at < len)
    {
        while (at < len && s[at] == (uint8_t)' ')
        {
            at++; /* a line never starts with the space it was broken at */
        }
        if (at >= len)
        {
            break;
        }
        size_t n = len - at;
        if (n > cols)
        {
            /* The last space inside the line; a word longer than the line is cut hard. */
            size_t brk = cols;
            while (brk > 0 && s[at + brk] != (uint8_t)' ')
            {
                brk--;
            }
            n = (brk > 0) ? brk : cols;
        }
        size_t shown = n;
        while (shown > 0 && s[at + shown - 1] == (uint8_t)' ')
        {
            shown--; /* no spaces at the end of a line */
        }
        if (lines < max)
        {
            starts[lines] = at;
            lens[lines] = shown;
        }
        lines++;
        at += n;
    }
    return lines;
}

/* ---- UTF-8 into the 8-bit text of the font (ui.h) ---- */

/* One UTF-8 character at s: its code point, *used the bytes it takes. -1: not UTF-8 (one byte
 * used). Overlong forms and surrogates count as not UTF-8. */
static long utf8_step(const uint8_t *s, size_t *used)
{
    const uint8_t b = s[0];
    size_t n = 0;
    unsigned long cp = 0;
    unsigned long least = 0;
    *used = 1;
    if (b < 0x80u)
    {
        return (long)b;
    }
    if ((b & 0xE0u) == 0xC0u)
    {
        n = 2;
        cp = b & 0x1Fu;
        least = 0x80u;
    }
    else if ((b & 0xF0u) == 0xE0u)
    {
        n = 3;
        cp = b & 0x0Fu;
        least = 0x800u;
    }
    else if ((b & 0xF8u) == 0xF0u)
    {
        n = 4;
        cp = b & 0x07u;
        least = 0x10000u;
    }
    else
    {
        return -1;
    }
    for (size_t i = 1; i < n; i++)
    {
        if ((s[i] & 0xC0u) != 0x80u) /* also the ending zero */
        {
            return -1;
        }
        cp = (cp << 6u) | (s[i] & 0x3Fu);
    }
    if (cp < least || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
    {
        return -1;
    }
    *used = n;
    return (long)cp;
}

/* The byte the font shows for a code point (ui.h, sx_ui_from_utf8). */
static uint8_t font_byte(long cp)
{
    if (cp >= 0 && cp < 0x80)
    {
        return (uint8_t)cp;
    }
    if (cp >= 0xA1 && cp <= 0xFF)
    {
        return (uint8_t)cp;
    }
    switch (cp)
    {
    case 0x2039: /* single left guillemet */
    case 0x2190: /* leftwards arrow */
    case 0x21D0: /* leftwards double arrow */
        return '<';
    case 0x203A: /* single right guillemet */
    case 0x2192: /* rightwards arrow */
    case 0x21D2: /* rightwards double arrow */
        return '>';
    case 0x2191: /* upwards arrow */
    case 0x21D1: /* upwards double arrow */
        return '^';
    case 0x2193: /* downwards arrow */
    case 0x21D3: /* downwards double arrow */
        return 'v';
    case 0x2334: /* the space key's sign */
        return '_';
    default:
        return '?';
    }
}

size_t sx_ui_from_utf8(uint8_t *out, size_t cap, const char *utf8)
{
    size_t n = 0;
    if (out == NULL || utf8 == NULL)
    {
        return 0;
    }
    const uint8_t *s = (const uint8_t *)utf8;
    while (*s != 0u && n < cap)
    {
        size_t used = 1;
        out[n++] = font_byte(utf8_step(s, &used));
        s += used;
    }
    return n;
}

size_t sx_ui_chars(const char *utf8)
{
    size_t n = 0;
    if (utf8 == NULL)
    {
        return 0;
    }
    const uint8_t *s = (const uint8_t *)utf8;
    while (*s != 0u)
    {
        size_t used = 1;
        (void)utf8_step(s, &used);
        s += used;
        n++;
    }
    return n;
}
