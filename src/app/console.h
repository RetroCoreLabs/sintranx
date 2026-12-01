/*
 * console.h - one console window's text: a grid of characters, the cursor, and the keys
 * typed and not yet read.
 *
 * Two threads use it. The UI thread (SDL) puts keys in with sx_console_put_key and draws the
 * grid with sx_console_snapshot. The thread that runs SINTRAN for this terminal writes text
 * with sx_console_write and takes keys with sx_console_read_key, which waits for a key.
 * One mutex guards everything; no call holds it while it waits for the other thread except
 * through the condition variable.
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
#define SX_CONSOLE_ROWS 24
#define SX_CONSOLE_KEYS 1024 /* keys typed ahead and not read yet */

typedef struct SxConsole SxConsole;

SxConsole *sx_console_create(void);
void sx_console_destroy(SxConsole *c);

/* Text out. CR (015) moves to column 0, LF (012) to the next line (the grid scrolls up at the
 * bottom), BS (010) one column left, BEL (007) is ignored. Other bytes below 040 and DEL are
 * not drawn. The parity bit (0200) is dropped, as a terminal on a 7-bit line does. */
void sx_console_write(SxConsole *c, const char *text, size_t len);

/* A key typed in the window. Returns false when the type-ahead buffer is full (key lost). */
bool sx_console_put_key(SxConsole *c, uint8_t key);

/* The next key typed; waits until there is one. Returns -1 once sx_console_close was called
 * and every key before it has been read. */
int sx_console_read_key(SxConsole *c);

/* Like sx_console_read_key but never waits: -1 when no key is waiting. */
int sx_console_poll_key(SxConsole *c);

/* The window is closing: wake a waiting reader; it gets -1. */
void sx_console_close(SxConsole *c);

/* A copy of the grid for drawing: rows * cols bytes, row by row, and the cursor.
 * Returns true when the grid changed since the last snapshot. */
bool sx_console_snapshot(SxConsole *c, char out[SX_CONSOLE_ROWS][SX_CONSOLE_COLS], int *cur_col,
                         int *cur_row);

#endif
