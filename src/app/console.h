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
 * The screen is a terminal of the RetroTermWeb C library (src/external/RetroTermWeb/src/c,
 * rt_term.h): a TDV 2200 (80 x 25) unless made otherwise, or a VT100 (80 x 24). Escape
 * sequences are carried out from the start; a line stops at the last column (TDV EOL STOP)
 * and further characters overwrite that column. What the terminal answers (a cursor report)
 * goes into the keys, as the real terminal sends it on the line.
 */
#ifndef SX_CONSOLE_H
#define SX_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "retroterm/rt_keymap.h"
#include "retroterm/rt_keys.h"
#include "retroterm/rt_screen.h"
#include "retroterm/rt_vkeyboard.h"

#define SX_CONSOLE_COLS 80
#define SX_CONSOLE_ROWS 25 /* a TDV terminal: 80 x 25; a VT100 leaves the last row blank */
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
 * @brief Make a console of a given terminal model.
 * @param model   RT_MODEL_TDV2200 (80 x 25) or RT_MODEL_VT100 (80 x 24).
 * @param answers true: what the terminal answers goes into the keys. false for a console
 *                whose real terminal is elsewhere (an ssh line: its client answers).
 * @return The console, or NULL when memory or the SDL mutex could not be had.
 */
SxConsole *sx_console_create_as(RtModel model, bool answers);

/**
 * @brief The terminal model of a console.
 * @param c The console.
 * @return Its model; RT_MODEL_TDV2200 when c is NULL.
 */
RtModel sx_console_model(SxConsole *c);

/**
 * @brief Switch the console to another terminal model, as plugging another terminal onto the
 *        same line: a new terminal of that model takes the place of the old one, with a blank
 *        screen, the cursor home and the new model's power-on modes (rt_term_create). Keys
 *        waiting, the scroll-back lines and the output log stay. Same model: nothing changes.
 * @param c     The console.
 * @param model RT_MODEL_TDV2200 or RT_MODEL_VT100.
 * @return 0; -1 when c is NULL or the new terminal could not be made (the old one stays).
 */
int sx_console_set_model(SxConsole *c, RtModel model);

/**
 * @brief Rows the console's terminal has.
 * @param c The console.
 * @return 25 (TDV 2200) or 24 (VT100); 0 when c is NULL.
 */
int sx_console_rows(SxConsole *c);

/**
 * @brief Free a console. No other thread may use it any more.
 * @param c The console; NULL does nothing.
 */
void sx_console_destroy(SxConsole *c);

/**
 * @brief Give bytes to the console's terminal, which carries them out as the TDV 2200 or
 *        VT100 does (rt_term_feed): text at the cursor, CR, LF (the screen scrolls at the
 *        bottom), BS, escape sequences. The parity bit (0200) is dropped first, as a terminal
 *        on a 7-bit line does.
 *
 * @param c    The console.
 * @param text The bytes to write; need not end in a NUL.
 * @param len  How many bytes.
 * @return 0, or -1 when c is NULL or text is NULL with len above 0.
 */
int sx_console_write(SxConsole *c, const char *text, size_t len);

/**
 * @brief A text for the terminal with every line ended by CR LF.
 *
 * Each LF that does not follow a CR becomes CR LF; everything else is copied. For texts made for a
 * host log (the run libraries' stop and dump texts end lines with LF alone): on a TDV 2200 an LF
 * moves down only, so the next line would start in the column where the last one ended (BUGS S46).
 *
 * @param in   The text, ended by NUL.
 * @param out  Where to put it; always ended by NUL when outn is above 0 (cut when it does not fit).
 * @param outn The size of out.
 * @return The length written to out, without the NUL.
 */
size_t sx_text_lines(const char *in, char *out, size_t outn);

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

/* Bytes of output the console keeps for sx_console_output_since; older bytes are dropped. */
#define SX_CONSOLE_OUTPUT_KEEP 65536u

/**
 * @brief The bytes written to the console since an earlier count, exactly as written: parity
 *        bit, control codes and screen control included, in the order written. For a script
 *        or test that compares what a program wrote byte for byte (tools/bak_compare.py), as
 *        the grid only shows what is left on the screen.
 * @param c     The console.
 * @param from  The byte count to start at (0: from the first byte, or the oldest still kept
 *              when more than SX_CONSOLE_OUTPUT_KEEP were written).
 * @param out   Receives at most cap bytes, the first ones after from.
 * @param cap   Room in out.
 * @param total Receives the count of every byte written so far (pass it as from next time);
 *              may be NULL.
 * @return How many bytes were put in out; 0 when c or out is NULL, or nothing is newer.
 */
size_t sx_console_output_since(SxConsole *c, uint64_t from, char *out, size_t cap,
                               uint64_t *total);

