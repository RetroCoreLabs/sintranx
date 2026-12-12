/*
 * test_admin.c - unit tests for the group ADMIN (session/admin.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#define _XOPEN_SOURCE 700 /* nftw */
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "admin.h"
#include "core.h"
#include "desktop_setting.h"
#include "desktop_tool.h"
#include "kernel.h"
#include "keyboard_setting.h"
#include "mon_file_table.h"
#include "run.h"
#include "test.h"

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
} World;

/* A file in SYSTEM's folder. */
static void put(const World *w, const char *name, const char *text)
{
    char path[128];
    (void)snprintf(path, sizeof path, "%s/%s", w->dir, name);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL && fputs(text, f) >= 0 && fclose(f) == 0);
}

static void world_up(World *w)
{
    char path[64];
    char why[512] = "";
    (void)snprintf(w->dir, sizeof w->dir, "/tmp/sxadmXXXXXX");
    CHECK(mkdtemp(w->dir) != NULL);
    put(w, "USERS.JSON",
        "{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0,"
        "\"ndfs.friends\":\"PAL=RWA\"},"
        "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":1},"
        "{\"name\":\"PAL\",\"directory_index\":0,\"user_index\":2}]}\n");
    static const char *const USERS[] = {"SYSTEM", "GUEST", "PAL"};
    for (int i = 0; i < 3; i++)
    {
        (void)snprintf(path, sizeof path, "%s/%s", w->dir, USERS[i]);
        CHECK(mkdir(path, 0700) == 0);
    }
    w->k = sx_kernel_start();
    CHECK(sx_core_start(w->k, w->dir) == 0);
    w->r = sx_runner_create(w->k, w->dir, why, sizeof why);
    CHECK(w->r != NULL);
}

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static void world_down(World *w)
{
    sx_runner_destroy(w->r);
    CHECK(sx_core_stop(w->k) == 0);
    sx_kernel_stop(w->k);
    (void)nftw(w->dir, remove_entry, 8, FTW_DEPTH | FTW_PHYS);
}

/* SYSTEM is in the group; is GUEST? */
static bool guest(World *w)
{
    CHECK(sx_admin(w->r, "SYSTEM") && sx_admin(w->r, "system"));
    return sx_admin(w->r, "GUEST");
}

/* No file, the second member, and everything that makes the file refused. */
static void test_admin_file(void)
{
    World w;
    world_up(&w);
    CHECK(!guest(&w)); /* no file */
    CHECK(!sx_admin(NULL, "SYSTEM") && !sx_admin(w.r, "") && !sx_admin(w.r, NULL));
    CHECK(!sx_admin(w.r, "RT") && !sx_admin(w.r, "NOBODY"));
    put(&w, "SYSTEM/GROUPS.SXGR", "ADMIN=SYSTEM,GUEST\r\n");
    CHECK(!guest(&w)); /* the default rights let SYSTEM's friend write it */
    put(&w, "SYSTEM/GROUPS.SXGR.xat", "{\"rights\": 1055}\n"); /* public R, friend none, own all */
    CHECK(guest(&w));
    put(&w, "SYSTEM/GROUPS.SXGR", "ADMIN=SYSTEM\r\n");
    CHECK(!guest(&w));
    /* The second member; read at each question; parity bits left out. */
    put(&w, "SYSTEM/GROUPS.SXGR", "admin=SYSTEM,Guest\n\n");
    CHECK(guest(&w) && sx_admin(w.r, "guest") && !sx_admin(w.r, "PAL"));
    put(&w, "SYSTEM/GROUPS.SXGR", "\xc1\x44MIN=GUEST\x8d\n"); /* SYSTEM is in it all the same */
    CHECK(guest(&w));
    static const char *const BAD[] = {"ADMIN=SYSTEM,GUEST,NOBODY\n",
                                      "ADMIN=SYSTEM,GUEST\nADMIN=PAL\n",
                                      "ADMIN=GUEST\nX=Y\n",
                                      "ADMIN=GUEST,\n",
                                      "ADMIN=GUEST, PAL\n",
                                      "OTHER=GUEST\n",
                                      "ADMIN=\n",
                                      "ADMIN=GUEST\x01\n"};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
    {
        put(&w, "SYSTEM/GROUPS.SXGR", BAD[i]);
        CHECK(!guest(&w));
    }
    /* Who may change the file: nobody but SYSTEM. */
    put(&w, "SYSTEM/GROUPS.SXGR", "ADMIN=SYSTEM,GUEST\n");
    CHECK(guest(&w));
    static const char *const WORDS[] = {"1119", "1183", "3103", "5151"}; /* friend W, friend A,
                                                                          * public W, public A */
    for (size_t i = 0; i < sizeof WORDS / sizeof WORDS[0]; i++)
    {
        char xat[64];
        (void)snprintf(xat, sizeof xat, "{\"rights\": %s}\n", WORDS[i]);
        put(&w, "SYSTEM/GROUPS.SXGR.xat", xat);
        CHECK(!guest(&w));
    }
    world_down(&w);
}

