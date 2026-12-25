/*
 * console.c - one console window's terminal screen and typed-ahead keys (see console.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The screen is an RtTerm of the RetroTermWeb C library. The library has no lock
 * (rt_screen.h): every call on the RtTerm is made here with the console's lock held, and its
 * send callback (an answer of the terminal) runs inside rt_term_feed, so it puts the answer
 * into the key ring without taking the lock again.
 */
#include "console.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

#include "retroterm/rt_term.h"
#include "retroterm/rt_screen.h"

struct SxConsole
{
    SDL_Mutex *lock;
    SDL_Condition *key_ready;
    SDL_Condition *grid_changed; /* broadcast on every change of the grid, and at close */

    RtTerm *term; /* the screen; used only with lock held */
    bool answers; /* sx_console_create_as: the terminal's answers go into the keys */
    uint64_t key_waits;   /* sx_console_wait_keys calls that had to block (sx_console_key_waits) */
    int readers_waiting;  /* sx_console_wait_keys calls blocked now (sx_console_reader_waiting) */
    uint64_t wakes;       /* sx_console_wake calls: a waiting reader returns 0 */
    bool changed;         /* for the window's drawing: cleared by sx_console_snapshot */
    uint64_t generation;  /* for readers outside the window: counts every grid change */

    uint16_t keys[SX_CONSOLE_KEYS]; /* ring: keys[head] is the oldest key not read */
    size_t head;
    size_t count;
    bool closed;
    bool bytes_only; /* sx_console_set_bytes_only */
    uint16_t (*key_turn)(void *ctx, uint16_t key); /* sx_console_set_key_turn, or NULL */
    void *key_turn_ctx;
    RtLanguage language; /* sx_console_set_language; 0 is RT_LANG_NORWEGIAN */
    RtKeymap keymap;     /* sx_console_set_keymap; every slot RT_KEYMAP_DEFAULT at the start */
    RtSelection marked;  /* sx_console_select_*: the text marked with the mouse */
    bool dragging;       /* between sx_console_select_start and sx_console_select_clear */
    void (*output)(void *ctx, const char *text, size_t len); /* sx_console_set_output */
    void *output_ctx;
    char *log;          /* sx_console_output_since: the last SX_CONSOLE_OUTPUT_KEEP bytes written */
    uint64_t log_total; /* every byte written; log[i % KEEP] holds byte number i */
    uint8_t *paste;     /* sx_console_paste: the bytes that did not fit in the key ring yet */
    size_t paste_len;   /* bytes in paste */
    size_t paste_pos;   /* paste[paste_pos] is the next one to go into the ring */
    RtCell (*history)[RT_MAX_COLS]; /* SX_CONSOLE_HISTORY rolled-off lines, a ring */
    int history_next;   /* history[history_next] is where the next rolled-off line goes */
    int history_count;  /* lines kept, at most SX_CONSOLE_HISTORY */
    int view;           /* sx_console_scroll_view: lines back from the live screen */
    bool view_shown;    /* the last sx_console_copy gave a page of the past */
    uint32_t view_stamp; /* row versions of copied pages of the past, counted down */
};

/* RtCallbacks.line_off: a line rolled off the top of the screen; keep it for scrolling back.
 * Runs inside rt_term_feed, with the console's lock held. */
static void term_line_off(void *ctx, const RtCell *cells, int cols)
{
    SxConsole *c = ctx;
    RtCell *slot = c->history[c->history_next];
    memset(slot, 0, sizeof(RtCell) * RT_MAX_COLS);
    memcpy(slot, cells, sizeof(RtCell) * (size_t)((cols < RT_MAX_COLS) ? cols : RT_MAX_COLS));
    c->history_next = (c->history_next + 1) % SX_CONSOLE_HISTORY;
    if (c->history_count < SX_CONSOLE_HISTORY)
    {
        c->history_count++;
    }
    if (c->view > 0 && c->view < c->history_count)
    {
        c->view++; /* the same lines stay in view */
    }
}

/* Move waiting pasted bytes into the key ring while it has room (sx_console_paste). Called with
 * the lock held, after a key was taken and after a paste. */
/* A typed key as it is kept (sx_console_set_key_turn). Called with the lock held. */
static uint16_t typed_key(const SxConsole *c, uint16_t key)
{
    return (c->key_turn != NULL && key <= 0xFFu) ? c->key_turn(c->key_turn_ctx, key) : key;
}

static void paste_refill(SxConsole *c)
{
    bool moved = false;
    while (c->paste_pos < c->paste_len && c->count < SX_CONSOLE_KEYS && !c->closed)
    {
        c->keys[(c->head + c->count) % SX_CONSOLE_KEYS] = typed_key(c, c->paste[c->paste_pos]);
        c->count++;
        c->paste_pos++;
        moved = true;
    }
    if (c->paste_pos >= c->paste_len && c->paste != NULL)
    {
        free(c->paste);
        c->paste = NULL;
        c->paste_len = 0;
        c->paste_pos = 0;
    }
    if (moved)
    {
        SDL_BroadcastCondition(c->key_ready);
    }
}

/* Put bytes into the key ring, all or none. Called with the lock held. */
static int ring_put_bytes(SxConsole *c, const uint8_t *bytes, size_t len)
{
    if (c->closed || (SX_CONSOLE_KEYS - c->count) < len)
    {
        return -1;
    }
    for (size_t i = 0; i < len; i++)
    {
        c->keys[(c->head + c->count) % SX_CONSOLE_KEYS] = typed_key(c, bytes[i]);
        c->count++;
    }
    if (len > 0)
    {
        SDL_BroadcastCondition(c->key_ready); /* a reader and a waiter may both wait */
    }
    return 0;
}