/**
 * @brief A key typed in the window: add it to the keys waiting to be read.
 * @param c   The console.
 * @param key The byte the key sends (0..255), or one of the SX_KEY_ codes.
 * @return 0 when kept; -1 when c is NULL, the console is closed, or the buffer is full
 *         (the key is lost).
 */
int sx_console_put_key(SxConsole *c, uint16_t key);

/**
 * @brief Bytes typed earlier and not read, put back IN FRONT of the keys waiting, oldest first:
 *        the bytes a program's terminal input buffer (ndmonlib) still holds when the program
 *        ends, which SINTRAN III gives to the next reader, the @ prompt (nd-lang
 *        docs/measurements/type-ahead-2026-12-09.md).
 * @param c     The console.
 * @param bytes The bytes, oldest first.
 * @param len   How many.
 * @return 0 when all went in; -1 when c is NULL, the console is closed or there is no room
 *         for all of them (none go in).
 */
int sx_console_unread(SxConsole *c, const uint8_t *bytes, size_t len);

/**
 * @brief Bytes of one key (a function key's sequence): all go in, or none.
 * @param c     The console.
 * @param bytes The bytes.
 * @param len   How many.
 * @return 0 when kept; -1 when c is NULL, bytes is NULL with len above 0, the console is
 *         closed or there is no room for all of them.
 */
int sx_console_put_bytes(SxConsole *c, const uint8_t *bytes, size_t len);

/**
 * @brief A key of the host keyboard. At the shell (every key kept) shell_key goes in; while
 *        a program runs (bytes only) the bytes the terminal sends for the key go in, as
 *        rt_keys_tdv_host or rt_keys_vt100_host give them for the terminal's modes.
 * @param c         The console.
 * @param host      RT_HOST_ code of the key.
 * @param mods      RT_MOD_ bits held.
 * @param shell_key What the shell gets (a byte or an SX_KEY_ code); -1: nothing.
 * @return 0 when something went in or the key sends nothing; 1 when the key types a
 *         character that comes as text (SDL_EVENT_TEXT_INPUT); -1 when c is NULL or the
 *         keys did not fit.
 */
int sx_console_host_key(SxConsole *c, int host, unsigned mods, int shell_key);

/**
 * @brief A key of the on-screen TDV 2200 keyboard was pressed (rt_vkeyboard_press). Its bytes
 *        go in; a PUSH key sends what the terminal holds for it; CLEAR is carried out by the
 *        terminal. Other keys the terminal acts on itself (print, menu, BREAK, on line) do
 *        nothing here. At the @ prompt (not bytes only) the line editor gets its own keys: the
 *        cursor and editing keys as SX_KEY_ codes (by the PC key with the same label,
 *        RtKeyInfo.host), a key of one byte as that byte (RETURN CR, letters in the 7-bit
 *        national code), and a key of several bytes (a function key) nothing.
 * @param c        The console.
 * @param keyboard The keyboard's state, changed (SHIFT, CTRL, CAPS, LOCK).
 * @param index    Key of rt_vkeyboard_key.
 * @return 0 when bytes went in or the key acts without bytes; 1 when the key sends nothing
 *         here; -1 for bad arguments or when the bytes did not fit.
 */
int sx_console_vk_press(SxConsole *c, RtVKeyboard *keyboard, int index);

/**
 * @brief A TDV 2200 key pressed by its number (rt_keys_find_name, for the MCP tool
 *        terminal_send), as the on-screen keyboard presses it: function keys give their
 *        extended codes in both modes (rt_vkeyboard_press), the console's language. While a
 *        program runs its bytes go in; a PUSH key sends what the terminal holds for it. At the
 *        @ prompt see sx_console_vk_press.
 * @param c    The console.
 * @param key  The key's number, 0 to rt_keys_count() - 1.
 * @param mods RT_MOD_ bits held.
 * @return As sx_console_vk_press; -1 also for a key number outside the keyboard.
 */
int sx_console_tdv_key(SxConsole *c, int key, unsigned mods);

/**
 * @brief Set the console's keyboard language (the system setting, session/keyboard_setting.h):
 *        what the TDV 2200's keys and typed national letters send. Norwegian until set.
 * @param c        The console; NULL does nothing.
 * @param language A language below RT_LANG_COUNT; another value changes nothing.
 */
void sx_console_set_language(SxConsole *c, RtLanguage language);

/**
 * @brief The console's keyboard language.
 * @param c The console.
 * @return The language; RT_LANG_NORWEGIAN when c is NULL.
 */
