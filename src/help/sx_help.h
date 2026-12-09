/*
 * sx_help.h - the SINTRAN help: every command with its description, searched as the user types.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Where the text comes from: ndmonlib's test/commands/commands.json, one entry a command, read at
 * run time through the ndmonlib in the build (SX_HELP_FILE_DEFAULT, set by the build to the
 * submodule's copy, or to NDMONLIB's) or from the file the environment variable SX_HELP_FILE names.
 * sintranx keeps no copy. It holds, per command, what lane 2 measured (questions, refusals, where
 * the help file is wrong), the manual ND-60.128.5's format, parameters and rules, and the text of
 * nd100x's help file (docs/SINTRAN-Commands.md, the one its glass terminal shows), which is not
 * the manual: 102 of its 162 formats differ from the manual's and 76 of the 252 commands are not
 * in it (ndmonlib test/commands/README.md). A description shows lane 2 and the manual first and the
 * help file's text last, marked as the help file's.
 *
 * The entries: every command of ndmonlib's list (metadata/sintran_commands.txt, the 252 HELP,,,
 * printed on lane 2), sintranx's own commands (shell/own_commands.h), the names only the help file
 * has (not shown as SINTRAN III commands), the SINTRAN service program's commands and the ND-500
 * monitor's commands. "Carried out" is read from ndmonlib's command list (mon_command_row_at, the
 * @ prompt's door) and from TADADM's three (tad/tad.h); it is never kept here.
 *
 * Threads: an SxHelp is read only after sx_help_load; sx_help_shared is loaded once, by whichever
 * thread asks first.
 */
#ifndef SX_HELP_H
#define SX_HELP_H

#include <stdbool.h>
#include <stddef.h>

typedef enum
{
    SX_HELP_COMMAND = 0, /* a SINTRAN III command at the @ prompt (ndmonlib's list) */
    SX_HELP_OWN,         /* a command sintranx has and SINTRAN III does not */
    SX_HELP_FILE_ONLY,   /* only in the nd100x help file: not a SINTRAN III command of HELP,,, */
    SX_HELP_SERVICE,     /* a command of the SINTRAN service program (*NAME) */
    SX_HELP_ND500        /* a command of the ND-500 monitor */
} SxHelpKind;

typedef struct
{
    const char *name;  /* upper case */
    SxHelpKind kind;
    const char *text;  /* the description from commands.json (sx_help.c take_entry); NULL: none */
    bool carried_out;  /* sintranx carries it out at the @ prompt */
} SxHelpEntry;

typedef struct SxHelp SxHelp;

/**
 * @brief The help file sintranx reads: SX_HELP_FILE when set, else the build's default.
 * @return The path; never NULL.
 */
const char *sx_help_path(void);

/**
 * @brief Read a help file. A commands.json that cannot be read still gives every command of ndmonlib's list
 *        and the own commands, with no description; why says so.
 * @param path The file; NULL: sx_help_path().
 * @param why  Gets "" or why the file gave nothing; may be NULL.
 * @param whyn Room in why.
 * @return The help, or NULL when out of memory.
 */
SxHelp *sx_help_load(const char *path, char *why, size_t whyn);

/** @brief Free a help from sx_help_load; NULL is allowed. */
void sx_help_free(SxHelp *h);

/**
 * @brief The help of the running program, read once (sx_help_path) and kept to the end.
 * @return The help; NULL only when out of memory.
 */
const SxHelp *sx_help_shared(void);

/** @brief Why the help file gave nothing ("" when it was read). */
const char *sx_help_why(const SxHelp *h);

/** @brief How many entries. */
size_t sx_help_count(const SxHelp *h);

/** @brief Entry i (sorted: commands A to Z, then the service program's, then the ND-500 monitor's). */
const SxHelpEntry *sx_help_at(const SxHelp *h, size_t i);

/**
 * @brief The entries a search finds, best first: the name itself; then names the query is a
 *        short form of, by the @ prompt's rule (shell/command_lookup.h: each part the start of the
 *        same part, LI-FI is LIST-FILES); then names that hold the query; then entries that hold
 *        every word of the query in the name or the description. Case does not matter. An empty
 *        query finds every entry, in order.
 * @param h     The help.
 * @param query What was typed; NULL as "".
 * @param out   Gets entry indexes.
 * @param max   Room in out.
 * @return How many were found (at most max).
 */
size_t sx_help_search(const SxHelp *h, const char *query, size_t *out, size_t max);

/**
 * @brief The command a name stands for at the @ prompt, as ndmonlib finds it: a SINTRAN III
 *        command of its list by the @ prompt's rule (a full name wins), and only when the name
 *        fits none of them an own command (mon_command_line.h mon_command_begin). So EXP is
 *        EXPAND-FILE and EXPL is EXPLAIN.
 * @param h    The help.
 * @param name As typed.
 * @return The entry index; SX_LOOKUP_NONE or SX_LOOKUP_AMBIGUOUS (command_lookup.h).
 */
int sx_help_find(const SxHelp *h, const char *name);

/**
 * @brief The names that fit a short form (as sx_help_find), ", " between them, for an answer to an
 *        ambiguous name.
 * @return How many fit; out holds as many as there is room for.
 */
size_t sx_help_fits(const SxHelp *h, const char *name, char *out, size_t n);

/** @brief What a kind is, in words ("SINTRAN III command", ...). */
const char *sx_help_kind_text(SxHelpKind kind);

/**
 * @brief The mark the help window's list shows for an entry: "yes" or "not yet" for a SINTRAN
 *        III command (carried out or not), "own" for an own command, "file" (in the help file only),
 *        "service", "ND-500"; at most 7 characters.
 */
const char *sx_help_mark(const SxHelpEntry *e);

/**
 * @brief One row of the help window's list: the name, padded, then the mark.
 * @return The length written.
 */
size_t sx_help_row(const SxHelpEntry *e, char *out, size_t n);

/**
 * @brief An entry's description to show: the name, a line saying what it is and whether sintranx
 *        carries it out, an empty line, then the text (or that the help file has none), each
 *        line cut into lines of at most width characters at spaces. Plain ASCII; "\n" ends a
 *        line.
 * @param h     The help.
 * @param i     The entry.
 * @param width Characters a line; 0: not cut.
 * @param out   Gets the text, ended by 0; cut short when it does not fit.
 * @param n     Room in out.
 * @return The length the whole text needs.
 */
size_t sx_help_describe(const SxHelp *h, size_t i, int width, char *out, size_t n);

#endif
