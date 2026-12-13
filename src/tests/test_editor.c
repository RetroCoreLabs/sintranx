/*
 * test_editor.c - the text editor (apps/editor.h) as the desktop sees it: its windows, keys and
 * clicks given to the window call service. No window is opened on the host.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Each test makes a SINTRAN root of its own in /tmp and removes the whole folder at the end.
 */
#define _XOPEN_SOURCE 700

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL3/SDL.h>

#include "sx_host.h"
#include "core.h"
#include "editdialogs.h"
#include "editor.h"
#include "kernel.h"
#include "notice.h"
#include "program.h"
#include "run.h"
#include "test.h"

#define CTRL_F 006
#define CTRL_N 016
#define CTRL_O 017
#define CTRL_S 023

#define WAIT_FOR(cond)                                                                         \
    do                                                                                         \
    {                                                                                          \
        const Uint64 end_ = SDL_GetTicks() + 5000;                                             \
        while (!(cond) && SDL_GetTicks() < end_)                                               \
        {                                                                                      \
            SDL_Delay(5);                                                                      \
        }                                                                                      \
    } while (0)

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
    SxWinService *w;
    SxTasks *tasks;
    SxProcTable *procs;
} Desk;

static void put_host(const Desk *d, const char *name, const char *text)
{
    char path[200];
    (void)snprintf(path, sizeof path, "%s/%s", d->dir, name);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL && fputs(text, f) >= 0 && fclose(f) == 0);
}

static bool host_is(const Desk *d, const char *name, const char *text)
{
    char path[200];
    char got[256] = "";
    (void)snprintf(path, sizeof path, "%s/%s", d->dir, name);
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        return false;
    }
    got[fread(got, 1, sizeof got - 1, f)] = '\0';
    (void)fclose(f);
    return strcmp(got, text) == 0;
}

static void desk_up(Desk *d)
{
    (void)snprintf(d->dir, sizeof d->dir, "/tmp/sxedtXXXXXX");
    CHECK(mkdtemp(d->dir) != NULL);
    put_host(d, "USERS.JSON",
             "{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},"
             "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":9}]}\n");
    char path[60];
    (void)snprintf(path, sizeof path, "%s/GUEST", d->dir);
    CHECK(sx_mkdir(path, 0777) == 0);
    put_host(d, "GUEST/A.SYMB", "ONE\r\nTWO\r\n");
    put_host(d, "GUEST/A.SYMB.xat", "{\"ndfs.parity\": true}\n");
    d->k = sx_kernel_start();
    CHECK(sx_core_start(d->k, d->dir) == 0);
    char why[512] = "";
    d->r = sx_runner_create(d->k, d->dir, why, sizeof why);
    CHECK(d->r != NULL);
    d->w = sx_win_create();
    d->tasks = sx_tasks_create(NULL);
    d->procs = sx_procs_create(d->w, d->tasks, NULL);
    sx_runner_set_procs(d->r, d->procs);
    CHECK(sx_native_add(sx_runner_subsystems(d->r), sx_editor_program(), d->r) == 0);
}

/* Start an editor as the desktop does, on a file or "" for a new text; its number. */
static uint32_t start(const Desk *d, const char *spec)
{
    char why[256] = "";
    const SxProgramWhere where = {.user = "GUEST"};
    const uint32_t number = sx_program_start(sx_runner_subsystems(d->r), &where, "Text editor",
                                             spec, why, sizeof why);
    CHECK(number != 0 && why[0] == '\0');
    return number;
}

/* Stop one by its number, and end the record of it and of any that has finished. */
static void stop(const Desk *d, uint32_t number)
{
    SxSubsystems *ss = sx_runner_subsystems(d->r);
    (void)sx_program_stop(ss, number);
    WAIT_FOR(!sx_program_running(ss, number));
    CHECK(!sx_program_running(ss, number));
    sx_programs_reap(ss, false);
}

