/*
 * cliptext.c - text between ISO 8859-1 and the host's clipboard (see cliptext.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "cliptext.h"

#include <string.h>

#include <SDL3/SDL.h>

#define LINE_END 012
#define TAB      011
#define CR       015

char *sx_clip_to_utf8(const uint8_t *bytes, size_t n)
{
    char *out = SDL_malloc((2 * n) + 1);
    if (out == NULL)
    {
        return NULL;
    }
    size_t at = 0;
    for (size_t i = 0; i < n; i++)
    {
        if (bytes[i] < 0x80u)
        {
            out[at++] = (char)bytes[i];
        }
        else
        {
            out[at++] = (char)(0xC0u | (bytes[i] >> 6u));
            out[at++] = (char)(0x80u | (bytes[i] & 0x3Fu));
        }
    }
    out[at] = '\0';
    return out;
}

/* Is the character one that the element holds? */
static SxWinReason check(uint32_t c, bool many)
{
    if (c > 0xFFu)
    {
        return SX_WIN_REASON_NOT_LATIN;
    }
    if (many && (c == TAB || c == LINE_END))
    {
        return SX_WIN_REASON_NONE;
    }
    return ((c & 0x7Fu) < 040 || c == 0177) ? SX_WIN_REASON_CONTROL : SX_WIN_REASON_NONE;
}

SxWinReason sx_clip_from_utf8(const char *utf8, bool many, size_t max, uint8_t **out, size_t *n,
                              uint32_t *character)
{
    *out = NULL;
    *n = 0;
    *character = 0;
    const char *p = (utf8 != NULL) ? utf8 : "";
    uint8_t *bytes = SDL_malloc(strlen(p) + 1); /* never more bytes than the UTF-8 has */
    if (bytes == NULL)
    {
        return SX_WIN_REASON_MEMORY;
    }
    SxWinReason why = (*p == '\0') ? SX_WIN_REASON_NO_TEXT : SX_WIN_REASON_NONE;
    size_t have = 0;
    while (why == SX_WIN_REASON_NONE && *p != '\0')
    {
        uint32_t c = SDL_StepUTF8(&p, NULL); /* bytes that are not UTF-8 come as FFFD hex */
        if (c == CR)
        {
            p += (*p == '\n') ? 1 : 0;
            c = LINE_END;
        }
        why = check(c, many);
        *character = (why != SX_WIN_REASON_NONE) ? c : 0;
        if (why == SX_WIN_REASON_NONE)
        {
            bytes[have++] = (uint8_t)c;
        }
    }
    if (why == SX_WIN_REASON_NONE && have > max)
    {
        why = SX_WIN_REASON_LIMIT;
    }
    if (why != SX_WIN_REASON_NONE)
    {
        SDL_free(bytes);
        return why;
    }
    *out = bytes;
    *n = have;
    return SX_WIN_REASON_NONE;
}

static bool sdl_put(void *context, const char *utf8)
{
    (void)context;
    return SDL_SetClipboardText(utf8);
}

static char *sdl_get(void *context)
{
    (void)context;
    return SDL_GetClipboardText();
}

SxWinClipboard sx_clip_sdl(void)
{
    const SxWinClipboard c = {NULL, sdl_put, sdl_get};
    return c;
}
