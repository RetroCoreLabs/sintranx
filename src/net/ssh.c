/*
 * ssh.c - the ssh server (see ssh.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * A connection's thread does all its ssh work, without ever blocking on the network: the session
 * is non-blocking, and the thread waits for its socket and for a byte in its wake pipe, which the
 * terminal line writes when it has text. What a client has not read stays in the line's buffer:
 * nothing is given to libssh while bytes given before are unsent, or beyond the channel's window.
 * What a client sends and nobody reads stays in the channel, whose window then closes.
 *
 * Sockets are POSIX, as mcp.c's; the Windows build needs its own small part here (not built yet).
 */
#include "ssh.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <SDL3/SDL.h>
#include <libssh/callbacks.h>
#include <libssh/libssh.h>
#include <libssh/server.h>

#include "line.h"
#include "ssh_guard.h"
#include "ssh_key.h"
#include "xterm_keys.h"

/* Modern algorithms only (src/docs/ssh-server.md). */
#define KEX_LIST                                                                               \
    "mlkem768x25519-sha256,sntrup761x25519-sha512,sntrup761x25519-sha512@openssh.com,"         \
    "curve25519-sha256,curve25519-sha256@libssh.org"
#define CIPHER_LIST "chacha20-poly1305@openssh.com,aes256-gcm@openssh.com,aes128-gcm@openssh.com"
#define MAC_LIST    "hmac-sha2-256-etm@openssh.com,hmac-sha2-512-etm@openssh.com"

#define LOGIN_MS     60000u /* from connecting to the log-in */
#define SHELL_MS     30000u /* from the log-in to the request of a shell */
#define TRIES_ONE    3      /* passwords tried over one connection */
#define CLOSE_MS     2000u  /* the last text and the close go out within this */
#define GOODBYE_MS   10000u /* the client's own end after ours */
#define TEXT_PIECE   8192
#define ROUNDS       8 /* pieces sent before what the client typed is looked at again */
#define PASSWORD_MAX 512    /* longer texts are wrong */

typedef struct Conn
{
    SxSsh *srv;
    struct Conn *next;
    ssh_session ses;
    ssh_event ev;
    ssh_channel ch;
    struct ssh_server_callbacks_struct server_cb;
    struct ssh_channel_callbacks_struct channel_cb;
    int fd;
    int wake[2]; /* a byte in it: something to do */
    SDL_AtomicInt woken;
    char addr[64];
    int tries;
    bool logged_in;
    bool eof;
    bool shell_wanted;
    bool has_term;
    char term[64];
    char user[SX_LOGIN_USER_MAX];
    uint32_t login; /* the log-in session; 0 none */
    SxLine *line;
    uint64_t last_input_ms;
    char out[TEXT_PIECE]; /* taken from the line, not sent yet */
    size_t out_at;
    size_t out_n;
    uint64_t moved; /* bytes given to the channel so far */
    bool more; /* there is more to send now */
    uint8_t rest[TEXT_PIECE]; /* read from the channel, not taken by the line yet */
    size_t rest_at;
    size_t rest_n;
} Conn;

struct SxSsh
{
    SxSshHost host;
    SxSshGuard *guard;
    ssh_bind bind;
    int listen_fd;
    int stop_pipe[2];
    unsigned port;
    char print[128];
    int task_id;
    SDL_Thread *accept_thread;
    const char *farewell; /* set before stopping: for the clients; NULL none */
    SDL_AtomicInt stopping;

    SDL_Mutex *lock; /* the connections */
    SDL_Condition *ended;
    Conn *first;

    uint64_t refused_said_ms; /* the accept thread only: the last line about refusals */
    unsigned refused;
};

/* ---- options ---- */

static int port_number(const char *text, unsigned *out)
{
    char *end = NULL;
    errno = 0;
    const unsigned long v = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || v == 0 || v > 65535ul)
    {
        return -1;
    }
    *out = (unsigned)v;
    return 0;
}

