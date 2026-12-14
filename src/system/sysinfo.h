/*
 * sysinfo.h - the text of the About window and the MCP tool system_info: what this sintranx is
 * (build_info.h), the MD5 of its program file, and how things stand now.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The program gives a filler (sx_sysinfo_set_live) that fills SxSysinfoLive; it is called on the
 * thread that asks (the About window's or the MCP server's), never on the UI thread's behalf, so
 * it reads only what is safe there (the kernel thread through sx_kernel_call, counters).
 */
#ifndef SYSINFO_H
#define SYSINFO_H

#include <stddef.h>
#include <stdint.h>

#include "tasks.h"

#define SX_SYSINFO_TEXT_MAX 8192 /* the whole text; a submodule line is about 120 bytes */

/** How things stand now, filled by the program. */
typedef struct
{
    char root[512];        /* the SINTRAN root folder */
    unsigned xmsg_number;  /* the XMSG system number; 0 not given */
    char xmsg_name[32];    /* the XMSG system name; "" none */
    size_t terminals;      /* terminals of ndmonlib's list */
    size_t logged_in;      /* sessions logged in */
    size_t windows;        /* windows on the desktop */
    size_t tasks[SX_TASK_GROUPS]; /* the task list's entries, by group */
    int filled;            /* the filler ran */
} SxSysinfoLive;

/**
 * @brief The program's filler for SxSysinfoLive.
 * @param fill NULL takes it away; the live part then says it is not known.
 */
void sx_sysinfo_set_live(void (*fill)(void *ctx, SxSysinfoLive *live), void *ctx);

/**
 * @brief Work out the MD5 of the running program's file (sx_md5.h). sx_sysinfo_text calls it
 *        once, the first time the text is asked for; the text shows it from then on.
 */
void sx_sysinfo_program_md5(void);

/** @brief "sintranx <version>, built <time>": the task bar's text. */
void sx_sysinfo_short(char *out, size_t n);

/**
 * @brief The whole text: lines of "Label: value", sections sintranx, Submodules, Program, Now.
 * @return The length written.
 */
size_t sx_sysinfo_text(char *out, size_t n);

#endif /* SYSINFO_H */
