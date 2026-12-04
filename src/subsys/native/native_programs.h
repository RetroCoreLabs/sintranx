/*
 * native_programs.h - the native subsystem: programs that run on the host CPU, as a table of
 * rows.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * A row is a program built into sintranx. Its owner gives the row (sx_native_add); this file
 * knows no program itself. It is started like any other program, with its name in place of a
 * file (program.h). It has no machine, so it never waits for one.
 *
 * A file of type .snx (a WebAssembly module, plan-native-apps.md step 6) is claimed and refused by
 * name: running one through libwasmvm is not built yet.
 */
#ifndef SX_NATIVE_PROGRAMS_H
#define SX_NATIVE_PROGRAMS_H

#include <stddef.h>
#include <stdint.h>

#include "program.h"

/* A program. create and destroy run on the thread that starts and the thread that ends it. */
typedef struct
{
    const char *name;   /* what it is started by; no '/' in it */
    const char *what;   /* the task list's text */
    size_t memory_size; /* bytes of call memory (proc.h); 0: none */
    unsigned most;      /* how many at the same time */
    bool system;        /* it changes the whole system: its windows wear the system band
                         * (sx_native_is_system), as the system's question boxes do */

    /**
     * @brief Make it. Its number and memory do not exist yet.
     * @param p Its args, and its name for the task list, which may be changed here.
     * @param host What sx_native_add was given.
     * @return The program, or NULL when it cannot be started.
     */
    void *(*create)(SxProgram *p, void *host);

    /** @brief Run until it ends, on its own thread. NULL: drawn and driven by the desktop, which
     *         ends it with sx_program_closed when its window is closed. */
    void (*run)(void *program, SxProgram *p);

    /** @brief Free it. Its thread is finished and its record ended. */
    void (*destroy)(void *program);
} SxNativeProgram;

/** @brief The subsystem's table. */
const SxSubsystem *sx_native_subsystem(void);

/**
 * @brief Add a program.
 * @param ss The registry; it has the native subsystem.
 * @param program The row; it must outlive the registry.
 * @param host Given to its create.
 * @return 0; -1 no native subsystem, no room, or a program of that name is there.
 */
int sx_native_add(SxSubsystems *ss, const SxNativeProgram *program, void *host);

/**
 * @brief What a running program's create gave: for the desktop, which draws some of them.
 * @return It; valid until the program is ended. NULL when there is no such native program.
 */
void *sx_native_instance(SxSubsystems *ss, uint32_t number);

/**
 * @brief Whether a running program is a native one whose row is marked system
 *        (SxNativeProgram.system): the desktop gives its windows the system band.
 * @param ss The registry.
 * @param number The program's number.
 * @return True for such a program; false for any other, and for no such program.
 */
bool sx_native_is_system(SxSubsystems *ss, uint32_t number);

#endif /* SX_NATIVE_PROGRAMS_H */
