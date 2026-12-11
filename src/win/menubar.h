/*
 * menubar.h - a menu bar for the windows the desktop draws itself (the task manager, the file
 * browser): titles along a bar, each opening a drop-down list of items.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * It looks and reads as the window call's menu bar does (wincall.c draw_menus, sx_win_read):
 * the same theme, a title as wide as its text plus padding, a menu's box under its title, one
 * row an item; window_read lines "menubar", "menu" and "item" in the same form, so the MCP step
 * tools find them the same way. The bar has a fixed height (sx_wm_set_bar): it does not scale
 * with a window's contents. UI thread only.
 */
#ifndef SX_MENUBAR_H
#define SX_MENUBAR_H

#include <stdbool.h>
#include <stddef.h>

#include <SDL3/SDL.h>

#include "ui.h"

/* One menu: its title and its items. */
typedef struct
{
    const char *title;
    const char *const *items;
    size_t count;
} SxMenuDef;

/* A bar: its menus and the one open. */
typedef struct
{
    const SxMenuDef *menus;
    size_t count;
    int open; /* the open menu; -1 none */
} SxMenuBar;

/** @brief The bar's height in desktop pixels: one row of the theme. */
int sx_menubar_h(void);

/** @brief Set up a bar with no menu open. */
void sx_menubar_init(SxMenuBar *b, const SxMenuDef *menus, size_t count);

/** @brief Menu i's title on the desktop; w 0 when there is no such menu. */
SxRect sx_menubar_title_rect(const SxMenuBar *b, SxRect bar, size_t i);

/**
 * @brief Menu i's box of items on the desktop: under its title, moved left when it would pass
 *        the bar's right end.
 */
SxRect sx_menubar_popup_rect(const SxMenuBar *b, SxRect bar, size_t i);

/**
 * @brief A left press. On a title: its menu opens (or closes when it was open). On an item of
 *        the open menu: that item is chosen and the menu closes. Anywhere else while a menu is
 *        open: the menu closes.
 * @param menu Gets the chosen item's menu; -1 none.
 * @param item Gets the chosen item; -1 none.
 * @return True when the press was the bar's (on it, or while a menu was open).
 */
bool sx_menubar_press(SxMenuBar *b, SxRect bar, int x, int y, int *menu, int *item);

/** @brief Draw the bar, then the open menu over whatever is below. */
void sx_menubar_draw(SDL_Renderer *r, const SxMenuBar *b, SxRect bar);

/**
 * @brief The bar as window_read lines: `menubar x,y,w,h ""`, then each menu
 *        `menu x,y,w,h[ open] "Title"` and its items `item x,y,w,h "Text"` at the place each
 *        shows when its menu is open.
 * @param origin The point places are counted from (desktop pixels).
 * @return Bytes written (out stays NUL ended).
 */
size_t sx_menubar_read(const SxMenuBar *b, SxRect bar, SxRect origin, char *out, size_t n);

#endif /* SX_MENUBAR_H */
