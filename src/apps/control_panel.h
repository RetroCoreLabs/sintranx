/*
 * control_panel.h - the Control Panel window: one button an area of the system (PLAN J1).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Ten areas: Directories & images, Network, Users, Services, Terminals, Printers, Desktop,
 * Time & date, Keyboard, Sound. Users, Services and Keyboard open the existing tools through
 * the start menu's own rows and rules (SYSTEM-only rows are refused for other users, the
 * refusal shown in the window); the other areas say plainly that they are not built yet.
 */
#ifndef CONTROL_PANEL_H
#define CONTROL_PANEL_H

#include <stddef.h>

#include "native_programs.h"

/** What the Control Panel needs from the desktop. */
typedef struct
{
    /**
     * @brief Open a start menu row by its label, with the start menu's rules.
     * @param ctx  SxControlPanelHost.ctx.
     * @param row  The row's label.
     * @param out  What happened, or why it was refused, one line.
     * @param outn Its size.
     * @return 0 opened; -1 refused (out says why).
     */
    int (*open_row)(void *ctx, const char *row, char *out, size_t outn);
    void *ctx;
} SxControlPanelHost;

/** One area: its button text, and the start menu row it opens (NULL: not built yet). */
typedef struct
{
    const char *label;
    const char *row;
} SxControlPanelArea;

#define SX_CONTROL_PANEL_AREAS 10

/** @brief The areas, in the window's order (SX_CONTROL_PANEL_AREAS of them). */
const SxControlPanelArea *sx_control_panel_areas(void);

/**
 * @brief What a press on an area does, as the window's note line says it.
 * @param host The desktop; may be NULL (then every built area is refused as not available).
 * @param area Index into sx_control_panel_areas.
 * @param out  The note text.
 * @param outn Its size.
 * @return 0 an existing tool was opened; -1 refused or not built yet.
 */
int sx_control_panel_press(const SxControlPanelHost *host, size_t area, char *out, size_t outn);

/** @brief "Control Panel" as a row of the native subsystem; host: an SxControlPanelHost. */
const SxNativeProgram *sx_control_panel_program(void);

#endif /* CONTROL_PANEL_H */
