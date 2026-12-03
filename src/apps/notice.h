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

/* Why Shutdown is refused; the user's name goes in (session/admin.h). */
#define SX_NOTICE_NOT_ADMIN                                                                        \
    "Shutdown: %s is not in the group ADMIN. Only its users may shut sintranx down."

/** @brief The box as a row of the native subsystem; its parameters are the text. */
const SxNativeProgram *sx_notice_program(void);

/* What a question box was answered; its host (sx_native_add) is an SDL_AtomicInt that gets it. */
#define SX_QUESTION_OPEN   0    /* not yet */
#define SX_QUESTION_YES    1    /* the first button */
#define SX_QUESTION_CANCEL (-1) /* the second button, ESC or the close box */

/** @brief The log-out question: its parameters are the text, its buttons "Log out anyway" and
 *         "Cancel". A box that is stopped gives no answer. */
const SxNativeProgram *sx_logout_question_program(void);

/** @brief The shutdown question, as the log-out one; "Shut down" and "Cancel". */
const SxNativeProgram *sx_shutdown_question_program(void);

/** @brief The question before a service with users connected is stopped, as the log-out one;
 *         its parameters name them; "Stop" and "Cancel". */
const SxNativeProgram *sx_service_question_program(void);

#endif /* SX_NOTICE_H */