/* On the kernel thread, as the session's user: the code of an open for reading. */
static int open_call(void *arg)
{
    const int rc = mon_file_open(arg, "DATA", 1); /* 1: sequential read */
    if (rc > 0)
    {
        (void)mon_file_close(rc);
    }
    return rc;
}

/* The group gives no file access: a file that SYSTEM alone may read is refused 111B. */
static void test_admin_no_file_access(void)
{
    World w;
    world_up(&w);
    put(&w, "SYSTEM/GROUPS.SXGR", "ADMIN=SYSTEM,GUEST\n");
    put(&w, "SYSTEM/GROUPS.SXGR.xat", "{\"rights\": 1055}\n");
    put(&w, "SYSTEM/OWN.DATA", "X");
    put(&w, "SYSTEM/OWN.DATA.xat", "{\"rights\": 31}\n"); /* own RWACD, no friends, no public */
    CHECK(guest(&w));
    SxConsole *con = sx_console_create();
    SxSession *s = sx_session_create(w.r, con, "GUEST", 0);
    CHECK(s != NULL);
    int rc = 0;
    char spec[] = "(SYSTEM)OWN";
    CHECK(sx_session_kernel_call(w.r, s, open_call, spec, &rc) == 0);
    CHECK(rc == MON_OPEN_NO_RIGHT_BASE - 0111);
    if (rc != MON_OPEN_NO_RIGHT_BASE - 0111)
    {
        printf("open gave %d\n", rc);
    }
    sx_session_destroy(w.r, s);
    sx_console_destroy(con);
    world_down(&w);
}

/* The keyboard language's text: LANGUAGE=code; the language is unchanged when refused. */
static void test_keyboard_setting_text(void)
{
    char why[256] = "";
    RtLanguage l = SX_KEYBOARD_DEFAULT;
    CHECK(l == RT_LANG_NORWEGIAN);
    CHECK(sx_keyboard_setting_text("", 0, &l, why, sizeof why) == 0 && l == RT_LANG_NORWEGIAN);
    static const char SV[] = "\nlanguage=SV\r\n";
    CHECK(sx_keyboard_setting_text(SV, strlen(SV), &l, why, sizeof why) == 0 &&
          l == RT_LANG_SWEDISH);
    static const char DE[] = "\xcc" "ANGUAGE=de\x8d\n"; /* with parity bits: L and CR */
    CHECK(sx_keyboard_setting_text(DE, strlen(DE), &l, why, sizeof why) == 0 &&
          l == RT_LANG_GERMAN);
    static const char *const BAD[] = {"LANGUAGE=xx", "LANGUAGE=", "LANGUAGE=no ", "KEYS=no",
                                      "LANGUAGE=no\nX=1", "\x01"};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
    {
        why[0] = '\0';
        CHECK(sx_keyboard_setting_text(BAD[i], strlen(BAD[i]), &l, why, sizeof why) == -1);
        CHECK(l == RT_LANG_GERMAN && why[0] != '\0');
    }
}

/* The file (SYSTEM)KEYBOARD:SXCF counts only when nobody but SYSTEM may change it. */
static void test_keyboard_setting_file(void)
{
    World w;
    world_up(&w);
    char why[256];
    RtLanguage l = SX_KEYBOARD_DEFAULT;
    CHECK(sx_keyboard_setting(w.k, &l, why, sizeof why) == 0 && l == RT_LANG_NORWEGIAN);
    put(&w, "SYSTEM/KEYBOARD.SXCF", "LANGUAGE=DK\n");
    put(&w, "SYSTEM/KEYBOARD.SXCF.xat", "{\"rights\": 1055}\n"); /* only SYSTEM writes */
    CHECK(sx_keyboard_setting(w.k, &l, why, sizeof why) == 0 && l == RT_LANG_DANISH);
    l = RT_LANG_NORWEGIAN;
    put(&w, "SYSTEM/KEYBOARD.SXCF.xat", "{\"rights\": 3103}\n"); /* public write: refused */
    CHECK(sx_keyboard_setting(w.k, &l, why, sizeof why) == -1 && l == RT_LANG_NORWEGIAN);
    CHECK(strstr(why, "may change it") != NULL);
    CHECK(sx_keyboard_setting(w.k, NULL, why, sizeof why) == -1);
    world_down(&w);
}

