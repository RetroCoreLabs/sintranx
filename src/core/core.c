/*
 * core.c - the one SINTRAN core of sintranx (see core.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "core.h"

#include <stdbool.h>

#include "mon.h"
#include "mon_config.h"
#include "mon_session.h"

/* Read and written on the kernel thread only. */
static bool s_started;

static int core_start_call(void *arg)
{
    if (s_started)
    {
        return -1;
    }
    mon_config_set_sintran_root((const char *)arg); /* NULL: ndmonlib's default */
    mon_init();
    /* Nobody sits at ndmonlib's console session: off the list, so terminal 1 (the first of the
     * system's list, BAK01 and SCRATCH01) is free for the first window (mon_session.h,
     * mon_session_remove). */
    mon_session_remove(NULL);
    s_started = true;
    return 0;
}

static int core_stop_call(void *arg)
{
    (void)arg;
    if (!s_started)
    {
        return -1;
    }
    mon_shutdown();
    s_started = false;
    return 0;
}

int sx_core_start(SxKernel *k, const char *root)
{
    int res = -1;
    if (sx_kernel_call(k, core_start_call, (void *)root, &res) != 0)
    {
        return -1;
    }
    return res;
}

int sx_core_stop(SxKernel *k)
{
    int res = -1;
    if (sx_kernel_call(k, core_stop_call, NULL, &res) != 0)
    {
        return -1;
    }
    return res;
}
