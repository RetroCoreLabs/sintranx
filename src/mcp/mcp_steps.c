/*
 * mcp_steps.c - MCP tools made of a person's steps on the desktop's windows (see mcp_steps.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The places come from window_read (main.c window_read, wincall.c sx_win_read, files.c
 * sx_files_read): a program window gives `kind x,y,w,h<flags> "text"` a line, in its content's
 * pixels; a list line carries "top T row_h H" (the first row shown and a row's height); the
 * file browser gives every shown row's click point; the page gives its fields' and buttons'
 * click points in desktop pixels. A wait for a window to change looks again every 20 ms for at
 * most STEP_WAIT_MS: the program behind a window works on its own thread, so its answer comes a
 * little after the click.
 */
#include "mcp_steps.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#define STEP_WAIT_MS 10000u
#define READ_MAX 65536u
#define FIELD_MAX 256u

typedef struct
{
    int x, y, w, h;
    long top;   /* a list: the first row shown; -1 none given */
    int row_h;  /* a list: a row's height; 0 none given */
    char text[FIELD_MAX];
    const char *after; /* the read's text after this element's line (rows, field text) */
} Element;

static const char *arg(const cJSON *args, const char *name)
{
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(args, name);
    return cJSON_IsString(a) ? a->valuestring : "";
}

/* One window_act step. */
static int act(const SxMcpHost *h, const char *action, const char *window, const char *text,
               const char *const *keys, size_t nkeys, int x, int y, int clicks, char *out,
               size_t outn)
{
    const int nums[4] = {x, y, clicks, 1};
    if (h->window_act == NULL)
    {
        (void)snprintf(out, outn, "the window tools are not available");
        return -1;
    }
    return h->window_act(h->ctx, action, window, text, keys, nkeys, nums, out, outn);
}

static int read_window(const SxMcpHost *h, const char *window, char *out, size_t outn)
{
    return act(h, "read", window, "", NULL, 0, 0, 0, 1, out, outn);
}

static int click(const SxMcpHost *h, const char *window, int x, int y, int clicks)
{
    char said[256];
    return act(h, "click", window, "", NULL, 0, x, y, clicks, said, sizeof said);
}

/* The label of an element matches: the same text, or a menu item's text that starts with it
 * and goes on with two blanks (the item's key: "Open     Ctrl+O"). */
static bool label_is(const char *text, const char *label)
{
    const size_t n = strlen(label);
    return strcmp(text, label) == 0 ||
           (strncmp(text, label, n) == 0 && text[n] == ' ' && text[n + 1] == ' ');
}

/* The first element of a kind (and a label, NULL any) in a program window's read. */
static bool find(const char *read, const char *kind, const char *label, Element *e)
{
    const size_t kn = strlen(kind);
    for (const char *line = read; line != NULL && *line != '\0';)
    {
        const char *end = strchr(line, '\n');
        const size_t len = (end != NULL) ? (size_t)(end - line) : strlen(line);
        if (len > kn && strncmp(line, kind, kn) == 0 && line[kn] == ' ')
        {
            char one[FIELD_MAX + 128];
            (void)snprintf(one, sizeof one, "%.*s", (int)SDL_min(len, sizeof one - 1u), line);
            const char *q1 = strchr(one, '"');
            const char *q2 = strrchr(one, '"');
            if (q1 != NULL && q2 != NULL && q2 > q1 &&
                sscanf(one + kn + 1, "%d,%d,%d,%d", &e->x, &e->y, &e->w, &e->h) == 4)
            {
                (void)snprintf(e->text, sizeof e->text, "%.*s", (int)(q2 - q1 - 1), q1 + 1);
                const char *top = strstr(one, " top ");
                const char *rh = strstr(one, " row_h ");
                e->top = (top != NULL && top < q1) ? strtol(top + 5, NULL, 10) : -1;
                e->row_h = (rh != NULL && rh < q1) ? (int)strtol(rh + 7, NULL, 10) : 0;
                e->after = (end != NULL) ? end + 1 : line + len;
                if (label == NULL || label_is(e->text, label))
                {
                    return true;
                }
            }
        }
        line = (end != NULL) ? end + 1 : NULL;
    }
    return false;
}

/* The text of a field as the read gives it (its "  | " line). */
static void field_text(const Element *e, char *out, size_t n)
{
    out[0] = '\0';
    const char *bar = strstr(e->after, "  | ");
    const char *next_el = e->after;
    while (*next_el == ' ')
    {
        const char *nl = strchr(next_el, '\n');
        if (nl == NULL)
        {
            break;
        }
        next_el = nl + 1;
    }
    if (bar != NULL && bar < next_el)
    {
        const char *nl = strchr(bar + 4, '\n');
        const size_t len = (nl != NULL) ? (size_t)(nl - (bar + 4)) : strlen(bar + 4);
        (void)snprintf(out, n, "%.*s", (int)len, bar + 4);
    }
}

