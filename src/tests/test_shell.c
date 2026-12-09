/*
 * test_shell.c - line editing, command lookup and the command loop (src/shell).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdio.h>
#include <string.h>

#include "command_lookup.h"
#include "commands_table.h"
#include "console.h"
#include "line_editor.h"
#include "shell.h"
#include "test.h"

/* The Users Guide's own example (ND-60.050.06, "The Second Command"): the two commands
 * LOAD-BINARY and LIST-FILE. */
static const char *const GUIDE_NAMES[] = {"LOAD-BINARY", "LIST-FILE"};

static void test_lookup_guide_examples(void)
{
    const size_t n = 2;
    CHECK(sx_command_lookup("LOAD", GUIDE_NAMES, n) == 0);
    CHECK(sx_command_lookup("LOAD-B", GUIDE_NAMES, n) == 0);
    CHECK(sx_command_lookup("L-BINARY", GUIDE_NAMES, n) == 0);
    CHECK(sx_command_lookup("LO-BI", GUIDE_NAMES, n) == 0);
    CHECK(sx_command_lookup("LIST-FI", GUIDE_NAMES, n) == 1);
    CHECK(sx_command_lookup("L-FIL", GUIDE_NAMES, n) == 1);
    CHECK(sx_command_lookup("LI-FI", GUIDE_NAMES, n) == 1);
    CHECK(sx_command_lookup("L", GUIDE_NAMES, n) == SX_LOOKUP_AMBIGUOUS);
}

static void test_lookup_case_and_misses(void)
{
    const size_t n = 2;
    CHECK(sx_command_lookup("li-fi", GUIDE_NAMES, n) == 1);
    CHECK(sx_command_lookup("LIST-FILE-X", GUIDE_NAMES, n) == SX_LOOKUP_NONE); /* too many parts */
    CHECK(sx_command_lookup("LIX", GUIDE_NAMES, n) == SX_LOOKUP_NONE);
    CHECK(sx_command_lookup("", GUIDE_NAMES, n) == SX_LOOKUP_NONE);
    CHECK(sx_command_lookup(NULL, GUIDE_NAMES, n) == SX_LOOKUP_NONE);
}

static void test_lookup_full_name_wins(void)
{
    /* "CC" is the full name CC and also the start of CC-LONGER: the full name is taken, not
     * AMBIGUOUS (the rule of BUGS.md S3, not yet measured). */
    static const char *const names[] = {"CC-LONGER", "CC"};
    CHECK(sx_command_lookup("CC", names, 2) == 1);
}

static void test_lookup_real_table(void)
{
    int i = sx_command_lookup("LI-FI", g_sx_command_names, g_sx_command_count);
    CHECK(i >= 0 && strcmp(g_sx_command_names[i], "LIST-FILES") == 0);
    i = sx_command_lookup("DEL-FILE", g_sx_command_names, g_sx_command_count);
    CHECK(i >= 0 && strcmp(g_sx_command_names[i], "DELETE-FILE") == 0);
    CHECK(g_sx_command_count == 252u); /* ndmonlib metadata/sintran_commands.txt */
}

/* Type a string of keys into the editor; returns the last result. */
static SxEditResult type_keys(SxEditor *ed, const int *keys, size_t n)
{
    SxEditResult r = SX_EDIT_MORE;
    for (size_t i = 0; i < n; i++)
    {
        r = sx_editor_key(ed, keys[i]);
    }
    return r;
}

static SxEditResult type_text(SxEditor *ed, const char *s)
{
    SxEditResult r = SX_EDIT_MORE;
    for (; *s != '\0'; s++)
    {
        r = sx_editor_key(ed, (unsigned char)*s);
    }
    return r;
}

static SxEditor g_ed; /* large: kept off the stack */

