/*
 * sx_help.c - the SINTRAN help (see sx_help.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The data is ndmonlib's test/commands/commands.json (ndmonlib b334fd0 on; its README there names
 * every field's source): {"commands": [...]}, one object a command with "name", "group" ("sintran",
 * "service-program", "nd500-monitor"), "help_list" {"listed", "mark"} (HELP,,, on lane 2),
 * "manual" {"page", "format", "parameters" [{"name", "text", "default"}], "rules" [...]}
 * (ND-60.128.5), "questions", "refusals", "differences", "abbreviation", "notes" (lane 2) and
 * "help_file" {"description", "format", "parameters", "rules"} (nd100x docs/SINTRAN-Commands.md,
 * which decides nothing). The description shows them in that order: lane 2 decides, then the
 * manual; the help file's text comes last, marked as the help file's.
 */
#include "sx_help.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "cJSON.h"
#include "command_lookup.h"
#include "commands_table.h"
#include "ndmon/mon_command_line.h"
#include "own_commands.h"
#include "tad.h"

#ifndef SX_HELP_FILE_DEFAULT
#define SX_HELP_FILE_DEFAULT "commands.json"
#endif

#define HELP_FILE_MAX (16u * 1024u * 1024u) /* commands.json is about 480 KB */

typedef struct
{
    SxHelpEntry pub;
    char *name;  /* owned */
    char *text;  /* owned; NULL none */
    char *upper; /* name and text in capitals, for the word search; owned */
} Entry;

struct SxHelp
{
    Entry *e;
    size_t count;
    size_t room;
    const char **prompt_names; /* the @ prompt's names (commands and own) for sx_command_lookup */
    size_t *prompt_index;      /* their entry indexes */
    size_t prompt_count;
    char why[400];
};

/* sintranx's own commands: their text is sintranx's, written here (not from the help file). */
static const char EXPLAIN_TEXT[] =
    "Description: Prints the description of a command from the SINTRAN help, in the "
    "terminal. A sintranx command: SINTRAN III does not have it.\n"
    "\n"
    "Format: @EXPLAIN <command>\n"
    "\n"
    "Parameters:\n"
    "\n"
    "- command: a command name, or a short form of one as the @ prompt takes it (LI-FI is "
    "LIST-FILES).\n"
    "\n"
    "Rules:\n"
    "\n"
    "- DESCRIBE is the same command.\n"
    "- A short form of a SINTRAN III command keeps its meaning: EXP is still EXPAND-FILE, so "
    "EXPLAIN is reached from EXPL on, DESCRIBE from DES on.\n"
    "- A name that fits several commands gets the list of those commands.\n"
    "- The help window (start menu SINTRAN help, or Ctrl+Shift+H in a terminal) shows the same "
    "text.\n"
    "\n"
    "Example:\n"
    "\n"
    "@EXPLAIN LIST-FILES";

static const char DESCRIBE_TEXT[] =
    "Description: The same command as EXPLAIN: prints the description of a command from the "
    "SINTRAN help, in the terminal. A sintranx command: SINTRAN III does not have it.\n"
    "\n"
    "Format: @DESCRIBE <command>\n"
    "\n"
    "Example:\n"
    "\n"
    "@DESCRIBE LI-FI";

const char *sx_help_path(void)
{
    const char *env = SDL_getenv("SX_HELP_FILE");
    return (env != NULL && env[0] != '\0') ? env : SX_HELP_FILE_DEFAULT;
}

/* ---- the entries ---- */

/* A copy with malloc: every text of an entry is freed with free. */
static char *dup_text(const char *s)
{
    const size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p != NULL)
    {
        memcpy(p, s, n);
    }
    return p;
}

static int group_of(SxHelpKind k)
{
    return (k == SX_HELP_SERVICE) ? 1 : (k == SX_HELP_ND500) ? 2 : 0;
}

static Entry *entry_add(SxHelp *h, const char *name, SxHelpKind kind)
{
    if (h->count == h->room)
    {
        const size_t room = (h->room == 0) ? 512 : h->room * 2;
        Entry *e = realloc(h->e, room * sizeof *e);
        if (e == NULL)
        {
            return NULL;
        }
        h->e = e;
        h->room = room;
    }
    Entry *e = &h->e[h->count];
    memset(e, 0, sizeof *e);
    e->name = dup_text(name);
    if (e->name == NULL)
    {
        return NULL;
    }
    e->pub.kind = kind;
    h->count++;
    return e;
}

