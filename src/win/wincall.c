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

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "cliptext.h"
#include "drawing.h"
#include "picture.h"
#include "rowlist.h"
#include "textedit.h"
#include "ui.h"

/* A handle: kind (8 bits) | generation (8 bits, never 0) | slot (16 bits), design section 7. */
#define KIND_SHIFT 24u
#define GEN_SHIFT  16u
#define GEN_MASK   0xFFu
#define SLOT_MASK  0xFFFFu

/* Every program at its limits fits, so a program only ever meets its own limits. Slot 0 is
 * not used. */
#define OBJECTS (1 + (SX_WIN_PROGRAMS * (SX_WIN_WINDOWS_EACH + SX_WIN_ELEMENTS_EACH)))
#define WINDOWS (SX_WIN_PROGRAMS * SX_WIN_WINDOWS_EACH)

_Static_assert(OBJECTS <= 0x10000, "slots must fit the handle");

/* Event kinds a wait's mask may name: 1 to SX_WIN_EV_LAST. */
#define MASK_KNOWN (((1u << (SX_WIN_EV_LAST + 1u)) - 1u) & ~1u)

#define FLAGS_KNOWN                                                                            \
    (SX_WIN_FLAG_RESIZABLE | SX_WIN_FLAG_NO_CLOSE | SX_WIN_FLAG_MAXIMISE | SX_WIN_FLAG_MINIMISE |       \
     SX_WIN_FLAG_QUESTION | SX_WIN_FLAG_SYSTEM)

/* A window's changes the desktop has still to carry out. */
#define CHANGE_TITLE 0x01u
#define CHANGE_PLACE 0x02u
#define CHANGE_SHOWN 0x04u

typedef enum
{
    OBJ_FREE = 0,
    OBJ_WINDOW,
    OBJ_LABEL,
    OBJ_BUTTON,
    OBJ_CONTAINER,
    OBJ_MENU_BAR,
    OBJ_MENU,
    OBJ_MENU_ITEM,
    OBJ_TEXT_AREA,
    OBJ_TEXT_FIELD,
    OBJ_LIST,
    OBJ_DRAWING,
    OBJ_PICTURE
} ObjKind;

/* A window's state on the desktop. */
enum
{
    WM_NEW = -1,    /* opened by the program, not yet handed to the desktop */
    WM_PENDING = -2 /* handed out by sx_win_next_new, the desktop id not yet set */
};

typedef struct
{
    ObjKind kind;
    uint8_t gen;
    uint32_t owner;
    uint32_t order;  /* counts up as objects are made: a later element lies on top */
    size_t window;   /* an element: its window's slot */
    size_t parent;   /* an element: its parent's slot (a window or a container) */
    int x;           /* in the parent's content */
    int y;
    int w;
    int h;
    bool natural_w;  /* the width follows the text */
    bool hidden;     /* an element: not visible; a window: hidden by its program */
    bool disabled;   /* an element */
    uint32_t text_colour; /* an element: colour fields */
    uint32_t background;  /* 0: none */
    unsigned changes; /* a window: CHANGE_ bits */
    int place_x;      /* a window: where MOVE-RESIZE wants it on the desktop */
    int place_y;
    uint16_t flags;  /* a window: SX_WIN_FLAG_ */
    uint8_t *text;   /* ISO 8859-1, no end zero; owned here; NULL when empty */
    size_t text_len;
    SxText *edit;    /* a text area or field; owned here */
    SxRows *rows;    /* a list; owned here */
    SxDrawing *drawing; /* a drawing area; owned here */
    uint8_t *pixels;    /* a picture: w * h pixels of 4 bytes R G B A (SET-PICTURE); owned here;
                         * NULL until set */
    uint32_t keyboard; /* a window: the element with its keyboard, 0 none */
    uint32_t menu;     /* a window: the open menu, 0 none */
    int wm_id;       /* a window: WM_NEW, WM_PENDING or the desktop's id */
} Obj;

typedef struct
{
    uint16_t kind;
    uint16_t lost; /* events dropped just before this one was delivered; set at delivery */
    uint32_t window;
    uint32_t element;
    int x;
    int y;
    uint16_t buttons;
    uint16_t key;
    uint16_t character;
    uint32_t value;
    uint32_t time;
} Event;

typedef struct
{
    bool used;
    uint8_t gen;
    bool repeat;
    uint32_t interval;
    Uint64 due; /* SDL ticks */
} Timer;

typedef struct
{
    uint32_t owner; /* 0: slot free */
    Uint64 started; /* SDL ticks */
    Event queue[SX_WIN_QUEUE];
    size_t count; /* queue[0] is the oldest */
    uint16_t lost;
    bool woken;
    bool waiting; /* its thread is in sx_win_wait, nothing has come yet */
    Timer timers[SX_WIN_TIMERS_EACH];
    struct
    {
        uint32_t element;
        uint16_t edit;
    } edits[SX_WIN_EDITS_EACH]; /* EDIT-TEXT's, edits[0] the oldest */
    size_t edit_count;
    bool refused; /* REFUSE-CLOSE since sx_win_take_refused */
} Owner;

struct SxWinService
{
    SDL_Mutex *lock;
    SDL_Condition *changed; /* an event was queued, a wait was woken or a program released */
    Obj obj[OBJECTS];
    Owner owners[SX_WIN_PROGRAMS];
    int gone[WINDOWS * 2]; /* desktop ids of windows to close */
    size_t gone_count;
    uint32_t next_order;
    int screen_w;
    int screen_h;
    uint32_t focus; /* the window with the keyboard, 0 none */
    uint32_t drag;  /* the text being selected with the mouse, 0 none */
    SxWinClipboard clipboard; /* the functions are called without the lock */
    SxPictures *pictures;     /* UI thread only, without the lock */
    bool clipboard_text;      /* it had text when the desktop last looked */
    bool mouse_taken; /* the press was a menu's: no mouse events until the next one */
    void (*wake)(void *context); /* wakes the desktop loop; NULL: none */
    void *wake_context;
    SDL_AtomicInt wake_sent; /* 1: woken, the desktop has not made its round yet */
};

/* One call while it runs: the block's bytes, its text copied in, and the detail to answer. */
typedef struct
{
    uint8_t b[SX_WIN_BLOCK_MAX];
    uint8_t *text; /* owned by the call until an object takes it */
    size_t text_len; /* SUBMIT-BATCH: the batch */
    uint16_t detail;
    SxWinWait wait;
    size_t out_len; /* GET-TEXT, READ-TEXT: bytes of text to write out */
    unsigned out_at; /* the block offset of the address they go to */
} Call;

/* ---- memory ---- */

static bool native_inside(const SxWinNativeMemory *m, uint32_t address, size_t length)
{
    return address <= m->size && length <= m->size - address;
}

static bool native_read(void *context, uint32_t address, size_t length, uint8_t *to)
{
    const SxWinNativeMemory *m = context;
    if (!native_inside(m, address, length))
    {
        return false;
    }
    memcpy(to, m->base + address, length);
    return true;
}

static bool native_write(void *context, uint32_t address, size_t length, const uint8_t *from)
{
    const SxWinNativeMemory *m = context;
    if (!native_inside(m, address, length))
    {
        return false;
    }
    memcpy(m->base + address, from, length);
    return true;
}

SxWinMemory sx_win_native_memory(SxWinNativeMemory *m)
{
    const SxWinMemory mem = {m, native_read, native_write};
    return mem;
}

/* ---- the service ---- */

static uint32_t pixel_of(uint32_t colour);

SxWinService *sx_win_create(void)
{
    SxWinService *w = SDL_calloc(1, sizeof *w);
    if (w == NULL)
    {
        return NULL;
    }
    w->lock = SDL_CreateMutex();
    w->changed = SDL_CreateCondition();
    w->pictures = sx_pictures_create(pixel_of);
    if (w->lock == NULL || w->changed == NULL || w->pictures == NULL)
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
    for (size_t i = 1; i < OBJECTS; i++)
    {
        SDL_free(w->obj[i].text);
        sx_text_destroy(w->obj[i].edit);
        sx_rows_destroy(w->obj[i].rows);
        sx_drawing_destroy(w->obj[i].drawing);
        SDL_free(w->obj[i].pixels);
    }
    sx_pictures_destroy(w->pictures);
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

static uint32_t handle_of(const SxWinService *w, size_t slot)
{
    const Obj *o = &w->obj[slot];
    const uint32_t kind = (o->kind == OBJ_WINDOW) ? SX_WIN_KIND_WINDOW : SX_WIN_KIND_ELEMENT;
    return (kind << KIND_SHIFT) | ((uint32_t)o->gen << GEN_SHIFT) | (uint32_t)slot;
}

/* The object a handle names, any owner, or NULL. */
static Obj *find_any(SxWinService *w, uint32_t handle)
{
    const size_t slot = handle & SLOT_MASK;
    if (slot == 0 || slot >= OBJECTS || w->obj[slot].kind == OBJ_FREE ||
        handle_of(w, slot) != handle)
    {
        return NULL;
    }
    return &w->obj[slot];
}

/* The object a handle names for this owner, or NULL (closed, never made, another owner's). */
static Obj *find(SxWinService *w, uint32_t owner, uint32_t handle)
{
    Obj *o = find_any(w, handle);
    return (o != NULL && o->owner == owner) ? o : NULL;
}

/* The window a handle names, any owner, or NULL. */
static Obj *window_any(SxWinService *w, uint32_t handle)
{
    Obj *o = find_any(w, handle);
    return (o != NULL && o->kind == OBJ_WINDOW) ? o : NULL;
}

static size_t count_owned(const SxWinService *w, uint32_t owner, bool windows)
{
    size_t n = 0;
    for (size_t i = 1; i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind != OBJ_FREE && o->owner == owner && ((o->kind == OBJ_WINDOW) == windows))
        {
            n++;
        }
    }
    return n;
}

/* A free slot with its generation moved on. The table holds every program at its limits, so
 * one is free when the caller has checked the limit; 0 would mean that is no longer so. */
static size_t take_slot(SxWinService *w)
{
    for (size_t i = 1; i < OBJECTS; i++)
    {
        Obj *o = &w->obj[i];
        if (o->kind == OBJ_FREE)
        {
            const uint8_t gen = (uint8_t)((o->gen + 1u) & GEN_MASK);
            memset(o, 0, sizeof *o);
            o->gen = (gen == 0) ? 1 : gen;
            o->order = ++w->next_order;
            return i;
        }
    }
    return 0;
}

static Owner *owner_of(SxWinService *w, uint32_t owner)
{
    for (size_t i = 0; i < SX_WIN_PROGRAMS && owner != 0; i++)
    {
        if (w->owners[i].owner == owner)
        {
            return &w->owners[i];
        }
    }
    return NULL;
}

static void push_event(SxWinService *w, uint32_t owner, const Event *ev)
{
    Owner *o = owner_of(w, owner);
    if (o == NULL)
    {
        return;
    }
    if (o->count == SX_WIN_QUEUE)
    {
        if (o->lost < UINT16_MAX)
        {
            o->lost++; /* the next event delivered says how many */
        }
        return;
    }
    o->queue[o->count] = *ev;
    o->queue[o->count].time = (uint32_t)(SDL_GetTicks() - o->started);
    o->count++;
    SDL_BroadcastCondition(w->changed);
}

/* An event of which only the latest waits: an older one of the same kind, window and value (of
 * the same element, for an element's value or text) is taken out first. */
static void push_latest(SxWinService *w, uint32_t owner, const Event *ev)
{
    Owner *o = owner_of(w, owner);
    for (size_t i = 0; o != NULL && i < o->count; i++)
    {
        const Event *q = &o->queue[i];
        const bool same = (ev->element != 0 && ev->kind != SX_WIN_EV_MOUSE_MOVE)
                              ? (q->element == ev->element)
                              : (q->value == ev->value);
        if (q->kind == ev->kind && q->window == ev->window && same)
        {
            o->count--;
            memmove(&o->queue[i], &o->queue[i + 1], (o->count - i) * sizeof o->queue[0]);
            break;
        }
    }
    push_event(w, owner, ev);
}

static uint32_t timer_handle(const Owner *o, size_t i)
{
    return ((uint32_t)SX_WIN_KIND_TIMER << KIND_SHIFT) |
           ((uint32_t)o->timers[i].gen << GEN_SHIFT) | (uint32_t)(i + 1);
}

/* Queue an event for each timer that is due. A repeating timer that was due more than once
 * gives one event and goes on at its own beat. */
static void run_timers(SxWinService *w, Owner *o)
{
    const Uint64 now = SDL_GetTicks();
    for (size_t i = 0; i < SX_WIN_TIMERS_EACH; i++)
    {
        Timer *t = &o->timers[i];
        if (!t->used || now < t->due)
        {
            continue;
        }
        Event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = SX_WIN_EV_TIMER;
        ev.value = timer_handle(o, i);
        push_latest(w, o->owner, &ev);
        if (t->repeat)
        {
            t->due += (((now - t->due) / t->interval) + 1) * t->interval;
        }
        else
        {
            t->used = false;
        }
    }
}

/* Milliseconds until the program's next timer is due, or -1. */
static int32_t next_timer(const Owner *o)
{
    const Uint64 now = SDL_GetTicks();
    int32_t best = -1;
    for (size_t i = 0; i < SX_WIN_TIMERS_EACH; i++)
    {
        const Timer *t = &o->timers[i];
        if (t->used)
        {
            const int32_t left = (t->due > now) ? (int32_t)(t->due - now) : 0;
            best = (best < 0 || left < best) ? left : best;
        }
    }
    return best;
}

/* The queue index of the oldest event the mask wants, or -1. */
static int wanted_event(const Owner *o, uint32_t mask)
{
    for (size_t i = 0; i < o->count; i++)
    {
        if (mask == 0 || ((mask >> o->queue[i].kind) & 1u) != 0)
        {
            return (int)i;
        }
    }
    return -1;
}

static void free_slot(SxWinService *w, size_t slot)
{
    Obj *o = &w->obj[slot];
    SDL_free(o->text);
    o->text = NULL;
    o->text_len = 0;
    sx_text_destroy(o->edit);
    o->edit = NULL;
    sx_rows_destroy(o->rows);
    o->rows = NULL;
    sx_drawing_destroy(o->drawing);
    o->drawing = NULL;
    SDL_free(o->pixels);
    o->pixels = NULL;
    o->kind = OBJ_FREE;
}

static void mark_gone(SxWinService *w, int wm_id)
{
    if (wm_id >= 0 && w->gone_count < (sizeof w->gone / sizeof w->gone[0]))
    {
        w->gone[w->gone_count++] = wm_id;
    }
}

/* Free a window and its elements, however deep; if shown, it is closed on screen. */
static void free_window(SxWinService *w, size_t slot)
{
    for (size_t i = 1; i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind != OBJ_FREE && o->kind != OBJ_WINDOW && o->window == slot)
        {
            free_slot(w, i);
        }
    }
    mark_gone(w, w->obj[slot].wm_id);
    free_slot(w, slot);
}

/* True when the element is inside the one at `slot`, at any depth. */
static bool is_inside(const SxWinService *w, const Obj *o, size_t slot)
{
    for (size_t p = o->parent; w->obj[p].kind != OBJ_WINDOW; p = w->obj[p].parent)
    {
        if (p == slot)
        {
            return true;
        }
    }
    return false;
}

/* Free an element and everything in it: all are found before any is freed, so the parents
 * are still there to follow. */
static void free_element(SxWinService *w, size_t slot)
{
    bool doomed[OBJECTS];
    for (size_t i = 0; i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        doomed[i] = i == slot || (i != 0 && o->kind != OBJ_FREE && o->kind != OBJ_WINDOW &&
                                  o->window == w->obj[slot].window && is_inside(w, o, slot));
    }
    for (size_t i = 1; i < OBJECTS; i++)
    {
        if (doomed[i])
        {
            free_slot(w, i);
        }
    }
}

/* ---- the functions (lock held) ---- */

static int refuse(Call *c, unsigned offset, int status)
{
    c->detail = (uint16_t)offset;
    return status;
}

/* The object takes the call's text. */
static void take_text(Obj *o, Call *c)
{
    SDL_free(o->text);
    o->text = c->text;
    o->text_len = c->text_len;
    c->text = NULL;
}

static bool is_menu_part(const Obj *o)
{
    return o->kind == OBJ_MENU_BAR || o->kind == OBJ_MENU || o->kind == OBJ_MENU_ITEM;
}

/* An element that can have the window's keyboard. */
static bool takes_keys(const Obj *o)
{
    return o->edit != NULL || o->rows != NULL;
}

/* Not shown (or, for disabled, not working) because it or a container around it is not. */
static bool is_hidden(const SxWinService *w, const Obj *o)
{
    for (; o->kind != OBJ_WINDOW; o = &w->obj[o->parent])
    {
        if (o->hidden)
        {
            return true;
        }
    }
    return false;
}

