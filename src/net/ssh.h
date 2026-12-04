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
#include "service_file.h"
#include "services.h"
#include "session.h"
#include "tasks.h"

#define SX_SSH_PORT    22 /* the standard ssh port (owner, 2026-12-04); needs rights on Linux */
#define SX_SSH_ADDRESS "127.0.0.1"

/**
 * @brief Can port on address be opened? A test bind of a plain socket, closed at once; used to say
 *        in plain words why the server could not listen. Never tries another port.
 * @param port The port.
 * @param address The host's address.
 * @param why Gets the reason, in plain words, when it cannot: another program already uses the
 *            port; a port below 1024 needs extra rights; the address is not one of this machine.
 * @param whyn Room in why.
 * @return 0 it can (why untouched), -1 it cannot.
 */
int sx_ssh_port_problem(unsigned port, const char *address, char *why, size_t whyn);

/* Opaque: only ssh.c sees the fields. */
typedef struct SxSsh SxSsh;

typedef struct
{
    bool on;
    unsigned port;    /* 0: any free one (tests) */
    char address[64]; /* the host's address to listen on; 0.0.0.0 is all of them */
    bool port_set;    /* --ssh-port was given: it takes the place of the record's port */
    bool address_set; /* --ssh-address was given: it takes the place of the record's address */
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

/**
 * @brief The port and address one start of the server uses: those saved in the ssh service's
 *        record (SINTRANX/services/SSH.json), each replaced by --ssh-port / --ssh-address when
 *        that was given on the command line (owner, 2026-12-04). The record is not changed.
 * @param given From sx_ssh_options.
 * @param port The record's port parameter; NULL when the record has none (SX_SSH_PORT).
 * @param address The record's address parameter; NULL when it has none (SX_SSH_ADDRESS).
 * @param out Gets given with port and address filled in.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0; -1 the record's port is not a port and the command line gave none.
 */
int sx_ssh_options_merge(const SxSshOptions *given, const char *port, const char *address,
                         SxSshOptions *out, char *why, size_t whyn);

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

/* The ssh server as a service (services.h): its name, and what its users are told at a stop. */
#define SX_SSH_SERVICE  "SSH"
#define SX_SSH_PROGRAM  "SINTRANX:SSH" /* its record's PROGRAM: a part built into sintranx */
#define SX_SSH_STOPPING "\r\nThe ssh server is stopping.\r\n"

/**
 * @brief Add the ssh server to the services (src/docs/PLAN.md, "The ssh server as the first
 *        service"). Its record is SINTRANX/services/SSH.json in the root (service_file.h), the
 *        one place for its settings: start (boot, manual, disabled) and the parameters "port"
 *        (SX_SSH_PORT, 22, when missing) and "address" (SX_SSH_ADDRESS). When there is no such
 *        file it is made once: start BOOT only for ON=YES in (SYSTEM)SSH:SXCF, else MANUAL (off
 *        on a fresh root); port and address from SSH:SXCF's PORT and ADDRESS when given, else 22
 *        and 127.0.0.1. After that SSH:SXCF is not read. Every start reads the record again, so
 *        a changed port is used at the next start. A refused SSH.json is left as it is
 *        and the server does not start at boot (the log says why). --ssh (the shorthand for
 *        --start-service=SSH), --ssh-port or --ssh-address start it at this boot without
 *        changing the record: main does that with every --start-service (sx_services_options,
 *        sx_services_boot_once), not this function; a DISABLED record still refuses. Every start
 *        (plain --ssh, the Services window) uses the record's port and address; --ssh-port and
 *        --ssh-address each replace one for this run (sx_ssh_options_merge). A port
 *        that cannot be opened refuses the start with the reason in plain words
 *        (sx_ssh_port_problem); the service then shows as failed with it. No other port is
 *        tried. A stop tells each connected
 *        user its text, ends the program and logs the user out (sx_ssh_shut_down).
 * @param services The manager.
 * @param files The record files; NULL: none are read or made (the record is MANUAL).
 * @param argc As main's.
 * @param argv As main's.
 * @param host What the server works with; copied. check NULL: sintranx's own password check.
 * @return 0 added; -1 not (a bad option, or a sintranx built without the server); the log says
 *         why.
 */
int sx_ssh_service_add(SxServices *services, SxServiceFiles *files, int argc, char *const argv[],
                       const SxSshHost *host);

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