int sx_ssh_options(int argc, char *const argv[], SxSshOptions *out, char *why, size_t whyn)
{
    if (out == NULL || why == NULL || whyn == 0 || argv == NULL)
    {
        return -1;
    }
    why[0] = '\0';
    out->on = false;
    out->port_set = false;
    out->address_set = false;
    out->port = SX_SSH_PORT;
    (void)snprintf(out->address, sizeof out->address, "%s", SX_SSH_ADDRESS);
    for (int i = 1; i < argc; i++)
    {
        const bool port = (strcmp(argv[i], "--ssh-port") == 0);
        const bool address = (strcmp(argv[i], "--ssh-address") == 0);
        if (strcmp(argv[i], "--ssh") == 0)
        {
            out->on = true;
        }
        if (!port && !address)
        {
            continue;
        }
        const char *value = (i + 1 < argc) ? argv[i + 1] : "";
        if (port && port_number(value, &out->port) != 0)
        {
            (void)snprintf(why, whyn, "--ssh-port: '%s' is not a port (1 to 65535)", value);
            return -1;
        }
        if (address && (value[0] == '\0' || strlen(value) >= sizeof out->address))
        {
            (void)snprintf(why, whyn, "--ssh-address: no address");
            return -1;
        }
        if (address)
        {
            (void)snprintf(out->address, sizeof out->address, "%s", value);
        }
        out->port_set = out->port_set || port;
        out->address_set = out->address_set || address;
        out->on = true;
        i++;
    }
    return 0;
}

