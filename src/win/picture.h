/*
 * picture.h - the pictures of the drawing areas on the UI thread: the pixels of the drawing
 * core and SDL's texture of them.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * UI thread only, without the window service's lock: the drawing's new bytes are copied out
 * with it, then played here.
 */
#ifndef PICTURE_H
#define PICTURE_H

#include <SDL3/SDL.h>

#include "drawing.h"

typedef struct SxPictures SxPictures;

/** What a picture is made of now, copied with the lock held. */
typedef struct
{
    uint32_t handle;
    int w;
    int h;
    uint32_t text_colour;
    uint32_t serial;
    SxDrawState base;
    uint8_t *bytes; /* from `from` on; the caller frees it */
    size_t from;
    size_t length;
} SxPictureNew;

/** @brief The table of pictures. NULL: out of memory. */
SxPictures *sx_pictures_create(uint32_t (*pixel_of)(uint32_t colour));

/** @brief Free the pictures and their textures (NULL: nothing). */
void sx_pictures_destroy(SxPictures *t);

/** @brief The textures go, the pixels stay: before their renderer is destroyed. */
void sx_pictures_forget_renderer(SxPictures *t);

/** @brief Free the pictures of handles that keep() says are gone. */
void sx_pictures_sweep(SxPictures *t, bool (*keep)(void *context, uint32_t handle), void *context);

/** @brief How far a handle's picture has come: from which byte n->bytes is needed, for the
 *         other fields of n; 0 for a new picture. */
size_t sx_picture_from(SxPictures *t, const SxPictureNew *n);

/**
 * @brief Bring a picture up to date with n and play its bytes, up to a limit of work a call.
 * @return false: out of memory, nothing is shown.
 */
bool sx_picture_update(SxPictures *t, const SxPictureNew *n);

/** @brief Draw the part of a picture that shows; it lies at x, y. */
void sx_picture_draw(SxPictures *t, uint32_t handle, SDL_Renderer *r, SDL_Point at, SDL_Rect shown);

/**
 * @brief The part of a picture its last texture upload sent (for tests and measurements).
 * @return false: no such picture, or nothing was uploaded yet.
 */
bool sx_picture_last_upload(const SxPictures *t, uint32_t handle, SDL_Rect *out);

#endif /* PICTURE_H */
