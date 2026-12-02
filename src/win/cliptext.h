/*
 * cliptext.h - text between ISO 8859-1 and the host's clipboard (window-call-design.md 18).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef CLIPTEXT_H
#define CLIPTEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wincall.h"

/** @brief ISO 8859-1 bytes (none of them 0) as a UTF-8 string (SDL_free it); NULL: no memory. */
char *sx_clip_to_utf8(const uint8_t *bytes, size_t n);

/**
 * @brief The host's text as bytes a text element holds; line ends become 12 octal.
 * @param many The element holds several lines.
 * @param max More bytes than this are refused.
 * @param out Gets the bytes (SDL_free them), NULL when refused.
 * @param n Gets how many.
 * @param character Gets the character refused, 0 when it was not for a character.
 */
SxWinReason sx_clip_from_utf8(const char *utf8, bool many, size_t max, uint8_t **out, size_t *n,
                              uint32_t *character);

/** @brief The host's clipboard through SDL; used on the thread that runs SDL's video only. */
SxWinClipboard sx_clip_sdl(void);

#endif /* CLIPTEXT_H */