/* A click in a field, its text taken away with End and Backspace, then the new text typed. */
static int set_field(const SxMcpHost *h, const char *window, const Element *e, const char *text,
                     char *out, size_t outn)
{
    char now[FIELD_MAX];
    field_text(e, now, sizeof now);
    if (click(h, window, e->x + 4, e->y + (e->h / 2), 1) != 0)
    {
        (void)snprintf(out, outn, "the field at %d,%d could not be clicked", e->x, e->y);
        return -1;
    }
    const char *keys[FIELD_MAX + 1];
    size_t nk = 0;
    keys[nk++] = "End";
    for (size_t i = 0; now[i] != '\0' && nk < FIELD_MAX; i++)
    {
        keys[nk++] = "Backspace";
    }
    for (size_t from = 0; from < nk; from += 64)
    {
        if (act(h, "type", window, "", keys + from, SDL_min(nk - from, 64u), 0, 0, 1, out, outn) !=
            0)
        {
            return -1;
        }
    }
    return (text[0] != '\0') ? act(h, "type", window, text, NULL, 0, 0, 0, 1, out, outn) : 0;
}

/* The id (as text) of the shown window whose title is title, or ends with ": " title when
 * suffix is set; false when there is none. */
static bool window_titled(const SxMcpHost *h, const char *title, bool suffix, char *id, size_t n)
{
    static char list[8192];
    bool found = false;
    if (h->window_list == NULL || h->window_list(h->ctx, list, sizeof list) != 0)
    {
        return false;
    }
    for (char *line = list; line != NULL && *line != '\0';)
    {
        char *end = strchr(line, '\n');
        if (end != NULL)
        {
            *end = '\0';
        }
        const char *sp = strchr(line, ' ');
        if (sp != NULL)
        {
            const char *t = sp + 1;
            const size_t tl = strlen(t);
            const size_t want = strlen(title);
            /* suffix: the title holds it anywhere (a question box "<program>: <question>", the
             * browser "Files - <user>"); otherwise the title itself, or it and " - " and the
             * file the window has open ("Text editor - (SYSTEM)A:SYMB"). */
            const bool hit = strcmp(t, title) == 0 || (suffix && strstr(t, title) != NULL) ||
                             (!suffix && tl > want + 3u && strncmp(t, title, want) == 0 &&
                              strncmp(t + want, " - ", 3) == 0 && strstr(t + want, ": ") == NULL);
            if (hit)
            {
                /* The last match: the list is front last, so the one in front. */
                (void)snprintf(id, n, "%.*s", (int)(sp - line), line);
                found = true;
            }
        }
        line = (end != NULL) ? end + 1 : NULL;
    }
    return found;
}

/* A window of the title shown within the wait (or gone, when there is false). */
static bool wait_window(const SxMcpHost *h, const char *title, bool suffix, bool there, char *id,
                        size_t n)
{
    const Uint64 end = SDL_GetTicks() + STEP_WAIT_MS;
    char dummy[32];
    for (;;)
    {
        if (window_titled(h, title, suffix, (id != NULL) ? id : dummy,
                          (id != NULL) ? n : sizeof dummy) == there)
        {
            return true;
        }
        if (SDL_GetTicks() > end)
        {
            return false;
        }
        SDL_Delay(20);
    }
}

/* The tool's window: shown, or opened through the start menu row as a person does. */
static int tool_window(const SxMcpHost *h, const char *title, const char *row, char *id,
                       size_t n, char *out, size_t outn)
{
    if (window_titled(h, title, false, id, n))
    {
        return 0;
    }
    if (h->menu_open == NULL || h->menu_open(h->ctx, row, out, outn) != 0)
    {
        return -1;
    }
    if (!wait_window(h, title, false, true, id, n))
    {
        (void)snprintf(out, outn, "%s: the window did not come", row);
        return -1;
    }
    return 0;
}

/* The last label of a window (the tools' note line). */
static void last_label(const char *read, char *out, size_t n)
{
    out[0] = '\0';
    Element e;
    const char *from = read;
    while (find(from, "label", NULL, &e))
    {
        (void)snprintf(out, n, "%s", e.text);
        from = e.after;
    }
}

/* Every label of a window (a question or refusal box's text), in order, a blank between. */
static void all_labels(const char *read, char *out, size_t n)
{
    size_t at = 0;
    out[0] = '\0';
    Element e;
    const char *from = read;
    while (find(from, "label", NULL, &e) && at + 2u < n)
    {
        const int k = snprintf(out + at, n - at, "%s%s", (at > 0) ? " " : "", e.text);
        at = (k > 0) ? SDL_min(n - 1u, at + (size_t)k) : at;
        from = e.after;
    }
}

/* Wait until the window's last label is no longer before; out gets the new one. */
static int wait_note(const SxMcpHost *h, const char *window, const char *before, char *out,
                     size_t outn)
{
    static char read[READ_MAX];
    const Uint64 end = SDL_GetTicks() + STEP_WAIT_MS;
    for (;;)
    {
        if (read_window(h, window, read, sizeof read) != 0)
        {
            (void)snprintf(out, outn, "%s", read);
            return -1;
        }
        last_label(read, out, outn);
        if (strcmp(out, before) != 0)
        {
            return 0;
        }
        if (SDL_GetTicks() > end)
        {
            (void)snprintf(out, outn, "the window said nothing new within %u ms", STEP_WAIT_MS);
            return -1;
        }
        SDL_Delay(20);
    }
}

/* Click the button (or menu item) of a label; false when the window has none. */
static int press(const SxMcpHost *h, const char *window, const char *read, const char *kind,
                 const char *label, char *out, size_t outn)
{
    Element e;
    if (!find(read, kind, label, &e))
    {
        (void)snprintf(out, outn, "%s has no %s %s", window, kind, label);
        return -1;
    }
    return click(h, window, e.x + (e.w / 2), e.y + (e.h / 2), 1);
}