/* The entry of a name in the @ prompt's group (commands, own, file only); NULL none. */
static Entry *entry_named(SxHelp *h, const char *name)
{
    for (size_t i = 0; i < h->count; i++)
    {
        if (group_of(h->e[i].pub.kind) == 0 && strcmp(h->e[i].name, name) == 0)
        {
            return &h->e[i];
        }
    }
    return NULL;
}

/* Does ndmonlib carry the command out at the @ prompt (a row of its list with that door), or
 * TADADM (tad.h)? */
static bool carried_out(const char *name)
{
    if (sx_tad_carries(name))
    {
        return true;
    }
    unsigned doors = 0;
    const char *row = NULL;
    for (size_t i = 0; (row = mon_command_row_at(i, &doors)) != NULL; i++)
    {
        if (strcmp(row, name) == 0)
        {
            return (doors & MON_DOOR_PROMPT) != 0;
        }
    }
    return false;
}

/* ---- the file ---- */

/* A growing text. */
typedef struct
{
    char *p;
    size_t len;
    size_t room;
    bool failed;
} Text;

static void text_put(Text *t, const char *s, size_t n)
{
    if (t->failed)
    {
        return;
    }
    if (t->len + n + 1 > t->room)
    {
        size_t room = (t->room == 0) ? 256 : t->room;
        while (t->len + n + 1 > room)
        {
            room *= 2;
        }
        char *p = realloc(t->p, room);
        if (p == NULL)
        {
            t->failed = true;
            return;
        }
        t->p = p;
        t->room = room;
    }
    memcpy(t->p + t->len, s, n);
    t->len += n;
    t->p[t->len] = '\0';
}

/* One line of the file as plain text into out: no **, no `, a link [NAME](#name) as NAME, the
 * dashes U+2013 and U+2014 as '-', U+2026 as "...", any other non-ASCII character as '?'. */
static void clean_line(const char *s, size_t n, Text *out)
{
    size_t i = 0;
    while (i < n)
    {
        const unsigned char c = (unsigned char)s[i];
        if (c == '*' && i + 1 < n && s[i + 1] == '*')
        {
            i += 2;
            continue;
        }
        if (c == '`')
        {
            i++;
            continue;
        }
        if (c == '[')
        {
            const char *close = memchr(s + i, ']', n - i);
            if (close != NULL && (size_t)(close - s) + 2 < n && close[1] == '(' && close[2] == '#')
            {
                const char *end = memchr(close, ')', n - (size_t)(close - s));
                if (end != NULL)
                {
                    text_put(out, s + i + 1, (size_t)(close - (s + i + 1)));
                    i = (size_t)(end - s) + 1;
                    continue;
                }
            }
        }
        if (c >= 0x80)
        {
            /* One UTF-8 character: its lead byte and continuation bytes. */
            size_t len = 1;
            while (i + len < n && ((unsigned char)s[i + len] & 0xC0) == 0x80)
            {
                len++;
            }
            if (len == 3 && c == 0xE2 && (unsigned char)s[i + 1] == 0x80)
            {
                const unsigned char d = (unsigned char)s[i + 2];
                if (d == 0x93 || d == 0x94)
                {
                    text_put(out, "-", 1);
                }
                else if (d == 0xA6)
                {
                    text_put(out, "...", 3);
                }
                else
                {
                    text_put(out, "?", 1);
                }
            }
            else
            {
                text_put(out, "?", 1);
            }
            i += len;
            continue;
        }
        text_put(out, (const char *)&s[i], 1);
        i++;
    }
}

/* A string member, or NULL. */
static const char *str_of(const cJSON *o, const char *name)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, name);
    return (cJSON_IsString(v) && v->valuestring != NULL) ? v->valuestring : NULL;
}

/* A line of text: the words, then "\n". */
static void put_line(Text *t, const char *s)
{
    text_put(t, s, strlen(s));
    text_put(t, "\n", 1);
}

/* A line of the nd100x help file: Markdown taken out (clean_line), then "\n". */
static void put_clean(Text *t, const char *prefix, const char *s)
{
    text_put(t, prefix, strlen(prefix));
    clean_line(s, strlen(s), t);
    text_put(t, "\n", 1);
}

