/*
 * users_tool.c - "Users", SYSTEM's tool for the users (users_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "users_tool.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "editdialogs.h"
#include "mon_command.h"
#include "mon_command_line.h"
#include "mon_config.h"
#include "wincalls.h"

#define PRINTED_MAX 1024 /* what one command printed; the user commands print one line at most */
#define LINE_MAX    96   /* the command line made from the fields */
#define NAME_MAX    32   /* a user name: SINTRAN III takes 16 characters (CREATE-USER) */

struct SxUsersDoor
{
    SxRunner *runner;
    SxConsole *con;
    SxSession *session;
    /* What ndmonlib wrote to the session's console during the last command. Written on the
     * kernel thread (console_out), read on the tool's thread after sx_kernel_call came back. */
    char printed[PRINTED_MAX];
    size_t printed_len;
};

/* ---- the door: a session of the tool's own ---- */

/* Every text written to the tool's console is kept too (sx_console_set_output). On the writer's
 * thread with the console's lock held: no waiting, no console calls. */
static void console_out(void *ctx, const char *text, size_t len)
{
    SxUsersDoor *d = ctx;
    const size_t room = sizeof d->printed - 1 - d->printed_len;
    const size_t n = (len < room) ? len : room;
    memcpy(d->printed + d->printed_len, text, n);
    d->printed_len += n;
    d->printed[d->printed_len] = '\0';
}

SxUsersDoor *sx_users_door_open(SxRunner *r, const char *user, uint32_t login)
{
    if (r == NULL || user == NULL)
    {
        return NULL;
    }
    SxUsersDoor *d = SDL_calloc(1, sizeof *d);
    if (d == NULL)
    {
        return NULL;
    }
    d->runner = r;
    d->con = sx_console_create();
    if (d->con != NULL)
    {
        sx_console_set_output(d->con, console_out, d);
        d->session = sx_session_create_plain(r, d->con, user, login);
    }
    if (d->session == NULL)
    {
        sx_users_door_close(d);
        return NULL;
    }
    return d;
}

void sx_users_door_close(SxUsersDoor *d)
{
    if (d == NULL)
    {
        return;
    }
    if (d->session != NULL)
    {
        sx_session_destroy(d->runner, d->session);
    }
    if (d->con != NULL)
    {
        sx_console_set_output(d->con, NULL, NULL);
        sx_console_destroy(d->con);
    }
    SDL_free(d);
}

/* ---- the actions ---- */

/* The printed text on one line: CR and LF runs become one space, blanks at the ends cut. */
static void one_line(const char *in, char *out, size_t n)
{
    size_t used = 0;
    bool blank = true; /* no space at the start, none twice */
    for (const char *p = in; *p != '\0' && used + 1 < n; p++)
    {
        const char ch = (*p == '\r' || *p == '\n') ? ' ' : *p;
        if (ch == ' ' && blank)
        {
            continue;
        }
        blank = (ch == ' ');
        out[used++] = ch;
    }
    while (used > 0 && out[used - 1] == ' ')
    {
        used--;
    }
    out[used] = '\0';
}

/* A field's text may become one parameter of a command line: not empty, no separator (comma,
 * space), no control character. The commands themselves judge the rest. */
static bool one_parameter(const char *text)
{
    if (text == NULL || text[0] == '\0')
    {
        return false;
    }
    for (const char *p = text; *p != '\0'; p++)
    {
        if (*p == ',' || *p == ' ' || (unsigned char)*p < 040u || *p == 0177)
        {
            return false;
        }
    }
    return true;
}

/* Type the line through ndmonlib's command list, as the @ prompt does; what it printed or why it
 * did not run goes into why. 0 when it was carried out and printed nothing (the user commands
 * print nothing when they are done, lane 2 2026-12-03); -1 otherwise. */
