/*
 * tek_gin.c - the crosshair (GIN) report (see tek_gin.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "tek_gin.h"

/* Ten bits per axis is all the encoding has room for. */
static int clamp10(int v)
{
    if (v < 0)
    {
        return 0;
    }
    return (v > 1023) ? 1023 : v;
}

int tek_gin_encode(uint8_t *dst, size_t cap, uint8_t lead, int x, int y)
{
    if (dst == NULL || cap < TEK_GIN_STANDARD_LEN)
    {
        return -1;
    }
    const int cx = clamp10(x);
    const int cy = clamp10(y);
    dst[0] = lead;
    dst[1] = (uint8_t)(0x20u | ((unsigned)(cy >> 5u) & 0x1Fu)); /* Hi Y */
    dst[2] = (uint8_t)(0x60u | ((unsigned)cy & 0x1Fu));         /* Lo Y */
    dst[3] = (uint8_t)(0x20u | ((unsigned)(cx >> 5u) & 0x1Fu)); /* Hi X */
    dst[4] = (uint8_t)(0x40u | ((unsigned)cx & 0x1Fu));         /* Lo X */
    return TEK_GIN_STANDARD_LEN;
}

int tek_gin_encode_nd(uint8_t *dst, size_t cap, uint8_t lead, int x, int y, uint8_t model1,
                      uint8_t model2)
{
    if (dst == NULL || cap < TEK_GIN_ND_LEN)
    {
        return -1;
    }
    (void)tek_gin_encode(dst, cap, lead, x, y);
    dst[5] = (uint8_t)(model1 & 0x7Fu);
    dst[6] = (uint8_t)(model2 & 0x7Fu);
    return TEK_GIN_ND_LEN;
}

bool tek_gin_decode(const uint8_t *report, size_t len, int *x, int *y)
{
    if (report == NULL || x == NULL || y == NULL || len < TEK_GIN_STANDARD_LEN)
    {
        return false;
    }
    /* The tags are the only thing that says which byte is which. */
    if ((report[1] & 0xE0u) != 0x20u || (report[2] & 0xE0u) != 0x60u ||
        (report[3] & 0xE0u) != 0x20u || (report[4] & 0xE0u) != 0x40u)
    {
        return false;
    }
    *y = (int)(((report[1] & 0x1Fu) << 5u) | (report[2] & 0x1Fu));
    *x = (int)(((report[3] & 0x1Fu) << 5u) | (report[4] & 0x1Fu));
    return true;
}
