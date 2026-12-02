/*
 * wincall.c - MON 175B, the sintranx window call (see wincall.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "wincall.h"

#include <stdio.h>
#include <string.h>

#include "ui.h"

/* A handle: the slot in the low 9 bits, the slot's generation in the high 7 (never 0, so a
 * handle is never 0). */
#define SLOT_BITS 9u
#define SLOT_MASK 0x01FFu
#define GEN_MASK  0x7Fu

_Static_assert(SX_WIN_OBJECTS <= (1u << SLOT_BITS), "slots must fit the handle");

typedef enum
{
    OBJ_FREE = 0,
    OBJ_WINDOW,
    OBJ_LABEL,
    OBJ_BUTTON
} ObjKind;

/* A window's state on the desktop. */
enum
{
    WM_NEW = -1,     /* opened by the program, not yet handed to the desktop */
    WM_PENDING = -2  /* handed out by sx_win_next_new, the desktop id not yet set */
};

typedef struct
{
    ObjKind kind;
    uint8_t gen;
    uint32_t owner;
    uint16_t parent; /* an element's window handle */
    int x;
    int y;
    int w;
    int h;
    char text[SX_WIN_TEXT_MAX];
    int wm_id; /* a window: WM_NEW, WM_PENDING or the desktop's id */
} Obj;

typedef struct
{
    uint32_t owner; /* 0: slot free */
    SxWinEvent queue[SX_WIN_QUEUE];
    size_t head;
    size_t count;
    bool lost;
    bool woken;
} Owner;

struct SxWinService
{
    SDL_Mutex *lock;
    SDL_Condition *changed; /* an event was queued or a wait was woken */
    Obj obj[SX_WIN_OBJECTS];
    Owner owners[SX_WIN_OWNERS];
    int gone[SX_WIN_OBJECTS]; /* desktop ids of windows to close */
    size_t gone_count;
};

SxWinService *sx_win_create(void)
{
    SxWinService *w = SDL_calloc(1, sizeof *w);
    if (w == NULL)
    {
        return NULL;
    }
    w->lock = SDL_CreateMutex();
    w->changed = SDL_CreateCondition();
    if (w->lock == NULL || w->changed == NULL)
    {
        sx_win_destroy(w);
        return NULL;
    }
    return w;
}

void sx_win_destroy(SxWinService *w)
{
    if (w == NULL)
    {
        return;
    }
    if (w->changed != NULL)
    {
        SDL_DestroyCondition(w->changed);
    }
    if (w->lock != NULL)
    {
        SDL_DestroyMutex(w->lock);
    }
    SDL_free(w);
}

/* ---- handles and owners (lock held) ---- */

static uint16_t handle_of(const SxWinService *w, size_t slot)
{
    return (uint16_t)(((unsigned)w->obj[slot].gen << SLOT_BITS) | (unsigned)slot);
}

/* The object a handle names for this owner, or NULL (closed, never made, another owner's). */
static Obj *find(SxWinService *w, uint32_t owner, uint16_t handle)
{
    const size_t slot = handle & SLOT_MASK;
    if (slot == 0 || slot >= SX_WIN_OBJECTS)
    {
        return NULL;
    }
    Obj *o = &w->obj[slot];
    const uint8_t gen = (uint8_t)((handle >> SLOT_BITS) & GEN_MASK);
    if (o->kind == OBJ_FREE || o->gen != gen || o->owner != owner)
    {
        return NULL;
    }
    return o;
}

static size_t count_owned(const SxWinService *w, uint32_t owner, bool windows)
{
    size_t n = 0;
    for (size_t i = 1; i < SX_WIN_OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind != OBJ_FREE && o->owner == owner && ((o->kind == OBJ_WINDOW) == windows))
        {
            n++;
        }
    }
    return n;
}

/* A free slot with its generation moved on, or 0 when the table is full. */
static size_t take_slot(SxWinService *w)
{
    for (size_t i = 1; i < SX_WIN_OBJECTS; i++)
    {
        Obj *o = &w->obj[i];
        if (o->kind == OBJ_FREE)
        {
            const uint8_t gen = (uint8_t)((o->gen + 1u) & GEN_MASK);
            memset(o, 0, sizeof *o);
            o->gen = (gen == 0) ? 1 : gen;
            return i;
        }
    }
    return 0;
}

static Owner *owner_of(SxWinService *w, uint32_t owner, bool make)
{
    Owner *free_slot = NULL;
    for (size_t i = 0; i < SX_WIN_OWNERS; i++)
    {
        if (w->owners[i].owner == owner)
        {
            return &w->owners[i];
        }
        if (free_slot == NULL && w->owners[i].owner == 0)
        {
            free_slot = &w->owners[i];
        }
    }
    if (!make || free_slot == NULL)
    {
        return NULL;
    }
    memset(free_slot, 0, sizeof *free_slot);
    free_slot->owner = owner;
    return free_slot;
}