static bool is_disabled(const SxWinService *w, const Obj *o)
{
    for (; o->kind != OBJ_WINDOW; o = &w->obj[o->parent])
    {
        if (o->disabled)
        {
            return true;
        }
    }
    return false;
}

/* The element with a window's keyboard, or NULL; one that went, or is hidden or disabled,
 * loses it. */
static Obj *keyboard_of(SxWinService *w, Obj *win)
{
    Obj *o = find_any(w, win->keyboard);
    if (o == NULL || is_hidden(w, o) || is_disabled(w, o))
    {
        win->keyboard = 0;
        return NULL;
    }
    return o;
}

/* A window's open menu, or NULL; one that went, or is hidden or disabled, is closed. */
static Obj *menu_of(SxWinService *w, Obj *win)
{
    Obj *o = find_any(w, win->menu);
    if (o == NULL || is_hidden(w, o) || is_disabled(w, o))
    {
        win->menu = 0;
        return NULL;
    }
    return o;
}

/* How many characters across and lines down a text or list shows. */
static size_t cells_across(const Obj *o)
{
    const SxTheme *t = sx_ui_default_theme();
    const int n = (o->w - (2 * t->pad)) / sx_ui_char_w(t);
    return (n > 1) ? (size_t)n : 1;
}

static size_t lines_down(const Obj *o)
{
    const int n = o->h / sx_ui_row_h(sx_ui_default_theme());
    return (n > 1) ? (size_t)n : 1;
}

/* An event of an element. */
static void push_element(SxWinService *w, const Obj *o, uint16_t kind, uint32_t value)
{
    Event ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = kind;
    ev.window = handle_of(w, o->window);
    ev.element = handle_of(w, (size_t)(o - w->obj));
    ev.value = value;
    if (kind == SX_WIN_EV_VALUE || kind == SX_WIN_EV_TEXT)
    {
        push_latest(w, o->owner, &ev);
    }
    else
    {
        push_event(w, o->owner, &ev);
    }
}

/* The user's choice of a row. */
static void choose_row(SxWinService *w, Obj *o, int row)
{
    const bool changed = (row != o->rows->chosen);
    sx_rows_choose(o->rows, row, lines_down(o));
    if (changed && row >= 0)
    {
        push_element(w, o, SX_WIN_EV_VALUE, (uint32_t)row);
    }
}

static int natural_width(const Obj *o)
{
    const SxTheme *t = sx_ui_default_theme();
    return ((int)o->text_len * sx_ui_char_w(t)) + (2 * t->pad);
}

/* The most rows a wrapping label draws. */
#define LABEL_LINES_MAX 32

/* A label with a set width and more than one row of height breaks its text over its rows. */
static bool wraps(const Obj *o)
{
    return o->kind == OBJ_LABEL && !o->natural_w &&
           o->h >= 2 * sx_ui_row_h(sx_ui_default_theme());
}

/* Characters across a label (labels draw with no padding). */
static size_t label_cols(const Obj *o)
{
    const int n = o->w / sx_ui_char_w(sx_ui_default_theme());
    return (n > 1) ? (size_t)n : 1;
}

static int query(const SxWinService *w, Call *c)
{
    sx_win_put16(&c->b[SX_WB_QUERY_VERSION], SX_WIN_VERSION);
    sx_win_put16(&c->b[SX_WB_QUERY_LOWEST], SX_WIN_VERSION);
    sx_win_put32(&c->b[SX_WB_QUERY_FEATURES],
                 SX_WIN_FEATURE_WINDOWS | SX_WIN_FEATURE_ELEMENTS | SX_WIN_FEATURE_TIMERS |
                     SX_WIN_FEATURE_MENUS | SX_WIN_FEATURE_TEXT | SX_WIN_FEATURE_LISTS |
                     SX_WIN_FEATURE_EDITS | SX_WIN_FEATURE_DRAWING | SX_WIN_FEATURE_PICTURES);
    sx_win_put16(&c->b[SX_WB_QUERY_WINDOWS], SX_WIN_WINDOWS_EACH);
    sx_win_put16(&c->b[SX_WB_QUERY_ELEMENTS], SX_WIN_ELEMENTS_EACH);
    sx_win_put16(&c->b[SX_WB_QUERY_EVENTS], SX_WIN_QUEUE);
    sx_win_put16(&c->b[SX_WB_QUERY_TEXT], SX_WIN_TEXT_MAX);
    sx_win_put32(&c->b[SX_WB_QUERY_BATCH], SX_BATCH_MAX);
    sx_win_put16(&c->b[SX_WB_QUERY_SCREEN_W], (uint16_t)w->screen_w);
    sx_win_put16(&c->b[SX_WB_QUERY_SCREEN_H], (uint16_t)w->screen_h);
    return SX_WIN_OK;
}

