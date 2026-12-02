/*
 * xterm_keys.c - an xterm's bytes as keys (see xterm_keys.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "xterm_keys.h"

#include "console.h"

#define ESC 033u

enum
{
    ST_PLAIN = 0,
    ST_ESC,
    ST_CSI,
    ST_SS3
};

/* The last byte of ESC [ or ESC O: the key, 0 none. */
static uint16_t final_key(const SxXterm *x, uint8_t b)
{
    switch (b)
    {
    case 'A':
        return SX_KEY_UP;
    case 'B':
        return SX_KEY_DOWN;
    case 'C':
        return SX_KEY_RIGHT;
    case 'D':
        return SX_KEY_LEFT;
    case 'H':
        return SX_KEY_HOME;
    case 'F':
        return SX_KEY_END;
    case '~':
        return (x->number == 1 || x->number == 7)   ? SX_KEY_HOME
               : (x->number == 4 || x->number == 8) ? SX_KEY_END
               : (x->number == 3)                   ? SX_KEY_DELETE
                                                    : 0;
    default:
        return 0;
    }
}

static int plain(SxXterm *x, uint8_t b, uint16_t *out)
{
    const bool after_cr = x->last_cr;
    x->last_cr = (b == 015u);
    if (b == ESC)
    {
        x->state = ST_ESC;
        return 0;
    }
    if (b == 012u && x->lf_is_return)
    {
        out[0] = 015u;
        return after_cr ? 0 : 1;
    }
    if (b == 0u || b > 0177u)
    {
        return 0; /* a 7-bit terminal: only ASCII characters go through */
    }
    out[0] = (b == 0177u) ? 010u : b;
    return 1;
}

int sx_xterm_byte(SxXterm *x, uint8_t byte, uint16_t *out)
{
    switch (x->state)
    {
    case ST_ESC:
        if (byte == '[' || byte == 'O')
        {
            x->state = (byte == '[') ? ST_CSI : ST_SS3;
            x->number = 0;
            x->second = false;
            return 0;
        }
        x->state = ST_PLAIN;
        out[0] = ESC;
        return 1 + plain(x, byte, out + 1);
    case ST_CSI:
        if (byte >= '0' && byte <= '9')
        {
            if (!x->second && x->number < 1000u)
            {
                x->number = x->number * 10u + (unsigned)(byte - '0');
            }
            return 0;
        }
        if (byte == ';')
        {
            x->second = true;
            return 0;
        }
        if (byte >= 0x40u && byte <= 0x7Eu)
        {
            x->state = ST_PLAIN;
            out[0] = final_key(x, byte);
            return (out[0] != 0) ? 1 : 0;
        }
        if (byte >= 0x20u && byte < 0x40u)
        {
            return 0; /* other parameter bytes */
        }
        x->state = ST_PLAIN; /* not a sequence after all: it is dropped, the byte is not */
        return plain(x, byte, out);
    case ST_SS3:
        x->state = ST_PLAIN;
        out[0] = final_key(x, byte);
        return (out[0] != 0) ? 1 : 0;
    default:
        return plain(x, byte, out);
    }
}

bool sx_xterm_idle(SxXterm *x)
{
    const bool esc = (x->state == ST_ESC);
    x->state = ST_PLAIN; /* a sequence broken off is dropped */
    return esc;
}
