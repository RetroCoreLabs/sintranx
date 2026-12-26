/*
 * test_mcp.c - unit tests for the MCP server (mcp/mcp.h), spoken to over a real TCP socket as
 * a client would: HTTP POST /mcp with one JSON-RPC message.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The server is started on a port the system picks (port 0), so the test never collides with
 * a running sintranx on 5800.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "sx_net.h"
#include "console.h"
#include "mcp.h"
#include "test.h"

static SxSock connect_to(uint16_t port)
{
    return sx_net_connect_loopback(port);
}

/* POST one body on an open connection as the MCP client "session" (the Mcp-Session-Id the
 * answer to initialize gave; 0: no such header); the answer's status line, headers and body go
 * into out. Returns the HTTP status, or -1. */
static int post_as(SxSock fd, uint64_t session, const char *path, const char *body, char *out,
                   size_t outn)
{
    char req[4096];
    char id[64] = "";
    if (session != 0)
    {
        (void)snprintf(id, sizeof id, "Mcp-Session-Id: %llu\r\n", (unsigned long long)session);
    }
    const int n = snprintf(req, sizeof req,
                           "POST %s HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: "
                           "application/json\r\n%sContent-Length: %zu\r\n\r\n%s",
                           path, id, strlen(body), body);
    if (n <= 0 || sx_net_send(fd, req, (size_t)n) != n)
    {
        return -1;
    }
    size_t have = 0;
    const char *end = NULL;
    while ((end = strstr(out, "\r\n\r\n")) == NULL || have == 0)
    {
        const ptrdiff_t r = sx_net_recv(fd, out + have, outn - 1 - have);
        if (r <= 0)
        {
            return -1;
        }
        have += (size_t)r;
        out[have] = '\0';
    }
    const char *cl = strstr(out, "Content-Length: ");
    const size_t len = (cl != NULL) ? (size_t)strtoul(cl + 16, NULL, 10) : 0;
    const size_t head = (size_t)(strstr(out, "\r\n\r\n") - out) + 4;
    while (have < head + len)
    {
        const ptrdiff_t r = sx_net_recv(fd, out + have, outn - 1 - have);
        if (r <= 0)
        {
            return -1;
        }
        have += (size_t)r;
        out[have] = '\0';
    }
    int status = -1;
    (void)sscanf(out, "HTTP/1.1 %d", &status);
    return status;
}

/* POST one body with no Mcp-Session-Id header. */
static int post(SxSock fd, const char *path, const char *body, char *out, size_t outn)
{
    return post_as(fd, 0, path, body, out, outn);
}

static void test_mcp_protocol(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    if (m == NULL)
    {
        printf("mcp: %s\n", why);
    }
    CHECK(m != NULL);
    const uint16_t port = sx_mcp_port(m);
    CHECK(port != 0);
    const SxSock fd = connect_to(port);
    CHECK(fd >= 0);
    static char out[65536];
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
               "{\"protocolVersion\":\"2025-06-18\"}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"serverInfo\":{\"name\":\"sintranx\"") != NULL);
    CHECK(strstr(out, "\"protocolVersion\":\"2025-06-18\"") != NULL);
    memset(out, 0, sizeof out);
    /* A notification gets 202 and no body; the same connection serves the next request. */
    CHECK(post(fd, "/mcp", "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", out,
               sizeof out) == 202);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp", "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}", out,
               sizeof out) == 200);
    CHECK(strstr(out, "\"terminal_waitfor\"") != NULL);
    CHECK(strstr(out, "\"tasks_list\"") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp", "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"nothing\"}", out,
               sizeof out) == 200);
    CHECK(strstr(out, "-32601") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/other", "{}", out, sizeof out) == 404);
    sx_net_close(fd);
    sx_mcp_stop(m);
}

typedef struct
{
    SxConsole *con;
} Echo;

/* Plays a program: every key typed comes back on the screen, so a send shows up there. */
static int SDLCALL echo_thread(void *arg)
{
    Echo *e = arg;
    for (;;)
    {
        const int k = sx_console_read_key(e->con);
        if (k < 0)
        {
            return 0;
        }
        const char c = (char)k;
        (void)sx_console_write(e->con, &c, 1);
    }
}