/* A user's keyboard text: LANGUAGE= and the ALT keys (alt.X = key, rt_keymap_take); all or
 * nothing; the system language's reader takes the ALT lines too. */
static void test_keyboard_user_text(void)
{
    char why[256] = "";
    SxKeyboardUser u;
    sx_keyboard_user_defaults(&u);
    CHECK(!u.has_language && u.language == SX_KEYBOARD_DEFAULT);
    CHECK(u.keys.key[0] == RT_KEYMAP_DEFAULT && u.keys.key[RT_KEYMAP_SLOTS - 1] == RT_KEYMAP_DEFAULT);
    static const char TEXT[] = "LANGUAGE=sv\r\nalt.H = G54\r\nALT.S=none\r\n";
    CHECK(sx_keyboard_user_text(TEXT, strlen(TEXT), &u, why, sizeof why) == 0);
    CHECK(u.has_language && u.language == RT_LANG_SWEDISH);
    CHECK(u.keys.key[0] == rt_keys_find_name("SLUTT") && u.keys.key[1] == RT_KEYMAP_NONE);
    CHECK(u.keys.key[2] == RT_KEYMAP_DEFAULT);
    RtLanguage l = RT_LANG_NORWEGIAN;
    CHECK(sx_keyboard_setting_text(TEXT, strlen(TEXT), &l, why, sizeof why) == 0 &&
          l == RT_LANG_SWEDISH);
    static const char *const BAD[] = {"alt.Z9 = G54", "alt.H = nosuchkey", "alt.H", "X=1"};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
    {
        SxKeyboardUser v;
        sx_keyboard_user_defaults(&v);
        why[0] = '\0';
        CHECK(sx_keyboard_user_text(BAD[i], strlen(BAD[i]), &v, why, sizeof why) == -1);
        CHECK(why[0] != '\0' && v.keys.key[0] == RT_KEYMAP_DEFAULT);
    }
    /* Written back: LANGUAGE= when set, then only the slots that differ from the library. */
    char out[SX_KEYBOARD_SETTING_MAX];
    const int n = sx_keyboard_user_format(&u, out, sizeof out);
    CHECK(n > 0 && strcmp(out, "LANGUAGE=SV\r\nalt.H = G54\r\nalt.S = none\r\n") == 0);
    SxKeyboardUser back;
    sx_keyboard_user_defaults(&back);
    CHECK(sx_keyboard_user_text(out, (size_t)n, &back, why, sizeof why) == 0);
    CHECK(back.has_language == u.has_language && back.language == u.language);
    CHECK(memcmp(back.keys.key, u.keys.key, sizeof u.keys.key) == 0); /* not the padding */
    sx_keyboard_user_defaults(&u);
    CHECK(sx_keyboard_user_format(&u, out, sizeof out) == 0 && out[0] == '\0');
    CHECK(sx_keyboard_user_format(&back, out, 4) == -1);
}

/* The terminal colours in a user's file (rt_colours.h): "colours = Amber" names one of the 12
 * sets, "colours = #RRGGBB #RRGGBB" own colours (text, then background); written back in the same
 * form after LANGUAGE= and before the keys; a file without the line keeps the RetroTerm look; a
 * bad value refuses the whole file. */