RtLanguage sx_console_language(SxConsole *c);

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
 * @brief Turn each byte key as it is typed (put or pasted), before it is kept.
 *
 * SINTRAN III turns a typed letter into a capital when it is typed, while 52B bit 0 is on (nd-lang
 * probe GTOX, lane 2; sintranx BUGS S26). The session that owns the console gives the turn; it is
 * called on the typing thread with the console's lock held, so it must touch nothing but its own
 * copy of the mode. Keys above 0xFF (SX_KEY_ codes) are not given to it.
 *
 * @param c    The console; NULL does nothing.
 * @param turn Gives the key to keep for a typed byte; NULL: keys are kept as typed.
 * @param ctx  Passed to turn.
 */
void sx_console_set_key_turn(SxConsole *c, uint16_t (*turn)(void *ctx, uint16_t key), void *ctx);

/**
 * @brief Take the turn away if ctx still owns it (as sx_console_set_key_turn(c, NULL, NULL)).
 * @param c   The console; NULL does nothing.
 * @param ctx The owner given to sx_console_set_key_turn.
 */
void sx_console_drop_key_turn(SxConsole *c, void *ctx);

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
 * @brief Wait until more than `seen` keys are waiting, or until timeout_ms has passed, without
 *        taking any. For a program that waits for time (ndmonlib ConsoleIO.wait_for_input_until,
 *        MON 104B): a key typed during the wait wakes it at once. Not counted in
 *        sx_console_key_waits: the program is not reading.
 * @param c          The console.
 * @param seen       How many waiting keys the caller has already looked at.
 * @param timeout_ms The longest wait.
 * @return 1 when more keys are waiting; 0 when the time is up or sx_console_wake was called;
 *         -1 when the console is closed or c is NULL.
 */
int sx_console_wait_keys_until(SxConsole *c, size_t seen, uint32_t timeout_ms);

/**
 * @brief How many times sx_console_wait_keys had to block for want of a key. Each one also
 *        wakes sx_console_wait_change, so a watcher can wait for a reader to be waiting.
 * @param c The console.
 * @return The count; 0 when c is NULL.
 */
uint64_t sx_console_key_waits(SxConsole *c);

/**
 * @brief Whether a program waits for a key now: a reader is blocked in sx_console_wait_keys and no
 *        key is waiting. Unlike sx_console_key_waits (a count of past waits), this is the state at
 *        the moment of the call, so a watcher can type its next line when the program reads, not
 *        on a timer. A program waiting for time (sx_console_wait_keys_until) is not reading.
 * @param c The console.
 * @return true while a reader waits; false otherwise, or when c is NULL.
 */
