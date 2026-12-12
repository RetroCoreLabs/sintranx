/*
 * desktop_setting.h - a user's desktop colours: the SINTRAN file (USER)DESKTOP:SXCF.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * PLAN J5, the Desktop window. Kept as (USER)KEYBOARD:SXCF is (keyboard_setting.h): a file in the
 * user's own folder, lines of NAME = VALUE, blanks around the = allowed, an empty line passed
 * over, anything else refusing the file as a whole. The file counts only when no user but its
 * owner and SYSTEM may change it (sx_user_file_load); it is written private to its owner
 * (mon_file_create_private).
 *
 * The lines are the two colours the desktop draws (main.c draw_frame, draw_taskbar):
 *   backdrop = #RRGGBB   the desktop behind the windows (without the line: SX_DESKTOP_BACKDROP)
 *   taskbar = #RRGGBB    the strip along the bottom      (without the line: SX_DESKTOP_TASKBAR)
 *   keys = sintran | pc  who gets TAB and BACKSPACE at the user's @ prompt (shell.c): sintran is
 *                        SINTRAN III's meaning, pc is completion and delete-left; without the
 *                        line the system's SINTRANX/settings/LINE-EDITOR.json decides
 * The names are upper or lower case, the hex digits and the key words too.
 */
#ifndef SX_DESKTOP_SETTING_H
#define SX_DESKTOP_SETTING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kernel.h"
#include "run.h"

#define SX_DESKTOP_SETTING_MAX 512      /* a longer file is refused */
#define SX_DESKTOP_BACKDROP    0x143C5Au /* main.c's desktop colour: 20, 60, 90 */
#define SX_DESKTOP_TASKBAR     0x282830u /* main.c's taskbar colour: 40, 40, 48 */

/** The keys line of a user's desktop file. */
typedef enum
{
    SX_DESKTOP_KEYS_SYSTEM = 0, /* no line: the system's LINE-EDITOR.json decides */
    SX_DESKTOP_KEYS_SINTRAN,    /* keys = sintran */
    SX_DESKTOP_KEYS_PC          /* keys = pc */
} SxDesktopKeys;

/** A user's desktop file. */
typedef struct
{
    uint32_t backdrop;  /* 0xRRGGBB; SX_DESKTOP_BACKDROP when !has_backdrop */
    bool has_backdrop;  /* the file has a backdrop line */
    uint32_t taskbar;   /* 0xRRGGBB; SX_DESKTOP_TASKBAR when !has_taskbar */
    bool has_taskbar;   /* the file has a taskbar line */
    SxDesktopKeys keys; /* the keys line; SX_DESKTOP_KEYS_SYSTEM without one */
} SxDesktopUser;

/** @brief No lines: the built-in colours. NULL does nothing. */
void sx_desktop_user_defaults(SxDesktopUser *u);

/**
 * @brief "#RRGGBB" (upper or lower case hex, blanks around it allowed) as 0xRRGGBB.
 * @param text The text.
 * @param out  Gets the colour; unchanged when -1 is returned.
 * @return 0, or -1 for anything else.
 */
int sx_desktop_colour_take(const char *text, uint32_t *out);

/**
 * @brief Read the text of a user's file, all or nothing.
 * @param text Its bytes; a bit 7 (SINTRAN's parity) is left out.
 * @param n    How many.
 * @param out  Changed only when 0 is returned.
 * @param why  Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_desktop_user_text(const char *text, size_t n, SxDesktopUser *out, char *why, size_t whyn);

/**
 * @brief The text of a user's file: "backdrop = #RRGGBB" when set, then "taskbar = #RRGGBB"
 *        when set, then "keys = sintran" or "keys = pc" when set, lines ended with CR LF.
 * @param u   The setting.
 * @param out Gets the text, ended with NUL.
 * @param cap Room in out.
 * @return Its length (0: nothing to write); -1 when it does not fit or an argument is NULL.
 */
int sx_desktop_user_format(const SxDesktopUser *u, char *out, size_t cap);

/**
 * @brief Read (USER)DESKTOP:SXCF, on the kernel thread.
 * @param k    The kernel thread, the SINTRAN core started on it.
 * @param user The user.
 * @param out  Holds the defaults; changed only when the file is read.
 * @param why  Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0 read, or there is no such file; -1 refused.
 */
int sx_desktop_user_load(SxKernel *k, const char *user, SxDesktopUser *out, char *why,
                         size_t whyn);

/**
 * @brief Write (USER)DESKTOP:SXCF in a session of that user: the old file deleted, a new one
 *        made private to the user and written (as sx_keyboard_user_save). With nothing to
 *        write (no line set) the old file is only deleted.
 * @param r    The runner.
 * @param s    A session of the user (sx_session_create_plain).
 * @param user The user.
 * @param u    The setting.
 * @param why  Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_desktop_user_save(SxRunner *r, SxSession *s, const char *user, const SxDesktopUser *u,
                         char *why, size_t whyn);

#endif /* SX_DESKTOP_SETTING_H */