/* A reader that starts to wait for keys tells the screen's watchers (sx_console_wait_keys broadcasts the
 * grid's change signal with no change of the grid), as the command processor does at every prompt. These
 * two threads make that happen again and again: one waits for keys, the other wakes it every 0.25 ms. */
typedef struct
{
    SxConsole *con;
    SDL_AtomicInt stop;
    SDL_AtomicInt reader_done;
} Nudge;

static int SDLCALL nudge_reader(void *arg)
{
    Nudge *n = arg;
    while (SDL_GetAtomicInt(&n->stop) == 0)
    {
        (void)sx_console_wait_keys(n->con, SIZE_MAX);
    }
    SDL_SetAtomicInt(&n->reader_done, 1);
    return 0;
}

static int SDLCALL nudge_waker(void *arg)
{
    Nudge *n = arg;
    while (SDL_GetAtomicInt(&n->stop) == 0)
    {
        sx_console_wake(n->con);
        SDL_DelayNS(250000u);
    }
    sx_console_wake(n->con);
    return 0;
}

/* Types a key and takes it back again every 0.25 ms: each key wakes a waiter that waits for more keys than
 * there are (run.c waits with SIZE_MAX), with nothing for it, so it waits again for the rest. */
static int SDLCALL nudge_typer(void *arg)
{
    Nudge *n = arg;
    while (SDL_GetAtomicInt(&n->stop) == 0)
    {
        (void)sx_console_put_key(n->con, 'A');
        (void)sx_console_poll_key(n->con);
        SDL_DelayNS(250000u);
    }
    return 0;
}

/* sx_console_wait_keys_until lasts its whole time, timed in nanoseconds, while keys keep waking it: a wait
 * that goes on for the rest in whole milliseconds ends up to 1 ms early (the same fault as terminal_settle's
 * wait, sx_console_wait_change). */
static void test_console_wait_keys_until_whole_time(void)
{
    SxConsole *c = sx_console_create();
    Nudge nudge = {c, {0}, {0}};
    SDL_Thread *typer = SDL_CreateThread(nudge_typer, "nudge-typer", &nudge);
    int short_waits = 0;
    for (int k = 0; k < 200; k++)
    {
        const uint64_t from = SDL_GetTicksNS();
        CHECK(sx_console_wait_keys_until(c, SIZE_MAX, 2u) == 0);
        if (SDL_GetTicksNS() - from < 2000000u)
        {
            short_waits++;
        }
    }
    SDL_SetAtomicInt(&nudge.stop, 1);
    SDL_WaitThread(typer, NULL);
    CHECK(short_waits == 0);
    sx_console_destroy(c);
}