static int run_line(SxUsersDoor *d, const char *line, char *why, size_t whyn)
{
    MonCommandStep step;
    memset(&step, 0, sizeof step);
    d->printed_len = 0;
    d->printed[0] = '\0';
    const int rc = sx_session_line_begin(d->runner, d->session, line, &step);
    if (rc == MON_COMMAND_ASK)
    {
        /* Every parameter was given; a question means the line was not taken as meant. */
        char prompt[64];
        one_line((step.prompt != NULL) ? step.prompt : "", prompt, sizeof prompt);
        (void)sx_session_line_answer(d->runner, d->session, NULL, &step);
        (void)snprintf(why, whyn, "%s: not done: it asked %s", line, prompt);
        return -1;
    }
    if (rc == MON_COMMAND_NOT_SUPPORTED)
    {
        (void)snprintf(why, whyn, "%s: not done: %s", line, step.why);
        return -1;
    }
    if (rc != MON_COMMAND_DONE)
    {
        (void)snprintf(why, whyn, "%s: not done: ndmonlib answered %d", line, rc);
        return -1;
    }
    one_line(d->printed, why, whyn);
    return (why[0] == '\0') ? 0 : -1;
}

int sx_users_door_line(SxUsersDoor *d, const char *line, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (d == NULL || line == NULL)
    {
        (void)snprintf(why, whyn, "no session for the commands");
        return -1;
    }
    return run_line(d, line, why, whyn);
}

int sx_users_act(SxUsersDoor *d, SxUsersAction a, const char *name, const char *pages,
                 bool asked, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (d == NULL)
    {
        (void)snprintf(why, whyn, "no session for the commands");
        return -1;
    }
    if (!one_parameter(name))
    {
        (void)snprintf(why, whyn, "Type a user name: letters, digits and -, no spaces or commas.");
        return -1;
    }
    char upper[NAME_MAX];
    (void)snprintf(upper, sizeof upper, "%s", name);
    for (char *p = upper; *p != '\0'; p++)
    {
        *p = (char)SDL_toupper((unsigned char)*p);
    }
    char line[LINE_MAX];
    switch (a)
    {
    case SX_USERS_CREATE:
        (void)snprintf(line, sizeof line, "CREATE-USER %s", name);
        if (run_line(d, line, why, whyn) != 0)
        {
            return -1;
        }
        (void)snprintf(why, whyn, "User %s created.", upper);
        return 0;
    case SX_USERS_DELETE:
        if (!asked)
        {
            (void)snprintf(why, whyn, "Delete user %s? Its entry and its empty folder go.", upper);
            return SX_USERS_ASK;
        }
        (void)snprintf(line, sizeof line, "DELETE-USER %s", name);
        if (run_line(d, line, why, whyn) != 0)
        {
            return -1;
        }
        (void)snprintf(why, whyn, "User %s deleted.", upper);
        return 0;
    case SX_USERS_GIVE:
        if (!one_parameter(pages))
        {
            (void)snprintf(why, whyn, "Type the number of pages to give, no spaces or commas.");
            return -1;
        }
        (void)snprintf(line, sizeof line, "GIVE-USER-SPACE %s,%s", name, pages);
        if (run_line(d, line, why, whyn) != 0)
        {
            return -1;
        }
        (void)snprintf(why, whyn, "User %s was given %s pages.", upper, pages);
        return 0;
    case SX_USERS_TAKE:
        if (!one_parameter(pages))
        {
            (void)snprintf(why, whyn, "Type the number of pages to take, no spaces or commas.");
            return -1;
        }
        (void)snprintf(line, sizeof line, "TAKE-USER-SPACE %s,%s", name, pages);
        if (run_line(d, line, why, whyn) != 0)
        {
            return -1;
        }
        (void)snprintf(why, whyn, "%s pages were taken from user %s.", pages, upper);
        return 0;
    case SX_USERS_CLEAR:
        if (!asked)
        {
            /* What happens, as measured on lane 2: the session of a user logged in goes on. */
            (void)snprintf(why, whyn,
                           "Clear the password of %s? %s then logs in with the name alone and "
                           "sets a new one with CHANGE-PASSWORD. A session already logged in goes "
                           "on.",
                           upper, upper);
            return SX_USERS_ASK;
        }
        (void)snprintf(line, sizeof line, "CLEAR-PASSWORD %s", name);
        if (run_line(d, line, why, whyn) != 0)
        {
            return -1;
        }
        (void)snprintf(why, whyn, "The password of %s is cleared.", upper);
        return 0;
    default:
        (void)snprintf(why, whyn, "an unknown action");
        return -1;
    }
}

