/*
 * files.c - the file browser (see files.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "files.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "console.h"

struct SxFiles
{
    SxRunner *runner;
    SxConsole *con; /* the session's console: never shown, the browser has no terminal */
    SxSession *session;
    SxNative *door;
    char me[SX_NATIVE_USER_MAX]; /* the user the browser runs as (its log-in session's) */

    char users[SX_FILES_USERS_MAX][SX_NATIVE_USER_MAX];
    const char *user_rows[SX_FILES_USERS_MAX];
    size_t user_count;
    int user_sel;
    int user_scroll;

    SxNativeFile files[SX_FILES_FILES_MAX];
    const char *file_rows[SX_FILES_FILES_MAX];
    size_t file_count;
    int file_sel;
    int file_scroll;
    char files_note[256]; /* why the list is empty, when it is */

    char info[SX_FILES_INFO_LINES][128];
    const char *info_rows[SX_FILES_INFO_LINES];
    size_t info_count;
};

const char *sx_files_user(const SxFiles *f)
{
    return (f != NULL) ? f->me : "";
}

/* Letters RWACD of one tier, '-' for a letter not given. */
static void tier_letters(unsigned tier, char out[6])
{
    static const char LETTERS[] = "RWACD";
    for (int i = 0; i < 5; i++)
    {
        out[i] = ((tier >> (unsigned)i) & 1u) ? LETTERS[i] : '-';
    }
    out[5] = '\0';
}

static void info_clear(SxFiles *f)
{
    f->info_count = 0;
}

static void info_line(SxFiles *f, const char *text)
{
    if (f->info_count < SX_FILES_INFO_LINES)
    {
        /* Cut to the line's width on purpose: the browser shows what fits. */
        const size_t room = sizeof f->info[0] - 1u;
        const size_t len = strlen(text);
        const size_t keep = (len < room) ? len : room;
        memcpy(f->info[f->info_count], text, keep);
        f->info[f->info_count][keep] = '\0';
        f->info_count++;
    }
}

/* The details of the selected file: name, owner, the access word as three tiers, and the
 * letters the browser's user has. Size, version and dates wait for ndmonlib's file details
 * call (asked of nd-lang 2026-12-02); they are not shown rather than guessed. */
static void load_info(SxFiles *f)
{
    info_clear(f);
    if (f->user_sel < 0 || f->file_sel < 0 || (size_t)f->file_sel >= f->file_count)
    {
        info_line(f, "Choose a file to see");
        info_line(f, "its details.");
        return;
    }
    const char *user = f->users[f->user_sel];
    const char *nt = f->files[f->file_sel].name_type;
    char line[160];
    (void)snprintf(line, sizeof line, "(%s)%s", user, nt);
    info_line(f, line);
    SxNativeRights rights;
    char why[256];
    if (sx_native_file_rights(f->door, user, nt, &rights, why, sizeof why) != 0)
    {
        info_line(f, why);
        return;
    }
    (void)snprintf(line, sizeof line, "Owner: %s", rights.owner);
    info_line(f, line);
    char own[6];
    char friend_[6];
    char pub[6];
    tier_letters(rights.word & 0x1Fu, own);
    tier_letters((rights.word >> 5u) & 0x1Fu, friend_);
    tier_letters((rights.word >> 10u) & 0x1Fu, pub);
    (void)snprintf(line, sizeof line, "Own %s Friend %s", own, friend_);
    info_line(f, line);
    (void)snprintf(line, sizeof line, "Public %s", pub);
    info_line(f, line);
    char mine[6];
    tier_letters(rights.tier, mine);
    (void)snprintf(line, sizeof line, "You (%s): %s", f->me, mine);
    info_line(f, line);
    (void)snprintf(line, sizeof line, "Object %u", f->files[f->file_sel].object_index);
    info_line(f, line);
    /* The FILE-STATISTICS facts (ndmonlib mon_file_info): a fact SINTRAN does not hold for this
     * file says so with its reason. */
    SxNativeInfo fi;
    if (sx_native_file_info(f->door, user, nt, &fi, why, sizeof why) != 0)
    {
        info_line(f, why);
        return;
    }
    static const struct
    {
        const char *label;
        size_t offset;
        bool is_date;
    } FACTS[] = {
        {"Bytes", offsetof(SxNativeInfo, bytes), false},
        {"Pages", offsetof(SxNativeInfo, pages), false},
        {"Created", offsetof(SxNativeInfo, created), true},
        {"Read", offsetof(SxNativeInfo, last_read), true},
        {"Written", offsetof(SxNativeInfo, last_written), true},
        {"Opened", offsetof(SxNativeInfo, times_opened), false},
    };
    for (size_t i = 0; i < sizeof FACTS / sizeof FACTS[0]; i++)
    {
        char value[140];
        const SxNativeFact *fact =
            (const SxNativeFact *)((const char *)&fi + FACTS[i].offset);
        sx_native_fact_text(fact, FACTS[i].is_date, value, sizeof value);
        (void)snprintf(line, sizeof line, "%s: %s", FACTS[i].label, value);
        info_line(f, line);
    }
}

