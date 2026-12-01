/*
 * wm.h - the sintranx desktop's window manager: where each window is, which is in front,
 * which has the keyboard, and what a mouse click hits. No drawing here, so it is unit-tested
 * without a display; main.c draws what this keeps.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The desktop is the host window. Inside it: windows that can be anywhere and overlap, each
 * with a title bar and a close box, and a taskbar along the bottom with a "New terminal" button
 * and one button per window. A window's contents are of a kind: a terminal today, a drawing
 * surface later (nd-lang docs/plan-modern-sintran.md section 11). The window manager keeps an
 * opaque pointer to the contents and does not look inside.
 *
 * Threads: used by the UI thread only.
 */
#ifndef SX_WM_H
#define SX_WM_H

#include <stdbool.h>
#include <stddef.h>

#define SX_WM_MAX_WINDOWS 32
#define SX_WM_TITLE_MAX   32
#define SX_WM_TITLE_H     20  /* title bar height, pixels */
#define SX_WM_BORDER      2   /* border around the contents, pixels */
#define SX_WM_TASKBAR_H   32  /* taskbar height, pixels */
#define SX_WM_NEW_BTN_W   120 /* width of the "New terminal" button */
#define SX_WM_TASK_BTN_W  140 /* width of one window's taskbar button */

typedef struct
{
    int x;
    int y;
    int w;
    int h;
} SxRect;

typedef enum
{
    SX_CONTENT_TERMINAL = 0
} SxContentKind;

typedef struct
{
    int id;                          /* stays the same while the window lives; never reused */
    char title[SX_WM_TITLE_MAX + 1];
    SxRect frame;                    /* the whole window: border, title bar, contents */
    SxContentKind kind;
    void *content;                   /* owned by the caller, not by the window manager */
} SxWindow;

/* What a point on the desktop hits. */
typedef enum
{
    SX_HIT_DESKTOP = 0,  /* empty desktop */
    SX_HIT_TITLE,        /* a window's title bar: drag it */
    SX_HIT_CLOSE,        /* a window's close box */
    SX_HIT_CONTENT,      /* a window's contents (or its border) */
    SX_HIT_NEW_TERMINAL, /* the taskbar's "New terminal" button */
    SX_HIT_TASK_BUTTON,  /* a window's taskbar button */
    SX_HIT_TASKBAR       /* the taskbar where there is no button */
} SxHitKind;

typedef struct
{
    SxHitKind kind;
    int window_id; /* for TITLE, CLOSE, CONTENT, TASK_BUTTON; -1 otherwise */
} SxHit;

typedef struct
{
    int desk_w;                          /* size of the host window */
    int desk_h;
    SxWindow windows[SX_WM_MAX_WINDOWS]; /* back to front: the last one is in front */
    size_t count;
    int next_id;
    int drag_id; /* window being dragged, -1 when none */
    int drag_dx; /* mouse position inside the frame when the drag began */
    int drag_dy;
} SxWm;

/**
 * @brief Start an empty desktop.
 * @param wm     The window manager.
 * @param desk_w Width of the host window, pixels.
 * @param desk_h Height of the host window, pixels.
 */
void sx_wm_init(SxWm *wm, int desk_w, int desk_h);

/**
 * @brief The host window changed size. Windows are not moved.
 * @param wm The window manager.
 * @param w  New width.
 * @param h  New height.
 */
void sx_wm_resize_desktop(SxWm *wm, int w, int h);

/**
 * @brief Open a window in front, with the keyboard, its contents area content_w x content_h.
 *
 * Each new window is placed 30 pixels right and down from the one before, starting at
 * (20, 20), and starts again at (20, 20) when it would leave the desktop.
 *
 * @param wm        The window manager.
 * @param title     Title bar text (cut to SX_WM_TITLE_MAX characters).
 * @param kind      What the contents are.
 * @param content   The contents; kept, never freed here.
 * @param content_w Contents width, pixels.
 * @param content_h Contents height, pixels.
 * @return The new window's id; -1 when the desktop is full or an argument is bad.
 */
int sx_wm_open(SxWm *wm, const char *title, SxContentKind kind, void *content, int content_w,
               int content_h);

/**
 * @brief Take a window off the desktop. The caller frees its contents.
 * @param wm The window manager.
 * @param id The window.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_close(SxWm *wm, int id);

/**
 * @brief Bring a window to the front; the front window has the keyboard.
 * @param wm The window manager.
 * @param id The window.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_raise(SxWm *wm, int id);

/**
 * @brief The window with the keyboard (the front one).
 * @param wm The window manager.
 * @return The window, or NULL when the desktop has none.
 */
SxWindow *sx_wm_focused(SxWm *wm);

/**
 * @brief Find a window by id.
 * @param wm The window manager.
 * @param id The window.
 * @return The window, or NULL.
 */
SxWindow *sx_wm_find(SxWm *wm, int id);

/**
 * @brief What the point (x, y) of the desktop hits; the front-most window wins.
 * @param wm The window manager.
 * @param x  Desktop x, pixels.
 * @param y  Desktop y, pixels.
 * @return The hit; kind SX_HIT_DESKTOP and window_id -1 for empty desktop.
 */
SxHit sx_wm_hit(const SxWm *wm, int x, int y);

/**
 * @brief The contents area of a window: the frame less the border and the title bar.
 * @param win The window.
 * @return The contents rectangle in desktop pixels.
 */
SxRect sx_wm_content_rect(const SxWindow *win);

/**
 * @brief The close box of a window, in the right end of its title bar.
 * @param win The window.
 * @return The close box rectangle in desktop pixels.
 */
SxRect sx_wm_close_rect(const SxWindow *win);

/**
 * @brief The taskbar: the strip along the bottom of the desktop.
 * @param wm The window manager.
 * @return The taskbar rectangle.
 */
SxRect sx_wm_taskbar_rect(const SxWm *wm);

/**
 * @brief The "New terminal" button at the left of the taskbar.
 * @param wm The window manager.
 * @return The button rectangle.
 */
SxRect sx_wm_new_button_rect(const SxWm *wm);

/**
 * @brief The taskbar button of the n-th window, in the order the windows were opened.
 * @param wm The window manager.
 * @param n  0 for the first window opened that is still open.
 * @return The button rectangle; w is 0 when there is no such window.
 */
SxRect sx_wm_task_button_rect(const SxWm *wm, size_t n);

/**
 * @brief The window whose taskbar button is the n-th (windows in the order they were opened).
 * @param wm The window manager.
 * @param n  The button.
 * @return The window, or NULL.
 */
SxWindow *sx_wm_task_window(SxWm *wm, size_t n);

/**
 * @brief The mouse button went down at (x, y): raises the window hit and, on a title bar,
 *        starts a drag. Clicks on the taskbar and the close box are for the caller to act on.
 * @param wm The window manager.
 * @param x  Desktop x.
 * @param y  Desktop y.
 * @return What was hit.
 */
SxHit sx_wm_mouse_down(SxWm *wm, int x, int y);

/**
 * @brief The mouse moved to (x, y): moves the window being dragged. The title bar stays on
 *        the desktop above the taskbar, so a window can never be lost.
 * @param wm The window manager.
 * @param x  Desktop x.
 * @param y  Desktop y.
 * @return true when a window moved.
 */
bool sx_wm_mouse_move(SxWm *wm, int x, int y);

/**
 * @brief The mouse button went up: a drag ends.
 * @param wm The window manager.
 */
void sx_wm_mouse_up(SxWm *wm);

#endif
