/*
 * console.h - one console window's text grid, cursor and typed-ahead keys.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Threads: two threads use one console. The UI thread (SDL) puts keys in with
 * sx_console_put_key and draws with sx_console_snapshot. The thread that runs SINTRAN for
 * this terminal writes with sx_console_write and takes keys with sx_console_read_key, which
 * waits for a key. One mutex inside the console guards every field; it is the only lock, so
 * there is no lock order to keep.
 *
 * Phase 1 is a plain text console. The TDV 2200 terminal (escape sequences, function keys)
 * is section 7 of the plan (nd-lang docs/plan-modern-sintran.md) and is not here.
 */
#ifndef SX_CONSOLE_H
#define SX_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SX_CONSOLE_COLS 80
#define SX_CONSOLE_ROWS 25 /* a TDV terminal: 80 x 25 */
#define SX_CONSOLE_KEYS 1024 /* keys typed ahead and not read yet */

/* Keys that are not a byte: the cursor and editing keys. Codes 0..255 are the byte a key
 * sends; these are above that. The shell uses them for its line editing. A running program
 * never sees them as such: how a TDV terminal sends them to a program comes with the TDV
 * terminal (nd-lang docs/plan-modern-sintran.md section 7). */
#define SX_KEY_UP     0x100u
#define SX_KEY_DOWN   0x101u
#define SX_KEY_LEFT   0x102u
#define SX_KEY_RIGHT  0x103u
#define SX_KEY_HOME   0x104u
#define SX_KEY_END    0x105u
#define SX_KEY_DELETE 0x106u

/* Opaque: only console.c sees the fields. */
typedef struct SxConsole SxConsole;

/**
 * @brief Make a console with a blank grid, the cursor top left and no keys waiting.
 * @return The console, or NULL when memory or the SDL mutex could not be had.
 */
SxConsole *sx_console_create(void);

/**
 * @brief Free a console. No other thread may use it any more.
 * @param c The console; NULL does nothing.
 */
void sx_console_destroy(SxConsole *c);

/**
 * @brief Put text on the grid at the cursor.
 *
 * CR (015) moves to column 0, LF (012) to the next line (the grid scrolls up at the bottom),
 * BS (010) one column left, BEL (007) is ignored. Other bytes below 040 and DEL are not
 * drawn. The parity bit (0200) is dropped, as a terminal on a 7-bit line does.
 *
 * @param c    The console.
 * @param text The bytes to write; need not end in a NUL.
 * @param len  How many bytes.
 * @return 0, or -1 when c is NULL or text is NULL with len above 0.
 */
int sx_console_write(SxConsole *c, const char *text, size_t len);

/**
 * @brief Give every text written from now on to fn too, before it is on the grid.
 *
 * For a terminal that is not a window (net/line.h). fn is called on the writer's thread, often
 * the kernel thread, with the console's lock held: it may not wait and may not call this file.
 *
 * @param c   The console; NULL does nothing.
 * @param fn  Gets the bytes as written; NULL: nobody.
 * @param ctx Passed to fn.
 */
void sx_console_set_output(SxConsole *c, void (*fn)(void *ctx, const char *text, size_t len),
                           void *ctx);

/**
 * @brief A key typed in the window: add it to the keys waiting to be read.
 * @param c   The console.
 * @param key The byte the key sends (0..255), or one of the SX_KEY_ codes.
 * @return 0 when kept; -1 when c is NULL, the console is closed, or the buffer is full
 *         (the key is lost).
 */
int sx_console_put_key(SxConsole *c, uint16_t key);

/**
 * @brief Take the oldest key waiting; wait until there is one.
 * @param c The console.
 * @return The key (0..255 or an SX_KEY_ code); -1 once sx_console_close was called and
 *         every key typed before it has been read, or when c is NULL.
 */
int sx_console_read_key(SxConsole *c);

/**
 * @brief Take the oldest key waiting, without waiting.
 * @param c The console.
 * @return The key (0..255 or an SX_KEY_ code), or -1 when no key is waiting or c is NULL.
 */
int sx_console_poll_key(SxConsole *c);