static void push_event(SxWinService *w, uint32_t owner, const SxWinEvent *ev)
{
    Owner *o = owner_of(w, owner, false);
    if (o == NULL)
    {
        return;
    }
    if (o->count == SX_WIN_QUEUE)
    {
        o->lost = true; /* the next event delivered says so */
        return;
    }
    o->queue[(o->head + o->count) % SX_WIN_QUEUE] = *ev;
    o->count++;
    SDL_BroadcastCondition(w->changed);
}

/* Free one object; a window takes its elements with it and, if shown, is closed on screen. */
static void free_obj(SxWinService *w, size_t slot)
{
    Obj *o = &w->obj[slot];
    if (o->kind == OBJ_WINDOW)
    {
        const uint16_t h = handle_of(w, slot);
        for (size_t i = 1; i < SX_WIN_OBJECTS; i++)
        {
            if (w->obj[i].kind != OBJ_FREE && w->obj[i].kind != OBJ_WINDOW &&
                w->obj[i].parent == h)
            {
                w->obj[i].kind = OBJ_FREE;
            }
        }
        if (o->wm_id >= 0 && w->gone_count < SX_WIN_OBJECTS)
        {
            w->gone[w->gone_count++] = o->wm_id;
        }
    }
    o->kind = OBJ_FREE;
}

/* ---- the functions ---- */

static bool text_ok(const char *t)
{
    return memchr(t, '\0', SX_WIN_TEXT_MAX) != NULL;
}

static int open_window(SxWinService *w, uint32_t owner, SxWinCall *c)
{
    if (!text_ok(c->text) || c->w < SX_WIN_MIN_SIZE || c->w > SX_WIN_MAX_SIZE ||
        c->h < SX_WIN_MIN_SIZE || c->h > SX_WIN_MAX_SIZE)
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    if (count_owned(w, owner, true) >= SX_WIN_WINDOWS_EACH || owner_of(w, owner, true) == NULL)
    {
        return SX_WIN_TOO_MANY;
    }
    const size_t slot = take_slot(w);
    if (slot == 0)
    {
        return SX_WIN_TOO_MANY;
    }
    Obj *o = &w->obj[slot];
    o->kind = OBJ_WINDOW;
    o->owner = owner;
    o->w = c->w;
    o->h = c->h;
    o->wm_id = WM_NEW;
    (void)snprintf(o->text, sizeof o->text, "%s", c->text);
    c->handle = handle_of(w, slot);
    return SX_WIN_OK;
}

static int add_element(SxWinService *w, uint32_t owner, SxWinCall *c, ObjKind kind)
{
    const Obj *win = find(w, owner, c->handle);
    if (win == NULL)
    {
        return SX_WIN_NO_SUCH_HANDLE;
    }
    if (win->kind != OBJ_WINDOW)
    {
        return SX_WIN_WRONG_KIND;
    }
    if (!text_ok(c->text) || c->x < 0 || c->y < 0 || c->x >= win->w || c->y >= win->h)
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    if (count_owned(w, owner, false) >= SX_WIN_ELEMENTS_EACH)
    {
        return SX_WIN_TOO_MANY;
    }
    const size_t slot = take_slot(w);
    if (slot == 0)
    {
        return SX_WIN_TOO_MANY;
    }
    const SxTheme *t = sx_ui_default_theme();
    Obj *o = &w->obj[slot];
    o->kind = kind;
    o->owner = owner;
    o->parent = c->handle;
    o->x = c->x;
    o->y = c->y;
    (void)snprintf(o->text, sizeof o->text, "%s", c->text);
    o->w = ((int)strlen(o->text) * sx_ui_char_w(t)) + (2 * t->pad);
    o->h = sx_ui_row_h(t);
    c->handle = handle_of(w, slot);
    return SX_WIN_OK;
}

static int wait_event(SxWinService *w, uint32_t owner, SxWinCall *c)
{
    Owner *o = owner_of(w, owner, true);
    if (o == NULL)
    {
        return SX_WIN_TOO_MANY;
    }
    memset(&c->event, 0, sizeof c->event);
    if (o->count == 0)
    {
        return SX_WIN_NO_EVENT;
    }
    c->event = o->queue[o->head];
    o->head = (o->head + 1) % SX_WIN_QUEUE;
    o->count--;
    if (o->lost)
    {
        c->event.lost = 1;
        o->lost = false;
    }
    return SX_WIN_OK;
}

