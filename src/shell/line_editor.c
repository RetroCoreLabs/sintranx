/*
 * line_editor.c - the sintranx shell's command line (see line_editor.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The SINTRAN part, S3IMED EDIT 026060, is ndmonlib's mon_line_edit.c (moved there from this
 * file with the owner's permission); here are the PC keys on top: cursor, history, completion,
 * and the setting for the keys both want.
 */
#include "line_editor.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "console.h" /* SX_KEY_ codes */

#define KEY_BS  010
#define KEY_TAB 011
#define KEY_DEL 0177

/* ---- the PC part ----------------------------------------------------------------------- */

/* Set the line to s, cursor at its end. */
static void set_line(SxEditor *ed, const char *s)
{
    (void)snprintf(ed->e->text, sizeof ed->e->text, "%s", s);
    ed->e->len = strlen(ed->e->text);
    ed->e->pos = ed->e->len;
}

void sx_editor_init(SxEditor *ed, SxCompleteFn complete, void *ctx)
{
    if (ed == NULL)
    {
        return;
    }
    memset(ed, 0, sizeof *ed);
    mon_edit_init(&ed->own);
    ed->e = &ed->own;
    ed->complete = complete;
    ed->complete_ctx = ctx;
    ed->shared = SX_SHARED_SINTRAN;
}

void sx_editor_attach(SxEditor *ed, MonLineEdit *core)
{
    if (ed == NULL)
    {
        return;
    }
    MonLineEdit *to = (core != NULL) ? core : &ed->own;
    if (to != ed->e)
    {
        to->display = ed->e->display;
        to->keep_lower = ed->e->keep_lower;
        to->driver_echoes = false; /* the shell writes the driver's echo itself */
        ed->e = to;
    }
}

void sx_editor_begin(SxEditor *ed)
{
    if (ed == NULL)
    {
        return;
    }
    mon_edit_begin(ed->e); /* EDIT 026103-026120: the last line becomes the old line */
    ed->e->driver_echoes = false;
    /* CWRIT's cut at index 150B (the 105th byte), measured at the @ prompt on lane 2 (nd-lang
     * docs/measurements/at-prompt-edit-lane2-2026-12-10.md section 1); the keys after a cut that
     * were not measured stop by name (sx_editor_key, SX_EDIT_STOP). */
    ed->e->cut_long = true;
    ed->browse = ed->history_count;
    ed->draft[0] = '\0';
    ed->last_was_tab = false;
    ed->cand_count = 0;
}

static void insert_char(SxEditor *ed, char ch)
{
    if (ed->e->len >= SX_EDIT_MAX)
    {
        return;
    }
    memmove(&ed->e->text[ed->e->pos + 1], &ed->e->text[ed->e->pos], ed->e->len - ed->e->pos + 1);
    ed->e->text[ed->e->pos] = ch;
    ed->e->len++;
    ed->e->pos++;
}

static void delete_at(SxEditor *ed, size_t at)
{
    memmove(&ed->e->text[at], &ed->e->text[at + 1], ed->e->len - at);
    ed->e->len--;
}

static void history_add(SxEditor *ed)
{
    if (ed->e->len == 0)
    {
        return;
    }
    if (ed->history_count > 0 && strcmp(ed->history[ed->history_count - 1], ed->e->text) == 0)
    {
        return;
    }
    if (ed->history_count == SX_HISTORY_MAX)
    {
        memmove(ed->history[0], ed->history[1], (SX_HISTORY_MAX - 1) * sizeof ed->history[0]);
        ed->history_count--;
    }
    (void)snprintf(ed->history[ed->history_count], sizeof ed->history[0], "%s", ed->e->text);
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
        (void)snprintf(ed->draft, sizeof ed->draft, "%s", ed->e->text); /* leaving the new line */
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
    if (ed->e->len - (to - from) + rlen > SX_EDIT_MAX)
    {
        return;
    }
    memmove(&ed->e->text[from + rlen], &ed->e->text[to], ed->e->len - to + 1);
    memcpy(&ed->e->text[from], repl, rlen);
    ed->e->len = ed->e->len - (to - from) + rlen;
    ed->e->pos = from + rlen;
}