/* ---- the list ---- */

/* A row and the list's heading: name, pages reserved, pages used. */
#define ROW_FORMAT "%-16.16s %14.14s %10.10s"

typedef struct
{
    char (*rows)[SX_USERS_ROW_MAX];
    size_t max;
    size_t n;
} RowsJob;

/* A number of pages, or "not set" when the user's record in USERS.JSON has no page counts
 * (ndmonlib mon_config_get_user_pages does not answer MON_USER_PAGES_KNOWN). */
static void pages_text(int known, int64_t pages, char *out, size_t n)
{
    if (known == 1)
    {
        (void)snprintf(out, n, "%lld", (long long)pages);
    }
    else
    {
        (void)snprintf(out, n, "not set");
    }
}

/* On the kernel thread: the users in slot order (LIST-USERS's order, ndmonlib
 * mon_command_line.c run_list_users), PACK-ONE's (directory 0) only. */
static int rows_call(void *arg)
{
    RowsJob *j = arg;
    char name[NAME_MAX];
    unsigned dir = 0;
    unsigned index = 0;
    for (unsigned slot = 0; slot <= 255u && j->n < j->max; slot++)
    {
        for (size_t k = 0; j->n < j->max && mon_config_get_user_at(k, name, sizeof name); k++)
        {
            if (!mon_config_get_user_index(name, &dir, &index) || dir != 0u || index != slot)
            {
                continue;
            }
            int64_t reserved = 0;
            int64_t used = 0;
            char rtext[24];
            char utext[24];
            /* Both counts from one read that never writes USERS.JSON; a user without both keys
             * shows "not set" in both, as ndmonlib does not know them. */
            const int known = mon_config_get_user_pages(name, &reserved, &used);
            pages_text(known == MON_USER_PAGES_KNOWN, reserved, rtext, sizeof rtext);
            pages_text(known == MON_USER_PAGES_KNOWN, used, utext, sizeof utext);
            for (char *p = name; *p != '\0'; p++)
            {
                *p = (char)SDL_toupper((unsigned char)*p);
            }
            (void)snprintf(j->rows[j->n], SX_USERS_ROW_MAX, ROW_FORMAT, name, rtext,
                           utext);
            j->n++;
        }
    }
    return 0;
}

size_t sx_users_rows(SxUsersDoor *d, char rows[][SX_USERS_ROW_MAX], size_t max)
{
    RowsJob j = {rows, max, 0};
    if (d == NULL || rows == NULL ||
        sx_session_kernel_call(d->runner, d->session, rows_call, &j, NULL) != 0)
    {
        return 0;
    }
    return j.n;
}

typedef struct
{
    int known;
    int64_t pages;
} DirJob;

/* On the kernel thread: the directory's unreserved pages. */
static int dir_call(void *arg)
{
    DirJob *j = arg;
    j->known = mon_config_get_unreserved_pages(&j->pages);
    return 0;
}

void sx_users_directory_line(SxUsersDoor *d, char *out, size_t n)
{
    if (out == NULL || n == 0)
    {
        return;
    }
    DirJob j = {0, 0};
    if (d == NULL || sx_session_kernel_call(d->runner, d->session, dir_call, &j, NULL) != 0)
    {
        (void)snprintf(out, n, "Free pages of the directory: not read");
        return;
    }
    if (j.known == 1)
    {
        (void)snprintf(out, n, "Free pages of the directory: %lld",
                       (long long)j.pages);
    }
    else
    {
        (void)snprintf(out, n, "Free pages of the directory: not set");
    }
}

void sx_users_row_name(const char *row, char *name, size_t n)
{
    if (name == NULL || n == 0)
    {
        return;
    }
    const size_t len = (row != NULL) ? strcspn(row, " ") : 0;
    (void)snprintf(name, n, "%.*s", (int)len, (row != NULL) ? row : "");
}