/* A menu item: its menu opened by a click on its title, then the item clicked. */
static int menu_item(const SxMcpHost *h, const char *window, const char *menu, const char *item,
                     char *out, size_t outn)
{
    static char read[READ_MAX];
    if (read_window(h, window, read, sizeof read) != 0 ||
        press(h, window, read, "menu", menu, out, outn) != 0)
    {
        return -1;
    }
    if (read_window(h, window, read, sizeof read) != 0)
    {
        return -1;
    }
    return press(h, window, read, "item", item, out, outn);
}

/* ---- a list row chosen: scrolled into view with the wheel, then clicked ---- */

/* The index of the first row of the list whose text (blanks and "> " taken off) starts with
 * want followed by a blank or the end; -1 none. */
static long row_index(const Element *list, const char *want)
{
    long i = 0;
    const size_t n = strlen(want);
    for (const char *line = list->after; line != NULL && line[0] == ' ' && line[1] == ' ';)
    {
        const char *t = line + 2;
        t += (t[0] == '>' && t[1] == ' ') ? 2 : ((t[0] == ' ' && t[1] == ' ') ? 2 : 0);
        if (strncasecmp(t, want, n) == 0 && (t[n] == ' ' || t[n] == '\n' || t[n] == '\0'))
        {
            return i;
        }
        i++;
        const char *nl = strchr(line, '\n');
        line = (nl != NULL) ? nl + 1 : NULL;
    }
    return -1;
}

/* Choose row want of the list number nth (0 the first list) of a program window. */
static int choose_row(const SxMcpHost *h, const char *window, int nth, const char *want,
                      char *out, size_t outn)
{
    static char read[READ_MAX];
    for (int tries = 0; tries < 400; tries++)
    {
        if (read_window(h, window, read, sizeof read) != 0)
        {
            (void)snprintf(out, outn, "%s", read);
            return -1;
        }
        Element e;
        const char *from = read;
        bool found = false;
        for (int i = 0; i <= nth; i++)
        {
            found = find(from, "list", NULL, &e);
            if (!found)
            {
                break;
            }
            from = e.after;
        }
        if (!found || e.top < 0 || e.row_h <= 0)
        {
            (void)snprintf(out, outn, "%s has no list %d with its rows' places", window, nth + 1);
            return -1;
        }
        const long row = row_index(&e, want);
        if (row < 0)
        {
            (void)snprintf(out, outn, "%s: no row %s in the list", window, want);
            return -1;
        }
        const long visible = e.h / e.row_h;
        if (row >= e.top && row < e.top + visible)
        {
            return click(h, window, e.x + 20, e.y + (int)((row - e.top) * e.row_h) + (e.row_h / 2),
                         1);
        }
        /* The wheel: above 0 towards the top. */
        const int steps = (row < e.top) ? 1 : -1;
        char said[128];
        if (act(h, "scroll", window, "", NULL, 0, e.x + 20, e.y + (e.h / 2), steps, said,
                sizeof said) != 0)
        {
            (void)snprintf(out, outn, "%s", said);
            return -1;
        }
    }
    (void)snprintf(out, outn, "%s: row %s could not be scrolled into view", window, want);
    return -1;
}

/* ---- the Users tool ---- */

static int users_fields(const SxMcpHost *h, const char *id, const char *name, const char *pages,
                        char *before, size_t bn, char *out, size_t outn)
{
    static char read[READ_MAX];
    if (read_window(h, id, read, sizeof read) != 0)
    {
        (void)snprintf(out, outn, "%s", read);
        return -1;
    }
    Element fname;
    Element fpages;
    if (!find(read, "field", NULL, &fname) || !find(fname.after, "field", NULL, &fpages))
    {
        (void)snprintf(out, outn, "Users: the Name and Pages fields are not there");
        return -1;
    }
    last_label(read, before, bn);
    if (set_field(h, id, &fname, name, out, outn) != 0 ||
        set_field(h, id, &fpages, pages, out, outn) != 0)
    {
        return -1;
    }
    return 0;
}

/* user_remove after the question box came, or with one already shown: answer it. */
static int answer_box(const SxMcpHost *h, const char *box, const char *answer, char *out,
                      size_t outn)
{
    static char read[READ_MAX];
    if (read_window(h, box, read, sizeof read) != 0)
    {
        (void)snprintf(out, outn, "%s", read);
        return -1;
    }
    if (answer[0] == '\0')
    {
        char question[READ_MAX / 16];
        all_labels(read, question, sizeof question);
        (void)snprintf(out, outn, "asking: %s", question);
        return 0;
    }
    char label[64];
    (void)snprintf(label, sizeof label, "%s", answer);
    label[0] = (char)SDL_toupper((unsigned char)label[0]);
    return press(h, box, read, "button", label, out, outn);
}

