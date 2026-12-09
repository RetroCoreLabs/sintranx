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
 * The SINTRAN part is a port of S3IMED EDIT 026060 (SINTRAN III VSX/500 L). Every address
 * below is octal and names the word in the carved segment 041-S3IMED (NDInsight
 * tools/sintran-segment-carver versions/L-VSX-500/re/segments-ref/041-S3IMED/041-S3IMED.asm);
 * the helper names are the segment's own symbols. The routines EDIT calls, as ported here:
 *   CREAD 027222 / CWRIT 027245  read / store new[B-145++]       -> text[len]
 *   OREAD 027227                 read old[B-144++]               -> oread()
 *   GETOL 026677                 OREAD, but stay on the old CR   -> getol()
 *   BACK  027314                 B-145 -= 1 when not 0           -> back()
 *   SRCHO 026711                 look for B-200 in the old line from B-144, not moving it;
 *                                not found (CR first): BELL      -> srcho()
 *   VDUTT 026655                 1 for a display terminal        -> ed->display
 *   VDUBS 026667                 print BS SP BS                  -> vdubs()
 *   TCO 026777, CRLF 026750      print a byte, print CR LF       -> put(), crlf()
 *   BELL 026122                  print 007, back to the loop     -> bell()
 *   ETCI 027127                  read a key: 7 bits, a-} to A-], CR prints CR LF -> etci()
 */
#include "line_editor.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "console.h" /* SX_KEY_ codes */

#define KEY_CR  015
#define KEY_LF  012
#define KEY_BS  010
#define KEY_TAB 011
#define KEY_DEL 0177

/* The tab stops of TAB and CTRL-U: the words at 026003-026013, read through the other page
 * table (BSET ZRO SSPTM 026261); the carve's values. A 0 ends the list (BELL). The search reads
 * at most 10 words (SAT 12, 026256). */
static const uint8_t TAB_STOPS[10] = {010, 016, 036, 050, 062, 074, 0106, 0120, 0, 0};

/* ---- output ---------------------------------------------------------------------------- */

static void put(SxEditor *ed, char c)
{
    if (ed->echo_len < SX_ECHO_MAX)
    {
        ed->echo[ed->echo_len] = c;
        ed->echo_len++;
    }
}

static void crlf(SxEditor *ed) /* CRLF 026750 */
{
    put(ed, '\r');
    put(ed, '\n');
}

static void vdubs(SxEditor *ed) /* VDUBS 026667 */
{
    put(ed, '\b');
    put(ed, ' ');
    put(ed, '\b');
}

static SxEditResult bell(SxEditor *ed) /* BELL 026122: SAA 7, TCO */
{
    put(ed, 007);
    return SX_EDIT_MORE;
}

/* The terminal driver's echo of a key EDIT reads with MON 1 (ETCI 027152). Inferred from the
 * lane-2 vectors V2 and V4 (TEST-VECTORS.md): a printing character is echoed as typed (lower
 * case stays lower case), a control character is not (CTRL-A shows only EDIT's own ^). How the
 * driver's echo is set (MON 3 026106 with the A MON 4 left) is not read. */
static void driver_echo(SxEditor *ed, int c)
{
    if (c >= 040 && c < 0177)
    {
        put(ed, (char)c);
    }
}

/* ---- the two buffers ------------------------------------------------------------------- */

static int oread(SxEditor *ed) /* OREAD 027227 */
{
    const int c = (ed->old_pos < ed->old_len) ? (unsigned char)ed->old[ed->old_pos] : KEY_CR;
    if (ed->old_pos <= ed->old_len)
    {
        ed->old_pos++;
    }
    return c;
}

static int getol(SxEditor *ed) /* GETOL 026677: OREAD; on the CR, B-144 back by one */
{
    const int c = oread(ed);
    if (c == KEY_CR)
    {
        ed->old_pos--;
    }
    return c;
}

/* CWRIT 027245 at the end of the line. A byte past SX_EDIT_MAX is refused (EDIT's handling at
 * index 150, 027257, is not ported: BUGS.md S65). */
static void cwrit(SxEditor *ed, int c)
{
    if (ed->len >= SX_EDIT_MAX)
    {
        return;
    }
    ed->text[ed->len] = (char)c;
    ed->len++;
    ed->text[ed->len] = '\0';
    ed->pos = ed->len;
}

static void back(SxEditor *ed) /* BACK 027314 */
{
    if (ed->len > 0)
    {
        ed->len--;
        ed->text[ed->len] = '\0';
    }
    ed->pos = ed->len;
}

/* SRCHO 026711: is x in the old line from B-144 on (B-144 not moved)? The CR ends the search,
 * after it is compared, so x = CR is found at the CR. */
