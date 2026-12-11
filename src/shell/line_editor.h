/*
 * line_editor.h - the sintranx shell's command line: SINTRAN III's line editor (S3IMED EDIT),
 * with the PC keys SINTRAN does not use (arrows, history, TAB completion) on top.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner decision, 2026-12-09: the @ prompt gets SINTRAN III's own line editor, ported exactly
 * from S3IMED EDIT 026060 (SINTRAN III VSX/500 L; NDInsight tools/sintran-segment-carver
 * versions/L-VSX-500/re/command-processor/S3CP-PARSER/EDIT.md, and the disassembly
 * re/segments-ref/041-S3IMED/041-S3IMED.asm). The new line is edited against the OLD line, the
 * line typed before it, with the 32 control keys of the table at 026016. The PC keys that
 * SINTRAN does not use stay: arrow left and right, Home, End and Delete move and edit inside
 * the line; arrow up and down walk the history. Where both want the same key (TAB and
 * BACKSPACE), the setting shared decides: SX_SHARED_SINTRAN (the default) gives TAB the tab
 * stops and BACKSPACE (010, CTRL-H) the copy of the rest of the old line; SX_SHARED_PC gives TAB
 * the completion and BACKSPACE (and DEL) the PC delete. The setting is
 * SINTRANX/settings/LINE-EDITOR.json, key "line_editor_shared_keys" (shell.c).
 *
 * The SINTRAN part is ndmonlib's (mon_line_edit.c, moved there from this file with the owner's
 * permission), so the @ prompt and MONED (a program's device-0 read) run the one port on the
 * session's one old line, as SINTRAN III does.
 *
 * The editor writes nothing itself. For the keys SINTRAN handles it leaves the bytes SINTRAN
 * prints in echo / echo_len (the terminal driver's echo of a typed character included) and sets
 * echoed; the shell writes them as they are. For the PC keys echoed is false and the shell draws
 * the line from text, len and pos.
 *
 * How the PC keys and EDIT fit together (sintranx's own, SINTRAN has no cursor keys):
 * - EDIT's new-line position (B-145) is always the end of the line. A SINTRAN control key
 *   typed with the cursor inside the line first moves the cursor to the end.
 * - A printing character typed with the cursor inside the line is put in at the cursor; at the
 *   end it is EDIT's CWRIT. Either way the old-line position moves on by one in overwrite mode.
 * - Arrow keys, history and completion do not move the old-line position.
 *
 * A line is at most SX_EDIT_MAX characters. EDIT's buffer holds 104 bytes with the CR (CREAD /
 * CWRIT check index 150 at 027257); what EDIT does on the 105th byte (a text through B-35 and a
 * CR stored) is not ported: the character is refused (src/docs/BUGS.md S65).
 *
 * No locks: one editor belongs to the one thread that runs that terminal's shell.
 */
#ifndef SX_LINE_EDITOR_H
#define SX_LINE_EDITOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ndmon/mon_line_edit.h"

#define SX_EDIT_MAX     MON_EDIT_MAX /* characters in a line; with its CR 104 (EDIT 027257, index 150) */
/* Room for a copy of the line being edited: with cut_long it holds up to MON_EDIT_CUT (104)
 * characters before the cut, one more than SX_EDIT_MAX (MonLineEdit.text). */
#define SX_EDIT_TEXT    (MON_EDIT_CUT + 1)
#define SX_HISTORY_MAX  100 /* lines kept in the history */
#define SX_CANDS_MAX    256 /* completion candidates kept for one TAB */
#define SX_ECHO_MAX     MON_EDIT_ECHO_MAX /* bytes one key can print (CTRL-R: LF, old line, CR LF, new line) */

/**
 * Completion source: the names that can complete word. first is true when word is the first
 * word of the line (a command or a program), false for a later word (a file name). Writes up
 * to max pointers to names that stay valid until the next call, and returns how many it found
 * (which can be more than max).
 */
typedef size_t (*SxCompleteFn)(void *ctx, const char *word, bool first, const char **out,
                               size_t max);

/** Who gets the keys both SINTRAN and the PC want: TAB (011) and BACKSPACE (010). */
typedef enum
{
    SX_SHARED_SINTRAN = 0, /* TAB = tab stops (026255), BACKSPACE = CTRL-H (026237), DEL = CTRL-A */
    SX_SHARED_PC           /* TAB = completion, BACKSPACE and DEL = delete left of the cursor */
} SxSharedKeys;

typedef enum
{
    SX_EDIT_MORE = 0, /* the key was taken; the line goes on */
    SX_EDIT_DONE,     /* the line is complete in text */
    SX_EDIT_LIST,     /* TAB twice with several candidates: show cands[0..cand_count) */
    SX_EDIT_STOP      /* a key whose case was not measured (MonLineEdit.not_measured names it):
                       * the caller stops the line by name */
} SxEditResult;

