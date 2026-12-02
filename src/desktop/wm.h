/*
 * wm.h - the sintranx desktop's window manager: where each window is, how large, which is in
 * front, which has the keyboard, which are minimised, and what a mouse click hits. No drawing
 * here, so it is unit-tested without a display; main.c draws what this keeps.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The desktop is the host window. Inside it: windows that can be anywhere and overlap, each
 * with a title bar holding minimise, maximise and close boxes, and a taskbar along the bottom
 * with a Start button and one button per window. The Start button opens the start menu above
 * it; its items are given by the caller (today only "Console"). A window's contents are of a
 * kind: a terminal today, a drawing surface later (nd-lang docs/plan-modern-sintran.md section 11).
 * The window manager keeps an opaque pointer to the contents and does not look inside.
 *
 * Size (owner rule, 2026-12-01): a window's contents have a base size and a scale, and the
 * window changes size only by changing the scale. A TDV terminal is always 80 x 25
 * characters; making it larger makes the font larger. Maximise fills the desktop above the
 * taskbar with the largest scale that fits, the contents centred in the frame. A double click
 * on the title bar sets the window back to its default scale.
 *
 * Minimise takes a window off the desktop onto its taskbar button; clicking that button
 * brings it back in front.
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
#define SX_WM_NEW_BTN_W   80  /* width of the Start button */
#define SX_WM_MENU_MAX    16  /* items in the start menu */
#define SX_WM_MENU_W      200 /* start menu width, pixels */
#define SX_WM_MENU_ITEM_H 24  /* height of one start menu item, pixels */
#define SX_WM_TASK_BTN_W  140 /* width of one window's taskbar button */
#define SX_WM_BOX         14  /* minimise, maximise and close boxes, pixels square */

typedef struct
{
    int x;
    int y;
    int w;
    int h;
} SxRect;

typedef enum
{
    SX_CONTENT_TERMINAL = 0,
    SX_CONTENT_TASKS, /* the task manager: a text list, no keyboard */
    SX_CONTENT_FILES,  /* the file browser (apps/files.h): mouse, no keyboard yet */
    SX_CONTENT_PROGRAM /* a window a program opened with MON 175B (win/wincall.h) */
} SxContentKind;

typedef struct
{
    int id; /* stays the same while the window lives; never reused */
    char title[SX_WM_TITLE_MAX + 1];
    SxRect frame;  /* the whole window: border, title bar, contents */
    int base_w;    /* contents size at scale 1, pixels */
    int base_h;
    float scale;   /* contents size = base size * scale */
    float default_scale;
    bool minimized;
    bool maximized;
    bool no_minimize; /* the title bar has no such box (sx_wm_set_boxes) */
    bool no_maximize;
    bool no_close;
    SxRect restore_frame; /* frame and scale to go back to from maximised */
    float restore_scale;
    SxContentKind kind;
    void *content; /* owned by the caller, not by the window manager */
} SxWindow;

/* What a point on the desktop hits. */
typedef enum
{
    SX_HIT_DESKTOP = 0,  /* empty desktop */
    SX_HIT_TITLE,        /* a window's title bar: drag it, double click for default size */
    SX_HIT_MINIMIZE,     /* a window's minimise box */
    SX_HIT_MAXIMIZE,     /* a window's maximise box */
    SX_HIT_CLOSE,        /* a window's close box */
    SX_HIT_CONTENT,      /* a window's contents (or its border) */
    SX_HIT_START,        /* the taskbar's Start button */
    SX_HIT_MENU_ITEM,    /* an item of the open start menu: SxHit.item */
    SX_HIT_TASK_BUTTON,  /* a window's taskbar button */
    SX_HIT_TASKBAR       /* the taskbar where there is no button */
} SxHitKind;

typedef struct
{
    SxHitKind kind;
    int window_id; /* for the window and task button kinds; -1 otherwise */
    int item;      /* for SX_HIT_MENU_ITEM: the item's index; -1 otherwise */
} SxHit;

typedef struct
{
    int desk_w; /* size of the host window */
    int desk_h;
    SxWindow windows[SX_WM_MAX_WINDOWS]; /* back to front: the last one is in front */
    size_t count;
    int next_id;
    int drag_id; /* window being dragged, -1 when none */
    int drag_dx; /* mouse position inside the frame when the drag began */
    int drag_dy;
    const char *menu_items[SX_WM_MENU_MAX]; /* start menu texts, kept by the caller */
    size_t menu_count;
    bool menu_open;
} SxWm;

/**
 * @brief Start an empty desktop.
 * @param wm     The window manager.
 * @param desk_w Width of the host window, pixels.
 * @param desk_h Height of the host window, pixels.
 */
void sx_wm_init(SxWm *wm, int desk_w, int desk_h);

/**
 * @brief The host window changed size. Maximised windows are fitted to the new size; others
 *        are not moved.
 * @param wm The window manager.
 * @param w  New width.
 * @param h  New height.
 */