static int run_call(SxWinService *w, uint32_t owner, SxWinCall *c)
{
    switch (c->function)
    {
    case SX_WIN_OPEN_WINDOW:
        return open_window(w, owner, c);
    case SX_WIN_CLOSE_WINDOW: {
        const Obj *o = find(w, owner, c->handle);
        if (o == NULL)
        {
            return SX_WIN_NO_SUCH_HANDLE;
        }
        if (o->kind != OBJ_WINDOW)
        {
            return SX_WIN_WRONG_KIND;
        }
        free_obj(w, c->handle & SLOT_MASK);
        return SX_WIN_OK;
    }
    case SX_WIN_ADD_LABEL:
        return add_element(w, owner, c, OBJ_LABEL);
    case SX_WIN_ADD_BUTTON:
        return add_element(w, owner, c, OBJ_BUTTON);
    case SX_WIN_WAIT_EVENT:
        return wait_event(w, owner, c);
    case SX_WIN_SET_TEXT: {
        Obj *o = find(w, owner, c->handle);
        if (o == NULL)
        {
            return SX_WIN_NO_SUCH_HANDLE;
        }
        if (o->kind == OBJ_WINDOW)
        {
            return SX_WIN_WRONG_KIND;
        }
        if (!text_ok(c->text))
        {
            return SX_WIN_BAD_ARGUMENT;
        }
        const SxTheme *t = sx_ui_default_theme();
        (void)snprintf(o->text, sizeof o->text, "%s", c->text);
        o->w = ((int)strlen(o->text) * sx_ui_char_w(t)) + (2 * t->pad);
        return SX_WIN_OK;
    }
    default:
        return SX_WIN_BAD_FUNCTION;
    }
}

int sx_win_call(SxWinService *w, uint32_t owner, SxWinCall *call)
{
    if (w == NULL || call == NULL || owner == 0)
    {
        if (call != NULL)
        {
            call->status = SX_WIN_BAD_ARGUMENT;
        }
        return SX_WIN_BAD_ARGUMENT;
    }
    SDL_LockMutex(w->lock);
    const int st = run_call(w, owner, call);
    SDL_UnlockMutex(w->lock);
    call->status = (int16_t)st;
    return st;
}

int sx_win_wait(SxWinService *w, uint32_t owner, int timeout_ms)
{
    if (w == NULL || owner == 0)
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    SDL_LockMutex(w->lock);
    Owner *o = owner_of(w, owner, true);
    int st = SX_WIN_NO_EVENT;
    const Uint64 end = SDL_GetTicks() + (Uint64)((timeout_ms > 0) ? timeout_ms : 0);
    while (o != NULL)
    {
        if (o->woken)
        {
            o->woken = false;
            st = SX_WIN_WAKE;
            break;
        }
        if (o->count > 0)
        {
            st = SX_WIN_OK;
            break;
        }
        const Uint64 now = SDL_GetTicks();
        if (now >= end)
        {
            break;
        }
        (void)SDL_WaitConditionTimeout(w->changed, w->lock, (Sint32)(end - now));
    }
    SDL_UnlockMutex(w->lock);
    return (o == NULL) ? SX_WIN_TOO_MANY : st;
}

void sx_win_wake(SxWinService *w, uint32_t owner)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    Owner *o = owner_of(w, owner, false);
    if (o != NULL)
    {
        o->woken = true;
        SDL_BroadcastCondition(w->changed);
    }
    SDL_UnlockMutex(w->lock);
}

void sx_win_release_owner(SxWinService *w, uint32_t owner)
{
    if (w == NULL || owner == 0)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    for (size_t i = 1; i < SX_WIN_OBJECTS; i++)
    {
        if (w->obj[i].kind == OBJ_WINDOW && w->obj[i].owner == owner)
        {
            free_obj(w, i);
        }
    }
    for (size_t i = 1; i < SX_WIN_OBJECTS; i++)
    {
        if (w->obj[i].kind != OBJ_FREE && w->obj[i].owner == owner)
        {
            w->obj[i].kind = OBJ_FREE;
        }
    }
    Owner *o = owner_of(w, owner, false);
    if (o != NULL)
    {
        o->woken = true; /* a wait still running ends */
        SDL_BroadcastCondition(w->changed);
        o->owner = 0;
    }
    SDL_UnlockMutex(w->lock);
}

/* ---- the desktop's side ---- */