static int users_tool(const SxMcpHost *h, const char *n, const cJSON *args, char *out,
                      size_t outn)
{
    char id[32];
    char before[FIELD_MAX];
    const char *name = arg(args, "name");
    char box[32];
    if (strcmp(n, "user_remove") == 0 && window_titled(h, "Delete a user", true, box, sizeof box))
    {
        /* The Users window's note as it is before the answer: the tool writes its new note only
         * after the box has closed (users_tool.c act), so the step waits for the note to change
         * from this one, not from "" (an old note is not "", and was taken as the answer). */
        const bool users = window_titled(h, "Users", false, id, sizeof id);
        before[0] = '\0';
        if (users)
        {
            static char read[READ_MAX];
            if (read_window(h, id, read, sizeof read) == 0)
            {
                last_label(read, before, sizeof before);
            }
        }
        if (answer_box(h, box, arg(args, "answer"), out, outn) != 0)
        {
            return -1;
        }
        if (arg(args, "answer")[0] == '\0')
        {
            return 0; /* out: asking and the question */
        }
        (void)wait_window(h, "Delete a user", true, false, NULL, 0);
        return users ? wait_note(h, id, before, out, outn) : 0;
    }
    if (name[0] == '\0')
    {
        (void)snprintf(out, outn, "%s: name is needed", n);
        return -1;
    }
    if (tool_window(h, "Users", "Users", id, sizeof id, out, outn) != 0)
    {
        return -1;
    }
    const char *pages = (strcmp(n, "user_remove") == 0) ? "" : arg(args, "pages");
    if (strcmp(n, "user_set") == 0 && pages[0] == '\0')
    {
        (void)snprintf(out, outn, "user_set: pages is needed");
        return -1;
    }
    if (users_fields(h, id, name, pages, before, sizeof before, out, outn) != 0)
    {
        return -1;
    }
    static char read[READ_MAX];
    (void)read_window(h, id, read, sizeof read);
    const char *button = (strcmp(n, "user_add") == 0)      ? "Create"
                         : (strcmp(n, "user_remove") == 0) ? "Delete"
                                                           : "Give space";
    if (press(h, id, read, "button", button, out, outn) != 0)
    {
        return -1;
    }
    if (strcmp(n, "user_remove") == 0)
    {
        if (!wait_window(h, "Delete a user", true, true, box, sizeof box))
        {
            return wait_note(h, id, before, out, outn); /* refused before asking */
        }
        if (answer_box(h, box, arg(args, "answer"), out, outn) != 0)
        {
            return -1;
        }
        if (arg(args, "answer")[0] == '\0')
        {
            return 0;
        }
        (void)wait_window(h, "Delete a user", true, false, NULL, 0);
    }
    return wait_note(h, id, before, out, outn);
}

/* ---- the change-password page ---- */

/* The click point of a page line "kind x,y Label: ..." whose label starts with want. */
static bool page_point(const char *read, const char *kind, const char *want, int *x, int *y)
{
    const size_t kn = strlen(kind);
    for (const char *line = read; line != NULL && *line != '\0';)
    {
        const char *t = line + ((line[0] == '>' || line[0] == ' ') ? 2 : 0);
        int px = 0;
        int py = 0;
        int used = 0;
        if (strncmp(t, kind, kn) == 0 && sscanf(t + kn, " %d,%d %n", &px, &py, &used) == 2 &&
            strncmp(t + kn + used, want, strlen(want)) == 0)
        {
            *x = px;
            *y = py;
            return true;
        }
        const char *nl = strchr(line, '\n');
        line = (nl != NULL) ? nl + 1 : NULL;
    }
    return false;
}

static int password_change(const SxMcpHost *h, const cJSON *args, char *out, size_t outn)
{
    static char read[READ_MAX];
    if (read_window(h, "page", read, sizeof read) != 0 || strstr(read, "Change password") == NULL)
    {
        if (h->menu_open == NULL || h->menu_open(h->ctx, "Change password", out, outn) != 0)
        {
            return -1;
        }
        if (read_window(h, "page", read, sizeof read) != 0)
        {
            (void)snprintf(out, outn, "%s", read);
            return -1;
        }
    }
    const cJSON *cancel = cJSON_GetObjectItemCaseSensitive(args, "cancel");
    int x = 0;
    int y = 0;
    if (cJSON_IsTrue(cancel))
    {
        if (!page_point(read, "button", "Cancel", &x, &y) || click(h, "page", x, y, 1) != 0)
        {
            (void)snprintf(out, outn, "the page has no Cancel button");
            return -1;
        }
        (void)snprintf(out, outn, "cancelled");
        return 0;
    }
    const char *again = arg(args, "again");
    const char *const labels[3] = {"Old:", "New:", "Again:"};
    const char *const values[3] = {arg(args, "old"), arg(args, "new"),
                                   (again[0] != '\0') ? again : arg(args, "new")};
    for (size_t i = 0; i < 3u; i++)
    {
        if (!page_point(read, "field", labels[i], &x, &y) || click(h, "page", x, y, 1) != 0)
        {
            (void)snprintf(out, outn, "the page has no field %s", labels[i]);
            return -1;
        }
        /* The field's stars: one Backspace each, then the text. */
        char line[FIELD_MAX];
        line[0] = '\0';
        const char *at = strstr(read, labels[i]);
        size_t stars = 0;
        while (at != NULL && at[strlen(labels[i]) + 1u + stars] == '*')
        {
            stars++;
        }
        const char *keys[64];
        size_t nk = 0;
        keys[nk++] = "End";
        for (size_t s = 0; s < stars && nk < 64u; s++)
        {
            keys[nk++] = "Backspace";
        }
        if (act(h, "type", "page", "", keys, nk, 0, 0, 1, line, sizeof line) != 0 ||
            (values[i][0] != '\0' &&
             act(h, "type", "page", values[i], NULL, 0, 0, 0, 1, line, sizeof line) != 0))
        {
            (void)snprintf(out, outn, "%s", line);
            return -1;
        }
    }
    if (read_window(h, "page", read, sizeof read) != 0 ||
        !page_point(read, "button", "Change", &x, &y) || click(h, "page", x, y, 1) != 0)
    {
        (void)snprintf(out, outn, "the page has no Change button");
        return -1;
    }
    /* Gone: changed. Still there: its error line says why. */
    const Uint64 end = SDL_GetTicks() + STEP_WAIT_MS;
    for (;;)
    {
        if (read_window(h, "page", read, sizeof read) != 0 ||
            strstr(read, "Change password") == NULL)
        {
            (void)snprintf(out, outn, "changed");
            return 0;
        }
        const char *err = strstr(read, "error ");
        if (err != NULL)
        {
            const char *nl = strchr(err, '\n');
            (void)snprintf(out, outn, "refused: %.*s",
                           (int)((nl != NULL) ? (size_t)(nl - err - 6) : strlen(err + 6)),
                           err + 6);
            return -1;
        }
        if (SDL_GetTicks() > end)
        {
            (void)snprintf(out, outn, "the page neither went nor said why:\n%s", read);
            return -1;
        }
        SDL_Delay(20);
    }
}