static void test_editor_cursor_keys(void)
{
    sx_editor_init(&g_ed, NULL, NULL);
    g_ed.shared = SX_SHARED_PC; /* TAB completes, BACKSPACE and DEL delete */
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "LIST");
    const int left2[] = {(int)SX_KEY_LEFT, (int)SX_KEY_LEFT};
    (void)type_keys(&g_ed, left2, 2);
    (void)type_text(&g_ed, "-");
    CHECK(strcmp(g_ed.text, "LI-ST") == 0 && g_ed.pos == 3);
    const int home_del[] = {(int)SX_KEY_HOME, (int)SX_KEY_DELETE};
    (void)type_keys(&g_ed, home_del, 2);
    CHECK(strcmp(g_ed.text, "I-ST") == 0 && g_ed.pos == 0);
    const int end_bs[] = {(int)SX_KEY_END, 0x08, 0x7F};
    (void)type_keys(&g_ed, end_bs, 3);
    CHECK(strcmp(g_ed.text, "I-") == 0 && g_ed.pos == 2);
    const int edges[] = {(int)SX_KEY_RIGHT, (int)SX_KEY_HOME, (int)SX_KEY_LEFT, 0x08};
    (void)type_keys(&g_ed, edges, 4);
    CHECK(strcmp(g_ed.text, "I-") == 0 && g_ed.pos == 0); /* nothing past either end */
    CHECK(type_text(&g_ed, "\r") == SX_EDIT_DONE);
}

static void test_editor_line_limit(void)
{
    sx_editor_init(&g_ed, NULL, NULL);
    sx_editor_begin(&g_ed);
    for (int i = 0; i < SX_EDIT_MAX + 10; i++)
    {
        (void)sx_editor_key(&g_ed, 'x');
    }
    CHECK(SX_EDIT_MAX == 103); /* 104 bytes with the CR: EDIT 027257 index 150 */
    CHECK(g_ed.len == SX_EDIT_MAX && g_ed.text[SX_EDIT_MAX] == '\0');
    (void)sx_editor_key(&g_ed, 0x02); /* CTRL-B with no old line: BELL, nothing stored */
    CHECK(g_ed.len == SX_EDIT_MAX);
    CHECK(g_ed.echo_len == 1 && g_ed.echo[0] == '\a');
}

/* Type text then key into a fresh line whose old line is old; the echo of the LAST key. */
static const char *edit_after(const char *old, const char *text, int key, bool display)
{
    static char echo[SX_ECHO_MAX + 1];
    sx_editor_init(&g_ed, NULL, NULL);
    g_ed.display = display;
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, old);
    (void)type_text(&g_ed, "\r");
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, text);
    (void)sx_editor_key(&g_ed, key);
    memcpy(echo, g_ed.echo, g_ed.echo_len);
    echo[g_ed.echo_len] = '\0';
    return echo;
}

/* The control keys of table 026016 not covered by a lane-2 vector, each against its address
 * (derived from the code, not measured). */
static void test_editor_sintran_copy_keys(void)
{
    /* CTRL-C 026176: one old character copied and printed. */
    CHECK(strcmp(edit_after("WXYZ", "A", 003, false), "X") == 0 && strcmp(g_ed.text, "AX") == 0);
    /* CTRL-B 026434 (and CTRL-S): one old character skipped, % printed. */
    CHECK(strcmp(edit_after("WXYZ", "A", 002, false), "%") == 0 && g_ed.old_pos == 2);
    CHECK(strcmp(edit_after("WXYZ", "A", 023, false), "%") == 0 && strcmp(g_ed.text, "A") == 0);
    /* CTRL-H 026237: the rest of the old line copied, not its CR; the line goes on. */
    CHECK(strcmp(edit_after("WXYZ", "A", 010, false), "XYZ") == 0 && strcmp(g_ed.text, "AXYZ") == 0);
    CHECK(strcmp(edit_after("WX", "AB", 010, false), "\a") == 0); /* old position on the CR */
    /* CTRL-F 026230: the rest copied, nothing printed, the line ends. */
    sx_editor_init(&g_ed, NULL, NULL);
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "WXYZ\r");
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "A");
    CHECK(sx_editor_key(&g_ed, 006) == SX_EDIT_DONE && g_ed.echo_len == 0);
    CHECK(strcmp(g_ed.text, "AXYZ") == 0);
    /* CTRL-L 026303: 014 stored, CR LF, the line ends. */
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "A");
    CHECK(sx_editor_key(&g_ed, 014) == SX_EDIT_DONE && strcmp(g_ed.text, "A\014") == 0);
    /* CTRL-U 026456: the old line copied to the next tab stop (stop 8: 7 characters). */
    CHECK(strcmp(edit_after("ABCDEFGHIJ", "", 025, false), "ABCDEFG") == 0);
    CHECK(strcmp(edit_after("ABC", "", 025, false), "ABC\a") == 0); /* the old CR first: BELL */
}

