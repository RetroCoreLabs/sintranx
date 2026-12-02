/*
 * ssh.h - the ssh server inside sintranx: a SINTRAN terminal for `ssh USER@host -p 2222`.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/ssh-server.md: the library, what is refused and why. Off unless asked for. Each
 * connection is a log-in session of kind ssh with one terminal in it (net/line.h); nothing else is
 * offered: no commands, no files, no forwarding, no host shell.
 *
 * Threads: one takes connections, one serves each of them. None of them touches ndmonlib but
 * through the kernel thread.
 */
#ifndef SX_SSH_H
#define SX_SSH_H

#include <stdbool.h>
#include <stddef.h>

#include "run.h"
#include "session.h"
#include "tasks.h"

#define SX_SSH_PORT    2222
#define SX_SSH_ADDRESS "127.0.0.1"

/* Opaque: only ssh.c sees the fields. */
typedef struct SxSsh SxSsh;

typedef struct
{
    bool on;
    unsigned port;    /* 0: any free one (tests) */
    char address[64]; /* the host's address to listen on; 0.0.0.0 is all of them */
} SxSshOptions;

/**
 * @brief Read --ssh, --ssh-port N and --ssh-address A from the command line. The last two switch
 *        the server on too.
 * @param argc As main's.
 * @param argv As main's.
 * @param out Gets the options; off, SX_SSH_PORT and SX_SSH_ADDRESS when not given.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0; -1 a value is missing or wrong.
 */
int sx_ssh_options(int argc, char *const argv[], SxSshOptions *out, char *why, size_t whyn);

/* What a user and a text are. */
typedef enum
{
    SX_SSH_RIGHT = 0,
    SX_SSH_WRONG,
    SX_SSH_NO_USER,     /* no such user */
    SX_SSH_NO_PASSWORD, /* the user has none: the desktop may let him in, the network may not */
    SX_SSH_WORD_ONLY,   /* only the 16-bit word fits: a password must be chosen first */
    SX_SSH_CANNOT       /* it could not be checked */
} SxSshAnswer;

/* What the server works with; everything must outlive it. */
typedef struct
{
    SxRunner *runner;
    SxTasks *tasks;
    SxLogins *logins;
    /* The password check; may take long, called on the connection's thread. NULL: there is none,
     * and every log-in is refused. */
    SxSshAnswer (*check)(void *ctx, const char *user, const char *text);
    void *ctx;
    const char *key_dir; /* the folder of the host key; NULL: the host's config folder */
} SxSshHost;

/**
 * @brief Listen, and take connections. The host key is made at the first start.
 * @param opt Where.
 * @param host What it works with; copied.
 * @param why Gets the reason when it does not start.
 * @param whyn Room in why.
 * @return The server; NULL: not started, no other port is tried.
 */
SxSsh *sx_ssh_start(const SxSshOptions *opt, const SxSshHost *host, char *why, size_t whyn);

/**
 * @brief What main() does: read the options and, when they do not ask for the server, the setting
 *        (ssh_setting.h); start the server when one asks for it, and log why when it does not.
 * @return The server; NULL: none.
 */
SxSsh *sx_ssh_begin(int argc, char *const argv[], const SxSshHost *host);

/** @brief End every connection, as a dropped line, and stop. Waits. NULL does nothing. */
void sx_ssh_stop(SxSsh *s);

/**
 * @brief As sx_ssh_stop, for a shutdown: no new connections from now on, also none that wait;
 *        each client with a terminal gets a text, then its line ends as at LOGOUT. Waits.
 * @param s The server; NULL does nothing.
 * @param text The text, with its line ends (CR LF); kept by the caller until the return.
 */
void sx_ssh_shut_down(SxSsh *s, const char *text);

/** @brief The port it listens on; 0 when s is NULL. */
unsigned sx_ssh_port(const SxSsh *s);

/** @brief The host key's fingerprint, "SHA256:..."; "" when s is NULL. */
const char *sx_ssh_fingerprint(const SxSsh *s);

#endif /* SX_SSH_H */