/* RtCallbacks.send: an answer of the terminal, as it goes on the line to the host. Runs inside
 * rt_term_feed, with the console's lock held. An answer that does not fit is lost whole. */
static void term_send(void *ctx, const uint8_t *data, size_t length)
{
    (void)ring_put_bytes(ctx, data, length);
}

/* A terminal of a model for the console, with the console's callbacks. */
static RtTerm *make_term(SxConsole *c, RtModel model)
{
    RtCallbacks callbacks;
    memset(&callbacks, 0, sizeof callbacks);
    callbacks.ctx = c;
    callbacks.send = c->answers ? term_send : NULL; /* NULL: the terminal is silent */
    callbacks.line_off = term_line_off;
    return rt_term_create(model, NULL, &callbacks);
}

SxConsole *sx_console_create_as(RtModel model, bool answers)
{
    SxConsole *c = calloc(1, sizeof *c);
    if (c == NULL)
    {
        return NULL;
    }
    rt_keymap_defaults(&c->keymap);
    c->lock = SDL_CreateMutex();
    c->key_ready = SDL_CreateCondition();
    c->grid_changed = SDL_CreateCondition();
    c->answers = answers;
    c->term = make_term(c, model);
    c->log = malloc(SX_CONSOLE_OUTPUT_KEEP);
    c->history = calloc(SX_CONSOLE_HISTORY, sizeof *c->history);
    c->view_stamp = UINT32_MAX;
    if (c->lock == NULL || c->key_ready == NULL || c->grid_changed == NULL || c->term == NULL ||
        c->log == NULL || c->history == NULL)
    {
        sx_console_destroy(c);
        return NULL;
    }
    c->changed = true;
    return c;
}

SxConsole *sx_console_create(void)
{
    return sx_console_create_as(RT_MODEL_TDV2200, true);
}

RtModel sx_console_model(SxConsole *c)
{
    return (c == NULL) ? RT_MODEL_TDV2200 : rt_term_model(c->term);
}

int sx_console_set_model(SxConsole *c, RtModel model)
{
    if (c == NULL)
    {
        return -1;
    }
    SDL_LockMutex(c->lock);
    int rc = 0;
    if (rt_term_model(c->term) != model)
    {
        RtTerm *fresh = make_term(c, model);
        if (fresh == NULL)
        {
            rc = -1;
        }
        else
        {
            rt_term_destroy(c->term);
            c->term = fresh;
            c->view = 0;
            c->view_shown = true; /* sx_console_copy then copies every row of the new one */
            c->view_stamp = UINT32_MAX;
            c->marked.on = false;
            c->changed = true;
            c->generation++;
            SDL_BroadcastCondition(c->grid_changed);
        }
    }
    SDL_UnlockMutex(c->lock);
    return rc;
}

int sx_console_rows(SxConsole *c)
{
    return (c == NULL) ? 0 : rt_term_rows(c->term);
}

void sx_console_destroy(SxConsole *c)
{
    if (c == NULL)
    {
        return;
    }
    rt_term_destroy(c->term);
    free(c->log);
    free(c->history);
    free(c->paste);
    if (c->key_ready != NULL)
    {
        SDL_DestroyCondition(c->key_ready);
    }
    if (c->grid_changed != NULL)
    {
        SDL_DestroyCondition(c->grid_changed);
    }
    if (c->lock != NULL)
    {
        SDL_DestroyMutex(c->lock);
    }
    free(c);
}

size_t sx_console_output_since(SxConsole *c, uint64_t from, char *out, size_t cap,
                               uint64_t *total)
{
    if (c == NULL || out == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    const uint64_t oldest =
        (c->log_total > SX_CONSOLE_OUTPUT_KEEP) ? (c->log_total - SX_CONSOLE_OUTPUT_KEEP) : 0;
    if (from < oldest)
    {
        from = oldest;
    }
    size_t n = 0;
    while (from < c->log_total && n < cap)
    {
        out[n] = c->log[from % SX_CONSOLE_OUTPUT_KEEP];
        n++;
        from++;
    }
    if (total != NULL)
    {
        *total = c->log_total;
    }
    SDL_UnlockMutex(c->lock);
    return n;
}

size_t sx_text_lines(const char *in, char *out, size_t outn)
{
    size_t n = 0;
    if (out == NULL || outn == 0)
    {
        return 0;
    }
    for (size_t i = 0; in != NULL && in[i] != '\0'; i++)
    {
        const bool add_cr = in[i] == '\n' && (i == 0 || in[i - 1] != '\r');
        const size_t need = add_cr ? 2u : 1u;
        if (n + need >= outn)
        {
            break;
        }
        if (add_cr)
        {
            out[n++] = '\r';
        }
        out[n++] = in[i];
    }
    out[n] = '\0';
    return n;
}

int sx_console_write(SxConsole *c, const char *text, size_t len)
{
    if (c == NULL || (text == NULL && len > 0))
    {
        return -1;
    }
    SDL_LockMutex(c->lock);
    if (c->output != NULL && len > 0)
    {
        c->output(c->output_ctx, text, len);
    }
    for (size_t i = 0; i < len; i++)
    {
        c->log[c->log_total % SX_CONSOLE_OUTPUT_KEEP] = text[i];
        c->log_total++;
    }
    uint8_t chunk[256];
    size_t done = 0;
    while (done < len)
    {
        size_t n = len - done;
        if (n > sizeof chunk)
        {
            n = sizeof chunk;
        }
        for (size_t i = 0; i < n; i++)
        {
            chunk[i] = (uint8_t)((uint8_t)text[done + i] & 0x7Fu); /* drop the parity bit */
        }
        rt_term_feed(c->term, chunk, n);
        done += n;
    }
    c->changed = true;
    c->generation++;
    SDL_BroadcastCondition(c->grid_changed);
    SDL_UnlockMutex(c->lock);
    return 0;
}

void sx_console_set_output(SxConsole *c, void (*fn)(void *ctx, const char *text, size_t len),
                           void *ctx)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->output = fn;
    c->output_ctx = ctx;
    SDL_UnlockMutex(c->lock);
}