static void test_editor_sintran_search_keys(void)
{
    /* CTRL-O 026311 then x: copy up to, not including, x. */
    (void)edit_after("WXYZ", "", 017, false);
    CHECK(g_ed.pending == 017 && g_ed.echo_len == 0);
    (void)sx_editor_key(&g_ed, 'y'); /* ETCI makes it Y; the driver echoes y */
    CHECK(strcmp(g_ed.text, "WX") == 0 && g_ed.old_pos == 2);
    CHECK(g_ed.echo_len == 3 && memcmp(g_ed.echo, "yWX", 3) == 0);
    /* CTRL-Z 032: up to and including x. */
    (void)edit_after("WXYZ", "", 032, false);
    (void)sx_editor_key(&g_ed, 'Y');
    CHECK(strcmp(g_ed.text, "WXY") == 0 && g_ed.old_pos == 3);
    /* CTRL-P 020: skip up to, not including, x; % each. CTRL-X 030: including x. */
    (void)edit_after("WXYZ", "", 020, false);
    (void)sx_editor_key(&g_ed, 'Y');
    CHECK(g_ed.len == 0 && g_ed.old_pos == 2 && memcmp(g_ed.echo, "Y%%", 3) == 0);
    (void)edit_after("WXYZ", "", 030, false);
    (void)sx_editor_key(&g_ed, 'Y');
    CHECK(g_ed.len == 0 && g_ed.old_pos == 3 && memcmp(g_ed.echo, "Y%%%", 4) == 0);
    /* Not in the rest of the old line: BELL (SRCHO 026711). */
    (void)edit_after("WXYZ", "", 017, false);
    (void)sx_editor_key(&g_ed, 'Q');
    CHECK(g_ed.len == 0 && g_ed.echo_len == 2 && g_ed.echo[1] == '\a');
    /* CTRL-V 026522: x stored as it is; a control character printed & and x + 100. */
    (void)edit_after("", "A", 026, false);
    (void)sx_editor_key(&g_ed, 001);
    CHECK(strcmp(g_ed.text, "A\001") == 0 && g_ed.echo_len == 2 && memcmp(g_ed.echo, "&A", 2) == 0);
}

static void test_editor_sintran_retype_keys(void)
{
    /* CTRL-R 026402: LF, the rest of the old line, CR LF, the new line. */
    CHECK(strcmp(edit_after("WXYZ", "AB", 022, false), "\nYZ\r\nAB") == 0);
    /* CTRL-T 026443: CR LF, a space for each new character, then as CTRL-R from 026404. */
    CHECK(strcmp(edit_after("WXYZ", "AB", 024, false), "\r\n  YZ\r\nAB") == 0);
}

static void test_editor_sintran_display_terminal(void)
{
    /* VDUTT 026655 set: CTRL-A, CTRL-Q and CTRL-W rub out with BS SP BS (VDUBS 026667). */
    CHECK(strcmp(edit_after("", "XYZ", 001, true), "\b \b") == 0 && strcmp(g_ed.text, "XY") == 0);
    CHECK(strcmp(edit_after("", "XY", 021, true), "\b \b\b \b") == 0 && g_ed.len == 0);
    CHECK(strcmp(edit_after("", "A BC", 027, true), "\b \b\b \b") == 0 &&
          strcmp(g_ed.text, "A ") == 0);
    /* Not a display terminal: CTRL-A on an empty line is BELL (026165). */
    CHECK(strcmp(edit_after("", "", 001, false), "\a") == 0);
    CHECK(strcmp(edit_after("", "X", 0177, false), "^") == 0 && g_ed.len == 0); /* DEL 026126 */
}

/* The setting "pc": BACKSPACE and DEL delete left of the cursor, TAB completes; the SINTRAN
 * control keys stay. */
static void test_editor_pc_shared_keys(void)
{
    sx_editor_init(&g_ed, NULL, NULL);
    g_ed.shared = SX_SHARED_PC;
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "FOX\bO");
    CHECK(strcmp(g_ed.text, "FOO") == 0);
    (void)sx_editor_key(&g_ed, 001); /* CTRL-A stays SINTRAN's */
    CHECK(strcmp(g_ed.text, "FO") == 0 && g_ed.echoed && g_ed.echo[0] == '^');
    (void)sx_editor_key(&g_ed, '\t');
    CHECK(strcmp(g_ed.text, "FO") == 0 && !g_ed.echoed);
}