/* The manual's part of an entry: format with its page, parameters, rules (commands.json "manual",
 * copied from ND-60.128.5 by ndmonlib's tools/gen_command_tests.py). */
static void render_manual(Text *t, const cJSON *e, bool listed)
{
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(e, "manual");
    char line[1200];
    if (!cJSON_IsObject(m))
    {
        if (listed)
        {
            put_line(t, "The manual ND-60.128.5 has no page found for it.");
            text_put(t, "\n", 1);
        }
        return;
    }
    const cJSON *page = cJSON_GetObjectItemCaseSensitive(m, "page");
    const char *format = str_of(m, "format");
    if (cJSON_IsNumber(page))
    {
        (void)snprintf(line, sizeof line, "Format (manual ND-60.128.5, page %d): %s",
                       page->valueint, (format != NULL && format[0] != '\0') ? format : "not read");
    }
    else
    {
        (void)snprintf(line, sizeof line, "Format (manual ND-60.128.5): %s",
                       (format != NULL && format[0] != '\0') ? format : "not read");
    }
    put_line(t, line);
    const cJSON *params = cJSON_GetObjectItemCaseSensitive(m, "parameters");
    if (cJSON_GetArraySize(params) > 0)
    {
        put_line(t, "Parameters (manual):");
        const cJSON *p = NULL;
        cJSON_ArrayForEach(p, params)
        {
            const char *name = str_of(p, "name");
            const char *text = str_of(p, "text");
            (void)snprintf(line, sizeof line, "- %s: %s", (name != NULL) ? name : "?",
                           (text != NULL) ? text : "");
            put_line(t, line);
        }
    }
    const cJSON *rules = cJSON_GetObjectItemCaseSensitive(m, "rules");
    if (cJSON_GetArraySize(rules) > 0)
    {
        put_line(t, "Rules (manual):");
        const cJSON *r = NULL;
        cJSON_ArrayForEach(r, rules)
        {
            if (cJSON_IsString(r))
            {
                put_line(t, r->valuestring);
            }
        }
    }
    text_put(t, "\n", 1);
}

/* What was measured on lane 2 (commands.json "questions", "refusals", "differences",
 * "abbreviation", "notes"; each item names its source there). */
static void render_lane2(Text *t, const cJSON *e)
{
    char line[2400];
    bool any = false;
    const cJSON *q = cJSON_GetObjectItemCaseSensitive(e, "questions");
    const cJSON *r = cJSON_GetObjectItemCaseSensitive(e, "refusals");
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "differences");
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(e, "notes");
    const char *abbrev = str_of(e, "abbreviation");
    const cJSON *it = NULL;
    if (cJSON_GetArraySize(q) > 0)
    {
        put_line(t, "Questions it asks (measured on lane 2):");
        cJSON_ArrayForEach(it, q)
        {
            const char *prompt = str_of(it, "prompt");
            const char *what = str_of(it, "for");
            (void)snprintf(line, sizeof line, "- %s%s%s", (prompt != NULL) ? prompt : "?",
                           (what != NULL) ? " for " : "", (what != NULL) ? what : "");
            put_line(t, line);
        }
        any = true;
    }
    if (cJSON_GetArraySize(r) > 0)
    {
        put_line(t, "Refusals (measured on lane 2):");
        cJSON_ArrayForEach(it, r)
        {
            const char *text = str_of(it, "text");
            const char *when = str_of(it, "when");
            (void)snprintf(line, sizeof line, "- %s%s%s", (text != NULL) ? text : "?",
                           (when != NULL) ? ", " : "", (when != NULL) ? when : "");
            put_line(t, line);
        }
        any = true;
    }
    if (cJSON_GetArraySize(d) > 0)
    {
        put_line(t, "Where the nd100x help file is wrong (lane 2 decides):");
        cJSON_ArrayForEach(it, d)
        {
            const char *what = str_of(it, "what");
            const char *lane2 = str_of(it, "lane2");
            (void)snprintf(line, sizeof line, "- %s: %s", (what != NULL) ? what : "?",
                           (lane2 != NULL) ? lane2 : "");
            put_line(t, line);
        }
        any = true;
    }
    if (abbrev != NULL && abbrev[0] != '\0')
    {
        (void)snprintf(line, sizeof line, "Short form (measured on lane 2): %s", abbrev);
        put_line(t, line);
        any = true;
    }
    if (cJSON_GetArraySize(n) > 0)
    {
        cJSON_ArrayForEach(it, n)
        {
            const char *text = cJSON_IsString(it) ? it->valuestring : str_of(it, "text");
            if (text != NULL)
            {
                (void)snprintf(line, sizeof line, "Note: %s", text);
                put_line(t, line);
                any = true;
            }
        }
    }
    if (any)
    {
        text_put(t, "\n", 1);
    }
}

