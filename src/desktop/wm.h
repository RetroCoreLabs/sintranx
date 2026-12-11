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
 * A window marked resizable (sx_wm_set_resizable; programs' windows, window-call-design.md
 * section 8) is the exception: dragging its right or bottom border changes its content size
 * (the base size) at an unchanged scale. Maximise gives it the largest content size that fits,
 * and a double click on the title bar sets the size it opened with back.
 *
 * A hidden window (sx_wm_set_hidden) is not on the desktop and has no taskbar button.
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
#include <stdint.h>

#define SX_WM_MAX_WINDOWS 32
#define SX_WM_TITLE_MAX   32
#define SX_WM_TITLE_H     20  /* title bar height, pixels */
/* The system band: the title bar colour of the system's question boxes (front window), also
 * the title bar of the log-in, lock and password pages (owner, 2026-12-11). */
#define SX_WM_BAND_R 160
#define SX_WM_BAND_G 90
#define SX_WM_BAND_B 20
#define SX_WM_BORDER      2   /* border around the contents, pixels */
#define SX_WM_TASKBAR_H   32  /* taskbar height, pixels */
#define SX_WM_NEW_BTN_W   80  /* width of the Start button */
#define SX_WM_MENU_MAX    20  /* items in the start menu */
#define SX_WM_MENU_W      200 /* start menu width, pixels */
#define SX_WM_MENU_ITEM_H 24  /* height of one start menu item, pixels */
#define SX_WM_MENU_LINE_H 9   /* room for a dividing line between two items, pixels */
#define SX_WM_TASK_BTN_W  140 /* width of one window's taskbar button */
#define SX_WM_GRIP        6   /* resizable windows: this far in from the frame's edge resizes */
#define SX_WM_BOX         14  /* minimise, maximise and close boxes, pixels square */
#define SX_WM_POPUP_MAX   8   /* items in a window's menu (sx_wm_popup_open) */
#define SX_WM_POPUP_W     160 /* a window's menu width, pixels */
#define SX_WM_MIN_SCALE   0.5f /* a scalable window's border drag goes no smaller */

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
    SX_CONTENT_PROGRAM, /* a window a program opened with MON 175B (win/wincall.h) */
    SX_CONTENT_KEYBOARD /* a terminal's on-screen TDV 2200 keyboard: mouse only */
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
    int restore_base_w; /* the base size to go back to; maximise changes a resizable window's */
    int restore_base_h;
    bool resizable; /* the content size changes, not the scale (sx_wm_set_resizable) */
    bool scalable;  /* its border drags change the scale (sx_wm_set_scalable) */
    int min_w;      /* limits of a resizable window's base size, pixels */
    int min_h;
    int max_w;
    int max_h;
    int open_w; /* the base size the window opened with */
    int open_h;
    bool hidden; /* not on the desktop, no taskbar button (sx_wm_set_hidden) */
    bool no_focus;     /* never has the keyboard, also in front (sx_wm_set_no_focus) */
    bool keyboard_box; /* the title bar has the keyboard box (sx_wm_set_keyboard_box) */
    bool menu_box;     /* the title bar has the window menu box (sx_wm_set_menu_box) */
    int box_of;       /* a question box: the window it belongs to and moves with; 0 none */
    bool question;    /* a program's question box (sx_wm_set_box) */
    bool system_box;  /* a system question: a title band of its own, the screen's middle */
    bool system_band; /* the system's title band on a plain window (sx_wm_set_system_band) */
    bool unlocked;    /* reacts while the desktop is locked (sx_wm_set_locked) */
    int bar_h;        /* a menu bar under the title bar, desktop pixels; 0 none (sx_wm_set_bar) */
    SxContentKind kind;
    uint32_t session; /* the session it belongs to; shown only while the desktop shows that one */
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
    SX_HIT_MENU_ITEM,    /* an item of the open start menu: SxHit.item; -1 a dividing line */
    SX_HIT_TASK_BUTTON,  /* a window's taskbar button */
    SX_HIT_TASKBAR,      /* the taskbar where there is no button */
    SX_HIT_RESIZE,       /* a resizable window's right or bottom border or that corner */
    SX_HIT_KEYBOARD,     /* a window's keyboard box: open its on-screen keyboard */
    SX_HIT_WINDOW_MENU,  /* a window's menu box: the caller opens its menu (sx_wm_popup_open) */
    SX_HIT_POPUP_ITEM    /* an item of the open window menu: SxHit.item, -1 a greyed one */
} SxHitKind;

