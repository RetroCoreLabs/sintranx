/*
 * sx_net.c - TCP sockets for sintranx on every host (sx_net.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "sx_net.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <SDL3/SDL.h>

#ifdef _WIN32
#define NATIVE(s) ((SOCKET)(s))
#else
#define NATIVE(s) ((int)(s))
#endif

/* Linux: no SIGPIPE per send. macOS has no MSG_NOSIGNAL; there SO_NOSIGPIPE is set on each
 * socket (no_sigpipe). Windows has no SIGPIPE. */
#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif

static void no_sigpipe(SxSock s)
{
#ifdef SO_NOSIGPIPE
    const int one = 1;
    (void)setsockopt(NATIVE(s), SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#else
    (void)s;
#endif
}

int sx_net_start(void)
{
#ifdef _WIN32
    static SDL_AtomicInt state; /* 0 not started, 1 started, 2 failed */
    static SDL_InitState once;
    if (SDL_ShouldInit(&once))
    {
        WSADATA d;
        SDL_SetAtomicInt(&state, (WSAStartup(MAKEWORD(2, 2), &d) == 0) ? 1 : 2);
        SDL_SetInitialized(&once, true);
    }
    return (SDL_GetAtomicInt(&state) == 1) ? 0 : -1;
#else
    return 0;
#endif
}

const char *sx_net_error_text(void)
{
    static _Thread_local char text[160];
#ifdef _WIN32
    const int e = WSAGetLastError();
    char sys[128] = "";
    (void)FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                         (DWORD)e, 0, sys, sizeof sys, NULL);
    size_t n = strlen(sys);
    while (n > 0 && (sys[n - 1] == '\r' || sys[n - 1] == '\n' || sys[n - 1] == '.'))
    {
        sys[--n] = '\0';
    }
    (void)snprintf(text, sizeof text, "%s (Winsock error %d)", (n > 0) ? sys : "error", e);
#else
    (void)snprintf(text, sizeof text, "%s", strerror(errno));
#endif
    return text;
}

SxSock sx_net_listen(const char *address, uint16_t port, char *why, size_t whyn)
{
    struct in_addr ip;
    if (sx_net_start() != 0)
    {
        (void)snprintf(why, whyn, "the socket layer did not start: %s", sx_net_error_text());
        return SX_SOCK_NONE;
    }
    if (address == NULL || inet_pton(AF_INET, address, &ip) != 1)
    {
        (void)snprintf(why, whyn, "'%s' is not an IPv4 address", (address != NULL) ? address : "");
        return SX_SOCK_NONE;
    }
    const SxSock s = (SxSock)socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0)
    {
        (void)snprintf(why, whyn, "%s:%u: %s", address, (unsigned)port, sx_net_error_text());
        return SX_SOCK_NONE;
    }
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr = ip;
    const int one = 1;
#ifdef _WIN32
    const int opt = SO_EXCLUSIVEADDRUSE; /* a port in use is refused (SO_REUSEADDR would share it) */
    const char *one_p = (const char *)&one;
#else
    const int opt = SO_REUSEADDR; /* a port left in TIME_WAIT by the last run can be taken again */
    const int *one_p = &one;
#endif
    if (setsockopt(NATIVE(s), SOL_SOCKET, opt, one_p, sizeof one) != 0 ||
        bind(NATIVE(s), (struct sockaddr *)&a, sizeof a) != 0 || listen(NATIVE(s), 8) != 0)
    {
        (void)snprintf(why, whyn, "%s:%u: %s", address, (unsigned)port, sx_net_error_text());
        sx_net_close(s);
        return SX_SOCK_NONE;
    }
    return s;
}

SxSock sx_net_accept(SxSock listener)
{
    const SxSock s = (SxSock)accept(NATIVE(listener), NULL, NULL);
    if (s >= 0)
    {
        no_sigpipe(s);
    }
    return (s >= 0) ? s : SX_SOCK_NONE;
}

SxSock sx_net_connect_loopback(uint16_t port)
{
    if (sx_net_start() != 0)
    {
        return SX_SOCK_NONE;
    }
    const SxSock s = (SxSock)socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0)
    {
        return SX_SOCK_NONE;
    }
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(NATIVE(s), (struct sockaddr *)&a, sizeof a) != 0)
    {
        sx_net_close(s);
        return SX_SOCK_NONE;
    }
    no_sigpipe(s);
    return s;
}

int sx_net_wait_input(SxSock s, int ms)
{
#ifdef _WIN32
    WSAPOLLFD p = {NATIVE(s), POLLIN, 0};
    const int r = WSAPoll(&p, 1, ms);
#else
    struct pollfd p = {NATIVE(s), POLLIN, 0};
    const int r = poll(&p, 1, ms);
#endif
    return (r > 0) ? 1 : (r == 0) ? 0 : -1;
}

ptrdiff_t sx_net_send(SxSock s, const void *p, size_t n)
{
#ifdef _WIN32
    const int len = (n > (size_t)INT32_MAX) ? INT32_MAX : (int)n;
    return (ptrdiff_t)send(NATIVE(s), (const char *)p, len, 0);
#else
    return (ptrdiff_t)send(NATIVE(s), p, n, SEND_FLAGS);
#endif
}

ptrdiff_t sx_net_recv(SxSock s, void *p, size_t n)
{
#ifdef _WIN32
    const int len = (n > (size_t)INT32_MAX) ? INT32_MAX : (int)n;
    return (ptrdiff_t)recv(NATIVE(s), (char *)p, len, 0);
#else
    return (ptrdiff_t)recv(NATIVE(s), p, n, 0);
#endif
}

void sx_net_shutdown(SxSock s)
{
#ifdef _WIN32
    (void)shutdown(NATIVE(s), SD_BOTH);
#else
    (void)shutdown(NATIVE(s), SHUT_RDWR);
#endif
}

void sx_net_close(SxSock s)
{
    if (s < 0)
    {
        return;
    }
#ifdef _WIN32
    (void)closesocket(NATIVE(s));
#else
    (void)close(NATIVE(s));
#endif
}

uint16_t sx_net_local_port(SxSock s)
{
    struct sockaddr_in a;
#ifdef _WIN32
    int n = (int)sizeof a;
#else
    socklen_t n = sizeof a;
#endif
    if (s < 0 || getsockname(NATIVE(s), (struct sockaddr *)&a, &n) != 0)
    {
        return 0;
    }
    return ntohs(a.sin_port);
}