static void test_editor_history(void)
{
    sx_editor_init(&g_ed, NULL, NULL);
    g_ed.shared = SX_SHARED_PC; /* TAB completes, BACKSPACE and DEL delete */
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "ONE\r");
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "TWO\r");
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "TWO\r"); /* the same as the newest: not kept twice */
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "\r"); /* empty: not kept */
    CHECK(g_ed.history_count == 2);
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "dra");
    const int up[] = {(int)SX_KEY_UP};
    const int down[] = {(int)SX_KEY_DOWN};
    (void)type_keys(&g_ed, up, 1);
    CHECK(strcmp(g_ed.text, "TWO") == 0 && g_ed.pos == 3);
    (void)type_keys(&g_ed, up, 1);
    CHECK(strcmp(g_ed.text, "ONE") == 0);
    (void)type_keys(&g_ed, up, 1); /* nothing older */
    CHECK(strcmp(g_ed.text, "ONE") == 0);
    (void)type_keys(&g_ed, down, 1);
    (void)type_keys(&g_ed, down, 1);
    CHECK(strcmp(g_ed.text, "DRA") == 0); /* the line being typed comes back (ETCI: upper case) */
    (void)type_keys(&g_ed, down, 1);
    CHECK(strcmp(g_ed.text, "DRA") == 0);
}

static void test_editor_history_drops_oldest(void)
{
    sx_editor_init(&g_ed, NULL, NULL);
    char line[16];
    for (int i = 0; i < SX_HISTORY_MAX + 5; i++)
    {
        sx_editor_begin(&g_ed);
        (void)snprintf(line, sizeof line, "L%d\r", i);
        (void)type_text(&g_ed, line);
    }
    CHECK(g_ed.history_count == SX_HISTORY_MAX);
    CHECK(strcmp(g_ed.history[0], "L5") == 0);
}

static const char *const COMP_NAMES[] = {"LIST-FILES", "LIST-FRIENDS", "LOGOUT", "DELETE-FILE"};

static size_t comp_fake(void *ctx, const char *word, bool first, const char **out, size_t max)
{
    int *calls = (int *)ctx;
    (*calls)++;
    if (!first)
    {
        return 0;
    }
    size_t n = 0;
    for (size_t i = 0; i < 4; i++)
    {
        if (sx_command_matches(word, COMP_NAMES[i]) != 0 && n < max)
        {
            out[n] = COMP_NAMES[i];
            n++;
        }
    }
    return n;
}

static void test_editor_tab_one_candidate(void)
{
    int calls = 0;
    sx_editor_init(&g_ed, comp_fake, &calls);
    g_ed.shared = SX_SHARED_PC; /* TAB completes, BACKSPACE and DEL delete */
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "de\t");
    CHECK(strcmp(g_ed.text, "DELETE-FILE ") == 0 && g_ed.pos == 12);
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "lo\t"); /* an abbreviation: LO matches LOGOUT only */
    CHECK(strcmp(g_ed.text, "LOGOUT ") == 0);
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "li-fi\t"); /* LI-FI: LIST-FILES only (FRIENDS does not start FI) */
    CHECK(strcmp(g_ed.text, "LIST-FILES ") == 0);
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "li-f\t"); /* LI-F: both; not a plain prefix, so nothing changes */
    CHECK(strcmp(g_ed.text, "LI-F") == 0);
    CHECK(calls == 4);
}

static void test_editor_tab_extends_then_lists(void)
{
    int calls = 0;
    sx_editor_init(&g_ed, comp_fake, &calls);
    g_ed.shared = SX_SHARED_PC; /* TAB completes, BACKSPACE and DEL delete */
    sx_editor_begin(&g_ed);
    CHECK(type_text(&g_ed, "list\t") == SX_EDIT_MORE);
    CHECK(strcmp(g_ed.text, "LIST-F") == 0); /* both candidates start with LIST-F */
    CHECK(type_text(&g_ed, "\t") == SX_EDIT_LIST); /* second TAB in a row: list them */
    CHECK(g_ed.cand_count == 2);
    (void)type_text(&g_ed, "R\t");
    CHECK(strcmp(g_ed.text, "LIST-FRIENDS ") == 0);
}