int sx_ssh_options_merge(const SxSshOptions *given, const char *port, const char *address,
                         SxSshOptions *out, char *why, size_t whyn)
{
    if (given == NULL || out == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    *out = *given;
    if (!given->port_set)
    {
        out->port = SX_SSH_PORT;
        if (port != NULL && port_number(port, &out->port) != 0)
        {
            (void)snprintf(why, whyn, "the port parameter \"%s\" is not a port (1 to 65535)",
                           port);
            return -1;
        }
    }
    if (!given->address_set)
    {
        const char *a = (address != NULL && address[0] != '\0') ? address : SX_SSH_ADDRESS;
        (void)snprintf(out->address, sizeof out->address, "%s", a);
    }
    return 0;
}

/* ---- waking a connection's thread ---- */

/* Any thread, also the kernel thread: writes at most one byte, never waits. */
static void wake_conn(void *ctx)
{
    Conn *c = ctx;
    if (SDL_CompareAndSwapAtomicInt(&c->woken, 0, 1))
    {
        (void)!write(c->wake[1], "", 1); /* a full pipe is a wake already */
    }
}

static int on_wake(socket_t fd, int revents, void *userdata)
{
    Conn *c = userdata;
    char buf[16];
    (void)revents;
    (void)!read(fd, buf, sizeof buf);
    SDL_SetAtomicInt(&c->woken, 0);
    return SSH_OK;
}

/* ---- log-in ---- */

static const char *answer_text(SxSshAnswer a)
{
    switch (a)
    {
    case SX_SSH_WRONG:
        return "wrong password";
    case SX_SSH_NO_USER:
        return "no such user";
    case SX_SSH_NO_PASSWORD:
        return "the user has no password, which is not enough over the network";
    case SX_SSH_WORD_ONLY:
        return "the user has only the 16-bit SINTRAN word; a password must be chosen on the "
               "desktop first";
    default:
        return "the password could not be checked";
    }
}

/* Wait out the delay of a try. Returns false when the server stops. */
static bool wait_delay(Conn *c, uint32_t ms)
{
    const uint64_t end = SDL_GetTicks() + ms;
    for (uint64_t now = SDL_GetTicks(); now < end; now = SDL_GetTicks())
    {
        if (SDL_GetAtomicInt(&c->srv->stopping) != 0)
        {
            return false;
        }
        /* The client's socket is looked at too: a try whose client has gone is over. */
        struct pollfd p = {.fd = c->fd, .events = 0};
        if (poll(&p, 1, (int)((end - now < 200u) ? end - now : 200u)) > 0)
        {
            return false;
        }
    }
    return SDL_GetAtomicInt(&c->srv->stopping) == 0;
}

/* The check. A name or text that cannot be right goes through it as well, so it takes as long. */
static SxSshAnswer check(Conn *c, const char *user, const char *text)
{
    const SxSshHost *h = &c->srv->host;
    const bool fits = user[0] != '\0' && strlen(user) < sizeof c->user;
    if (h->check == NULL)
    {
        return SX_SSH_CANNOT;
    }
    const bool short_enough = strlen(text) < PASSWORD_MAX;
    const SxSshAnswer a = h->check(h->ctx, fits ? user : "?", short_enough ? text : "");
    if (!fits)
    {
        return SX_SSH_NO_USER;
    }
    return (!short_enough && a != SX_SSH_NO_USER && a != SX_SSH_CANNOT) ? SX_SSH_WRONG : a;
}

/* The user's name as USERS.JSON has it: SINTRAN user names are in capital letters. */
static void note_user(Conn *c, const char *user)
{
    size_t i = 0;
    for (; user[i] != '\0' && i + 1 < sizeof c->user; i++)
    {
        c->user[i] = (user[i] >= 'a' && user[i] <= 'z') ? (char)(user[i] - 32) : user[i];
    }
    c->user[i] = '\0';
}

static int on_password(ssh_session ses, const char *user, const char *password, void *userdata)
{
    Conn *c = userdata;
    (void)ses;
    if (c->logged_in || user == NULL || password == NULL || c->tries >= TRIES_ONE)
    {
        return SSH_AUTH_DENIED;
    }
    c->tries++;
    const uint32_t delay = sx_ssh_guard_try(c->srv->guard, c->addr, user, SDL_GetTicks());
    const SxSshAnswer a = check(c, user, password);
    /* The wait comes after the check, also before a yes: a yes that came sooner than a no would
     * tell the next connection without the wait. */
    if (!wait_delay(c, delay))
    {
        return SSH_AUTH_DENIED;
    }
    if (a != SX_SSH_RIGHT)
    {
        /* A name that is no user's may be a password typed in the wrong place: not logged. */
        SDL_Log("ssh: log-in refused from %s, user %s: %s", c->addr,
                (a == SX_SSH_NO_USER || a == SX_SSH_CANNOT) ? "(not logged)" : user,
                (c->srv->host.check == NULL) ? "sintranx has no password check yet, so nobody is "
                                               "let in over the network"
                                             : answer_text(a));
        return SSH_AUTH_DENIED;
    }
    char why[128] = "";
    note_user(c, user);
    c->login = sx_login_start(c->srv->host.logins, c->user, SX_LOGIN_SSH, why, sizeof why);
    if (c->login == 0)
    {
        SDL_Log("ssh: log-in refused from %s, user %s: %s", c->addr, c->user, why);
        return SSH_AUTH_DENIED;
    }
    c->logged_in = true;
    sx_ssh_guard_logged_in(c->srv->guard, c->addr, user);
    SDL_Log("ssh: %s logged in from %s, log-in session %u", c->user, c->addr, (unsigned)c->login);
    return SSH_AUTH_SUCCESS;
}

/* ---- the channel ---- */

static int on_pty(ssh_session ses, ssh_channel ch, const char *term, int w, int h, int pw, int ph,
                  void *userdata)
{
    Conn *c = userdata;
    (void)ses, (void)ch, (void)w, (void)h, (void)pw, (void)ph;
    if (c->has_term || c->shell_wanted)
    {
        return -1;
    }
    c->has_term = true;
    (void)snprintf(c->term, sizeof c->term, "%s", (term != NULL) ? term : "");
    return 0;
}

/* A SINTRAN terminal has one size (80 x 25, console.h); the client's window may be any. */
static int on_window(ssh_session ses, ssh_channel ch, int w, int h, int pw, int ph, void *userdata)
{
    (void)ses, (void)ch, (void)w, (void)h, (void)pw, (void)ph, (void)userdata;
    return 0;
}

static int on_shell(ssh_session ses, ssh_channel ch, void *userdata)
{
    Conn *c = userdata;
    (void)ses, (void)ch;
    if (c->shell_wanted)
    {
        return -1;
    }
    c->shell_wanted = true;
    return 0;
}

/* One channel a connection, and only for a terminal. */
static ssh_channel on_channel(ssh_session ses, void *userdata)
{
    Conn *c = userdata;
    if (!c->logged_in || c->ch != NULL)
    {
        return NULL;
    }
    c->ch = ssh_channel_new(ses);
    if (c->ch != NULL)
    {
        c->channel_cb.userdata = c;
        c->channel_cb.channel_pty_request_function = on_pty;
        c->channel_cb.channel_pty_window_change_function = on_window;
        c->channel_cb.channel_shell_request_function = on_shell;
        ssh_callbacks_init(&c->channel_cb);
        (void)ssh_set_channel_callbacks(c->ch, &c->channel_cb);
    }
    return c->ch;
}

static bool gone(const Conn *c)
{
    return (ssh_get_status(c->ses) & (SSH_CLOSED | SSH_CLOSED_ERROR)) != 0 ||
           (c->ch != NULL && ssh_channel_is_closed(c->ch));
}

/* Client to terminal. */
static void pump_in(Conn *c)
{
    for (;;)
    {
        if (c->rest_at == c->rest_n)
        {
            const int n = ssh_channel_read_nonblocking(c->ch, c->rest, sizeof c->rest, 0);
            if (n <= 0)
            {
                break;
            }
            c->rest_at = 0;
            c->rest_n = (size_t)n;
            c->last_input_ms = SDL_GetTicks();
        }
        const size_t took = sx_line_put(c->line, c->rest + c->rest_at, c->rest_n - c->rest_at);
        c->rest_at += took;
        if (took == 0)
        {
            return;
        }
    }
    if (!c->eof && ssh_channel_is_eof(c->ch))
    {
        c->eof = true;
        sx_line_eof(c->line);
    }
    if (c->last_input_ms != 0 && SDL_GetTicks() - c->last_input_ms >= SX_XTERM_ESC_MS)
    {
        c->last_input_ms = 0;
        sx_line_idle(c->line);
    }
}

/* Terminal to client. Returns false when there may be more that cannot go now. */
static bool pump_out(Conn *c)
{
    c->more = false;
    for (int round = 0; round < ROUNDS; round++)
    {
        if ((ssh_get_status(c->ses) & SSH_WRITE_PENDING) != 0)
        {
            return false;
        }
        const uint32_t window = ssh_channel_window_size(c->ch);
        if (window == 0)
        {
            return false;
        }
        if (c->out_at == c->out_n)
        {
            c->out_at = 0;
            c->out_n = sx_line_take(c->line, c->out, sizeof c->out);
        }
        const size_t left = c->out_n - c->out_at;
        if (left == 0)
        {
            return true;
        }
        const int n = ssh_channel_write(c->ch, c->out + c->out_at,
                                        (left < window) ? (uint32_t)left : window);
        if (n <= 0)
        {
            return false; /* new keys are being agreed on, or the session is ending */
        }
        c->out_at += (size_t)n;
        c->moved += (uint64_t)n;
    }
    c->more = true;
    return false;
}

/* ---- a connection's thread ---- */

static bool stopping(const Conn *c)
{
    return SDL_GetAtomicInt(&c->srv->stopping) != 0;
}

/* Agree on keys, within the log-in's time. */
static bool key_exchange(Conn *c, uint64_t deadline)
{
    for (;;)
    {
        const int rc = ssh_handle_key_exchange(c->ses);
        if (rc == SSH_OK)
        {
            return true;
        }
        if (rc != SSH_AGAIN || stopping(c) || SDL_GetTicks() >= deadline)
        {
            return false;
        }
        struct pollfd p[2] = {{.fd = c->fd, .events = POLLIN},
                              {.fd = c->wake[0], .events = POLLIN}};
        (void)poll(p, 2, 100);
    }
}

/* Serve the connection until it has a shell to run; false: it ended or ran out of time. */
static bool log_in(Conn *c, uint64_t deadline)
{
    while (!c->shell_wanted)
    {
        if (stopping(c) || SDL_GetTicks() >= deadline || (!c->logged_in && c->tries >= TRIES_ONE))
        {
            return false;
        }
        const bool before = c->logged_in;
        if (ssh_event_dopoll(c->ev, 250) == SSH_ERROR || gone(c))
        {
            return false;
        }
        if (!before && c->logged_in)
        {
            deadline = SDL_GetTicks() + SHELL_MS;
        }
    }
    return true;
}

static void run_terminal(Conn *c)
{
    const SxLineStart start = {.runner = c->srv->host.runner,
                               .tasks = c->srv->host.tasks,
                               .user = c->user,
                               .login = c->login,
                               .from = c->addr,
                               .term = c->has_term ? c->term : NULL,
                               .wake = wake_conn,
                               .ctx = c};
    char why[256];
    c->line = sx_line_open(&start, why, sizeof why);
    if (c->line == NULL)
    {
        SDL_Log("ssh: no terminal for %s: %s", c->user, why);
        return;
    }
    uint64_t end_by = 0; /* the shell has ended: the last text goes out until then */
    while (!gone(c) && !stopping(c))
    {
        pump_in(c);
        /* Before the pump: its text is all there. */
        const bool finished = sx_line_finished(c->line);
        const uint64_t before = c->moved;
        const bool sent = pump_out(c);
        if (sx_line_overrun(c->line))
        {
            SDL_Log("ssh: the line of %s is hung up: the client does not read", c->user);
            return;
        }
        if (finished)
        {
            if (end_by == 0 || c->moved != before)
            {
                end_by = SDL_GetTicks() + CLOSE_MS; /* the client still reads */
            }
            if (sent || SDL_GetTicks() >= end_by)
            {
                return;
            }
        }
        /* An ESC that may be the ESCAPE key is looked at soon; keys that wait for room also. */
        const bool soon = c->last_input_ms != 0 || c->rest_at != c->rest_n || finished;
        const int wait = c->more ? 0 : soon ? (int)SX_XTERM_ESC_MS / 2 : 1000;
        if (ssh_event_dopoll(c->ev, wait) == SSH_ERROR)
        {
            return;
        }
    }
}

/* Whether the end of the line may still take its time: always, except at a stop with no text for
 * the clients (sx_ssh_stop), which ends every line at once. A shutdown with a text ends each line
 * in order, as a log-out does. */
static bool orderly_end(const Conn *c)
{
    return !stopping(c) || c->srv->farewell != NULL;
}

/* Let what was written go out, within the time. */
static void flush_out(Conn *c)
{
    const uint64_t end = SDL_GetTicks() + CLOSE_MS;
    while ((ssh_get_status(c->ses) & (SSH_WRITE_PENDING | SSH_CLOSED | SSH_CLOSED_ERROR)) ==
               SSH_WRITE_PENDING &&
           SDL_GetTicks() < end && orderly_end(c))
    {
        if (ssh_event_dopoll(c->ev, 50) == SSH_ERROR)
        {
            return;
        }
    }
}

/* At a shutdown: the text for the client, before its line ends. A client that does not read does
 * not get it. */
static void say_farewell(Conn *c)
{
    if (!stopping(c) || c->srv->farewell == NULL || gone(c))
    {
        return;
    }
    (void)ssh_channel_write(c->ch, c->srv->farewell, (uint32_t)strlen(c->srv->farewell));
    flush_out(c);
}

/* Until the client has ended the connection, within the time. Ended from this side while bytes of
 * the client are on their way, the connection is reset, and the client can lose the last text and
 * the exit status: it then ends with code 255. The same at a shutdown with a text (BUGS S52): not
 * waiting there, free_ssh sent the disconnect right after the channel close, and a client that read
 * the close and the disconnect together, or was reset, ended with code 255. */
static void wait_client(Conn *c)
{
    const uint64_t end = SDL_GetTicks() + GOODBYE_MS;
    while ((ssh_get_status(c->ses) & (SSH_CLOSED | SSH_CLOSED_ERROR)) == 0 &&
           SDL_GetTicks() < end && orderly_end(c))
    {
        if (ssh_event_dopoll(c->ev, 1000) == SSH_ERROR)
        {
            return;
        }
    }
}

/* Say good-bye in the ssh way, if anybody is there. */
static void end_channel(Conn *c)
{
    if (c->ch == NULL || gone(c))
    {
        return;
    }
    (void)ssh_channel_request_send_exit_status(c->ch, 0);
    (void)ssh_channel_send_eof(c->ch);
    (void)ssh_channel_close(c->ch);
    flush_out(c);
    wait_client(c);
}

static void serve(Conn *c)
{
    const uint64_t deadline = SDL_GetTicks() + LOGIN_MS;
    ssh_set_blocking(c->ses, 0);
    c->server_cb.userdata = c;
    c->server_cb.auth_password_function = on_password;
    c->server_cb.channel_open_request_session_function = on_channel;
    ssh_callbacks_init(&c->server_cb);
    ssh_set_auth_methods(c->ses, SSH_AUTH_METHOD_PASSWORD);
    if (ssh_set_server_callbacks(c->ses, &c->server_cb) != SSH_OK || !key_exchange(c, deadline))
    {
        return;
    }
    c->ev = ssh_event_new();
    if (c->ev == NULL || ssh_event_add_session(c->ev, c->ses) != SSH_OK ||
        ssh_event_add_fd(c->ev, c->wake[0], POLLIN, on_wake, c) != SSH_OK)
    {
        return;
    }
    if (log_in(c, deadline))
    {
        run_terminal(c);
        say_farewell(c);
        sx_line_close(c->line);
        c->line = NULL;
        end_channel(c);
    }
}

/* What is libssh's. */
static void free_ssh(Conn *c)
{
    if (c->ev != NULL)
    {
        (void)ssh_event_remove_fd(c->ev, c->wake[0]); /* ssh_event_free leaves it */
        ssh_event_free(c->ev); /* takes the session out of it first */
    }
    if (c->ses != NULL)
    {
        ssh_disconnect(c->ses);
        ssh_free(c->ses); /* its channel and its socket with it */
    }
}

/* The rest. */
static void free_conn(Conn *c)
{
    for (int i = 0; i < 2; i++)
    {
        if (c->wake[i] >= 0)
        {
            (void)close(c->wake[i]);
        }
    }
    SDL_free(c);
}

static int SDLCALL conn_thread(void *arg)
{
    Conn *c = arg;
    SxSsh *s = c->srv;
    serve(c);
    if (c->login != 0)
    {
        /* Its terminal has ended, so nothing is in it. */
        (void)sx_login_set_ending(s->host.logins, c->login);
        if (sx_login_end(s->host.logins, c->login) != 0)
        {
            SDL_Log("ssh: log-in session %u could not be ended", (unsigned)c->login);
        }
        SDL_Log("ssh: %s from %s logged out", c->user, c->addr);
    }
    free_ssh(c);
    sx_ssh_guard_leave(s->guard, c->addr, !c->logged_in);
    SDL_LockMutex(s->lock);
    Conn **link = &s->first;
    while (*link != c)
    {
        link = &(*link)->next;
    }
    *link = c->next;
    free_conn(c); /* under the lock: sx_ssh_stop wakes the ones in the list */
    SDL_BroadcastCondition(s->ended);
    SDL_UnlockMutex(s->lock); /* after it the server may be freed */
    return 0;
}

/* ---- taking connections ---- */

static void refused_connection(SxSsh *s, const char *addr)
{
    s->refused++;
    const uint64_t now = SDL_GetTicks();
    if (s->refused_said_ms == 0 || now - s->refused_said_ms >= 10000u)
    {
        SDL_Log("ssh: %u connections refused, too many at once; the last from %s", s->refused,
                addr);
        s->refused = 0;
        s->refused_said_ms = now;
    }
}

/* Dead clients are found by TCP, also while the line is quiet. */
static void socket_settings(int fd)
{
    const int on = 1;
    const int idle = 60;
    const int every = 15;
    const int count = 4;
    (void)setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
#ifdef TCP_KEEPIDLE
    (void)setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
#endif
#ifdef TCP_KEEPINTVL
    (void)setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &every, sizeof every);
    (void)setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof count);
