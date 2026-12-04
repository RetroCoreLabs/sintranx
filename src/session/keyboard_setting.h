/*
 * keyboard_setting.h - the keyboard language of every terminal window: the SINTRAN file
 * (SYSTEM)KEYBOARD:SXCF.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * One system setting, used by every window (owner, 2026-12-03): Norwegian when there is no file.
 * The file has lines of NAME=VALUE: LANGUAGE=code, the code one of RetroTermWeb's
 * rt_keys_language_code (no dk sv de us fr sds fao en ch fi is), upper or lower case. An empty
 * line is passed over. Anything else, and a file that another user than SYSTEM may write, is
 * refused as a whole (session/system_file.h, as (SYSTEM)SSH:SXCF). Read once, at the start.
 *
 * Each user may have the same file in the own folder, (USER)KEYBOARD:SXCF (owner, 2026-12-04:
 * the ALT keys are kept per user beside LANGUAGE=). Its lines: LANGUAGE=code as above, which
 * for that user's windows takes the place of the system language, and the ALT keys in the text
 * form of RetroTermWeb's rt_keymap.h, "alt.H = G54" (a key number, a key name or "none"),
 * blanks around the = allowed. Only the slots that differ from the library's table are written
 * (rt_keymap_line). The file counts only when no user but its owner and SYSTEM may change it
 * (sx_user_file_load); it is written private to its owner (mon_file_create_private). The
 * system file is SYSTEM's own user file, so its reader takes ALT lines too.
 *
 * The plain keys (Home, End, Page Up, Page Down, Insert, Delete, F1 to F11, alone or with
 * SHIFT) are kept in the same text form, "key.Home = G54" (rt_keymap.h).
 *
 * The colours of the user's terminal windows: "colours = Amber" names one of the 12 sets of
 * RetroTermWeb's rt_colours.h, "colours = #RRGGBB #RRGGBB" gives own colours (text, then
 * background); the name is upper or lower case. Without the line the windows keep the look of
 * the terminal model (rt_render_look).
 */
#ifndef SX_KEYBOARD_SETTING_H
#define SX_KEYBOARD_SETTING_H

#include <stddef.h>

#include "kernel.h"
#include "retroterm/rt_colours.h"
#include "retroterm/rt_keymap.h"
#include "retroterm/rt_keys.h"
#include "run.h"

#define SX_KEYBOARD_SETTING_MAX 1024 /* a longer file is refused */
#define SX_KEYBOARD_DEFAULT     RT_LANG_NORWEGIAN

/**
 * @brief Read the text of the setting file.
 * @param text Its bytes; a bit 7 (SINTRAN's parity) is left out.
 * @param n    How many.
 * @param out  Gets the language; unchanged when refused or when the file names none.
 * @param why  Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_keyboard_setting_text(const char *text, size_t n, RtLanguage *out, char *why, size_t whyn);

/**
 * @brief Read (SYSTEM)KEYBOARD:SXCF, on the kernel thread.
 * @param k    The kernel thread, the SINTRAN core started on it.
 * @param out  Holds the default; gets the language.
 * @param why  Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0 read, or there is no such file (out unchanged); -1 refused (out unchanged).
 */
int sx_keyboard_setting(SxKernel *k, RtLanguage *out, char *why, size_t whyn);


/** A user's keyboard file. */
typedef struct
{
    RtLanguage language; /* when has_language */
    bool has_language;   /* the file names a language; else the system language counts */
    RtKeymap keys;       /* ALT and plain keys; RT_KEYMAP_DEFAULT where the library's key counts */
    RtColours colours;   /* when has_colours */
    bool has_colours;    /* the file names colours; else the model's look counts */
} SxKeyboardUser;

/**
 * @brief The look a terminal window of this user paints with: the colours of the file put on
 *        the model's look (rt_colours_apply); unchanged without a colours line or for NULL.
 * @param u    The setting.
 * @param look The model's look (rt_render_look); changed in place.
 */
void sx_keyboard_user_look(const SxKeyboardUser *u, RtLook *look);

/** @brief No language, every ALT key the library's. NULL does nothing. */
void sx_keyboard_user_defaults(SxKeyboardUser *u);

/**
 * @brief Read the text of a user's file, all or nothing.
 * @param text Its bytes; a bit 7 (SINTRAN's parity) is left out.
 * @param n    How many.
 * @param out  Changed only when 0 is returned.
 * @param why  Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_keyboard_user_text(const char *text, size_t n, SxKeyboardUser *out, char *why,
                          size_t whyn);

/**
 * @brief The text of a user's file: LANGUAGE=CODE when set, then "colours = ..." when set,
 *        then each key that differs from the library's, lines ended with CR LF.
 * @param u   The setting.
 * @param out Gets the text, ended with NUL.
 * @param cap Room in out.
 * @return Its length (0: nothing to write); -1 when it does not fit or an argument is NULL.
 */
int sx_keyboard_user_format(const SxKeyboardUser *u, char *out, size_t cap);

/**
 * @brief Read (USER)KEYBOARD:SXCF, on the kernel thread.
 * @param k    The kernel thread, the SINTRAN core started on it.
 * @param user The user.
 * @param out  Holds the defaults; changed only when the file is read.
 * @param why  Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0 read, or there is no such file; -1 refused.
 */
int sx_keyboard_user_load(SxKernel *k, const char *user, SxKeyboardUser *out, char *why,
                          size_t whyn);

/**
 * @brief Write (USER)KEYBOARD:SXCF in a session of that user: the old file deleted, a new one
 *        made private to the user and written (as the Services records, service_file.c). With
 *        nothing to write (no language, no changed key) the old file is only deleted.
 * @param r    The runner.
 * @param s    A session of the user (sx_session_create_plain).
 * @param user The user.
 * @param u    The setting.
 * @param why  Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_keyboard_user_save(SxRunner *r, SxSession *s, const char *user, const SxKeyboardUser *u,
                          char *why, size_t whyn);

#endif /* SX_KEYBOARD_SETTING_H */
