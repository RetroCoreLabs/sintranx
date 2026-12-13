/*
 * sx_files.h - a new folder in the host's temporary folder, and a whole folder tree taken away,
 * the same call on Linux, macOS and Windows.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The differences it hides:
 *   - the temporary folder is $TMPDIR (or /tmp) on POSIX and GetTempPath() on Windows;
 *   - Windows (MinGW) has no mkdtemp(): a name is tried until _mkdir makes one that was not
 *     there, which is what mkdtemp does;
 *   - Windows has no nftw(): the tree is walked with opendir/readdir on every host.
 * Paths given back use forward slashes on every host, as every path sintranx builds does.
 */
#ifndef SX_FILES_H
#define SX_FILES_H

#include <stddef.h>

/* Room for a folder sx_temp_dir_make makes: the temporary folder, a short prefix and 12 more
 * characters. Kept small on purpose, so callers can put the folder into fixed path buffers; a
 * temporary folder longer than this is refused with ENAMETOOLONG, never cut. */
#define SX_TEMP_DIR_MAX 96

/**
 * @brief Make a new, empty folder in the host's temporary folder, readable only by this user
 *        on POSIX (mode 0700, as mkdtemp).
 * @param out    Receives the folder's path; NUL ended.
 * @param n      Size of out in bytes.
 * @param prefix Start of the folder's name (letters only, e.g. "sxcore"); a unique part follows.
 * @return 0, or -1 with errno set (out, prefix NULL or out too small: EINVAL / ENAMETOOLONG).
 */
int sx_temp_dir_make(char *out, size_t n, const char *prefix);

/**
 * @brief Take away a file or a folder with everything in it. A link is taken away, not
 *        followed.
 * @param path The file or folder.
 * @return 0 when it is gone (also when it was not there), -1 with errno when a part stays.
 */
int sx_tree_remove(const char *path);

/**
 * @brief Give the file at from the name to, in place of a file of that name if there is one
 *        (rename() on POSIX). Windows' rename() refuses with EEXIST when to is there, so there
 *        it is MoveFileExA with MOVEFILE_REPLACE_EXISTING, which replaces it in one step.
 * @return 0, or -1 with errno set.
 */
int sx_file_replace(const char *from, const char *to);

#endif /* SX_FILES_H */