static void load_files(SxFiles *f)
{
    f->file_count = 0;
    f->file_sel = -1;
    f->file_scroll = 0;
    f->files_note[0] = '\0';
    info_clear(f);
    if (f->user_sel < 0)
    {
        return;
    }
    char why[256];
    size_t count = 0;
    if (sx_native_files(f->door, f->users[f->user_sel], f->files, SX_FILES_FILES_MAX, &count,
                        why, sizeof why) != 0)
    {
        (void)snprintf(f->files_note, sizeof f->files_note, "%s", why);
        return;
    }
    f->file_count = count;
    for (size_t i = 0; i < count; i++)
    {
        f->file_rows[i] = f->files[i].name_type;
    }
    if (count == 0)
    {
        (void)snprintf(f->files_note, sizeof f->files_note, "no files you may see");
    }
}

SxFiles *sx_files_create(SxRunner *r, const char *user, uint32_t login)
{
    if (r == NULL || user == NULL)
    {
        return NULL;
    }
    SxFiles *f = SDL_calloc(1, sizeof *f);
    if (f == NULL)
    {
        return NULL;
    }
    f->runner = r;
    f->con = sx_console_create();
    f->session = (f->con != NULL) ? sx_session_create_plain(r, f->con, user, login) : NULL;
    f->door = (f->session != NULL) ? sx_native_open(r, f->session) : NULL;
    if (f->door == NULL)
    {
        sx_files_destroy(r, f);
        return NULL;
    }
    (void)snprintf(f->me, sizeof f->me, "%s", user);
    f->user_sel = -1;
    f->file_sel = -1;
    char why[256];
    size_t count = 0;
    if (sx_native_users(f->door, f->users, SX_FILES_USERS_MAX, &count, why, sizeof why) == 0)
    {
        f->user_count = (count < SX_FILES_USERS_MAX) ? count : SX_FILES_USERS_MAX;
    }
    for (size_t i = 0; i < f->user_count; i++)
    {
        f->user_rows[i] = f->users[i];
    }
    for (size_t i = 0; i < SX_FILES_INFO_LINES; i++)
    {
        f->info_rows[i] = f->info[i];
    }
    /* It opens on the user's own folder, as a file manager opens on the home folder. */
    for (size_t i = 0; i < f->user_count && f->user_sel < 0; i++)
    {
        f->user_sel = (SDL_strcasecmp(f->users[i], user) == 0) ? (int)i : -1;
    }
    if (f->user_sel >= 0)
    {
        load_files(f);
    }
    load_info(f);
    return f;
}

void sx_files_destroy(SxRunner *r, SxFiles *f)
{
    if (f == NULL)
    {
        return;
    }
    sx_native_close(f->door);
    if (f->con != NULL)
    {
        sx_console_close(f->con);
    }
    if (f->session != NULL)
    {
        sx_session_destroy(r, f->session);
    }
    sx_console_destroy(f->con);
    SDL_free(f);
}

static void *files_create(SxProgram *p, void *host)
{
    SxFiles *f = sx_files_create(host, p->user, p->session);
    if (f != NULL)
    {
        (void)snprintf(p->name, sizeof p->name, "Files - %s", f->me);
    }
    return f;
}

static void files_destroy(void *program)
{
    SxFiles *f = program;
    sx_files_destroy(f->runner, f);
}

const SxNativeProgram *sx_files_program(void)
{
    /* As many as the desktop has windows. */
    static const SxNativeProgram ROW = {.name = "File browser",
                                        .what = "native program",
                                        .memory_size = 0,
                                        .most = SX_WM_MAX_WINDOWS,
                                        .create = files_create,
                                        .run = NULL,
                                        .destroy = files_destroy};
    return &ROW;
}