static SxEditResult complete_word(SxEditor *ed, bool second_tab)
{
    if (ed->complete == NULL)
    {
        return SX_EDIT_MORE;
    }
    /* The word before the cursor: back to a blank or a comma. */
    size_t from = ed->e->pos;
    while (from > 0 && ed->e->text[from - 1] != ' ' && ed->e->text[from - 1] != ',')
    {
        from--;
    }
    bool first = true;
    for (size_t i = 0; i < from; i++)
    {
        if (ed->e->text[i] != ' ' && ed->e->text[i] != '@')
        {
            first = false; /* something stands before this word */
            break;
        }
    }
    char word[SX_EDIT_MAX + 1];
    size_t wlen = ed->e->pos - from;
    memcpy(word, &ed->e->text[from], wlen);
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
        replace_word(ed, from, ed->e->pos, c, strlen(c));
        if (first && ed->e->pos == ed->e->len)
        {
            insert_char(ed, ' ');
        }
        ed->cand_count = 0;
        return SX_EDIT_MORE;
    }
    size_t cp = common_prefix(ed->cands, ed->cand_count);
    if (cp > wlen && strncmp(ed->cands[0], word, wlen) == 0)
    {
        replace_word(ed, from, ed->e->pos, ed->cands[0], cp);
        return SX_EDIT_MORE;
    }
    return second_tab ? SX_EDIT_LIST : SX_EDIT_MORE;
}

/* The PC keys: cursor, history; and with SX_SHARED_PC, TAB, BACKSPACE and DEL. True when key
 * was one of them. */
static bool pc_key(SxEditor *ed, int key, bool second_tab, SxEditResult *res)
{
    *res = SX_EDIT_MORE;
    const bool pc_shared = (ed->shared == SX_SHARED_PC);
    switch (key)
    {
    case KEY_TAB:
        if (!pc_shared)
        {
            return false;
        }
        *res = complete_word(ed, second_tab);
        return true;
    case KEY_BS:
    case KEY_DEL:
        if (!pc_shared)
        {
            return false;
        }
        if (ed->e->pos > 0)
        {
            ed->e->pos--;
            delete_at(ed, ed->e->pos);
        }
        return true;
    case (int)SX_KEY_DELETE:
        if (ed->e->pos < ed->e->len)
        {
            delete_at(ed, ed->e->pos);
        }
        return true;
    case (int)SX_KEY_LEFT:
        if (ed->e->pos > 0)
        {
            ed->e->pos--;
        }
        return true;
    case (int)SX_KEY_RIGHT:
        if (ed->e->pos < ed->e->len)
        {
            ed->e->pos++;
        }
        return true;
    case (int)SX_KEY_HOME:
        ed->e->pos = 0;
        return true;
    case (int)SX_KEY_END:
        ed->e->pos = ed->e->len;
        return true;
    case (int)SX_KEY_UP:
        history_move(ed, -1);
        return true;
    case (int)SX_KEY_DOWN:
        history_move(ed, 1);
        return true;
    default:
        return false;
    }
}

void sx_editor_set_display_type(SxEditor *ed, int type)
{
    if (ed != NULL)
    {
        ed->e->display = mon_edit_display_type(type);
    }
}

SxEditResult sx_editor_key(SxEditor *ed, int key)
{
    if (ed == NULL)
    {
        return SX_EDIT_MORE;
    }
    const bool second_tab = ed->last_was_tab;
    ed->last_was_tab = (key == KEY_TAB);
    ed->e->echo_len = 0;
    ed->e->echoed = false;
    SxEditResult res = SX_EDIT_MORE;
    if (key < 0)
    {
        return res;
    }
    if (key > 0377)
    {
        if (ed->e->pending == 0)
        {
            (void)pc_key(ed, key, second_tab, &res);
        }
        return res; /* a PC key while EDIT waits for a character: not taken */
    }
    if (ed->e->pending == 0 && pc_key(ed, key, second_tab, &res))
    {
        return res;
    }
    /* A character typed with the cursor inside the line (moved there with the PC keys): put in at
     * the cursor, a PC key's part on top of SINTRAN's EDIT, which has no such cursor and with
     * cut_long only writes at the end (CWRIT). a-} become A-] as ETCI 027170 makes them; refused
     * at SX_EDIT_MAX as before. */
    if (ed->e->pending == 0 && ed->e->pos < ed->e->len && key >= 040 && key <= 0176)
    {
        int c = key;
        if (!ed->e->keep_lower && c >= 'a' && c <= '}')
        {
            c -= 040;
        }
        insert_char(ed, (char)c);
        ed->e->echoed = false; /* the shell draws the line again */
        return SX_EDIT_MORE;
    }
    res = (mon_edit_key(ed->e, key) == MON_EDIT_DONE) ? SX_EDIT_DONE : SX_EDIT_MORE;
    if (ed->e->not_measured != NULL)
    {
        return SX_EDIT_STOP; /* not into the history: the line is not run */
    }
    if (res == SX_EDIT_DONE)
    {
        history_add(ed);
    }
    return res;
}
