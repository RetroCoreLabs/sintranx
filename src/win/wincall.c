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

#include <string.h>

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
    (SX_WIN_FLAG_RESIZABLE | SX_WIN_FLAG_NO_CLOSE | SX_WIN_FLAG_MAXIMISE | SX_WIN_FLAG_MINIMISE)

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
    OBJ_CONTAINER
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
    Timer timers[SX_WIN_TIMERS_EACH];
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
};

/* One call while it runs: the block's bytes, its text copied in, and the detail to answer. */
typedef struct
{
    uint8_t b[SX_WIN_BLOCK_MAX];
    uint8_t *text; /* owned by the call until an object takes it */
    size_t text_len;
    uint16_t detail;
    SxWinWait wait;
    size_t out_len; /* GET-TEXT: bytes of text to write out */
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
    for (size_t i = 1; i < OBJECTS; i++)
    {
        SDL_free(w->obj[i].text);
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

/* An event of which only the latest waits: an older one of the same kind, window and value
 * is taken out first. */
static void push_latest(SxWinService *w, uint32_t owner, const Event *ev)
{
    Owner *o = owner_of(w, owner);
    for (size_t i = 0; o != NULL && i < o->count; i++)
    {
        const Event *q = &o->queue[i];
        if (q->kind == ev->kind && q->window == ev->window && q->value == ev->value)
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

static int natural_width(const Obj *o)
{
    const SxTheme *t = sx_ui_default_theme();
    return ((int)o->text_len * sx_ui_char_w(t)) + (2 * t->pad);
}

static int query(const SxWinService *w, Call *c)
{
    sx_win_put16(&c->b[SX_WB_QUERY_VERSION], SX_WIN_VERSION);
    sx_win_put16(&c->b[SX_WB_QUERY_LOWEST], SX_WIN_VERSION);
    sx_win_put32(&c->b[SX_WB_QUERY_FEATURES], SX_WIN_FEATURE_WINDOWS | SX_WIN_FEATURE_ELEMENTS | SX_WIN_FEATURE_TIMERS);
    sx_win_put16(&c->b[SX_WB_QUERY_WINDOWS], SX_WIN_WINDOWS_EACH);
    sx_win_put16(&c->b[SX_WB_QUERY_ELEMENTS], SX_WIN_ELEMENTS_EACH);
    sx_win_put16(&c->b[SX_WB_QUERY_EVENTS], SX_WIN_QUEUE);
    sx_win_put16(&c->b[SX_WB_QUERY_TEXT], SX_WIN_TEXT_MAX);
    sx_win_put32(&c->b[SX_WB_QUERY_BATCH], 0); /* no drawing batches */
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
    if ((flags & (SX_WIN_FLAG_MAXIMISE | SX_WIN_FLAG_RESIZABLE)) == SX_WIN_FLAG_MAXIMISE)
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

/* CREATE-ELEMENT's own fields, against its parent. */
static int check_element(Call *c, ObjKind kind, const Obj *parent)
{
    const uint8_t *b = c->b;
    const int x = sx_win_get16s(&b[SX_WB_CREATE_X]);
    const int y = sx_win_get16s(&b[SX_WB_CREATE_Y]);
    const int width = sx_win_get16s(&b[SX_WB_CREATE_W]);
    const int height = sx_win_get16s(&b[SX_WB_CREATE_H]);
    const int least = (kind == OBJ_CONTAINER) ? 1 : 0; /* a container has no natural size */
    if (x < 0 || x >= parent->w)
    {
        return refuse(c, SX_WB_CREATE_X, SX_WIN_BAD_ARGUMENT);
    }
    if (y < 0 || y >= parent->h)
    {
        return refuse(c, SX_WB_CREATE_Y, SX_WIN_BAD_ARGUMENT);
    }
    if (kind == OBJ_CONTAINER && c->text_len != 0)
    {
        return refuse(c, SX_WB_CREATE_TEXT_LEN, SX_WIN_BAD_ARGUMENT);
    }
    if (width < least || width > SX_WIN_MAX_SIZE)
    {
        return refuse(c, SX_WB_CREATE_W, SX_WIN_BAD_ARGUMENT);
    }
    if (height < least || height > SX_WIN_MAX_SIZE)
    {
        return refuse(c, SX_WB_CREATE_H, SX_WIN_BAD_ARGUMENT);
    }
    return SX_WIN_OK;
}

static int create_element(SxWinService *w, uint32_t owner, Call *c)
{
    static const ObjKind KINDS[] = {OBJ_FREE, OBJ_LABEL, OBJ_BUTTON, OBJ_CONTAINER};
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
    if (kind < SX_WIN_LABEL || kind > SX_WIN_CONTAINER)
    {
        return refuse(c, SX_WB_CREATE_KIND, SX_WIN_BAD_ARGUMENT);
    }
    const Obj *parent = find(w, owner, parent_handle);
    if (parent == NULL)
    {
        return refuse(c, SX_WB_CREATE_PARENT, SX_WIN_NO_SUCH_HANDLE);
    }
    if (parent->kind != OBJ_WINDOW && parent->kind != OBJ_CONTAINER)
    {
        return refuse(c, SX_WB_CREATE_PARENT, SX_WIN_WRONG_KIND);
    }
    const int st = check_element(c, KINDS[kind], parent);
    if (st != SX_WIN_OK)
    {
        return st;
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
    take_text(o, c);
    o->text_colour = SX_WIN_COLOUR_ROLE |
                     ((o->kind == OBJ_BUTTON) ? SX_WIN_ROLE_HEADING_TEXT : SX_WIN_ROLE_TEXT);
    o->background = (o->kind == OBJ_BUTTON) ? (SX_WIN_COLOUR_ROLE | SX_WIN_ROLE_HEADING) : 0;
    if (o->w == 0)
    {
        o->natural_w = true;
        o->w = natural_width(o);
    }
    if (o->h == 0)
    {
        o->h = sx_ui_row_h(sx_ui_default_theme());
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
    if (o->kind != OBJ_LABEL && o->kind != OBJ_BUTTON)
    {
        return refuse(c, SX_WB_SETTEXT_HANDLE, SX_WIN_WRONG_KIND);
    }
    take_text(o, c);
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

/* A colour this sintranx can show: a theme role or an exact colour. A GKS index is refused,
 * as there is no GKS colour table. */
static bool colour_ok(uint32_t v)
{
    const uint32_t kind = v & 0xFF000000u;
    const uint32_t role = v & 0x00FFFFFFu;
    return kind == SX_WIN_COLOUR_RGB ||
           (kind == SX_WIN_COLOUR_ROLE && role >= SX_WIN_ROLE_BACKGROUND &&
            role <= SX_WIN_ROLE_LINE);
}

/* Check and put one property; false: the value is out of range for this element. */
static bool put_property(const SxWinService *w, Obj *o, uint16_t number, uint32_t v)
{
    const Obj *parent = &w->obj[o->parent];
    const bool sizes_itself = (o->kind != OBJ_CONTAINER); /* has a natural size */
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
        if (v > SX_WIN_MAX_SIZE || (v == 0 && !sizes_itself))
        {
            return false;
        }
        o->natural_w = (v == 0);
        o->w = (v == 0) ? natural_width(o) : (int)v;
        return true;
    case SX_WIN_PROP_H:
        if (v > SX_WIN_MAX_SIZE || (v == 0 && !sizes_itself))
        {
            return false;
        }
        o->h = (v == 0) ? sx_ui_row_h(sx_ui_default_theme()) : (int)v;
        return true;
    case SX_WIN_PROP_TEXT_COLOUR:
        o->text_colour = colour_ok(v) ? v : o->text_colour;
        return colour_ok(v);
    case SX_WIN_PROP_BACKGROUND:
        o->background = (v == 0 || colour_ok(v)) ? v : o->background;
        return v == 0 || colour_ok(v);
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
    if (number < SX_WIN_PROP_VISIBLE || number > SX_WIN_PROP_BACKGROUND)
    {
        return refuse(c, SX_WB_PROP_NUMBER, SX_WIN_BAD_ARGUMENT);
    }
    if (!put)
    {
        sx_win_put32(&c->b[SX_WB_PROP_VALUE], property_of(o, number));
        return SX_WIN_OK;
    }
    if ((number == SX_WIN_PROP_VISIBLE || number == SX_WIN_PROP_ENABLED) && value > 1)
    {
        return refuse(c, SX_WB_PROP_VALUE, SX_WIN_BAD_ARGUMENT);
    }
    return put_property(w, o, number, value) ? SX_WIN_OK
                                             : refuse(c, SX_WB_PROP_VALUE, SX_WIN_BAD_ARGUMENT);
}

/* The text is copied into the call here and written to the program's memory after the lock. */
static int get_text(SxWinService *w, uint32_t owner, Call *c)
{
    const size_t room = sx_win_get16(&c->b[SX_WB_GETTEXT_ROOM]);
    int st = SX_WIN_OK;
    const Obj *o = named(w, owner, c, SX_WB_GETTEXT_HANDLE, false, &st);
    if (o == NULL)
    {
        return st;
    }
    if (o->kind != OBJ_LABEL && o->kind != OBJ_BUTTON)
    {
        return refuse(c, SX_WB_GETTEXT_HANDLE, SX_WIN_WRONG_KIND);
    }
    sx_win_put16(&c->b[SX_WB_GETTEXT_LEN], (uint16_t)o->text_len);
    if (room == 0 || o->text_len == 0)
    {
        return SX_WIN_OK;
    }
    if (room < o->text_len)
    {
        return refuse(c, SX_WB_GETTEXT_ROOM, SX_WIN_BAD_ARGUMENT); /* never cut */
    }
    c->text = SDL_malloc(o->text_len);
    if (c->text == NULL)
    {
        return SX_WIN_TOO_MANY;
    }
    memcpy(c->text, o->text, o->text_len);
    c->out_len = o->text_len;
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
    {SX_WIN_SET_TITLE, SX_WB_TITLE_SIZE, SX_WB_TITLE_TEXT},
    {SX_WIN_MOVE_RESIZE, SX_WB_MOVE_SIZE, 0},
    {SX_WIN_SHOW_HIDE, SX_WB_SHOW_SIZE, 0},
    {SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE, SX_WB_CREATE_TEXT},
    {SX_WIN_DESTROY_ELEMENT, SX_WB_DESTROY_SIZE, 0},
    {SX_WIN_SET_PROPERTY, SX_WB_PROP_SIZE, 0},
    {SX_WIN_GET_PROPERTY, SX_WB_PROP_SIZE, 0},
    {SX_WIN_GET_TEXT, SX_WB_GETTEXT_SIZE, 0},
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

/* Copy the text in. ISO 8859-1 has no characters at 0-37, 177 and 200-237 octal. */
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
    for (size_t i = 0; i < length; i++)
    {
        if ((c->text[i] & 0x7Fu) < 0x20u || c->text[i] == 0x7Fu)
        {
            return refuse(c, offset, SX_WIN_BAD_ARGUMENT);
        }
    }
    return SX_WIN_OK;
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
    if (st == SX_WIN_OK)
    {
        SDL_LockMutex(w->lock);
        st = run_call(w, owner, &c);
        SDL_UnlockMutex(w->lock);
    }
    if (st == SX_WIN_OK && c.out_len > 0 &&
        !mem->write(mem->context, sx_win_get32(&c.b[SX_WB_GETTEXT_TO]), c.out_len, c.text))
    {
        st = refuse(&c, SX_WB_GETTEXT_TO, SX_WIN_BAD_ADDRESS);
    }
    SDL_free(c.text); /* not taken by an object */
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
            SDL_WaitCondition(w->changed, w->lock);
        }
        else if (timeout_ms < 0)
        {
            (void)SDL_WaitConditionTimeout(w->changed, w->lock, timer);
        }
        else if (now >= end)
        {
            st = SX_WIN_NO_EVENT;
        }
        else
        {
            const Sint32 left = (Sint32)(end - now);
            (void)SDL_WaitConditionTimeout(w->changed, w->lock,
                                           (timer >= 0 && timer < left) ? timer : left);
        }
    }
    SDL_UnlockMutex(w->lock);
    return st;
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
        push_focus(w, w->focus, SX_WIN_EV_FOCUS_OUT);
        push_focus(w, window, SX_WIN_EV_FOCUS_IN);
        w->focus = window;
    }
    SDL_UnlockMutex(w->lock);
}

void sx_win_key(SxWinService *w, uint32_t window, uint16_t key, uint16_t character,
                uint16_t modifiers)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    const Obj *o = window_any(w, window);
    if (o != NULL)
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

/* The slot of the top shown element at x, y of a window's content (lock held), 0 when none;
 * *place gets where it is. buttons: only buttons that work. */
static size_t element_at(const SxWinService *w, uint32_t window, int x, int y, bool buttons,
                         SxRect *place)
{
    size_t top = 0;
    for (size_t i = 1; i < OBJECTS; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind == OBJ_FREE || o->kind == OBJ_WINDOW || o->window != (window & SLOT_MASK) ||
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

void sx_win_mouse(SxWinService *w, uint32_t window, SxWinEventKind kind, int x, int y,
                  uint16_t buttons)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    const Obj *win = window_any(w, window);
    if (win != NULL)
    {
        SxRect place = {0, 0, 0, 0};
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
    SDL_UnlockMutex(w->lock);
}

void sx_win_click(SxWinService *w, uint32_t window, int x, int y)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    const Obj *win = window_any(w, window);
    SxRect place = {0, 0, 0, 0};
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
    default: /* SX_WIN_ROLE_TEXT; colour_ok let no other value in */
        return t->text;
    }
}

/* One element. Text shows as many whole characters as fit the part that shows. */
static void draw_element(SDL_Renderer *r, const SxWinService *w, const Obj *o, SxRect content)
{
    const SxTheme *t = sx_ui_default_theme();
    SxRect place;
    SxRect shown;
    place_of(w, o, &place, &shown);
    const int left = (o->kind == OBJ_BUTTON) ? t->pad : 0;
    const int top = t->pad / 2;
    const int text_h = 8 * t->scale;
    if (o->background != 0)
    {
        const SxRect body = {content.x + shown.x, content.y + shown.y, shown.w, shown.h};
        sx_ui_fill(r, body, colour_of(o->background));
    }
    const int room = shown.x + shown.w - (place.x + left);
    if (room < sx_ui_char_w(t) || place.y + top + text_h > shown.y + shown.h)
    {
        return;
    }
    char line[256]; /* what sx_ui_text takes */
    to_utf8(line, sizeof line, o->text, o->text_len, (size_t)(room / sx_ui_char_w(t)));
    sx_ui_text(r, t, content.x + place.x + left, content.y + place.y + top,
               is_disabled(w, o) ? t->dim_text : colour_of(o->text_colour), line, 0);
}

void sx_win_draw(SDL_Renderer *r, SxWinService *w, uint32_t window, SxRect content)
{
    if (r == NULL || w == NULL)
    {
        return;
    }
    sx_ui_fill(r, content, sx_ui_default_theme()->background);
    SDL_LockMutex(w->lock);
    /* The window's elements in the order they were made, so a later one lies on top. */
    const Obj *list[SX_WIN_ELEMENTS_EACH];
    size_t n = 0;
    for (size_t i = 1; i < OBJECTS && window_any(w, window) != NULL; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind != OBJ_FREE && o->kind != OBJ_WINDOW &&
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