typedef struct
{
    /* SINTRAN III's EDIT (ndmonlib mon_line_edit.h): the new line, its cursor, the old line, the
     * echo of the last key. e points at the terminal session's one editor (sx_editor_attach),
     * which ndmonlib's MONED shares for a program's device-0 read; own until attached. */
    MonLineEdit *e;
    MonLineEdit own;
    SxSharedKeys shared;

    /* history and draft hold copies of MonLineEdit.text, so they are as large as it is: ndmonlib
     * 13a33bb made text MON_EDIT_CUT + 1 bytes (MONED's cut at index 150), and SX_EDIT_MAX + 1
     * failed the -Werror=format-truncation build at the snprintf copies in line_editor.c. */
    char history[SX_HISTORY_MAX][sizeof((MonLineEdit *)0)->text]; /* history[0] is the oldest */
    size_t history_count;
    size_t browse;                 /* history line shown; history_count = the new line */
    char draft[sizeof((MonLineEdit *)0)->text]; /* the new line, kept while browsing the history */

    SxCompleteFn complete;
    void *complete_ctx;
    bool last_was_tab;
    const char *cands[SX_CANDS_MAX];
    size_t cand_count;
} SxEditor;

/**
 * @brief Make an editor with an empty history and an empty old line; shared keys SINTRAN's,
 *        not a display terminal, lower case changed to upper.
 * @param ed       The editor.
 * @param complete The completion source; NULL for no completion.
 * @param ctx      Passed to complete.
 */
void sx_editor_init(SxEditor *ed, SxCompleteFn complete, void *ctx);

/**
 * @brief Edit on the given SINTRAN editor (the terminal session's, MonSession.line_edit) instead
 *        of the editor's own. The display and lower-case settings of the own one are copied.
 * @param ed   The editor.
 * @param core The session's editor; NULL goes back to the own one.
 */
void sx_editor_attach(SxEditor *ed, MonLineEdit *core);

/**
 * @brief Start a new empty line. The line ended last becomes the old line (EDIT 026111: the
 *        command buffer is copied into the old buffer up to its CR); the history stays.
 * @param ed The editor; NULL does nothing.
 */
void sx_editor_begin(SxEditor *ed);

/**
 * @brief The display form of CTRL-A, -Q, -W from the terminal's type word (input datafield word
 *        -17, CTTYP, as SET-TERMINAL-TYPE stores it): on when bits 13 and 14 are both set
 *        (ndmonlib mon_edit_display_type, VDUTT 026655; lane 2, nd-lang
 *        docs/measurements/at-prompt-edit-lane2-2026-12-10.md section 3: 166147B rubs out with
 *        BS SP BS, the word 103 and 0 print ^, \ and _ CR LF). Call it before each line, as the
 *        type can change between lines.
 * @param ed   The editor; NULL does nothing.
 * @param type The terminal's type word (mon_get_terminal_type).
 */
void sx_editor_set_display_type(SxEditor *ed, int type);

/**
 * @brief Take one key.
 *
 * Bytes 0..255 are SINTRAN's (bit 7 dropped, ETCI 027157): 040..176 are stored, a-} as A-]
 * unless keep_lower; DEL (177) is CTRL-A (026126); 000..037 go through EDIT's control table
 * (026016) unless the shared-key setting gives TAB, BACKSPACE and DEL to the PC.
 * SX_KEY_LEFT/RIGHT/HOME/END move the cursor; SX_KEY_DELETE removes the character under it;
 * SX_KEY_UP/DOWN show the previous/next history line. A line that ends goes into the history
 * (not when empty or the same as the newest history line).
 *
 * @param ed  The editor.
 * @param key The key: a byte 0..255 or an SX_KEY_ code from console.h.
 * The 105th byte of a line is cut as SINTRAN III's EDIT does at the @ prompt (MonLineEdit.cut_long,
 * set by sx_editor_begin; lane 2, nd-lang docs/measurements/at-prompt-edit-lane2-2026-12-10.md
 * section 1): the line starts again and "\r\nTOO LONG STRING\r\n" comes before RETURN's CR LF,
 * or before the output of CTRL-A or CTRL-Q typed after the cut. A key after a cut whose case was
 * not measured gives SX_EDIT_STOP; e->not_measured says which.
 *
 * @return SX_EDIT_DONE, SX_EDIT_LIST, SX_EDIT_STOP or SX_EDIT_MORE (also when ed is NULL).
 */
SxEditResult sx_editor_key(SxEditor *ed, int key);

#endif
