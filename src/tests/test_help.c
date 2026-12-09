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
 * default; ndmonlib 753fbd6 on, with each command's manual page as "manual" "text"): the
 * description of every command is compared with that page line by line.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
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

/* The whole file read into memory (malloc); NULL when it cannot be read. */
static char *read_whole(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        return NULL;
    }
    char *buf = malloc(16u * 1024u * 1024u + 1u);
    const size_t got = (buf != NULL) ? fread(buf, 1, 16u * 1024u * 1024u, f) : 0;
    (void)fclose(f);
    if (buf != NULL)
    {
        buf[got] = '\0';
    }
    return buf;
}

/* Does the line hold only ASCII? */
static bool ascii(const char *s)
{
    for (; *s != '\0'; s++)
    {
        if ((unsigned char)*s >= 0x80)
        {
            return false;
        }
    }
    return true;
}

/* Words a user must never see: names for the tools and ways of working behind the help. */
/* (The manual itself says "measured" of histograms and program logs: only the forms of ours.) */
static const char *const INTERNAL[] = {"LANE 2",    "LANE2",       "LANE-2",   "PROBE",
                                       "CARVE",     "ND100X",      "MEASURED ON", "HELP FILE",
                                       "NDMONLIB",  "GOLDEN",      "ORACLE",   "NOT BUILT"};

static void no_internal_word(const char *name, const char *out)
{
    for (size_t w = 0; w < sizeof INTERNAL / sizeof INTERNAL[0]; w++)
    {
        const size_t n = strlen(INTERNAL[w]);
        for (const char *p = out; *p != '\0'; p++)
        {
            size_t k = 0;
            while (k < n && p[k] != '\0' && toupper((unsigned char)p[k]) == INTERNAL[w][k])
            {
                k++;
            }
            if (k == n)
            {
                printf("help: %s shows the word %s\n", name, INTERNAL[w]);
                CHECK(k != n);
                break;
            }
        }
    }
    /* an M-number of ndmonlib's BUGS.md: M and two or three digits standing alone */
    for (const char *p = out; *p != '\0'; p++)
    {
        if (*p == 'M' && (p == out || !isalnum((unsigned char)p[-1])) &&
            isdigit((unsigned char)p[1]) && isdigit((unsigned char)p[2]) &&
            (!isdigit((unsigned char)p[3]) || !isalnum((unsigned char)p[4])) &&
            !isalnum((unsigned char)p[isdigit((unsigned char)p[3]) ? 4 : 3]))
        {
            printf("help: %s shows an M-number at %.10s\n", name, p);
            CHECK(false);
            break;
        }
    }
}

/* The description of every SINTRAN III command is the manual's page, whole and in the manual's
 * order (commands.json "manual" "text"), under the name and at most one line of ours; nothing
 * of the other fields, no internal word, nothing cut; cut at 79 columns, the same words. */
