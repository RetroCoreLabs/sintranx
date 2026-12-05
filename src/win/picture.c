/*
 * picture.c - the pictures of the drawing areas (see picture.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "picture.h"

#include <string.h>

#include "ui.h"

/* Pixels and edges gone through in one call for one picture: the rest waits for the next frame,
 * so a heavy drawing does not hold the desktop up. */
#define WORK_A_FRAME 8000000u

typedef struct
{
    uint32_t handle;
    uint32_t serial;
    SxPlayer player; /* its raster's pixels and points are owned here */
    SDL_Texture *texture;
    SDL_Renderer *renderer; /* the texture's */
    bool changed;           /* pixels the texture has not: the raster's changed rectangle */
    bool full;              /* the texture has none of the pixels: upload all of them */
    SDL_Rect uploaded;      /* what the last upload sent */
    bool has_uploaded;
} Picture;

struct SxPictures
{
    uint32_t (*pixel_of)(uint32_t colour);
    SxRasterFont font;
    bool font_made;
    Picture *list;
    size_t count;
};

SxPictures *sx_pictures_create(uint32_t (*pixel_of)(uint32_t colour))
{
    SxPictures *t = SDL_calloc(1, sizeof *t);
    if (t != NULL)
    {
        t->pixel_of = pixel_of;
    }
    return t;
}

static void drop_texture(Picture *p)
{
    if (p->texture != NULL)
    {
        SDL_DestroyTexture(p->texture);
    }
    p->texture = NULL;
    p->renderer = NULL;
}

static void drop(SxPictures *t, size_t i)
{
    Picture *p = &t->list[i];
    drop_texture(p);
    SDL_free(p->player.raster.pixels);
    SDL_free(p->player.points);
    t->count--;
    memmove(p, p + 1, (t->count - i) * sizeof *p);
}

void sx_pictures_destroy(SxPictures *t)
{
    if (t != NULL)
    {
        while (t->count > 0)
        {
            drop(t, t->count - 1);
        }
        SDL_free(t->list);
        SDL_free(t);
    }
}

void sx_pictures_forget_renderer(SxPictures *t)
{
    for (size_t i = 0; i < t->count; i++)
    {
        drop_texture(&t->list[i]);
    }
}

void sx_pictures_sweep(SxPictures *t, bool (*keep)(void *context, uint32_t handle), void *context)
{
    for (size_t i = t->count; i > 0; i--)
    {
        if (!keep(context, t->list[i - 1].handle))
        {
            drop(t, i - 1);
        }
    }
}

static Picture *find(const SxPictures *t, uint32_t handle)
{
    for (size_t i = 0; i < t->count; i++)
    {
        if (t->list[i].handle == handle)
        {
            return &t->list[i];
        }
    }
    return NULL;
}