int sx_console_put_bytes(SxConsole *c, const uint8_t *bytes, size_t len)
{
    if (c == NULL || (bytes == NULL && len > 0))
    {
        return -1;
    }
    SDL_LockMutex(c->lock);
    const int rc = ring_put_bytes(c, bytes, len);
    SDL_UnlockMutex(c->lock);
    return rc;
}

/* The bytes a key of the host sends on this terminal, for its modes now. Lock held. */
static int host_key_bytes(SxConsole *c, int host, unsigned mods, uint8_t *out, size_t cap)
{
    RtState state;
    rt_term_state(c->term, &state);
    if (rt_term_model(c->term) == RT_MODEL_VT100)
    {
        const RtKeyModes modes = rt_keys_modes(&state, RT_LANG_USASCII);
        return rt_keys_vt100_host(host, mods, &modes, out, cap);
    }
    RtKeyModes modes = rt_keys_modes(&state, c->language);
    RtKeyPress press = {0};
    const unsigned held = mods & (RT_MOD_SHIFT | RT_MOD_CTRL | RT_MOD_ALT | RT_MOD_META);
    if (held == RT_MOD_ALT || held == (RT_MOD_ALT | RT_MOD_SHIFT))
    {
        /* ALT keys by the user's map; as alt_press in keys_tdv.c of RetroTermWeb: the code of
         * Extended Control Mode, no application keypad. */
        const bool shift = (mods & RT_MOD_SHIFT) != 0u;
        const int key = rt_keymap_alt(&c->keymap, host, shift);
        if (key < 0)
        {
            return RT_KEYS_E_NOTHING; /* none in the map; the library has none either, or the
                                       * user set the slot to none */
        }
        modes.extended = true;
        modes.app_keypad = false;
        press.bytes = rt_keys_tdv_code(key, mods, &modes, out, cap);
        press.push = (press.bytes == RT_KEYS_E_PUSH) ? rt_keys_push_number(key, mods) : 0;
    }
    else if ((held == 0u || held == RT_MOD_SHIFT) &&
             rt_keymap_plain(&c->keymap, host, held) != RT_KEYMAP_DEFAULT)
    {
        /* A plain slot the user changed (Home, F1, Shift+F1 ...); as plain_key in session.c of
         * RetroTermWeb: the TDV key alone, SHIFT only picked the slot. */
        const int key = rt_keymap_plain(&c->keymap, host, held);
        if (key < 0)
        {
            return RT_KEYS_E_NOTHING; /* the user set the slot to none */
        }
        press.bytes = rt_keys_tdv_press(key, 0u, &modes, out, cap);
        press.push = (press.bytes == RT_KEYS_E_PUSH) ? rt_keys_push_number(key, 0u) : 0;
    }
    else
    {
        press = rt_keys_tdv_host(host, mods, &modes, out, cap);
    }
    if (press.bytes == RT_KEYS_E_PUSH)
    {
        size_t n = 0;
        const uint8_t *push = rt_term_push_key(c->term, press.push, &n);
        if (push == NULL || n == 0 || n > cap)
        {
            return RT_KEYS_E_NOTHING;
        }
        memcpy(out, push, n);
        return (int)n;
    }
    return press.bytes;
}

/* The bytes host key "host" sends on this terminal into the keys (a running program reads them):
 * 0 put, -1 they did not fit, 1 a key of text (its text comes by itself), 0 when the key sends
 * nothing. Lock held. */
static int put_host_key_bytes(SxConsole *c, int host, unsigned mods)
{
    uint8_t out[RT_KEYS_MAX];
    const int n = host_key_bytes(c, host, mods, out, sizeof out);
    if (n > 0)
    {
        return ring_put_bytes(c, out, (size_t)n);
    }
    return (n == RT_KEYS_E_TEXT) ? 1 : 0;
}

/* The cursor and editing keys: the PC key of the host and the shell's key code (console.h). At the
 * @ prompt a TDV key with one of the first labels is the shell's key (prompt_key); the PC's Delete is
 * not among them there, as the TDV's only erase key, E14, sends its byte 177. */
static const struct
{
    int host;
    uint16_t key;
    bool at_prompt;
} EDIT_KEYS[] = {
    {RT_HOST_UP, SX_KEY_UP, true},          {RT_HOST_DOWN, SX_KEY_DOWN, true},
    {RT_HOST_LEFT, SX_KEY_LEFT, true},      {RT_HOST_RIGHT, SX_KEY_RIGHT, true},
    {RT_HOST_HOME, SX_KEY_HOME, true},      {RT_HOST_END, SX_KEY_END, true},
    {RT_HOST_DELETE, SX_KEY_DELETE, false},
};

