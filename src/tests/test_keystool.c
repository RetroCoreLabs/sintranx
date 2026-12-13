/*
 * test_keystool.c - the "Keyboard keys" and "Key list" windows (apps/keys_tool.h): their rows,
 * the choices and what a choice does to the ALT keys, through functions, not by drawing.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdio.h>
#include <string.h>

#include "keys_tool.h"
#include "keyboard_setting.h"
#include "retroterm/rt_keymap.h"
#include "retroterm/rt_keys.h"
#include "test.h"

static char s_rows[512][SX_KEYS_ROW_MAX];

/* One row a slot, in rt_keymap_slots order: the PC key, the TDV key it sends, "(changed)" for a
 * slot the user set. */
static void test_slot_rows(void)
{
    RtKeymap map;
    rt_keymap_defaults(&map);
    CHECK(sx_keys_slot_rows(&map, s_rows, 512) == RT_KEYMAP_SLOTS);
    CHECK(strncmp(s_rows[0], "Alt+H ", 6) == 0 && strstr(s_rows[0], "HJELP") != NULL);
    CHECK(strstr(s_rows[0], "(changed)") == NULL);
    map.key[0] = rt_keys_find_name("SLUTT");
    map.key[1] = RT_KEYMAP_NONE;
    CHECK(sx_keys_slot_rows(&map, s_rows, 512) == RT_KEYMAP_SLOTS);
    CHECK(strstr(s_rows[0], "SLUTT") != NULL && strstr(s_rows[0], "(changed)") != NULL);
    CHECK(strstr(s_rows[1], "none") != NULL && strstr(s_rows[1], "(changed)") != NULL);
    /* The plain slots after the ALT slots (rt_keymap_slots): "Home" alone sends a key at the
     * start; set to SLUTT it says so and is marked changed. */
    int count = 0;
    const RtKeymapSlot *slots = rt_keymap_slots(&count);
    int home = -1;
    for (int i = 0; i < count; i++)
    {
        if (slots[i].mods == 0u && strcmp(slots[i].name, "Home") == 0)
        {
            home = i;
        }
    }
    CHECK(home > 1 && strncmp(s_rows[home], "Home ", 5) == 0);
    CHECK(strstr(s_rows[home], "(changed)") == NULL && strstr(s_rows[home], "none") == NULL);
    map.key[home] = rt_keys_find_name("SLUTT");
    (void)sx_keys_slot_rows(&map, s_rows, 512);
    CHECK(strstr(s_rows[home], "SLUTT") != NULL && strstr(s_rows[home], "(changed)") != NULL);
    CHECK(sx_keys_slot_rows(&map, s_rows, 3) == 3);
    CHECK(sx_keys_slot_rows(NULL, s_rows, 512) == 0);
}

/* The choices: "Default", "None", then every TDV key by rt_keymap_title; a choice changes one
 * slot only. */
static void test_choices(void)
{
    const size_t n = sx_keys_choice_rows(RT_LANG_NORWEGIAN, s_rows, 512);
    CHECK(n == (size_t)rt_keys_count() + SX_KEYS_CHOICE_FIRST_KEY);
    CHECK(strncmp(s_rows[0], "Default", 7) == 0 && strncmp(s_rows[1], "None", 4) == 0);
    char title[64];
    (void)rt_keymap_title(0, RT_LANG_NORWEGIAN, title, sizeof title);
    CHECK(strcmp(s_rows[SX_KEYS_CHOICE_FIRST_KEY], title) == 0);
    RtKeymap map;
    rt_keymap_defaults(&map);
    const int slutt = rt_keys_find_name("SLUTT");
    CHECK(sx_keys_choose(&map, 0, (size_t)slutt + SX_KEYS_CHOICE_FIRST_KEY) == 0);
    CHECK(map.key[0] == slutt && map.key[1] == RT_KEYMAP_DEFAULT);
    CHECK(sx_keys_choose(&map, 0, 1) == 0 && map.key[0] == RT_KEYMAP_NONE);
    CHECK(sx_keys_choose(&map, 0, 0) == 0 && map.key[0] == RT_KEYMAP_DEFAULT);
    CHECK(sx_keys_choose(&map, RT_KEYMAP_SLOTS, 0) == -1);
    CHECK(sx_keys_choose(&map, 0, n) == -1 && map.key[0] == RT_KEYMAP_DEFAULT);
    CHECK(sx_keys_choose(NULL, 0, 0) == -1);
}

/* The key list: every TDV key, its title in the language and the PC keys that send it with the
 * user's map. */
static void test_help_rows(void)
{
    RtKeymap map;
    rt_keymap_defaults(&map);
    const size_t n = sx_keys_help_rows(&map, RT_LANG_NORWEGIAN, s_rows, 512);
    CHECK(n == (size_t)rt_keys_count());
    const int slutt = rt_keys_find_name("SLUTT");
    CHECK(slutt >= 0 && strstr(s_rows[slutt], "SLUTT") != NULL);
    CHECK(strstr(s_rows[slutt], "Alt+X") != NULL);
    int count = 0;
    const RtKeymapSlot *slots = rt_keymap_slots(&count);
    for (int i = 0; i < count; i++)
    {
        if (strcmp(slots[i].name, "Alt+X") == 0)
        {
            map.key[i] = RT_KEYMAP_NONE;
        }
    }
    (void)sx_keys_help_rows(&map, RT_LANG_NORWEGIAN, s_rows, 512);
    CHECK(strstr(s_rows[slutt], "Alt+X") == NULL);
    CHECK(sx_keys_help_rows(&map, RT_LANG_NORWEGIAN, s_rows, 2) == 2);
}