bool sx_console_reader_waiting(SxConsole *c);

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
 * @brief Take keys again after sx_console_close, for a console kept while its window is closed
 *        (terminal 1's, console1): the screen and the written bytes stay; keys still waiting
 *        from before the close are dropped.
 * @param c The console; NULL does nothing.
 */
void sx_console_reopen(SxConsole *c);

/**
 * @brief Copy the grid for a reader outside the window (a script, a test), without touching
 *        the "changed" flag the window's drawing reads.
 * @param c       The console.
 * @param out     Receives the grid, row by row: the code each cell received (0..127), blank
 *                where nothing is written, '?' for a code above 127.
 * @param cur_col Receives the cursor column; NULL: not wanted.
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
 * @return 0 .. SX_CONSOLE_COLS - 1 (a full line leaves it on the last column); -1 when c is
 *         NULL.
 */
int sx_console_column(SxConsole *c);

/**
 * @brief Bring a copy of the terminal's screen up to date (rt_term_copy), for drawing it with
 *        rt_render or reading its cells and lamps. Leaves the "changed" flag alone.
 * @param c      The console.
 * @param screen The copy; zero it before its first use.
 * While the view is scrolled back (sx_console_scroll_view) the copy holds that page of the
 * kept lines and the screen's top rows below them, with no cursor shown.
 * @return true when anything changed since the copy was last brought up to date; false when
 *         nothing did, or an argument is NULL.
 */
bool sx_console_copy(SxConsole *c, RtScreen *screen);

/* Lines that rolled off the top of the screen and are kept for scrolling back in the window
 * (sx_console_scroll_view); older ones are dropped. A real TDV 2200 keeps none: on the real
 * machine the operator read along at 9600 bps or used TERMINAL-MODE's stop on a full page
 * (nd-lang docs/measurements/page-stop-lane2-2026-12-09.md). The screen stays 80 x 25. */
#define SX_CONSOLE_HISTORY 1000

/**
 * @brief How many rolled-off lines the console keeps (at most SX_CONSOLE_HISTORY).
 * @param c The console.
 * @return The number of lines; 0 when c is NULL.
 */
int sx_console_history_lines(SxConsole *c);

/**
 * @brief Move the window's view back into the kept lines or forward again. Only what
 *        sx_console_copy gives changes: the terminal, its cursor and what a program reads stay
 *        as they are. While the view is back, new output keeps the same lines in view.
 * @param c     The console.
 * @param lines Lines to move: above 0 back (up), below 0 forward (down). The view stops at
 *              the oldest kept line and at the live screen.
 * @return The view's distance from the live screen in lines after the move (0: the live
 *         screen); 0 when c is NULL.
 */
int sx_console_scroll_view(SxConsole *c, int lines);

/**
 * @brief The view's distance from the live screen in lines (0: the live screen).
 * @param c The console.
 * @return The distance; 0 when c is NULL.
 */
int sx_console_view_offset(SxConsole *c);

/**
 * @brief The screen as UTF-8 text: each row with its trailing blanks cut and an LF after it,
 *        national letters and line drawing as their Unicode characters (rt_cell_unicode).
 *        A cell from a font with no table is '?'.
 * @param c       The console.
 * @param out     Receives the text, ended by a NUL; SX_CONSOLE_TEXT_MAX bytes is enough.
 * @param cap     Room in out.
 * @param cur_col Receives the cursor column; NULL: not wanted.
 * @param cur_row Receives the cursor row; NULL: not wanted.
 * @return The change count of the copy, as sx_console_read_grid; 0 when an argument is
 *         NULL or cap is below SX_CONSOLE_TEXT_MAX (nothing written then).
 */
uint64_t sx_console_read_text(SxConsole *c, char *out, size_t cap, int *cur_col, int *cur_row);

#define SX_CONSOLE_TEXT_MAX ((SX_CONSOLE_ROWS * ((SX_CONSOLE_COLS * 4) + 1)) + 1)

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


/**
 * @brief Set the ALT keys of the console's user (session/keyboard_setting.h, the user's
 *        KEYBOARD:SXCF): while a program runs on a TDV 2200, ALT (or ALT and SHIFT) with a host
 *        key sends the key rt_keymap_alt gives for this map; a slot set to none sends nothing.
 * @param c   The console.
 * @param map The map, copied; NULL for the library's table.
 */
void sx_console_set_keymap(SxConsole *c, const RtKeymap *map);

/**
 * @brief The console's ALT keys, as sx_console_set_keymap set them.
 * @param c   The console.
 * @param out Gets the map; the library's table (every slot RT_KEYMAP_DEFAULT) when c is NULL.
 */
void sx_console_keymap(SxConsole *c, RtKeymap *out);

/**
 * @brief The mouse button went down on a character of the screen: the start of a drag. What
 *        was marked before is no longer marked; nothing is marked until sx_console_select_to.
 * @param c   The console.
 * @param row Row of the character, from 0.
 * @param col Column of the character, from 0.
 */
void sx_console_select_start(SxConsole *c, int row, int col);

/**
 * @brief The mouse moved to a character during a drag: the text from the start to here, through
 *        whole lines, is marked (RtSelection, not a block). Nothing without a start.
 * @param c   The console.
 * @param row Row, from 0.
 * @param col Column, from 0.
 */
void sx_console_select_to(SxConsole *c, int row, int col);

/** @brief Nothing is marked any more, and no drag goes on. NULL does nothing. */
void sx_console_select_clear(SxConsole *c);

/**
 * @brief The marked text, for drawing it inverted (RtPaint.selection).
 * @param c   The console; NULL gives nothing marked.
 * @param out Gets it; out->on false when nothing is marked.
 */
void sx_console_selection(SxConsole *c, RtSelection *out);

/**
 * @brief The marked text as UTF-8 (rt_screen_text): rows joined by LF, the blanks at the end
 *        of each row left out, a TDV character Unicode lacks as U+FFFD.
 * @param c   The console.
 * @param out Gets as much as fits, always ended with NUL.
 * @param cap Room in out, at least 1.
 * @return The bytes of the whole text without the NUL; 0 when nothing is marked.
 */
size_t sx_console_selection_text(SxConsole *c, char *out, size_t cap);

/**
 * @brief Pasted text into the terminal's input, as typed keys go (terminal_text in main.c):
 *        each character as rt_keys_text gives it for the console's language and model (the
 *        Norwegian AE OE AA as [ \ ]), every line end (LF, CR LF, CR) as one CR, the byte
 *        RETURN sends (the @ prompt ignores LF). A byte with bit 7 is not sent
 *        (a 7-bit line). Text that does not fit in the key ring waits in the console and
 *        goes into the ring as the program takes keys, in order; nothing is cut off.
 * @param c      The console.
 * @param utf8   The text.
 * @param length Its bytes.
 * @return How many bytes were taken (in the ring or waiting); 0 for a NULL pointer, a
 *         closed console or text that gives no byte.
 */
size_t sx_console_paste(SxConsole *c, const char *utf8, size_t length);

#endif