/* The host key of a shell key code (SX_KEY_UP ...), -1 when it is none. */
static int host_of_key(uint16_t key)
{
    for (size_t i = 0; i < SDL_arraysize(EDIT_KEYS); i++)
    {
        if (EDIT_KEYS[i].key == key)
        {
            return EDIT_KEYS[i].host;
        }
    }
    return -1;
}

int sx_console_host_key(SxConsole *c, int host, unsigned mods, int shell_key)
{
    if (c == NULL)
    {
        return -1;
    }
    int rc = 0;
    SDL_LockMutex(c->lock);
    if (!c->bytes_only)
    {
        if (shell_key >= 0 && c->count < SX_CONSOLE_KEYS && !c->closed)
        {
            c->keys[(c->head + c->count) % SX_CONSOLE_KEYS] = typed_key(c, (uint16_t)shell_key);
            c->count++;
            SDL_BroadcastCondition(c->key_ready);
        }
        else if (shell_key >= 0)
        {
            rc = -1;
        }
        SDL_UnlockMutex(c->lock);
        return rc;
    }
    rc = put_host_key_bytes(c, host, mods);
    SDL_UnlockMutex(c->lock);
    return rc;
}

/* The line editor's key for a key of the TDV keyboard at the @ prompt: the cursor and editing
 * keys by the PC key with the same label (RtKeyInfo.host), a key of one byte as that byte;
 * -1 for a key of several bytes (a function key), which the line editor has no use for. */
static int prompt_key(int key, const uint8_t *bytes, size_t n)
{
    const RtKeyInfo *info = rt_keys_info(key);
    for (size_t i = 0; info != NULL && i < SDL_arraysize(EDIT_KEYS); i++)
    {
        /* E14, DEL, is the TDV's only erase key: its byte, 177, deletes to the left */
        if (EDIT_KEYS[i].at_prompt && EDIT_KEYS[i].host == info->host)
        {
            return (int)EDIT_KEYS[i].key;
        }
    }
    return (n == 1) ? bytes[0] : -1;
}

/* The bytes of a TDV key into the keys: while a program runs as they are; at the @ prompt as
 * prompt_key gives them. 0, 1 when nothing goes in, -1 when they did not fit. Lock held. */
static int deliver(SxConsole *c, int key, const uint8_t *bytes, size_t n)
{
    if (c->bytes_only)
    {
        return ring_put_bytes(c, bytes, n);
    }
    const int shell_key = prompt_key(key, bytes, n);
    if (shell_key < 0)
    {
        return 1;
    }
    if (c->closed || c->count >= SX_CONSOLE_KEYS)
    {
        return -1;
    }
    c->keys[(c->head + c->count) % SX_CONSOLE_KEYS] = (uint16_t)shell_key;
    c->count++;
    SDL_BroadcastCondition(c->key_ready);
    return 0;
}

/* What a press of a TDV key does (sx_console_vk_press, sx_console_tdv_key). Lock held. */
static int press_result(SxConsole *c, const RtKeyPress *press, const uint8_t *out)
{
    int rc = 1;
    if (press->bytes > 0)
    {
        rc = deliver(c, press->key, out, (size_t)press->bytes);
    }
    else if (press->bytes == RT_KEYS_E_PUSH)
    {
        size_t n = 0;
        const uint8_t *push = rt_term_push_key(c->term, press->push, &n);
        rc = (push != NULL && n > 0) ? deliver(c, press->key, push, n) : 1;
    }
    else if (press->bytes == RT_KEYS_E_LOCAL)
    {
        rc = 1;
        if (press->local == RT_LOCAL_CLEAR)
        {
            rt_term_clear_key(c->term);
            c->changed = true;
            c->generation++;
            SDL_BroadcastCondition(c->grid_changed);
            rc = 0;
        }
    }
    else if (press->bytes == RT_KEYS_E_ARGUMENT)
    {
        rc = -1;
    }
    return rc;
}

int sx_console_vk_press(SxConsole *c, RtVKeyboard *keyboard, int index)
{
    if (c == NULL || keyboard == NULL)
    {
        return -1;
    }
    uint8_t out[RT_KEYS_MAX];
    SDL_LockMutex(c->lock);
    const RtKeyPress press = rt_vkeyboard_press(keyboard, index, 0, out, sizeof out);
    int rc = press_result(c, &press, out);
    if (press.bytes == RT_KEYS_E_LOCAL &&
        (press.local == RT_LOCAL_SHIFT || press.local == RT_LOCAL_CTRL ||
         press.local == RT_LOCAL_CAPS || press.local == RT_LOCAL_LOCK))
    {
        rc = 0; /* the keyboard's own state changed */
    }
    SDL_UnlockMutex(c->lock);
    return rc;
}

int sx_console_tdv_key(SxConsole *c, int key, unsigned mods)
{
    if (c == NULL || key < 0 || key >= rt_keys_count())
    {
        return -1;
    }
    uint8_t out[RT_KEYS_MAX];
    SDL_LockMutex(c->lock);
    /* Extended codes in both modes, as the on-screen keyboard (rt_vkeyboard_press). */
    const RtKeyModes modes = {.extended = true, .language = c->language};
    RtKeyPress press = {.key = key, .mods = mods};
    press.bytes = rt_keys_tdv_press(key, mods, &modes, out, sizeof out);
    if (press.bytes == RT_KEYS_E_LOCAL)
    {
        press.local = rt_keys_local(key, mods);
    }
    if (press.bytes == RT_KEYS_E_PUSH)
    {
        press.push = rt_keys_push_number(key, mods);
    }
    const int rc = press_result(c, &press, out);
    SDL_UnlockMutex(c->lock);
    return rc;
}

