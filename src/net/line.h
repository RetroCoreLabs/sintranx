/*
 * line.h - a terminal that is not a window: a console, a SINTRAN session and a shell whose text
 * goes to a program at the other end of a network line.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The network side (net/ssh.c) is one thread a line: it puts bytes in and takes text out and
 * never waits here. Text waits in a buffer until it is taken. While SX_LINE_HIGH bytes or more have
 * not been taken a program waits before its next monitor call (on its own thread, never the
 * kernel thread) and the shell before its next command; keys are taken in, as ESCAPE must come
 * through. Text that does not fit in SX_LINE_BUFFER even so hangs the
 * line up: the kernel thread writes the text and may not wait for a slow reader.
 */
#ifndef SX_LINE_H
#define SX_LINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "run.h"
#include "session.h"
#include "tasks.h"

#define SX_LINE_HIGH   (64u * 1024u)
#define SX_LINE_BUFFER (1024u * 1024u)

/* Opaque: only line.c sees the fields. */
typedef struct SxLine SxLine;

/* What a line is made of. */
typedef struct
{
    SxRunner *runner;
    SxTasks *tasks;   /* NULL: no task line */
    const char *user; /* logged in already */
    uint32_t login;   /* the log-in session it belongs to */
    const char *from; /* for the task line: the address */
    const char *term; /* the client's terminal type ("xterm-256color"); NULL: no terminal */
    void (*wake)(void *ctx); /* text to take, or the shell ended; any thread, may not wait or
                              * call this file */
    void *ctx;
} SxLineStart;

/**
 * @brief Make the terminal and start its shell.
 * @param start What it is made of; copied.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return The line, or NULL.
 */
SxLine *sx_line_open(const SxLineStart *start, char *why, size_t whyn);

/**
 * @brief Bytes the client sent.
 * @return How many were taken; the rest is to be given again later (n when all were).
 */
size_t sx_line_put(SxLine *l, const uint8_t *bytes, size_t n);

/** @brief Nothing came for SX_XTERM_ESC_MS: an ESC that waited is the ESCAPE key. */
void sx_line_idle(SxLine *l);

/** @brief The client sends nothing more: the shell ends when it has read what was typed. */
void sx_line_eof(SxLine *l);

/** @brief Text for the client, at most max bytes. Returns how many. */
size_t sx_line_take(SxLine *l, char *out, size_t max);

/** @brief How many bytes of text have not been taken. */
size_t sx_line_waiting(SxLine *l);

/** @brief True when the shell has ended, or the buffer ran over. Text may still be there. */
bool sx_line_finished(SxLine *l);

/** @brief True when the buffer ran over: the client does not read. */
bool sx_line_overrun(SxLine *l);

/**
 * @brief The line is gone: what was typed and not read is dropped, the program running ends at its
 *        next slice, the shell ends, the session's resources are given back (mon_session_end).
 *        Waits for all that. NULL does nothing.
 */
void sx_line_close(SxLine *l);

/** @brief SINTRAN III's terminal type for a client's: 6 (VT100) for the xterm family, VT100 and
 *         those that behave as one; 0 (not set: programs ask) for others and for none. */
int sx_line_terminal_type(const char *term);

#endif /* SX_LINE_H */