#endif
    (void)idle, (void)every, (void)count;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
}

/* A connection that the guard took. On failure it gives everything back. */
static void start_conn(SxSsh *s, int fd, const char *addr)
{
    Conn *c = SDL_calloc(1, sizeof *c);
    if (c == NULL)
    {
        (void)close(fd);
        sx_ssh_guard_leave(s->guard, addr, 1);
        return;
    }
    c->srv = s;
    c->fd = fd;
    (void)snprintf(c->addr, sizeof c->addr, "%s", addr);
    c->wake[0] = -1;
    c->wake[1] = -1;
    c->ses = ssh_new();
    bool ok = c->ses != NULL && pipe(c->wake) == 0;
    for (int i = 0; i < 2 && ok; i++)
    {
        (void)fcntl(c->wake[i], F_SETFL, O_NONBLOCK);
        (void)fcntl(c->wake[i], F_SETFD, FD_CLOEXEC);
    }
    const bool no = false;
    ok = ok && ssh_options_set(c->ses, SSH_OPTIONS_PROCESS_CONFIG, &no) == SSH_OK;
    if (!ok || ssh_bind_accept_fd(s->bind, c->ses, fd) != SSH_OK)
    {
        SDL_Log("ssh: a connection from %s could not be served: %s", addr,
                ok ? ssh_get_error(s->bind) : "out of memory");
        if (c->ses == NULL || ssh_get_fd(c->ses) != fd)
        {
            (void)close(fd); /* the session did not get it, so does not close it */
        }
        sx_ssh_guard_leave(s->guard, addr, 1);
        free_ssh(c);
        free_conn(c);
        return;
    }
    SDL_LockMutex(s->lock);
    c->next = s->first;
    s->first = c;
    SDL_Thread *t = SDL_CreateThread(conn_thread, "ssh connection", c);
    if (t == NULL)
    {
        s->first = c->next;
    }
    SDL_UnlockMutex(s->lock);
    if (t == NULL)
    {
        sx_ssh_guard_leave(s->guard, addr, 1);
        free_ssh(c);
        free_conn(c);
        return;
    }
    SDL_DetachThread(t);
}