void sx_console_set_language(SxConsole *c, RtLanguage language)
{
    if (c == NULL || (int)language < 0 || language >= RT_LANG_COUNT)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->language = language;
    SDL_UnlockMutex(c->lock);
}

RtLanguage sx_console_language(SxConsole *c)
{
    if (c == NULL)
    {
        return RT_LANG_NORWEGIAN;
    }
    SDL_LockMutex(c->lock);
    const RtLanguage language = c->language;
    SDL_UnlockMutex(c->lock);
    return language;
}

int sx_console_unread(SxConsole *c, const uint8_t *bytes, size_t len)
{
    if (c == NULL || (bytes == NULL && len > 0))
    {
        return -1;
    }
    SDL_LockMutex(c->lock);
    if (c->closed || SX_CONSOLE_KEYS - c->count < len)
    {
        SDL_UnlockMutex(c->lock);
        return -1;
    }
    for (size_t i = len; i > 0; i--)
    {
        c->head = (c->head + SX_CONSOLE_KEYS - 1u) % SX_CONSOLE_KEYS;
        c->keys[c->head] = bytes[i - 1u];
        c->count++;
    }
    if (len > 0)
    {
        SDL_BroadcastCondition(c->key_ready);
    }
    SDL_UnlockMutex(c->lock);
    return 0;
}

int sx_console_put_key(SxConsole *c, uint16_t key)
{
    if (c == NULL)
    {
        return -1;
    }
    int result = -1;
    SDL_LockMutex(c->lock);
    if (c->bytes_only && key > 0xFFu)
    {
        /* A running program reads bytes: the ones the window's key of the same label sends on
         * this terminal (the MCP tool terminal_send keys:["RIGHT"]); before, the key was lost. */
        const int host = host_of_key(key);
        result = (host >= 0 && !c->closed) ? put_host_key_bytes(c, host, 0) : -1;
        SDL_UnlockMutex(c->lock);
        return (result == 0) ? 0 : -1;
    }
    if (!c->closed && c->count < SX_CONSOLE_KEYS)
    {
        c->keys[(c->head + c->count) % SX_CONSOLE_KEYS] = typed_key(c, key);
        c->count++;
        result = 0;
        SDL_BroadcastCondition(c->key_ready); /* a reader and a waiter may both wait */
    }
    SDL_UnlockMutex(c->lock);
    return result;
}

/* Take the oldest key. Called with the lock held and count > 0. */
static int take_key(SxConsole *c)
{
    int key = c->keys[c->head];
    c->head = (c->head + 1) % SX_CONSOLE_KEYS;
    c->count--;
    paste_refill(c); /* a long paste goes on as the program reads */
    return key;
}

int sx_console_read_key(SxConsole *c)
{
    if (c == NULL)
    {
        return -1;
    }
    int key = -1;
    SDL_LockMutex(c->lock);
    while (c->count == 0 && !c->closed)
    {
        SDL_WaitCondition(c->key_ready, c->lock);
    }
    if (c->count > 0)
    {
        key = take_key(c);
    }
    SDL_UnlockMutex(c->lock);
    return key;
}

int sx_console_poll_key(SxConsole *c)
{
    if (c == NULL)
    {
        return -1;
    }
    int key = -1;
    SDL_LockMutex(c->lock);
    if (c->count > 0)
    {
        key = take_key(c);
    }
    SDL_UnlockMutex(c->lock);
    return key;
}

void sx_console_set_key_turn(SxConsole *c, uint16_t (*turn)(void *ctx, uint16_t key), void *ctx)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->key_turn = turn;
    c->key_turn_ctx = ctx;
    SDL_UnlockMutex(c->lock);
}

void sx_console_drop_key_turn(SxConsole *c, void *ctx)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    if (c->key_turn_ctx == ctx)
    {
        c->key_turn = NULL;
        c->key_turn_ctx = NULL;
    }
    SDL_UnlockMutex(c->lock);
}

void sx_console_set_bytes_only(SxConsole *c, bool on)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->bytes_only = on;
    if (on)
    {
        /* Drop the editing keys already waiting; the bytes keep their order. */
        size_t kept = 0;
        for (size_t i = 0; i < c->count; i++)
        {
            const uint16_t k = c->keys[(c->head + i) % SX_CONSOLE_KEYS];
            if (k <= 0xFFu)
            {
                c->keys[(c->head + kept) % SX_CONSOLE_KEYS] = k;
                kept++;
            }
        }
        c->count = kept;
    }
    SDL_UnlockMutex(c->lock);
}

size_t sx_console_peek_keys(SxConsole *c, uint16_t *out, size_t max)
{
    if (c == NULL || (out == NULL && max > 0))
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    const size_t n = c->count;
    for (size_t i = 0; i < n && i < max; i++)
    {
        out[i] = c->keys[(c->head + i) % SX_CONSOLE_KEYS];
    }
    SDL_UnlockMutex(c->lock);
    return n;
}