/**
 * @brief Take only byte keys (0..255) from now on, or every key again.
 *
 * While a program runs it reads the terminal as SINTRAN III gives it, a byte at a time; the
 * cursor and editing keys (SX_KEY_ codes) belong to the shell's line editor and are not
 * kept while this is on. How a TDV terminal sends those keys to a program as bytes comes with
 * the TDV terminal (nd-lang docs/plan-modern-sintran.md section 7).
 *
 * @param c  The console; NULL does nothing.
 * @param on true: bytes only; false: every key.
 */
void sx_console_set_bytes_only(SxConsole *c, bool on);

/**
 * @brief Look at the keys waiting without taking them.
 * @param c   The console.
 * @param out Receives up to max keys, oldest first; may be NULL when max is 0.
 * @param max Room in out.
 * @return How many keys are waiting (can be more than max); 0 when c is NULL.
 */
size_t sx_console_peek_keys(SxConsole *c, uint16_t *out, size_t max);

/**
 * @brief Wait until more than `seen` keys are waiting, without taking any.
 * @param c    The console.
 * @param seen How many waiting keys the caller has already looked at (0: wait for any key).
 * @return 1 when more keys are waiting; 0 when the console is closed and no more can come,
 *         or c is NULL.
 */
int sx_console_wait_keys(SxConsole *c, size_t seen);

/**
 * @brief How many times sx_console_wait_keys had to block for want of a key. Each one also
 *        wakes sx_console_wait_change, so a watcher can wait for a reader to be waiting.
 * @param c The console.
 * @return The count; 0 when c is NULL.
 */
uint64_t sx_console_key_waits(SxConsole *c);

/**
 * @brief Make a reader waiting in sx_console_wait_keys return now (it returns 0 when no new
 *        key came). For stopping a program that waits for input: the run library looks at the
 *        stop flag first. Keys and the window are not touched.
 * @param c The console (NULL: nothing).
 */
void sx_console_wake(SxConsole *c);

/**
 * @brief The window is closing: wake a waiting reader (it gets -1) and refuse new keys.
 * @param c The console; NULL does nothing.
 */
void sx_console_close(SxConsole *c);

/**
 * @brief Copy the grid for a reader outside the window (a script, a test), without touching
 *        the "changed" flag the window's drawing reads.
 * @param c       The console.
 * @param out     Receives the grid, row by row.
 * @param cur_col Receives the cursor column (SX_CONSOLE_COLS after a full line); NULL: not
 *                wanted.
 * @param cur_row Receives the cursor row; NULL: not wanted.
 * @return The change count of the copy: pass it to sx_console_wait_change. 0 when c or out
 *         is NULL (nothing copied).
 */
uint64_t sx_console_read_grid(SxConsole *c, char out[SX_CONSOLE_ROWS][SX_CONSOLE_COLS],
                              int *cur_col, int *cur_row);

/**
 * @brief Wait until the grid changes after the copy that returned seen.
 * @param c          The console.
 * @param seen       What sx_console_read_grid returned.
 * @param timeout_ms How long to wait at most.
 * @return 0 when it changed (also when it already had); 1 when the time ran out; -1 when the
 *         window closed with no change, or c is NULL.
 */
int sx_console_wait_change(SxConsole *c, uint64_t seen, uint32_t timeout_ms);

/**
 * @brief The cursor column, without touching the "changed" flag the window's drawing reads.
 * @param c The console.
 * @return 0 .. SX_CONSOLE_COLS (SX_CONSOLE_COLS after a full line); -1 when c is NULL.
 */
int sx_console_column(SxConsole *c);

/**
 * @brief Copy the grid and the cursor for drawing.
 * @param c       The console.
 * @param out     Receives the grid, row by row, blanks where nothing is written.
 * @param cur_col Receives the cursor column (a full line shows it on the last column).
 * @param cur_row Receives the cursor row.
 * @return true when the grid changed since the last snapshot; false when it did not, or
 *         when an argument is NULL (nothing is copied then).
 */
bool sx_console_snapshot(SxConsole *c, char out[SX_CONSOLE_ROWS][SX_CONSOLE_COLS],
                         int *cur_col, int *cur_row);

#endif
