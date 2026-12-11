/*
 * mcp_steps.h - MCP tools made of a person's steps on the desktop's windows (BUGS S42, PLAN O2).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Each tool here does what a person at the desktop does: it opens the tool through the start
 * menu when its window is not shown, reads the window (window_read), clicks fields, list rows,
 * menu items and buttons at the places the read gives, types into fields, and reads what the
 * window says afterwards. Nothing is done behind the window's back: every step is a
 * SxMcpHost.window_act or menu_open call, the same events the mouse and keyboard give.
 */
#ifndef SX_MCP_STEPS_H
#define SX_MCP_STEPS_H

#include <stdbool.h>
#include <stddef.h>

#include "cJSON.h"
#include "mcp.h"

/**
 * @brief Whether a tool name is one of the step tools.
 * @param name The tool name.
 * @return true for password_change, files_select, files_open, editor_open, editor_save,
 *         user_add, user_remove, user_set, keys_set, clipboard_get, clipboard_paste.
 */
bool sx_mcp_is_step_tool(const char *name);

/**
 * @brief Carry out a step tool. Runs on an MCP connection's thread; every step goes to the UI
 *        thread through host (window_act, menu_open, window_list).
 * @param host The program's desktop calls.
 * @param name The tool name (sx_mcp_is_step_tool).
 * @param args The tool's arguments (may be NULL).
 * @param out  Receives the answer, or why it was refused.
 * @param outn Size of out.
 * @return 0 done; -1 refused or failed (out says why).
 */
int sx_mcp_steps(const SxMcpHost *host, const char *name, const cJSON *args, char *out,
                 size_t outn);

#endif /* SX_MCP_STEPS_H */