static void test_keyboard_user_colours(void)
{
    char why[256] = "";
    SxKeyboardUser u;
    sx_keyboard_user_defaults(&u);
    CHECK(!u.has_colours && u.colours.set == 0);
    static const char OLD[] = "LANGUAGE=sv\r\nalt.H = G54\r\n";
    CHECK(sx_keyboard_user_text(OLD, strlen(OLD), &u, why, sizeof why) == 0 && !u.has_colours);
    static const char SET[] = "colours = Amber\r\n";
    CHECK(sx_keyboard_user_text(SET, strlen(SET), &u, why, sizeof why) == 0 && u.has_colours);
    int count = 0;
    const RtColourSet *sets = rt_colours_sets(&count);
    CHECK(count == 12 && u.colours.set > 0 && strcmp(sets[u.colours.set].name, "Amber") == 0);
    char out[SX_KEYBOARD_SETTING_MAX];
    int n = sx_keyboard_user_format(&u, out, sizeof out);
    CHECK(n > 0 && strcmp(out, "LANGUAGE=SV\r\ncolours = Amber\r\nalt.H = G54\r\n") == 0);
    static const char OWN[] = "COLOURS=#00FF88 #001911\r\n";
    SxKeyboardUser v;
    sx_keyboard_user_defaults(&v);
    CHECK(sx_keyboard_user_text(OWN, strlen(OWN), &v, why, sizeof why) == 0 && v.has_colours);
    CHECK(v.colours.set == RT_COLOURS_OWN && (v.colours.foreground & 0xFFFFFFu) == 0x00FF88u &&
          (v.colours.background & 0xFFFFFFu) == 0x001911u);
    n = sx_keyboard_user_format(&v, out, sizeof out);
    CHECK(n > 0 && strcmp(out, "colours = #00FF88 #001911\r\n") == 0);
    static const char BAD[] = "LANGUAGE=sv\r\ncolours = Mauve\r\n";
    sx_keyboard_user_defaults(&v);
    why[0] = '\0';
    CHECK(sx_keyboard_user_text(BAD, strlen(BAD), &v, why, sizeof why) == -1);
    CHECK(why[0] != '\0' && !v.has_colours && !v.has_language);
    /* The look a window paints with: the set's text and background, the rest the model's. */
    RtLook look = rt_render_look(RT_MODEL_TDV2200);
    sx_keyboard_user_look(&u, &look);
    CHECK(look.foreground == sets[u.colours.set].foreground &&
          look.background == sets[u.colours.set].background);
    RtLook plain = rt_render_look(RT_MODEL_TDV2200);
    RtLook same = plain;
    sx_keyboard_user_defaults(&v);
    sx_keyboard_user_look(&v, &same);
    CHECK(memcmp(&same, &plain, sizeof plain) == 0);
}

/* (GUEST)KEYBOARD:SXCF: saved private to GUEST, read back; saved again over the old one; a
 * file another user may change is refused. */
static void test_keyboard_user_file(void)
{
    World w;
    world_up(&w);
    char why[256] = "";
    SxKeyboardUser u;
    sx_keyboard_user_defaults(&u);
    CHECK(sx_keyboard_user_load(w.k, "GUEST", &u, why, sizeof why) == 0); /* none */
    CHECK(u.keys.key[0] == RT_KEYMAP_DEFAULT && !u.has_language);
    SxConsole *con = sx_console_create();
    SxSession *s = sx_session_create_plain(w.r, con, "GUEST", 0);
    CHECK(s != NULL);
    u.keys.key[0] = rt_keys_find_name("SLUTT");
    CHECK(sx_keyboard_user_save(w.r, s, "GUEST", &u, why, sizeof why) == 0);
    if (why[0] != '\0')
    {
        printf("save: %s\n", why);
    }
    SxKeyboardUser back;
    sx_keyboard_user_defaults(&back);
    CHECK(sx_keyboard_user_load(w.k, "GUEST", &back, why, sizeof why) == 0);
    CHECK(back.keys.key[0] == rt_keys_find_name("SLUTT"));
    u.keys.key[0] = RT_KEYMAP_DEFAULT;
    u.keys.key[3] = RT_KEYMAP_NONE;
    CHECK(sx_keyboard_user_save(w.r, s, "GUEST", &u, why, sizeof why) == 0);
    sx_keyboard_user_defaults(&back);
    CHECK(sx_keyboard_user_load(w.k, "GUEST", &back, why, sizeof why) == 0);
    CHECK(back.keys.key[0] == RT_KEYMAP_DEFAULT && back.keys.key[3] == RT_KEYMAP_NONE);
    put(&w, "GUEST/KEYBOARD.SXCF.xat", "{\"rights\": 3103}\n"); /* public write: refused */
    sx_keyboard_user_defaults(&back);
    CHECK(sx_keyboard_user_load(w.k, "GUEST", &back, why, sizeof why) == -1);
    CHECK(strstr(why, "may change it") != NULL && back.keys.key[3] == RT_KEYMAP_DEFAULT);
    CHECK(sx_keyboard_user_load(w.k, NULL, &back, why, sizeof why) == -1);
    sx_session_destroy(w.r, s);
    sx_console_destroy(con);
    world_down(&w);
}

/* (USER)DESKTOP:SXCF text: both lines, upper or lower case, blanks; a bad line refuses all;
 * the text written back reads as the same setting. */