static bool srcho(const SxEditor *ed, int x)
{
    for (size_t i = ed->old_pos; i <= ed->old_len; i++)
    {
        const int c = (i < ed->old_len) ? (unsigned char)ed->old[i] : KEY_CR;
        if (c == x)
        {
            return true;
        }
        if (c == KEY_CR)
        {
            return false;
        }
    }
    return false;
}

/* ETCI 027157-027204 on a key already read: 7 bits; a-} to A-] unless both lower-case bits are
 * set (027160-027176); the driver's echo; CR prints CR LF (027200). */
static int etci(SxEditor *ed, int key)
{
    int c = key & 0177;
    driver_echo(ed, c);
    if (!ed->keep_lower && c >= 0141 && c <= 0175)
    {
        c -= 040;
    }
    if (c == KEY_CR)
    {
        crlf(ed);
    }
    return c;
}

/* The stop search of TAB (026255-026272) and CTRL-U (026456-026474): how many columns to the
 * first stop with stop - 1 - B-145 >= 0; -1 when the list ends first (BELL). The copy loops run
 * X from minus that count up with JNC (026301, 026505), so they run once even for 0. */
static int to_next_stop(const SxEditor *ed)
{
    for (size_t i = 0; i < sizeof TAB_STOPS; i++)
    {
        if (TAB_STOPS[i] == 0)
        {
            return -1;
        }
        const int n = (int)TAB_STOPS[i] - 1 - (int)ed->len;
        if (n >= 0)
        {
            return (n == 0) ? 1 : n;
        }
    }
    return -1;
}

/* CTRL-R from 026404 (CTRL-T joins here): the rest of the old line, CR LF, the new line. The
 * old position does not move. */
static void retype_from_old(SxEditor *ed)
{
    for (size_t i = ed->old_pos; i < ed->old_len && i <= 0177; i++)
    {
        put(ed, ed->old[i]);
    }
    crlf(ed);
    for (size_t i = 0; i < ed->len; i++)
    {
        put(ed, ed->text[i]);
    }
}

/* ---- the control keys: table 026016 ----------------------------------------------------- */