static void test_editor_tab_later_word(void)
{
    int calls = 0;
    sx_editor_init(&g_ed, comp_fake, &calls);
    g_ed.shared = SX_SHARED_PC; /* TAB completes, BACKSPACE and DEL delete */
    sx_editor_begin(&g_ed);
    (void)type_text(&g_ed, "LIST-FILES de\t"); /* not the first word: no commands */
    CHECK(strcmp(g_ed.text, "LIST-FILES DE") == 0);
}

/* Row `row` of the console grid without trailing blanks. */
static const char *grid_row(SxConsole *c, int row)
{
    static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    static char line[SX_CONSOLE_COLS + 1];
    int col;
    int cur_row;
    (void)sx_console_snapshot(c, grid, &col, &cur_row);
    memcpy(line, grid[row], SX_CONSOLE_COLS);
    int n = SX_CONSOLE_COLS;
    while (n > 0 && line[n - 1] == ' ')
    {
        n--;
    }
    line[n] = '\0';
    return line;
}

/* Type keys into a fresh console, run the shell with no session until the keys are used up, and
 * give back every byte written with CR taken out (as tools/bak_compare.py keeps lane 2's bytes). */
static const char *shell_bytes(const char *keys)
{
    static char got[4096];
    static char raw[4096];
    SxConsole *c = sx_console_create();
    for (const char *k = keys; *k != '\0'; k++)
    {
        (void)sx_console_put_key(c, (uint8_t)*k);
    }
    sx_console_close(c);
    (void)sx_shell_run(c, NULL, NULL);
    const size_t n = sx_console_output_since(c, 0, raw, sizeof raw - 1, NULL);
    size_t m = 0;
    for (size_t i = 0; i < n; i++)
    {
        if (raw[i] != '\r')
        {
            got[m++] = raw[i];
        }
    }
    got[m] = '\0';
    sx_console_destroy(c);
    return got;
}

/* S32: a key typed at the end of the line is echoed once, as lane 2 shows (bak-corpus
 * second.expected/01.out: the typed line, then the line end). BACKSPACE (010) is SINTRAN's
 * CTRL-H (026237) by default: with no old line it rings the BELL and takes nothing off. */
static void test_shell_echo_once(void)
{
    const char *got = shell_bytes("LI\r");
    CHECK(strcmp(got, "@LI\nAMBIGUOUS COMMAND\n@") == 0);
    got = shell_bytes("FOX\bO\r");
    CHECK(strcmp(got, "@FOX\aO\nFOXO: no such command or program\n@") == 0);
}

/* True when got begins with want. */
static bool starts_with(const char *got, const char *want)
{
    return strncmp(got, want, strlen(want)) == 0;
}

/* The line-editing vectors of SINTRAN III's EDIT (S3IMED 026060), NDInsight
 * sintran-segment-carver versions/L-VSX-500/re/command-processor/S3CP-PARSER TEST-VECTORS.md.
 * V2, V3, V4, V7 and V8 were measured on lane 2 (terminal 1, a terminal that is not a display:
 * the echo shows ^, _ and \); V40-V43 are derived from the code at the address given. The shell
 * runs with no session, so a word that is no command comes back as "<WORD>: no such command or
 * program": that shows the line EDIT handed over. */
static void test_shell_vector_v2_ctrl_a(void)
{
    /* CTRL-A (026164): one character back; not a display terminal: ^ printed. */
    CHECK(starts_with(shell_bytes("XYZ\001\001\001CC\r"), "@XYZ^^^CC\nCC: "));
}

static void test_shell_vector_v3_ctrl_q(void)
{
    /* CTRL-Q (026360-026400): the whole line goes; _ and CR LF printed. */
    CHECK(starts_with(shell_bytes("GARBAGE\021CC\r"), "@GARBAGE_\nCC\nCC: "));
}

static void test_shell_vector_v4_lower_case(void)
{
    /* ETCI 027170: a-} become A-] as they are read; the driver's echo keeps the typed case. */
    CHECK(strcmp(shell_bytes("abc\r"), "@abc\nABC: no such command or program\n@") == 0);
}

