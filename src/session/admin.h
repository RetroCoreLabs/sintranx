/*
 * admin.h - the group ADMIN: the users who may do sintranx's own system actions.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-sessions.md section 9. The SINTRAN file (SYSTEM)GROUPS:SXGR has one line,
 * ADMIN=SYSTEM,NAME; without it ADMIN is SYSTEM alone, and SYSTEM is always in it. A file with
 * another line or an unknown user, or that another user than SYSTEM may change, is refused as a
 * whole, named in the log, and ADMIN is SYSTEM alone. The group gives no file access, and no
 * SINTRAN program sees it.
 */
#ifndef SX_ADMIN_H
#define SX_ADMIN_H

#include <stdbool.h>

#include "run.h"

#define SX_ADMIN_FILE_MAX 2048 /* a longer file is refused */

/**
 * @brief Is the user in the group ADMIN? The file is read on the kernel thread each time, so this
 *        waits for it: not on the desktop's thread.
 * @param r The runner; NULL: false.
 * @param user The user, any case; NULL or empty: false.
 */
bool sx_admin(SxRunner *r, const char *user);

#endif /* SX_ADMIN_H */
