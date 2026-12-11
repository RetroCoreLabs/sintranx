/*
 * control_icons.h - the Control Panel's icons: one 16 x 16 picture an area, drawn as text, made
 * into the 32 x 32 RGBA pixels of a picture element (window call 600 SET-PICTURE).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef CONTROL_ICONS_H
#define CONTROL_ICONS_H

#include <stddef.h>
#include <stdint.h>

#define SX_ICON_ART  16 /* the drawn picture's width and height */
#define SX_ICON_SIZE 32 /* the pixels' width and height: each drawn pixel 2 x 2 */
#define SX_ICON_BYTES (SX_ICON_SIZE * SX_ICON_SIZE * 4)

/**
 * @brief Area i's icon (the order of sx_control_panel_areas) as RGBA pixels.
 * @param area The area; one past the last gives nothing.
 * @param out SX_ICON_BYTES bytes.
 * @return 0, or -1 for an area with no icon.
 */
int sx_control_icon(size_t area, uint8_t out[SX_ICON_BYTES]);

#endif /* CONTROL_ICONS_H */