static void test_help_description(void)
{
    SxHelp *h = load();
    static char out[262144];
    static char wide[262144];
    char *json = read_whole(sx_help_path());
    cJSON *root = (json != NULL) ? cJSON_Parse(json) : NULL;
    CHECK(root != NULL);
    size_t compared = 0;
    const cJSON *e = NULL;
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(root, "commands"))
    {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(e, "name");
        const cJSON *grp = cJSON_GetObjectItemCaseSensitive(e, "group");
        /* a name can be both a SINTRAN III command and an ND-500 monitor command (WHO-IS-ON) */
        const bool listed = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(
            cJSON_GetObjectItemCaseSensitive(e, "help_list"), "listed"));
        const SxHelpKind want = listed ? SX_HELP_COMMAND
                                : (strcmp(grp->valuestring, "service-program") == 0) ? SX_HELP_SERVICE
                                : (strcmp(grp->valuestring, "nd500-monitor") == 0) ? SX_HELP_ND500
                                                                                   : SX_HELP_COMMAND;
        int at = -1;
        for (size_t k = 0; k < sx_help_count(h); k++)
        {
            if (strcmp(sx_help_at(h, k)->name, name->valuestring) == 0 &&
                sx_help_at(h, k)->kind == want)
            {
                at = (int)k;
                break;
            }
        }
        if (strcmp(grp->valuestring, "sintran") == 0 && !listed)
        {
            CHECK(at < 0); /* not a SINTRAN III command: not shown as one */
            continue;
        }
        CHECK(at >= 0);
        if (at < 0)
        {
            continue;
        }
        const size_t need = sx_help_describe(h, (size_t)at, 0, out, sizeof out);
        CHECK(need > 0 && need < sizeof out);
        no_internal_word(name->valuestring, out);
        const SxHelpEntry *he = sx_help_at(h, (size_t)at);
        /* the head: the name, one line of ours at most, a blank line */
        char head[300];
        (void)snprintf(head, sizeof head, "%s\n%s\n", name->valuestring,
                       (he->kind == SX_HELP_COMMAND && !he->carried_out)
                           ? "Not available yet in sintranx.\n"
                       : (he->kind == SX_HELP_SERVICE)
                           ? "Command of the SINTRAN service program.\n"
                       : (he->kind == SX_HELP_ND500) ? "Command of the ND-500 monitor.\n"
                                                     : "");
        CHECK(strncmp(out, head, strlen(head)) == 0);
        const cJSON *lines =
            cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(e, "manual"), "text");
        if (cJSON_GetArraySize(lines) > 0)
        {
            /* every line of the manual, in order, as it stands (ASCII lines exactly; a line with
             * the manual's own characters up to the first of them) and nothing after the last */
            const char *p = out + strlen(head);
            const cJSON *l = NULL;
            cJSON_ArrayForEach(l, lines)
            {
                const char *s = l->valuestring;
                const char *nl = strchr(p, '\n');
                const size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
                size_t k = strlen(s);
                if (!ascii(s))
                {
                    k = 0;
                    while ((unsigned char)s[k] < 0x80)
                    {
                        k++;
                    }
                    CHECK(len >= k);
                }
                else
                {
                    CHECK(len == k);
                }
                if (strncmp(p, s, k) != 0)
                {
                    printf("help: %s differs from the manual at: %s\n", name->valuestring, s);
                    CHECK(false);
                    break;
                }
                p += len + ((nl != NULL) ? 1 : 0);
            }
            CHECK(*p == '\0');
            /* no line ends with ':' and nothing after it */
            size_t n = strlen(out);
            while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == ' '))
            {
                n--;
            }
            if (n > 0 && out[n - 1] == ':')
            {
                printf("help: %s ends with ':' and nothing after it\n", name->valuestring);
                CHECK(false);
            }
            compared++;
        }
        /* cut at 79: no line longer, and the same words in the same order */
        (void)sx_help_describe(h, (size_t)at, 79, wide, sizeof wide);
        size_t run = 0;
        for (const char *q = wide; *q != '\0'; q++)
        {
            run = (*q == '\n') ? 0 : run + 1;
            CHECK(run <= 79);
            if (run > 79)
            {
                break;
            }
        }
        const char *a = out;
        const char *b = wide;
        for (;;)
        {
            while (*a == ' ' || *a == '\n')
            {
                a++;
            }
            while (*b == ' ' || *b == '\n')
            {
                b++;
            }
            if (*a == '\0' || *b == '\0' || *a != *b)
            {
                break;
            }
            a++;
            b++;
        }
        CHECK(*a == '\0' && *b == '\0');
    }
    CHECK(compared >= 240); /* 245 pages of the manual (ndmonlib 753fbd6) */
    /* LIST-FILES: rule 3 whole, with the file specification after its ':' */
    (void)sx_help_describe(h, (size_t)index_of(h, "LIST-FILES"), 0, out, sizeof out);
    CHECK(strncmp(out, "LIST-FILES\n\nFunction:\n", 22) == 0);
    CHECK(strstr(out, "contain the following parameters:\n\n   "
                      "system(user(password:project)).(directory:user)file:type;version") != NULL);
    /* WHO-IS-ON: the help file calls it an ND-500 monitor command; HELP,,, lists it: the manual's page */
    (void)sx_help_describe(h, (size_t)index_of(h, "WHO-IS-ON"), 0, out, sizeof out);
    CHECK(strstr(out, "List logical device numbers and name of users logged in.") != NULL);
    /* START-SERVERS: HELP,,, lists it, the manual has no page: said so, nothing else */
    (void)sx_help_describe(h, (size_t)index_of(h, "START-SERVERS"), 0, out, sizeof out);
    CHECK(strstr(out, "The manual ND-60.128.5 has no page for START-SERVERS.") != NULL);
    /* the own commands: their text, no internal word */
    (void)sx_help_describe(h, (size_t)index_of(h, "EXPLAIN"), 79, out, sizeof out);
    no_internal_word("EXPLAIN", out);
    /* Data that cannot be read still gives every command, without a text, and says why. */
    char why[400] = "";
    SxHelp *none = sx_help_load("/nonexistent/commands.json", why, sizeof why);
    CHECK(none != NULL && strstr(why, "cannot be read") != NULL);
    CHECK(sx_help_count(none) == g_sx_command_count + g_sx_own_command_count);
    sx_help_free(none);
    cJSON_Delete(root);
    free(json);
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