static int hello(Call *c)
{
    if (sx_win_get16(&c->b[SX_WB_HELLO_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_HELLO_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (sx_win_get16(&c->b[SX_WB_HELLO_NEEDED]) > SX_WIN_VERSION)
    {
        return refuse(c, SX_WB_HELLO_NEEDED, SX_WIN_TOO_OLD);
    }
    return SX_WIN_OK;
}

static int open_window(SxWinService *w, uint32_t owner, Call *c)
{
    const int width = sx_win_get16s(&c->b[SX_WB_OPEN_W]);
    const int height = sx_win_get16s(&c->b[SX_WB_OPEN_H]);
    const uint16_t flags = sx_win_get16(&c->b[SX_WB_OPEN_FLAGS]);
    if ((flags & ~FLAGS_KNOWN) != 0)
    {
        return refuse(c, SX_WB_OPEN_FLAGS, SX_WIN_RESERVED_NOT_ZERO);
    }
    if ((flags & (SX_WIN_FLAG_MAXIMISE | SX_WIN_FLAG_RESIZABLE)) == SX_WIN_FLAG_MAXIMISE ||
        (flags & (SX_WIN_FLAG_QUESTION | SX_WIN_FLAG_SYSTEM)) ==
            (SX_WIN_FLAG_QUESTION | SX_WIN_FLAG_SYSTEM))
    {
        return refuse(c, SX_WB_OPEN_FLAGS, SX_WIN_BAD_ARGUMENT);
    }
    if (sx_win_get16(&c->b[SX_WB_OPEN_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_OPEN_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (sx_win_get16(&c->b[SX_WB_OPEN_RESERVED2]) != 0)
    {
        return refuse(c, SX_WB_OPEN_RESERVED2, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (width < SX_WIN_MIN_SIZE || width > SX_WIN_MAX_SIZE)
    {
        return refuse(c, SX_WB_OPEN_W, SX_WIN_BAD_ARGUMENT);
    }
    if (height < SX_WIN_MIN_SIZE || height > SX_WIN_MAX_SIZE)
    {
        return refuse(c, SX_WB_OPEN_H, SX_WIN_BAD_ARGUMENT);
    }
    const size_t slot = (count_owned(w, owner, true) < SX_WIN_WINDOWS_EACH) ? take_slot(w) : 0;
    if (slot == 0)
    {
        return refuse(c, SX_WB_QUERY_WINDOWS, SX_WIN_TOO_MANY);
    }
    Obj *o = &w->obj[slot];
    o->kind = OBJ_WINDOW;
    o->owner = owner;
    o->w = width;
    o->h = height;
    o->flags = flags;
    o->wm_id = WM_NEW;
    take_text(o, c);
    sx_win_put32(&c->b[SX_WB_OPEN_HANDLE], handle_of(w, slot));
    return SX_WIN_OK;
}

static int close_window(SxWinService *w, uint32_t owner, Call *c)
{
    const uint32_t handle = sx_win_get32(&c->b[SX_WB_CLOSE_HANDLE]);
    const Obj *o = find(w, owner, handle);
    if (o == NULL)
    {
        return refuse(c, SX_WB_CLOSE_HANDLE, SX_WIN_NO_SUCH_HANDLE);
    }
    if (o->kind != OBJ_WINDOW)
    {
        return refuse(c, SX_WB_CLOSE_HANDLE, SX_WIN_WRONG_KIND);
    }
    free_window(w, handle & SLOT_MASK);
    return SX_WIN_OK;
}

/* REFUSE-CLOSE: the program keeps a window it was asked to close (its own question was
 * cancelled). A log-out waiting on it stops (src/docs/plan-sessions.md section 3). */
static int refuse_close(SxWinService *w, Owner *own, uint32_t owner, Call *c)
{
    const uint32_t handle = sx_win_get32(&c->b[SX_WB_REFUSE_HANDLE]);
    const Obj *o = find(w, owner, handle);
    if (o == NULL)
    {
        return refuse(c, SX_WB_REFUSE_HANDLE, SX_WIN_NO_SUCH_HANDLE);
    }
    if (o->kind != OBJ_WINDOW)
    {
        return refuse(c, SX_WB_REFUSE_HANDLE, SX_WIN_WRONG_KIND);
    }
    own->refused = true;
    return SX_WIN_OK;
}

/* The parents an element kind may have. */
static bool parent_fits(ObjKind kind, ObjKind parent)
{
    switch (kind)
    {
    case OBJ_MENU_BAR:
        return parent == OBJ_WINDOW;
    case OBJ_MENU:
        return parent == OBJ_MENU_BAR;
    case OBJ_MENU_ITEM:
        return parent == OBJ_MENU;
    default:
        return parent == OBJ_WINDOW || parent == OBJ_CONTAINER;
    }
}

/* Kinds whose width (height) follows the text when it is given as 0. */
static bool natural_wide(ObjKind kind)
{
    return kind == OBJ_LABEL || kind == OBJ_BUTTON;
}

static bool natural_high(ObjKind kind)
{
    return natural_wide(kind) || kind == OBJ_TEXT_FIELD;
}

static bool without_text(ObjKind kind)
{
    return kind == OBJ_CONTAINER || kind == OBJ_MENU_BAR || kind == OBJ_TEXT_AREA ||
           kind == OBJ_LIST || kind == OBJ_DRAWING || kind == OBJ_PICTURE;
}

/* A part of a menu has no place or size of its own. */
static int check_menu_part(Call *c)
{
    static const unsigned ZERO[] = {SX_WB_CREATE_X, SX_WB_CREATE_Y, SX_WB_CREATE_W,
                                    SX_WB_CREATE_H};
    for (size_t i = 0; i < sizeof ZERO / sizeof ZERO[0]; i++)
    {
        if (sx_win_get16(&c->b[ZERO[i]]) != 0)
        {
            return refuse(c, ZERO[i], SX_WIN_BAD_ARGUMENT);
        }
    }
    return SX_WIN_OK;
}

/* CREATE-ELEMENT's own fields, against its parent. */
static int check_element(Call *c, ObjKind kind, const Obj *parent)
{
    const uint8_t *b = c->b;
    const int x = sx_win_get16s(&b[SX_WB_CREATE_X]);
    const int y = sx_win_get16s(&b[SX_WB_CREATE_Y]);
    const int width = sx_win_get16s(&b[SX_WB_CREATE_W]);
    const int height = sx_win_get16s(&b[SX_WB_CREATE_H]);
    if (without_text(kind) && c->text_len != 0)
    {
        return refuse(c, SX_WB_CREATE_TEXT_LEN, SX_WIN_BAD_ARGUMENT);
    }
    if (kind == OBJ_MENU_BAR || kind == OBJ_MENU || kind == OBJ_MENU_ITEM)
    {
        return check_menu_part(c);
    }
    if (x < 0 || x >= parent->w)
    {
        return refuse(c, SX_WB_CREATE_X, SX_WIN_BAD_ARGUMENT);
    }
    if (y < 0 || y >= parent->h)
    {
        return refuse(c, SX_WB_CREATE_Y, SX_WIN_BAD_ARGUMENT);
    }
    if (width < (natural_wide(kind) ? 0 : 1) || width > SX_WIN_MAX_SIZE)
    {
        return refuse(c, SX_WB_CREATE_W, SX_WIN_BAD_ARGUMENT);
    }
    if (height < (natural_high(kind) ? 0 : 1) || height > SX_WIN_MAX_SIZE)
    {
        return refuse(c, SX_WB_CREATE_H, SX_WIN_BAD_ARGUMENT);
    }
    /* A picture's size is the size of its pixels: SX_WIN_PICTURE_MAX at most each way. */
    if (kind == OBJ_PICTURE && width > SX_WIN_PICTURE_MAX)
    {
        return refuse(c, SX_WB_CREATE_W, SX_WIN_BAD_ARGUMENT);
    }
    if (kind == OBJ_PICTURE && height > SX_WIN_PICTURE_MAX)
    {
        return refuse(c, SX_WB_CREATE_H, SX_WIN_BAD_ARGUMENT);
    }
    return SX_WIN_OK;
}

static bool has_bar(const SxWinService *w, size_t window)
{
    for (size_t i = 1; i < OBJECTS; i++)
    {
        if (w->obj[i].kind == OBJ_MENU_BAR && w->obj[i].window == window)
        {
            return true;
        }
    }
    return false;
}

/* The element takes the call's text: as what is edited, or as what is shown. false: out of
 * memory. */
static bool give_text(Obj *o, Call *c)
{
    if (o->edit == NULL)
    {
        take_text(o, c);
        return true;
    }
    if (sx_text_replace(o->edit, 0, o->edit->len, c->text, c->text_len) != 0)
    {
        return false;
    }
    sx_text_forget(o->edit); /* a new text: nothing to undo */
    return true;
}

/* A new element's contents, colours and size. false: out of memory. */
static bool fill_element(Obj *o, Call *c)
{
    uint32_t text = SX_WIN_ROLE_TEXT;
    uint32_t back = 0;
    switch (o->kind)
    {
    case OBJ_BUTTON:
    case OBJ_MENU_BAR:
    case OBJ_MENU:
    case OBJ_MENU_ITEM:
        text = SX_WIN_ROLE_HEADING_TEXT;
        back = SX_WIN_ROLE_HEADING;
        break;
    case OBJ_TEXT_AREA:
    case OBJ_TEXT_FIELD:
        o->edit = sx_text_create((o->kind == OBJ_TEXT_AREA) ? SX_WIN_AREA_MAX : SX_WIN_TEXT_MAX,
                                 o->kind == OBJ_TEXT_AREA);
        back = SX_WIN_ROLE_PANEL;
        break;
    case OBJ_DRAWING:
        o->drawing = sx_drawing_create();
        break;
    case OBJ_LIST:
        o->rows = sx_rows_create();
        back = SX_WIN_ROLE_PANEL;
        break;
    default:
        break;
    }
    const bool edits = (o->kind == OBJ_TEXT_AREA || o->kind == OBJ_TEXT_FIELD);
    if ((edits && o->edit == NULL) || (o->kind == OBJ_LIST && o->rows == NULL) ||
        (o->kind == OBJ_DRAWING && o->drawing == NULL) ||
        !give_text(o, c))
    {
        return false;
    }
    o->text_colour = SX_WIN_COLOUR_ROLE | text;
    o->background = (back != 0) ? (SX_WIN_COLOUR_ROLE | back) : 0;
    if (o->w == 0 && natural_wide(o->kind))
    {
        o->natural_w = true;
        o->w = natural_width(o);
    }
    if (o->h == 0)
    {
        o->h = sx_ui_row_h(sx_ui_default_theme());
    }
    return true;
}

static size_t count_drawings(const SxWinService *w, uint32_t owner)
{
    size_t n = 0;
    for (size_t i = 1; i < OBJECTS; i++)
    {
        n += (w->obj[i].kind == OBJ_DRAWING && w->obj[i].owner == owner) ? 1u : 0u;
    }
    return n;
}

static int create_element(SxWinService *w, uint32_t owner, Call *c)
{
    static const ObjKind KINDS[] = {OBJ_FREE,     OBJ_LABEL,     OBJ_BUTTON,
                                    OBJ_CONTAINER, OBJ_MENU_BAR,  OBJ_MENU,
                                    OBJ_MENU_ITEM, OBJ_TEXT_AREA, OBJ_TEXT_FIELD,
                                    OBJ_LIST,      OBJ_DRAWING,   OBJ_PICTURE};
    const uint16_t kind = sx_win_get16(&c->b[SX_WB_CREATE_KIND]);
    const uint32_t parent_handle = sx_win_get32(&c->b[SX_WB_CREATE_PARENT]);
    if (sx_win_get16(&c->b[SX_WB_CREATE_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_CREATE_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (sx_win_get16(&c->b[SX_WB_CREATE_RESERVED2]) != 0)
    {
        return refuse(c, SX_WB_CREATE_RESERVED2, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (kind < SX_WIN_LABEL || kind > SX_WIN_PICTURE)
    {
        return refuse(c, SX_WB_CREATE_KIND, SX_WIN_BAD_ARGUMENT);
    }
    const Obj *parent = find(w, owner, parent_handle);
    if (parent == NULL)
    {
        return refuse(c, SX_WB_CREATE_PARENT, SX_WIN_NO_SUCH_HANDLE);
    }
    if (!parent_fits(KINDS[kind], parent->kind))
    {
        return refuse(c, SX_WB_CREATE_PARENT, SX_WIN_WRONG_KIND);
    }
    const int st = check_element(c, KINDS[kind], parent);
    if (st != SX_WIN_OK)
    {
        return st;
    }
    if (KINDS[kind] == OBJ_MENU_BAR && has_bar(w, parent_handle & SLOT_MASK))
    {
        return SX_WIN_TOO_MANY;
    }
    if (KINDS[kind] == OBJ_DRAWING && count_drawings(w, owner) >= SX_WIN_DRAWINGS_EACH)
    {
        return SX_WIN_TOO_MANY;
    }
    const size_t slot = (count_owned(w, owner, false) < SX_WIN_ELEMENTS_EACH) ? take_slot(w) : 0;
    if (slot == 0)
    {
        return refuse(c, SX_WB_QUERY_ELEMENTS, SX_WIN_TOO_MANY);
    }
    Obj *o = &w->obj[slot];
    o->kind = KINDS[kind];
    o->owner = owner;
    o->parent = parent_handle & SLOT_MASK;
    o->window = (parent->kind == OBJ_WINDOW) ? o->parent : parent->window;
    o->x = sx_win_get16s(&c->b[SX_WB_CREATE_X]);
    o->y = sx_win_get16s(&c->b[SX_WB_CREATE_Y]);
    o->w = sx_win_get16s(&c->b[SX_WB_CREATE_W]);
    o->h = sx_win_get16s(&c->b[SX_WB_CREATE_H]);
    if (!fill_element(o, c))
    {
        free_slot(w, slot);
        return SX_WIN_TOO_MANY; /* out of memory */
    }
    sx_win_put32(&c->b[SX_WB_CREATE_HANDLE], handle_of(w, slot));
    return SX_WIN_OK;
}

static int set_text(SxWinService *w, uint32_t owner, Call *c)
{
    if (sx_win_get16(&c->b[SX_WB_SETTEXT_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_SETTEXT_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    Obj *o = find(w, owner, sx_win_get32(&c->b[SX_WB_SETTEXT_HANDLE]));
    if (o == NULL)
    {
        return refuse(c, SX_WB_SETTEXT_HANDLE, SX_WIN_NO_SUCH_HANDLE);
    }
    if (o->kind == OBJ_WINDOW || without_text(o->kind))
    {
        return refuse(c, SX_WB_SETTEXT_HANDLE, SX_WIN_WRONG_KIND);
    }
    if (!give_text(o, c))
    {
        return SX_WIN_TOO_MANY; /* out of memory */
    }
    if (o->natural_w)
    {
        o->w = natural_width(o);
    }
    return SX_WIN_OK;
}

/* The caller's window or element named at `offset`; NULL with *st set when refused. */
static Obj *named(SxWinService *w, uint32_t owner, Call *c, unsigned offset, bool window, int *st)
{
    Obj *o = find(w, owner, sx_win_get32(&c->b[offset]));
    if (o == NULL)
    {
        *st = refuse(c, offset, SX_WIN_NO_SUCH_HANDLE);
        return NULL;
    }
    if ((o->kind == OBJ_WINDOW) != window)
    {
        *st = refuse(c, offset, SX_WIN_WRONG_KIND);
        return NULL;
    }
    *st = SX_WIN_OK;
    return o;
}

static int set_title(SxWinService *w, uint32_t owner, Call *c)
{
    int st = SX_WIN_OK;
    if (sx_win_get16(&c->b[SX_WB_TITLE_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_TITLE_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    Obj *o = named(w, owner, c, SX_WB_TITLE_WINDOW, true, &st);
    if (o != NULL)
    {
        take_text(o, c);
        o->changes |= CHANGE_TITLE;
    }
    return st;
}

static int move_resize(SxWinService *w, uint32_t owner, Call *c)
{
    const int width = sx_win_get16s(&c->b[SX_WB_MOVE_W]);
    const int height = sx_win_get16s(&c->b[SX_WB_MOVE_H]);
    int st = SX_WIN_OK;
    Obj *o = named(w, owner, c, SX_WB_MOVE_WINDOW, true, &st);
    if (o == NULL)
    {
        return st;
    }
    if (width < SX_WIN_MIN_SIZE || width > SX_WIN_MAX_SIZE)
    {
        return refuse(c, SX_WB_MOVE_W, SX_WIN_BAD_ARGUMENT);
    }
    if (height < SX_WIN_MIN_SIZE || height > SX_WIN_MAX_SIZE)
    {
        return refuse(c, SX_WB_MOVE_H, SX_WIN_BAD_ARGUMENT);
    }
    o->place_x = sx_win_get16s(&c->b[SX_WB_MOVE_X]);
    o->place_y = sx_win_get16s(&c->b[SX_WB_MOVE_Y]);
    o->w = width;
    o->h = height;
    o->changes |= CHANGE_PLACE;
    return SX_WIN_OK;
}

static int show_hide(SxWinService *w, uint32_t owner, Call *c)
{
    const uint16_t shown = sx_win_get16(&c->b[SX_WB_SHOW_SHOWN]);
    int st = SX_WIN_OK;
    if (sx_win_get16(&c->b[SX_WB_SHOW_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_SHOW_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    Obj *o = named(w, owner, c, SX_WB_SHOW_WINDOW, true, &st);
    if (o == NULL)
    {
        return st;
    }
    if (shown > 1)
    {
        return refuse(c, SX_WB_SHOW_SHOWN, SX_WIN_BAD_ARGUMENT);
    }
    o->hidden = (shown == 0);
    o->changes |= CHANGE_SHOWN;
    return SX_WIN_OK;
}

static int destroy_element(SxWinService *w, uint32_t owner, Call *c)
{
    int st = SX_WIN_OK;
    if (named(w, owner, c, SX_WB_DESTROY_HANDLE, false, &st) != NULL)
    {
        free_element(w, sx_win_get32(&c->b[SX_WB_DESTROY_HANDLE]) & SLOT_MASK);
    }
    return st;
}

bool sx_win_colour_ok(uint32_t v)
{
    const uint32_t kind = v & 0xFF000000u;
    const uint32_t role = v & 0x00FFFFFFu;
    return kind == SX_WIN_COLOUR_RGB ||
           (kind == SX_WIN_COLOUR_ROLE && role >= SX_WIN_ROLE_BACKGROUND &&
            role <= SX_WIN_ROLE_LINE);
}

/* True when an element has the property. */
static bool has_property(const Obj *o, uint16_t number)
{
    switch (number)
    {
    case SX_WIN_PROP_VALUE:
    case SX_WIN_PROP_ROWS:
        return o->rows != NULL;
    case SX_WIN_PROP_TEXT_LENGTH:
    case SX_WIN_PROP_SELECT_START:
    case SX_WIN_PROP_SELECT_END:
    case SX_WIN_PROP_READ_ONLY:
    case SX_WIN_PROP_EDITS:
    case SX_WIN_PROP_UNDO_STEPS:
        return o->edit != NULL;
    case SX_WIN_PROP_KEYBOARD:
        return takes_keys(o);
    default:
        return number >= SX_WIN_PROP_VISIBLE && number <= SX_WIN_PROP_BACKGROUND;
    }
}

/* Give an element its window's keyboard, or take it away; false: it cannot have it now. */
static bool put_keyboard(SxWinService *w, Obj *o, uint32_t v)
{
    Obj *win = &w->obj[o->window];
    const uint32_t handle = handle_of(w, (size_t)(o - w->obj));
    if (v > 1 || (v == 1 && (is_hidden(w, o) || is_disabled(w, o))))
    {
        return false;
    }
    if (v == 1)
    {
        win->keyboard = handle;
    }
    else if (win->keyboard == handle)
    {
        win->keyboard = 0;
    }
    return true;
}

/* Check and put one of a text's or list's own properties. */
static bool put_own(SxWinService *w, Obj *o, uint16_t number, uint32_t v)
{
    switch (number)
    {
    case SX_WIN_PROP_VALUE:
        if (v != SX_WIN_NO_ROW && v >= o->rows->count)
        {
            return false;
        }
        sx_rows_choose(o->rows, (v == SX_WIN_NO_ROW) ? -1 : (int)v, lines_down(o));
        return true;
    case SX_WIN_PROP_SELECT_START:
    case SX_WIN_PROP_SELECT_END:
        if (v > o->edit->len)
        {
            return false;
        }
        o->edit->wanting = false;
        if (number == SX_WIN_PROP_SELECT_START)
        {
            o->edit->start = v;
            return true;
        }
        o->edit->caret = v;
        sx_text_follow(o->edit, cells_across(o), lines_down(o));
        return true;
    case SX_WIN_PROP_READ_ONLY:
        if (v > 1)
        {
            return false;
        }
        o->edit->read_only = (v == 1);
        return true;
    case SX_WIN_PROP_KEYBOARD:
        return put_keyboard(w, o, v);
    case SX_WIN_PROP_UNDO_STEPS:
        if (v == 0)
        {
            sx_text_forget(o->edit);
        }
        return v == 0;
    default:
        return false; /* it cannot be set */
    }
}

/* The edits that can be done on a text now, bit n: edit n. */
static uint32_t edits_of(const SxWinService *w, const SxText *t)
{
    const bool may = !t->read_only;
    const bool some = t->start != t->caret;
    return ((may && t->steps > 0) ? (1u << SX_WIN_EDIT_UNDO) : 0u) |
           ((may && some) ? (1u << SX_WIN_EDIT_CUT) : 0u) |
           (some ? (1u << SX_WIN_EDIT_COPY) : 0u) |
           ((may && w->clipboard_text) ? (1u << SX_WIN_EDIT_PASTE) : 0u);
}

static uint32_t own_of(SxWinService *w, const Obj *o, uint16_t number)
{
    switch (number)
    {
    case SX_WIN_PROP_VALUE:
        return (o->rows->chosen < 0) ? SX_WIN_NO_ROW : (uint32_t)o->rows->chosen;
    case SX_WIN_PROP_ROWS:
        return (uint32_t)o->rows->count;
    case SX_WIN_PROP_TEXT_LENGTH:
        return (uint32_t)o->edit->len;
    case SX_WIN_PROP_SELECT_START:
        return (uint32_t)o->edit->start;
    case SX_WIN_PROP_SELECT_END:
        return (uint32_t)o->edit->caret;
    case SX_WIN_PROP_READ_ONLY:
        return o->edit->read_only ? 1 : 0;
    case SX_WIN_PROP_EDITS:
        return edits_of(w, o->edit);
    case SX_WIN_PROP_UNDO_STEPS:
        return (uint32_t)o->edit->steps;
    default: /* SX_WIN_PROP_KEYBOARD */
        return (keyboard_of(w, &w->obj[o->window]) == o) ? 1 : 0;
    }
}

/* Check and put one property; false: the value is out of range for this element. */
static bool put_property(const SxWinService *w, Obj *o, uint16_t number, uint32_t v)
{
    const Obj *parent = &w->obj[o->parent];
    switch (number)
    {
    case SX_WIN_PROP_VISIBLE:
        o->hidden = (v == 0);
        return v <= 1;
    case SX_WIN_PROP_ENABLED:
        o->disabled = (v == 0);
        return v <= 1;
    case SX_WIN_PROP_X:
        o->x = (v < (uint32_t)parent->w) ? (int)v : o->x;
        return v < (uint32_t)parent->w;
    case SX_WIN_PROP_Y:
        o->y = (v < (uint32_t)parent->h) ? (int)v : o->y;
        return v < (uint32_t)parent->h;
    case SX_WIN_PROP_W:
        /* A picture keeps the size it was made with: its pixels are that size. */
        if (v > SX_WIN_MAX_SIZE || (v == 0 && !natural_wide(o->kind)) || o->kind == OBJ_PICTURE)
        {
            return false;
        }
        o->natural_w = (v == 0);
        o->w = (v == 0) ? natural_width(o) : (int)v;
        return true;
    case SX_WIN_PROP_H:
        if (v > SX_WIN_MAX_SIZE || (v == 0 && !natural_high(o->kind)) || o->kind == OBJ_PICTURE)
        {
            return false;
        }
        o->h = (v == 0) ? sx_ui_row_h(sx_ui_default_theme()) : (int)v;
        return true;
    case SX_WIN_PROP_TEXT_COLOUR:
        o->text_colour = sx_win_colour_ok(v) ? v : o->text_colour;
        return sx_win_colour_ok(v);
    case SX_WIN_PROP_BACKGROUND:
        o->background = (v == 0 || sx_win_colour_ok(v)) ? v : o->background;
        return v == 0 || sx_win_colour_ok(v);
    default:
        return false;
    }
}

static uint32_t property_of(const Obj *o, uint16_t number)
{
    switch (number)
    {
    case SX_WIN_PROP_VISIBLE:
        return o->hidden ? 0 : 1;
    case SX_WIN_PROP_ENABLED:
        return o->disabled ? 0 : 1;
    case SX_WIN_PROP_X:
        return (uint32_t)o->x;
    case SX_WIN_PROP_Y:
        return (uint32_t)o->y;
    case SX_WIN_PROP_W:
        return (uint32_t)o->w;
    case SX_WIN_PROP_H:
        return (uint32_t)o->h;
    case SX_WIN_PROP_TEXT_COLOUR:
        return o->text_colour;
    default:
        return o->background;
    }
}

static int property(SxWinService *w, uint32_t owner, Call *c, bool put)
{
    const uint16_t number = sx_win_get16(&c->b[SX_WB_PROP_NUMBER]);
    const uint32_t value = sx_win_get32(&c->b[SX_WB_PROP_VALUE]);
    int st = SX_WIN_OK;
    if (sx_win_get16(&c->b[SX_WB_PROP_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_PROP_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    Obj *o = named(w, owner, c, SX_WB_PROP_HANDLE, false, &st);
    if (o == NULL)
    {
        return st;
    }
    if (!has_property(o, number))
    {
        return refuse(c, SX_WB_PROP_NUMBER, SX_WIN_BAD_ARGUMENT);
    }
    if (!put)
    {
        sx_win_put32(&c->b[SX_WB_PROP_VALUE], (number > SX_WIN_PROP_BACKGROUND)
                                                  ? own_of(w, o, number)
                                                  : property_of(o, number));
        return SX_WIN_OK;
    }
    if ((number == SX_WIN_PROP_VISIBLE || number == SX_WIN_PROP_ENABLED) && value > 1)
    {
        return refuse(c, SX_WB_PROP_VALUE, SX_WIN_BAD_ARGUMENT);
    }
    const bool placed = number >= SX_WIN_PROP_X && number <= SX_WIN_PROP_H;
    bool ok = !(placed && is_menu_part(o));
    if (ok)
    {
        ok = (number > SX_WIN_PROP_BACKGROUND) ? put_own(w, o, number, value)
                                               : put_property(w, o, number, value);
    }
    (void)keyboard_of(w, &w->obj[o->window]); /* hidden or disabled: it loses the keyboard */
    (void)menu_of(w, &w->obj[o->window]);
    return ok ? SX_WIN_OK : refuse(c, SX_WB_PROP_VALUE, SX_WIN_BAD_ARGUMENT);
}

/* The text is copied into the call here and written to the program's memory after the lock. */
static int give_out(Call *c, const uint8_t *text, size_t length, unsigned to)
{
    c->text = SDL_malloc(length);
    if (c->text == NULL)
    {
        return SX_WIN_TOO_MANY;
    }
    memcpy(c->text, text, length);
    c->out_len = length;
    c->out_at = to;
    return SX_WIN_OK;
}

static int get_text(SxWinService *w, uint32_t owner, Call *c)
{
    const size_t room = sx_win_get16(&c->b[SX_WB_GETTEXT_ROOM]);
    int st = SX_WIN_OK;
    const Obj *o = named(w, owner, c, SX_WB_GETTEXT_HANDLE, false, &st);
    if (o == NULL)
    {
        return st;
    }
    if (without_text(o->kind))
    {
        return refuse(c, SX_WB_GETTEXT_HANDLE, SX_WIN_WRONG_KIND);
    }
    const uint8_t *text = (o->edit != NULL) ? o->edit->b : o->text;
    const size_t length = (o->edit != NULL) ? o->edit->len : o->text_len;
    sx_win_put16(&c->b[SX_WB_GETTEXT_LEN], (uint16_t)length);
    if (room == 0 || length == 0)
    {
        return SX_WIN_OK;
    }
    if (room < length)
    {
        return refuse(c, SX_WB_GETTEXT_ROOM, SX_WIN_BAD_ARGUMENT); /* never cut */
    }
    return give_out(c, text, length, SX_WB_GETTEXT_TO);
}

static int replace_text(SxWinService *w, uint32_t owner, Call *c)
{
    const uint32_t from = sx_win_get32(&c->b[SX_WB_REPLACE_START]);
    const uint32_t to = sx_win_get32(&c->b[SX_WB_REPLACE_END]);
    int st = SX_WIN_OK;
    if (sx_win_get16(&c->b[SX_WB_REPLACE_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_REPLACE_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    Obj *o = named(w, owner, c, SX_WB_REPLACE_HANDLE, false, &st);
    if (o == NULL)
    {
        return st;
    }
    if (o->edit == NULL)
    {
        return refuse(c, SX_WB_REPLACE_HANDLE, SX_WIN_WRONG_KIND);
    }
    if (from > to || to > o->edit->len)
    {
        return refuse(c, (from > to) ? SX_WB_REPLACE_START : SX_WB_REPLACE_END,
                      SX_WIN_BAD_ARGUMENT);
    }
    for (size_t i = 0; i < c->text_len && !o->edit->many; i++)
    {
        if (c->text[i] < 040)
        {
            return refuse(c, SX_WB_REPLACE_TEXT, SX_WIN_BAD_ARGUMENT); /* one line */
        }
    }
    return (sx_text_replace(o->edit, from, to, c->text, c->text_len) == 0) ? SX_WIN_OK
                                                                           : SX_WIN_TOO_MANY;
}

static int read_text(SxWinService *w, uint32_t owner, Call *c)
{
    const uint32_t from = sx_win_get32(&c->b[SX_WB_READ_START]);
    const size_t wanted = sx_win_get16(&c->b[SX_WB_READ_WANTED]);
    int st = SX_WIN_OK;
    const Obj *o = named(w, owner, c, SX_WB_READ_HANDLE, false, &st);
    if (o == NULL)
    {
        return st;
    }
    if (o->edit == NULL)
    {
        return refuse(c, SX_WB_READ_HANDLE, SX_WIN_WRONG_KIND);
    }
    if (from > o->edit->len)
    {
        return refuse(c, SX_WB_READ_START, SX_WIN_BAD_ARGUMENT);
    }
    const size_t n = SDL_min(wanted, o->edit->len - from);
    sx_win_put16(&c->b[SX_WB_READ_LEN], (uint16_t)n);
    return (n == 0) ? SX_WIN_OK : give_out(c, o->edit->b + from, n, SX_WB_READ_TO);
}

/* Queued for the desktop: only its thread may use the clipboard. */
static int edit_text(SxWinService *w, Owner *who, uint32_t owner, Call *c)
{
    const uint16_t edit = sx_win_get16(&c->b[SX_WB_EDIT_EDIT]);
    int st = SX_WIN_OK;
    if (sx_win_get16(&c->b[SX_WB_EDIT_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_EDIT_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    const Obj *o = named(w, owner, c, SX_WB_EDIT_HANDLE, false, &st);
    if (o == NULL)
    {
        return st;
    }
    if (o->edit == NULL)
    {
        return refuse(c, SX_WB_EDIT_HANDLE, SX_WIN_WRONG_KIND);
    }
    if (edit < SX_WIN_EDIT_UNDO || edit > SX_WIN_EDIT_PASTE)
    {
        return refuse(c, SX_WB_EDIT_EDIT, SX_WIN_BAD_ARGUMENT);
    }
    if (who->edit_count == SX_WIN_EDITS_EACH)
    {
        return SX_WIN_TOO_MANY;
    }
    who->edits[who->edit_count].element = sx_win_get32(&c->b[SX_WB_EDIT_HANDLE]);
    who->edits[who->edit_count].edit = edit;
    who->edit_count++;
    return SX_WIN_OK;
}

/* The caller's list named at 16; NULL with *st set when refused. */
static Obj *named_list(SxWinService *w, uint32_t owner, Call *c, int *st)
{
    Obj *o = named(w, owner, c, SX_WB_ROW_HANDLE, false, st);
    if (o != NULL && o->rows == NULL)
    {
        *st = refuse(c, SX_WB_ROW_HANDLE, SX_WIN_WRONG_KIND);
        return NULL;
    }
    return o;
}

static int insert_row(SxWinService *w, uint32_t owner, Call *c)
{
    const uint32_t at = sx_win_get32(&c->b[SX_WB_ROW_ROW]);
    int st = SX_WIN_OK;
    if (sx_win_get16(&c->b[SX_WB_ROW_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_ROW_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    Obj *o = named_list(w, owner, c, &st);
    if (o == NULL)
    {
        return st;
    }
    if (at > o->rows->count)
    {
        return refuse(c, SX_WB_ROW_ROW, SX_WIN_BAD_ARGUMENT);
    }
    if (o->rows->count == SX_WIN_ROWS_MAX ||
        sx_rows_insert(o->rows, at, c->text, c->text_len) != 0)
    {
        return SX_WIN_TOO_MANY;
    }
    c->text = NULL; /* the row's now */
    return SX_WIN_OK;
}

static int remove_rows(SxWinService *w, uint32_t owner, Call *c)
{
    const uint32_t first = sx_win_get32(&c->b[SX_WB_REMOVE_FIRST]);
    const uint32_t count = sx_win_get32(&c->b[SX_WB_REMOVE_COUNT]);
    int st = SX_WIN_OK;
    Obj *o = named_list(w, owner, c, &st);
    if (o == NULL)
    {
        return st;
    }
    if (first > o->rows->count)
    {
        return refuse(c, SX_WB_REMOVE_FIRST, SX_WIN_BAD_ARGUMENT);
    }
    if (count > o->rows->count - first)
    {
        return refuse(c, SX_WB_REMOVE_COUNT, SX_WIN_BAD_ARGUMENT);
    }
    sx_rows_remove(o->rows, first, count);
    return SX_WIN_OK;
}

/* The batch was checked before the lock. */
static int submit_batch(SxWinService *w, uint32_t owner, Call *c)
{
    const Obj *o = find(w, owner, sx_win_get32(&c->b[SX_WB_BATCH_AREA]));
    if (o == NULL)
    {
        return refuse(c, SX_WB_BATCH_AREA, SX_WIN_NO_SUCH_HANDLE);
    }
    if (o->kind != OBJ_DRAWING)
    {
        return refuse(c, SX_WB_BATCH_AREA, SX_WIN_WRONG_KIND);
    }
    return sx_drawing_add(o->drawing, c->text, c->text_len);
}

/* 600 SET-PICTURE: the pixels were copied in by copy_picture; the picture takes them. */
static int set_picture(SxWinService *w, uint32_t owner, Call *c)
{
    Obj *o = find(w, owner, sx_win_get32(&c->b[SX_WB_PICTURE_ELEMENT]));
    if (o == NULL)
    {
        return refuse(c, SX_WB_PICTURE_ELEMENT, SX_WIN_NO_SUCH_HANDLE);
    }
    if (o->kind != OBJ_PICTURE)
    {
        return refuse(c, SX_WB_PICTURE_ELEMENT, SX_WIN_WRONG_KIND);
    }
    if (c->text_len != (size_t)o->w * (size_t)o->h * 4u)
    {
        return refuse(c, SX_WB_PICTURE_LENGTH, SX_WIN_BAD_SIZE);
    }
    SDL_free(o->pixels);
    o->pixels = c->text;
    c->text = NULL; /* the picture's now */
    c->text_len = 0;
    return SX_WIN_OK;
}

static int set_timer(Owner *o, Call *c)
{
    const uint32_t ms = sx_win_get32(&c->b[SX_WB_TIMER_MS]);
    const uint16_t flags = sx_win_get16(&c->b[SX_WB_TIMER_FLAGS]);
    if ((flags & ~SX_WIN_TIMER_REPEAT) != 0)
    {
        return refuse(c, SX_WB_TIMER_FLAGS, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (sx_win_get16(&c->b[SX_WB_TIMER_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_TIMER_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (ms == 0 || ms > (uint32_t)INT32_MAX)
    {
        return refuse(c, SX_WB_TIMER_MS, SX_WIN_BAD_ARGUMENT);
    }
    for (size_t i = 0; i < SX_WIN_TIMERS_EACH; i++)
    {
        Timer *t = &o->timers[i];
        if (!t->used)
        {
            const uint8_t gen = (uint8_t)((t->gen + 1u) & GEN_MASK);
            t->used = true;
            t->gen = (gen == 0) ? 1 : gen;
            t->repeat = (flags & SX_WIN_TIMER_REPEAT) != 0;
            t->interval = ms;
            t->due = SDL_GetTicks() + ms;
            sx_win_put32(&c->b[SX_WB_TIMER_HANDLE], timer_handle(o, i));
            return SX_WIN_OK;
        }
    }
    return SX_WIN_TOO_MANY;
}

/* Cancel a timer; an event of it still waiting is taken out. */
static int cancel_timer(const SxWinService *w, Owner *o, uint32_t owner, Call *c)
{
    const uint32_t handle = sx_win_get32(&c->b[SX_WB_CANCEL_HANDLE]);
    for (size_t i = 0; i < SX_WIN_TIMERS_EACH; i++)
    {
        if (o->timers[i].used && timer_handle(o, i) == handle)
        {
            o->timers[i].used = false;
            for (size_t k = 0; k < o->count; k++)
            {
                if (o->queue[k].kind == SX_WIN_EV_TIMER && o->queue[k].value == handle)
                {
                    o->count--;
                    memmove(&o->queue[k], &o->queue[k + 1],
                            (o->count - k) * sizeof o->queue[0]);
                    break;
                }
            }
            return SX_WIN_OK;
        }
    }
    return refuse(c, SX_WB_CANCEL_HANDLE, (find((SxWinService *)w, owner, handle) != NULL)
                                              ? SX_WIN_WRONG_KIND
                                              : SX_WIN_NO_SUCH_HANDLE);
}

static int flush_events(Owner *o, Call *c)
{
    const uint32_t mask = sx_win_get32(&c->b[SX_WB_FLUSH_MASK]);
    if ((mask & ~MASK_KNOWN) != 0)
    {
        return refuse(c, SX_WB_FLUSH_MASK, SX_WIN_RESERVED_NOT_ZERO);
    }
    for (int i = wanted_event(o, mask); i >= 0; i = wanted_event(o, mask))
    {
        o->count--;
        memmove(&o->queue[i], &o->queue[i + 1], (o->count - (size_t)i) * sizeof o->queue[0]);
    }
    return SX_WIN_OK;
}

static int wait_event(Owner *o, Call *c)
{
    const uint32_t timeout = sx_win_get32(&c->b[SX_WB_WAIT_TIMEOUT]);
    const uint32_t mask = sx_win_get32(&c->b[SX_WB_WAIT_MASK]);
    if (timeout > (uint32_t)INT32_MAX && timeout != UINT32_MAX)
    {
        return refuse(c, SX_WB_WAIT_TIMEOUT, SX_WIN_BAD_ARGUMENT);
    }
    if ((mask & ~MASK_KNOWN) != 0)
    {
        return refuse(c, SX_WB_WAIT_MASK, SX_WIN_RESERVED_NOT_ZERO);
    }
    const int i = wanted_event(o, mask);
    if (i < 0)
    {
        c->wait.mask = mask;
        c->wait.timeout_ms = (timeout == UINT32_MAX) ? -1 : (int32_t)timeout;
        c->wait.timer_ms = next_timer(o);
        return (timeout == 0) ? SX_WIN_NO_EVENT : SX_WIN_MUST_WAIT;
    }
    const Event ev = o->queue[i];
    o->count--;
    memmove(&o->queue[i], &o->queue[i + 1], (o->count - (size_t)i) * sizeof o->queue[0]);
    uint8_t *r = &c->b[SX_WB_WAIT_EVENT];
    memset(r, 0, SX_WE_SIZE);
    sx_win_put16(r + SX_WE_KIND, ev.kind);
    sx_win_put16(r + SX_WE_LOST, o->lost);
    sx_win_put32(r + SX_WE_WINDOW, ev.window);
    sx_win_put32(r + SX_WE_ELEMENT, ev.element);
    sx_win_put16(r + SX_WE_X, (uint16_t)ev.x);
    sx_win_put16(r + SX_WE_Y, (uint16_t)ev.y);
    sx_win_put16(r + SX_WE_BUTTONS, ev.buttons);
    sx_win_put16(r + SX_WE_KEY, ev.key);
    sx_win_put16(r + SX_WE_CHARACTER, ev.character);
    sx_win_put32(r + SX_WE_VALUE, ev.value);
    sx_win_put32(r + SX_WE_TIME, ev.time);
    o->lost = 0;
    return SX_WIN_OK;
}

static int run_call(SxWinService *w, uint32_t owner, Call *c)
{
    Owner *o = owner_of(w, owner);
    if (o == NULL)
    {
        return SX_WIN_WOKEN; /* never made known, or released: it is being stopped */
    }
    run_timers(w, o);
    switch (sx_win_get16(&c->b[SX_WB_FUNCTION]))
    {
    case SX_WIN_QUERY:
        return query(w, c);
    case SX_WIN_HELLO:
        return hello(c);
    case SX_WIN_OPEN_WINDOW:
        return open_window(w, owner, c);
    case SX_WIN_CLOSE_WINDOW:
        return close_window(w, owner, c);
    case SX_WIN_REFUSE_CLOSE:
        return refuse_close(w, o, owner, c);
    case SX_WIN_SET_TITLE:
        return set_title(w, owner, c);
    case SX_WIN_MOVE_RESIZE:
        return move_resize(w, owner, c);
    case SX_WIN_SHOW_HIDE:
        return show_hide(w, owner, c);
    case SX_WIN_CREATE_ELEMENT:
        return create_element(w, owner, c);
    case SX_WIN_DESTROY_ELEMENT:
        return destroy_element(w, owner, c);
    case SX_WIN_SET_PROPERTY:
        return property(w, owner, c, true);
    case SX_WIN_GET_PROPERTY:
        return property(w, owner, c, false);
    case SX_WIN_GET_TEXT:
        return get_text(w, owner, c);
    case SX_WIN_REPLACE_TEXT:
        return replace_text(w, owner, c);
    case SX_WIN_READ_TEXT:
        return read_text(w, owner, c);
    case SX_WIN_INSERT_ROW:
        return insert_row(w, owner, c);
    case SX_WIN_REMOVE_ROWS:
        return remove_rows(w, owner, c);
    case SX_WIN_EDIT_TEXT:
        return edit_text(w, o, owner, c);
    case SX_WIN_SUBMIT_BATCH:
        return submit_batch(w, owner, c);
    case SX_WIN_SET_PICTURE:
        return set_picture(w, owner, c);
    case SX_WIN_SET_TIMER:
        return set_timer(o, c);
    case SX_WIN_CANCEL_TIMER:
        return cancel_timer(w, o, owner, c);
    case SX_WIN_FLUSH_EVENTS:
        return flush_events(o, c);
    case SX_WIN_SET_TEXT:
        return set_text(w, owner, c);
    case SX_WIN_WAIT_EVENT:
        return wait_event(o, c);
    default:
        return SX_WIN_BAD_FUNCTION;
    }
}

/* ---- the call ---- */

/* Each function's block size and where its text address is (0: no text); the text's length
 * always follows its address. */
typedef struct
{
    uint16_t function;
    uint16_t size;
    uint16_t text;
} Layout;

static const Layout LAYOUTS[] = {
    {SX_WIN_QUERY, SX_WB_QUERY_SIZE, 0},
    {SX_WIN_HELLO, SX_WB_HELLO_SIZE, 0},
    {SX_WIN_OPEN_WINDOW, SX_WB_OPEN_SIZE, SX_WB_OPEN_TITLE},
    {SX_WIN_CLOSE_WINDOW, SX_WB_CLOSE_SIZE, 0},
    {SX_WIN_REFUSE_CLOSE, SX_WB_REFUSE_SIZE, 0},
    {SX_WIN_SET_TITLE, SX_WB_TITLE_SIZE, SX_WB_TITLE_TEXT},
    {SX_WIN_MOVE_RESIZE, SX_WB_MOVE_SIZE, 0},
    {SX_WIN_SHOW_HIDE, SX_WB_SHOW_SIZE, 0},
    {SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE, SX_WB_CREATE_TEXT},
    {SX_WIN_DESTROY_ELEMENT, SX_WB_DESTROY_SIZE, 0},
    {SX_WIN_SET_PROPERTY, SX_WB_PROP_SIZE, 0},
    {SX_WIN_GET_PROPERTY, SX_WB_PROP_SIZE, 0},
    {SX_WIN_GET_TEXT, SX_WB_GETTEXT_SIZE, 0},
    {SX_WIN_REPLACE_TEXT, SX_WB_REPLACE_SIZE, SX_WB_REPLACE_TEXT},
    {SX_WIN_READ_TEXT, SX_WB_READ_SIZE, 0},
    {SX_WIN_INSERT_ROW, SX_WB_ROW_SIZE, SX_WB_ROW_TEXT},
    {SX_WIN_REMOVE_ROWS, SX_WB_REMOVE_SIZE, 0},
    {SX_WIN_EDIT_TEXT, SX_WB_EDIT_SIZE, 0},
    {SX_WIN_SUBMIT_BATCH, SX_WB_BATCH_SIZE, 0},
    {SX_WIN_SET_PICTURE, SX_WB_PICTURE_SIZE, 0},
    {SX_WIN_SET_TIMER, SX_WB_TIMER_SIZE, 0},
    {SX_WIN_CANCEL_TIMER, SX_WB_CANCEL_SIZE, 0},
    {SX_WIN_FLUSH_EVENTS, SX_WB_FLUSH_SIZE, 0},
    {SX_WIN_SET_TEXT, SX_WB_SETTEXT_SIZE, SX_WB_SETTEXT_TEXT},
    {SX_WIN_WAIT_EVENT, SX_WB_WAIT_SIZE, 0},
};

static const Layout *layout_of(uint16_t function)
{
    for (size_t i = 0; i < sizeof LAYOUTS / sizeof LAYOUTS[0]; i++)
    {
        if (LAYOUTS[i].function == function)
        {
            return &LAYOUTS[i];
        }
    }
    return NULL;
}

/* The header, and any bytes after the fields this version knows. */
static int check_header(Call *c, const SxWinMemory *mem, uint32_t block, const Layout *l)
{
    if (sx_win_get16(&c->b[SX_WB_VERSION]) != SX_WIN_VERSION)
    {
        return refuse(c, SX_WB_VERSION, SX_WIN_BAD_VERSION);
    }
    if (l == NULL)
    {
        return SX_WIN_BAD_FUNCTION;
    }
    const uint32_t size = sx_win_get32(&c->b[SX_WB_SIZE]);
    if (size < l->size || size > SX_WIN_BLOCK_MAX)
    {
        return refuse(c, SX_WB_SIZE, SX_WIN_BAD_SIZE);
    }
    if (sx_win_get16(&c->b[SX_WB_FLAGS]) != 0)
    {
        return refuse(c, SX_WB_FLAGS, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (sx_win_get16(&c->b[SX_WB_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (!mem->read(mem->context, block, size, c->b))
    {
        return refuse(c, SX_WB_SIZE, SX_WIN_BAD_ADDRESS);
    }
    for (uint32_t i = l->size; i < size; i++)
    {
        if (c->b[i] != 0)
        {
            return refuse(c, i, SX_WIN_RESERVED_NOT_ZERO);
        }
    }
    /* The answer must have somewhere to go before anything is done. */
    return mem->write(mem->context, block, l->size, c->b) ? SX_WIN_OK : SX_WIN_BAD_ADDRESS;
}

/* Copy the text in. ISO 8859-1 has no characters at 0-37, 177 and 200-237 octal; TAB and the
 * line end may come in REPLACE-TEXT. */
static int copy_text(Call *c, const SxWinMemory *mem, unsigned offset)
{
    const uint32_t address = sx_win_get32(&c->b[offset]);
    const size_t length = sx_win_get16(&c->b[offset + 4]);
    if (length > SX_WIN_TEXT_MAX)
    {
        return refuse(c, SX_WB_QUERY_TEXT, SX_WIN_TOO_MANY);
    }
    if (length == 0)
    {
        return SX_WIN_OK;
    }
    c->text = SDL_malloc(length);
    if (c->text == NULL)
    {
        return SX_WIN_TOO_MANY;
    }
    c->text_len = length;
    if (!mem->read(mem->context, address, length, c->text))
    {
        return refuse(c, offset, SX_WIN_BAD_ADDRESS);
    }
    const bool lines = sx_win_get16(&c->b[SX_WB_FUNCTION]) == SX_WIN_REPLACE_TEXT;
    for (size_t i = 0; i < length; i++)
    {
        const bool allowed = lines && (c->text[i] == 011 || c->text[i] == 012);
        if (((c->text[i] & 0x7Fu) < 0x20u || c->text[i] == 0x7Fu) && !allowed)
        {
            return refuse(c, offset, SX_WIN_BAD_ARGUMENT);
        }
    }
    return SX_WIN_OK;
}

/* Copy SUBMIT-BATCH's batch in and check all of it. */
static int copy_batch(Call *c, const SxWinMemory *mem)
{
    const uint32_t length = sx_win_get32(&c->b[SX_WB_BATCH_LENGTH]);
    if (length > SX_BATCH_MAX)
    {
        return refuse(c, SX_WB_QUERY_BATCH, SX_WIN_TOO_MANY);
    }
    if (length < SX_BATCH_HEADER)
    {
        return refuse(c, SX_WB_BATCH_LENGTH, SX_WIN_BAD_SIZE);
    }
    c->text = SDL_malloc(length);
    if (c->text == NULL)
    {
        return SX_WIN_TOO_MANY;
    }
    c->text_len = length;
    if (!mem->read(mem->context, sx_win_get32(&c->b[SX_WB_BATCH_ADDRESS]), length, c->text))
    {
        return refuse(c, SX_WB_BATCH_ADDRESS, SX_WIN_BAD_ADDRESS);
    }
    return sx_drawing_check(c->text, length, &c->detail);
}

/* Copy SET-PICTURE's pixels in; their length is checked against the element under the lock
 * (set_picture). */
static int copy_picture(Call *c, const SxWinMemory *mem)
{
    const uint32_t length = sx_win_get32(&c->b[SX_WB_PICTURE_LENGTH]);
    if (sx_win_get16(&c->b[SX_WB_PICTURE_FORMAT]) != SX_WIN_PICTURE_RGBA)
    {
        return refuse(c, SX_WB_PICTURE_FORMAT, SX_WIN_BAD_ARGUMENT);
    }
    if (sx_win_get16(&c->b[SX_WB_PICTURE_RESERVED]) != 0)
    {
        return refuse(c, SX_WB_PICTURE_RESERVED, SX_WIN_RESERVED_NOT_ZERO);
    }
    if (length == 0 || length > (uint32_t)SX_WIN_PICTURE_MAX * SX_WIN_PICTURE_MAX * 4u)
    {
        return refuse(c, SX_WB_PICTURE_LENGTH, SX_WIN_BAD_SIZE);
    }
    c->text = SDL_malloc(length);
    if (c->text == NULL)
    {
        return SX_WIN_TOO_MANY;
    }
    c->text_len = length;
    if (!mem->read(mem->context, sx_win_get32(&c->b[SX_WB_PICTURE_ADDRESS]), length, c->text))
    {
        return refuse(c, SX_WB_PICTURE_ADDRESS, SX_WIN_BAD_ADDRESS);
    }
    return SX_WIN_OK;
}

/* Whether a function can change what the desktop shows. The others only read, or touch the
 * program's own timers and events. */
static bool changes_shown(uint16_t function)
{
    switch (function)
    {
    case SX_WIN_QUERY:
    case SX_WIN_HELLO:
    case SX_WIN_GET_PROPERTY:
    case SX_WIN_GET_TEXT:
    case SX_WIN_READ_TEXT:
    case SX_WIN_SET_TIMER:
    case SX_WIN_CANCEL_TIMER:
    case SX_WIN_FLUSH_EVENTS:
    case SX_WIN_WAIT_EVENT:
        return false;
    default:
        return true;
    }
}

/* Wake the desktop loop, once until it has made its round (sx_win_woken). Any thread. */
static void wake_desktop(SxWinService *w)
{
    if (w->wake != NULL && SDL_CompareAndSwapAtomicInt(&w->wake_sent, 0, 1))
    {
        w->wake(w->wake_context);
    }
}

void sx_win_set_wake(SxWinService *w, void (*wake)(void *context), void *context)
{
    if (w != NULL)
    {
        SDL_LockMutex(w->lock);
        w->wake = wake;
        w->wake_context = context;
        SDL_UnlockMutex(w->lock);
        SDL_SetAtomicInt(&w->wake_sent, 0);
    }
}

void sx_win_woken(SxWinService *w)
{
    if (w != NULL)
    {
        SDL_SetAtomicInt(&w->wake_sent, 0);
    }
}

int sx_win_call(SxWinService *w, uint32_t owner, const SxWinMemory *mem, uint32_t block,
                SxWinWait *wait)
{
    if (w == NULL || mem == NULL || wait == NULL)
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    Call c;
    memset(&c, 0, sizeof c);
    if (!mem->read(mem->context, block, SX_WB_HEADER_SIZE, c.b))
    {
        return SX_WIN_BAD_ADDRESS;
    }
    const Layout *l = layout_of(sx_win_get16(&c.b[SX_WB_FUNCTION]));
    int st = check_header(&c, mem, block, l);
    if (st == SX_WIN_OK && l->text != 0)
    {
        st = copy_text(&c, mem, l->text);
    }
    if (st == SX_WIN_OK && l->function == SX_WIN_SUBMIT_BATCH)
    {
        st = copy_batch(&c, mem);
    }
    if (st == SX_WIN_OK && l->function == SX_WIN_SET_PICTURE)
    {
        st = copy_picture(&c, mem);
    }
    if (st == SX_WIN_OK)
    {
        SDL_LockMutex(w->lock);
        st = run_call(w, owner, &c);
        SDL_UnlockMutex(w->lock);
    }
    if (st == SX_WIN_OK && c.out_len > 0 &&
        !mem->write(mem->context, sx_win_get32(&c.b[c.out_at]), c.out_len, c.text))
    {
        st = refuse(&c, c.out_at, SX_WIN_BAD_ADDRESS);
    }
    SDL_free(c.text); /* not taken by an object */
    if (st == SX_WIN_OK && changes_shown(l->function))
    {
        wake_desktop(w);
    }
    if (st == SX_WIN_MUST_WAIT)
    {
        *wait = c.wait;
        return st;
    }
    sx_win_put16(&c.b[SX_WB_STATUS], (uint16_t)st);
    sx_win_put16(&c.b[SX_WB_DETAIL], c.detail);
    const size_t answer = (st == SX_WIN_OK) ? l->size : (size_t)SX_WB_HEADER_SIZE;
    return mem->write(mem->context, block, answer, c.b) ? st : SX_WIN_BAD_ADDRESS;
}

int sx_win_end_wait(const SxWinMemory *mem, uint32_t block, int status)
{
    uint8_t b[SX_WB_HEADER_SIZE];
    if (mem == NULL || !mem->read(mem->context, block, sizeof b, b))
    {
        return SX_WIN_BAD_ADDRESS;
    }
    sx_win_put16(&b[SX_WB_STATUS], (uint16_t)status);
    sx_win_put16(&b[SX_WB_DETAIL], 0);
    return mem->write(mem->context, block, sizeof b, b) ? status : SX_WIN_BAD_ADDRESS;
}

int sx_win_mon175(SxWinService *w, uint32_t owner, const SxWinMemory *mem, uint32_t block)
{
    SxWinWait wait = {0, 0, -1};
    int st = sx_win_call(w, owner, mem, block, &wait);
    const Uint64 end = SDL_GetTicks() + (Uint64)((wait.timeout_ms > 0) ? wait.timeout_ms : 0);
    while (st == SX_WIN_MUST_WAIT)
    {
        const Uint64 now = SDL_GetTicks();
        const int32_t left = (now < end) ? (int32_t)(end - now) : 0;
        const int got = sx_win_wait(w, owner, wait.mask, (wait.timeout_ms < 0) ? -1 : left);
        if (got != SX_WIN_OK)
        {
            return sx_win_end_wait(mem, block, got);
        }
        st = sx_win_call(w, owner, mem, block, &wait);
    }
    return st;
}

int sx_win_add_program(SxWinService *w, uint32_t owner)
{
    if (w == NULL || owner == 0)
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    SDL_LockMutex(w->lock);
    int st = (owner_of(w, owner) != NULL) ? SX_WIN_BAD_ARGUMENT : SX_WIN_TOO_MANY;
    for (size_t i = 0; i < SX_WIN_PROGRAMS && st == SX_WIN_TOO_MANY; i++)
    {
        Owner *o = &w->owners[i];
        if (o->owner == 0)
        {
            memset(o, 0, sizeof *o);
            o->owner = owner;
            o->started = SDL_GetTicks();
            st = SX_WIN_OK;
        }
    }
    SDL_UnlockMutex(w->lock);
    return st;
}

int sx_win_wait(SxWinService *w, uint32_t owner, uint32_t mask, int32_t timeout_ms)
{
    if (w == NULL)
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    SDL_LockMutex(w->lock);
    int st = SX_WIN_MUST_WAIT;
    const Uint64 end = SDL_GetTicks() + (Uint64)((timeout_ms > 0) ? timeout_ms : 0);
    while (st == SX_WIN_MUST_WAIT)
    {
        /* Looked up each time round: the program may have been released while waiting. */
        Owner *o = owner_of(w, owner);
        if (o != NULL)
        {
            run_timers(w, o);
        }
        const Uint64 now = SDL_GetTicks();
        const int32_t timer = (o != NULL) ? next_timer(o) : -1;
        if (o == NULL || o->woken)
        {
            if (o != NULL)
            {
                o->woken = false;
            }
            st = SX_WIN_WOKEN;
        }
        else if (wanted_event(o, mask) >= 0)
        {
            st = SX_WIN_OK;
        }
        else if (timeout_ms < 0 && timer < 0)
        {
            o->waiting = true;
            SDL_WaitCondition(w->changed, w->lock);
        }
        else if (timeout_ms < 0)
        {
            o->waiting = true;
            (void)SDL_WaitConditionTimeout(w->changed, w->lock, timer);
        }
        else if (now >= end)
        {
            st = SX_WIN_NO_EVENT;
        }
        else
        {
            const Sint32 left = (Sint32)(end - now);
            o->waiting = true;
            (void)SDL_WaitConditionTimeout(w->changed, w->lock,
                                           (timer >= 0 && timer < left) ? timer : left);
        }
    }
    Owner *waited = owner_of(w, owner);
    if (waited != NULL)
    {
        waited->waiting = false;
    }
    SDL_UnlockMutex(w->lock);
    return st;
}

bool sx_win_waiting(SxWinService *w, uint32_t owner)
{
    if (w == NULL)
    {
        return false;
    }
    SDL_LockMutex(w->lock);
    const Owner *o = owner_of(w, owner);
    const bool waiting = (o != NULL) && o->waiting;
    SDL_UnlockMutex(w->lock);
    return waiting;
}

void sx_win_wake(SxWinService *w, uint32_t owner)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    Owner *o = owner_of(w, owner);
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
    for (size_t i = 1; i < OBJECTS; i++)
    {
        if (w->obj[i].kind == OBJ_WINDOW && w->obj[i].owner == owner)
        {
            free_window(w, i); /* every element is in one of its program's windows */
        }
    }
    Owner *o = owner_of(w, owner);
    if (o != NULL)
    {
        o->owner = 0;
        SDL_BroadcastCondition(w->changed); /* a wait still running finds the program gone */
    }
    SDL_UnlockMutex(w->lock);
}

/* ---- the desktop's side ---- */

void sx_win_set_screen(SxWinService *w, int width, int height)
{
    if (w == NULL || width < 0 || width > UINT16_MAX || height < 0 || height > UINT16_MAX)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    w->screen_w = width;
    w->screen_h = height;
    SDL_UnlockMutex(w->lock);
}

/* ISO 8859-1 to UTF-8, whole characters only, at most max_chars, always ended with a zero. */
static void to_utf8(char *to, size_t size, const uint8_t *text, size_t length, size_t max_chars)
{
    size_t n = 0;
    for (size_t i = 0; i < length && i < max_chars; i++)
    {
        const size_t need = (text[i] < 0x80u) ? 1u : 2u;
        if (n + need >= size)
        {
            break;
        }
        if (need == 1u)
        {
            to[n++] = (char)text[i];
        }
        else
        {
            to[n++] = (char)(0xC0u | (text[i] >> 6u));
            to[n++] = (char)(0x80u | (text[i] & 0x3Fu));
        }
    }
    to[n] = '\0';
}

bool sx_win_next_new(SxWinService *w, SxWinNew *out)
{
    if (w == NULL || out == NULL)
    {
        return false;
    }
    bool found = false;
    SDL_LockMutex(w->lock);
    for (size_t i = 1; i < OBJECTS && !found; i++)
    {
        Obj *o = &w->obj[i];
        if (o->kind == OBJ_WINDOW && o->wm_id == WM_NEW)
        {
            o->wm_id = WM_PENDING;
            out->owner = o->owner;
            out->handle = handle_of(w, i);
            out->w = o->w;
            out->h = o->h;
            out->flags = o->flags;
            o->changes &= ~CHANGE_TITLE; /* it opens with the newest */
            to_utf8(out->title, sizeof out->title, o->text, o->text_len, o->text_len);
            found = true;
        }
    }
    SDL_UnlockMutex(w->lock);
    return found;
}

void sx_win_set_shown(SxWinService *w, uint32_t window, int wm_id)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    Obj *o = window_any(w, window);
    if (o != NULL)
    {
        o->wm_id = wm_id;
    }
    else
    {
        mark_gone(w, wm_id); /* closed while it was being shown */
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

bool sx_win_next_change(SxWinService *w, SxWinChange *out)
{
    if (w == NULL || out == NULL)
    {
        return false;
    }
    bool found = false;
    SDL_LockMutex(w->lock);
    for (size_t i = 1; i < OBJECTS && !found; i++)
    {
        Obj *o = &w->obj[i];
        if (o->kind == OBJ_WINDOW && o->wm_id >= 0 && o->changes != 0)
        {
            memset(out, 0, sizeof *out);
            out->handle = handle_of(w, i);
            out->wm_id = o->wm_id;
            out->title_changed = (o->changes & CHANGE_TITLE) != 0;
            to_utf8(out->title, sizeof out->title, o->text, o->text_len, o->text_len);
            out->moved = (o->changes & CHANGE_PLACE) != 0;
            out->x = o->place_x;
            out->y = o->place_y;
            out->w = o->w;
            out->h = o->h;
            out->shown_changed = (o->changes & CHANGE_SHOWN) != 0;
            out->shown = !o->hidden;
            o->changes = 0;
            found = true;
        }
    }
    SDL_UnlockMutex(w->lock);
    return found;
}

void sx_win_resized(SxWinService *w, uint32_t window, int width, int height)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    Obj *o = window_any(w, window);
    /* A MOVE-RESIZE the desktop has not carried out yet is newer than what is on screen. */
    if (o != NULL && (o->changes & CHANGE_PLACE) == 0 && (o->w != width || o->h != height))
    {
        Event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = SX_WIN_EV_RESIZE;
        ev.window = window;
        ev.x = width;
        ev.y = height;
        o->w = width;
        o->h = height;
        push_latest(w, o->owner, &ev);
    }
    SDL_UnlockMutex(w->lock);
}

static void push_focus(SxWinService *w, uint32_t window, uint16_t kind)
{
    const Obj *o = window_any(w, window);
    if (o != NULL)
    {
        Event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = kind;
        ev.window = window;
        push_event(w, o->owner, &ev);
    }
}

void sx_win_focus(SxWinService *w, uint32_t window)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    if (w->focus != window)
    {
        Obj *left = window_any(w, w->focus);
        if (left != NULL)
        {
            left->menu = 0;
        }
        push_focus(w, w->focus, SX_WIN_EV_FOCUS_OUT);
        push_focus(w, window, SX_WIN_EV_FOCUS_IN);
        w->focus = window;
    }
    SDL_UnlockMutex(w->lock);
}

/* ---- clipboard and undo: the desktop's thread, the lock not held at the start ---- */

/* The text a handle still names, or NULL (lock held). */
static Obj *edit_of(SxWinService *w, uint32_t handle)
{
    Obj *o = find_any(w, handle);
    return (o != NULL && o->edit != NULL) ? o : NULL;
}

/* An edit's answer (lock held): the text changed, or it was refused. */
static void edit_done(SxWinService *w, const Obj *o, SxWinEdit edit, SxWinReason why,
                      uint32_t character)
{
    if (why == SX_WIN_REASON_NONE)
    {
        push_element(w, o, SX_WIN_EV_TEXT, (uint32_t)o->edit->len);
        return;
    }
    Event ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = SX_WIN_EV_REFUSED;
    ev.window = handle_of(w, o->window);
    ev.element = handle_of(w, (size_t)(o - w->obj));
    ev.x = (int)edit;
    ev.y = (int)why;
    ev.value = character;
    push_event(w, o->owner, &ev);
}

static void do_undo(SxWinService *w, uint32_t handle)
{
    SDL_LockMutex(w->lock);
    Obj *o = edit_of(w, handle);
    if (o != NULL && o->edit->read_only)
    {
        edit_done(w, o, SX_WIN_EDIT_UNDO, SX_WIN_REASON_READ_ONLY, 0);
    }
    else if (o != NULL && sx_text_undo(o->edit, cells_across(o), lines_down(o)))
    {
        edit_done(w, o, SX_WIN_EDIT_UNDO, SX_WIN_REASON_NONE, 0);
    }
    SDL_UnlockMutex(w->lock);
}

/* Cut (lock held): the selection is on the clipboard; it goes if it is still the same. */
static void cut_out(SxWinService *w, Obj *o, uint64_t serial, size_t from, size_t to)
{
    size_t now_from = 0;
    size_t now_to = 0;
    sx_text_selection(o->edit, &now_from, &now_to);
    SxWinReason why = SX_WIN_REASON_NONE;
    if (o->edit->read_only)
    {
        why = SX_WIN_REASON_READ_ONLY;
    }
    else if (o->edit->serial != serial || now_from != from || now_to != to)
    {
        why = SX_WIN_REASON_CHANGED;
    }
    else if (sx_text_put(o->edit, NULL, 0, cells_across(o), lines_down(o)) != 0)
    {
        why = SX_WIN_REASON_MEMORY;
    }
    edit_done(w, o, SX_WIN_EDIT_CUT, why, 0);
}

static void do_copy(SxWinService *w, uint32_t handle, SxWinEdit edit)
{
    SDL_LockMutex(w->lock);
    Obj *o = edit_of(w, handle);
    size_t from = 0;
    size_t to = 0;
    if (o != NULL)
    {
        sx_text_selection(o->edit, &from, &to);
    }
    if (from == to)
    {
        SDL_UnlockMutex(w->lock);
        return; /* nothing selected, or the element went */
    }
    if (edit == SX_WIN_EDIT_CUT && o->edit->read_only)
    {
        edit_done(w, o, edit, SX_WIN_REASON_READ_ONLY, 0);
        SDL_UnlockMutex(w->lock);
        return;
    }
    const uint64_t serial = o->edit->serial;
    char *utf8 = sx_clip_to_utf8(o->edit->b + from, to - from);
    SDL_UnlockMutex(w->lock);
    const bool put = utf8 != NULL && w->clipboard.put != NULL &&
                     w->clipboard.put(w->clipboard.context, utf8);
    SDL_LockMutex(w->lock);
    w->clipboard_text = w->clipboard_text || put;
    o = edit_of(w, handle);
    if (o != NULL && !put)
    {
        edit_done(w, o, edit, (utf8 == NULL) ? SX_WIN_REASON_MEMORY : SX_WIN_REASON_HOST, 0);
    }
    else if (o != NULL && edit == SX_WIN_EDIT_CUT)
    {
        cut_out(w, o, serial, from, to);
    }
    SDL_UnlockMutex(w->lock);
    SDL_free(utf8);
}

/* Put the clipboard's text in (lock held). */
static SxWinReason paste_in(Obj *o, const char *utf8, uint32_t *character)
{
    uint8_t *bytes = NULL;
    size_t n = 0;
    size_t from = 0;
    size_t to = 0;
    sx_text_selection(o->edit, &from, &to);
    if (o->edit->read_only)
    {
        return SX_WIN_REASON_READ_ONLY;
    }
    const size_t room = o->edit->max - (o->edit->len - (to - from));
    SxWinReason why = sx_clip_from_utf8(utf8, o->edit->many, room, &bytes, &n, character);
    if (why == SX_WIN_REASON_NONE &&
        sx_text_put(o->edit, bytes, n, cells_across(o), lines_down(o)) != 0)
    {
        why = SX_WIN_REASON_MEMORY;
    }
    SDL_free(bytes);
    return why;
}

static void do_paste(SxWinService *w, uint32_t handle)
{
    char *utf8 = (w->clipboard.get != NULL) ? w->clipboard.get(w->clipboard.context) : NULL;
    SDL_LockMutex(w->lock);
    Obj *o = edit_of(w, handle);
    if (o != NULL)
    {
        uint32_t character = 0;
        const SxWinReason why = paste_in(o, utf8, &character);
        edit_done(w, o, SX_WIN_EDIT_PASTE, why, character);
    }
    SDL_UnlockMutex(w->lock);
    SDL_free(utf8);
}

static void do_edit(SxWinService *w, uint32_t handle, SxWinEdit edit)
{
    if (edit == SX_WIN_EDIT_UNDO)
    {
        do_undo(w, handle);
    }
    else if (edit == SX_WIN_EDIT_PASTE)
    {
        do_paste(w, handle);
    }
    else
    {
        do_copy(w, handle, edit);
    }
}

/* The edit of a key of the text with the keyboard (lock held), 0 none. */
static SxWinEdit key_edit(SxWinService *w, Obj *win, uint16_t key, uint16_t character,
                          uint16_t modifiers)
{
    const Obj *o = keyboard_of(w, win);
    if (o == NULL || o->edit == NULL || key != 0 || modifiers != SX_WIN_MOD_CTRL)
    {
        return (SxWinEdit)0;
    }
    switch (character)
    {
    case 'Z' - '@':
        return SX_WIN_EDIT_UNDO;
    case 'X' - '@':
        return SX_WIN_EDIT_CUT;
    case 'C' - '@':
        return SX_WIN_EDIT_COPY;
    case 'V' - '@':
        return SX_WIN_EDIT_PASTE;
    default:
        return (SxWinEdit)0;
    }
}

void sx_win_run_edits(SxWinService *w)
{
    if (w == NULL)
    {
        return;
    }
    for (size_t i = 0; i < SX_WIN_PROGRAMS; i++)
    {
        /* As many as fit the queue: a program that goes on queueing does not hold the desktop. */
        for (size_t n = 0; n < SX_WIN_EDITS_EACH; n++)
        {
            SDL_LockMutex(w->lock);
            Owner *o = &w->owners[i];
            const bool any = o->owner != 0 && o->edit_count > 0;
            const uint32_t element = any ? o->edits[0].element : 0;
            const uint16_t edit = any ? o->edits[0].edit : 0;
            if (any)
            {
                o->edit_count--;
                memmove(&o->edits[0], &o->edits[1], o->edit_count * sizeof o->edits[0]);
            }
            SDL_UnlockMutex(w->lock);
            if (!any)
            {
                break;
            }
            do_edit(w, element, (SxWinEdit)edit);
        }
    }
}

void sx_win_set_clipboard(SxWinService *w, const SxWinClipboard *clipboard)
{
    if (w != NULL && clipboard != NULL)
    {
        w->clipboard = *clipboard; /* only the desktop's thread reads it */
    }
}

void sx_win_clipboard_has(SxWinService *w, bool has)
{
    if (w != NULL)
    {
        SDL_LockMutex(w->lock);
        w->clipboard_text = has;
        SDL_UnlockMutex(w->lock);
    }
}

/* TAB: the next (or the one before) of the elements that can have the keyboard, in the order
 * they were made, from the one that has it. false: there is none. */
static bool next_keyboard(SxWinService *w, Obj *win, bool back)
{
    const Obj *now = keyboard_of(w, win);
    const Obj *next = NULL; /* the nearest in the direction */
    const Obj *end = NULL;  /* the first of all; going back, the last */
    for (size_t i = 1; i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind == OBJ_FREE || !takes_keys(o) || &w->obj[o->window] != win ||
            is_hidden(w, o) || is_disabled(w, o))
        {
            continue;
        }
        if (end == NULL || (o->order < end->order) != back)
        {
            end = o;
        }
        if (now != NULL && o != now && (o->order > now->order) != back &&
            (next == NULL || (o->order < next->order) != back))
        {
            next = o;
        }
    }
    next = (next != NULL) ? next : end;
    if (next == NULL)
    {
        return false;
    }
    win->keyboard = handle_of(w, (size_t)(next - w->obj));
    return true;
}

/* A key for the element with the keyboard; false: the program's. */
static bool element_key(SxWinService *w, Obj *win, uint16_t key, uint16_t character,
                        uint16_t modifiers)
{
    Obj *o = keyboard_of(w, win);
    const bool typed = o != NULL && o->edit != NULL && o->edit->many && !o->edit->read_only &&
                       (modifiers & (SX_WIN_MOD_CTRL | SX_WIN_MOD_SHIFT)) == 0;
    if (key == 0 && character == 011 && !typed)
    {
        return next_keyboard(w, win, (modifiers & SX_WIN_MOD_SHIFT) != 0);
    }
    if (o == NULL)
    {
        return false;
    }
    if (o->rows != NULL)
    {
        const int to = (key != 0) ? sx_rows_key(o->rows, key, lines_down(o)) : -2;
        if (to != -2)
        {
            choose_row(w, o, to);
            return true;
        }
        if (key == 0 && character == 015 && (modifiers & SX_WIN_MOD_CTRL) == 0)
        {
            if (o->rows->chosen >= 0)
            {
                push_element(w, o, SX_WIN_EV_ROW, (uint32_t)o->rows->chosen);
            }
            return true;
        }
        return false;
    }
    const SxTextKey got =
        sx_text_key(o->edit, key, character, modifiers, cells_across(o), lines_down(o));
    if (got == SX_TEXT_CHANGED || got == SX_TEXT_ENTER)
    {
        push_element(w, o, (got == SX_TEXT_CHANGED) ? SX_WIN_EV_TEXT : SX_WIN_EV_ENTER,
                     (uint32_t)o->edit->len);
    }
    return got != SX_TEXT_NOT_TAKEN;
}

void sx_win_key(SxWinService *w, uint32_t window, uint16_t key, uint16_t character,
                uint16_t modifiers)
{
    if (w == NULL)
    {
        return;
    }
    sx_win_run_edits(w); /* queued before the key */
    SDL_LockMutex(w->lock);
    Obj *o = window_any(w, window);
    const bool menu = (o != NULL && menu_of(w, o) != NULL);
    const SxWinEdit edit =
        (o != NULL && !menu) ? key_edit(w, o, key, character, modifiers) : (SxWinEdit)0;
    if (edit != 0)
    {
        const uint32_t handle = o->keyboard;
        SDL_UnlockMutex(w->lock);
        do_edit(w, handle, edit);
        return;
    }
    if (menu && key == 0 && character == 033)
    {
        o->menu = 0;
    }
    if (o != NULL && !menu && !element_key(w, o, key, character, modifiers))
    {
        Event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = SX_WIN_EV_KEY;
        ev.window = window;
        ev.key = key;
        ev.character = character;
        ev.buttons = modifiers;
        push_event(w, o->owner, &ev);
    }
    SDL_UnlockMutex(w->lock);
}

static SxRect cut(SxRect a, SxRect b)
{
    const int right = SDL_min(a.x + a.w, b.x + b.w);
    const int bottom = SDL_min(a.y + a.h, b.y + b.h);
    SxRect r = {SDL_max(a.x, b.x), SDL_max(a.y, b.y), 0, 0};
    r.w = SDL_max(right - r.x, 0);
    r.h = SDL_max(bottom - r.y, 0);
    return r;
}

/* Where an element is in its window's content (*place), and the part of it that shows: cut by
 * every container around it and by the window (*shown). Lock held. */
static void place_of(const SxWinService *w, const Obj *o, SxRect *place, SxRect *shown)
{
    SxRect r = {o->x, o->y, o->w, o->h};
    SxRect s = r;
    const Obj *p = &w->obj[o->parent];
    for (;;)
    {
        const SxRect inside = {0, 0, p->w, p->h};
        s = cut(s, inside);
        if (p->kind == OBJ_WINDOW)
        {
            break;
        }
        r.x += p->x;
        r.y += p->y;
        s.x += p->x;
        s.y += p->y;
        p = &w->obj[p->parent];
    }
    *place = r;
    *shown = s;
}

/* The slot of the top shown element at x, y of a window's content (lock held), 0 when none;
 * *place gets where it is. buttons: only buttons that work. */
static size_t element_at(const SxWinService *w, uint32_t window, int x, int y, bool buttons,
                         SxRect *place)
{
    size_t top = 0;
    for (size_t i = 1; i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind == OBJ_FREE || o->kind == OBJ_WINDOW || is_menu_part(o) ||
            o->window != (window & SLOT_MASK) ||
            (top != 0 && o->order < w->obj[top].order) ||
            (buttons && (o->kind != OBJ_BUTTON || is_disabled(w, o))) || is_hidden(w, o))
        {
            continue;
        }
        SxRect all;
        SxRect shown;
        place_of(w, o, &all, &shown);
        if (x >= shown.x && x < shown.x + shown.w && y >= shown.y && y < shown.y + shown.h)
        {
            top = i;
            *place = all;
        }
    }
    return top;
}

/* ---- menus (lock held) ---- */

/* The shown parts of a menu bar or menu, in the order they were made. */
static size_t parts_of(const SxWinService *w, const Obj *parent, const Obj *list[])
{
    const size_t slot = (size_t)(parent - w->obj);
    size_t n = 0;
    for (size_t i = 1; i < OBJECTS && n < SX_WIN_ELEMENTS_EACH; i++)
    {
        const Obj *o = &w->obj[i];
        if ((o->kind == OBJ_MENU || o->kind == OBJ_MENU_ITEM) && o->parent == slot && !o->hidden)
        {
            size_t k = n++;
            while (k > 0 && list[k - 1]->order > o->order)
            {
                list[k] = list[k - 1];
                k--;
            }
            list[k] = o;
        }
    }
    return n;
}

/* A window's shown menu bar, or NULL. */
static const Obj *bar_of(const SxWinService *w, const Obj *win)
{
    for (size_t i = 1; i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind == OBJ_MENU_BAR && &w->obj[o->window] == win && !o->hidden)
        {
            return o;
        }
    }
    return NULL;
}

/* A menu's title in the window's content; w 0 when it is not shown. */
static SxRect title_rect(const SxWinService *w, const Obj *menu)
{
    const Obj *list[SX_WIN_ELEMENTS_EACH];
    const Obj *bar = &w->obj[menu->parent];
    const size_t n = parts_of(w, bar, list);
    SxRect r = {0, 0, 0, bar->h};
    for (size_t i = 0; i < n; i++)
    {
        r.w = natural_width(list[i]);
        if (list[i] == menu)
        {
            return r;
        }
        r.x += r.w;
    }
    r.w = 0;
    return r;
}

/* The box of an open menu: below its title, moved left when it would pass the window's edge. */
static SxRect popup_rect(const SxWinService *w, const Obj *win, const Obj *menu)
{
    const Obj *list[SX_WIN_ELEMENTS_EACH];
    const size_t n = parts_of(w, menu, list);
    const SxRect title = title_rect(w, menu);
    SxRect r = {title.x, title.h, 0, (int)n * sx_ui_row_h(sx_ui_default_theme())};
    for (size_t i = 0; i < n; i++)
    {
        r.w = SDL_max(r.w, natural_width(list[i]));
    }
    r.x = SDL_max(0, SDL_min(r.x, win->w - r.w));
    return r;
}

static bool inside(SxRect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

/* The press is a menu's: on the bar, or anywhere while a menu is open. */
static bool menu_takes(SxWinService *w, Obj *win, int y)
{
    const Obj *bar = bar_of(w, win);
    return menu_of(w, win) != NULL || (bar != NULL && y >= 0 && y < bar->h);
}

/* A left press that a menu takes. */
static void menu_press(SxWinService *w, Obj *win, int x, int y)
{
    const Obj *list[SX_WIN_ELEMENTS_EACH];
    const Obj *open = menu_of(w, win);
    const Obj *bar = bar_of(w, win);
    const size_t titles = (bar != NULL && y < bar->h) ? parts_of(w, bar, list) : 0;
    for (size_t i = 0; i < titles; i++)
    {
        if (inside(title_rect(w, list[i]), x, y))
        {
            const bool opens = (list[i] != open && !is_disabled(w, list[i]));
            win->menu = opens ? handle_of(w, (size_t)(list[i] - w->obj)) : 0;
            return;
        }
    }
    if (open != NULL && inside(popup_rect(w, win, open), x, y))
    {
        const SxRect box = popup_rect(w, win, open);
        const int row_h = sx_ui_row_h(sx_ui_default_theme());
        (void)parts_of(w, open, list);
        const Obj *item = list[(y - box.y) / row_h];
        if (is_disabled(w, item))
        {
            return;
        }
        Event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = SX_WIN_EV_CLICK;
        ev.window = handle_of(w, (size_t)(win - w->obj));
        ev.element = handle_of(w, (size_t)(item - w->obj));
        ev.x = x - box.x;
        ev.y = (y - box.y) % row_h;
        push_event(w, win->owner, &ev);
    }
    win->menu = 0;
}

/* The character cell of a text at x, y of the window's content. */
static void point_text(const SxWinService *w, Obj *o, int x, int y, bool extend)
{
    const SxTheme *t = sx_ui_default_theme();
    const int cw = sx_ui_char_w(t);
    SxRect place;
    SxRect shown;
    place_of(w, o, &place, &shown);
    const int px = x - place.x - t->pad + (cw / 2);
    const int py = y - place.y;
    const int row_h = sx_ui_row_h(t);
    sx_text_point(o->edit, (px < 0) ? -1 : (px / cw), (py < 0) ? -1 : (py / row_h), extend,
                  cells_across(o), lines_down(o));
}

/* A left press on a text or list. */
static void element_press(SxWinService *w, Obj *win, Obj *o, int x, int y, int clicks,
                          uint16_t modifiers)
{
    SxRect place;
    SxRect shown;
    place_of(w, o, &place, &shown);
    const uint32_t handle = handle_of(w, (size_t)(o - w->obj));
    win->keyboard = handle;
    if (o->edit != NULL)
    {
        w->drag = handle;
        point_text(w, o, x, y, (modifiers & SX_WIN_MOD_SHIFT) != 0);
        return;
    }
    const size_t row =
        o->rows->top + (size_t)((y - place.y) / sx_ui_row_h(sx_ui_default_theme()));
    if (row < o->rows->count)
    {
        choose_row(w, o, (int)row);
        if (clicks == 2)
        {
            push_element(w, o, SX_WIN_EV_ROW, (uint32_t)row);
        }
    }
}

/* The mouse's part in selecting text: dragging with the left button goes on, letting go ends
 * it. */
static void drag_text(SxWinService *w, uint32_t window, SxWinEventKind kind, int x, int y,
                      uint16_t buttons)
{
    Obj *o = find_any(w, w->drag);
    if (o == NULL || kind == SX_WIN_EV_MOUSE_UP)
    {
        w->drag = 0;
    }
    else if (kind == SX_WIN_EV_MOUSE_MOVE && (buttons & SX_WIN_BUTTON_LEFT) != 0 &&
             o->window == (window & SLOT_MASK))
    {
        point_text(w, o, x, y, true);
    }
}

void sx_win_mouse(SxWinService *w, uint32_t window, SxWinEventKind kind, int x, int y,
                  uint16_t buttons)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    Obj *win = window_any(w, window);
    if (win != NULL && kind == SX_WIN_EV_MOUSE_DOWN)
    {
        w->mouse_taken = menu_takes(w, win, y);
    }
    if (win != NULL && !w->mouse_taken)
    {
        SxRect place = {0, 0, 0, 0};
        drag_text(w, window, kind, x, y, buttons);
        const size_t top = element_at(w, window, x, y, false, &place);
        Event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = (uint16_t)kind;
        ev.window = window;
        ev.element = (top != 0) ? handle_of(w, top) : 0;
        ev.x = x - place.x;
        ev.y = y - place.y;
        ev.buttons = buttons;
        if (kind == SX_WIN_EV_MOUSE_MOVE)
        {
            push_latest(w, win->owner, &ev);
        }
        else
        {
            push_event(w, win->owner, &ev);
        }
    }
    if (kind == SX_WIN_EV_MOUSE_UP)
    {
        w->mouse_taken = false;
    }
    SDL_UnlockMutex(w->lock);
}

void sx_win_click(SxWinService *w, uint32_t window, int x, int y, int clicks,
                  uint16_t modifiers)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    Obj *win = window_any(w, window);
    SxRect place = {0, 0, 0, 0};
    if (win != NULL && menu_takes(w, win, y))
    {
        menu_press(w, win, x, y);
        SDL_UnlockMutex(w->lock);
        return;
    }
    const size_t any = (win != NULL) ? element_at(w, window, x, y, false, &place) : 0;
    if (any != 0 && takes_keys(&w->obj[any]))
    {
        if (!is_disabled(w, &w->obj[any]))
        {
            element_press(w, win, &w->obj[any], x, y, clicks, modifiers);
        }
        SDL_UnlockMutex(w->lock);
        return;
    }
    const size_t top = (win != NULL) ? element_at(w, window, x, y, true, &place) : 0;
    if (top != 0)
    {
        Event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = SX_WIN_EV_CLICK;
        ev.window = window;
        ev.element = handle_of(w, top);
        ev.x = x - place.x;
        ev.y = y - place.y;
        push_event(w, win->owner, &ev);
    }
    SDL_UnlockMutex(w->lock);
}

void sx_win_wheel(SxWinService *w, uint32_t window, int x, int y, int steps)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    Obj *win = window_any(w, window);
    SxRect place = {0, 0, 0, 0};
    const size_t top =
        (win != NULL && menu_of(w, win) == NULL) ? element_at(w, window, x, y, false, &place) : 0;
    const int lines = -3 * SDL_clamp(steps, -1000, 1000);
    Obj *o = &w->obj[top];
    if (top != 0 && o->edit != NULL)
    {
        sx_text_scroll(o->edit, lines, lines_down(o));
    }
    else if (top != 0 && o->rows != NULL)
    {
        sx_rows_scroll(o->rows, lines, lines_down(o));
    }
    SDL_UnlockMutex(w->lock);
}

uint32_t sx_win_owner(SxWinService *w, uint32_t window)
{
    if (w == NULL)
    {
        return 0;
    }
    SDL_LockMutex(w->lock);
    const Obj *win = window_any(w, window);
    const uint32_t owner = (win != NULL) ? win->owner : 0;
    SDL_UnlockMutex(w->lock);
    return owner;
}

void sx_win_close_box(SxWinService *w, uint32_t window)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    const Obj *win = window_any(w, window);
    if (win != NULL)
    {
        Event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = SX_WIN_EV_CLOSE;
        ev.window = window;
        push_event(w, win->owner, &ev);
    }
    SDL_UnlockMutex(w->lock);
}

bool sx_win_take_refused(SxWinService *w, uint32_t owner)
{
    if (w == NULL)
    {
        return false;
    }
    SDL_LockMutex(w->lock);
    Owner *o = owner_of(w, owner);
    const bool refused = (o != NULL) && o->refused;
    if (o != NULL)
    {
        o->refused = false;
    }
    SDL_UnlockMutex(w->lock);
    return refused;
}

static SxColour colour_of(uint32_t v)
{
    const SxTheme *t = sx_ui_default_theme();
    if ((v & 0xFF000000u) == SX_WIN_COLOUR_RGB)
    {
        const SxColour c = {(uint8_t)(v >> 16u), (uint8_t)(v >> 8u), (uint8_t)v};
        return c;
    }
    switch (v & 0x00FFFFFFu)
    {
    case SX_WIN_ROLE_BACKGROUND:
        return t->background;
    case SX_WIN_ROLE_PANEL:
        return t->panel;
    case SX_WIN_ROLE_HEADING:
        return t->heading;
    case SX_WIN_ROLE_HEADING_TEXT:
        return t->heading_text;
    case SX_WIN_ROLE_DIM_TEXT:
        return t->dim_text;
    case SX_WIN_ROLE_SELECTED:
        return t->selected;
    case SX_WIN_ROLE_SELECTED_TEXT:
        return t->selected_text;
    case SX_WIN_ROLE_LINE:
        return t->line;
    default: /* SX_WIN_ROLE_TEXT; sx_win_colour_ok let no other value in */
        return t->text;
    }
}

static uint32_t pixel_of(uint32_t colour)
{
    const SxColour c = colour_of(colour);
    return 0xFF000000u | ((uint32_t)c.r << 16u) | ((uint32_t)c.g << 8u) | c.b;
}

/* Fill the part of a rectangle that shows. */
static void fill_cut(SDL_Renderer *r, SxRect shown, SxRect rc, SxColour c)
{
    const SxRect body = cut(shown, rc);
    if (body.w > 0 && body.h > 0)
    {
        sx_ui_fill(r, body, c);
    }
}

/* Characters in cells from x, y: those whose whole cell shows. */
static void draw_cells(SDL_Renderer *r, SxRect shown, int x, int y, SxColour c,
                       const uint8_t *text, size_t n)
{
    const SxTheme *t = sx_ui_default_theme();
    const int cw = sx_ui_char_w(t);
    if (y < shown.y || y + (8 * t->scale) > shown.y + shown.h)
    {
        return;
    }
    while (n > 0 && x < shown.x)
    {
        text++;
        n--;
        x += cw;
    }
    const int room = (shown.x + shown.w - x) / cw;
    char line[256]; /* what sx_ui_text takes */
    if (room > 0)
    {
        to_utf8(line, sizeof line, text, n, (size_t)room);
        sx_ui_text(r, t, x, y, c, line, 0);
    }
}

/* One line of a text: the selection's cells, the characters, the cursor. */
static void draw_line(SDL_Renderer *r, const Obj *o, SxRect place, SxRect shown, size_t line,
                      size_t at, SxColour colour, bool cursor)
{
    const SxTheme *t = sx_ui_default_theme();
    const SxText *e = o->edit;
    const int cw = sx_ui_char_w(t);
    const int y = place.y + ((int)line * sx_ui_row_h(t));
    const size_t cols = SDL_min(cells_across(o), (size_t)125);
    const size_t from = SDL_min(e->start, e->caret);
    const size_t to = SDL_max(e->start, e->caret);
    const size_t end = sx_text_line_end(e, at);
    uint8_t cells[125];
    size_t col = 0;
    size_t shown_cells = 0;
    for (size_t p = at; p <= end && col <= e->left + cols; p++)
    {
        const bool tab = (p < end && e->b[p] == 011);
        const size_t next = tab ? (((col / SX_TEXT_TAB) + 1) * SX_TEXT_TAB) : (col + 1);
        if (p == e->caret && cursor && col >= e->left)
        {
            const SxRect bar = {place.x + t->pad + ((int)(col - e->left) * cw), y, t->scale,
                                sx_ui_row_h(t)};
            fill_cut(r, shown, bar, colour);
        }
        for (size_t k = col; k < next && p < end; k++)
        {
            if (k >= e->left && k < e->left + cols)
            {
                const SxRect cell = {place.x + t->pad + ((int)(k - e->left) * cw), y, cw,
                                     sx_ui_row_h(t)};
                if (p >= from && p < to)
                {
                    fill_cut(r, shown, cell, t->selected);
                }
                cells[k - e->left] = tab ? (uint8_t)' ' : e->b[p];
                shown_cells = k - e->left + 1;
            }
        }
        col = next;
    }
    draw_cells(r, shown, place.x + t->pad, y + (t->pad / 2), colour, cells, shown_cells);
}

static void draw_edit(SDL_Renderer *r, const Obj *o, SxRect place, SxRect shown, SxColour colour,
                      bool cursor)
{
    size_t at = 0;
    for (size_t line = 0; line < lines_down(o); line++)
    {
        if (!sx_text_line(o->edit, o->edit->top + line, &at))
        {
            return;
        }
        draw_line(r, o, place, shown, line, at, colour, cursor);
    }
}

static void draw_rows(SDL_Renderer *r, const Obj *o, SxRect place, SxRect shown, SxColour colour)
{
    const SxTheme *t = sx_ui_default_theme();
    for (size_t i = 0; i < lines_down(o) && o->rows->top + i < o->rows->count; i++)
    {
        const SxRow *row = &o->rows->rows[o->rows->top + i];
        const SxRect rc = {place.x, place.y + ((int)i * sx_ui_row_h(t)), place.w,
                           sx_ui_row_h(t)};
        const bool chosen = (o->rows->top + i == (size_t)o->rows->chosen && o->rows->chosen >= 0);
        if (chosen)
        {
            fill_cut(r, shown, rc, t->selected);
        }
        draw_cells(r, shown, rc.x + t->pad, rc.y + (t->pad / 2),
                   chosen ? t->selected_text : colour, row->text, row->len);
    }
}

/* A line around an element. */
static void draw_frame(SDL_Renderer *r, SxRect place, SxRect shown, SxColour c)
{
    const SxRect sides[] = {{place.x, place.y, place.w, 1},
                            {place.x, place.y + place.h - 1, place.w, 1},
                            {place.x, place.y, 1, place.h},
                            {place.x + place.w - 1, place.y, 1, place.h}};
    for (size_t i = 0; i < sizeof sides / sizeof sides[0]; i++)
    {
        fill_cut(r, shown, sides[i], c);
    }
}

/* A picture's pixels (SET-PICTURE), cut by the part that shows: each row as runs of one colour.
 * A pixel with A 0 is not drawn, so what lies below shows; any other A draws the pixel's colour
 * whole (no blending). Nothing before SET-PICTURE. */
static void draw_pixels(SDL_Renderer *r, const Obj *o, SxRect place, SxRect shown)
{
    if (o->pixels == NULL)
    {
        return;
    }
    for (int y = 0; y < o->h; y++)
    {
        const uint8_t *row = &o->pixels[(size_t)y * (size_t)o->w * 4u];
        int x = 0;
        while (x < o->w)
        {
            const uint8_t *p = &row[(size_t)x * 4u];
            int end = x + 1;
            while (end < o->w && memcmp(&row[(size_t)end * 4u], p, 4) == 0)
            {
                end++;
            }
            if (p[3] != 0)
            {
                const SxRect run = {place.x + x, place.y + y, end - x, 1};
                fill_cut(r, shown, run, (SxColour){p[0], p[1], p[2]});
            }
            x = end;
        }
    }
}

/* One element. Text shows as many whole characters as fit the part that shows. */
static void draw_element(SDL_Renderer *r, SxWinService *w, const Obj *o, SxRect content)
{
    const SxTheme *t = sx_ui_default_theme();
    SxRect place;
    SxRect shown;
    place_of(w, o, &place, &shown);
    place.x += content.x;
    place.y += content.y;
    shown.x += content.x;
    shown.y += content.y;
    if (o->background != 0)
    {
        fill_cut(r, shown, shown, colour_of(o->background));
    }
    if (o->kind == OBJ_DRAWING)
    {
        const SDL_Point at = {place.x, place.y};
        const SDL_Rect part = {shown.x, shown.y, shown.w, shown.h};
        sx_picture_draw(w->pictures, handle_of(w, (size_t)(o - w->obj)), r, at, part);
        return;
    }
    if (o->kind == OBJ_PICTURE)
    {
        draw_pixels(r, o, place, shown);
        return;
    }
    const SxColour colour = is_disabled(w, o) ? t->dim_text : colour_of(o->text_colour);
    if (!takes_keys(o))
    {
        if (wraps(o))
        {
            /* A label taller than one row breaks its text at spaces over its rows. */
            size_t starts[LABEL_LINES_MAX];
            size_t lens[LABEL_LINES_MAX];
            const size_t lines = SDL_min(lines_down(o), (size_t)LABEL_LINES_MAX);
            const size_t n = sx_ui_wrap(o->text, o->text_len, label_cols(o), starts, lens, lines);
            for (size_t i = 0; i < n && i < lines; i++)
            {
                draw_cells(r, shown, place.x, place.y + ((int)i * sx_ui_row_h(t)) + (t->pad / 2),
                           colour, o->text + starts[i], lens[i]);
            }
            return;
        }
        const int left = (o->kind == OBJ_BUTTON) ? t->pad : 0;
        draw_cells(r, shown, place.x + left, place.y + (t->pad / 2), colour, o->text,
                   o->text_len);
        return;
    }
    Obj *win = &w->obj[o->window];
    const bool keys = (keyboard_of(w, win) == o && w->focus == handle_of(w, o->window));
    if (o->edit != NULL)
    {
        draw_edit(r, o, place, shown, colour, keys);
    }
    else
    {
        draw_rows(r, o, place, shown, colour);
    }
    draw_frame(r, place, shown, keys ? t->selected : t->line);
}

/* A menu title or item in its rectangle. */
static void draw_part(SDL_Renderer *r, const SxWinService *w, const Obj *o, SxRect rc,
                      SxRect content, bool open)
{
    const SxTheme *t = sx_ui_default_theme();
    const SxRect at = {content.x + rc.x, content.y + rc.y, rc.w, rc.h};
    const SxColour back = (o->background != 0) ? colour_of(o->background) : t->panel;
    fill_cut(r, content, at, open ? t->selected : back);
    draw_cells(r, content, at.x + t->pad, at.y + (t->pad / 2),
               is_disabled(w, o) ? t->dim_text : colour_of(o->text_colour), o->text, o->text_len);
}

/* The menu bar and the open menu, over everything else. */
static void draw_menus(SDL_Renderer *r, SxWinService *w, Obj *win, SxRect content)
{
    const Obj *list[SX_WIN_ELEMENTS_EACH];
    const Obj *bar = bar_of(w, win);
    if (bar == NULL)
    {
        return;
    }
    const Obj *open = menu_of(w, win);
    const SxRect all = {content.x, content.y, content.w, bar->h};
    if (bar->background != 0)
    {
        fill_cut(r, content, all, colour_of(bar->background));
    }
    const size_t titles = parts_of(w, bar, list);
    for (size_t i = 0; i < titles; i++)
    {
        draw_part(r, w, list[i], title_rect(w, list[i]), content, list[i] == open);
    }
    if (open == NULL)
    {
        return;
    }
    const SxRect box = popup_rect(w, win, open);
    const size_t items = parts_of(w, open, list);
    const int row_h = sx_ui_row_h(sx_ui_default_theme());
    for (size_t i = 0; i < items; i++)
    {
        const SxRect rc = {box.x, box.y + ((int)i * row_h), box.w, row_h};
        draw_part(r, w, list[i], rc, content, false);
    }
    const SxRect frame = {content.x + box.x, content.y + box.y, box.w, box.h};
    draw_frame(r, frame, content, sx_ui_default_theme()->line);
}

/* Copy out what the picture of a drawing area has not got yet (lock held). */
static bool picture_new(SxWinService *w, size_t slot, SxPictureNew *n)
{
    const Obj *o = &w->obj[slot];
    memset(n, 0, sizeof *n);
    n->handle = handle_of(w, slot);
    n->w = o->w;
    n->h = o->h;
    n->text_colour = o->text_colour;
    n->serial = o->drawing->serial;
    n->base = o->drawing->base;
    n->from = sx_picture_from(w->pictures, n);
    n->length = o->drawing->len - n->from;
    if (n->length == 0)
    {
        return true;
    }
    n->bytes = SDL_malloc(n->length);
    if (n->bytes != NULL)
    {
        memcpy(n->bytes, o->drawing->b + n->from, n->length);
    }
    return n->bytes != NULL;
}

/* Bring the pictures of a window's drawing areas up to date; they are played without the lock. */
static void update_pictures(SxWinService *w, uint32_t window)
{
    uint32_t areas[SX_WIN_DRAWINGS_EACH];
    size_t count = 0;
    SDL_LockMutex(w->lock);
    const bool there = window_any(w, window) != NULL;
    for (size_t i = 1; there && i < OBJECTS && count < SX_WIN_DRAWINGS_EACH; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind == OBJ_DRAWING && o->window == (window & SLOT_MASK) && !is_hidden(w, o))
        {
            areas[count++] = handle_of(w, i);
        }
    }
    SDL_UnlockMutex(w->lock);
    for (size_t i = 0; i < count; i++)
    {
        SxPictureNew n;
        SDL_LockMutex(w->lock);
        const bool ready = find_any(w, areas[i]) != NULL &&
                           picture_new(w, areas[i] & SLOT_MASK, &n);
        SDL_UnlockMutex(w->lock);
        if (ready)
        {
            (void)sx_picture_update(w->pictures, &n); /* out of memory: tried at the next frame */
            SDL_free(n.bytes);
        }
    }
}

static bool still_there(void *context, uint32_t handle)
{
    SxWinService *w = context;
    SDL_LockMutex(w->lock);
    const bool there = find_any(w, handle) != NULL;
    SDL_UnlockMutex(w->lock);
    return there;
}

void sx_win_sweep_pictures(SxWinService *w)
{
    if (w != NULL)
    {
        sx_pictures_sweep(w->pictures, still_there, w);
    }
}

bool sx_win_picture_upload(SxWinService *w, uint32_t area, SDL_Rect *out)
{
    return w != NULL && out != NULL && sx_picture_last_upload(w->pictures, area, out);
}

void sx_win_forget_renderer(SxWinService *w)
{
    if (w != NULL)
    {
        sx_pictures_forget_renderer(w->pictures);
    }
}

void sx_win_draw(SDL_Renderer *r, SxWinService *w, uint32_t window, SxRect content)
{
    if (r == NULL || w == NULL)
    {
        return;
    }
    sx_ui_fill(r, content, sx_ui_default_theme()->background);
    update_pictures(w, window);
    SDL_LockMutex(w->lock);
    /* The window's elements in the order they were made, so a later one lies on top. */
    const Obj *list[SX_WIN_ELEMENTS_EACH];
    size_t n = 0;
    for (size_t i = 1; i < OBJECTS && window_any(w, window) != NULL; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind != OBJ_FREE && o->kind != OBJ_WINDOW && !is_menu_part(o) &&
            o->window == (window & SLOT_MASK) && n < SX_WIN_ELEMENTS_EACH && !is_hidden(w, o))
        {
            size_t k = n++;
            while (k > 0 && list[k - 1]->order > o->order)
            {
                list[k] = list[k - 1];
                k--;
            }
            list[k] = o;
        }
    }
    for (size_t i = 0; i < n; i++)
    {
        draw_element(r, w, list[i], content);
    }
    if (window_any(w, window) != NULL)
    {
        draw_menus(r, w, window_any(w, window), content);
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
    for (size_t i = 1; i < OBJECTS; i++)
    {
        n += (w->obj[i].kind != OBJ_FREE) ? 1u : 0u;
    }
    SDL_UnlockMutex(w->lock);
    return n;
}

/* One cut text into out: its first characters, "; " before all but the first. */
static void note_cut(char *out, size_t n, size_t found, const uint8_t *text, size_t len)
{
    if (out == NULL || n == 0)
    {
        return;
    }
    const size_t used = strlen(out);
    (void)snprintf(out + used, n - used, "%s%.*s", (found > 0) ? "; " : "",
                   (int)SDL_min(len, (size_t)24), (text != NULL) ? (const char *)text : "");
}

size_t sx_win_cut_texts(SxWinService *w, uint32_t window, char *out, size_t n)
{
    size_t found = 0;
    if (out != NULL && n > 0)
    {
        out[0] = '\0';
    }
    if (w == NULL)
    {
        return 0;
    }
    const SxTheme *t = sx_ui_default_theme();
    const int cw = sx_ui_char_w(t);
    SDL_LockMutex(w->lock);
    const Obj *win = find_any(w, window);
    for (size_t i = 1; win != NULL && win->kind == OBJ_WINDOW && i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        const bool texted = (o->kind == OBJ_LABEL || o->kind == OBJ_BUTTON);
        if ((!texted && o->kind != OBJ_LIST) || o->window != (window & SLOT_MASK) ||
            is_hidden(w, o))
        {
            continue;
        }
        SxRect place;
        SxRect shown;
        place_of(w, o, &place, &shown);
        const bool past_edge = (shown.w < place.w || shown.h < place.h);
        if (texted && o->text_len > 0)
        {
            bool cut_here = past_edge;
            if (wraps(o))
            {
                cut_here = cut_here ||
                           sx_ui_wrap(o->text, o->text_len, label_cols(o), NULL, NULL, 0) >
                               lines_down(o);
            }
            else
            {
                const int left = (o->kind == OBJ_BUTTON) ? t->pad : 0;
                cut_here = cut_here || (left + ((int)o->text_len * cw) > o->w);
            }
            if (cut_here)
            {
                note_cut(out, n, found++, o->text, o->text_len);
            }
        }
        for (size_t r = 0; o->kind == OBJ_LIST && r < o->rows->count; r++)
        {
            const SxRow *row = &o->rows->rows[r];
            if (past_edge || row->len > cells_across(o))
            {
                note_cut(out, n, found++, row->text, row->len);
            }
        }
    }
    SDL_UnlockMutex(w->lock);
    return found;
}

/* ---- a window's elements as text (the MCP tool window_read) ---- */

/* Append to out at *at: printf-style; stops quietly when out is full. The format attribute lets
 * the compiler check every call's arguments (clang's -Wformat-nonliteral asks for it). */
static void read_put(char *out, size_t n, size_t *at, SDL_PRINTF_FORMAT_STRING const char *fmt, ...)
    SDL_PRINTF_VARARG_FUNC(4);
static void read_put(char *out, size_t n, size_t *at, const char *fmt, ...)
{
    if (*at + 1u >= n)
    {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    const int k = vsnprintf(out + *at, n - *at, fmt, ap);
    va_end(ap);
    *at = (k < 0) ? *at : SDL_min(n - 1u, *at + (size_t)k);
}

/* Append ISO 8859-1 bytes as UTF-8, a control character as a dot, so the text is valid JSON
 * text when the MCP server sends it. */
static void read_latin1(char *out, size_t n, size_t *at, const uint8_t *text, size_t len)
{
    for (size_t i = 0; text != NULL && i < len && *at + 3u < n; i++)
    {
        const uint8_t c = text[i];
        if (c >= 0x80u)
        {
            out[(*at)++] = (char)(0xC0u | (c >> 6));
            out[(*at)++] = (char)(0x80u | (c & 0x3Fu));
        }
        else
        {
            out[(*at)++] = (c < 0x20u || c == 0x7Fu) ? '.' : (char)c;
        }
    }
    out[*at] = '\0';
}

static const char *read_kind_name(ObjKind k)
{
    switch (k)
    {
    case OBJ_LABEL:
        return "label";
    case OBJ_BUTTON:
        return "button";
    case OBJ_CONTAINER:
        return "container";
    case OBJ_MENU_BAR:
        return "menubar";
    case OBJ_MENU:
        return "menu";
    case OBJ_MENU_ITEM:
        return "item";
    case OBJ_TEXT_AREA:
        return "textarea";
    case OBJ_TEXT_FIELD:
        return "field";
    case OBJ_LIST:
        return "list";
    case OBJ_DRAWING:
        return "drawing";
    case OBJ_PICTURE:
        return "picture";
    default:
        return "?";
    }
}

size_t sx_win_read(SxWinService *w, uint32_t window, char *out, size_t n)
{
    size_t at = 0;
    if (out == NULL || n == 0)
    {
        return 0;
    }
    out[0] = '\0';
    if (w == NULL)
    {
        return 0;
    }
    SDL_LockMutex(w->lock);
    const Obj *win = find_any(w, window);
    if (win == NULL || win->kind != OBJ_WINDOW)
    {
        SDL_UnlockMutex(w->lock);
        return 0;
    }
    read_put(out, n, &at, "window %dx%d\n", win->w, win->h);
    for (size_t i = 1; i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind == OBJ_FREE || o->kind == OBJ_WINDOW || o->window != (window & SLOT_MASK) ||
            o->kind == OBJ_CONTAINER || is_hidden(w, o))
        {
            continue;
        }
        if (is_menu_part(o))
        {
            /* Menus are drawn by the bar: the bar along the top of the content, a menu at its
             * title in the bar, an item at its row in its menu's box as it shows when that menu
             * is open (popup_rect, what menu_press hits). The open menu is marked "open". */
            SxRect place = {0, 0, win->w, o->h};
            const Obj *open = menu_of(w, (Obj *)win);
            if (o->kind == OBJ_MENU)
            {
                place = title_rect(w, o);
            }
            else if (o->kind == OBJ_MENU_ITEM)
            {
                const Obj *menu = &w->obj[o->parent];
                const Obj *list[SX_WIN_ELEMENTS_EACH];
                const size_t parts = parts_of(w, menu, list);
                const SxRect box = popup_rect(w, win, menu);
                const int row_h = sx_ui_row_h(sx_ui_default_theme());
                size_t row = 0;
                while (row < parts && list[row] != o)
                {
                    row++;
                }
                place = (SxRect){box.x, box.y + ((int)row * row_h), box.w, row_h};
            }
            read_put(out, n, &at, "%s %d,%d,%d,%d%s%s \"", read_kind_name(o->kind), place.x,
                     place.y, place.w, place.h, is_disabled(w, o) ? " disabled" : "",
                     (open == o) ? " open" : "");
        }
        else
        {
            SxRect place;
            SxRect shown;
            place_of(w, o, &place, &shown);
            read_put(out, n, &at, "%s %d,%d,%d,%d%s%s", read_kind_name(o->kind), place.x,
                     place.y, place.w, place.h, is_disabled(w, o) ? " disabled" : "",
                     ((win->keyboard & SLOT_MASK) == i) ? " keyboard" : "");
            if (o->kind == OBJ_LIST && o->rows != NULL)
            {
                /* Which rows a click reaches: the first row shown and a row's height (rows
                 * start at the list's top). */
                read_put(out, n, &at, " top %zu row_h %d", o->rows->top,
                         sx_ui_row_h(sx_ui_default_theme()));
            }
            read_put(out, n, &at, " \"");
        }
        read_latin1(out, n, &at, o->text, o->text_len);
        read_put(out, n, &at, "\"\n");
        if (o->kind == OBJ_LIST && o->rows != NULL)
        {
            for (size_t r = 0; r < o->rows->count; r++)
            {
                read_put(out, n, &at, "  %s", ((int)r == o->rows->chosen) ? "> " : "  ");
                read_latin1(out, n, &at, o->rows->rows[r].text, o->rows->rows[r].len);
                read_put(out, n, &at, "\n");
            }
        }
        if ((o->kind == OBJ_TEXT_AREA || o->kind == OBJ_TEXT_FIELD) && o->edit != NULL)
        {
            /* The text line by line; the caret as its byte offset. */
            read_put(out, n, &at, "  caret %zu\n", o->edit->caret);
            size_t from = 0;
            while (from <= o->edit->len)
            {
                size_t end = from;
                while (end < o->edit->len && o->edit->b[end] != '\n')
                {
                    end++;
                }
                read_put(out, n, &at, "  | ");
                read_latin1(out, n, &at, o->edit->b + from, end - from);
                read_put(out, n, &at, "\n");
                from = end + 1u;
            }
        }
    }
    SDL_UnlockMutex(w->lock);
    return at;
}