/* ---- the window ---- */

// clang-format off
enum
{
    LIST_CHARS = 48, /* a row: 16 + 14 + 10 and the spaces (ROW_FORMAT) */
    LIST_ROWS = 8,
    NOTE_ROWS = 2,   /* the note wraps over this many rows */
    NAME_CHARS = 16, PAGES_CHARS = 8,
    ROWS_MAX = 256,
    REFRESH_MS = 2000
};
// clang-format on

/* The buttons: their texts, actions and rows. SINTRAN's CREATE-USER takes a name only
 * (ND-60.128.5 page 68; lane 2, nd-lang docs/measurements/sintran-command-lines-2026-12-02.md:
 * the new user has 0 of 0 pages, more parameters are passed over); pages are given with
 * GIVE-USER-SPACE and taken with TAKE-USER-SPACE (BUGS S69). So Create, Delete and Clear password
 * stand on the name's row (row 0), Give space and Take space on the pages' row (row 1). The
 * order here is also the User menu's. */
static const struct
{
    const char *text;
    SxUsersAction action;
    int row;
} BUTTONS[] = {{"Create", SX_USERS_CREATE, 0},
               {"Delete", SX_USERS_DELETE, 0},
               {"Give space", SX_USERS_GIVE, 1},
               {"Take space", SX_USERS_TAKE, 1},
               {"Clear password", SX_USERS_CLEAR, 0}};
#define BUTTON_COUNT (sizeof BUTTONS / sizeof BUTTONS[0])

typedef struct
{
    SxCalls c;
    SxRunner *runner;
    SxUsersDoor *door;
    uint32_t window;
    uint32_t bar;                     /* the menu bar: File and User */
    uint32_t close_item;              /* File, Close: as the close box */
    uint32_t menu_item[BUTTON_COUNT]; /* User: one item a button, the same action */
    uint32_t list;
    uint32_t name;
    uint32_t pages;
    uint32_t button[BUTTON_COUNT];
    uint32_t note;
    uint32_t directory; /* the directory line (sx_users_directory_line) */
    char dir_text[96];  /* what it shows */
    char rows[ROWS_MAX][SX_USERS_ROW_MAX];
    size_t row_count;
} Tool;

/* Put the rows in the list again when they changed. */
static void refresh(Tool *t)
{
    static char rows[ROWS_MAX][SX_USERS_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_users_rows(t->door, rows, ROWS_MAX);
    char dir[sizeof t->dir_text];
    sx_users_directory_line(t->door, dir, sizeof dir);
    if (strcmp(dir, t->dir_text) != 0) /* only a change is sent to the window */
    {
        memcpy(t->dir_text, dir, sizeof dir);
        sx_calls_set_text(&t->c, t->directory, dir);
    }
    if (n == t->row_count && memcmp(rows, t->rows, n * sizeof rows[0]) == 0)
    {
        return;
    }
    memcpy(t->rows, rows, n * sizeof rows[0]);
    t->row_count = n;
    sx_calls_clear_rows(&t->c, t->list);
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->list, rows[i]);
    }
}

/* A row was chosen: its name into the name field. */
static void choose(Tool *t, uint32_t row)
{
    if (row < t->row_count)
    {
        char name[NAME_MAX];
        sx_users_row_name(t->rows[row], name, sizeof name);
        sx_calls_set_text(&t->c, t->name, name);
    }
}

