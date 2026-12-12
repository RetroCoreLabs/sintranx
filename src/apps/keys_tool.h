/*
 * keys_tool.h - two windows about the keyboard of the console windows: "Keyboard keys", where a
 * user sets what the 24 ALT keys send, and "Key list", every TDV 2200 key and the PC keys that
 * send it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner, 2026-12-04 (src/docs/PLAN.md, console window features from ndterm): the ALT keys are
 * kept per user beside LANGUAGE= in the user's KEYBOARD:SXCF (session/keyboard_setting.h), and
 * changed in a settings window. Any user may open both windows; each works on the user's own
 * file only, in a plain session of that user (sx_session_create_plain). The texts come from
 * RetroTermWeb's rt_keymap.h: rt_keymap_slots, rt_keymap_title (in the user's keyboard
 * language), rt_keymap_sent_by (with the user's map).
 *
 * Keyboard keys: a list of the 24 slots ("Alt+H   G53  HJELP"), a list of the choices (Default,
 * None, every TDV key), and the buttons Set key, None and Default. Each button saves the file at
 * once and tells the host (SxKeysHost.changed), which gives the open console windows the new
 * map. Key list: one row a TDV key, the list scrolls.
 *
 * Threads: each program's own thread for its window; the file on the kernel thread.
 */
#ifndef KEYS_TOOL_H
#define KEYS_TOOL_H

#include <stddef.h>

#include "native_programs.h"
#include "keyboard_setting.h"
#include "retroterm/rt_keymap.h"
#include "retroterm/rt_keys.h"
#include "run.h"

#define SX_KEYS_ROW_MAX          160 /* one row of a list */
#define SX_KEYS_CHOICE_DEFAULT   0   /* choice row: the library's key */
#define SX_KEYS_CHOICE_NONE      1   /* choice row: no key */
#define SX_KEYS_CHOICE_FIRST_KEY 2   /* choice row of TDV key 0; key k is this + k */

/** What the two programs get from the app (the host given to sx_native_add). */
typedef struct
{
    SxRunner *runner;
    const RtLanguage *system_language; /* the language of (SYSTEM)KEYBOARD:SXCF */
    /* The user's file was saved: give the user's console windows the new keys. Called on the
     * program's thread; may be NULL. */
    void (*changed)(void *ctx, const char *user);
    void *ctx;
} SxKeysHost;

/**
 * @brief The rows of the slot list, in rt_keymap_slots order: "Alt+H", the TDV key it sends
 *        (rt_keymap_title, or "none") and "(changed)" for a slot that is not the library's.
 * @param map  The user's keys.
 * @param rows Gets the rows.
 * @param max  Room in rows.
 * @return How many rows; 0 for NULL.
 */
size_t sx_keys_slot_rows(const RtKeymap *map, char rows[][SX_KEYS_ROW_MAX], size_t max);

/**
 * @brief The rows of the choice list: "Default (the library's key)", "None (no key)", then each
 *        TDV key as rt_keymap_title gives it in the language.
 * @param language The user's keyboard language.
 * @param rows     Gets the rows.
 * @param max      Room in rows.
 * @return How many rows.
 */
size_t sx_keys_choice_rows(RtLanguage language, char rows[][SX_KEYS_ROW_MAX], size_t max);

/**
 * @brief Give a slot the key of a choice row.
 * @param map    The keys; changed only when 0 is returned.
 * @param slot   From 0 to RT_KEYMAP_SLOTS - 1.
 * @param choice A row of sx_keys_choice_rows.
 * @return 0, or -1 for a slot or choice out of range.
 */
int sx_keys_choose(RtKeymap *map, int slot, size_t choice);

/**
 * @brief The rows of the key list: each TDV key, rt_keymap_title in the language, then the PC
 *        keys that send it with the map (rt_keymap_sent_by), or "-" when none does.
 * @param map      The user's keys.
 * @param language The user's keyboard language.
 * @param rows     Gets the rows.
 * @param max      Room in rows.
 * @return How many rows.
 */
size_t sx_keys_help_rows(const RtKeymap *map, RtLanguage language, char rows[][SX_KEYS_ROW_MAX],
                         size_t max);

/**
 * @brief The rows of the colour list: "Terminal's own colours" (no colours line), then each set
 *        of rt_colours.h by name, in its order.
 * @param rows Gets the rows.
 * @param max  Room in rows.
 * @return How many rows.
 */
size_t sx_keys_colour_rows(char rows[][SX_KEYS_ROW_MAX], size_t max);

/**
 * @brief Give a user's terminal windows the colours of a colour row, or own colours.
 * @param u   The setting; changed only when 0 is returned.
 * @param row A row of sx_keys_colour_rows; not looked at when own is given.
 * @param own Own colours "#RRGGBB #RRGGBB" (text, then background), or NULL / "" for the row.
 * @return 0, or -1 for a row out of range, bad own colours or NULL.
 */
int sx_keys_colour_choose(SxKeyboardUser *u, size_t row, const char *own);

/* Layout row 0: no LANGUAGE= line, the system's layout counts; row l + 1 is RtLanguage l. */
#define SX_KEYS_LANGUAGE_SYSTEM 0

/**
 * @brief The rows of the layout list of the Keyboard window (PLAN J5): "The system's layout
 *        (code)", then each national layout of rt_keys.h as "code name", in RtLanguage's order.
 * @param system_language The layout of (SYSTEM)KEYBOARD:SXCF.
 * @param rows Gets the rows.
 * @param max  Room in rows.
 * @return How many rows (RT_LANG_COUNT + 1 with room); 0 for NULL.
 */
size_t sx_keys_language_rows(RtLanguage system_language, char rows[][SX_KEYS_ROW_MAX], size_t max);

/**
 * @brief Give a user's file the layout of a row of sx_keys_language_rows.
 * @param u   The setting; changed only when 0 is returned.
 * @param row The row.
 * @return 0, or -1 for a row out of range or NULL.
 */
int sx_keys_language_choose(SxKeyboardUser *u, size_t row);

/**
 * @brief "Keyboard" as a row of the native subsystem; its host is an SxKeysHost: the user's
 *        keyboard layout (national variant), saved in the user's KEYBOARD:SXCF as LANGUAGE=,
 *        which the user's terminal windows take at once (SxKeysHost.changed).
 */
const SxNativeProgram *sx_keyboard_tool_program(void);

/** @brief "Keyboard keys" as a row of the native subsystem; its host is an SxKeysHost. */
const SxNativeProgram *sx_keys_tool_program(void);

/** @brief "Key list" as a row of the native subsystem; its host is an SxKeysHost. */
const SxNativeProgram *sx_key_list_program(void);

#endif /* KEYS_TOOL_H */
