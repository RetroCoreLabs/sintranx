/*
 * textform.c - parity and line ends of SINTRAN text files (see textform.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "textform.h"

#include <stdio.h>

#include <SDL3/SDL.h>

#include "mon_parity.h"

#define CR  0x0Du
#define LF  0x0Au
#define TAB 0x09u

SxTextForm sx_text_form_new(void)
{
    const SxTextForm f = {true, false, SX_LINE_END_CRLF};
    return f;
}

/* Even parity in every byte, or bit 7 clear in every byte; a raw file can be both. An empty one
 * is a new file: the file layer makes its form at the close. */
static int find_parity(const uint8_t *bytes, size_t n, bool flagged, SxTextForm *form, char *why,
                       size_t whyn)
{
    MonParityCount c;
    (void)mon_parity_check_buf(bytes, n, &c);
    form->parity = (c.odd == 0);
    form->unsure = false;
    if (c.odd == 0)
    {
        form->unsure = !flagged && n > 0;
        for (size_t i = 0; i < n && form->unsure; i++)
        {
            form->unsure = (bytes[i] & 0x80u) == 0;
        }
        return 0;
    }
    for (size_t i = 0; i < n; i++)
    {
        if ((bytes[i] & 0x80u) != 0)
        {
            (void)snprintf(why, whyn,
                           "not a text file: some bytes have bit 7 set and some odd parity");
            return -1;
        }
    }
    return 0;
}

static int find_line_end(const uint8_t *bytes, size_t n, SxLineEnd *end, char *why, size_t whyn)
{
    size_t crlf = 0;
    size_t cr = 0;
    size_t lf = 0;
    for (size_t i = 0; i < n; i++)
    {
        const uint8_t c = bytes[i] & 0x7Fu;
        if (c == CR && i + 1 < n && (bytes[i + 1] & 0x7Fu) == LF)
        {
            crlf++;
            i++;
        }
        else
        {
            cr += (c == CR) ? 1u : 0u;
            lf += (c == LF) ? 1u : 0u;
        }
    }
    if ((crlf > 0) + (cr > 0) + (lf > 0) > 1)
    {
        (void)snprintf(why, whyn, "line ends of more than one kind: %zu CR LF, %zu CR, %zu LF",
                       crlf, cr, lf);
        return -1;
    }
    *end = (cr > 0) ? SX_LINE_END_CR : (lf > 0) ? SX_LINE_END_LF : SX_LINE_END_CRLF;
    return 0;
}

int sx_text_decode(const uint8_t *bytes, size_t n, bool flagged, size_t max, SxTextForm *form,
                   uint8_t **text, size_t *length, char *why, size_t whyn)
{
    if ((bytes == NULL && n > 0) || form == NULL || text == NULL || length == NULL ||
        why == NULL || whyn == 0)
    {
        return -1;
    }
    if (find_parity(bytes, n, flagged, form, why, whyn) != 0 ||
        find_line_end(bytes, n, &form->end, why, whyn) != 0)
    {
        return -1;
    }
    uint8_t *out = SDL_malloc(n + 1);
    if (out == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    size_t k = 0;
    for (size_t i = 0; i < n; i++)
    {
        const uint8_t c = bytes[i] & 0x7Fu;
        if (c == CR || c == LF)
        {
            i += (form->end == SX_LINE_END_CRLF) ? 1u : 0u;
            out[k++] = LF;
        }
        else if (c == TAB || (c >= 0x20u && c < 0x7Fu))
        {
            out[k++] = c;
        }
        else
        {
            (void)snprintf(why, whyn, "byte %zu is the control character %oB", i, (unsigned)c);
            SDL_free(out);
            return -1;
        }
    }
    if (k > max)
    {
        (void)snprintf(why, whyn, "the text is %zu bytes; the editor takes %zu", k, max);
        SDL_free(out);
        return -1;
    }
    *text = out;
    *length = k;
    return 0;
}

/* The place of a character, as the editor counts: from 1, a column a character. */
static int refuse_char(const uint8_t *text, size_t at, char *why, size_t whyn)
{
    size_t line = 1;
    size_t column = 1;
    for (size_t i = 0; i < at; i++)
    {
        column = (text[i] == LF) ? 1 : column + 1;
        line += (text[i] == LF) ? 1u : 0u;
    }
    (void)snprintf(why, whyn, "line %zu, column %zu: character %oB is not one a 7-bit file holds",
                   line, column, (unsigned)text[at]);
    return -1;
}

int sx_text_encode(const uint8_t *text, size_t length, SxTextForm form, uint8_t **bytes,
                   size_t *n, char *why, size_t whyn)
{
    if ((text == NULL && length > 0) || bytes == NULL || n == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    uint8_t *out = SDL_malloc((length * 2) + 1);
    if (out == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    size_t k = 0;
    for (size_t i = 0; i < length; i++)
    {
        if (text[i] == LF)
        {
            if (form.end != SX_LINE_END_LF)
            {
                out[k++] = CR;
            }
            if (form.end != SX_LINE_END_CR)
            {
                out[k++] = LF;
            }
        }
        else if (text[i] == TAB || (text[i] >= 0x20u && text[i] < 0x7Fu))
        {
            out[k++] = text[i];
        }
        else
        {
            SDL_free(out);
            return refuse_char(text, i, why, whyn);
        }
    }
    if (form.parity)
    {
        MonParityCount c;
        (void)mon_parity_check_buf(out, k, &c);
        if (form.unsure && c.odd > 0)
        {
            (void)snprintf(why, whyn, "the file does not show if its text has parity: every byte "
                                      "reads the same both ways, the new text does not");
            SDL_free(out);
            return -1;
        }
        mon_parity_add_buf(out, k);
    }
    *bytes = out;
    *n = k;
    return 0;
}