/* A button's action on the fields; Delete asks first. */
static void act(Tool *t, SxUsersAction a)
{
    char name[NAME_MAX] = "";
    char pages[24] = "";
    char why[512] = "";
    sx_calls_get_text(&t->c, t->name, name, sizeof name);
    sx_calls_get_text(&t->c, t->pages, pages, sizeof pages);
    int rc = sx_users_act(t->door, a, name, pages, false, why, sizeof why);
    if (rc == SX_USERS_ASK)
    {
        const bool clear = a == SX_USERS_CLEAR;
        static const char *const ASK_DELETE[3] = {"Delete", "Cancel", NULL};
        static const char *const ASK_CLEAR[3] = {"Clear", "Cancel", NULL};
        if (sx_dlg_ask(&t->c, clear ? "Clear a password" : "Delete a user", why,
                       clear ? ASK_CLEAR : ASK_DELETE) == 0)
        {
            (void)sx_users_act(t->door, a, name, pages, true, why, sizeof why);
        }
        else
        {
            (void)snprintf(why, sizeof why, clear ? "User %s: password not cleared."
                                                  : "User %s: not deleted.",
                           name);
        }
    }
    /* The list first, then the note: the note's change says the action is done, so whoever
     * waits on it (the MCP step tools, mcp_steps.c wait_note) finds the list already new. */
    refresh(t);
    sx_calls_set_text(&t->c, t->note, why);
}

/* Make the window; false when a part of it was refused. */
/* The menu bar: File (Close) and User (an item for each button, in the buttons' order). */
static bool make_menus(Tool *t)
{
    static const SxRect NONE = {0, 0, 0, 0};
    t->bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "File");
    const uint32_t user = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "User");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    bool ok = t->bar != 0 && file != 0 && user != 0 && t->close_item != 0;
    for (size_t i = 0; i < BUTTON_COUNT; i++)
    {
        t->menu_item[i] = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, user, NONE, BUTTONS[i].text);
        ok = ok && t->menu_item[i] != 0;
    }
    /* make_window placed everything one row down for it */
    return ok && (int)sx_calls_get(&t->c, t->bar, SX_WIN_PROP_H) == sx_calls_row_h();
}

static bool make_window(Tool *t)
{
    /* Every size from the texts (wincalls.h layout). */
    const int m = SX_CALLS_MARGIN;
    const int gap = SX_CALLS_GAP;
    const int rh = sx_calls_row_h();
    const int list_w = sx_calls_list_w(LIST_CHARS);
    /* Two rows, each a label, a field and its buttons (BUTTONS, row). Both labels are given the
     * width of the wider one so the fields line up. The window is as wide as the wider of the
     * list and the two rows, so nothing is cut at the right edge (test_layout tools_fit). */
    static const char NAME_TEXT[] = "Name:";
    static const char PAGES_TEXT[] = "Pages to give or take:";
    const int name_lw = sx_calls_label_w(NAME_TEXT);
    const int pages_lw = sx_calls_label_w(PAGES_TEXT);
    const int label_w = name_lw > pages_lw ? name_lw : pages_lw;
    const int field_x = m + label_w + gap;
    const int name_w = sx_calls_list_w(NAME_CHARS);
    const int pages_w = sx_calls_list_w(PAGES_CHARS);
    int row_w[2] = {field_x + name_w + (3 * gap), field_x + pages_w + (3 * gap)};
    for (size_t i = 0; i < BUTTON_COUNT; i++)
    {
        row_w[BUTTONS[i].row] += sx_calls_button_w(BUTTONS[i].text) + gap;
    }
    int content_w = list_w + (2 * m);
    for (int i = 0; i < 2; i++)
    {
        content_w = row_w[i] - gap + m > content_w ? row_w[i] - gap + m : content_w;
    }
    const int win_w = content_w;
    /* The menu bar lies along the top of the content (window-call-design.md, Menus); a bar made
     * with height 0 is one row high (wincall.c), so everything else starts one row lower. */
    const int head_y = rh + m;
    const int list_y = head_y + rh;
    const int list_h = (LIST_ROWS * rh) + 2;
    const int dir_y = list_y + list_h + 4;
    const int fields_y = dir_y + rh + gap + 4;
    const int pages_y = fields_y + SX_CALLS_LINE;
    const int note_y = pages_y + SX_CALLS_LINE + 4;
    const int win_h = note_y + (NOTE_ROWS * rh) + m;
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Users");
    if (t->window == 0 || !make_menus(t))
    {
        return false;
    }
    char heading[SX_USERS_ROW_MAX];
    (void)snprintf(heading, sizeof heading, ROW_FORMAT, "Name", "Reserved pages", "Used pages");
    /* The heading lines up with the rows: the list's frame and padding before them. */
    const uint32_t head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                          (SxRect){m + 7, head_y, 0, 0}, heading);
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){m, list_y, list_w, list_h},
                              "");
    t->directory = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                   (SxRect){m, dir_y, win_w - (2 * m), rh}, "");
    const uint32_t name_label = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                                (SxRect){m, fields_y + 4, 0, 0}, NAME_TEXT);
    t->name = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                              (SxRect){field_x, fields_y, name_w, 0}, "");
    const uint32_t pages_label = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                                 (SxRect){m, pages_y + 4, 0, 0}, PAGES_TEXT);
    t->pages = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                               (SxRect){field_x, pages_y, pages_w, 0}, "");
    int x[2] = {field_x + name_w + (3 * gap), field_x + pages_w + (3 * gap)};
    const int row_y[2] = {fields_y, pages_y};
    for (size_t i = 0; i < BUTTON_COUNT; i++)
    {
        const int row = BUTTONS[i].row;
        t->button[i] = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                       (SxRect){x[row], row_y[row], 0, 0}, BUTTONS[i].text);
        x[row] += sx_calls_button_w(BUTTONS[i].text) + gap;
    }
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, win_w - (2 * m), NOTE_ROWS * rh},
                              "Choose a user or type a name. The commands are SINTRAN's.");
    bool ok = t->window != 0 && head != 0 && t->list != 0 && name_label != 0 && t->name != 0 &&
              pages_label != 0 && t->pages != 0 && t->note != 0 && t->directory != 0;
    for (size_t i = 0; i < BUTTON_COUNT; i++)
    {
        ok = ok && t->button[i] != 0;
    }
    return ok;
}