static void desk_down(Desk *d)
{
    sx_procs_destroy(d->procs);
    sx_tasks_destroy(d->tasks);
    sx_win_destroy(d->w);
    sx_runner_destroy(d->r);
    CHECK(sx_core_stop(d->k) == 0);
    sx_kernel_stop(d->k);
    (void)nftw(d->dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

static int s_shown; /* the desktop's window ids */

/* The next window, put on screen; its title must begin so (a file name may already be in it). */
static SxWinNew next_window(Desk *d, const char *title)
{
    SxWinNew n;
    memset(&n, 0, sizeof n);
    WAIT_FOR(sx_win_next_new(d->w, &n));
    CHECK(n.handle != 0 && strncmp(n.title, title, strlen(title)) == 0);
    if (strncmp(n.title, title, strlen(title)) != 0)
    {
        printf("window '%s', expected '%s'\n", n.title, title);
    }
    sx_win_set_shown(d->w, n.handle, ++s_shown);
    sx_win_focus(d->w, n.handle);
    return n;
}

/* Wait until the title changes to this one. */
static void title_becomes(Desk *d, const SxWinNew *win, const char *title)
{
    bool ok = false;
    const Uint64 end = SDL_GetTicks() + 5000;
    while (!ok && SDL_GetTicks() < end)
    {
        SxWinChange c;
        while (sx_win_next_change(d->w, &c))
        {
            ok = ok || (c.handle == win->handle && c.title_changed && strcmp(c.title, title) == 0);
        }
        SDL_Delay(5);
    }
    CHECK(ok);
}

/* Wait for the window's first title; it may have had it when it was shown. */
static void title_is(Desk *d, const SxWinNew *win, const char *title)
{
    if (strcmp(win->title, title) != 0)
    {
        title_becomes(d, win, title);
    }
}

static void type(Desk *d, uint32_t window, const char *text)
{
    for (; *text != '\0'; text++)
    {
        sx_win_key(d->w, window, 0, (uint16_t)(unsigned char)*text, 0);
    }
}

/* The buttons of each dialog, as the editor and the notice make them. */
static const char *const OK[] = {"OK"};
static const char *const UNSAVED[] = {"Save", "Do not save", "Cancel"};
static const char *const SAVE[] = {"Save", "Cancel"};
static const char *const OPEN[] = {"Open", "Cancel"};
static const char *const FIND[] = {"Find next", "Close"};

/* Click a dialog's button. The service puts elements a moment after the window. */
static void button(Desk *d, const SxWinNew *n, const char *const texts[], size_t count,
                   size_t index)
{
    const SxRect r = sx_dlg_button_rect(n->w, n->h, texts, count, index);
    const size_t before = sx_win_count(d->w);
    const Uint64 end = SDL_GetTicks() + 5000;
    while (sx_win_count(d->w) >= before && SDL_GetTicks() < end)
    {
        sx_win_click(d->w, n->handle, r.x + 4, r.y + 4, 1, 0);
        SDL_Delay(20);
    }
}

/* A key for a dialog, sent until the dialog is gone. */
static void key_until_gone(Desk *d, const SxWinNew *n, uint16_t character)
{
    const size_t before = sx_win_count(d->w);
    const Uint64 end = SDL_GetTicks() + 5000;
    while (sx_win_count(d->w) >= before && SDL_GetTicks() < end)
    {
        sx_win_key(d->w, n->handle, 0, character, 0);
        SDL_Delay(20);
    }
}

/* Opened with a file, changed, saved with Ctrl+S, closed with the close box. */
static void test_open_save(void)
{
    Desk d;
    desk_up(&d);
    const uint32_t e = start(&d, "(GUEST)A:SYMB");
    CHECK(e != 0);
    const SxWinNew win = next_window(&d, "Text editor");
    CHECK(win.flags == (SX_WIN_FLAG_RESIZABLE | SX_WIN_FLAG_MAXIMISE | SX_WIN_FLAG_MINIMISE));
    title_is(&d, &win, "Text editor - (GUEST)A:SYMB");
    type(&d, win.handle, "X\r");
    sx_win_resized(d.w, win.handle, 500, 300);
    sx_win_key(d.w, win.handle, 0, CTRL_S, SX_WIN_MOD_CTRL);
    WAIT_FOR(host_is(&d, "GUEST/A.SYMB", "X\r\nONE\r\nTWO\r\n"));
    CHECK(host_is(&d, "GUEST/A.SYMB", "X\r\nONE\r\nTWO\r\n"));
    sx_win_close_box(d.w, win.handle); /* nothing unsaved: not asked */
    WAIT_FOR(!sx_program_running(sx_runner_subsystems(d.r), e));
    CHECK(!sx_program_running(sx_runner_subsystems(d.r), e));
    stop(&d, e);
    CHECK(sx_win_count(d.w) == 0 && sx_procs_count(d.procs) == 0);
    desk_down(&d);
}

/* A clipboard the test controls; used only on the test's thread, which is the desktop's. */
static bool board_put(void *context, const char *utf8)
{
    (void)snprintf(context, 64, "%s", utf8);
    return true;
}

static char *board_get(void *context)
{
    return SDL_strdup(context);
}

/* Press a row of the Edit menu; its title is after "File". */
static void edit_row(Desk *d, const SxWinNew *win, int row)
{
    const SxTheme *t = sx_ui_default_theme();
    const int x = (4 * sx_ui_char_w(t)) + (2 * t->pad) + 4;
    const int h = sx_ui_row_h(t);
    sx_win_click(d->w, win->handle, x, 4, 1, 0);
    sx_win_click(d->w, win->handle, x, h + (row * h) + 4, 1, 0);
    sx_win_key(d->w, win->handle, 0, 033, 0); /* a disabled row leaves the menu open */
}

/* The editor's rows follow what can be done a moment later (its timer), and a row's edit is done
 * by the desktop: press until `file` is what a save gives. */
static bool row_gives(Desk *d, const SxWinNew *win, int row, const char *file)
{
    const Uint64 end = SDL_GetTicks() + 5000;
    while (SDL_GetTicks() < end)
    {
        edit_row(d, win, row);
        const Uint64 soon = SDL_GetTicks() + 300;
        while (SDL_GetTicks() < soon)
        {
            SDL_Delay(5);
            sx_win_run_edits(d->w);
        }
        sx_win_key(d->w, win->handle, 0, CTRL_S, SX_WIN_MOD_CTRL);
        SDL_Delay(200);
        if (host_is(d, "GUEST/A.SYMB", file))
        {
            return true;
        }
    }
    return false;
}

/* The Edit menu's Undo, Cut, Copy and Paste, and a paste that is refused, named in a box. */
static void test_clipboard(void)
{
    Desk d;
    char board[64] = "";
    desk_up(&d);
    const SxWinClipboard c = {board, board_put, board_get};
    sx_win_set_clipboard(d.w, &c);
    const uint32_t e = start(&d, "A");
    const SxWinNew win = next_window(&d, "Text editor");
    title_is(&d, &win, "Text editor - (GUEST)A:SYMB");
    SDL_Delay(500); /* the text is in, the rows are set */
    sx_win_key(d.w, win.handle, 0, 'Z' - '@', SX_WIN_MOD_CTRL); /* opening is not undone */
    edit_row(&d, &win, 1); /* Cut: disabled */
    edit_row(&d, &win, 3); /* Paste: nothing there, disabled */
    SDL_Delay(100);
    sx_win_run_edits(d.w);
    SxWinNew box;
    CHECK(board[0] == '\0' && !sx_win_next_new(d.w, &box));
    for (int i = 0; i < 3; i++)
    {
        sx_win_key(d.w, win.handle, SX_WIN_KEY_RIGHT, 0, SX_WIN_MOD_SHIFT);
    }
    CHECK(row_gives(&d, &win, 1, "\r\nTWO\r\n"));
    CHECK(strcmp(board, "ONE") == 0);
    CHECK(row_gives(&d, &win, 0, "ONE\r\nTWO\r\n")); /* Undo: selected again */
    edit_row(&d, &win, 2);
    SDL_Delay(100);
    sx_win_run_edits(d.w);
    CHECK(strcmp(board, "ONE") == 0); /* Copy: the same text */
    sx_win_key(d.w, win.handle, SX_WIN_KEY_RIGHT, 0, 0);
    (void)snprintf(board, sizeof board, "4\r\n5");
    sx_win_clipboard_has(d.w, true);
    CHECK(row_gives(&d, &win, 3, "ONE4\r\n5\r\nTWO\r\n"));
    (void)snprintf(board, sizeof board, "\xE2\x82\xAC");
    sx_win_key(d.w, win.handle, 0, 'V' - '@', SX_WIN_MOD_CTRL);
    box = next_window(&d, "Text editor: Not pasted");
    button(&d, &box, OK, 1, 0);
    CHECK(host_is(&d, "GUEST/A.SYMB", "ONE4\r\n5\r\nTWO\r\n"));
    stop(&d, e);
    desk_down(&d);
}

/* Unsaved text: Cancel goes on, Save saves, Do not save loses. */
static void test_unsaved(void)
{
    Desk d;
    desk_up(&d);
    const uint32_t e = start(&d, "A");
    const SxWinNew win = next_window(&d, "Text editor");
    title_is(&d, &win, "Text editor - (GUEST)A:SYMB");
    type(&d, win.handle, "X");
    sx_win_close_box(d.w, win.handle);
    SxWinNew ask = next_window(&d, "Text editor: Unsaved text");
    CHECK(ask.flags == SX_WIN_FLAG_QUESTION);
    button(&d, &ask, UNSAVED, 3, 2);
    CHECK(sx_program_running(sx_runner_subsystems(d.r), e));
    CHECK(host_is(&d, "GUEST/A.SYMB", "ONE\r\nTWO\r\n"));
    sx_win_focus(d.w, win.handle);
    sx_win_key(d.w, win.handle, 0, CTRL_N, SX_WIN_MOD_CTRL);
    ask = next_window(&d, "Text editor: Unsaved text");
    key_until_gone(&d, &ask, 015); /* Enter: Save */
    title_becomes(&d, &win, "Text editor");
    CHECK(host_is(&d, "GUEST/A.SYMB", "XONE\r\nTWO\r\n"));
    sx_win_focus(d.w, win.handle);
    type(&d, win.handle, "LOST");
    sx_win_close_box(d.w, win.handle);
    ask = next_window(&d, "Text editor: Unsaved text");
    key_until_gone(&d, &ask, 033); /* Esc: Cancel, the text stays */
    CHECK(sx_program_running(sx_runner_subsystems(d.r), e));
    sx_win_close_box(d.w, win.handle);
    ask = next_window(&d, "Text editor: Unsaved text");
    button(&d, &ask, UNSAVED, 3, 1);
    WAIT_FOR(!sx_program_running(sx_runner_subsystems(d.r), e));
    CHECK(!sx_program_running(sx_runner_subsystems(d.r), e));
    stop(&d, e);
    CHECK(host_is(&d, "GUEST/A.SYMB", "XONE\r\nTWO\r\n"));
    desk_down(&d);
}

/* BUGS S78: File, Open of the file the editor has reads it again from the disc; the unsaved text
 * is asked about first (Do not save throws it away). */
static void test_open_again(void)
{
    Desk d;
    desk_up(&d);
    const uint32_t e = start(&d, "A");
    const SxWinNew win = next_window(&d, "Text editor");
    title_is(&d, &win, "Text editor - (GUEST)A:SYMB");
    SDL_Delay(300); /* the text is in */
    type(&d, win.handle, "X");
    put_host(&d, "GUEST/A.SYMB", "NEW\r\n"); /* changed on the disc meanwhile */
    sx_win_key(d.w, win.handle, 0, CTRL_O, SX_WIN_MOD_CTRL);
    SxWinNew ask = next_window(&d, "Text editor: Unsaved text");
    button(&d, &ask, UNSAVED, 3, 1); /* Do not save */
    SxWinNew dlg = next_window(&d, "Text editor: Open");
    WAIT_FOR(sx_win_count(d.w) >= 23);
    SDL_Delay(100); /* the keyboard is put in the name field after the elements are made */
    type(&d, dlg.handle, "A");
    button(&d, &dlg, OPEN, 2, 0);
    SDL_Delay(300);
    SxWinNew box;
    const bool refused = sx_win_next_new(d.w, &box); /* "Not opened" before the fix */
    CHECK(!refused);
    if (refused)
    {
        printf("open again: a box '%s'\n", box.title);
    }
    sx_win_focus(d.w, win.handle);
    type(&d, win.handle, "Y");
    sx_win_key(d.w, win.handle, 0, CTRL_S, SX_WIN_MOD_CTRL);
    WAIT_FOR(host_is(&d, "GUEST/A.SYMB", "YNEW\r\n"));
    CHECK(host_is(&d, "GUEST/A.SYMB", "YNEW\r\n"));
    stop(&d, e);
    desk_down(&d);
}

/* A new text saved under a name; opened again from the Open dialog's list. */
static void test_dialogs(void)
{
    Desk d;
    desk_up(&d);
    const uint32_t e = start(&d, "");
    const SxWinNew win = next_window(&d, "Text editor");
    WAIT_FOR(sx_win_count(d.w) >= 17);
    type(&d, win.handle, "C\r");
    sx_win_key(d.w, win.handle, 0, CTRL_S, SX_WIN_MOD_CTRL);
    SxWinNew dlg = next_window(&d, "Text editor: Save as");
    WAIT_FOR(sx_win_count(d.w) >= 23);
    SDL_Delay(100); /* the keyboard is put in the name field after the elements are made */
    type(&d, dlg.handle, "NEW");
    button(&d, &dlg, SAVE, 2, 0);
    title_is(&d, &win, "Text editor - (GUEST)NEW:SYMB");
    CHECK(host_is(&d, "GUEST/NEW.SYMB", "C\r\n"));
    sx_win_focus(d.w, win.handle);
    sx_win_key(d.w, win.handle, 0, CTRL_O, SX_WIN_MOD_CTRL);
    dlg = next_window(&d, "Text editor: Open");
    WAIT_FOR(sx_win_count(d.w) >= 23);
    SDL_Delay(100);
    sx_win_click(d.w, dlg.handle, SX_DLG_FILES_X + 8, SX_DLG_LISTS_Y + 10, 1, 0);
    SDL_Delay(100);
    button(&d, &dlg, OPEN, 2, 0);
    title_is(&d, &win, "Text editor - (GUEST)A:SYMB");
    /* Find, in the opened text: "two" is found and typed over. */
    sx_win_focus(d.w, win.handle);
    sx_win_key(d.w, win.handle, 0, CTRL_F, SX_WIN_MOD_CTRL);
    dlg = next_window(&d, "Text editor: Find");
    SDL_Delay(100);
    type(&d, dlg.handle, "two\r");
    SDL_Delay(100);
    button(&d, &dlg, FIND, 2, 1);
    SDL_Delay(100);
    sx_win_focus(d.w, win.handle);
    type(&d, win.handle, "2");
    sx_win_key(d.w, win.handle, 0, CTRL_S, SX_WIN_MOD_CTRL);
    WAIT_FOR(host_is(&d, "GUEST/A.SYMB", "ONE\r\n2\r\n"));
    CHECK(host_is(&d, "GUEST/A.SYMB", "ONE\r\n2\r\n"));
    stop(&d, e);
    desk_down(&d);
}

/* Two editors on one file, each with a session of its own: the second is not opened while the first
 * has the file, and is after it. And a file that cannot be opened is told of with SINTRAN's text in
 * a box. */
static void test_two_editors(void)
{
    Desk d;
    desk_up(&d);
    const uint32_t a = start(&d, "A:SYMB");
    const SxWinNew wa = next_window(&d, "Text editor");
    title_is(&d, &wa, "Text editor - (GUEST)A:SYMB");
    const uint32_t b = start(&d, "A:SYMB");
    SxWinNew wb = next_window(&d, "Text editor");
    SxWinNew box = next_window(&d, "Text editor: Not opened");
    button(&d, &box, OK, 1, 0);
    stop(&d, b);
    type(&d, wa.handle, "A");
    sx_win_key(d.w, wa.handle, 0, CTRL_S, SX_WIN_MOD_CTRL);
    WAIT_FOR(host_is(&d, "GUEST/A.SYMB", "AONE\r\nTWO\r\n"));
    stop(&d, a);
    const uint32_t again = start(&d, "A:SYMB");
    wb = next_window(&d, "Text editor");
    title_is(&d, &wb, "Text editor - (GUEST)A:SYMB");
    type(&d, wb.handle, "B");
    const uint32_t c = start(&d, "NONE:SYMB");
    (void)next_window(&d, "Text editor");
    box = next_window(&d, "Text editor: Not opened");
    button(&d, &box, OK, 1, 0);
    /* Stopped with a dialog open and text unsaved. */
    sx_win_close_box(d.w, wb.handle);
    (void)next_window(&d, "Text editor");
    stop(&d, again);
    stop(&d, c);
    CHECK(sx_win_count(d.w) == 0 && sx_procs_count(d.procs) == 0);
    desk_down(&d);
}

/* Shutdown by a user who may not is refused by name, in a box that says why. */
static void test_notice(void)
{
    Desk d;
    desk_up(&d);
    SxSubsystems *ss = sx_runner_subsystems(d.r);
    CHECK(sx_native_add(ss, sx_notice_program(), NULL) == 0);
    char text[256];
    (void)snprintf(text, sizeof text, SX_NOTICE_NOT_ADMIN, "GUEST");
    CHECK(strstr(text, "GUEST is not in the group ADMIN") != NULL);
    char why[256] = "";
    const SxProgramWhere where = {.user = "GUEST"};
    const uint32_t n = sx_program_start(ss, &where, "Notice", text, why, sizeof why);
    CHECK(n != 0);
    const SxWinNew box = next_window(&d, "SINTRAN: Notice");
    CHECK(box.flags == SX_WIN_FLAG_SYSTEM);
    button(&d, &box, OK, 1, 0);
    WAIT_FOR(!sx_program_running(ss, n));
    CHECK(!sx_program_running(ss, n));
    sx_programs_reap(ss, false);
    CHECK(sx_win_count(d.w) == 0 && sx_procs_count(d.procs) == 0);
    desk_down(&d);
}

/* Buttons as wide as their texts, from the bottom right with even gaps: a long text does not run
 * under the next one, and the last (Cancel) is at the far right. */
static void test_buttons(void)
{
    static const char *const LOGOUT[] = {"Log out anyway", "Cancel"};
    const char *const *const rows[] = {UNSAVED, LOGOUT, OK};
    const size_t counts[] = {3, 2, 1};
    for (size_t k = 0; k < 3; k++)
    {
        SxRect r[3];
        for (size_t i = 0; i < counts[k]; i++)
        {
            r[i] = sx_dlg_button_rect(SX_DLG_ASK_W, SX_DLG_ASK_H, rows[k], counts[k], i);
            CHECK(r[i].w > (int)strlen(rows[k][i]) * sx_ui_char_w(sx_ui_default_theme()));
            CHECK(r[i].y == SX_DLG_ASK_H - SX_DLG_BUTTON_FROM_BOTTOM && r[i].x >= 0);
            CHECK(i == 0 || r[i].x - (r[i - 1].x + r[i - 1].w) == SX_DLG_BUTTON_GAP);
        }
        const SxRect last = r[counts[k] - 1];
        CHECK(last.x + last.w == SX_DLG_ASK_W - SX_DLG_BUTTON_X);
    }
    const SxRect none = sx_dlg_button_rect(SX_DLG_ASK_W, SX_DLG_ASK_H, OK, 1, 1);
    CHECK(none.w == 0);
}

const TestCase editor_tests[] = {
    {"editor_buttons", test_buttons},
    {"editor_open_save", test_open_save},
    {"editor_clipboard", test_clipboard},
    {"editor_unsaved", test_unsaved},
    {"editor_dialogs", test_dialogs},
    {"editor_open_again", test_open_again},
    {"editor_two", test_two_editors},
    {"editor_notice", test_notice},
    {NULL, NULL},
};
