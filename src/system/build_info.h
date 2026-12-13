/*
 * build_info.h - what this sintranx is: its version, commit, build time and the submodules it was
 * built from, written at each build by tools/build_info.cmake (the target sx_build_info), so a
 * new build always shows its own time.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef BUILD_INFO_H
#define BUILD_INFO_H

#include <stddef.h>

/** One submodule of the tree, from `git submodule status --recursive` at build time. */
typedef struct
{
    const char *path;     /* its folder, from the repository's top ("src/external/ndmonlib") */
    const char *commit;   /* the git commit id (SHA-1) it was at */
    const char *describe; /* git's describe of that commit; "" when git gave none */
    const char *note;     /* "" or what was odd: "not the pinned commit", "not checked out" */
} SxBuildModule;

extern const char sx_build_version[];  /* git describe --tags --always --dirty */
extern const char sx_build_commit[];   /* git rev-parse HEAD */
extern const int sx_build_dirty;       /* 1 when the tree had changes */
extern const char sx_build_time[];     /* "YYYY-MM-DD HH:MM:SS", local time of the build */
extern const char sx_build_type[];     /* CMAKE_BUILD_TYPE: Debug, Release */
extern const char sx_build_compiler[]; /* compiler id and version */
extern const char sx_build_host[];     /* host OS, version and processor at configure time */
extern const SxBuildModule sx_build_modules[];
extern const size_t sx_build_module_count; /* 0: git gave no list */

#endif /* BUILD_INFO_H */
