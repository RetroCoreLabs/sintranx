/*
 * help_tool.h - the "SINTRAN help" window: search the commands as you type, read a command's
 * description, see whether sintranx carries it out.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * A native program on the window call (MON 175B, apps/wincalls.h), as Key list: the theme's
 * colours and font come with the elements. The window: a search field; under it the list of the
 * commands the search finds (name and mark, help/sx_help.h sx_help_row) and the chosen one's
 * description (sx_help_describe), read only; a line that counts what was found.
 *
 * Keys: typing in the field filters at once; Enter in the field gives the list the keyboard (the
 * first row chosen when none is); in the list Up, Down, Page Up, Page Down, Home and End move the
 * chosen row and its description shows at once; Enter (or a double click) on a row gives the
 * description the keyboard, where the arrows scroll it; Tab goes round the three. Esc in the list
 * or the description goes back to the field; in the field it empties the search, and closes the
 * window when the search is already empty. The search field takes Up and Down itself (the window
 * call's text field, win/textedit.c), so they move nothing there. Mouse: click a row, turn the
 * wheel over the list or the description.
 *
 * Opened from the start menu (SINTRAN help) and with Ctrl+Shift+H in a terminal window; the
 * program's arguments are the search it starts with.
 */
#ifndef HELP_TOOL_H
#define HELP_TOOL_H

#include "native_programs.h"

#define SX_HELP_TOOL_DESC_CHARS 36 /* characters across the description: with the list (39)
                                    * the window is as wide as a terminal window (80) */

/** @brief "SINTRAN help" as a row of the native subsystem; it needs no host (NULL). */
const SxNativeProgram *sx_help_tool_program(void);

#endif /* HELP_TOOL_H */