static void test_mcp_terminal_tools(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    SxConsole *c = sx_console_create();
    CHECK(sx_mcp_add_terminal(m, 3, c, NULL) == 0);
    CHECK(sx_mcp_add_terminal(m, 3, c, NULL) == -1); /* the number is in use */
    Echo e = {c};
    SDL_Thread *t = SDL_CreateThread(echo_thread, "echo", &e);
    const SxSock fd = connect_to(sx_mcp_port(m));
    CHECK(fd >= 0);
    static char out[65536];

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_list\",\"arguments\":{}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"3\\n\"") != NULL);

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_send\",\"arguments\":{\"terminal\":3,\"text\":\"HELLO\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"sent\"") != NULL);

    /* The wait ends when the echo has put HELLO on the screen. */
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_waitfor\",\"arguments\":{\"terminal\":3,\"text\":\"HELLO\","
               "\"timeout_ms\":10000}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"found\\nHELLO\\n") != NULL);

    /* Text that never comes: the time runs out and the answer is an error with the screen. */
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_waitfor\",\"arguments\":{\"terminal\":3,\"text\":\"NEVER\","
               "\"timeout_ms\":50}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "not found") != NULL && strstr(out, "\"isError\":true") != NULL);

    /* Nothing is written any more: the screen settles after the quiet time, with the screen. */
    memset(out, 0, sizeof out);
    const uint64_t settle_from = SDL_GetTicks();
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":41,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_settle\",\"arguments\":{\"terminal\":3,\"quiet_ms\":100,"
               "\"timeout_ms\":10000}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"settled\\nHELLO\\n") != NULL);
    CHECK(SDL_GetTicks() - settle_from >= 100u);
    /* The wait under terminal_settle lasts the whole quiet time, timed in nanoseconds: a wait timed by
     * whole milliseconds that starts late in one ends up to 1 ms early (Linux CI on 99e04b5: mcp_app's
     * terminal_settle came back before its 0.4 s: after WHO-IS-ON's prompt the command processor waits for
     * keys, which wakes the wait with no change, and the wait went on for the rest in whole milliseconds).
     * Many short waits while a reader keeps waking it. */
    {
        static char screen[8192];
        int short_waits = 0;
        Nudge nudge = {c, {0}, {0}};
        SDL_Thread *reader = SDL_CreateThread(nudge_reader, "nudge-reader", &nudge);
        SDL_Thread *waker = SDL_CreateThread(nudge_waker, "nudge-waker", &nudge);
        for (int k = 0; k < 200; k++)
        {
            const uint64_t gen = sx_console_read_text(c, screen, sizeof screen, NULL, NULL);
            const uint64_t from = SDL_GetTicksNS();
            CHECK(sx_console_wait_change(c, gen, 2u) == 1);
            if (SDL_GetTicksNS() - from < 2000000u)
            {
                short_waits++;
            }
        }
        SDL_SetAtomicInt(&nudge.stop, 1);
        SDL_WaitThread(waker, NULL);
        while (SDL_GetAtomicInt(&nudge.reader_done) == 0) /* it may have started one more wait */
        {
            sx_console_wake(c);
            SDL_DelayNS(100000u);
        }
        SDL_WaitThread(reader, NULL);
        CHECK(short_waits == 0);
    }
    /* A time shorter than the quiet time: an error, at once. */
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":42,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_settle\",\"arguments\":{\"terminal\":3,\"quiet_ms\":500,"
               "\"timeout_ms\":10}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "not settled in time") != NULL && strstr(out, "\"isError\":true") != NULL);

    /* The bytes written since a count, in hex after the new count: HELLO as the echo wrote it. */
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":40,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_output\",\"arguments\":{\"terminal\":3,\"from\":0}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"5\\n48454C4C4F\"") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":41,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_output\",\"arguments\":{\"terminal\":3,\"from\":3}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"5\\n4C4F\"") != NULL);

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_readscreen\",\"arguments\":{\"terminal\":3}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "cursor row 0 column 5") != NULL);

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_readscreen\",\"arguments\":{\"terminal\":9}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "no such terminal") != NULL);

    /* The TDV 2200's own key names (rt_keys_find_name), Norwegian or English: SLUTT is EXIT. */
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_send\",\"arguments\":{\"terminal\":3,\"keys\":[\"SLUTT\",\"exit\","
               "\"UP\"]}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"sent\"") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_send\",\"arguments\":{\"terminal\":3,\"keys\":[\"NO-SUCH-KEY\"]}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "unknown key name") != NULL);

    /* paste: as the window's clipboard paste; the Norwegian AE and AA come as [ and ]. */
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_send\",\"arguments\":{\"terminal\":3,\"paste\":\"P\\u00c6\\u00c5Q\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"sent\"") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_waitfor\",\"arguments\":{\"terminal\":3,\"text\":\"P[]Q\","
               "\"timeout_ms\":10000}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"found") != NULL);

    sx_net_close(fd);
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_mcp_remove_terminal(m, 3);
    sx_mcp_stop(m);
    sx_console_destroy(c);
}

/* initialize on fd: the Mcp-Session-Id the answer gives, 0 when none. */
static uint64_t initialize_client(SxSock fd, char *out, size_t outn)
{
    memset(out, 0, outn);
    if (post(fd, "/mcp",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
             "{\"protocolVersion\":\"2025-06-18\"}}",
             out, outn) != 200)
    {
        return 0;
    }
    const char *h = strstr(out, "Mcp-Session-Id: ");
    return (h != NULL) ? (uint64_t)strtoull(h + 16, NULL, 10) : 0;
}

/* terminal_read_new on terminal 4 as the client "session": the answer in out. */
static int read_new(SxSock fd, uint64_t session, char *out, size_t outn)
{
    memset(out, 0, outn);
    return post_as(fd, session, "/mcp",
                   "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":"
                   "\"terminal_read_new\",\"arguments\":{\"terminal\":4}}}",
                   out, outn);
}

