/*
 * control_icons.c - the Control Panel's icons (see control_icons.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "control_icons.h"

#include <string.h>

#include "control_panel.h"

/* The colours of the drawn pictures; '.' is no pixel (A 0: what is below shows). */
typedef struct
{
    char key;
    uint8_t r;
    uint8_t g;
    uint8_t b;
} Ink;

static const Ink INKS[] = {
    {'k', 40, 30, 24},   {'w', 255, 255, 255}, {'y', 230, 180, 40}, {'o', 200, 110, 40},
    {'b', 40, 90, 170},  {'l', 150, 190, 230}, {'g', 160, 160, 160}, {'d', 90, 90, 90},
    {'r', 190, 40, 30},  {'G', 60, 150, 60},
};

/* One picture an area, in the order of control_panel.c AREAS. */
static const char *const ART[SX_CONTROL_PANEL_AREAS][SX_ICON_ART] = {
    {/* Directories & images: a folder and a disc */
     "................", "................", ".kkkkk..........", ".kyyyyk.........",
     ".kyyyyykkkkkkkk.", ".kyyyyyyyyyyyyk.", ".kyyyyyyyyyyyyk.", ".kyyyyyyyyyyyyk.",
     ".kyyyyyyyyyyyyk.", ".kyyyyyyyyyyyyk.", ".kyyyyyyyyyyyyk.", ".kyyyyyyyyyyyyk.",
     ".kkkkkkkkkkkkkk.", "................", "................", "................"},
    {/* Network: two screens joined by a line */
     "................", ".kkkkk..........", ".kllllk.........", ".kllllk.........",
     ".kkkkkk.........", "...kk...........", "...kk...........", "...kkkkkkkkk....",
     "..........kk....", "..........kk....", ".........kkkkkk.", ".........kllllk.",
     ".........kllllk.", ".........kkkkkk.", "................", "................"},
    {/* Users: a person */
     "................", "......kkkk......", ".....koooook....", ".....koooook....",
     ".....koooook....", "......kkkk......", "................", "....kkkkkkkk....",
     "...kbbbbbbbbk...", "..kbbbbbbbbbbk..", "..kbbbbbbbbbbk..", "..kbbbbbbbbbbk..",
     "..kbbbbbbbbbbk..", "..kkkkkkkkkkkk..", "................", "................"},
    {/* Services: a cog wheel */
     "................", ".......kk.......", "...kk.kddk.kk...", "...kdkddddkdk...",
     "....kddddddk....", "..kkddkkkkddkk..", ".kdddk....kdddk.", "..kddk....kddk..",
     "..kddk....kddk..", ".kdddk....kdddk.", "..kkddkkkkddkk..", "....kddddddk....",
     "...kdkddddkdk...", "...kk.kddk.kk...", ".......kk.......", "................"},
    {/* Terminals: a screen with a prompt */
     "................", ".kkkkkkkkkkkkkk.", ".kkkkkkkkkkkkkk.", ".kkGkkkkkkkkkkk.",
     ".kkkGkkkkkkkkkk.", ".kkGkkGGGkkkkkk.", ".kkkkkkkkkkkkkk.", ".kkkkkkkkkkkkkk.",
     ".kkkkkkkkkkkkkk.", ".kkkkkkkkkkkkkk.", ".kkkkkkkkkkkkkk.", "......kkkk......",
     "....kkkkkkkk....", "................", "................", "................"},
    {/* Printers: a printer with a sheet */
     "................", "....kkkkkkkk....", "....kwwwwwwk....", "....kwkkkkwk....",
     "....kwwwwwwk....", ".kkkkkkkkkkkkkk.", ".kggggggggggggk.", ".kggggggggggGgk.",
     ".kggggggggggggk.", ".kkkkkkkkkkkkkk.", "...kwwwwwwwwk...", "...kwkkkkkkwk...",
     "...kwwwwwwwwk...", "...kkkkkkkkkk...", "................", "................"},
    {/* Desktop: a screen with a window on it */
     "................", ".kkkkkkkkkkkkkk.", ".kllllllllllllk.", ".kllkkkkkkkllllk",
     ".kllkbbbbbkllllk", ".kllkwwwwwkllllk", ".kllkwwwwwkllllk", ".kllkkkkkkkllllk",
     ".kllllllllllllk.", ".kddddddddddddk.", ".kkkkkkkkkkkkkk.", "......kkkk......",
     "....kkkkkkkk....", "................", "................", "................"},
    {/* Time & date: a clock */
     "................", ".....kkkkkk.....", "...kkwwwwwwkk...", "..kwwwwkwwwwwk..",
     "..kwwwwkwwwwwk..", ".kwwwwwkwwwwwwk.", ".kwwwwwkwwwwwwk.", ".kwwwwwkkkkkwwk.",
     ".kwwwwwwwwwwwwk.", ".kwwwwwwwwwwwwk.", "..kwwwwwwwwwwk..", "..kwwwwwwwwwwk..",
     "...kkwwwwwwkk...", ".....kkkkkk.....", "................", "................"},
    {/* Keyboard: keys in rows */
     "................", "................", "................", "................",
     ".kkkkkkkkkkkkkk.", ".kgwgwgwgwgwgwk.", ".kgggggggggggggk", ".kwgwgwgwgwgwgk.",
     ".kgggggggggggggk", ".kgwgwwwwwwgwgk.", ".kkkkkkkkkkkkkk.", "................",
     "................", "................", "................", "................"},
    {/* Sound: a loudspeaker and waves */
     "................", "................", "......kk....k...", ".....kdk.....k..",
     "....kddk..k..k..", ".kkkdddk...k..k.", ".kdddddk...k..k.", ".kdddddk...k..k.",
     ".kdddddk...k..k.", ".kkkdddk...k..k.", "....kddk..k..k..", ".....kdk.....k..",
     "......kk....k...", "................", "................", "................"},
};

int sx_control_icon(size_t area, uint8_t out[SX_ICON_BYTES])
{
    if (area >= SX_CONTROL_PANEL_AREAS)
    {
        return -1;
    }
    for (int y = 0; y < SX_ICON_ART; y++)
    {
        if (strlen(ART[area][y]) != SX_ICON_ART)
        {
            return -1; /* a drawn row of the wrong length: refused, not guessed */
        }
    }
    memset(out, 0, SX_ICON_BYTES);
    for (int y = 0; y < SX_ICON_SIZE; y++)
    {
        const char *row = ART[area][y / 2];
        for (int x = 0; x < SX_ICON_SIZE; x++)
        {
            const char key = row[x / 2];
            for (size_t i = 0; i < sizeof INKS / sizeof INKS[0]; i++)
            {
                if (INKS[i].key == key)
                {
                    uint8_t *p = &out[((y * SX_ICON_SIZE) + x) * 4];
                    p[0] = INKS[i].r;
                    p[1] = INKS[i].g;
                    p[2] = INKS[i].b;
                    p[3] = 255;
                }
            }
        }
    }
    return 0;
}
