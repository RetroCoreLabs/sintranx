/*
 * test_page.c - unit tests for the log-in page (login/page.h), and a picture of it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * SX_TEST_PICTURES=<folder>: the pages drawn by the tests are written there as BMP files.
 */
#include <stdio.h>
#include <string.h>

#include "page.h"
#include "test.h"

#define W 1600
#define H 1000

static SxPage g_page;

static void form(void)
{
    sx_page_init(&g_page, "sintranx on testhost");
    CHECK(sx_page_add_field(&g_page, "User", false) == 0);
    CHECK(sx_page_add_field(&g_page, "Password", true) == 1);
    CHECK(sx_page_add_button(&g_page, "Log in") == 0);
    CHECK(sx_page_add_button(&g_page, "Shutdown") == 1);
}

static int click(SxRect r)
{
    return sx_page_click(&g_page, W, H, r.x + 4, r.y + 4);
}

static void test_page_keys(void)
{
    form();
    CHECK(g_page.focus == 0 && sx_page_text(&g_page, "guexst") == -1);
    (void)sx_page_key(&g_page, SX_PAGE_KEY_LEFT);
    (void)sx_page_key(&g_page, SX_PAGE_KEY_LEFT);
    (void)sx_page_key(&g_page, SX_PAGE_KEY_BACKSPACE);
    CHECK(strcmp(g_page.fields[0].text, "guest") == 0);
    (void)sx_page_key(&g_page, SX_PAGE_KEY_HOME);
    (void)sx_page_key(&g_page, SX_PAGE_KEY_DELETE);
    (void)sx_page_text(&g_page, "G");
    (void)sx_page_key(&g_page, SX_PAGE_KEY_END);
    (void)sx_page_text(&g_page, "\xC3\xA5\t9"); /* only 040B to 176B are taken */
    CHECK(strcmp(g_page.fields[0].text, "Guest9") == 0);
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_ENTER) == -1 && g_page.focus == 1);
    (void)sx_page_text(&g_page, "a b");
    CHECK(strcmp(g_page.fields[1].text, "a b") == 0);
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_ENTER) == 0); /* the last field: the first button */
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_TAB) == -1 && g_page.focus == 2);
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_ENTER) == 0 && sx_page_text(&g_page, " ") == 0);
    (void)sx_page_key(&g_page, SX_PAGE_KEY_TAB);
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_ENTER) == 1 && sx_page_text(&g_page, "x") == -1);
    (void)sx_page_key(&g_page, SX_PAGE_KEY_TAB);
    CHECK(g_page.focus == 0); /* round */
    (void)sx_page_key(&g_page, SX_PAGE_KEY_BACKTAB);
    CHECK(g_page.focus == 3);
    sx_page_wipe(&g_page, 1);
    static const char NONE[SX_PAGE_TEXT_MAX + 1];
    CHECK(memcmp(g_page.fields[1].text, NONE, sizeof NONE) == 0);
    sx_page_set_focus(&g_page, 0);
    for (int i = 0; i < 100; i++)
    {
        (void)sx_page_text(&g_page, "A");
    }
    CHECK(strlen(g_page.fields[0].text) == SX_PAGE_TEXT_MAX);
    g_page.busy = true;
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_TAB) == -1 && g_page.focus == 0);
    CHECK(click(sx_page_button_rect(&g_page, W, H, 0)) == -1);
}

static void test_page_mouse(void)
{
    form();
    CHECK(click(sx_page_button_rect(&g_page, W, H, 1)) == 1 && g_page.focus == 3);
    CHECK(click(sx_page_field_rect(&g_page, W, H, 1)) == -1 && g_page.focus == 1);
    CHECK(sx_page_click(&g_page, W, H, 1, 1) == -1 && g_page.focus == 1);
    (void)snprintf(g_page.locked[0], sizeof g_page.locked[0], "GUEST");
    (void)snprintf(g_page.locked[1], sizeof g_page.locked[1], "SYSTEM");
    g_page.locked_count = 2;
    CHECK(click(sx_page_locked_rect(&g_page, W, H, 1)) == -1);
    CHECK(strcmp(g_page.fields[0].text, "SYSTEM") == 0 && g_page.focus == 1);
}

/* Is the point drawn in this colour? */
static bool point_is(SDL_Surface *s, int x, int y, Uint8 r, Uint8 g, Uint8 b)
{
    Uint8 pr = 0;
    Uint8 pg = 0;
    Uint8 pb = 0;
    Uint8 pa = 0;
    return SDL_ReadSurfacePixel(s, x, y, &pr, &pg, &pb, &pa) && pr == r && pg == g && pb == b;
}

static void picture(SDL_Surface *s, const char *name)
{
    const char *folder = SDL_getenv("SX_TEST_PICTURES");
    if (folder != NULL)
    {
        char path[512];
        (void)snprintf(path, sizeof path, "%s/%s", folder, name);
        CHECK(SDL_SaveBMP(s, path));
    }
}

/* Drawn without a display: the field with the keyboard has the thick frame, the other has not, a
 * secret is drawn as stars, the error line is red. */