int sx_console_wait_keys(SxConsole *c, size_t seen)
{
    if (c == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    if (c->count <= seen && !c->closed)
    {
        /* A reader is about to wait: tell watchers (a test types only then). */
        c->key_waits++;
        SDL_BroadcastCondition(c->grid_changed);
    }
    const uint64_t wakes = c->wakes;
    c->readers_waiting++;
    while (c->count <= seen && !c->closed && c->wakes == wakes)
    {
        SDL_WaitCondition(c->key_ready, c->lock);
    }
    c->readers_waiting--;
    const int more = (c->count > seen) ? 1 : 0;
    SDL_UnlockMutex(c->lock);
    return more;
}

int sx_console_wait_keys_until(SxConsole *c, size_t seen, uint32_t timeout_ms)
{
    if (c == NULL)
    {
        return -1;
    }
    /* Timed in nanoseconds, each wait rounded up to whole milliseconds, as sx_console_wait_change: a key
     * that is not enough (seen at or above the count: run.c waits with SIZE_MAX) wakes the wait, which goes
     * on for the rest, and in whole milliseconds that rest lost up to 1 ms. */
    const uint64_t deadline = SDL_GetTicksNS() + (uint64_t)timeout_ms * SDL_NS_PER_MS;
    SDL_LockMutex(c->lock);
    const uint64_t wakes = c->wakes;
    while (c->count <= seen && !c->closed && c->wakes == wakes)
    {
        const uint64_t now = SDL_GetTicksNS();
        if (now >= deadline)
        {
            break;
        }
        const uint64_t rest_ms = (deadline - now + SDL_NS_PER_MS - 1u) / SDL_NS_PER_MS;
        (void)SDL_WaitConditionTimeout(c->key_ready, c->lock, (Sint32)rest_ms);
    }
    const int rc = (c->count > seen) ? 1 : c->closed ? -1 : 0;
    SDL_UnlockMutex(c->lock);
    return rc;
}

void sx_console_wake(SxConsole *c)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->wakes++;
    SDL_BroadcastCondition(c->key_ready);
    SDL_UnlockMutex(c->lock);
}

bool sx_console_reader_waiting(SxConsole *c)
{
    if (c == NULL)
    {
        return false;
    }
    SDL_LockMutex(c->lock);
    const bool waiting = c->readers_waiting > 0 && c->count == 0;
    SDL_UnlockMutex(c->lock);
    return waiting;
}

uint64_t sx_console_key_waits(SxConsole *c)
{
    if (c == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    const uint64_t n = c->key_waits;
    SDL_UnlockMutex(c->lock);
    return n;
}

void sx_console_close(SxConsole *c)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->closed = true;
    SDL_BroadcastCondition(c->key_ready);
    SDL_BroadcastCondition(c->grid_changed);
    SDL_UnlockMutex(c->lock);
}

void sx_console_reopen(SxConsole *c)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->closed = false;
    c->head = 0;
    c->count = 0; /* keys typed into the window that closed are not read by the next one */
    c->paste_pos = 0;
    c->paste_len = 0;
    SDL_UnlockMutex(c->lock);
}


/* The codes of the terminal's cells as a grid of characters, and its cursor. A cell holds
 * the code it received: 0 (never written) is a blank, a code above 127 is '?'. Lock held. */
static void grid_of(const SxConsole *c, char out[SX_CONSOLE_ROWS][SX_CONSOLE_COLS], int *col,
                    int *row)
{
    memset(out, ' ', (size_t)SX_CONSOLE_ROWS * SX_CONSOLE_COLS);
    const int rows = rt_term_rows(c->term);
    for (int r = 0; r < rows && r < SX_CONSOLE_ROWS; r++)
    {
        const RtCell *cells = rt_term_row(c->term, r);
        for (int k = 0; cells != NULL && k < SX_CONSOLE_COLS; k++)
        {
            const uint32_t code = cells[k].codepoint;
            if (code >= 0x20u && code < 0x7Fu)
            {
                out[r][k] = (char)code;
            }
            else if (code > 0x7Fu)
            {
                out[r][k] = '?';
            }
        }
    }
    RtState state;
    rt_term_state(c->term, &state);
    *col = state.col;
    *row = state.row;
}

uint64_t sx_console_read_grid(SxConsole *c, char out[SX_CONSOLE_ROWS][SX_CONSOLE_COLS],
                              int *cur_col, int *cur_row)
{
    if (c == NULL || out == NULL)
    {
        return 0;
    }
    int col = 0;
    int row = 0;
    SDL_LockMutex(c->lock);
    grid_of(c, out, &col, &row);
    const uint64_t gen = c->generation;
    SDL_UnlockMutex(c->lock);
    if (cur_col != NULL)
    {
        *cur_col = col;
    }
    if (cur_row != NULL)
    {
        *cur_row = row;
    }
    return gen;
}

int sx_console_wait_change(SxConsole *c, uint64_t seen, uint32_t timeout_ms)
{
    if (c == NULL)
    {
        return -1;
    }
    /* Timed in nanoseconds, each wait rounded up to whole milliseconds. The signal also comes with no
     * change (sx_console_wait_keys tells watchers that a reader waits: the command processor at every
     * prompt), and the wait then goes on for the rest; timed in whole milliseconds that rest lost up to
     * 1 ms, so terminal_settle came back before its quiet time (Linux CI, mcp_app, 2026-12-19). */
    const uint64_t deadline = SDL_GetTicksNS() + (uint64_t)timeout_ms * SDL_NS_PER_MS;
    SDL_LockMutex(c->lock);
    int rc = 0;
    while (c->generation == seen && !c->closed)
    {
        const uint64_t now = SDL_GetTicksNS();
        if (now >= deadline)
        {
            rc = 1;
            break;
        }
        const uint64_t rest_ms = (deadline - now + SDL_NS_PER_MS - 1u) / SDL_NS_PER_MS;
        (void)SDL_WaitConditionTimeout(c->grid_changed, c->lock, (Sint32)rest_ms);
    }
    if (rc == 0 && c->generation == seen)
    {
        rc = -1; /* closed with no change */
    }
    SDL_UnlockMutex(c->lock);
    return rc;
}