static void test_desktop_user_text(void)
{
    char why[256] = "";
    SxDesktopUser u;
    sx_desktop_user_defaults(&u);
    CHECK(u.backdrop == SX_DESKTOP_BACKDROP && u.taskbar == SX_DESKTOP_TASKBAR);
    const char text[] = "backdrop = #102030\r\n\r\nTASKBAR=#a0b0C0\r\n";
    CHECK(sx_desktop_user_text(text, sizeof text - 1, &u, why, sizeof why) == 0);
    CHECK(u.has_backdrop && u.backdrop == 0x102030u && u.has_taskbar && u.taskbar == 0xA0B0C0u);
    char out[128];
    CHECK(sx_desktop_user_format(&u, out, sizeof out) > 0);
    CHECK(strcmp(out, "backdrop = #102030\r\ntaskbar = #A0B0C0\r\n") == 0);
    SxDesktopUser back;
    sx_desktop_user_defaults(&back);
    CHECK(sx_desktop_user_text(out, strlen(out), &back, why, sizeof why) == 0);
    CHECK(back.backdrop == u.backdrop && back.taskbar == u.taskbar && back.has_backdrop &&
          back.has_taskbar);
    const char bad[] = "backdrop = #102030\r\nwallpaper = #000000\r\n";
    sx_desktop_user_defaults(&back);
    CHECK(sx_desktop_user_text(bad, sizeof bad - 1, &back, why, sizeof why) == -1);
    CHECK(strstr(why, "wallpaper") != NULL && !back.has_backdrop);
    const char short_hex[] = "taskbar = #12345\r\n";
    CHECK(sx_desktop_user_text(short_hex, sizeof short_hex - 1, &back, why, sizeof why) == -1);
    sx_desktop_user_defaults(&back);
    CHECK(sx_desktop_user_format(&back, out, sizeof out) == 0);
    CHECK(sx_desktop_user_format(&u, out, 10) == -1);
    /* The keys line: both words in any case, written back in lower case after the colours. */
    const char keys[] = "KEYS = PC\r\nbackdrop = #000001\r\n";
    sx_desktop_user_defaults(&back);
    CHECK(back.keys == SX_DESKTOP_KEYS_SYSTEM);
    CHECK(sx_desktop_user_text(keys, sizeof keys - 1, &back, why, sizeof why) == 0);
    CHECK(back.keys == SX_DESKTOP_KEYS_PC && back.backdrop == 0x000001u);
    CHECK(sx_desktop_user_format(&back, out, sizeof out) > 0);
    CHECK(strcmp(out, "backdrop = #000001\r\nkeys = pc\r\n") == 0);
    back.keys = SX_DESKTOP_KEYS_SINTRAN;
    back.has_backdrop = false;
    CHECK(sx_desktop_user_format(&back, out, sizeof out) > 0 &&
          strcmp(out, "keys = sintran\r\n") == 0);
    const char word[] = "keys = windows\r\n";
    CHECK(sx_desktop_user_text(word, sizeof word - 1, &back, why, sizeof why) == -1);
    CHECK(strstr(why, "windows") != NULL && back.keys == SX_DESKTOP_KEYS_SINTRAN);
}

/* The Desktop settings window's fields into a setting: a colour sets the line, empty takes it
 * out, anything else is refused and changes nothing. */
static void test_desktop_tool_take(void)
{
    char why[160] = "";
    SxDesktopUser u;
    sx_desktop_user_defaults(&u);
    CHECK(sx_desktop_tool_take(&u, "#FF0000", " ", "", why, sizeof why) == 0);
    CHECK(u.has_backdrop && u.backdrop == 0xFF0000u && !u.has_taskbar &&
          u.taskbar == SX_DESKTOP_TASKBAR);
    CHECK(sx_desktop_tool_take(&u, "red", "", "", why, sizeof why) == -1);
    CHECK(strstr(why, "Backdrop") != NULL && u.backdrop == 0xFF0000u);
    CHECK(sx_desktop_tool_take(&u, "", "#00ff00", "", why, sizeof why) == 0);
    CHECK(!u.has_backdrop && u.backdrop == SX_DESKTOP_BACKDROP && u.taskbar == 0x00FF00u);
    char field[16];
    sx_desktop_tool_field(true, 0x00FF00u, field, sizeof field);
    CHECK(strcmp(field, "#00FF00") == 0);
    sx_desktop_tool_field(false, 0x00FF00u, field, sizeof field);
    CHECK(field[0] == '\0');
    /* The keys field: a word sets the line, empty takes it out, another word changes nothing. */
    CHECK(sx_desktop_tool_take(&u, "", "", " PC ", why, sizeof why) == 0);
    CHECK(u.keys == SX_DESKTOP_KEYS_PC && strcmp(sx_desktop_tool_keys_field(u.keys), "pc") == 0);
    CHECK(sx_desktop_tool_take(&u, "", "", "windows", why, sizeof why) == -1);
    CHECK(strstr(why, "sintran or pc") != NULL && u.keys == SX_DESKTOP_KEYS_PC);
    CHECK(sx_desktop_tool_take(&u, "", "", "sintran", why, sizeof why) == 0);
    CHECK(u.keys == SX_DESKTOP_KEYS_SINTRAN);
    CHECK(sx_desktop_tool_take(&u, "", "", "", why, sizeof why) == 0);
    CHECK(u.keys == SX_DESKTOP_KEYS_SYSTEM && sx_desktop_tool_keys_field(u.keys)[0] == '\0');
}