/* The nd100x help file's part, marked as such: it decides nothing (commands.json README). */
static void render_help_file(Text *t, const cJSON *e)
{
    const cJSON *h = cJSON_GetObjectItemCaseSensitive(e, "help_file");
    if (!cJSON_IsObject(h))
    {
        return;
    }
    put_line(t, "From the nd100x help file (not the manual; where they differ, the manual and lane 2 "
                "win):");
    const char *desc = str_of(h, "description");
    const char *format = str_of(h, "format");
    if (desc != NULL && desc[0] != '\0')
    {
        put_clean(t, "Description: ", desc);
    }
    if (format != NULL && format[0] != '\0')
    {
        put_clean(t, "Format: ", format);
    }
    const cJSON *params = cJSON_GetObjectItemCaseSensitive(h, "parameters");
    const cJSON *it = NULL;
    if (cJSON_GetArraySize(params) > 0)
    {
        put_line(t, "Parameters:");
        cJSON_ArrayForEach(it, params)
        {
            if (cJSON_IsString(it))
            {
                put_clean(t, "- ", it->valuestring);
            }
        }
    }
    const cJSON *rules = cJSON_GetObjectItemCaseSensitive(h, "rules");
    if (cJSON_GetArraySize(rules) > 0)
    {
        put_line(t, "Rules:");
        cJSON_ArrayForEach(it, rules)
        {
            if (cJSON_IsString(it))
            {
                put_clean(t, "- ", it->valuestring);
            }
        }
    }
}

/* One entry of commands.json: where it goes, and its text. */
static void take_entry(SxHelp *h, const cJSON *e)
{
    const char *name = str_of(e, "name");
    const char *group = str_of(e, "group");
    if (name == NULL || group == NULL || name[0] == '\0')
    {
        return;
    }
    const cJSON *hl = cJSON_GetObjectItemCaseSensitive(e, "help_list");
    const bool listed = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(hl, "listed"));
    Entry *at = NULL;
    if (strcmp(group, "sintran") == 0)
    {
        at = listed ? entry_named(h, name) : NULL;
        if (at == NULL)
        {
            at = entry_add(h, name, SX_HELP_FILE_ONLY); /* not in HELP,,,: not shown as SINTRAN's */
        }
    }
    else
    {
        at = entry_add(h, name,
                       (strcmp(group, "service-program") == 0) ? SX_HELP_SERVICE : SX_HELP_ND500);
    }
    if (at == NULL || at->text != NULL)
    {
        return;
    }
    Text t;
    memset(&t, 0, sizeof t);
    render_manual(&t, e, listed && strcmp(group, "sintran") == 0);
    render_lane2(&t, e);
    render_help_file(&t, e);
    while (t.len > 0 && t.p[t.len - 1] == '\n')
    {
        t.p[--t.len] = '\0';
    }
    if (t.failed || t.len == 0)
    {
        free(t.p);
        return;
    }
    at->text = t.p;
}

static void read_file(SxHelp *h, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        (void)snprintf(h->why, sizeof h->why, "the command data %s cannot be read", path);
        return;
    }
    char *buf = malloc(HELP_FILE_MAX + 1);
    const size_t got = (buf != NULL) ? fread(buf, 1, HELP_FILE_MAX + 1, f) : 0;
    (void)fclose(f);
    if (buf == NULL || got > HELP_FILE_MAX)
    {
        (void)snprintf(h->why, sizeof h->why, "the command data %s is too large", path);
        free(buf);
        return;
    }
    buf[got] = '\0';
    cJSON *root = cJSON_Parse(buf);
    free(buf);
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "commands");
    if (!cJSON_IsArray(list))
    {
        (void)snprintf(h->why, sizeof h->why, "the command data %s is not a commands.json", path);
        cJSON_Delete(root);
        return;
    }
    const cJSON *e = NULL;
    cJSON_ArrayForEach(e, list)
    {
        take_entry(h, e);
    }
    cJSON_Delete(root);
}