void sx_files_layout(SxRect content, SxRect *users, SxRect *files, SxRect *info)
{
    const int gap = 2;
    const int w1 = content.w / 4;
    const int w2 = (content.w * 2) / 5;
    *users = (SxRect){content.x, content.y, w1, content.h};
    *files = (SxRect){content.x + w1 + gap, content.y, w2, content.h};
    const int x3 = files->x + w2 + gap;
    *info = (SxRect){x3, content.y, content.x + content.w - x3, content.h};
}

/* A program file: one whose type a subsystem knows. SINTRAN's NAME:TYPE is NAME.TYPE there. */
static bool is_program(const SxFiles *f, const char *name_type)
{
    char name[SX_NATIVE_FILE_MAX + 1];
    (void)snprintf(name, sizeof name, "%s", name_type);
    char *colon = strrchr(name, ':');
    if (colon == NULL)
    {
        return false;
    }
    *colon = '.';
    return sx_subsystems_know(sx_runner_subsystems(f->runner), name);
}

/* A text file, opened in the editor (src/docs/plan-editor.md). */
static bool is_text(const char *name_type)
{
    const char *colon = strrchr(name_type, ':');
    return colon != NULL && (SDL_strcasecmp(colon, ":SYMB") == 0 ||
                             SDL_strcasecmp(colon, ":TEXT") == 0 ||
                             SDL_strcasecmp(colon, ":PLNC") == 0);
}

void sx_files_click(SxFiles *f, SxRect content, int x, int y, int clicks, SxFilesAction *out)
{
    if (out == NULL)
    {
        return;
    }
    out->kind = SX_FILES_NOTHING;
    out->program[0] = '\0';
    if (f == NULL)
    {
        return;
    }
    const SxTheme *t = sx_ui_default_theme();
    SxRect ur;
    SxRect fr;
    SxRect ir;
    sx_files_layout(content, &ur, &fr, &ir);
    const int u = sx_ui_list_hit(t, ur, f->user_scroll, f->user_count, x, y);
    if (u >= 0)
    {
        if (u != f->user_sel)
        {
            f->user_sel = u;
            load_files(f);
        }
        return;
    }
    const int i = sx_ui_list_hit(t, fr, f->file_scroll, f->file_count, x, y);
    if (i < 0)
    {
        return;
    }
    f->file_sel = i;
    load_info(f);
    if (clicks >= 2)
    {
        sx_files_open_chosen(f, out);
    }
}

void sx_files_open_chosen(const SxFiles *f, SxFilesAction *out)
{
    if (out == NULL)
    {
        return;
    }
    out->kind = SX_FILES_NOTHING;
    out->program[0] = '\0';
    if (f == NULL || f->user_sel < 0 || f->file_sel < 0 || (size_t)f->file_sel >= f->file_count)
    {
        return;
    }
    const char *nt = f->files[f->file_sel].name_type;
    if (is_program(f, nt) || is_text(nt))
    {
        out->kind = is_program(f, nt) ? SX_FILES_START_PROGRAM : SX_FILES_EDIT;
        (void)snprintf(out->program, sizeof out->program, "(%s)%s", f->users[f->user_sel], nt);
    }
}

void sx_files_draw(SDL_Renderer *r, const SxFiles *f, SxRect content)
{
    const SxTheme *t = sx_ui_default_theme();
    sx_ui_fill(r, content, t->background);
    if (f == NULL)
    {
        return;
    }
    SxRect ur;
    SxRect fr;
    SxRect ir;
    sx_files_layout(content, &ur, &fr, &ir);
    sx_ui_list(r, t, ur, "Users", f->user_rows, f->user_count, f->user_sel, f->user_scroll,
               "no user list in the root");
    sx_ui_list(r, t, fr, (f->user_sel >= 0) ? f->users[f->user_sel] : "Files", f->file_rows,
               f->file_count, f->file_sel, f->file_scroll,
               (f->user_sel < 0) ? "choose a user" : f->files_note);
    sx_ui_panel(r, t, ir, "Details", f->info_rows, f->info_count);
}

const char *const *sx_files_info(const SxFiles *f, size_t *count)
{
    *count = (f != NULL) ? f->info_count : 0;
    return (f != NULL) ? f->info_rows : NULL;
}