void sx_wm_resize_desktop(SxWm *wm, int w, int h);

/**
 * @brief Open a window in front, with the keyboard.
 *
 * Each new window is placed 30 pixels right and down from the front one, starting at
 * (20, 20), and starts again at (20, 20) when it would leave the desktop.
 *
 * @param wm      The window manager.
 * @param title   Title bar text (cut to SX_WM_TITLE_MAX characters).
 * @param kind    What the contents are.
 * @param content The contents; kept, never freed here.
 * @param base_w  Contents width at scale 1, pixels.
 * @param base_h  Contents height at scale 1, pixels.
 * @param scale   The default scale, above 0; the window opens at it.
 * @return The new window's id; -1 when the desktop is full or an argument is bad.
 */
int sx_wm_open(SxWm *wm, const char *title, SxContentKind kind, void *content, int base_w,
               int base_h, float scale);

/**
 * @brief Take a window off the desktop. The caller frees its contents.
 * @param wm The window manager.
 * @param id The window.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_close(SxWm *wm, int id);

/**
 * @brief Bring a window to the front, giving it the keyboard; a minimised one comes back.
 * @param wm The window manager.
 * @param id The window.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_raise(SxWm *wm, int id);

/**
 * @brief Minimise a window: it leaves the desktop and keeps only its taskbar button.
 * @param wm The window manager.
 * @param id The window.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_minimize(SxWm *wm, int id);

/**
 * @brief Say which boxes a window's title bar has; a new window has all three.
 * @param wm       The window manager.
 * @param id       The window.
 * @param minimize A minimise box.
 * @param maximize A maximise box.
 * @param close    A close box.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_boxes(SxWm *wm, int id, bool minimize, bool maximize, bool close);

/**
 * @brief Maximise a window, or, when it is maximised already, put it back as it was before.
 * @param wm The window manager.
 * @param id The window.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_toggle_maximize(SxWm *wm, int id);

/**
 * @brief Set a window back to its default scale (a terminal: the default font, 80 x 25). It
 *        keeps its top left corner, moved only as far as needed to stay above the taskbar.
 * @param wm The window manager.
 * @param id The window.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_default_size(SxWm *wm, int id);

/**
 * @brief The window with the keyboard: the front-most one that is not minimised.
 * @param wm The window manager.
 * @return The window, or NULL when every window is minimised or there is none.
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
 * @brief What the point (x, y) of the desktop hits; the front-most shown window wins.
 * @param wm The window manager.
 * @param x  Desktop x, pixels.
 * @param y  Desktop y, pixels.
 * @return The hit; kind SX_HIT_DESKTOP and window_id -1 for empty desktop.
 */
SxHit sx_wm_hit(const SxWm *wm, int x, int y);

/**
 * @brief Where the contents are drawn: base size times scale, centred in the frame less the
 *        border and the title bar.
 * @param win The window.
 * @return The contents rectangle in desktop pixels.
 */
SxRect sx_wm_content_rect(const SxWindow *win);

/**
 * @brief The minimise, maximise or close box in the right end of a window's title bar.
 * @param win  The window.
 * @param kind SX_HIT_MINIMIZE, SX_HIT_MAXIMIZE or SX_HIT_CLOSE.
 * @return The box rectangle in desktop pixels; w is 0 for another kind or a box turned off.
 */
SxRect sx_wm_box_rect(const SxWindow *win, SxHitKind kind);

/**
 * @brief The taskbar: the strip along the bottom of the desktop.
 * @param wm The window manager.
 * @return The taskbar rectangle.
 */
SxRect sx_wm_taskbar_rect(const SxWm *wm);

/**
 * @brief Set the start menu's items, top to bottom.
 * @param wm    The window manager.
 * @param items The texts; they must stay valid while the window manager is used.
 * @param count How many (at most SX_WM_MENU_MAX are kept).
 */
void sx_wm_set_menu(SxWm *wm, const char *const *items, size_t count);

/**
 * @brief The start menu: above the Start button, one row per item.
 * @param wm The window manager.
 * @return The menu rectangle (whether open or not).
 */
SxRect sx_wm_menu_rect(const SxWm *wm);

/**
 * @brief The Start button at the left of the taskbar.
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
 * @brief The mouse button went down at (x, y), as the clicks-th click in a row.
 *
 * Acts on what belongs to the window manager: raises the window hit; minimise and maximise
 * boxes do their work; a taskbar button brings its window back in front; a double click on a
 * title bar sets the default size; a single click on the title bar of a window that is not
 * maximised starts a drag; the Start button opens or closes the start menu, and any other
 * click closes it. The close box and a start menu item are for the caller to act on.
 *
 * @param wm     The window manager.
 * @param x      Desktop x.
 * @param y      Desktop y.
 * @param clicks 1 for a single click, 2 for a double click.
 * @return What was hit.
 */
SxHit sx_wm_mouse_down(SxWm *wm, int x, int y, int clicks);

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
