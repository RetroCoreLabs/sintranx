/*
 * ssh_setting.h - the ssh server's setting: the SINTRAN file (SYSTEM)SSH:SXCF.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Lines of NAME=VALUE: ON=YES or ON=NO, PORT=n, ADDRESS=a. An empty line is passed over. Anything
 * else, and a file that another user than SYSTEM may write, is refused as a whole. Read once, at
 * the start.
 */
#ifndef SX_SSH_SETTING_H
#define SX_SSH_SETTING_H

#include <stddef.h>

#include "kernel.h"
#include "ssh.h"

#define SX_SSH_SETTING_MAX 2048 /* a longer file is refused */

/**
 * @brief Read the text of a setting file.
 * @param text Its bytes; a bit 7 (SINTRAN's parity) is left out.
 * @param n How many.
 * @param out Gets the options; unchanged when refused.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_ssh_setting_text(const char *text, size_t n, SxSshOptions *out, char *why, size_t whyn);

/**
 * @brief Read (SYSTEM)SSH:SXCF, on the kernel thread.
 * @param k The kernel thread, the SINTRAN core started on it.
 * @param out Holds the defaults; gets the options.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0 read, or there is no such file (out unchanged); -1 refused (out unchanged).
 */
int sx_ssh_setting(SxKernel *k, SxSshOptions *out, char *why, size_t whyn);

#endif /* SX_SSH_SETTING_H */