static SxEditResult key_ctrl_a(SxEditor *ed) /* 026164 (also DEL, 026126) */
{
    if (ed->len == 0)
    {
        return bell(ed);
    }
    back(ed);
    if (ed->display)
    {
        vdubs(ed);
    }
    else
    {
        put(ed, '^'); /* 136, 026173 */
    }
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_b(SxEditor *ed) /* 026434, also CTRL-S: skip one old character */
{
    if (getol(ed) == KEY_CR)
    {
        return bell(ed);
    }
    put(ed, '%'); /* 045, 026440 */
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_c(SxEditor *ed) /* 026176: copy one old character */
{
    const int c = getol(ed);
    if (c == KEY_CR)
    {
        return bell(ed);
    }
    cwrit(ed, c);
    put(ed, (char)c);
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_d(SxEditor *ed) /* 026205: copy the rest, end the line */
{
    for (;;)
    {
        const int c = oread(ed);
        if (c == KEY_CR)
        {
            crlf(ed); /* the CR is stored (026206) and ends the line (026215 -> 026150) */
            return SX_EDIT_DONE;
        }
        cwrit(ed, c);
        put(ed, (char)c);
    }
}

static SxEditResult key_ctrl_e(SxEditor *ed) /* 026216: insert mode on < / off > */
{
    ed->insert = !ed->insert;
    put(ed, ed->insert ? '<' : '>'); /* 074 / 076 */
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_f(SxEditor *ed) /* 026230: copy the rest, nothing printed, end */
{
    for (;;)
    {
        const int c = oread(ed);
        if (c == KEY_CR)
        {
            return SX_EDIT_DONE;
        }
        cwrit(ed, c);
    }
}

static SxEditResult key_ctrl_h(SxEditor *ed) /* 026237: copy the rest, not the CR; line goes on */
{
    const int first = (ed->old_pos < ed->old_len) ? (unsigned char)ed->old[ed->old_pos] : KEY_CR;
    if (first == KEY_CR)
    {
        return bell(ed);
    }
    for (int c = getol(ed); c != KEY_CR; c = getol(ed))
    {
        cwrit(ed, c);
        put(ed, (char)c);
    }
    return SX_EDIT_MORE;
}

static SxEditResult key_tab(SxEditor *ed) /* 026255: spaces to the next stop */
{
    const int n = to_next_stop(ed);
    if (n < 0)
    {
        return bell(ed);
    }
    for (int i = 0; i < n; i++)
    {
        (void)getol(ed);
        cwrit(ed, ' ');
        put(ed, ' ');
    }
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_l(SxEditor *ed) /* 026303: store 014, CR LF, store CR, end */
{
    cwrit(ed, 014);
    crlf(ed);
    return SX_EDIT_DONE;
}

static SxEditResult key_ctrl_q(SxEditor *ed) /* 026360, also CTRL-K: delete the whole line */
{
    ed->old_pos = 0;
    if (ed->len == 0)
    {
        return bell(ed);
    }
    if (ed->display)
    {
        while (ed->len > 0)
        {
            vdubs(ed);
            back(ed);
        }
        return SX_EDIT_MORE;
    }
    ed->len = 0;
    ed->pos = 0;
    ed->text[0] = '\0';
    put(ed, '_'); /* 137, 026376 */
    crlf(ed);
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_r(SxEditor *ed) /* 026402: LF, then as from 026404 */
{
    put(ed, '\n');
    retype_from_old(ed);
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_t(SxEditor *ed) /* 026443: CR LF, B-145 spaces, then 026404 */
{
    crlf(ed);
    for (size_t i = 0; i < ed->len; i++)
    {
        put(ed, ' ');
    }
    retype_from_old(ed);
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_u(SxEditor *ed) /* 026456: copy the old line to the next stop */
{
    const int n = to_next_stop(ed);
    if (n < 0)
    {
        return bell(ed);
    }
    for (int i = 0; i < n; i++)
    {
        const int c = getol(ed);
        if (c == KEY_CR)
        {
            return bell(ed); /* 026502 */
        }
        cwrit(ed, c);
        put(ed, (char)c);
    }
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_w(SxEditor *ed) /* 026540: delete the word before */
{
    /* 026540-026554: spaces at the end go first; reaching the start rings the BELL. CREAD after
     * BACK reads the last character without moving B-145. */
    for (;;)
    {
        if (ed->len == 0)
        {
            return bell(ed);
        }
        if (ed->text[ed->len - 1] != ' ')
        {
            break;
        }
        back(ed);
        if (ed->display)
        {
            vdubs(ed);
        }
    }
    /* 026555-026570: then the word, back to the space before it, which stays. */
    while (ed->len > 0 && ed->text[ed->len - 1] != ' ')
    {
        back(ed);
        if (ed->display)
        {
            vdubs(ed);
        }
    }
    if (!ed->display)
    {
        put(ed, '\\'); /* 134, 026573 */
    }
    return SX_EDIT_MORE;
}

static SxEditResult key_ctrl_y(SxEditor *ed) /* 026612: finish into the old line, start again */
{
    for (int c = getol(ed); c != KEY_CR; c = getol(ed))
    {
        cwrit(ed, c);
    }
    crlf(ed);
    ed->insert = false;
    /* 026107-026120: the new line is copied into the old buffer up to its CR; both positions 0. */
    memcpy(ed->old, ed->text, ed->len);
    ed->old_len = ed->len;
    ed->old_pos = 0;
    ed->len = 0;
    ed->pos = 0;
    ed->text[0] = '\0';
    return SX_EDIT_MORE;
}

/* The keys that read one more character with ETCI: CTRL-O 026311, CTRL-P 026342, CTRL-V
 * 026522, CTRL-X 026576, CTRL-Z 026623. x is that character. */
static SxEditResult key_with_char(SxEditor *ed, int key, int x)
{
    if (key == 026) /* CTRL-V: store x as it is; x < 040 printed & and x + 100 */
    {
        if (x >= 040)
        {
            put(ed, (char)x);
        }
        else
        {
            put(ed, '&');
            put(ed, (char)(x + 0100));
        }
        cwrit(ed, x); /* 026537 -> 026143: as a typed character, GETOL in overwrite mode */
        if (!ed->insert)
        {
            (void)getol(ed);
        }
        return SX_EDIT_MORE;
    }
    if (!srcho(ed, x))
    {
        return bell(ed);
    }
    for (;;)
    {
        const int c = oread(ed);
        switch (key)
        {
        case 017: /* CTRL-O: copy up to, not including, x */
            if (c == x)
            {
                ed->old_pos--;
                return SX_EDIT_MORE;
            }
            cwrit(ed, c);
            put(ed, (char)c);
            break;
        case 020: /* CTRL-P: skip up to, not including, x; % for each */
            if (c == x)
            {
                ed->old_pos--;
                return SX_EDIT_MORE;
            }
            put(ed, '%');
            break;
        case 030: /* CTRL-X: skip up to and including x; % for each */
            put(ed, '%');
            if (c == x)
            {
                return SX_EDIT_MORE;
            }
            break;
        default: /* 032 CTRL-Z: copy up to and including x */
            cwrit(ed, c);
            put(ed, (char)c);
            if (c == x)
            {
                return SX_EDIT_MORE;
            }
            break;
        }
    }
}

/* size exemption: the control table 026016, one case per key */
static SxEditResult control_key(SxEditor *ed, int c)
{
    switch (c)
    {
    case 000: /* 026124: ignored */
    case 012: /* LF, 026124: ignored */
        return SX_EDIT_MORE;
    case 001:
        return key_ctrl_a(ed);
    case 002:
    case 023:
        return key_ctrl_b(ed);
    case 003:
        return key_ctrl_c(ed);
    case 004:
        return key_ctrl_d(ed);
    case 005:
        return key_ctrl_e(ed);
    case 006:
        return key_ctrl_f(ed);
    case 010:
        return key_ctrl_h(ed);
    case 011:
        return key_tab(ed);
    case 013:
    case 021:
        return key_ctrl_q(ed);
    case 014:
        return key_ctrl_l(ed);
    case 015: /* 026306: store CR, end the line; ETCI has printed CR LF */
        return SX_EDIT_DONE;
    case 017:
    case 020:
    case 026:
    case 030:
    case 032:
        ed->pending = c;
        return SX_EDIT_MORE;
    case 022:
        return key_ctrl_r(ed);
    case 024:
        return key_ctrl_t(ed);
    case 025:
        return key_ctrl_u(ed);
    case 027:
        return key_ctrl_w(ed);
    case 031:
        return key_ctrl_y(ed);
    default: /* 007, 016, 033-037: 026122 BELL */
        return bell(ed);
    }
}

/* ---- the PC part ----------------------------------------------------------------------- */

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
    ed->shared = SX_SHARED_SINTRAN;
}

void sx_editor_begin(SxEditor *ed)
{
    if (ed == NULL)
    {
        return;
    }
    /* EDIT 026107-026120: the last line, still in the command buffer, becomes the old line. */
    memcpy(ed->old, ed->text, ed->len);
    ed->old_len = ed->len;
    ed->old_pos = 0;
    ed->insert = false; /* 026103 */
    ed->pending = 0;
    set_line(ed, "");
    ed->browse = ed->history_count;
    ed->draft[0] = '\0';
    ed->last_was_tab = false;
    ed->cand_count = 0;
    ed->echo_len = 0;
    ed->echoed = false;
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
        if (ed->pos > 0)
        {
            ed->pos--;
            delete_at(ed, ed->pos);
        }
        return true;
    case (int)SX_KEY_DELETE:
        if (ed->pos < ed->len)
        {
            delete_at(ed, ed->pos);
        }
        return true;
    case (int)SX_KEY_LEFT:
        if (ed->pos > 0)
        {
            ed->pos--;
        }
        return true;
    case (int)SX_KEY_RIGHT:
        if (ed->pos < ed->len)
        {
            ed->pos++;
        }
        return true;
    case (int)SX_KEY_HOME:
        ed->pos = 0;
        return true;
    case (int)SX_KEY_END:
        ed->pos = ed->len;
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

/* A key for EDIT: the loop at 026124. */
static SxEditResult sintran_key(SxEditor *ed, int key)
{
    if (ed->pending != 0)
    {
        const int which = ed->pending;
        ed->pending = 0;
        return key_with_char(ed, which, etci(ed, key));
    }
    int c = etci(ed, key);
    if (c == KEY_DEL)
    {
        c = 001; /* 026126 */
    }
    if (c < 040)
    {
        ed->pos = ed->len; /* EDIT edits at the end of the line */
        return control_key(ed, c);
    }
    /* 026143 CWRIT; at the cursor when it stands inside the line (sintranx's own). */
    if (ed->len >= SX_EDIT_MAX)
    {
        ed->echo_len = 0; /* refused: nothing stored, nothing echoed (BUGS.md S65) */
        return SX_EDIT_MORE;
    }
    if (ed->pos < ed->len)
    {
        insert_char(ed, (char)c);
        ed->echoed = false; /* the shell draws the line again */
    }
    else
    {
        cwrit(ed, c);
    }
    if (!ed->insert)
    {
        (void)getol(ed); /* 026144: overwrite mode, the old-line position moves on */
    }
    return SX_EDIT_MORE;
}

SxEditResult sx_editor_key(SxEditor *ed, int key)
{
    if (ed == NULL)
    {
        return SX_EDIT_MORE;
    }
    const bool second_tab = ed->last_was_tab;
    ed->last_was_tab = (key == KEY_TAB);
    ed->echo_len = 0;
    ed->echoed = false;
    SxEditResult res = SX_EDIT_MORE;
    if (key < 0)
    {
        return res;
    }
    if (key > 0377)
    {
        if (ed->pending == 0)
        {
            (void)pc_key(ed, key, second_tab, &res);
        }
        return res; /* a PC key while EDIT waits for a character: not taken */
    }
    if (ed->pending == 0 && pc_key(ed, key, second_tab, &res))
    {
        return res;
    }
    ed->echoed = true;
    res = sintran_key(ed, key);
    if (res == SX_EDIT_DONE)
    {
        history_add(ed);
    }
    return res;
}