/* (GUEST)DESKTOP:SXCF: saved private to GUEST, read back; saved again over the old one; a file
 * another user may change is refused; nothing set deletes it. */
static void test_desktop_user_file(void)
{
    World w;
    world_up(&w);
    char why[256] = "";
    SxDesktopUser u;
    sx_desktop_user_defaults(&u);
    CHECK(sx_desktop_user_load(w.k, "GUEST", &u, why, sizeof why) == 0); /* none */
    CHECK(!u.has_backdrop && !u.has_taskbar);
    SxConsole *con = sx_console_create();
    SxSession *s = sx_session_create_plain(w.r, con, "GUEST", 0);
    CHECK(s != NULL);
    u.backdrop = 0x112233u;
    u.has_backdrop = true;
    CHECK(sx_desktop_user_save(w.r, s, "GUEST", &u, why, sizeof why) == 0);
    if (why[0] != '\0')
    {
        printf("save: %s\n", why);
    }
    SxDesktopUser back;
    sx_desktop_user_defaults(&back);
    CHECK(sx_desktop_user_load(w.k, "GUEST", &back, why, sizeof why) == 0);
    CHECK(back.has_backdrop && back.backdrop == 0x112233u && !back.has_taskbar);
    u.has_backdrop = false;
    u.backdrop = SX_DESKTOP_BACKDROP;
    u.taskbar = 0x445566u;
    u.has_taskbar = true;
    CHECK(sx_desktop_user_save(w.r, s, "GUEST", &u, why, sizeof why) == 0);
    sx_desktop_user_defaults(&back);
    CHECK(sx_desktop_user_load(w.k, "GUEST", &back, why, sizeof why) == 0);
    CHECK(!back.has_backdrop && back.has_taskbar && back.taskbar == 0x445566u);
    put(&w, "GUEST/DESKTOP.SXCF.xat", "{\"rights\": 3103}\n"); /* public write: refused */
    sx_desktop_user_defaults(&back);
    CHECK(sx_desktop_user_load(w.k, "GUEST", &back, why, sizeof why) == -1);
    CHECK(strstr(why, "may change it") != NULL && !back.has_taskbar);
    sx_desktop_user_defaults(&u);
    CHECK(sx_desktop_user_save(w.r, s, "GUEST", &u, why, sizeof why) == 0); /* nothing: deleted */
    char path[128];
    struct stat st;
    (void)snprintf(path, sizeof path, "%s/GUEST/DESKTOP.SXCF", w.dir);
    CHECK(stat(path, &st) != 0);
    CHECK(sx_desktop_user_load(w.k, NULL, &back, why, sizeof why) == -1);
    sx_session_destroy(w.r, s);
    sx_console_destroy(con);
    world_down(&w);
}

const TestCase admin_tests[] = {
    {"desktop_user_text", test_desktop_user_text},
    {"desktop_tool_take", test_desktop_tool_take},
    {"desktop_user_file", test_desktop_user_file},
    {"keyboard_user_text", test_keyboard_user_text},
    {"keyboard_user_colours", test_keyboard_user_colours},
    {"keyboard_user_file", test_keyboard_user_file},
    {"keyboard_setting_text", test_keyboard_setting_text},
    {"keyboard_setting_file", test_keyboard_setting_file},
    {"admin_file", test_admin_file},
    {"admin_no_file_access", test_admin_no_file_access},
    {NULL, NULL},
};
