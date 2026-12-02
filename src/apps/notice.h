/*
 * notice.h - a box with a text and an OK button: a native program, so the desktop does not wait.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_NOTICE_H
#define SX_NOTICE_H

#include "native_programs.h"

/* Why the rows for the log-in session are refused (src/docs/plan-sessions.md). */
#define SX_NOTICE_LOCK                                                                         \
    "Lock: not in sintranx yet. Opening a locked desktop needs a password check, and there is " \
    "none."
#define SX_NOTICE_LOGOUT                                                                       \
    "Logout: not in sintranx yet. It needs to know which programs a log-in started, and there " \
    "is no log-in screen to go to."
#define SX_NOTICE_SHUTDOWN                                                                     \
    "Shutdown: not in sintranx yet. It is for users in the group ADMIN, and there are no "      \
    "groups."

/** @brief The box as a row of the native subsystem; its parameters are the text. */
const SxNativeProgram *sx_notice_program(void);

#endif /* SX_NOTICE_H */
