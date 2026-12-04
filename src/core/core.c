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
#define _XOPEN_SOURCE 700 /* realpath */
#include "core.h"

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mon.h"
#include "mon_config.h"
#include "mon_session.h"
#include "mon_xmsg.h"

/* Read and written on the kernel thread only. */
static bool s_started;

/* The folder a root names, made absolute and with "." and ".." and links resolved. A folder that
 * does not exist yet is resolved through its parent, so a root about to be made is still
 * recognised. Returns 0, or -1 when neither resolves. */
static int root_real_path(const char *root, char *out, size_t n)
{
    char buf[PATH_MAX];
    if (realpath((root != NULL) ? root : ".", buf) != NULL)
    {
        return (snprintf(out, n, "%s", buf) < (int)n) ? 0 : -1;
    }
    if (root == NULL)
    {
        return -1;
    }
    char copy[PATH_MAX];
    if (snprintf(copy, sizeof copy, "%s", root) >= (int)sizeof copy)
    {
        return -1;
    }
    size_t len = strlen(copy);
    while (len > 1 && copy[len - 1] == '/')
    {
        copy[--len] = '\0';
    }
    char *slash = strrchr(copy, '/');
    const char *name = (slash != NULL) ? slash + 1 : copy;
    const char *parent = ".";
    if (slash == copy)
    {
        parent = "/";
    }
    else if (slash != NULL)
    {
        *slash = '\0';
        parent = copy;
    }
    if (realpath(parent, buf) == NULL)
    {
        return -1;
    }
    return (snprintf(out, n, "%s/%s", (strcmp(buf, "/") == 0) ? "" : buf, name) < (int)n) ? 0
                                                                                        : -1;
}

int sx_core_root_forbidden(const char *root, char *why, size_t why_size)
{
    const char *forbidden = getenv(SX_FORBIDDEN_ROOT_ENV);
    if (forbidden == NULL || forbidden[0] == '\0')
    {
        return 0;
    }
    char want[PATH_MAX];
    char have[PATH_MAX];
    if (root_real_path(forbidden, want, sizeof want) != 0)
    {
        return 0;
    }
    /* A root that cannot be resolved is compared as given. */
    if (root_real_path(root, have, sizeof have) != 0)
    {
        (void)snprintf(have, sizeof have, "%s", (root != NULL) ? root : ".");
    }
    if (strcmp(want, have) != 0)
    {
        return 0;
    }
    if (why != NULL && why_size > 0)
    {
        (void)snprintf(why, why_size,
                       "refused root %s: it is the make-run root and this is a test run "
                       "(%s, BUGS S31)",
                       have, SX_FORBIDDEN_ROOT_ENV);
    }
    return 1;
}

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
    /* XMSG runs from the start, as on the lane-2 pack, which starts it at boot: XFDUM there gives
     * X 1, one start (ndmonlib mon_xmsg.h, nd-lang probe MONXA). */
    mon_xmsg_system_start();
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
    char why[PATH_MAX + 128];
    if (sx_core_root_forbidden(root, why, sizeof why))
    {
        (void)fprintf(stderr, "sintranx: %s\n", why);
        return -1;
    }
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