typedef struct
{
    SxHitKind kind;
    int window_id; /* for the window and task button kinds; -1 otherwise */
    int item;      /* for SX_HIT_MENU_ITEM and SX_HIT_POPUP_ITEM: the item's index; -1 otherwise */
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
    bool resize_w; /* the drag changes drag_id's width and/or height; both false: it moves. */
    bool resize_h; /* drag_dx, drag_dy are then from the mouse to the right, bottom edge */
    const char *menu_items[SX_WM_MENU_MAX]; /* start menu texts, kept by the caller */
    bool menu_line[SX_WM_MENU_MAX]; /* a dividing line above the item */
    size_t menu_count;
    bool menu_open;
    uint32_t session; /* the session shown (sx_wm_show_session) */
    bool locked; /* only windows set unlocked react; no start menu, no taskbar */
    /* The open window menu (sx_wm_popup_open): under the menu box of popup_window. */
    bool popup_open;
    int popup_window;
    const char *popup_items[SX_WM_POPUP_MAX]; /* kept by the caller while it is open */
    bool popup_checked[SX_WM_POPUP_MAX];      /* the mark of the current choice */
    bool popup_greyed[SX_WM_POPUP_MAX];       /* shown, not chosen: not there yet */
    size_t popup_count;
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
 * @param title   Title bar text (UTF-8, cut to SX_WM_TITLE_MAX bytes, never inside a
 *                character).
 * @param kind    What the contents are.
 * @param content The contents; kept, never freed here.
 * @param base_w  Contents width at scale 1, pixels.
 * @param base_h  Contents height at scale 1, pixels.
 * @param scale   The default scale, above 0; the window opens at it.
 * @param session The session it belongs to: a number the window manager only compares. A window
 *                of another session than the one shown is not drawn and not hit, never has the
 *                keyboard and has no taskbar button.
 * @return The new window's id; -1 when the desktop is full or an argument is bad.
 */
int sx_wm_open(SxWm *wm, const char *title, SxContentKind kind, void *content, int base_w,
               int base_h, float scale, uint32_t session);

/**
 * @brief Show the windows of one session; 0 until called. A drag ends and the menu closes.
 * @param wm      The window manager.
 * @param session The session.
 */
void sx_wm_show_session(SxWm *wm, uint32_t session);

/**
 * @brief Is the window on the desktop: of the session shown, not minimised, not hidden?
 * @param wm  The window manager.
 * @param win A window of it.
 */
bool sx_wm_is_shown(const SxWm *wm, const SxWindow *win);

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
 * @brief Set a window back to its default scale (a terminal: the default font, 80 x 25), and
 *        a resizable one also to the content size it opened with. It keeps its top
 *        left corner, moved only as far as needed to stay above the taskbar.
 * @param wm The window manager.
 * @param id The window.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_default_size(SxWm *wm, int id);

/**
 * @brief Mark a window resizable: its content size (base_w, base_h) changes at an unchanged
 *        scale. Its size now is not changed, except that a maximised one is fitted again.
 * @param wm    The window manager.
 * @param id    The window.
 * @param min_w Smallest content width at scale 1, pixels, above 0.
 * @param min_h Smallest content height.
 * @param max_w Largest content width, at least min_w.
 * @param max_h Largest content height, at least min_h.
 * @return 0, or -1 when there is no such window or a limit is bad.
 */
int sx_wm_set_resizable(SxWm *wm, int id, int min_w, int min_h, int max_w, int max_h);

/**
 * @brief Let a window that is not resizable be sized by its right and bottom border: the drag
 *        changes its scale, never its base size, as maximise does (the owner rule above: an
 *        80 x 25 terminal stays 80 x 25 and its font grows). Dragging both edges, the side that
 *        fits first decides; one edge, that edge decides. Never below SX_WM_MIN_SCALE.
 * @param wm The window manager.
 * @param id The window.
 * @param on True: its border sizes it.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_scalable(SxWm *wm, int id, bool on);

/**
 * @brief Move a window and set its content size, as a program asks; the user's right to resize
 *        it is not needed. The scale is unchanged. The place is limited as for a drag (see
 *        sx_wm_mouse_move), a resizable window's size by its limits.
 * @param wm The window manager.
 * @param id The window.
 * @param x  The frame's left edge, desktop pixels.
 * @param y  The frame's top edge, desktop pixels.
 * @param w  Content width at scale 1, pixels.
 * @param h  Content height at scale 1, pixels.
 * @return 0, or -1 when there is no such window, it is maximised, or w or h is 0 or less.
 */
int sx_wm_move_resize(SxWm *wm, int id, int x, int y, int w, int h);

/**
 * @brief Place a window and size its frame on the desktop, as a person would by dragging it
 *        (the MCP tool window_place). A resizable window keeps its scale and its contents get
 *        what is inside the frame, within its limits. Any other window (a terminal, whose
 *        contents have a fixed size) gets the largest scale whose contents fit inside the
 *        frame, so its frame may come out smaller than w x h on one side. The place is limited
 *        as for a drag (see sx_wm_mouse_move).
 * @param wm The window manager.
 * @param id The window.
 * @param x  The frame's left edge, desktop pixels.
 * @param y  The frame's top edge, desktop pixels.
 * @param w  The frame's width, desktop pixels, border included.
 * @param h  The frame's height, desktop pixels, title bar and border included.
 * @return 0, or -1 when there is no such window, it is maximised, or the frame leaves no room
 *         for contents.
 */
int sx_wm_place(SxWm *wm, int id, int x, int y, int w, int h);

/**
 * @brief Hide a window or show it again. A hidden window is not on the desktop, is not hit,
 *        never has the keyboard and has no taskbar button; raising it does not show it. Showing
 *        a hidden window brings it back in front, also when it was minimised. Nothing changes
 *        when the window is already as asked.
 * @param wm     The window manager.
 * @param id     The window.
 * @param hidden true to hide, false to show.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_hidden(SxWm *wm, int id, bool hidden);

/**
 * @brief Say that a window never takes the keyboard (the on-screen keyboard). It is raised by a
 *        click as any window, but sx_wm_focused passes over it: the keys go on to the window
 *        below it.
 * @param wm       The window manager.
 * @param id       The window.
 * @param no_focus true: never the keyboard.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_no_focus(SxWm *wm, int id, bool no_focus);

/**
 * @brief Give a window's title bar the keyboard box, left of the minimise box, or take it away.
 *        A click on it is SX_HIT_KEYBOARD.
 * @param wm The window manager.
 * @param id The window.
 * @param on true: the box is there.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_keyboard_box(SxWm *wm, int id, bool on);

/**
 * @brief Give a window's title bar the window menu box, left of the keyboard box, or take it
 *        away. A click on it is SX_HIT_WINDOW_MENU; the caller opens the menu.
 * @param wm The window manager.
 * @param id The window.
 * @param on true: the box is there.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_menu_box(SxWm *wm, int id, bool on);

/**
 * @brief Open a window's menu under its menu box: one row per item, a mark on the checked
 *        ones, greyed ones shown but not chosen. A click on an item (SX_HIT_POPUP_ITEM) or
 *        anywhere else closes it; so does closing the window.
 * @param wm      The window manager.
 * @param id      The window.
 * @param items   The texts; valid while the menu is open.
 * @param checked One per item: the current choice; NULL none.
 * @param greyed  One per item: not there yet; NULL none.
 * @param count   How many (at most SX_WM_POPUP_MAX are kept).
 * @return 0, or -1 when there is no such window or items is NULL.
 */
int sx_wm_popup_open(SxWm *wm, int id, const char *const *items, const bool *checked,
                     const bool *greyed, size_t count);

/**
 * @brief Close the window menu if it is open.
 * @param wm The window manager.
 */
void sx_wm_popup_close(SxWm *wm);

/**
 * @brief The open window menu's rectangle; empty when none is open.
 * @param wm The window manager.
 * @return The rectangle.
 */
SxRect sx_wm_popup_rect(const SxWm *wm);

/**
 * @brief One row of the open window menu; empty when there is none.
 * @param wm   The window manager.
 * @param item Which, from 0.
 * @return Its rectangle.
 */
SxRect sx_wm_popup_item_rect(const SxWm *wm, size_t item);

/**
 * @brief Make a window a question box: centred over the window it belongs to, and moved with
 *        it from then on; or a system question, in the middle of the work area.
 * @param wm     The window manager.
 * @param id     The box.
 * @param box_of The window it belongs to; 0 none.
 * @param system True for a system question (log-out, shutdown, lock, password).
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_box(SxWm *wm, int id, int box_of, bool system);

/**
 * @brief Give a window the system's title band, the one system question boxes wear: for the
 *        windows of a program that changes the whole system (the Services tool). The window stays
 *        a window: it is not made a box and not moved.
 * @param wm   The window manager.
 * @param id   The window.
 * @param band True to wear it, false not.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_system_band(SxWm *wm, int id, bool band);

/**
 * @brief Give a window a menu bar of fixed height between its title bar and its contents. The
 *        bar does not scale with the contents: a window whose contents scale with its size keeps
 *        the same bar at every size.
 * @param wm    The window manager.
 * @param id    The window.
 * @param bar_h The bar's height in desktop pixels; 0 no bar.
 * @return 0, or -1 when there is no such window or bar_h is below 0.
 */
int sx_wm_set_bar(SxWm *wm, int id, int bar_h);

/** @brief The menu bar's place on the desktop (sx_wm_set_bar); w 0 when it has none. */
SxRect sx_wm_bar_rect(const SxWindow *win);

/**
 * @brief Whether a window's title is drawn with the system band: a system question box
 *        (sx_wm_set_box) or a window set so (sx_wm_set_system_band).
 * @param win The window; NULL: false.
 * @return True when it wears it.
 */
bool sx_wm_has_system_band(const SxWindow *win);

/**
 * @brief Lock or free the desktop. Locked, the start menu and the taskbar do not react, and of
 *        the windows only those set unlocked do; freeing it clears every window's unlocked mark.
 * @param wm     The window manager.
 * @param locked True to lock.
 */
void sx_wm_set_locked(SxWm *wm, bool locked);

/**
 * @brief Whether a window reacts while the desktop is locked.
 * @return 0, or -1 when there is no such window.
 */
int sx_wm_set_unlocked(SxWm *wm, int id, bool unlocked);

/** @brief Whether a window reacts to the mouse and the keyboard now. */
bool sx_wm_reacts(const SxWm *wm, const SxWindow *win);

/**
 * @brief Change a window's title.
 * @param wm    The window manager.
 * @param id    The window.
 * @param title Title bar text, cut as by sx_wm_open.
 * @return 0, or -1 when there is no such window or title is NULL.
 */
int sx_wm_set_title(SxWm *wm, int id, const char *title);

/**
 * @brief The window with the keyboard: the front-most one that is not minimised or hidden
 *        and not set no-focus (sx_wm_set_no_focus).
 * @param wm The window manager.
 * @return The window, or NULL when every window is minimised or hidden, or there is none.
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
 * @param line_above One for each item: is there a dividing line above it? NULL: no lines.
 */
void sx_wm_set_menu(SxWm *wm, const char *const *items, size_t count, const bool *line_above);

/**
 * @brief One item of the start menu; a dividing line is in the room above it.
 * @param wm The window manager.
 * @param item Which, from 0.
 * @return Its rectangle (whether the menu is open or not); empty when there is none.
 */
SxRect sx_wm_menu_item_rect(const SxWm *wm, size_t item);

/**
 * @brief The start menu: above the Start button, one row per item and the dividing lines.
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
 * @brief The taskbar button of the n-th window that is not hidden, in the order they were
 *        opened.
 * @param wm The window manager.
 * @param n  0 for the first window opened that is still open and not hidden.
 * @return The button rectangle; w is 0 when there is no such window.
 */
SxRect sx_wm_task_button_rect(const SxWm *wm, size_t n);

/**
 * @brief The window whose taskbar button is the n-th (windows that are not hidden, in the order
 *        they were opened; fewer than the window manager's count when some are hidden).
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
 * maximised starts a drag; a resizable window's right or bottom border starts a resize drag;
 * the Start button opens or closes the start menu, and any other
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
 *        the desktop above the taskbar, so a window can never be lost. In a resize drag the
 *        content size changes within the window's limits and the top left corner stays.
 * @param wm The window manager.
 * @param x  Desktop x.
 * @param y  Desktop y.
 * @return true when a window is being moved or resized.
 */
bool sx_wm_mouse_move(SxWm *wm, int x, int y);

/**
 * @brief The mouse button went up: a drag or resize ends.
 * @param wm The window manager.
 */
void sx_wm_mouse_up(SxWm *wm);

#endif