/* How many times what is in text. */
static int count_of(const char *text, const char *what)
{
    int n = 0;
    for (const char *p = strstr(text, what); p != NULL; p = strstr(p + 1, what))
    {
        n++;
    }
    return n;
}

/* Write lines "LINE n" CR LF to the console, from n = first, count of them. */
static void write_lines(SxConsole *c, int first, int count)
{
    for (int i = first; i < first + count; i++)
    {
        char line[32];
        const int n = snprintf(line, sizeof line, "LINE %d\r\n", i);
        (void)sx_console_write(c, line, (size_t)n);
    }
}

/* terminal_read_new (asked for by the owner): all text written to a terminal since the same
 * client's previous call, also what rolled off the screen; each MCP client (Mcp-Session-Id) has
 * its own place; text the console's log no longer keeps is reported as dropped. */
static int SDLCALL key_reader(void *arg)
{
    return sx_console_wait_keys((SxConsole *)arg, 0); /* as a program reads (run/run.c) */
}

/* terminal_keywait: "waiting" while a program is blocked reading a key on the terminal, "not
 * waiting" before and after; a terminal that is not there is an error. */
static void test_mcp_keywait(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    SxConsole *c = sx_console_create();
    CHECK(sx_mcp_add_terminal(m, 6, c, NULL) == 0);
    const SxSock fd = connect_to(sx_mcp_port(m));
    CHECK(fd >= 0);
    static char out[64 * 1024];
    static const char ASK[] = "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":"
                              "{\"name\":\"terminal_keywait\",\"arguments\":{\"terminal\":6}}}";
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp", ASK, out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"not waiting\"") != NULL);
    SDL_Thread *t = SDL_CreateThread(key_reader, "key reader", c);
    CHECK(t != NULL);
    bool waiting = false;
    for (int i = 0; i < 500 && !waiting; i++)
    {
        SDL_Delay(2);
        memset(out, 0, sizeof out);
        CHECK(post(fd, "/mcp", ASK, out, sizeof out) == 200);
        waiting = strstr(out, "\"text\":\"waiting\"") != NULL;
    }
    CHECK(waiting);
    CHECK(sx_console_put_key(c, 'K') == 0);
    int got = 0;
    SDL_WaitThread(t, &got);
    CHECK(got == 1);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp", ASK, out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"not waiting\"") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":"
               "{\"name\":\"terminal_keywait\",\"arguments\":{\"terminal\":9}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "no such terminal") != NULL && strstr(out, "\"isError\":true") != NULL);
    sx_net_close(fd);
    sx_mcp_remove_terminal(m, 6);
    sx_mcp_stop(m);
    sx_console_destroy(c);
}

/* One terminal_send to terminal 6 with the given arguments; the answer in out. */
static void send_args(SxSock fd, const char *arguments, char *out, size_t out_max)
{
    char body[512];
    (void)snprintf(body, sizeof body,
                   "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":"
                   "{\"name\":\"terminal_send\",\"arguments\":{\"terminal\":6,%s}}}",
                   arguments);
    memset(out, 0, out_max);
    CHECK(post(fd, "/mcp", body, out, out_max) == 200);
}

/* terminal_send's bytes: numbers 0 to 255 typed as keys, a 0 among them, in order. A real \u0000
 * in the request (an odd run of backslashes before the u) is refused, as cJSON's C string would end
 * the text there and lose the rest; \\u0000 (an escaped backslash, then u0000) is plain text. Each
 * refused request types nothing: the marker key Z put after it is the next key read. */
/* The next key typed, or -2 when none comes within 2 s (sx_console_read_key would wait for ever). */
static int next_key(SxConsole *c)
{
    return (sx_console_wait_keys_until(c, 0, 2000u) == 1) ? sx_console_read_key(c) : -2;
}