/* ---- the file browser ---- */

/* The click point of a row of the browser's list titled list_title, by its text; *hidden when
 * the row is there but scrolled out of view ("-"). */
static bool files_point(const char *read, const char *list_title, const char *row, int *x, int *y,
                        int *list_x, int *list_y, bool *hidden)
{
    char head[FIELD_MAX];
    (void)snprintf(head, sizeof head, "list %s\n", list_title);
    const char *at = strstr(read, head);
    *hidden = false;
    if (at == NULL)
    {
        return false;
    }
    *list_x = -1;
    for (const char *line = at + strlen(head); line[0] == ' ';)
    {
        const char *t = line + 4; /* "  > " or "    " */
        const char *sp = strchr(t, ' ');
        const char *nl = strchr(line, '\n');
        if (sp != NULL)
        {
            int px = 0;
            int py = 0;
            const bool shown = sscanf(t, "%d,%d", &px, &py) == 2;
            if (shown && *list_x < 0)
            {
                *list_x = px;
                *list_y = py;
            }
            const size_t rl = (nl != NULL) ? (size_t)(nl - (sp + 1)) : strlen(sp + 1);
            if (rl == strlen(row) && strncasecmp(sp + 1, row, rl) == 0)
            {
                *hidden = !shown;
                *x = px;
                *y = py;
                return true;
            }
        }
        line = (nl != NULL) ? nl + 1 : "";
    }
    return false;
}

/* Click the row (scrolling the list into view first) of a browser list. */
static int files_click_row(const SxMcpHost *h, const char *id, const char *list_title,
                           const char *row, int clicks, char *out, size_t outn)
{
    static char read[READ_MAX];
    for (int tries = 0; tries < 400; tries++)
    {
        if (read_window(h, id, read, sizeof read) != 0)
        {
            (void)snprintf(out, outn, "%s", read);
            return -1;
        }
        int x = 0;
        int y = 0;
        int lx = -1;
        int ly = 0;
        bool hidden = false;
        if (!files_point(read, list_title, row, &x, &y, &lx, &ly, &hidden))
        {
            (void)snprintf(out, outn, "the file browser's list %s has no row %s", list_title, row);
            return -1;
        }
        if (!hidden)
        {
            return click(h, id, x, y, clicks);
        }
        char said[128];
        if (lx < 0 || act(h, "scroll", id, "", NULL, 0, lx, ly, -1, said, sizeof said) != 0)
        {
            (void)snprintf(out, outn, "the row %s cannot be scrolled into view", row);
            return -1;
        }
    }
    (void)snprintf(out, outn, "the row %s cannot be scrolled into view", row);
    return -1;
}