static int entry_cmp(const void *a, const void *b)
{
    const Entry *x = a;
    const Entry *y = b;
    const int gx = group_of(x->pub.kind);
    const int gy = group_of(y->pub.kind);
    if (gx != gy)
    {
        return gx - gy;
    }
    return strcmp(x->name, y->name);
}

static char *upper_copy(const char *name, const char *text)
{
    const size_t a = strlen(name);
    const size_t b = (text != NULL) ? strlen(text) : 0;
    char *u = malloc(a + b + 2);
    if (u == NULL)
    {
        return NULL;
    }
    for (size_t i = 0; i < a; i++)
    {
        u[i] = (char)toupper((unsigned char)name[i]);
    }
    u[a] = '\n';
    for (size_t i = 0; i < b; i++)
    {
        u[a + 1 + i] = (char)toupper((unsigned char)text[i]);
    }
    u[a + 1 + b] = '\0';
    return u;
}

SxHelp *sx_help_load(const char *path, char *why, size_t whyn)
{
    SxHelp *h = calloc(1, sizeof *h);
    if (h == NULL)
    {
        return NULL;
    }
    bool ok = true;
    for (size_t i = 0; ok && i < g_sx_command_count; i++)
    {
        ok = entry_add(h, g_sx_command_names[i], SX_HELP_COMMAND) != NULL;
    }
    for (size_t i = 0; ok && i < g_sx_own_command_count; i++)
    {
        Entry *e = entry_add(h, g_sx_own_commands[i], SX_HELP_OWN);
        ok = e != NULL;
        if (ok)
        {
            e->text = dup_text((i == SX_OWN_DESCRIBE) ? DESCRIBE_TEXT : EXPLAIN_TEXT);
            ok = e->text != NULL;
        }
    }
    if (ok)
    {
        read_file(h, (path != NULL) ? path : sx_help_path());
    }
    if (ok)
    {
        qsort(h->e, h->count, sizeof *h->e, entry_cmp);
        h->prompt_names = calloc(h->count + 1, sizeof *h->prompt_names);
        h->prompt_index = calloc(h->count + 1, sizeof *h->prompt_index);
        ok = h->prompt_names != NULL && h->prompt_index != NULL;
    }
    for (size_t i = 0; ok && i < h->count; i++)
    {
        Entry *e = &h->e[i];
        e->pub.name = e->name;
        e->pub.text = e->text;
        e->pub.carried_out = (e->pub.kind == SX_HELP_OWN) ||
                             (e->pub.kind == SX_HELP_COMMAND && carried_out(e->name));
        e->upper = upper_copy(e->name, e->text);
        ok = e->upper != NULL;
        if (e->pub.kind == SX_HELP_COMMAND || e->pub.kind == SX_HELP_OWN)
        {
            h->prompt_names[h->prompt_count] = e->name;
            h->prompt_index[h->prompt_count++] = i;
        }
    }
    if (!ok)
    {
        sx_help_free(h);
        return NULL;
    }
    if (why != NULL && whyn > 0)
    {
        (void)snprintf(why, whyn, "%s", h->why);
    }
    return h;
}

void sx_help_free(SxHelp *h)
{
    if (h == NULL)
    {
        return;
    }
    for (size_t i = 0; i < h->count; i++)
    {
        free(h->e[i].name);
        free(h->e[i].text);
        free(h->e[i].upper);
    }
    free(h->e);
    free(h->prompt_names);
    free(h->prompt_index);
    free(h);
}

static SDL_InitState s_shared_init;
static SxHelp *s_shared;

const SxHelp *sx_help_shared(void)
{
    if (SDL_ShouldInit(&s_shared_init))
    {
        s_shared = sx_help_load(NULL, NULL, 0);
        SDL_SetInitialized(&s_shared_init, true);
    }
    return s_shared;
}

const char *sx_help_why(const SxHelp *h)
{
    return (h != NULL) ? h->why : "";
}

size_t sx_help_count(const SxHelp *h)
{
    return (h != NULL) ? h->count : 0;
}

const SxHelpEntry *sx_help_at(const SxHelp *h, size_t i)
{
    return (h != NULL && i < h->count) ? &h->e[i].pub : NULL;
}

/* ---- search ---- */

