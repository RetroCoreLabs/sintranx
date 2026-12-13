/*
 * ssh_key.c - the ssh server's host key (see ssh_key.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "sx_host.h"
#include "ssh_key.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <libssh/libssh.h>

#define KEY_FILE "ssh_host_ed25519_key"

/* The folder; its last part is made when it is not there. */
static int key_folder(const char *dir, char *out, size_t outn, char *why, size_t whyn)
{
    int n = -1;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (dir != NULL)
    {
        n = snprintf(out, outn, "%s", dir);
    }
    else if (xdg != NULL && xdg[0] == '/')
    {
        n = snprintf(out, outn, "%s/sintranx", xdg);
    }
    else if (home != NULL && home[0] == '/')
    {
        n = snprintf(out, outn, "%s/.config/sintranx", home);
    }
    if (n < 0 || (size_t)n >= outn)
    {
        (void)snprintf(why, whyn, "no config folder for the host key");
        return -1;
    }
    char *slash = strrchr(out, '/');
    if (slash != NULL && slash != out)
    {
        *slash = '\0';
        (void)sx_mkdir(out, 0700); /* ~/.config itself: there already in most cases */
        *slash = '/';
    }
    if (sx_mkdir(out, 0700) != 0 && errno != EEXIST)
    {
        (void)snprintf(why, whyn, "%s: %s", out, strerror(errno));
        return -1;
    }
    return 0;
}

static int write_all(int fd, const char *text, size_t n)
{
    while (n > 0)
    {
        const ssize_t w = write(fd, text, n);
        if (w < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return -1;
        }
        text += w;
        n -= (size_t)w;
    }
    return 0;
}

/* Put the key's text in place: written to a file of its own, then given its name in one step, so
 * no half key is ever found. Never over a key that is there. */
static int store(const char *path, const char *text, char *why, size_t whyn)
{
    char tmp[1100];
    if (snprintf(tmp, sizeof tmp, "%s.%ld", path, (long)getpid()) >= (int)sizeof tmp)
    {
        (void)snprintf(why, whyn, "the host key's path is too long");
        return -1;
    }
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    int rc = -1;
    if (fd >= 0)
    {
        rc = write_all(fd, text, strlen(text));
        rc = (fsync(fd) != 0) ? -1 : rc;
        rc = (close(fd) != 0) ? -1 : rc;
        if (rc == 0 && link(tmp, path) != 0 && errno != EEXIST)
        {
            rc = -1;
        }
    }
    if (rc != 0)
    {
        (void)snprintf(why, whyn, "%s: %s", path, strerror(errno));
    }
    if (fd >= 0)
    {
        (void)unlink(tmp); /* it is there under its own name, or of no use */
    }
    return rc;
}

static int make_key(const char *path, char *why, size_t whyn)
{
    ssh_key key = NULL;
    char *text = NULL;
    int rc = -1;
    if (ssh_pki_generate_key(SSH_KEYTYPE_ED25519, NULL, &key) != SSH_OK ||
        ssh_pki_export_privkey_base64(key, NULL, NULL, NULL, &text) != SSH_OK)
    {
        (void)snprintf(why, whyn, "the host key could not be made");
    }
    else
    {
        rc = store(path, text, why, whyn);
    }
    if (text != NULL)
    {
        sx_zero_secret(text, strlen(text));
        ssh_string_free_char(text);
    }
    ssh_key_free(key);
    return rc;
}

static int fingerprint(const char *path, char *print, size_t printn)
{
    ssh_key key = NULL;
    unsigned char *hash = NULL;
    size_t n = 0;
    int rc = -1;
    if (ssh_pki_import_privkey_file(path, NULL, NULL, NULL, &key) == SSH_OK &&
        ssh_key_type(key) == SSH_KEYTYPE_ED25519 &&
        ssh_get_publickey_hash(key, SSH_PUBLICKEY_HASH_SHA256, &hash, &n) == 0)
    {
        char *text = ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256, hash, n);
        if (text != NULL)
        {
            (void)snprintf(print, printn, "%s", text);
            ssh_string_free_char(text);
            rc = 0;
        }
    }
    ssh_clean_pubkey_hash(&hash);
    ssh_key_free(key);
    return rc;
}

int sx_ssh_key(const char *dir, char *path, size_t pathn, char *print, size_t printn, char *why,
               size_t whyn)
{
    char folder[1024];
    if (key_folder(dir, folder, sizeof folder, why, whyn) != 0)
    {
        return -1;
    }
    const int n = snprintf(path, pathn, "%s/%s", folder, KEY_FILE);
    if (n < 0 || (size_t)n >= pathn)
    {
        (void)snprintf(why, whyn, "the host key's path is too long");
        return -1;
    }
    struct stat st;
    if (lstat(path, &st) != 0 &&
        (errno != ENOENT || make_key(path, why, whyn) != 0 || lstat(path, &st) != 0))
    {
        if (why[0] == '\0')
        {
            (void)snprintf(why, whyn, "%s: %s", path, strerror(errno));
        }
        return -1;
    }
    if (!S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077u) != 0)
    {
        (void)snprintf(why, whyn,
                       "%s: not a file that only its owner may read (chmod 600), so not used",
                       path);
        return -1;
    }
    if (fingerprint(path, print, printn) != 0)
    {
        (void)snprintf(why, whyn, "%s: not an ed25519 host key", path);
        return -1;
    }
    return 0;
}
