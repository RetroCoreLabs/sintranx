/*
 * system_file.h - reading a file of user SYSTEM that says what sintranx itself does.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Such a file counts only when no other user may write, append to or delete it. Kernel thread only.
 */
#ifndef SX_SYSTEM_FILE_H
#define SX_SYSTEM_FILE_H

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Read a file of SYSTEM.
 * @param name Its name, "(SYSTEM)SSH".
 * @param type Its type, "SXCF".
 * @param max A longer file is refused.
 * @param text Gets the bytes when the answer is 1; the caller frees them (free).
 * @param n Gets how many.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 1 read; 0 there is no such file; -1 refused.
 */
int sx_system_file_load(const char *name, const char *type, size_t max, uint8_t **text, size_t *n,
                        char *why, size_t whyn);

/**
 * @brief Read a file of a user, as sx_system_file_load: it counts only when no user but its owner
 *        and SYSTEM may write, append to or delete it.
 * @param owner The user the file belongs to, "GUEST".
 * @param name Its name, "(GUEST)KEYBOARD".
 * @param type Its type, "SXCF".
 * @param max A longer file is refused.
 * @param text Gets the bytes when the answer is 1; the caller frees them (free).
 * @param n Gets how many.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 1 read; 0 there is no such file; -1 refused.
 */
int sx_user_file_load(const char *owner, const char *name, const char *type, size_t max,
                      uint8_t **text, size_t *n, char *why, size_t whyn);

#endif /* SX_SYSTEM_FILE_H */