static void test_mcp_send_bytes(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    SxConsole *c = sx_console_create();
    CHECK(sx_mcp_add_terminal(m, 6, c, NULL) == 0);
    const SxSock fd = connect_to(sx_mcp_port(m));
    CHECK(fd >= 0);
    static char out[64 * 1024];

    send_args(fd, "\"bytes\":[65,0,66]", out, sizeof out);
    CHECK(strstr(out, "\"text\":\"sent\"") != NULL);
    CHECK(next_key(c) == 'A');
    CHECK(next_key(c) == 0);
    CHECK(next_key(c) == 'B');

    /* \u0000: a run of one backslash. */
    send_args(fd, "\"text\":\"A\\u0000B\"", out, sizeof out);
    CHECK(strstr(out, "bytes") != NULL && strstr(out, "\"isError\":true") != NULL);
    CHECK(sx_console_put_key(c, 'Z') == 0);
    CHECK(next_key(c) == 'Z');

    /* \\\u0000: a run of three, an escaped backslash and then a real \u0000. */
    send_args(fd, "\"text\":\"\\\\\\u0000\"", out, sizeof out);
    CHECK(strstr(out, "\"isError\":true") != NULL);
    CHECK(sx_console_put_key(c, 'Z') == 0);
    CHECK(next_key(c) == 'Z');

    /* The same in paste. */
    send_args(fd, "\"paste\":\"Q\\u0000\"", out, sizeof out);
    CHECK(strstr(out, "\"isError\":true") != NULL);
    CHECK(sx_console_put_key(c, 'Z') == 0);
    CHECK(next_key(c) == 'Z');

    /* \\u0000: a run of two, so the text is a backslash and the letters u0000. */
    send_args(fd, "\"text\":\"\\\\u0000\"", out, sizeof out);
    CHECK(strstr(out, "\"text\":\"sent\"") != NULL);
    static const char TYPED[] = "\\u0000";
    for (size_t i = 0; i < sizeof TYPED - 1u; i++)
    {
        CHECK(next_key(c) == (unsigned char)TYPED[i]);
    }

    /* Not a byte: refused before anything is typed. */
    send_args(fd, "\"bytes\":[65,256]", out, sizeof out);
    CHECK(strstr(out, "0 to 255") != NULL && strstr(out, "\"isError\":true") != NULL);
    send_args(fd, "\"bytes\":[\"A\"]", out, sizeof out);
    CHECK(strstr(out, "\"isError\":true") != NULL);
    CHECK(sx_console_put_key(c, 'Z') == 0);
    CHECK(next_key(c) == 'Z');

    sx_net_close(fd);
    sx_mcp_remove_terminal(m, 6);
    sx_mcp_stop(m);
    sx_console_destroy(c);
}

static void test_mcp_read_new(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    SxConsole *c = sx_console_create();
    CHECK(sx_mcp_add_terminal(m, 4, c, NULL) == 0);
    const SxSock fd = connect_to(sx_mcp_port(m));
    CHECK(fd >= 0);
    static char out[1024 * 1024];
    const uint64_t a = initialize_client(fd, out, sizeof out);
    const uint64_t b = initialize_client(fd, out, sizeof out);
    CHECK(a != 0 && b != 0 && a != b);

    write_lines(c, 0, 100); /* far more than the 25 lines of the screen */
    CHECK(read_new(fd, a, out, sizeof out) == 200);
    CHECK(count_of(out, "LINE ") == 100);
    CHECK(strstr(out, "LINE 0\\n") != NULL && strstr(out, "LINE 99\\n") != NULL);
    CHECK(strstr(out, "dropped") == NULL);
    CHECK(read_new(fd, a, out, sizeof out) == 200); /* nothing new */
    CHECK(strstr(out, "\"text\":\"\"") != NULL && strstr(out, "isError") == NULL);
    write_lines(c, 100, 3);
    CHECK(read_new(fd, a, out, sizeof out) == 200);
    CHECK(count_of(out, "LINE ") == 3 && strstr(out, "LINE 100\\n") != NULL);
    CHECK(read_new(fd, b, out, sizeof out) == 200); /* the other client: its own place */
    CHECK(count_of(out, "LINE ") == 103);

    /* More than the log keeps (SX_CONSOLE_OUTPUT_KEEP bytes) before the next call */
    write_lines(c, 1000, 9000);
    CHECK(read_new(fd, a, out, sizeof out) == 200);
    CHECK(strstr(out, "dropped") != NULL);
    CHECK(strstr(out, "LINE 9999\\n") != NULL && strstr(out, "LINE 1000\\n") == NULL);

    /* No Mcp-Session-Id: the server cannot tell whose place it is */
    CHECK(read_new(fd, 0, out, sizeof out) == 200);
    CHECK(strstr(out, "\"isError\":true") != NULL && strstr(out, "Mcp-Session-Id") != NULL);

    sx_net_close(fd);
    sx_mcp_remove_terminal(m, 4);
    sx_mcp_stop(m);
    sx_console_destroy(c);
}

