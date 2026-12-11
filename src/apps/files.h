/*
 * files.h - the file browser, a native sintranx program: users on the left, the chosen user's
 * files in the middle, the chosen file's details on the right.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner request, 2026-12-02 (src/docs/plan-native-apps.md step 4). The browser runs in a
 * SINTRAN session of its own, as the desktop's user, and sees only what that user may see:
 * every answer comes through the native door (native.h), checked with SINTRAN's file rights.
 * A double click on a program file (:PROG, :BPUN, :DOM) asks the desktop to start it in a new
 * terminal window.
 *
 * Runs on the UI thread. The calls into the kernel wait for the kernel thread, which answers
 * in well under a frame for the directory sizes of a SINTRAN pack.
 */
#ifndef FILES_H
#define FILES_H

#include <stdbool.h>
#include <stddef.h>

#include "native.h"
#include "native_programs.h"
#include "run.h"
#include "ui.h"

#define SX_FILES_USERS_MAX 64   /* users shown */
#define SX_FILES_FILES_MAX 1024 /* files of one user shown */
#define SX_FILES_INFO_LINES 16

typedef struct SxFiles SxFiles;

/** What a click asks of the desktop. */
typedef enum
{
    SX_FILES_NOTHING = 0,
    SX_FILES_START_PROGRAM, /* start SxFilesAction.program in a new terminal */
    SX_FILES_EDIT           /* open SxFilesAction.program, a text file, in the text editor */
} SxFilesActionKind;

typedef struct
{
    SxFilesActionKind kind;
    char program[SX_NATIVE_USER_MAX + SX_NATIVE_FILE_MAX + 4]; /* (USER)NAME:TYPE */
} SxFilesAction;

/**
 * @brief Start a browser: a terminal session of its own and a door into the kernel; the user
 *        list is read at once.
 * @param r The runner.
 * @param user The user it runs as.
 * @param login The log-in session it belongs to (session.h).
 * @return The browser, or NULL (no runner, out of memory).
 */
SxFiles *sx_files_create(SxRunner *r, const char *user, uint32_t login);

/** @brief End a browser and its session (NULL: nothing). */
void sx_files_destroy(SxRunner *r, SxFiles *f);

/**
 * @brief The browser as a row of the native subsystem; started by its name, "File browser". The
 *        host given to sx_native_add is the SxRunner. The desktop draws it: sx_native_instance
 *        gives the SxFiles.
 */
const SxNativeProgram *sx_files_program(void);

/** @brief The user the browser runs as. */
const char *sx_files_user(const SxFiles *f);

/** @brief The three areas of the browser in its content rectangle: users, files, details. */
void sx_files_layout(SxRect content, SxRect *users, SxRect *files, SxRect *info);

/**
 * @brief A mouse click at x, y (desktop pixels) in the browser's content rectangle.
 * @param f The browser.
 * @param content The browser window's content rectangle.
 * @param x Point.
 * @param y Point.
 * @param clicks 1 for a click, 2 for a double click.
 * @param out Gets what the desktop must do.
 */
void sx_files_click(SxFiles *f, SxRect content, int x, int y, int clicks, SxFilesAction *out);

/**
 * @brief Open the chosen file as a double click on its row does (the File menu's Open).
 * @param f The browser.
 * @param out Gets what the desktop must do; SX_FILES_NOTHING when no file is chosen or the
 *            chosen one is neither a program nor a text file.
 */
void sx_files_open_chosen(const SxFiles *f, SxFilesAction *out);

/**
 * @brief The mouse wheel at x, y (desktop pixels) over the browser: the list under the point
 *        scrolls 3 rows a step, steps above 0 towards its top (the wheel turned away from the
 *        user), and stops at its first and last rows.
 */
void sx_files_wheel(SxFiles *f, SxRect content, int x, int y, int steps);

/** @brief Draw the browser in its content rectangle. */
void sx_files_draw(SDL_Renderer *r, const SxFiles *f, SxRect content);

/** @brief The text of the details panel, for tests and the MCP server; count lines. */
const char *const *sx_files_info(const SxFiles *f, size_t *count);

/** @brief The rows of the users and files lists, for tests. */
const char *const *sx_files_user_rows(const SxFiles *f, size_t *count);
const char *const *sx_files_file_rows(const SxFiles *f, size_t *count);

/**
 * @brief The browser as text, for the MCP tool window_read: "list Users", "list <user>" and
 *        "panel Details", each followed by its rows indented. A list row gives the point a
 *        click on it takes, x,y in the content rectangle ("-" when scrolled out of view), the
 *        chosen row marked "> ".
 * @param f The browser.
 * @param content The browser window's content rectangle (desktop pixels).
 * @param origin The point the places are counted from (desktop pixels): the content's top left,
 *        or the menu bar's when the window has one above its content.
 * @param out Receives the text.
 * @param n Room in out.
 * @return Bytes written.
 */
size_t sx_files_read(const SxFiles *f, SxRect content, SxRect origin, char *out, size_t n);

#endif /* FILES_H */
