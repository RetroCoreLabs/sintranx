/*
 * sx_net.h - TCP sockets for sintranx on every host: BSD sockets on Linux and macOS, Winsock on
 * Windows.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Only what sintranx's own servers and tests use: a listening socket on an IPv4 address, accept,
 * connect, send, receive, a wait for input, shut down and close. The differences it hides:
 *
 *   - a socket is an int on POSIX and a SOCKET (an unsigned pointer-sized number) on Windows.
 *     SxSock is a signed pointer-sized number on both, so "< 0" still means "no socket";
 *   - Winsock must be started (WSAStartup) before the first socket call: sx_net_start does it
 *     once a process, and every function here calls it;
 *   - a socket is closed with closesocket() on Windows and its errors are in WSAGetLastError(),
 *     not errno: sx_net_error_text gives the text of the last one;
 *   - a send to a closed peer raises SIGPIPE on POSIX: MSG_NOSIGNAL on Linux, SO_NOSIGPIPE on the
 *     socket on macOS, nothing on Windows (it has no SIGPIPE);
 *   - SO_REUSEADDR on Windows lets a second program take a port that is in use; there
 *     SO_EXCLUSIVEADDRUSE is set instead, so a taken port is refused, as on Linux.
 */
#ifndef SX_NET_H
#define SX_NET_H

#include <stddef.h>
#include <stdint.h>

typedef intptr_t SxSock;
#define SX_SOCK_NONE ((SxSock)-1)

/* Start the socket layer once a process (Winsock on Windows, nothing elsewhere). 0, or -1. */
int sx_net_start(void);

/* A socket listening on address:port (IPv4 text, port 0 = any free one), backlog 8.
 * SX_SOCK_NONE on failure, with the reason in why. */
SxSock sx_net_listen(const char *address, uint16_t port, char *why, size_t whyn);

/* The next connection on a listening socket, or SX_SOCK_NONE. */
SxSock sx_net_accept(SxSock listener);

/* A connection to 127.0.0.1:port, or SX_SOCK_NONE. */
SxSock sx_net_connect_loopback(uint16_t port);

/* Wait up to ms milliseconds (-1: no limit) for input on s. 1 input (or the end), 0 none, -1
 * error. */
int sx_net_wait_input(SxSock s, int ms);

/* Send or receive at most n bytes: the count, 0 when the peer closed (receive), -1 on error. */
ptrdiff_t sx_net_send(SxSock s, const void *p, size_t n);
ptrdiff_t sx_net_recv(SxSock s, void *p, size_t n);

/* Shut both directions down, so a thread blocked in sx_net_recv on it returns. */
void sx_net_shutdown(SxSock s);
void sx_net_close(SxSock s);

/* The local port of a socket, or 0. */
uint16_t sx_net_local_port(SxSock s);

/* The text of the last socket error of this thread. */
const char *sx_net_error_text(void);

#endif