/* The characters of SDL's own font, as the labels have: drawn once into a surface and read. */
static bool make_font(SxRasterFont *font)
{
    SDL_Surface *on = SDL_CreateSurface(8, 8, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = (on != NULL) ? SDL_CreateSoftwareRenderer(on) : NULL;
    for (unsigned c = 1; r != NULL && c < 256; c++)
    {
        const char utf8[3] = {(char)((c < 0x80u) ? c : (0xC0u | (c >> 6u))),
                              (char)((c < 0x80u) ? 0 : (0x80u | (c & 0x3Fu))), '\0'};
        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        SDL_RenderClear(r);
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        SDL_RenderDebugText(r, 0.0f, 0.0f, utf8);
        (void)SDL_FlushRenderer(r); /* a failure leaves the character blank */
        for (int i = 0; i < 64; i++)
        {
            Uint8 red = 0;
            (void)SDL_ReadSurfacePixel(on, i % 8, i / 8, &red, NULL, NULL, NULL);
            font->rows[c][i / 8] |= (uint8_t)((red != 0) ? (0x80u >> (unsigned)(i % 8)) : 0u);
        }
    }
    const bool made = r != NULL;
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(on);
    return made;
}

/* A picture for the handle, its pixels not made yet. NULL: out of memory. */
static Picture *add(SxPictures *t, uint32_t handle)
{
    Picture *grown = SDL_realloc(t->list, (t->count + 1) * sizeof *grown);
    if (grown == NULL)
    {
        return NULL;
    }
    t->list = grown;
    Picture *p = &grown[t->count];
    memset(p, 0, sizeof *p);
    p->handle = handle;
    p->player.points = SDL_malloc(SX_DRAWING_POINTS * sizeof p->player.points[0]);
    if (p->player.points == NULL)
    {
        return NULL;
    }
    p->player.pixel_of = t->pixel_of;
    p->player.font = &t->font;
    p->player.scale = sx_ui_default_theme()->scale;
    t->count++;
    return p;
}

/* Whether the picture can go on with n, or must be played from the start. */
static bool goes_on(const Picture *p, const SxPictureNew *n)
{
    const SxRaster *r = &p->player.raster;
    return r->pixels != NULL && r->w == n->w && r->h == n->h && p->serial == n->serial &&
           p->player.text_colour == n->text_colour;
}

size_t sx_picture_from(SxPictures *t, const SxPictureNew *n)
{
    const Picture *p = find(t, n->handle);
    return (p != NULL && goes_on(p, n)) ? p->player.at : 0;
}

/* Begin the picture anew in its size. false: out of memory. */
static bool restart(Picture *p, const SxPictureNew *n)
{
    SxRaster *r = &p->player.raster;
    if (r->pixels == NULL || r->w != n->w || r->h != n->h)
    {
        drop_texture(p);
        SDL_free(r->pixels);
        r->w = n->w;
        r->h = n->h;
        r->pixels = SDL_malloc((size_t)n->w * (size_t)n->h * sizeof r->pixels[0]);
        if (r->pixels == NULL)
        {
            return false;
        }
    }
    p->serial = n->serial;
    p->player.text_colour = n->text_colour;
    p->changed = true;
    sx_player_start(&p->player, &n->base);
    return true;
}

bool sx_picture_update(SxPictures *t, const SxPictureNew *n)
{
    if (!t->font_made)
    {
        t->font_made = make_font(&t->font);
    }
    Picture *p = find(t, n->handle);
    p = (p != NULL) ? p : add(t, n->handle);
    if (p == NULL || !t->font_made || (!goes_on(p, n) && !restart(p, n)))
    {
        return false;
    }
    if (sx_player_run(&p->player, n->bytes, n->length, WORK_A_FRAME))
    {
        p->changed = true;
    }
    return true;
}

/* Send the texture what it does not have: all of it after a new texture, else the raster's
 * changed rectangle. A replay (new size, serial or colour) has marked every pixel changed
 * (sx_player_start). */
static void upload(Picture *p)
{
    SxRaster *from = &p->player.raster;
    SxRasterPoint a = {0, 0};
    SxRasterPoint b = {from->w - 1, from->h - 1};
    SxRasterPoint ca;
    SxRasterPoint cb;
    const bool some = sx_raster_take_changed(from, &ca, &cb);
    if (!p->full)
    {
        if (!some)
        {
            p->changed = false;
            return;
        }
        a = ca;
        b = cb;
    }
    const SDL_Rect rect = {a.x, a.y, b.x - a.x + 1, b.y - a.y + 1};
    const int pitch = from->w * (int)sizeof from->pixels[0];
    const uint32_t *first = &from->pixels[((size_t)a.y * (size_t)from->w) + (size_t)a.x];
    if (SDL_UpdateTexture(p->texture, &rect, first, pitch))
    {
        p->changed = false;
        p->full = false;
        p->uploaded = rect;
        p->has_uploaded = true;
    }
    else
    {
        p->full = true; /* tried again, all of it, at the next frame */
    }
}

bool sx_picture_last_upload(const SxPictures *t, uint32_t handle, SDL_Rect *out)
{
    const Picture *p = find(t, handle);
    if (p == NULL || !p->has_uploaded)
    {
        return false;
    }
    *out = p->uploaded;
    return true;
}

void sx_picture_draw(SxPictures *t, uint32_t handle, SDL_Renderer *r, SDL_Point at, SDL_Rect shown)
{
    Picture *p = find(t, handle);
    if (p == NULL || p->player.raster.pixels == NULL || shown.w <= 0 || shown.h <= 0)
    {
        return;
    }
    const SxRaster *from = &p->player.raster;
    if (p->texture == NULL || p->renderer != r)
    {
        drop_texture(p);
        p->texture = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                       from->w, from->h);
        if (p->texture == NULL)
        {
            return; /* nothing to show it with; tried again at the next frame */
        }
        p->renderer = r;
        p->changed = true;
        p->full = true;
        SDL_SetTextureBlendMode(p->texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(p->texture, SDL_SCALEMODE_NEAREST);
    }
    if (p->changed)
    {
        upload(p);
    }
    const SDL_FRect src = {(float)(shown.x - at.x), (float)(shown.y - at.y), (float)shown.w,
                           (float)shown.h};
    const SDL_FRect dst = {(float)shown.x, (float)shown.y, (float)shown.w, (float)shown.h};
    SDL_RenderTexture(r, p->texture, &src, &dst);
}