static int files_tool(const SxMcpHost *h, const char *n, const cJSON *args, char *out,
                      size_t outn)
{
    char id[32];
    const char *file = arg(args, "file");
    const char *user = arg(args, "user");
    if (file[0] == '\0')
    {
        (void)snprintf(out, outn, "%s: file is needed (NAME:TYPE)", n);
        return -1;
    }
    if (!window_titled(h, "Files - ", true, id, sizeof id))
    {
        if (h->menu_open == NULL || h->menu_open(h->ctx, "File browser", out, outn) != 0)
        {
            return -1;
        }
        if (!wait_window(h, "Files - ", true, true, id, sizeof id))
        {
            (void)snprintf(out, outn, "the file browser did not come");
            return -1;
        }
    }
    static char read[READ_MAX];
    if (user[0] != '\0')
    {
        if (files_click_row(h, id, "Users", user, 1, out, outn) != 0)
        {
            return -1;
        }
    }
    if (read_window(h, id, read, sizeof read) != 0)
    {
        (void)snprintf(out, outn, "%s", read);
        return -1;
    }
    /* The second list is titled by the chosen user. */
    const char *second = strstr(read, "list ");
    second = (second != NULL) ? strstr(second + 5, "\nlist ") : NULL;
    if (second == NULL)
    {
        (void)snprintf(out, outn, "the file browser has no file list");
        return -1;
    }
    char title[FIELD_MAX];
    const char *nl = strchr(second + 6, '\n');
    (void)snprintf(title, sizeof title, "%.*s",
                   (int)((nl != NULL) ? (size_t)(nl - (second + 6)) : strlen(second + 6)),
                   second + 6);
    if (user[0] != '\0' && strcasecmp(title, user) != 0)
    {
        (void)snprintf(out, outn, "the file browser shows %s, not %s", title, user);
        return -1;
    }
    char before[READ_MAX / 16];
    (void)h->window_list(h->ctx, before, sizeof before);
    const bool open = strcmp(n, "files_open") == 0;
    if (files_click_row(h, id, title, file, open ? 2 : 1, out, outn) != 0)
    {
        return -1;
    }
    if (open)
    {
        /* What the double click opened: the new window's title, when one came. */
        const Uint64 end = SDL_GetTicks() + STEP_WAIT_MS;
        static char now[READ_MAX / 16];
        while (SDL_GetTicks() <= end)
        {
            (void)h->window_list(h->ctx, now, sizeof now);
            if (strcmp(now, before) != 0)
            {
                /* The new window names its file a moment after it came ("Text editor", then
                 * "Text editor - (SYSTEM)A:SYMB"): the list is taken once it has had no change
                 * for 300 ms. */
                static char again[READ_MAX / 16];
                Uint64 quiet = SDL_GetTicks();
                while (SDL_GetTicks() - quiet < 300u && SDL_GetTicks() <= end)
                {
                    SDL_Delay(20);
                    (void)h->window_list(h->ctx, again, sizeof again);
                    if (strcmp(again, now) != 0)
                    {
                        (void)snprintf(now, sizeof now, "%s", again);
                        quiet = SDL_GetTicks();
                    }
                }
                const char *last = now;
                for (const char *p = strchr(now, '\n'); p != NULL && p[1] != '\0';
                     p = strchr(p + 1, '\n'))
                {
                    last = p + 1;
                }
                const char *named = strchr(last, ' '); /* "id title": the title */
                const char *line_end = strchr(last, '\n');
                named = (named != NULL) ? named + 1 : last;
                (void)snprintf(out, outn, "opened: %.*s",
                               (int)((line_end != NULL) ? (size_t)(line_end - named)
                                                        : strlen(named)),
                               named);
                return 0;
            }
            SDL_Delay(20);
        }
        (void)snprintf(out, outn, "the double click opened no window (%s is not a program or a "
                       "text)", file);
        return -1;
    }
    if (read_window(h, id, read, sizeof read) != 0)
    {
        (void)snprintf(out, outn, "%s", read);
        return -1;
    }
    const char *panel = strstr(read, "panel Details\n");
    (void)snprintf(out, outn, "%s", (panel != NULL) ? panel : read);
    return 0;
}

/* ---- the text editor ---- */

/* The editor's status line ends with "changed" while the text has edits not saved
 * (editor.c show_status). */
static bool status_changed(const char *status)
{
    const size_t n = strlen(status);
    return n >= 7u && strcmp(status + n - 7u, "changed") == 0;
}

/* What came first after a step in the editor: one of the boxes (its index in titles, its id in
 * box), or the editor's status line passing done (-2), or nothing within the wait (-1). */
static int editor_next(const SxMcpHost *h, const char *id, const char *const *titles,
                       size_t count, const char *before, bool saving, char *box, size_t bn,
                       char *status, size_t sn)
{
    static char read[READ_MAX];
    const Uint64 end = SDL_GetTicks() + STEP_WAIT_MS;
    for (;;)
    {
        for (size_t i = 0; i < count; i++)
        {
            if (window_titled(h, titles[i], true, box, bn))
            {
                return (int)i;
            }
        }
        if (read_window(h, id, read, sizeof read) == 0)
        {
            last_label(read, status, sn);
            const bool done = saving ? !status_changed(status)
                                     : (strcmp(status, before) != 0 && !status_changed(status));
            if (done)
            {
                return -2;
            }
        }
        if (SDL_GetTicks() > end)
        {
            return -1;
        }
        SDL_Delay(20);
    }
}

/* The window of an id has gone from the desktop within the wait. */
static bool wait_id_gone(const SxMcpHost *h, const char *id)
{
    static char list[8192];
    char head[40];
    (void)snprintf(head, sizeof head, "%s ", id);
    const Uint64 end = SDL_GetTicks() + STEP_WAIT_MS;
    for (;;)
    {
        bool there = false;
        if (h->window_list(h->ctx, list, sizeof list) == 0)
        {
            there = strncmp(list, head, strlen(head)) == 0;
            for (const char *p = strchr(list, '\n'); p != NULL && !there;
                 p = strchr(p + 1, '\n'))
            {
                there = strncmp(p + 1, head, strlen(head)) == 0;
            }
        }
        if (!there)
        {
            return true;
        }
        if (SDL_GetTicks() > end)
        {
            return false;
        }
        SDL_Delay(20);
    }
}