static int SDLCALL accept_thread(void *arg)
{
    SxSsh *s = arg;
    for (;;)
    {
        struct pollfd p[2] = {{.fd = s->listen_fd, .events = POLLIN},
                              {.fd = s->stop_pipe[0], .events = POLLIN}};
        if (poll(p, 2, -1) < 0 && errno != EINTR)
        {
            SDL_Log("ssh: poll: %s", strerror(errno));
            return -1;
        }
        if (p[1].revents != 0)
        {
            return 0;
        }
        if ((p[0].revents & POLLIN) == 0)
        {
            continue;
        }
        struct sockaddr_storage sa;
        socklen_t n = sizeof sa;
        const int fd = accept(s->listen_fd, (struct sockaddr *)&sa, &n);
        if (fd < 0)
        {
            /* Out of descriptors, or the client went: not to be tried again at once. */
            (void)poll(&p[1], 1, 100);
            continue;
        }
        char addr[64] = "";
        if (getnameinfo((struct sockaddr *)&sa, n, addr, sizeof addr, NULL, 0, NI_NUMERICHOST) != 0)
        {
            (void)snprintf(addr, sizeof addr, "?");
        }
        if (sx_ssh_guard_connect(s->guard, addr) != 0)
        {
            (void)close(fd);
            refused_connection(s, addr);
            continue;
        }
        socket_settings(fd);
        start_conn(s, fd, addr);
    }
}

