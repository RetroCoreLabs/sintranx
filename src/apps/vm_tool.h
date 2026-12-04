/*
 * vm_tool.h - "Virtual machines", SYSTEM's VM manager window: a native program whose window is
 * made through MON 175B (window-call-design.md), as the Users tool's is (users_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner, 2026-12-04: build the VM manager window early, to try the window and the settings
 * before the VM engine exists (src/docs/plan-virtual-machines.md, "What is built").
 *
 * The window: the machines in a list (name, kind, state, CPU number, memory), a form with one
 * field for each field of the definition file (vm/vm_file.h; DISK, TERMINAL and HDLC entries
 * with ';' between), the buttons New (an empty form), Edit (the chosen machine into the form),
 * Save, Delete (asks first), Start and Stop, and a "Console and terminals" area that lists the
 * chosen machine's console, terminal lines, HDLC cables and ethernet switch. Every button goes
 * through sx_vm_act (vm/vm_manager.h), the call the MCP tools vm_* make. Start and Stop say
 * SX_VM_NO_ENGINE and change nothing; every machine shows "off".
 *
 * Threads: the program's own thread; host file work only, no kernel call.
 */
#ifndef VM_TOOL_H
#define VM_TOOL_H

#include <stddef.h>

#include "native_programs.h"
#include "vm_file.h"

#define SX_VM_LINE_ROW_MAX 96 /* one row of the console and terminals area */

/**
 * @brief The console and terminals area's rows for a machine: each TERMINAL (the first one
 *        marked as the console), each HDLC line with its cable, the ethernet switch.
 * @return How many rows.
 */
size_t sx_vm_line_rows(const SxVmDef *d, char rows[][SX_VM_LINE_ROW_MAX], size_t max);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Virtual machines";
 *        the host given to sx_native_add is the runner (SxRunner *), for the SINTRAN root.
 */
const SxNativeProgram *sx_vm_tool_program(void);

#endif /* VM_TOOL_H */