static void test_shell_vector_v7_ctrl_d(void)
{
    /* CTRL-D (026205): the rest of the old line is copied and printed, CR LF, the line ends. */
    CHECK(strcmp(shell_bytes("WXYZ\r\004\r"),
                 "@WXYZ\nWXYZ: no such command or program\n"
                 "@WXYZ\nWXYZ: no such command or program\n"
                 "@\n\n@") == 0);
}

static void test_shell_vector_v8_ctrl_w(void)
{
    /* CTRL-W (026540): the word before goes, the space before it stays; one \ printed. */
    CHECK(starts_with(shell_bytes("XYZ ABC\027\027CC\r"), "@XYZ ABC\\\\CC\nCC: "));
}

static void test_shell_vector_v40_insert_mode(void)
{
    /* CTRL-E (026216): < insert on, > off; in insert mode the old-line position stays (026144). */
    CHECK(starts_with(shell_bytes("WXYZ\rAB\005CD\005\004"),
                      "@WXYZ\nWXYZ: no such command or program\n"
                      "@AB<CD>YZ\nABCDYZ: no such command or program\n"));
}

static void test_shell_vector_v41_tab(void)
{
    /* TAB (026255): spaces to the stop; stops 8, 14, 30, ... (table 026003). The stop taken is
     * the first with stop - 1 - position >= 0, and the loop (JNC 026301) runs at least once. */
    CHECK(starts_with(shell_bytes("\tX\r"), "@       X\n"));
    CHECK(starts_with(shell_bytes("ABCDEFG\tX\r"), "@ABCDEFG X\n"));
    CHECK(starts_with(shell_bytes("ABCDEFGH\tX\r"), "@ABCDEFGH     X\n"));
}

static void test_shell_vector_v42_ctrl_y(void)
{
    /* CTRL-Y (026612): the rest of the old line copied without echo, CR LF, then the line starts
     * again empty with this line as the old line (026107). */
    CHECK(starts_with(shell_bytes("WXYZ\rAB\031\004"),
                      "@WXYZ\nWXYZ: no such command or program\n"
                      "@AB\nABYZ\nABYZ: no such command or program\n"));
}

static void test_shell_vector_v43_escape(void)
{
    /* ESC (table 026051 -> 026122): BELL. */
    CHECK(starts_with(shell_bytes("\033X\r"), "@\aX\n"));
}

/* S36: a bare RETURN prints the echo's line end and the command loop's line end before the
 * prompt (lane 2, bak-corpus second.expected/24.out; S3CP OPCOM 050346 calls CRLF before every
 * prompt). */
static void test_shell_bare_return(void)
{
    CHECK(strcmp(shell_bytes("\r"), "@\n\n@") == 0);
}

/* S33: a line whose first character is a blank is an empty line: nothing runs (lane 2,
 * bak-corpus second.expected/07.out). */
static void test_shell_leading_blank(void)
{
    CHECK(strcmp(shell_bytes(" LI\r"), "@ LI\n\n@") == 0);
}

static void test_shell_session(void)
{
    SxConsole *c = sx_console_create();
    const char *keys = "li-fi\rL\rFOO,1\r\r";
    for (const char *k = keys; *k != '\0'; k++)
    {
        CHECK(sx_console_put_key(c, (uint8_t)*k) == 0);
    }
    sx_console_close(c); /* the shell reads the keys typed, then ends */
    CHECK(sx_shell_run(c, NULL, NULL) == 0);
    CHECK(strcmp(grid_row(c, 0), "@li-fi") == 0);
    /* No session given: ndmonlib carries out LIST-FILES, but only for a session; and the
     * ambiguous answer is the shell's copy of SINTRAN III's text (ndmonlib prints it when
     * there is a session). */
    CHECK(strcmp(grid_row(c, 1), "LIST-FILES: not done: no SINTRAN session for this terminal") ==
          0);
    CHECK(strcmp(grid_row(c, 2), "@L") == 0);
    CHECK(strcmp(grid_row(c, 3), "AMBIGUOUS COMMAND") == 0);
    CHECK(strcmp(grid_row(c, 4), "@FOO,1") == 0);
    CHECK(strcmp(grid_row(c, 5), "FOO: no such command or program") ==
          0);
    CHECK(strcmp(grid_row(c, 6), "@") == 0); /* empty line: an empty row, then the prompt */
    CHECK(strcmp(grid_row(c, 7), "") == 0);
    CHECK(strcmp(grid_row(c, 8), "@") == 0);
    sx_console_destroy(c);
}