/* A second server on a port already taken does not start and says why. */
static void test_mcp_port_taken(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    SxMcp *m2 = sx_mcp_start(sx_mcp_port(m), NULL, why, sizeof why);
    CHECK(m2 == NULL);
    CHECK(strstr(why, "127.0.0.1:") != NULL);
    sx_mcp_stop(m);
}

/* On 0.0.0.0 (all addresses, the boot image's --mcp-address) the server answers on
 * 127.0.0.1 too; an address that is not dotted IPv4 is refused by name. */
static void test_mcp_start_at(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start_at("0.0.0.0", 0, NULL, why, sizeof why);
    CHECK(m != NULL);
    const SxSock fd = connect_to(sx_mcp_port(m));
    CHECK(fd >= 0);
    static char out[65536];
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp", "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}", out,
               sizeof out) == 200);
    CHECK(strstr(out, "\"tasks_list\"") != NULL);
    sx_net_close(fd);
    sx_mcp_stop(m);
    CHECK(sx_mcp_start_at("all", 0, NULL, why, sizeof why) == NULL);
    CHECK(strcmp(why, "'all' is not an IPv4 address") == 0);
    CHECK(sx_mcp_start_at(NULL, 0, NULL, why, sizeof why) == NULL);
    CHECK(strcmp(why, "'' is not an IPv4 address") == 0);
}

typedef struct
{
    int opened;
    int closed_number;
    int quits;
} FakeDesk;

static int fake_open(void *ctx)
{
    FakeDesk *d = ctx;
    return 10 + d->opened++;
}

static int fake_close(void *ctx, int number)
{
    FakeDesk *d = ctx;
    d->closed_number = number;
    return (number == 10) ? 0 : -1;
}

static int fake_quit(void *ctx)
{
    FakeDesk *d = ctx;
    d->quits++;
    return 0;
}

static int fake_login(void *ctx, const char *user, const char *password, char *out, size_t outn)
{
    (void)ctx;
    (void)snprintf(out, outn, "user %s, %zu characters", user, strlen(password));
    return (strcmp(user, "GUEST") == 0) ? 0 : -1;
}

/* terminal_open, terminal_close and quit go to the program's host calls; without a host they
 * say they are not available. */
static void test_mcp_desktop_tools(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    const SxSock fd = connect_to(sx_mcp_port(m));
    static char out[65536];
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_open\",\"arguments\":{}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "not available") != NULL);

    FakeDesk d = {0, 0, 0};
    const SxMcpHost host = {.open_terminal = fake_open,
                            .close_terminal = fake_close,
                            .quit = fake_quit,
                            .login = fake_login,
                            .ctx = &d};
    sx_mcp_set_host(m, &host);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_open\",\"arguments\":{}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"10\"") != NULL && d.opened == 1);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"login\",\"arguments\":{\"user\":\"GUEST\",\"password\":\"abc\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "user GUEST, 3 characters") != NULL && strstr(out, "isError") == NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"lock\",\"arguments\":{}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "lock is not available") != NULL && strstr(out, "isError") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_close\",\"arguments\":{\"terminal\":10}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "\"text\":\"closed\"") != NULL && d.closed_number == 10);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"terminal_close\",\"arguments\":{\"terminal\":77}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "no such terminal") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"quit\",\"arguments\":{}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "quitting") != NULL && d.quits == 1);
    sx_net_close(fd);
    sx_mcp_stop(m);
}

typedef struct
{
    char path[128];
    char title[64];
    char row[64];
} FakeShots;

static int fake_screenshot(void *ctx, const char *path, const char *title, char *out, size_t outn)
{
    FakeShots *f = ctx;
    (void)snprintf(f->path, sizeof f->path, "%s", path);
    (void)snprintf(f->title, sizeof f->title, "%s", title);
    (void)snprintf(out, outn, "640x480 %s", path);
    return (strcmp(title, "No such") == 0) ? -1 : 0;
}

static int fake_menu_open(void *ctx, const char *row, char *out, size_t outn)
{
    FakeShots *f = ctx;
    (void)snprintf(f->row, sizeof f->row, "%s", row);
    (void)snprintf(out, outn, "opened %s", row);
    return 0;
}