/* Does every word of q (capitals, words split at spaces) stand in hay? */
static bool all_words(const char *hay, const char *q)
{
    const char *p = q;
    char word[96];
    bool any = false;
    while (*p != '\0')
    {
        while (*p == ' ')
        {
            p++;
        }
        size_t n = 0;
        while (p[n] != '\0' && p[n] != ' ')
        {
            n++;
        }
        if (n == 0)
        {
            break;
        }
        if (n >= sizeof word)
        {
            return false;
        }
        memcpy(word, p, n);
        word[n] = '\0';
        if (strstr(hay, word) == NULL)
        {
            return false;
        }
        any = true;
        p += n;
    }
    return any;
}

/* How well entry e answers q: 0 the name, 1 a short form of the name, 2 in the name, 3 every word
 * in the name or text, -1 not at all. */
static int tier_of(const Entry *e, const char *q, bool one_word)
{
    if (strcmp(e->name, q) == 0)
    {
        return 0;
    }
    if (one_word && sx_command_matches(q, e->name) != 0)
    {
        return 1;
    }
    if (strstr(e->name, q) != NULL)
    {
        return 2;
    }
    return all_words(e->upper, q) ? 3 : -1;
}

size_t sx_help_search(const SxHelp *h, const char *query, size_t *out, size_t max)
{
    if (h == NULL || out == NULL)
    {
        return 0;
    }
    char q[96];
    const char *s = (query != NULL) ? query : "";
    while (*s == ' ')
    {
        s++;
    }
    size_t n = 0;
    while (s[n] != '\0' && n + 1 < sizeof q)
    {
        q[n] = (char)toupper((unsigned char)s[n]);
        n++;
    }
    while (n > 0 && q[n - 1] == ' ')
    {
        n--;
    }
    q[n] = '\0';
    size_t found = 0;
    if (n == 0)
    {
        for (size_t i = 0; i < h->count && found < max; i++)
        {
            out[found++] = i;
        }
        return found;
    }
    const bool one_word = strchr(q, ' ') == NULL;
    for (int tier = 0; tier <= 3; tier++)
    {
        for (size_t i = 0; i < h->count && found < max; i++)
        {
            if (tier_of(&h->e[i], q, one_word) == tier)
            {
                out[found++] = i;
            }
        }
    }
    return found;
}

/* The entry of a name of the @ prompt's group; SX_LOOKUP_NONE when there is none. */
static int index_named(const SxHelp *h, const char *name)
{
    for (size_t i = 0; i < h->prompt_count; i++)
    {
        if (strcmp(h->prompt_names[i], name) == 0)
        {
            return (int)h->prompt_index[i];
        }
    }
    return SX_LOOKUP_NONE;
}

/* As ndmonlib's mon_command_begin: SINTRAN III's list first; the own commands only when the
 * name fits none of it (mon_command_line.h). *list and *count get the list that decided. */
static int lookup_prompt(const char *name, const char *const **list, size_t *count)
{
    *list = g_sx_command_names;
    *count = g_sx_command_count;
    const int at = sx_command_lookup(name, *list, *count);
    if (at != SX_LOOKUP_NONE)
    {
        return at;
    }
    *list = g_sx_own_commands;
    *count = g_sx_own_command_count;
    return sx_command_lookup(name, *list, *count);
}

int sx_help_find(const SxHelp *h, const char *name)
{
    if (h == NULL || name == NULL)
    {
        return SX_LOOKUP_NONE;
    }
    const char *const *list = NULL;
    size_t count = 0;
    const int at = lookup_prompt(name, &list, &count);
    return (at >= 0) ? index_named(h, list[at]) : at;
}

size_t sx_help_fits(const SxHelp *h, const char *name, char *out, size_t n)
{
    if (out != NULL && n > 0)
    {
        out[0] = '\0';
    }
    if (h == NULL || name == NULL)
    {
        return 0;
    }
    char upper[96];
    size_t len = strlen(name);
    if (len == 0 || len >= sizeof upper)
    {
        return 0;
    }
    for (size_t i = 0; i <= len; i++)
    {
        upper[i] = (char)toupper((unsigned char)name[i]);
    }
    const char *const *list = NULL;
    size_t count = 0;
    (void)lookup_prompt(upper, &list, &count);
    size_t fits = 0;
    size_t at = 0;
    for (size_t i = 0; i < count; i++)
    {
        if (sx_command_matches(upper, list[i]) != 0)
        {
            if (out != NULL && n > 0 && at < n)
            {
                const int w = snprintf(out + at, n - at, "%s%s", (fits > 0) ? ", " : "", list[i]);
                at = (w > 0) ? SDL_min(at + (size_t)w, n - 1) : at;
            }
            fits++;
        }
    }
    return fits;
}