int sx_console_column(SxConsole *c)
{
    if (c == NULL)
    {
        return -1;
    }
    RtState state;
    SDL_LockMutex(c->lock);
    rt_term_state(c->term, &state);
    SDL_UnlockMutex(c->lock);
    return state.col;
}

bool sx_console_snapshot(SxConsole *c, char out[SX_CONSOLE_ROWS][SX_CONSOLE_COLS],
                         int *cur_col, int *cur_row)
{
    if (c == NULL || out == NULL || cur_col == NULL || cur_row == NULL)
    {
        return false;
    }
    SDL_LockMutex(c->lock);
    grid_of(c, out, cur_col, cur_row);
    bool changed = c->changed;
    c->changed = false;
    SDL_UnlockMutex(c->lock);
    return changed;
}

bool sx_console_copy(SxConsole *c, RtScreen *screen)
{
    if (c == NULL || screen == NULL)
    {
        return false;
    }
    SDL_LockMutex(c->lock);
    bool changed;
    if (c->view == 0)
    {
        if (c->view_shown)
        {
            /* Back from a page of the past: every row differs from the terminal's, so
             * rt_term_copy copies them all again. */
            screen->version = rt_term_version(c->term) ^ 1u;
            for (int r = 0; r < RT_MAX_ROWS; r++)
            {
                screen->row_version[r] = rt_term_row_version(c->term, r) ^ 1u;
            }
            c->view_shown = false;
        }
        changed = rt_term_copy(c->term, screen);
    }
    else
    {
        /* A page of the past: rows of kept lines, then the screen's top rows. The first copy
         * gives the terminal's model, size and lamps. */
        (void)rt_term_copy(c->term, screen);
        const int rows = rt_term_rows(c->term);
        const uint32_t stamp = c->view_stamp--;
        for (int r = 0; r < rows && r < RT_MAX_ROWS; r++)
        {
            const int back = c->view - r; /* 1: the newest kept line */
            if (back > 0)
            {
                const int slot =
                    (c->history_next - back + SX_CONSOLE_HISTORY) % SX_CONSOLE_HISTORY;
                memcpy(screen->cells[r], c->history[slot], sizeof screen->cells[r]);
            }
            else
            {
                const RtCell *cells = rt_term_row(c->term, -back);
                if (cells != NULL)
                {
                    memset(screen->cells[r], 0, sizeof screen->cells[r]);
                    memcpy(screen->cells[r], cells, sizeof(RtCell) * (size_t)rt_term_cols(c->term));
                }
            }
            screen->sizes[r] = (back > 0) ? RT_LINE_SINGLE : rt_term_line_size(c->term, -back);
            screen->row_version[r] = stamp; /* the painter draws the row again */
        }
        screen->state.cursor_visible = false;
        c->view_shown = true;
        changed = true;
    }
    SDL_UnlockMutex(c->lock);
    return changed;
}

int sx_console_history_lines(SxConsole *c)
{
    if (c == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    const int n = c->history_count;
    SDL_UnlockMutex(c->lock);
    return n;
}

int sx_console_scroll_view(SxConsole *c, int lines)
{
    if (c == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    long v = (long)c->view + lines;
    v = (v < 0) ? 0 : ((v > c->history_count) ? c->history_count : v);
    if ((int)v != c->view)
    {
        c->view = (int)v;
        c->changed = true;
        c->generation++;
        SDL_BroadcastCondition(c->grid_changed);
    }
    const int view = c->view;
    SDL_UnlockMutex(c->lock);
    return view;
}

int sx_console_view_offset(SxConsole *c)
{
    if (c == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    const int view = c->view;
    SDL_UnlockMutex(c->lock);
    return view;
}

/* Put one Unicode character as UTF-8; returns the bytes written (1 to 4). */
static size_t put_utf8(char *out, uint32_t cp)
{
    if (cp < 0x80u)
    {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800u)
    {
        out[0] = (char)(0xC0u | (cp >> 6u));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000u)
    {
        out[0] = (char)(0xE0u | (cp >> 12u));
        out[1] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = (char)(0xF0u | ((cp >> 18u) & 0x07u));
    out[1] = (char)(0x80u | ((cp >> 12u) & 0x3Fu));
    out[2] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
    out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4;
}

/* One row as UTF-8, trailing blanks cut, then LF. Lock held. Returns the bytes written. */
static size_t row_text(const SxConsole *c, int r, char *out)
{
    const RtCell *cells = rt_term_row(c->term, r);
    size_t n = 0;
    size_t keep = 0; /* bytes up to the last character that is not a blank */
    for (int k = 0; cells != NULL && k < SX_CONSOLE_COLS; k++)
    {
        uint32_t cp = (cells[k].codepoint == 0u) ? 0x20u : rt_cell_unicode(&cells[k]);
        if (cp == 0u || cp < 0x20u || cp == 0x7Fu)
        {
            cp = (cells[k].codepoint < 0x20u) ? 0x20u : (uint32_t)'?';
        }
        n += put_utf8(out + n, cp);
        if (cp != 0x20u)
        {
            keep = n;
        }
    }
    out[keep] = '\n';
    return keep + 1;
}

uint64_t sx_console_read_text(SxConsole *c, char *out, size_t cap, int *cur_col, int *cur_row)
{
    if (c == NULL || out == NULL || cap < SX_CONSOLE_TEXT_MAX)
    {
        return 0;
    }
    size_t n = 0;
    SDL_LockMutex(c->lock);
    const int rows = rt_term_rows(c->term);
    for (int r = 0; r < rows && r < SX_CONSOLE_ROWS; r++)
    {
        n += row_text(c, r, out + n);
    }
    RtState state;
    rt_term_state(c->term, &state);
    const uint64_t gen = c->generation;
    SDL_UnlockMutex(c->lock);
    out[n] = '\0';
    if (cur_col != NULL)
    {
        *cur_col = state.col;
    }
    if (cur_row != NULL)
    {
        *cur_row = state.row;
    }
    return gen;
}

void sx_console_set_keymap(SxConsole *c, const RtKeymap *map)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    if (map != NULL)
    {
        c->keymap = *map;
    }
    else
    {
        rt_keymap_defaults(&c->keymap);
    }
    SDL_UnlockMutex(c->lock);
}

void sx_console_keymap(SxConsole *c, RtKeymap *out)
{
    if (out == NULL)
    {
        return;
    }
    if (c == NULL)
    {
        rt_keymap_defaults(out);
        return;
    }
    SDL_LockMutex(c->lock);
    *out = c->keymap;
    SDL_UnlockMutex(c->lock);
}

void sx_console_select_start(SxConsole *c, int row, int col)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->marked = (RtSelection){.on = false, .block = false, .row0 = row, .col0 = col,
                              .row1 = row, .col1 = col};
    c->dragging = true;
    SDL_UnlockMutex(c->lock);
}

void sx_console_select_to(SxConsole *c, int row, int col)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    if (c->dragging)
    {
        c->marked.row1 = row;
        c->marked.col1 = col;
        c->marked.on = true;
    }
    SDL_UnlockMutex(c->lock);
}

void sx_console_select_clear(SxConsole *c)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->marked.on = false;
    c->dragging = false;
    SDL_UnlockMutex(c->lock);
}

