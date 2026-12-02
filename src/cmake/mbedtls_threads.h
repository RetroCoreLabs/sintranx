/*
 * mbedtls_threads.h - added to Mbed TLS's own settings (MBEDTLS_USER_CONFIG_FILE, ssh.cmake):
 * its shared state is guarded by locks, as several threads use it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef MBEDTLS_THREADS_H
#define MBEDTLS_THREADS_H

#define MBEDTLS_THREADING_C
#define MBEDTLS_THREADING_PTHREAD

#endif