/* A refusal box ("Not opened", "Not saved"): its text, then OK. */
static int editor_refused(const SxMcpHost *h, const char *box, const char *what, char *out,
                          size_t outn)
{
    static char read[READ_MAX];
    (void)read_window(h, box, read, sizeof read);
    char why[READ_MAX / 16];
    all_labels(read, why, sizeof why);
    (void)press(h, box, read, "button", "OK", out, outn);
    (void)snprintf(out, outn, "%s: %s", what, why);
    return -1;
}

static int editor_tool(const SxMcpHost *h, const char *n, const cJSON *args, char *out,
                       size_t outn)
{
    char id[32];
    char box[32];
    char status[FIELD_MAX];
    char before[FIELD_MAX];
    const char *file = arg(args, "file");
    const char *answer = arg(args, "answer");
    const bool open = strcmp(n, "editor_open") == 0;
    if (open && file[0] == '\0')
    {
        (void)snprintf(out, outn, "editor_open: file is needed");
        return -1;
    }
    if (tool_window(h, "Text editor", "Text editor", id, sizeof id, out, outn) != 0)
    {
        return -1;
    }
    static char read[READ_MAX];
    (void)read_window(h, id, read, sizeof read);
    last_label(read, before, sizeof before);
    if (!open && !status_changed(before))
    {
        (void)snprintf(out, outn, "nothing to save: %s", before);
        return 0;
    }
    if (menu_item(h, id, "File", open ? "Open" : "Save", out, outn) != 0)
    {
        return -1;
    }
    /* Open with unsaved text asks first (editor.c may_lose); Save of a text with no file yet
     * gives the Save as dialog. */
    static const char *const OPEN_NEXT[2] = {"Unsaved text", ": Open"};
    static const char *const SAVE_NEXT[2] = {"Not saved", "Save as"};
    int next = editor_next(h, id, open ? OPEN_NEXT : SAVE_NEXT, 2u, before, !open, box,
                           sizeof box, status, sizeof status);
    if (open && next == 0)
    {
        (void)read_window(h, box, read, sizeof read);
        if (answer[0] == '\0')
        {
            char question[READ_MAX / 16];
            all_labels(read, question, sizeof question);
            (void)press(h, box, read, "button", "Cancel", out, outn);
            (void)snprintf(out, outn, "not opened: %s (answer save or do not save)", question);
            return -1;
        }
        const char *label = (strcasecmp(answer, "save") == 0) ? "Save" : "Do not save";
        if (press(h, box, read, "button", label, out, outn) != 0)
        {
            return -1;
        }
        next = wait_window(h, ": Open", true, true, box, sizeof box) ? 1 : -1;
    }
    if (!open && next == -2)
    {
        (void)snprintf(out, outn, "saved: %s", status);
        return 0;
    }
    if (!open && next == 0)
    {
        return editor_refused(h, box, "not saved", out, outn);
    }
    if (next != 1)
    {
        (void)snprintf(out, outn, "%s: no dialog came", n);
        return -1;
    }
    if (!open && file[0] == '\0')
    {
        (void)read_window(h, box, read, sizeof read);
        (void)press(h, box, read, "button", "Cancel", out, outn);
        (void)snprintf(out, outn, "not saved: the text has no file yet; give file");
        return -1;
    }
    Element field;
    if (read_window(h, box, read, sizeof read) != 0 || !find(read, "field", NULL, &field) ||
        set_field(h, box, &field, file, out, outn) != 0)
    {
        (void)snprintf(out, outn, "the dialog has no name field");
        return -1;
    }
    (void)read_window(h, box, read, sizeof read);
    if (press(h, box, read, "button", open ? "Open" : "Save", out, outn) != 0)
    {
        return -1;
    }
    if (!wait_id_gone(h, box))
    {
        (void)snprintf(out, outn, "%s: the dialog stayed", n);
        return -1;
    }
    static const char *const OPENED[1] = {"Not opened"};
    static const char *const SAVED[2] = {"Not saved", "Save as"};
    next = editor_next(h, id, open ? OPENED : SAVED, open ? 1u : 2u, before, !open, box,
                       sizeof box, status, sizeof status);
    if (next == 0)
    {
        return editor_refused(h, box, open ? "not opened" : "not saved", out, outn);
    }
    if (next == 1)
    {
        (void)snprintf(out, outn, "asking: %s is there already; answer in the box", file);
        return -1;
    }
    if (next == -1)
    {
        (void)snprintf(out, outn, "%s: the editor said nothing within %u ms", n, STEP_WAIT_MS);
        return -1;
    }
    (void)snprintf(out, outn, "%s: %s", open ? "opened" : "saved", status);
    return 0;
}

/* ---- the Keyboard keys tool ---- */

