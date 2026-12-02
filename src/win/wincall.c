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

#define FLAGS_KNOWN (SX_WIN_FLAG_NO_CLOSE | SX_WIN_FLAG_MINIMISE)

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
    uint32_t time;
} Event;

typedef struct
{
    uint32_t owner; /* 0: slot free */
    Uint64 started; /* SDL ticks */
    Event queue[SX_WIN_QUEUE];
    size_t count; /* queue[0] is the oldest */
    uint16_t lost;
    bool woken;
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
};

/* One call while it runs: the block's bytes, its text copied in, and the detail to answer. */
typedef struct
{
    uint8_t b[SX_WIN_BLOCK_MAX];
    uint8_t *text; /* owned by the call until an object takes it */
    size_t text_len;
    uint16_t detail;
    SxWinWait wait;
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
    sx_win_put32(&c->b[SX_WB_QUERY_FEATURES], SX_WIN_FEATURE_WINDOWS | SX_WIN_FEATURE_ELEMENTS);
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
    case SX_WIN_CREATE_ELEMENT:
        return create_element(w, owner, c);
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
    {SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE, SX_WB_CREATE_TEXT},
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
    SxWinWait wait = {0, 0};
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
        const Uint64 now = SDL_GetTicks();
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
        else if (timeout_ms < 0)
        {
            SDL_WaitCondition(w->changed, w->lock);
        }
        else if (now >= end)
        {
            st = SX_WIN_NO_EVENT;
        }
        else
        {
            (void)SDL_WaitConditionTimeout(w->changed, w->lock, (Sint32)(end - now));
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

void sx_win_click(SxWinService *w, uint32_t window, int x, int y)
{
    if (w == NULL)
    {
        return;
    }
    SDL_LockMutex(w->lock);
    const Obj *win = window_any(w, window);
    const Obj *top = NULL;
    Event ev;
    memset(&ev, 0, sizeof ev);
    for (size_t i = 1; i < OBJECTS && win != NULL; i++)
    {
        const Obj *o = &w->obj[i];
        if (o->kind != OBJ_BUTTON || o->window != (window & SLOT_MASK) ||
            (top != NULL && o->order < top->order))
        {
            continue;
        }
        SxRect place;
        SxRect shown;
        place_of(w, o, &place, &shown);
        if (x >= shown.x && x < shown.x + shown.w && y >= shown.y && y < shown.y + shown.h)
        {
            top = o;
            ev.kind = SX_WIN_EV_CLICK;
            ev.window = window;
            ev.element = handle_of(w, i);
            ev.x = x - place.x;
            ev.y = y - place.y;
        }
    }
    if (top != NULL)
    {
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

/* One label or button. Text shows as many whole characters as fit the part that shows. */
static void draw_element(SDL_Renderer *r, const SxWinService *w, const Obj *o, SxRect content)
{
    const SxTheme *t = sx_ui_default_theme();
    SxRect place;
    SxRect shown;
    place_of(w, o, &place, &shown);
    const bool button = (o->kind == OBJ_BUTTON);
    const int left = button ? t->pad : 0;
    const int top = t->pad / 2;
    const int text_h = 8 * t->scale;
    if (button)
    {
        const SxRect body = {content.x + shown.x, content.y + shown.y, shown.w, shown.h};
        sx_ui_fill(r, body, t->heading);
    }
    const int room = shown.x + shown.w - (place.x + left);
    if (room < sx_ui_char_w(t) || place.y + top + text_h > shown.y + shown.h)
    {
        return;
    }
    char line[256]; /* what sx_ui_text takes */
    to_utf8(line, sizeof line, o->text, o->text_len, (size_t)(room / sx_ui_char_w(t)));
    sx_ui_text(r, t, content.x + place.x + left, content.y + place.y + top,
               button ? t->heading_text : t->text, line, 0);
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
        if ((o->kind == OBJ_LABEL || o->kind == OBJ_BUTTON) &&
            o->window == (window & SLOT_MASK) && n < SX_WIN_ELEMENTS_EACH)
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
