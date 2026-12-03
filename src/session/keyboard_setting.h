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
 */
#ifndef SX_KEYBOARD_SETTING_H
#define SX_KEYBOARD_SETTING_H

#include <stddef.h>

#include "kernel.h"
#include "retroterm/rt_keys.h"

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

#endif /* SX_KEYBOARD_SETTING_H */