static int keys_tool(const SxMcpHost *h, const cJSON *args, char *out, size_t outn)
{
    char id[32];
    const char *key = arg(args, "key");
    const char *sends = arg(args, "sends");
    if (key[0] == '\0' || sends[0] == '\0')
    {
        (void)snprintf(out, outn, "keys_set: key and sends are needed");
        return -1;
    }
    if (tool_window(h, "Keyboard keys", "Keyboard keys", id, sizeof id, out, outn) != 0)
    {
        return -1;
    }
    static char read[READ_MAX];
    char before[FIELD_MAX];
    (void)read_window(h, id, read, sizeof read);
    last_label(read, before, sizeof before);
    if (choose_row(h, id, 0, key, out, outn) != 0 || choose_row(h, id, 1, sends, out, outn) != 0)
    {
        return -1;
    }
    (void)read_window(h, id, read, sizeof read);
    if (press(h, id, read, "button", "Set key", out, outn) != 0)
    {
        return -1;
    }
    /* The key's row now says what it sends. */
    const Uint64 end = SDL_GetTicks() + STEP_WAIT_MS;
    while (SDL_GetTicks() <= end)
    {
        (void)read_window(h, id, read, sizeof read);
        Element list;
        if (find(read, "list", NULL, &list))
        {
            const long row = row_index(&list, key);
            const char *line = list.after;
            for (long i = 0; i < row && line != NULL; i++)
            {
                line = strchr(line, '\n');
                line = (line != NULL) ? line + 1 : NULL;
            }
            if (line != NULL && row >= 0)
            {
                const char *nl = strchr(line, '\n');
                const size_t len = (nl != NULL) ? (size_t)(nl - line) : strlen(line);
                char now[FIELD_MAX];
                (void)snprintf(now, sizeof now, "%.*s", (int)((len > 4u) ? len - 4u : 0u),
                               line + 4);
                const bool none = strncasecmp(sends, "None", 4) == 0;
                const char *want = none ? "none" : sends;
                if (strncasecmp(sends, "Default", 7) == 0 || strstr(now, want) != NULL)
                {
                    char note[FIELD_MAX];
                    last_label(read, note, sizeof note);
                    (void)snprintf(out, outn, "%s\n%s", now, note);
                    return 0;
                }
            }
        }
        SDL_Delay(20);
    }
    last_label(read, out, outn);
    return -1;
}

/* ---- the clipboard ---- */

static int clipboard_tool(const SxMcpHost *h, const char *n, const cJSON *args, char *out,
                          size_t outn)
{
    if (strcmp(n, "clipboard_get") == 0)
    {
        return act(h, "clipboard", "", "", NULL, 0, 0, 0, 1, out, outn);
    }
    const char *window = arg(args, "window");
    const cJSON *text = cJSON_GetObjectItemCaseSensitive(args, "text");
    if (window[0] == '\0')
    {
        (void)snprintf(out, outn, "clipboard_paste: window is needed");
        return -1;
    }
    if (cJSON_IsString(text) &&
        act(h, "clipboard", "", text->valuestring, NULL, 0, 1, 0, 1, out, outn) != 0)
    {
        return -1;
    }
    /* A terminal pastes on Ctrl+Shift+V (as Shift+Insert), a program's window on Ctrl+V. */
    char kind[64] = "";
    static char list[8192];
    if (act(h, "list", "", "", NULL, 0, 0, 0, 1, list, sizeof list) == 0)
    {
        for (char *line = list; line != NULL && *line != '\0';)
        {
            char lid[32];
            char lkind[32];
            char rest[256];
            char *nl = strchr(line, '\n');
            if (nl != NULL)
            {
                *nl = '\0';
            }
            if (sscanf(line, "%31s %31s %*s %255[^\n]", lid, lkind, rest) == 3 &&
                (strcmp(lid, window) == 0 || strcmp(rest, window) == 0))
            {
                (void)snprintf(kind, sizeof kind, "%s", lkind);
            }
            line = (nl != NULL) ? nl + 1 : NULL;
        }
    }
    if (kind[0] == '\0')
    {
        (void)snprintf(out, outn, "clipboard_paste: no shown window is %s", window);
        return -1;
    }
    const char *key = (strcmp(kind, "terminal") == 0) ? "CTRL+SHIFT+V" : "CTRL+V";
    if (act(h, "type", window, "", &key, 1, 0, 0, 1, out, outn) != 0)
    {
        return -1;
    }
    (void)snprintf(out, outn, "pasted with %s", key);
    return 0;
}

static const char *const STEP_TOOLS[] = {
    "password_change", "files_select", "files_open",    "editor_open",   "editor_save",
    "user_add",        "user_remove",  "user_set",      "keys_set",      "clipboard_get",
    "clipboard_paste",
};

bool sx_mcp_is_step_tool(const char *name)
{
    for (size_t i = 0; name != NULL && i < sizeof STEP_TOOLS / sizeof STEP_TOOLS[0]; i++)
    {
        if (strcmp(name, STEP_TOOLS[i]) == 0)
        {
            return true;
        }
    }
    return false;
}

int sx_mcp_steps(const SxMcpHost *host, const char *name, const cJSON *args, char *out,
                 size_t outn)
{
    if (host == NULL || out == NULL || outn == 0 || !sx_mcp_is_step_tool(name))
    {
        return -1;
    }
    (void)snprintf(out, outn, "%s is not available", name);
    if (host->window_act == NULL || host->window_list == NULL)
    {
        return -1;
    }
    if (strcmp(name, "password_change") == 0)
    {
        return password_change(host, args, out, outn);
    }
    if (strncmp(name, "files_", 6) == 0)
    {
        return files_tool(host, name, args, out, outn);
    }
    if (strncmp(name, "editor_", 7) == 0)
    {
        return editor_tool(host, name, args, out, outn);
    }
    if (strncmp(name, "user_", 5) == 0)
    {
        return users_tool(host, name, args, out, outn);
    }
    if (strcmp(name, "keys_set") == 0)
    {
        return keys_tool(host, args, out, outn);
    }
    return clipboard_tool(host, name, args, out, outn);
}
