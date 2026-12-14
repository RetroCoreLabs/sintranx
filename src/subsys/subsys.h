/*
 * subsys.h - a subsystem: one kind of program sintranx runs (ND-100, ND-500, native), behind
 * one table of functions, and the registry that keeps them.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-sessions.md, "The three subsystems". Each subsystem is a library of its own in
 * a folder of its own; only that folder includes its emulator's headers. Nothing outside asks
 * which kind a program is: the registry finds the subsystem that runs a file.
 */
#ifndef SX_SUBSYS_H
#define SX_SUBSYS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kernel.h"
#include "proc.h"
#include "wincall.h"

struct MonSession;

#define SX_SUBSYSTEMS_MAX 8
#define SX_PLACES_MAX     16

/* How a run ended. */
typedef enum
{
    SX_END_ENDED = 0,  /* the program's own end */
    SX_END_ABORTED,    /* its stop flag, or ESCAPE */
    SX_END_MON_STOP,   /* a monitor call stopped it by name */
    SX_END_FAULT,      /* the CPU stopped it */
    SX_END_USER_BREAK, /* ESCAPE while it waited in a MON call; msg holds SINTRAN's USER BREAK text */
    SX_END_NOT_LOADED, /* not loaded: no such file, not a program, no room */
    SX_END_UNKNOWN     /* an end this list does not have; the text says which */
} SxProgramEnd;

/* How well a subsystem knows a file: the best claim gets it. */
typedef enum
{
    SX_CLAIM_NO = 0,
    SX_CLAIM_OTHER, /* takes a file no other subsystem knows */
    SX_CLAIM_TYPE   /* knows the file's type */
} SxClaim;

/* One program, as its subsystem sees it (program.h makes it and ends it). */
typedef struct
{
    SxKernel *kernel;
    SxProcTable *procs;     /* where its record is */
    uint32_t number;        /* its number in there */
    struct MonSession *mon; /* its terminal session in ndmonlib; its console is the terminal */
    char path[1024];        /* the program file, a native program's name, or a reentrant
                             * subsystem's name (reentrant) */
    bool reentrant;         /* a reentrant subsystem (SxProgramWhere.reentrant): no file */
    unsigned reentrant_segment; /* its segment */
    uint16_t reentrant_start;   /* its start address (P) */
    bool binary;                /* LOAD-BINARY or GOTO-USER (SxProgramWhere.binary): no file */
    uint16_t binary_start;      /* its start address (P) */
    char args[1024];       /* the rest of the command line */
    char user[SX_PROC_USER_MAX + 1]; /* the user it runs as */
    uint32_t session;       /* its log-in session (session.h); 0: none */
    volatile int stop;      /* not 0: the program is to end. Any thread sets it: atomic access */
    unsigned place;         /* its place among those running: 0 .. places-1 */
    void (*room)(void *ctx, const volatile int *stop); /* NULL, or called on its thread before each
                                                        * monitor call: its terminal's line may be
                                                        * behind (run.h sx_session_set_line) */
    void *room_ctx;

    /* Set by the start, may be changed by the subsystem's prepare; then as they are. */
    char name[SX_PROC_NAME_MAX + 1]; /* for its record */
    char what[SX_TASK_WHAT_MAX + 1]; /* for its task line, while it runs */
    size_t memory_size;              /* bytes of call memory (proc.h); 0: none */
    bool on_desktop;                 /* it has no thread: the desktop drives and ends it */
    void *instance;                  /* the subsystem's own */
} SxProgram;

/* A subsystem. state is what bring_up returned. */
typedef struct
{
    const char *name;   /* "ND-100" */
    const char *engine; /* what it runs on, "nd100x"; NULL: no machine */
    SxMachine machine;
    unsigned places; /* programs that run at the same time, at most SX_PLACES_MAX, whether
                      * their machines are made by bring_up or by each run; 0: no limit */

    /** @brief How well it knows the file. */
    SxClaim (*claims)(void *state, const char *path);

    /** @brief Start what its programs share. Returns its state, or NULL (why says why). */
    void *(*bring_up)(SxKernel *k, char *why, size_t whyn);

    /** @brief Stop that and free the state. No program may be running. */
    void (*take_down)(void *state);

    /**
     * @brief Make a program ready before its record and its thread are made. NULL function:
     *        nothing to do.
     * @return 0; -1 refused (why says why), and release is not called.
     */
    int (*prepare)(void *state, SxProgram *p, char *why, size_t whyn);

    /**
     * @brief Run a program on its own thread until it ends.
     * @param msg Gets the text for the user when it did not end by itself.
     */
    SxProgramEnd (*run)(void *state, SxProgram *p, char *msg, size_t msgn);

    /**
     * @brief End a program's wait, if it is in one that its stop flag does not end. The flag is
     *        set already and its terminal woken. Any thread; does not wait.
     */
    void (*stop)(SxProgram *p);

    /**
     * @brief Called on the program's thread, in place of run, when the program was stopped before
     *        it had its place (a stop that came before its thread got that far, or while it waited
     *        for a free place). What run would have done at its end is done here: a subsystem
     *        whose end work (a record put back, a waiter woken) lives in run must not leave it
     *        undone. NULL: nothing (BUGS S101: RT's ABORT waited for an end that never came).
     */
    void (*not_run)(void *state, SxProgram *p);

    /** @brief Free what prepare made. The thread is finished, the record ended. NULL: nothing. */
    void (*release)(SxProgram *p);

    /**
     * @brief Access to the memory of a program of this subsystem that makes the window call
     *        (MON 175B). call is the monitor call as ndmonlib gives it to the subsystem's
     *        machine. NULL function: its programs reach the window call by themselves.
     */
    SxWinMemory (*window_memory)(void *call);
} SxSubsystem;

/* Opaque: only subsys.c sees the fields. */
typedef struct SxSubsystems SxSubsystems;

/** @brief A registry without subsystems. k is given to each bring_up. NULL: out of memory. */
SxSubsystems *sx_subsystems_create(SxKernel *k);

/** @brief Take every subsystem down, the last one added first, and free the registry. */
void sx_subsystems_destroy(SxSubsystems *ss);

/**
 * @brief Bring a subsystem up and add it.
 * @param ss The registry.
 * @param sub The subsystem's table; it must outlive the registry.
 * @param why Gets the reason when it failed.
 * @param whyn Room in why.
 * @return 0; -1 when it did not come up, the registry is full or an argument is bad.
 */
int sx_subsystems_add(SxSubsystems *ss, const SxSubsystem *sub, char *why, size_t whyn);

/**
 * @brief The subsystem that runs a file: the best claim, the first added of equal ones.
 * @param ss The registry.
 * @param path The file.
 * @param state Gets the subsystem's state; may be NULL.
 * @return The subsystem, or NULL when none claims the file.
 */
const SxSubsystem *sx_subsystems_for(const SxSubsystems *ss, const char *path, void **state);

/** @brief The state of a subsystem of the registry; NULL when it is not in it. */
void *sx_subsystems_state(const SxSubsystems *ss, const SxSubsystem *sub);

/** @brief The subsystem at an index, in the order added; NULL after the last. */
const SxSubsystem *sx_subsystems_at(const SxSubsystems *ss, size_t index);

/** @brief Does a subsystem know the file's type (SX_CLAIM_TYPE)? */
bool sx_subsystems_know(const SxSubsystems *ss, const char *path);

#endif /* SX_SUBSYS_H */