static void test_shell_history_and_edit(void)
{
    SxConsole *c = sx_console_create();
    /* li-fi RETURN, arrow up (li-fi again), Home, Delete, Delete, 'de' -> de-fi RETURN */
    const int keys[] = {'l', 'i', '-', 'f', 'i', '\r', (int)SX_KEY_UP, (int)SX_KEY_HOME,
                        (int)SX_KEY_DELETE, (int)SX_KEY_DELETE, 'd', 'e', '\r'};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)keys[i]) == 0);
    }
    sx_console_close(c);
    CHECK(sx_shell_run(c, NULL, NULL) == 0);
    CHECK(strcmp(grid_row(c, 2), "@DE-FI") == 0); /* the edited line, drawn over cleanly; ETCI
                                                     * stored it in upper case */
    /* No session given: ndmonlib carries out DELETE-FILE, but only for a session. */
    CHECK(strcmp(grid_row(c, 3), "DELETE-FILE: not done: no SINTRAN session for this terminal") ==
          0);
    sx_console_destroy(c);
}

/* EXIT, written in full and in any case, ends the shell with 1 while the window is open. */
static void test_shell_exit(void)
{
    static const char *const LINES[] = {"exit\r", "@EXIT\r", "Exit  \r"};
    for (size_t i = 0; i < 3; i++)
    {
        SxConsole *c = sx_console_create();
        for (const char *p = LINES[i]; *p != '\0'; p++)
        {
            CHECK(sx_console_put_key(c, (uint16_t)(unsigned char)*p) == 0);
        }
        CHECK(sx_shell_run(c, NULL, NULL) == 1);
        sx_console_destroy(c);
    }
}

const TestCase shell_tests[] = {
    {"shell_exit", test_shell_exit},
    {"lookup_guide_examples", test_lookup_guide_examples},
    {"lookup_case_and_misses", test_lookup_case_and_misses},
    {"lookup_full_name_wins", test_lookup_full_name_wins},
    {"lookup_real_table", test_lookup_real_table},
    {"editor_cursor_keys", test_editor_cursor_keys},
    {"editor_line_limit", test_editor_line_limit},
    {"editor_history", test_editor_history},
    {"editor_history_drops_oldest", test_editor_history_drops_oldest},
    {"editor_tab_one_candidate", test_editor_tab_one_candidate},
    {"editor_tab_extends_then_lists", test_editor_tab_extends_then_lists},
    {"editor_tab_later_word", test_editor_tab_later_word},
    {"shell_history_and_edit", test_shell_history_and_edit},
    {"shell_session", test_shell_session},
    {"shell_echo_once", test_shell_echo_once},
    {"shell_bare_return", test_shell_bare_return},
    {"shell_leading_blank", test_shell_leading_blank},
    {"editor_sintran_copy_keys", test_editor_sintran_copy_keys},
    {"editor_sintran_search_keys", test_editor_sintran_search_keys},
    {"editor_sintran_retype_keys", test_editor_sintran_retype_keys},
    {"editor_sintran_display_terminal", test_editor_sintran_display_terminal},
    {"editor_pc_shared_keys", test_editor_pc_shared_keys},
    {"shell_vector_v2_ctrl_a", test_shell_vector_v2_ctrl_a},
    {"shell_vector_v3_ctrl_q", test_shell_vector_v3_ctrl_q},
    {"shell_vector_v4_lower_case", test_shell_vector_v4_lower_case},
    {"shell_vector_v7_ctrl_d", test_shell_vector_v7_ctrl_d},
    {"shell_vector_v8_ctrl_w", test_shell_vector_v8_ctrl_w},
    {"shell_vector_v40_insert_mode", test_shell_vector_v40_insert_mode},
    {"shell_vector_v41_tab", test_shell_vector_v41_tab},
    {"shell_vector_v42_ctrl_y", test_shell_vector_v42_ctrl_y},
    {"shell_vector_v43_escape", test_shell_vector_v43_escape},
    {NULL, NULL},
};