void sx_console_selection(SxConsole *c, RtSelection *out)
{
    if (out == NULL)
    {
        return;
    }
    if (c == NULL)
    {
        *out = (RtSelection){0};
        return;
    }
    SDL_LockMutex(c->lock);
    *out = c->marked;
    SDL_UnlockMutex(c->lock);
}

size_t sx_console_selection_text(SxConsole *c, char *out, size_t cap)
{
    if (out == NULL || cap == 0)
    {
        return 0;
    }
    out[0] = '\0';
    RtSelection sel;
    sx_console_selection(c, &sel);
    if (!sel.on)
    {
        return 0;
    }
    RtScreen *screen = calloc(1, sizeof *screen); /* large: not on the stack */
    if (screen == NULL)
    {
        return 0;
    }
    (void)sx_console_copy(c, screen);
    const size_t n = rt_screen_text(screen, &sel, out, cap);
    free(screen);
    return n;
}

size_t sx_console_paste(SxConsole *c, const char *utf8, size_t length)
{
    if (c == NULL || utf8 == NULL)
    {
        return 0;
    }
    const RtModel model = sx_console_model(c);
    const RtLanguage lang = (model == RT_MODEL_VT100) ? RT_LANG_USASCII : sx_console_language(c);
    const size_t cap = length * 8u + 1u; /* 8 bytes a character is always enough (rt_keys.h) */
    uint8_t *bytes = malloc(cap);
    if (bytes == NULL)
    {
        return 0;
    }
    const size_t n = rt_keys_text(utf8, length, lang, rt_keys_encoding(model), bytes, cap);
    size_t put = 0;
    for (size_t i = 0; i < n; i++)
    {
        if (bytes[i] >= 0200u)
        {
            continue; /* a 7-bit line: as terminal_text, a byte with bit 7 is not sent */
        }
        uint8_t b = bytes[i];
        if (b == '\n' && i > 0 && bytes[i - 1] == '\r')
        {
            continue; /* CR LF: the CR already went in as the line end */
        }
        if (b == '\n')
        {
            /* A line end goes in as CR, the byte RETURN sends: the @ prompt ignores LF
             * (measured 2026-12-04, two pasted lines glued into one word). The library and
             * the C# RetroTerm paste LF unchanged; this differs on purpose (owner, 2026-12-04). */
            b = '\r';
        }
        bytes[put] = b; /* put <= i: the kept bytes are packed in place */
        put++;
    }
    /* Into the waiting queue behind any earlier paste; paste_refill moves into the key ring
     * what fits now and the rest as the program takes keys, so nothing is cut off. */
    SDL_LockMutex(c->lock);
    if (c->closed || put == 0)
    {
        SDL_UnlockMutex(c->lock);
        free(bytes);
        return 0;
    }
    const size_t left = c->paste_len - c->paste_pos;
    uint8_t *queue = malloc(left + put);
    if (queue == NULL)
    {
        SDL_UnlockMutex(c->lock);
        free(bytes);
        return 0;
    }
    if (left > 0)
    {
        memcpy(queue, c->paste + c->paste_pos, left);
    }
    memcpy(queue + left, bytes, put);
    free(c->paste);
    c->paste = queue;
    c->paste_len = left + put;
    c->paste_pos = 0;
    paste_refill(c);
    SDL_UnlockMutex(c->lock);
    free(bytes);
    return put;
}
