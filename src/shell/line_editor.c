/*
 * line_editor.c - the sintranx shell's command line (see line_editor.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "line_editor.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "console.h" /* SX_KEY_ codes */

#define KEY_BS  0x08
#define KEY_TAB 0x09
#define KEY_CR  0x0D
#define KEY_DEL 0x7F

/* Set the line to s, cursor at its end. */
static void set_line(SxEditor *ed, const char *s)
{
    (void)snprintf(ed->text, sizeof ed->text, "%s", s);
    ed->len = strlen(ed->text);
    ed->pos = ed->len;
}

void sx_editor_init(SxEditor *ed, SxCompleteFn complete, void *ctx)
{
    if (ed == NULL)
    {
        return;
    }
    memset(ed, 0, sizeof *ed);
    ed->complete = complete;
    ed->complete_ctx = ctx;
}

void sx_editor_begin(SxEditor *ed)
{
    if (ed == NULL)
    {
        return;
    }
    set_line(ed, "");
    ed->browse = ed->history_count;
    ed->draft[0] = '\0';
    ed->last_was_tab = false;
    ed->cand_count = 0;
}

static void insert_char(SxEditor *ed, char ch)
{
    if (ed->len >= SX_EDIT_MAX)
    {
        return;
    }
    memmove(&ed->text[ed->pos + 1], &ed->text[ed->pos], ed->len - ed->pos + 1);
    ed->text[ed->pos] = ch;
    ed->len++;
    ed->pos++;
}

static void delete_at(SxEditor *ed, size_t at)
{
    memmove(&ed->text[at], &ed->text[at + 1], ed->len - at);
    ed->len--;
}

static void history_add(SxEditor *ed)
{
    if (ed->len == 0)
    {
        return;
    }
    if (ed->history_count > 0 && strcmp(ed->history[ed->history_count - 1], ed->text) == 0)
    {
        return;
    }
    if (ed->history_count == SX_HISTORY_MAX)
    {
        memmove(ed->history[0], ed->history[1], (SX_HISTORY_MAX - 1) * sizeof ed->history[0]);
        ed->history_count--;
    }
    (void)snprintf(ed->history[ed->history_count], sizeof ed->history[0], "%s", ed->text);
    ed->history_count++;
}

static void history_move(SxEditor *ed, int step)
{
    if (step < 0 && ed->browse == 0)
    {
        return;
    }
    if (step > 0 && ed->browse >= ed->history_count)
    {
        return;
    }
    if (ed->browse == ed->history_count)
    {
        (void)snprintf(ed->draft, sizeof ed->draft, "%s", ed->text); /* leaving the new line */
    }
    ed->browse = (step < 0) ? ed->browse - 1 : ed->browse + 1;
    set_line(ed, (ed->browse == ed->history_count) ? ed->draft : ed->history[ed->browse]);
}

/* Length of what all candidates start with. */
static size_t common_prefix(const char *const *cands, size_t n)
{
    size_t len = strlen(cands[0]);
    for (size_t i = 1; i < n; i++)
    {
        size_t k = 0;
        while (k < len && cands[i][k] == cands[0][k])
        {
            k++;
        }
        len = k;
    }
    return len;
}

/* Put text[from..to) := repl[0..rlen), cursor after it, if it fits. */
static void replace_word(SxEditor *ed, size_t from, size_t to, const char *repl, size_t rlen)
{
    if (ed->len - (to - from) + rlen > SX_EDIT_MAX)
    {
        return;
    }
    memmove(&ed->text[from + rlen], &ed->text[to], ed->len - to + 1);
    memcpy(&ed->text[from], repl, rlen);
    ed->len = ed->len - (to - from) + rlen;
    ed->pos = from + rlen;
}

static SxEditResult complete_word(SxEditor *ed, bool second_tab)
{
    if (ed->complete == NULL)
    {
        return SX_EDIT_MORE;
    }
    /* The word before the cursor: back to a blank or a comma. */
    size_t from = ed->pos;
    while (from > 0 && ed->text[from - 1] != ' ' && ed->text[from - 1] != ',')
    {
        from--;
    }
    bool first = true;
    for (size_t i = 0; i < from; i++)
    {
        if (ed->text[i] != ' ' && ed->text[i] != '@')
        {
            first = false; /* something stands before this word */
            break;
        }
    }
    char word[SX_EDIT_MAX + 1];
    size_t wlen = ed->pos - from;
    memcpy(word, &ed->text[from], wlen);
    word[wlen] = '\0';
    for (size_t i = 0; i < wlen; i++)
    {
        word[i] = (char)toupper((unsigned char)word[i]);
    }
    size_t found = ed->complete(ed->complete_ctx, word, first, ed->cands, SX_CANDS_MAX);
    ed->cand_count = (found < SX_CANDS_MAX) ? found : SX_CANDS_MAX;
    if (ed->cand_count == 0)
    {
        return SX_EDIT_MORE;
    }
    if (ed->cand_count == 1)
    {
        const char *c = ed->cands[0];
        replace_word(ed, from, ed->pos, c, strlen(c));
        if (first && ed->pos == ed->len)
        {
            insert_char(ed, ' ');
        }
        ed->cand_count = 0;
        return SX_EDIT_MORE;
    }
    size_t cp = common_prefix(ed->cands, ed->cand_count);
    if (cp > wlen && strncmp(ed->cands[0], word, wlen) == 0)
    {
        replace_word(ed, from, ed->pos, ed->cands[0], cp);
        return SX_EDIT_MORE;
    }
    return second_tab ? SX_EDIT_LIST : SX_EDIT_MORE;
}

/* size exemption: key table */
SxEditResult sx_editor_key(SxEditor *ed, int key)
{
    if (ed == NULL)
    {
        return SX_EDIT_MORE;
    }
    const bool second_tab = ed->last_was_tab;
    ed->last_was_tab = (key == KEY_TAB);
    switch (key)
    {
    case KEY_CR:
        history_add(ed);
        return SX_EDIT_DONE;
    case KEY_TAB:
        return complete_word(ed, second_tab);
    case KEY_BS:
    case KEY_DEL:
        if (ed->pos > 0)
        {
            ed->pos--;
            delete_at(ed, ed->pos);
        }
        return SX_EDIT_MORE;
    case (int)SX_KEY_DELETE:
        if (ed->pos < ed->len)
        {
            delete_at(ed, ed->pos);
        }
        return SX_EDIT_MORE;
    case (int)SX_KEY_LEFT:
        if (ed->pos > 0)
        {
            ed->pos--;
        }
        return SX_EDIT_MORE;
    case (int)SX_KEY_RIGHT:
        if (ed->pos < ed->len)
        {
            ed->pos++;
        }
        return SX_EDIT_MORE;
    case (int)SX_KEY_HOME:
        ed->pos = 0;
        return SX_EDIT_MORE;
    case (int)SX_KEY_END:
        ed->pos = ed->len;
        return SX_EDIT_MORE;
    case (int)SX_KEY_UP:
        history_move(ed, -1);
        return SX_EDIT_MORE;
    case (int)SX_KEY_DOWN:
        history_move(ed, 1);
        return SX_EDIT_MORE;
    default:
        break;
    }
    if (key >= 0x20 && key < 0x7F)
    {
        insert_char(ed, (char)key);
    }
    return SX_EDIT_MORE;
}
