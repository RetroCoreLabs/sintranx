/*
 * line_input.c - read one command line key by key (see line_input.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "line_input.h"

void sx_line_clear(SxLine *line)
{
    if (line == NULL)
    {
        return;
    }
    line->len = 0;
    line->text[0] = '\0';
}

static void echo_bytes(SxEchoFn echo, void *ctx, const char *bytes, size_t len)
{
    if (echo != NULL)
    {
        echo(ctx, bytes, len);
    }
}

SxLineState sx_line_key(SxLine *line, uint8_t key, SxEchoFn echo, void *ctx)
{
    if (line == NULL)
    {
        return SX_LINE_MORE;
    }
    const uint8_t ch = (uint8_t)(key & 0x7Fu);

    if (ch == SX_KEY_CR)
    {
        return SX_LINE_DONE;
    }
    if (ch == SX_KEY_CTRL_A)
    {
        if (line->len > 0)
        {
            line->len--;
            line->text[line->len] = '\0';
            const char back = (char)SX_KEY_CTRL_A;
            echo_bytes(echo, ctx, &back, 1);
        }
        return SX_LINE_MORE;
    }
    if (ch == SX_KEY_CTRL_Q)
    {
        sx_line_clear(line);
        return SX_LINE_MORE;
    }
    if (ch < 0x20u || ch == 0x7Fu)
    {
        return SX_LINE_MORE; /* other control bytes: not measured, not taken */
    }
    if (line->len < SX_LINE_MAX)
    {
        line->text[line->len] = (char)ch;
        line->len++;
        line->text[line->len] = '\0';
        const char c = (char)ch;
        echo_bytes(echo, ctx, &c, 1);
    }
    return SX_LINE_MORE;
}
