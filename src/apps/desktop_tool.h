/*
 * desktop_tool.h - the "Desktop settings" window (PLAN J5): any user sets the colours of the own
 * desktop, the backdrop and the task bar, kept in the user's DESKTOP:SXCF
 * (session/desktop_setting.h) and used by the desktop at once and at every later log-in.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The window: a field for each colour (#RRGGBB, empty for the built-in colour), the buttons Save
 * and Built-in colours, and a note with the answer. Works on the user's own file only, in a plain
 * session of that user (sx_session_create_plain), as the Keyboard window does (keys_tool.h).
 *
 * Threads: the program's own thread for its window; the file on the kernel thread.
 */
#ifndef DESKTOP_TOOL_H
#define DESKTOP_TOOL_H

#include <stddef.h>

#include "desktop_setting.h"
#include "native_programs.h"
#include "run.h"

/** What the program gets from the app (the host given to sx_native_add). */
typedef struct
{
    SxRunner *runner;
    /* The user's file was saved: the desktop reads it again. Called on the program's thread;
     * may be NULL. */
    void (*changed)(void *ctx, const char *user);
    void *ctx;
} SxDesktopHost;

/**
 * @brief The two fields' texts into a setting: "#RRGGBB" sets the line, an empty text (blanks
 *        only) takes the line out, so the built-in colour counts.
 * @param u        The setting; changed only when 0 is returned.
 * @param backdrop The backdrop field's text.
 * @param taskbar  The task bar field's text.
 * @param keys     The @ prompt keys field's text: "sintran" or "pc" (any case) sets the keys
 *                 line, empty takes it out (the system's setting counts).
 * @param why      Gets the reason when refused.
 * @param whyn     Room in why.
 * @return 0, or -1 when a text is no colour, the keys text is another word, or an argument is
 *         NULL.
 */
int sx_desktop_tool_take(SxDesktopUser *u, const char *backdrop, const char *taskbar,
                         const char *keys, char *why, size_t whyn);

/** @brief The text the keys field shows: "sintran", "pc", or "" for the system's setting. */
const char *sx_desktop_tool_keys_field(SxDesktopKeys keys);

/**
 * @brief The text a field shows for a line: "#RRGGBB" when set, else "".
 * @param set    The line is in the file.
 * @param colour 0xRRGGBB.
 * @param out    Gets the text.
 * @param n      Room in out (8 or more).
 */
void sx_desktop_tool_field(bool set, uint32_t colour, char *out, size_t n);

/** @brief "Desktop settings" as a row of the native subsystem; its host is an SxDesktopHost. */
const SxNativeProgram *sx_desktop_tool_program(void);

#endif /* DESKTOP_TOOL_H */