static void test_page_draw(void)
{
    SDL_Surface *s = SDL_CreateSurface(W, H, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(s);
    CHECK(r != NULL);
    form();
    (void)sx_page_text(&g_page, "GUEST");
    sx_page_set_focus(&g_page, 1);
    (void)sx_page_text(&g_page, "secret");
    sx_page_set_error(&g_page, "Wrong user or password.");
    (void)snprintf(g_page.locked[0], sizeof g_page.locked[0], "SYSTEM");
    g_page.locked_count = 1;
    (void)snprintf(g_page.notes[0], sizeof g_page.notes[0], "A note below the form.");
    sx_page_draw(r, &g_page, W, H, true);
    CHECK(SDL_RenderPresent(r));
    picture(s, "page.bmp");
    const SxRect user = sx_page_field_rect(&g_page, W, H, 0);
    const SxRect pass = sx_page_field_rect(&g_page, W, H, 1);
    CHECK(point_is(s, pass.x - 3, pass.y + 10, 200, 110, 40)); /* three wide */
    CHECK(!point_is(s, user.x - 3, user.y + 10, 200, 110, 40));
    CHECK(point_is(s, user.x + 400, user.y + 10, 255, 255, 255));
    const int caret = pass.x + 10 + (6 * 16);
    CHECK(point_is(s, caret, pass.y + 20, 40, 30, 24));
    bool red = false;
    const SxRect b = sx_page_button_rect(&g_page, W, H, 0);
    for (int y = b.y + b.h; y < b.y + b.h + 40; y++)
    {
        for (int x = user.x - 180; x < user.x + 200; x++)
        {
            red = red || point_is(s, x, y, 176, 20, 20);
        }
    }
    CHECK(red);
    /* The same stars for another secret of that length. */
    SDL_Surface *t = SDL_CreateSurface(W, H, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r2 = SDL_CreateSoftwareRenderer(t);
    sx_page_wipe(&g_page, 1);
    (void)sx_page_text(&g_page, "QWERTY");
    sx_page_draw(r2, &g_page, W, H, true);
    CHECK(SDL_RenderPresent(r2) && s->pitch == t->pitch);
    CHECK(memcmp(s->pixels, t->pixels, (size_t)s->pitch * H) == 0);
    SDL_DestroyRenderer(r2);
    SDL_DestroySurface(t);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(s);
}

/* The form for a new password: three secret fields, one below the other, the buttons below them. */
static void test_page_password_form(void)
{
    SDL_Surface *s = SDL_CreateSurface(W, H, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(s);
    CHECK(r != NULL);
    sx_page_init(&g_page, "Change password");
    (void)sx_page_add_field(&g_page, "Old", true);
    (void)sx_page_add_field(&g_page, "New", true);
    (void)sx_page_add_field(&g_page, "Again", true);
    (void)sx_page_add_button(&g_page, "Change");
    (void)sx_page_add_button(&g_page, "Cancel");
    (void)sx_page_text(&g_page, "secret");
    sx_page_draw(r, &g_page, W, H, true);
    CHECK(SDL_RenderPresent(r));
    picture(s, "change.bmp");
    for (int i = 1; i < 3; i++)
    {
        const SxRect above = sx_page_field_rect(&g_page, W, H, i - 1);
        const SxRect field = sx_page_field_rect(&g_page, W, H, i);
        CHECK(field.y >= above.y + above.h);
    }
    const SxRect last = sx_page_field_rect(&g_page, W, H, 2);
    const SxRect button = sx_page_button_rect(&g_page, W, H, 0);
    CHECK(button.y >= last.y + last.h && button.y + button.h <= H);
    /* J6: the title is the system question box's title bar: 20 pixels of the system band
     * above the panel (the panel's top is 30 pixels of padding above the first field). */
    const SxRect first = sx_page_field_rect(&g_page, W, H, 0);
    const int top = first.y - 30 - 20;
    CHECK(point_is(s, first.x - 179, top + 1, 160, 90, 20));
    CHECK(point_is(s, first.x - 179, top + 18, 160, 90, 20));
    CHECK(point_is(s, first.x - 179, top + 21, 238, 228, 212)); /* the panel below it */
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(s);
}

/* The question of a shutdown on the log-in page: no fields, the keyboard on Cancel, two notes of
 * names that fit the panel. */
static void test_page_shutdown_question(void)
{
    SDL_Surface *s = SDL_CreateSurface(W, H, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(s);
    CHECK(r != NULL);
    sx_page_init(&g_page, "Shut down?");
    (void)sx_page_add_button(&g_page, "Shut down");
    (void)sx_page_add_button(&g_page, "Cancel");
    sx_page_set_focus(&g_page, 1);
    (void)snprintf(g_page.notes[0], sizeof g_page.notes[0], "Still running. Unsaved text is lost:");
    (void)snprintf(g_page.notes[1], sizeof g_page.notes[1],
                   "locked session of GUEST, SYSTEM over ssh, LANE1");
    sx_page_draw(r, &g_page, W, H, true);
    CHECK(SDL_RenderPresent(r));
    picture(s, "shutdown_page.bmp");
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_ENTER) == 1);
    CHECK(click(sx_page_button_rect(&g_page, W, H, 0)) == 0);
    /* Shutting down: nothing to press, and no key does anything. */
    sx_page_init(&g_page, "Shutting down");
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_ENTER) == -1);
    CHECK(sx_page_key(&g_page, SX_PAGE_KEY_TAB) == -1);
    sx_page_draw(r, &g_page, W, H, true);
    CHECK(SDL_RenderPresent(r));
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(s);
}

const TestCase page_tests[] = {
    {"page_keys", test_page_keys},
    {"page_mouse", test_page_mouse},
    {"page_draw", test_page_draw},
    {"page_password_form", test_page_password_form},
    {"page_shutdown_question", test_page_shutdown_question},
    {NULL, NULL},
};