uint16_t sx_win_next_new(SxWinService *w, char *title, int *width, int *height)
{
    if (w == NULL || title == NULL || width == NULL || height == NULL)
    {
        return 0;
    }
    uint16_t h = 0;
    SDL_LockMutex(w->lock);
    for (size_t i = 1; i < SX_WIN_OBJECTS && h == 0; i++)
    {
        Obj *o = &w->obj[i];
        if (o->kind == OBJ_WINDOW && o->wm_id == WM_NEW)
        {
            o->wm_id = WM_PENDING;
            (void)snprintf(title, SX_WIN_TEXT_MAX, "%s", o->text);
            *width = o->w;
            *height = o->h;
            h = handle_of(w, i);
        }
    }
    SDL_UnlockMutex(w->lock);
    return h;
}

void sx_win_set_shown(SxWinService *w, uint16_t window, int wm_id)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    const size_t slot = window & SLOT_MASK;
    Obj *o = (slot > 0 && slot < SX_WIN_OBJECTS) ? &w->obj[slot] : NULL;
    if (o != NULL && o->kind == OBJ_WINDOW && handle_of(w, slot) == window)
    {
        o->wm_id = wm_id;
    }
    else if (wm_id >= 0 && w->gone_count < SX_WIN_OBJECTS)
    {
        w->gone[w->gone_count++] = wm_id; /* closed while it was being shown */
    }
    SDL_UnlockMutex(w->lock);
}

int sx_win_next_gone(SxWinService *w)
{
    if (w == NULL)
    {
        return -1;
    }
    int id = -1;
    SDL_LockMutex(w->lock);
    if (w->gone_count > 0)
    {
        id = w->gone[0];
        memmove(&w->gone[0], &w->gone[1], (w->gone_count - 1) * sizeof w->gone[0]);
        w->gone_count--;
    }
    SDL_UnlockMutex(w->lock);
    return id;
}

/* The window object a desktop handle names, any owner (lock held). */
static Obj *window_any(SxWinService *w, uint16_t window)
{
    const size_t slot = window & SLOT_MASK;
    if (slot == 0 || slot >= SX_WIN_OBJECTS)
    {
        return NULL;
    }
    Obj *o = &w->obj[slot];
    return (o->kind == OBJ_WINDOW && handle_of(w, slot) == window) ? o : NULL;
}

void sx_win_click(SxWinService *w, uint16_t window, int x, int y)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    const Obj *win = window_any(w, window);
    for (size_t i = 1; i < SX_WIN_OBJECTS && win != NULL; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind == OBJ_BUTTON && o->parent == window && x >= o->x && x < o->x + o->w &&
            y >= o->y && y < o->y + o->h)
        {
            const SxWinEvent ev = {SX_WIN_EV_CLICK, window, handle_of(w, i), (int16_t)x,
                                   (int16_t)y, 0};
            push_event(w, win->owner, &ev);
            break;
        }
    }
    SDL_UnlockMutex(w->lock);
}

void sx_win_close_box(SxWinService *w, uint16_t window)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    const Obj *win = window_any(w, window);
    if (win != NULL)
    {
        const SxWinEvent ev = {SX_WIN_EV_CLOSE, window, 0, 0, 0, 0};
        push_event(w, win->owner, &ev);
    }
    SDL_UnlockMutex(w->lock);
}

void sx_win_draw(SDL_Renderer *r, SxWinService *w, uint16_t window, SxRect content)
{
    if (r == NULL || w == NULL)
    {
        return;
    }
    const SxTheme *t = sx_ui_default_theme();
    sx_ui_fill(r, content, t->background);
    SDL_LockMutex(w->lock);
    if (window_any(w, window) != NULL)
    {
        for (size_t i = 1; i < SX_WIN_OBJECTS; i++)
        {
            const Obj *o = &w->obj[i];
            if ((o->kind != OBJ_LABEL && o->kind != OBJ_BUTTON) || o->parent != window)
            {
                continue;
            }
            const int x = content.x + o->x;
            const int y = content.y + o->y;
            if (o->kind == OBJ_BUTTON)
            {
                sx_ui_fill(r, (SxRect){x, y, o->w, o->h}, t->heading);
                sx_ui_text(r, t, x + t->pad, y + (t->pad / 2), t->heading_text, o->text, 0);
            }
            else
            {
                sx_ui_text(r, t, x, y + (t->pad / 2), t->text, o->text, 0);
            }
        }
    }
    SDL_UnlockMutex(w->lock);
}

size_t sx_win_count(SxWinService *w)
{
    if (w == NULL)
    {
        return 0;
    }
    size_t n = 0;
    SDL_LockMutex(w->lock);
    for (size_t i = 1; i < SX_WIN_OBJECTS; i++)
    {
        n += (w->obj[i].kind != OBJ_FREE) ? 1u : 0u;
    }
    SDL_UnlockMutex(w->lock);
    return n;
}