/* ---- start and stop ---- */

static int set_text(SxSsh *s, enum ssh_bind_options_e what, const char *value)
{
    return ssh_bind_options_set(s->bind, what, value);
}

int sx_ssh_port_problem(unsigned port, const char *address, char *why, size_t whyn)
{
    struct addrinfo hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM,
                             .ai_flags = AI_NUMERICSERV | AI_PASSIVE};
    struct addrinfo *list = NULL;
    char service[16];
    (void)snprintf(service, sizeof service, "%u", port);
    if (address == NULL || getaddrinfo(address, service, &hints, &list) != 0 || list == NULL)
    {
        (void)snprintf(why, whyn, "%s is not an address of this machine",
                       (address != NULL) ? address : "(none)");
        return -1;
    }
    const int fd = socket(list->ai_family, list->ai_socktype, list->ai_protocol);
    int err = (fd < 0) ? errno : 0;
    if (fd >= 0)
    {
        const int one = 1; /* as the ssh library sets it */
        (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        err = (bind(fd, list->ai_addr, list->ai_addrlen) != 0) ? errno : 0;
        (void)close(fd);
    }
    freeaddrinfo(list);
    if (err == 0)
    {
        return 0;
    }
    if (err == EADDRINUSE)
    {
        (void)snprintf(why, whyn, "another program already uses port %u on %s", port, address);
    }
    else if (err == EACCES || err == EPERM)
    {
        (void)snprintf(why, whyn,
                       "port %u on %s needs extra rights: on Linux a port below 1024 may only be "
                       "opened by root or a program given the right to (CAP_NET_BIND_SERVICE); "
                       "choose a port of 1024 or above, such as 2222",
                       port, address);
    }
    else if (err == EADDRNOTAVAIL)
    {
        (void)snprintf(why, whyn, "%s is not an address of this machine", address);
    }
    else
    {
        (void)snprintf(why, whyn, "port %u on %s cannot be opened: %s", port, address,
                       strerror(err));
    }
    return -1;
}