static void tool_loop(Tool *t)
{
    if (!make_window(t))
    {
        return; /* refused; what was made is released with the program */
    }
    refresh(t);
    sx_calls_timer(&t->c, REFRESH_MS); /* users made at the @ prompt show up too */
    SxCallsEvent ev;
    while (sx_calls_wait(&t->c, &ev)) /* false: the program is being stopped */
    {
        /* A timer's event names no window (wincall.c run_timers): it is let through. */
        if (ev.window != t->window && ev.kind != SX_WIN_EV_TIMER)
        {
            continue;
        }
        if (ev.kind == SX_WIN_EV_CLOSE ||
            (ev.kind == SX_WIN_EV_CLICK && ev.element == t->close_item))
        {
            break;
        }
        if (ev.kind == SX_WIN_EV_TIMER)
        {
            refresh(t);
        }
        else if ((ev.kind == SX_WIN_EV_VALUE || ev.kind == SX_WIN_EV_ROW) && ev.element == t->list)
        {
            choose(t, ev.value);
        }
        else if (ev.kind == SX_WIN_EV_ENTER && ev.element == t->pages)
        {
            act(t, SX_USERS_GIVE);
        }
        for (size_t i = 0; ev.kind == SX_WIN_EV_CLICK && i < BUTTON_COUNT; i++)
        {
            if (ev.element == t->button[i] || ev.element == t->menu_item[i])
            {
                act(t, BUTTONS[i].action);
            }
        }
    }
    sx_calls_close(&t->c, t->window);
}

static void tool_destroy(void *program)
{
    Tool *t = program;
    if (t != NULL)
    {
        sx_users_door_close(t->door);
        SDL_free(t);
    }
}

static void *tool_create(SxProgram *p, void *host)
{
    SxRunner *r = host;
    Tool *t = (r != NULL) ? SDL_calloc(1, sizeof *t) : NULL;
    if (t == NULL)
    {
        return NULL;
    }
    t->runner = r;
    t->door = sx_users_door_open(r, p->user, p->session);
    if (t->door == NULL)
    {
        tool_destroy(t);
        return NULL;
    }
    return t;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Users";
    t->c.box_flags = SX_WIN_FLAG_SYSTEM; /* its question in the system's box, with its band */
    tool_loop(t);
}

const SxNativeProgram *sx_users_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Users",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = true, /* it changes the whole system */
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
