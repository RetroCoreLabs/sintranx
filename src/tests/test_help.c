/*
 * test_help.c - the SINTRAN help (help/sx_help.h): search, short forms, a description, the
 * carried-out mark, and that the own commands change no SINTRAN III short form.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The data is ndmonlib's test/commands/commands.json in the build's ndmonlib (the build's
 * default; ndmonlib b334fd0 on): LIST-FILES has the manual's page 172 with its format and
 * parameters and the help file's "Lists files"; MODE has lane-2 questions; SET-TERMINAL-TYPE a
 * difference; START only the help file's section; START-SERVERS no text at all.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "command_lookup.h"
#include "commands_table.h"
#include "ndmon/mon_command_line.h"
#include "own_commands.h"
#include "sx_help.h"
#include "test.h"

static SxHelp *load(void)
{
    char why[400] = "?";
    SxHelp *h = sx_help_load(NULL, why, sizeof why);
    CHECK(h != NULL);
    CHECK(why[0] == '\0');
    if (why[0] != '\0')
    {
        printf("help: %s\n", why);
    }
    return h;
}

static int index_of(const SxHelp *h, const char *name)
{
    for (size_t i = 0; i < sx_help_count(h); i++)
    {
        if (strcmp(sx_help_at(h, i)->name, name) == 0)
        {
            return (int)i;
        }
    }
    return -1;
}

static bool found_in(const SxHelp *h, const size_t *hits, size_t n, const char *name)
{
    for (size_t i = 0; i < n; i++)
    {
        if (strcmp(sx_help_at(h, hits[i])->name, name) == 0)
        {
            return true;
        }
    }
    return false;
}

/* Every command of ndmonlib's list is an entry, and the own ones; an empty search finds all. */
static void test_help_entries(void)
{
    SxHelp *h = load();
    for (size_t i = 0; i < g_sx_command_count; i++)
    {
        const int at = index_of(h, g_sx_command_names[i]);
        CHECK(at >= 0 && sx_help_at(h, (size_t)at)->kind == SX_HELP_COMMAND);
    }
    CHECK(index_of(h, "EXPLAIN") >= 0 && index_of(h, "DESCRIBE") >= 0);
    CHECK(index_of(h, "ASCII-DUMP") >= 0); /* the service program's section */
    static size_t hits[4096];
    CHECK(sx_help_search(h, "", hits, 4096) == sx_help_count(h));
    CHECK(sx_help_search(h, "   ", hits, 4096) == sx_help_count(h));
    sx_help_free(h);
}

/* The name itself comes first; a short form by the @ prompt's rule finds the command; words of
 * the description find it too, in any case. */
static void test_help_search(void)
{
    SxHelp *h = load();
    static size_t hits[4096];
    size_t n = sx_help_search(h, "list-files", hits, 4096);
    CHECK(n > 0 && strcmp(sx_help_at(h, hits[0])->name, "LIST-FILES") == 0);
    n = sx_help_search(h, "LI-FI", hits, 4096);
    CHECK(found_in(h, hits, n, "LIST-FILES"));
    CHECK(!found_in(h, hits, n, "ABORT"));
    n = sx_help_search(h, "passive state", hits, 4096);
    CHECK(found_in(h, hits, n, "ABORT"));
    CHECK(!found_in(h, hits, n, "LIST-FILES"));
    n = sx_help_search(h, "nothing-has-this-name-or-word", hits, 4096);
    CHECK(n == 0);
    sx_help_free(h);
}

/* sx_help_find takes the short forms the @ prompt takes. */
static void test_help_short_forms(void)
{
    SxHelp *h = load();
    CHECK(sx_help_find(h, "li-fi") == index_of(h, "LIST-FILES"));
    CHECK(sx_help_find(h, "LO-BI") == index_of(h, "LOAD-BINARY"));
    CHECK(sx_help_find(h, "EXPL") == index_of(h, "EXPLAIN"));
    CHECK(sx_help_find(h, "DES") == index_of(h, "DESCRIBE"));
    CHECK(sx_help_find(h, "EXP") == index_of(h, "EXPAND-FILE"));
    CHECK(sx_help_find(h, "L") == SX_LOOKUP_AMBIGUOUS);
    CHECK(sx_help_find(h, "XYZZY") == SX_LOOKUP_NONE);
    char fits[2000];
    CHECK(sx_help_fits(h, "CRE-FI", fits, sizeof fits) == 1 && strcmp(fits, "CREATE-FILE") == 0);
    CHECK(sx_help_fits(h, "LIST-F", fits, sizeof fits) > 1 && strstr(fits, "LIST-FILES") != NULL);
    sx_help_free(h);
}

