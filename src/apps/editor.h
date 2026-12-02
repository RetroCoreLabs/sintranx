/*
 * editor.h - the text editor, a native program on MON 175B (src/docs/plan-editor.md).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * It runs on its own thread with a session of its own, as the runner's user, and reads and
 * writes files only through the native door (native/nativetext.h). Cut, copy, paste, undo,
 * national characters and the recovery copy are not built.
 */
#ifndef EDITOR_H
#define EDITOR_H

#include "native_programs.h"

#define SX_EDITOR_W 800
#define SX_EDITOR_H 480

/**
 * @brief The editor as a row of the native subsystem; started by its name, "Text editor", with a
 *        file to open as its parameters, or none for a new text. The host given to sx_native_add
 *        is the SxRunner; its current user is who the editor runs as. Stopped, it loses text
 *        that is not saved.
 */
const SxNativeProgram *sx_editor_program(void);

#endif /* EDITOR_H */
