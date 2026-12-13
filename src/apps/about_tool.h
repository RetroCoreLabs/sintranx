/*
 * about_tool.h - "About sintranx", the window with what this sintranx is and how things stand
 * (system/sysinfo.h): version, commit, build, the submodules' commits, the program file's MD5,
 * the host and the SINTRAN system now. A Copy button puts the whole text on the clipboard;
 * Refresh reads it again. A native program whose window is made through MON 175B, as the
 * Terminals tool's is (terminals_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef ABOUT_TOOL_H
#define ABOUT_TOOL_H

#include "native_programs.h"
#include "run.h"
#include "sysinfo.h"

/**
 * @brief The SINTRAN part of the About text, for the program's filler (sysinfo.h): the root, the
 *        XMSG system number and name, the terminals of ndmonlib's list and the sessions logged
 *        in, read on the kernel thread.
 * @return 0 filled; -1 when r is NULL or the kernel did not run the read.
 */
int sx_about_live(SxRunner *r, SxSysinfoLive *live);

/** @brief The tool as a row of the native subsystem, started by its name "About sintranx". */
const SxNativeProgram *sx_about_tool_program(void);

#endif /* ABOUT_TOOL_H */