/* ---- what is shown ---- */

const char *sx_help_kind_text(SxHelpKind kind)
{
    switch (kind)
    {
    case SX_HELP_COMMAND:
        return "SINTRAN III command";
    case SX_HELP_OWN:
        return "sintranx command (SINTRAN III does not have it)";
    case SX_HELP_FILE_ONLY:
        return "Only in the nd100x help file, not a SINTRAN III command (HELP,,, does not list it)";
    case SX_HELP_SERVICE:
        return "Command of the SINTRAN service program";
    case SX_HELP_ND500:
        return "Command of the ND-500 monitor";
    default:
        return "?";
    }
}

const char *sx_help_mark(const SxHelpEntry *e)
{
    if (e == NULL)
    {
        return "";
    }
    switch (e->kind)
    {
    case SX_HELP_COMMAND:
        return e->carried_out ? "yes" : "not yet";
    case SX_HELP_OWN:
        return "own";
    case SX_HELP_FILE_ONLY:
        return "file";
    case SX_HELP_SERVICE:
        return "service";
    case SX_HELP_ND500:
        return "ND-500";
    default:
        return "";
    }
}

size_t sx_help_row(const SxHelpEntry *e, char *out, size_t n)
{
    if (e == NULL || out == NULL || n == 0)
    {
        return 0;
    }
    const int w = snprintf(out, n, "%-31s %s", e->name, sx_help_mark(e));
    return (w > 0) ? SDL_min((size_t)w, n - 1) : 0;
}

/* Put one line, cut at spaces into lines of at most width characters (0: not cut). */
static void put_wrapped(Text *t, const char *s, size_t n, int width)
{
    while (width > 0 && n > (size_t)width)
    {
        size_t cut = (size_t)width;
        while (cut > 0 && s[cut] != ' ')
        {
            cut--;
        }
        if (cut == 0)
        {
            cut = (size_t)width; /* one word longer than the line */
        }
        text_put(t, s, cut);
        text_put(t, "\n", 1);
        s += cut;
        n -= cut;
        while (n > 0 && *s == ' ')
        {
            s++;
            n--;
        }
    }
    text_put(t, s, n);
    text_put(t, "\n", 1);
}

size_t sx_help_describe(const SxHelp *h, size_t i, int width, char *out, size_t n)
{
    if (out != NULL && n > 0)
    {
        out[0] = '\0';
    }
    const SxHelpEntry *e = sx_help_at(h, i);
    if (e == NULL)
    {
        return 0;
    }
    Text t;
    memset(&t, 0, sizeof t);
    char line[1024]; /* the name (95), why (400) and words */
    put_wrapped(&t, e->name, strlen(e->name), width);
    if (e->kind == SX_HELP_COMMAND || e->kind == SX_HELP_OWN)
    {
        (void)snprintf(line, sizeof line, "%s. Carried out by sintranx: %s.",
                       sx_help_kind_text(e->kind), e->carried_out ? "yes" : "not yet");
    }
    else
    {
        (void)snprintf(line, sizeof line, "%s. Not a command of the @ prompt.",
                       sx_help_kind_text(e->kind));
    }
    put_wrapped(&t, line, strlen(line), width);
    text_put(&t, "\n", 1);
    if (e->text == NULL)
    {
        (void)snprintf(line, sizeof line, "The command data has no text for %s%s%s", e->name,
                       (h->why[0] != '\0') ? ": " : ".", h->why);
        put_wrapped(&t, line, strlen(line), width);
    }
    else
    {
        const char *p = e->text;
        while (*p != '\0')
        {
            const char *nl = strchr(p, '\n');
            const size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
            put_wrapped(&t, p, len, width);
            p += len + ((nl != NULL) ? 1 : 0);
        }
    }
    const size_t need = t.len;
    if (out != NULL && n > 0 && t.p != NULL)
    {
        const size_t k = SDL_min(need, n - 1);
        memcpy(out, t.p, k);
        out[k] = '\0';
    }
    free(t.p);
    return need;
}
