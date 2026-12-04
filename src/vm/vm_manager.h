/*
 * vm_manager.h - what the VM manager does: list, show, create, edit, delete, start, stop. The
 * VM manager window (apps/vm_tool.h) and the MCP tools vm_* (mcp/mcp.c, through the program's
 * host call) both call sx_vm_act, so the two can never do different things.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Only SYSTEM may use it, as the Users and Services tools (src/docs/plan-virtual-machines.md,
 * "What is built"). The definitions are the files of vm_file.h.
 *
 * Start and stop: the VM engine is not built. Both check the machine exists, then refuse with
 * SX_VM_NO_ENGINE and change nothing. Every machine is listed as "off", which is what it is: no
 * machine can run yet. There is no simulated running state.
 *
 * Threads: any thread; host file work only, no ndmonlib.
 */
#ifndef SX_VM_MANAGER_H
#define SX_VM_MANAGER_H

#include <stddef.h>

#define SX_VM_ADMIN     "SYSTEM"
#define SX_VM_NO_ENGINE "VM engine not built yet (plan-virtual-machines.md)"
#define SX_VM_ROW_MAX   96 /* one row of sx_vm_rows */

/**
 * @brief Carry out one action of the VM manager.
 * @param root The SINTRAN root.
 * @param user Who acts; anyone but SYSTEM is refused.
 * @param action "list": the machines, one a line (see sx_vm_rows);
 *               "show": NAME's file text;
 *               "create": text is a whole file; refused when its NAME is there already;
 *               "edit": NAME's file replaced by text; a different NAME in text renames it
 *                       (refused when that name is taken);
 *               "delete": NAME's file goes (its disk images stay);
 *               "start", "stop": refused, SX_VM_NO_ENGINE.
 * @param name The machine, for show, edit, delete, start, stop.
 * @param text The file text, for create and edit.
 * @param out Gets the answer, or why it was refused, in plain words.
 * @param outn Room in out.
 * @return 0 done, -1 refused.
 */
int sx_vm_act(const char *root, const char *user, const char *action, const char *name,
              const char *text, char *out, size_t outn);

/**
 * @brief The list's rows: "NAME  KIND  off" with the CPU number and memory when set; a file
 *        that is refused shows "refused: why".
 * @return How many rows.
 */
size_t sx_vm_rows(const char *root, char rows[][SX_VM_ROW_MAX], size_t max);

#endif /* SX_VM_MANAGER_H */
