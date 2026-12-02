/*
 * ssh_key.h - the ssh server's host key: where it is, and making it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The key is the host's, not SINTRAN's: it lies in the host user's own config folder, outside
 * every SINTRAN root, and only he may read it (mode 0600).
 */
#ifndef SX_SSH_KEY_H
#define SX_SSH_KEY_H

#include <stddef.h>

/**
 * @brief The host key's file, made when it is not there.
 * @param dir The folder, made when it is not there; NULL: $XDG_CONFIG_HOME/sintranx, else
 *            ~/.config/sintranx.
 * @param path Gets the file.
 * @param pathn Room in path.
 * @param print Gets the fingerprint, "SHA256:...".
 * @param printn Room in print.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0; -1 refused, also when others than the owner may read the file or it is no key.
 */
int sx_ssh_key(const char *dir, char *path, size_t pathn, char *print, size_t printn, char *why,
               size_t whyn);

#endif /* SX_SSH_KEY_H */