/* Bind and listen. */
static int listen_on(SxSsh *s, const SxSshOptions *opt, const char *key, char *why, size_t whyn)
{
    const bool no = false;
    const unsigned port = opt->port;
    s->bind = ssh_bind_new();
    if (s->bind == NULL ||
        ssh_bind_options_set(s->bind, SSH_BIND_OPTIONS_PROCESS_CONFIG, &no) != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_BINDADDR, opt->address) != SSH_OK ||
        ssh_bind_options_set(s->bind, SSH_BIND_OPTIONS_BINDPORT, &port) != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_HOSTKEY, key) != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_BANNER, "sintranx") != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_KEY_EXCHANGE, KEX_LIST) != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_HOSTKEY_ALGORITHMS, "ssh-ed25519") != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_CIPHERS_C_S, CIPHER_LIST) != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_CIPHERS_S_C, CIPHER_LIST) != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_HMAC_C_S, MAC_LIST) != SSH_OK ||
        set_text(s, SSH_BIND_OPTIONS_HMAC_S_C, MAC_LIST) != SSH_OK)
    {
        (void)snprintf(why, whyn, "the ssh library refused the settings: %s",
                       (s->bind != NULL) ? ssh_get_error(s->bind) : "out of memory");
        return -1;
    }
    if (ssh_bind_listen(s->bind) != SSH_OK)
    {
        /* The plain reason when a test bind finds it; else the ssh library's words. */
        if (sx_ssh_port_problem(opt->port, opt->address, why, whyn) == 0)
        {
            (void)snprintf(why, whyn, "port %u on %s: %s", opt->port, opt->address,
                           ssh_get_error(s->bind));
        }
        return -1;
    }
    s->listen_fd = ssh_bind_get_fd(s->bind);
    (void)fcntl(s->listen_fd, F_SETFD, FD_CLOEXEC);
    (void)fcntl(s->listen_fd, F_SETFL, O_NONBLOCK); /* a client that went before the accept */
    struct sockaddr_storage sa;
    socklen_t n = sizeof sa;
    char text[16] = "";
    if (getsockname(s->listen_fd, (struct sockaddr *)&sa, &n) == 0 &&
        getnameinfo((struct sockaddr *)&sa, n, NULL, 0, text, sizeof text, NI_NUMERICSERV) == 0)
    {
        (void)port_number(text, &s->port);
    }
    return 0;
}