/* The description from commands.json: the manual's format, parameters and rules first, what lane 2
 * measured next, the nd100x help file's text last and marked as such; plain text, cut at the
 * width. A name only the help file has is not called a SINTRAN III command. */
static void test_help_description(void)
{
    SxHelp *h = load();
    static char out[65536];
    const int lf = index_of(h, "LIST-FILES");
    CHECK(lf >= 0);
    const size_t need = sx_help_describe(h, (size_t)lf, 0, out, sizeof out);
    CHECK(need > 0 && need < sizeof out);
    CHECK(strncmp(out, "LIST-FILES\n", 11) == 0);
    const char *manual =
        strstr(out, "Format (manual ND-60.128.5, page 172): @LIST-FILES <file name>,<output file>");
    const char *param = strstr(out, "- <output file>: destination of the list (default = TERMINAL).");
    const char *file = strstr(out, "From the nd100x help file (not the manual");
    const char *file_text = strstr(out, "Description: Lists files");
    CHECK(manual != NULL && param != NULL && file != NULL && file_text != NULL);
    CHECK(manual < param && param < file && file < file_text);
    CHECK(strstr(out, "**") == NULL && strchr(out, '`') == NULL);
    /* Lane 2: MODE's questions; SET-TERMINAL-TYPE: where the help file is wrong. */
    (void)sx_help_describe(h, (size_t)index_of(h, "MODE"), 0, out, sizeof out);
    CHECK(strstr(out, "Questions it asks (measured on lane 2):") != NULL &&
          strstr(out, "- INPUT FILE: ") != NULL);
    (void)sx_help_describe(h, (size_t)index_of(h, "SET-TERMINAL-TYPE"), 0, out, sizeof out);
    CHECK(strstr(out, "Where the nd100x help file is wrong (lane 2 decides):") != NULL);
    /* Cut at 40: no line longer. */
    (void)sx_help_describe(h, (size_t)lf, 40, out, sizeof out);
    size_t run = 0;
    size_t longest = 0;
    for (const char *p = out; *p != '\0'; p++)
    {
        run = (*p == '\n') ? 0 : run + 1;
        longest = (run > longest) ? run : longest;
    }
    CHECK(longest <= 40);
    /* START is only in the help file: not a SINTRAN III command. */
    const int start = index_of(h, "START");
    CHECK(start >= 0 && sx_help_at(h, (size_t)start)->kind == SX_HELP_FILE_ONLY);
    CHECK(!sx_help_at(h, (size_t)start)->carried_out);
    (void)sx_help_describe(h, (size_t)start, 0, out, sizeof out);
    CHECK(strstr(out, "Only in the nd100x help file, not a SINTRAN III command") != NULL);
    CHECK(strstr(out, "SINTRAN III command.") == NULL);
    CHECK(sx_help_find(h, "START") != start);
    /* START-SERVERS: no manual page, no help-file section, nothing from lane 2: said so. */
    const int ss = index_of(h, "START-SERVERS");
    CHECK(ss >= 0);
    (void)sx_help_describe(h, (size_t)ss, 0, out, sizeof out);
    CHECK(strstr(out, "The manual ND-60.128.5 has no page found for it.") != NULL);
    CHECK(strstr(out, "From the nd100x help file") == NULL);
    /* Data that cannot be read still gives every command, without a text, and says why. */
    char why[400] = "";
    SxHelp *none = sx_help_load("/nonexistent/commands.json", why, sizeof why);
    CHECK(none != NULL && strstr(why, "cannot be read") != NULL);
    CHECK(sx_help_count(none) == g_sx_command_count + g_sx_own_command_count);
    sx_help_free(none);
    sx_help_free(h);
}

/* The mark: ndmonlib's list at the @ prompt's door decides (mon_command_row_at), TADADM's three
 * are sintranx's (tad.h), the own ones are own. */