/* The colour list: "Terminal's own" first, then the 12 sets of rt_colours.h by name; a row
 * picks a set, the first row takes the colours line away, own colours come as hex text. */
static void test_colour_rows(void)
{
    int count = 0;
    const RtColourSet *sets = rt_colours_sets(&count);
    const size_t n = sx_keys_colour_rows(s_rows, 512);
    CHECK(n == (size_t)count + 1 && strncmp(s_rows[0], "Terminal", 8) == 0);
    CHECK(strcmp(s_rows[1], sets[0].name) == 0 && strcmp(s_rows[n - 1], sets[count - 1].name) == 0);
    CHECK(sx_keys_colour_rows(s_rows, 2) == 2);
    SxKeyboardUser u;
    sx_keyboard_user_defaults(&u);
    CHECK(sx_keys_colour_choose(&u, 3, NULL) == 0 && u.has_colours && u.colours.set == 2);
    CHECK(sx_keys_colour_choose(&u, 0, "") == 0 && !u.has_colours);
    CHECK(sx_keys_colour_choose(&u, 5, "#112233 #445566") == 0 && u.has_colours);
    CHECK(u.colours.set == RT_COLOURS_OWN && (u.colours.foreground & 0xFFFFFFu) == 0x112233u &&
          (u.colours.background & 0xFFFFFFu) == 0x445566u);
    CHECK(sx_keys_colour_choose(&u, 1, "#12") == -1 && u.colours.set == RT_COLOURS_OWN);
    CHECK(sx_keys_colour_choose(&u, n, NULL) == -1 && u.colours.set == RT_COLOURS_OWN);
    CHECK(sx_keys_colour_choose(NULL, 1, NULL) == -1);
}

/* Both windows are rows of the native subsystem that any user may start. */
static void test_program_rows(void)
{
    const SxNativeProgram *p = sx_keys_tool_program();
    const SxNativeProgram *h = sx_key_list_program();
    CHECK(p != NULL && !p->system && strcmp(p->name, "KeyboardKeys") == 0);
    CHECK(h != NULL && !h->system && strcmp(h->name, "KeyList") == 0);
}

/* The Keyboard window's layouts (PLAN J5): the system's first, then each of rt_keys.h by code;
 * a row chosen gives the file a LANGUAGE= line, row 0 takes it away; the text of the file says so. */
static void test_language_rows(void)
{
    char rows[32][SX_KEYS_ROW_MAX];
    const size_t n = sx_keys_language_rows(RT_LANG_NORWEGIAN, rows, 32);
    CHECK(n == (size_t)RT_LANG_COUNT + 1u);
    CHECK(strcmp(rows[0], "The system's layout (no)") == 0);
    CHECK(strcmp(rows[1], "no   Norwegian") == 0);
    CHECK(strncmp(rows[1 + RT_LANG_GERMAN], "de ", 3) == 0);
    CHECK(strstr(rows[1 + RT_LANG_ICELANDIC], "Icelandic") != NULL);
    CHECK(sx_keys_language_rows(RT_LANG_NORWEGIAN, NULL, 32) == 0);
    CHECK(sx_keys_language_rows(RT_LANG_NORWEGIAN, rows, 3) == 3);

    SxKeyboardUser u;
    sx_keyboard_user_defaults(&u);
    CHECK(sx_keys_language_choose(&u, 1u + RT_LANG_GERMAN) == 0);
    CHECK(u.has_language && u.language == RT_LANG_GERMAN);
    char text[512];
    CHECK(sx_keyboard_user_format(&u, text, sizeof text) > 0);
    CHECK(strstr(text, "LANGUAGE=") != NULL);
    CHECK(sx_keys_language_choose(&u, SX_KEYS_LANGUAGE_SYSTEM) == 0);
    CHECK(!u.has_language);
    CHECK(sx_keyboard_user_format(&u, text, sizeof text) == 0); /* nothing left to write */
    CHECK(sx_keys_language_choose(&u, (size_t)RT_LANG_COUNT + 1u) == -1);
    CHECK(sx_keys_language_choose(NULL, 1) == -1);
    const SxNativeProgram *p = sx_keyboard_tool_program();
    CHECK(p != NULL && !p->system && strcmp(p->name, "Keyboard") == 0);
}

const TestCase keystool_tests[] = {
    {"language_rows", test_language_rows},
    {"slot_rows", test_slot_rows},
    {"choices", test_choices},
    {"help_rows", test_help_rows},
    {"colour_rows", test_colour_rows},
    {"program_rows", test_program_rows},
    {NULL, NULL},
};