static int fake_window_list(void *ctx, char *out, size_t outn)
{
    (void)ctx;
    (void)snprintf(out, outn, "1 TERM 1\n2 File browser\n");
    return 0;
}

/* screenshot, menu_open and window_list (the user guide's pictures, src/docs/plan-user-guide.md)
 * go to the program's host calls with their arguments; without a host they are not available. */
static void test_mcp_picture_tools(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    const SxSock fd = connect_to(sx_mcp_port(m));
    static char out[65536];
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"screenshot\",\"arguments\":{\"path\":\"/x/a.png\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "screenshot is not available") != NULL && strstr(out, "isError") != NULL);

    FakeShots f;
    memset(&f, 0, sizeof f);
    const SxMcpHost host = {.screenshot = fake_screenshot,
                            .menu_open = fake_menu_open,
                            .window_list = fake_window_list,
                            .ctx = &f};
    sx_mcp_set_host(m, &host);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"screenshot\",\"arguments\":{\"path\":\"/x/a.png\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "640x480 /x/a.png") != NULL && strstr(out, "isError") == NULL);
    CHECK(strcmp(f.path, "/x/a.png") == 0 && f.title[0] == '\0');
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"screenshot\",\"arguments\":{\"path\":\"/x/b.png\",\"window\":\"No such\"}}}",
               out, sizeof out) == 200);
    CHECK(strcmp(f.title, "No such") == 0 && strstr(out, "isError") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"screenshot\",\"arguments\":{}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "path is missing") != NULL && strstr(out, "isError") != NULL);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"menu_open\",\"arguments\":{\"row\":\"File browser\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "opened File browser") != NULL && strcmp(f.row, "File browser") == 0);
    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"window_list\",\"arguments\":{}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "2 File browser") != NULL);
    sx_net_close(fd);
    sx_mcp_stop(m);
}

/* help_search and help_show (help/sx_help.h) for scripts and agents: a short form finds the
 * command, words find it in the descriptions, the description comes with the carried-out line,
 * and an unknown or ambiguous name is an error that says so. */
static void test_mcp_help_tools(void)
{
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    const SxSock fd = connect_to(sx_mcp_port(m));
    CHECK(fd >= 0);
    static char out[262144];

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{}}", out,
               sizeof out) == 200);
    CHECK(strstr(out, "\"help_search\"") != NULL && strstr(out, "\"help_show\"") != NULL);

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"help_search\",\"arguments\":{\"query\":\"li-fi\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "LIST-FILES") != NULL && strstr(out, "\"isError\":true") == NULL);

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"help_search\",\"arguments\":{\"query\":\"passive state\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "ABORT") != NULL);

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"help_show\",\"arguments\":{\"name\":\"abort\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "ABORT") != NULL &&
          strstr(out, "Stops an RT-program by setting it in the passive state") != NULL);
    CHECK(strstr(out, "nd100x") == NULL && strstr(out, "lane") == NULL);

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"help_show\",\"arguments\":{\"name\":\"LIST-F\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "fits more than one command") != NULL &&
          strstr(out, "\"isError\":true") != NULL);

    memset(out, 0, sizeof out);
    CHECK(post(fd, "/mcp",
               "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":"
               "\"help_show\",\"arguments\":{\"name\":\"XYZZY\"}}}",
               out, sizeof out) == 200);
    CHECK(strstr(out, "no command is called XYZZY") != NULL &&
          strstr(out, "\"isError\":true") != NULL);

    sx_net_close(fd);
    sx_mcp_stop(m);
}

const TestCase mcp_tests[] = {
    {"mcp_help_tools", test_mcp_help_tools},
    {"mcp_picture_tools", test_mcp_picture_tools},
    {"mcp_desktop_tools", test_mcp_desktop_tools},
    {"mcp_protocol", test_mcp_protocol},
    {"mcp_terminal_tools", test_mcp_terminal_tools},
    {"mcp_read_new", test_mcp_read_new},
    {"mcp_keywait", test_mcp_keywait},
    {"mcp_send_bytes", test_mcp_send_bytes},
    {"console_wait_keys_until_whole_time", test_console_wait_keys_until_whole_time},
    {"mcp_port_taken", test_mcp_port_taken},
    {"mcp_start_at", test_mcp_start_at},
    {NULL, NULL},
};