static void free_server(SxSsh *s)
{
    if (s->bind != NULL)
    {
        ssh_bind_free(s->bind); /* closes the listening socket */
    }
    for (int i = 0; i < 2; i++)
    {
        if (s->stop_pipe[i] >= 0)
        {
            (void)close(s->stop_pipe[i]);
        }
    }
    (void)sx_tasks_remove(s->host.tasks, s->task_id); /* -1: it had none */
    SDL_DestroyCondition(s->ended);
    SDL_DestroyMutex(s->lock);
    sx_ssh_guard_destroy(s->guard);
    SDL_free(s);
    (void)ssh_finalize();
}

SxSsh *sx_ssh_start(const SxSshOptions *opt, const SxSshHost *host, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return NULL;
    }
    why[0] = '\0';
    if (opt == NULL || host == NULL || host->runner == NULL || host->logins == NULL)
    {
        (void)snprintf(why, whyn, "no SINTRAN core to log in to");
        return NULL;
    }
    SxSsh *s = SDL_calloc(1, sizeof *s);
    if (s == NULL || ssh_init() != SSH_OK)
    {
        (void)snprintf(why, whyn, "the ssh library did not start");
        SDL_free(s);
        return NULL;
    }
    s->host = *host;
    s->listen_fd = -1;
    s->stop_pipe[0] = -1;
    s->stop_pipe[1] = -1;
    s->task_id = -1;
    s->guard = sx_ssh_guard_create();
    s->lock = SDL_CreateMutex();
    s->ended = SDL_CreateCondition();
    char key[1100];
    if (s->guard == NULL || s->lock == NULL || s->ended == NULL || pipe(s->stop_pipe) != 0)
    {
        (void)snprintf(why, whyn, "out of memory");
        free_server(s);
        return NULL;
    }
    if (sx_ssh_key(host->key_dir, key, sizeof key, s->print, sizeof s->print, why, whyn) != 0 ||
        listen_on(s, opt, key, why, whyn) != 0)
    {
        free_server(s);
        return NULL;
    }
    /* No row of its own in the task list: the service manager has it, in the service group,
     * there also while the server is stopped (services.h). Its lines add their own rows. */
    s->accept_thread = SDL_CreateThread(accept_thread, "ssh server", s);
    if (s->accept_thread == NULL)
    {
        (void)snprintf(why, whyn, "no thread for the ssh server");
        free_server(s);
        return NULL;
    }
    SDL_Log("ssh: listening on %s port %u, host key %s", opt->address, s->port, s->print);
    if (host->check == NULL)
    {
        SDL_Log("ssh: sintranx has no password check yet: every log-in is refused");
    }
    return s;
}

void sx_ssh_stop(SxSsh *s)
{
    sx_ssh_shut_down(s, NULL);
}

void sx_ssh_shut_down(SxSsh *s, const char *text)
{
    if (s == NULL)
    {
        return;
    }
    s->farewell = text;
    SDL_SetAtomicInt(&s->stopping, 1);
    (void)!write(s->stop_pipe[1], "", 1);
    SDL_WaitThread(s->accept_thread, NULL);
    (void)close(s->listen_fd); /* connections that wait are refused now, not when all have ended */
    ssh_bind_set_fd(s->bind, SSH_INVALID_SOCKET);
    SDL_LockMutex(s->lock);
    for (Conn *c = s->first; c != NULL; c = c->next)
    {
        wake_conn(c);
    }
    while (s->first != NULL)
    {
        SDL_WaitCondition(s->ended, s->lock);
    }
    SDL_UnlockMutex(s->lock);
    free_server(s);
}

unsigned sx_ssh_port(const SxSsh *s)
{
    return (s != NULL) ? s->port : 0;
}

const char *sx_ssh_fingerprint(const SxSsh *s)
{
    return (s != NULL) ? s->print : "";
}