const char *const *sx_files_user_rows(const SxFiles *f, size_t *count)
{
    *count = (f != NULL) ? f->user_count : 0;
    return (f != NULL) ? f->user_rows : NULL;
}

const char *const *sx_files_file_rows(const SxFiles *f, size_t *count)
{
    *count = (f != NULL) ? f->file_count : 0;
    return (f != NULL) ? f->file_rows : NULL;
}

/* One list of the browser as text for sx_files_read: its title, then every row with the point
 * a click on it takes (content pixels), the chosen one marked "> ". Rows scrolled out of view
 * have no point ("-"). */
static size_t read_list(char *out, size_t n, size_t at, SxRect content, SxRect area,
                        const char *title, const char *const *rows, size_t count, int chosen,
                        int scroll)
{
    const SxTheme *t = sx_ui_default_theme();
    const int rh = sx_ui_row_h(t);
    const int visible = sx_ui_list_visible(t, area);
    int k = snprintf(out + at, n - at, "list %s\n", title);
    at = (k > 0) ? SDL_min(n - 1u, at + (size_t)k) : at;
    for (size_t i = 0; i < count && at + 1u < n; i++)
    {
        const int shown = (int)i - scroll;
        char where[32] = "-";
        if (shown >= 0 && shown < visible)
        {
            (void)snprintf(where, sizeof where, "%d,%d", area.x - content.x + (area.w / 2),
                           area.y - content.y + rh + (shown * rh) + (rh / 2));
        }
        k = snprintf(out + at, n - at, "  %s%s %s\n", ((int)i == chosen) ? "> " : "  ", where,
                     rows[i]);
        at = (k > 0) ? SDL_min(n - 1u, at + (size_t)k) : at;
    }
    return at;
}

size_t sx_files_read(const SxFiles *f, SxRect content, SxRect origin, char *out, size_t n)
{
    if (out == NULL || n == 0)
    {
        return 0;
    }
    out[0] = '\0';
    if (f == NULL)
    {
        return 0;
    }
    SxRect ur;
    SxRect fr;
    SxRect ir;
    sx_files_layout(content, &ur, &fr, &ir);
    size_t at = read_list(out, n, 0, origin, ur, "Users", f->user_rows, f->user_count,
                          f->user_sel, f->user_scroll);
    at = read_list(out, n, at, origin, fr, (f->user_sel >= 0) ? f->users[f->user_sel] : "Files",
                   f->file_rows, f->file_count, f->file_sel, f->file_scroll);
    if (f->file_count == 0 && at + 1u < n)
    {
        const int k = snprintf(out + at, n - at, "  (%s)\n",
                               (f->user_sel < 0) ? "choose a user" : f->files_note);
        at = (k > 0) ? SDL_min(n - 1u, at + (size_t)k) : at;
    }
    int k = snprintf(out + at, n - at, "panel Details\n");
    at = (k > 0) ? SDL_min(n - 1u, at + (size_t)k) : at;
    for (size_t i = 0; i < f->info_count && at + 1u < n; i++)
    {
        k = snprintf(out + at, n - at, "  %s\n", f->info_rows[i]);
        at = (k > 0) ? SDL_min(n - 1u, at + (size_t)k) : at;
    }
    return at;
}

/* A list's first shown row after the wheel: 3 rows a step, kept between the top and the row
 * that shows the last one at the bottom. */
static int wheel_scroll(SxRect area, int scroll, size_t count, int steps)
{
    const int visible = sx_ui_list_visible(sx_ui_default_theme(), area);
    const int last = SDL_max(0, (int)count - visible);
    return SDL_clamp(scroll - (steps * 3), 0, last);
}

void sx_files_wheel(SxFiles *f, SxRect content, int x, int y, int steps)
{
    if (f == NULL || steps == 0)
    {
        return;
    }
    SxRect ur;
    SxRect fr;
    SxRect ir;
    sx_files_layout(content, &ur, &fr, &ir);
    if (x >= ur.x && x < ur.x + ur.w && y >= ur.y && y < ur.y + ur.h)
    {
        f->user_scroll = wheel_scroll(ur, f->user_scroll, f->user_count, steps);
    }
    else if (x >= fr.x && x < fr.x + fr.w && y >= fr.y && y < fr.y + fr.h)
    {
        f->file_scroll = wheel_scroll(fr, f->file_scroll, f->file_count, steps);
    }
}
