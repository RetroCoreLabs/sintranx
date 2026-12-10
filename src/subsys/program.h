/*
 * program.h - starting, stopping and ending a program, the same for every subsystem.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * sx_program_start is the one way in, sx_program_stop the one way out, and nobody who uses them
 * asks which kind a program is. A program has a record (proc.h) from the moment it is asked for,
 * also while it waits for its machine, and a thread of its own that takes a place on the machine,
 * runs, and gives the place back.
 *
 * Who ends the record: the starter, with sx_program_wait, when it said it waits; else
 * sx_programs_reap, called from time to time by the desktop.
 *
 * Locks: the registry's lock is taken before the locks of the process table, the window call,
 * the task list and a console, never after one of them.
 */
#ifndef SX_PROGRAM_H
#define SX_PROGRAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "subsys.h"

/* Where a program is started from. The functions may be NULL; host goes to each of them. say,
 * wake and reads are called with the registry's lock held: they may not call this file. */
typedef struct
{
    struct MonSession *mon;                    /* NULL: none */
    const char *user;                          /* the user it runs as */
    uint32_t session;                          /* its log-in session, for its record */
    unsigned terminal;                         /* its terminal's number; 0: none */
    bool waits;                                /* the starter calls sx_program_wait */
    void (*say)(void *host, const char *text); /* a line for its terminal */
    void (*wake)(void *host);                  /* end a wait for a key */
    bool (*reads)(void *host);                 /* is it waiting for a key? */
    void (*known)(void *host, SxProgram *p);   /* before it runs; NULL p: it has ended */
    void *host;
    /* A reentrant subsystem started from @ (ndmonlib MON_COMMAND_START_REENTRANT): path is its
     * name, the ND-100 subsystem runs it from segment reentrant_segment at reentrant_start. */
    bool reentrant;
    unsigned reentrant_segment;
    uint16_t reentrant_start;
    /* LOAD-BINARY or GOTO-USER (ndmonlib MON_COMMAND_BINARY): path names the command, the ND-100
     * subsystem starts the terminal's kept memory at binary_start without loading (nd100.h). */
    bool binary;
    uint16_t binary_start;
} SxProgramWhere;

/**
 * @brief Give the registry the process table the records are made in. Before any program.
 * @param ss The registry; NULL does nothing.
 * @param t The table; it must outlive every program.
 */
void sx_subsystems_set_procs(SxSubsystems *ss, SxProcTable *t);

/**
 * @brief Start a program: its record, then its thread.
 * @param ss The registry.
 * @param where Where it is started from; its host must outlive the program.
 * @param path The program file, or a native program's name.
 * @param args The rest of the command line.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return The program's number, 0 when refused.
 */
uint32_t sx_program_start(SxSubsystems *ss, const SxProgramWhere *where, const char *path,
                          const char *args, char *why, size_t whyn);

/**
 * @brief Wait until a program ends and end its record. Only for its starter, once.
 * @param ss The registry.
 * @param number The program.
 * @param msg Gets the text for the user; "" when it ended by itself.
 * @param msgn Room in msg.
 * @return How it ended; SX_END_NOT_LOADED when there is no such program.
 */
SxProgramEnd sx_program_wait(SxSubsystems *ss, uint32_t number, char *msg, size_t msgn);

/**
 * @brief Ask a program to end, whatever it waits for. Any thread; does not wait.
 * @param ss The registry.
 * @param number The program.
 * @return 0; -1 when there is no such program.
 */
int sx_program_stop(SxSubsystems *ss, uint32_t number);

/** @brief True from the start of a program until its thread is finished. */
bool sx_program_running(SxSubsystems *ss, uint32_t number);

/** @brief Has the program been asked to end, and not ended yet? */
bool sx_program_stopping(SxSubsystems *ss, uint32_t number);

/**
 * @brief End a program that the desktop drives (SxProgram.on_desktop): its window is closed.
 *        Where it was started from.
 * @return 0; -1 when there is no such program or it has a thread.
 */
int sx_program_closed(SxSubsystems *ss, uint32_t number);

/**
 * @brief A program and its subsystem, for the subsystem's own code. Valid until it is ended.
 * @param sub Gets the subsystem; may be NULL.
 * @return The program, or NULL.
 */
const SxProgram *sx_program_look(SxSubsystems *ss, uint32_t number, const SxSubsystem **sub);

/**
 * @brief What a program is doing: "waiting for an ND-500 machine", "reading the keyboard",
 *        "waiting for a window event", "starting", "stopping", "running".
 * @param ss The registry.
 * @param number The program.
 * @param out Gets the text; "" when there is no such program.
 * @param size Room in out.
 */
void sx_program_doing(SxSubsystems *ss, uint32_t number, char *out, size_t size);

/**
 * @brief End the records of programs that have finished and that nobody waits for. Programs the
 *        desktop drives are not touched.
 * @param ss The registry.
 * @param all Stop the running ones too, and wait for them.
 */
void sx_programs_reap(SxSubsystems *ss, bool all);

/** @brief SxSubsystem.stop of a machine whose programs wait in the window call. */
void sx_program_wake_window(SxProgram *p);

#endif /* SX_PROGRAM_H */