static void test_help_carried_out_mark(void)
{
    SxHelp *h = load();
    size_t rows = 0;
    size_t yes = 0;
    for (size_t i = 0; i < sx_help_count(h); i++)
    {
        const SxHelpEntry *e = sx_help_at(h, i);
        if (e->kind != SX_HELP_COMMAND)
        {
            continue;
        }
        unsigned doors = 0;
        const char *row = NULL;
        bool has = strcmp(e->name, "START-TADADM") == 0 || strcmp(e->name, "STOP-TADADM") == 0 ||
                   strcmp(e->name, "TADADM") == 0;
        for (size_t r = 0; (row = mon_command_row_at(r, &doors)) != NULL; r++)
        {
            if (strcmp(row, e->name) == 0 && (doors & MON_DOOR_PROMPT) != 0)
            {
                has = true;
            }
        }
        CHECK(e->carried_out == has);
        CHECK(strcmp(sx_help_mark(e), has ? "yes" : "not yet") == 0);
        rows += has ? 1u : 0u;
        yes += e->carried_out ? 1u : 0u;
    }
    CHECK(rows > 3 && rows < g_sx_command_count && yes == rows);
    const SxHelpEntry *lf = sx_help_at(h, (size_t)index_of(h, "LIST-FILES"));
    CHECK(lf != NULL && lf->carried_out);
    char row[200];
    CHECK(sx_help_row(lf, row, sizeof row) > 0 && strncmp(row, "LIST-FILES ", 11) == 0 &&
          strstr(row, " yes") != NULL);
    const SxHelpEntry *ex = sx_help_at(h, (size_t)index_of(h, "EXPLAIN"));
    CHECK(ex != NULL && ex->carried_out && strcmp(sx_help_mark(ex), "own") == 0);
    sx_help_free(h);
}

/* Every short form of every command of ndmonlib's list (each part cut to 1, 2, ... characters,
 * with 1 to all of its parts) is found by the help's @ lookup as by SINTRAN III's list alone,
 * and ndmonlib sees no clash in the own list. A form that fits nothing in SINTRAN III's list is
 * the only one an own command can take. */
static void test_help_own_change_no_short_form(void)
{
    SxHelp *h = load();
    CHECK(mon_command_own_clash(g_sx_own_commands, g_sx_own_command_count) == 0);
    size_t forms = 0;
    for (size_t c = 0; c < g_sx_command_count; c++)
    {
        const char *name = g_sx_command_names[c];
        char parts[8][40];
        size_t count = 0;
        const char *p = name;
        while (*p != '\0' && count < 8)
        {
            size_t n = strcspn(p, "-");
            (void)snprintf(parts[count++], sizeof parts[0], "%.*s", (int)n, p);
            p += n + ((p[n] == '-') ? 1 : 0);
        }
        for (size_t k = 1; k <= count; k++)
        {
            for (size_t len = 1; len <= 32; len++)
            {
                char form[200] = "";
                size_t at = 0;
                for (size_t i = 0; i < k; i++)
                {
                    at += (size_t)snprintf(form + at, sizeof form - at, "%s%.*s",
                                           (i > 0) ? "-" : "", (int)len, parts[i]);
                }
                const int sintran =
                    sx_command_lookup(form, g_sx_command_names, g_sx_command_count);
                const int got = sx_help_find(h, form);
                if (sintran >= 0)
                {
                    CHECK(got >= 0 && strcmp(sx_help_at(h, (size_t)got)->name,
                                             g_sx_command_names[sintran]) == 0);
                }
                else
                {
                    CHECK(sintran == SX_LOOKUP_AMBIGUOUS && got == SX_LOOKUP_AMBIGUOUS);
                }
                forms++;
            }
        }
    }
    CHECK(forms > 10000);
    sx_help_free(h);
}

const TestCase help_tests[] = {
    {"help_entries", test_help_entries},
    {"help_search", test_help_search},
    {"help_short_forms", test_help_short_forms},
    {"help_description", test_help_description},
    {"help_carried_out_mark", test_help_carried_out_mark},
    {"help_own_change_no_short_form", test_help_own_change_no_short_form},
    {NULL, NULL},
};
