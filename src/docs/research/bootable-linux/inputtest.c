/*
 * inputtest.c - research test for a sintranx boot image: does SDL3 on KMSDRM (no window
 * system) draw, and does it get keyboard and mouse input? See README.md beside this file.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 */
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#define RUN_MS 60000u

/* Step 1: what the kernel offers, before SDL is involved. */
static void list_evdev(void)
{
    DIR *d = opendir("/dev/input");
    if (d == NULL)
    {
        printf("EVDEV: /dev/input missing\n");
        return;
    }
    const struct dirent *e = readdir(d);
    while (e != NULL)
    {
        if (strncmp(e->d_name, "event", 5) == 0)
        {
            char path[300];
            char name[256] = "?";
            (void)snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
            const int fd = open(path, O_RDONLY);
            if (fd >= 0)
            {
                (void)ioctl(fd, EVIOCGNAME(sizeof name), name);
                (void)close(fd);
            }
            printf("EVDEV: %s = %s\n", path, name);
        }
        e = readdir(d);
    }
    (void)closedir(d);
}

static void log_event(const SDL_Event *ev)
{
    switch (ev->type)
    {
    case SDL_EVENT_KEY_DOWN:
        printf("SDL: key down %s\n", SDL_GetKeyName(ev->key.key));
        break;
    case SDL_EVENT_TEXT_INPUT:
        printf("SDL: text '%s'\n", ev->text.text);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        printf("SDL: mouse at %.0f,%.0f\n", (double)ev->motion.x, (double)ev->motion.y);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        printf("SDL: mouse button %d\n", (int)ev->button.button);
        break;
    default:
        break;
    }
    (void)fflush(stdout);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    list_evdev();
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
    {
        printf("RESULT: SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    printf("SDL: video driver %s\n", SDL_GetCurrentVideoDriver());
    SDL_Window *w = NULL;
    SDL_Renderer *r = NULL;
    if (!SDL_CreateWindowAndRenderer("inputtest", 800, 600, SDL_WINDOW_FULLSCREEN, &w, &r))
    {
        printf("RESULT: window failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    printf("SDL: renderer %s\n", SDL_GetRendererName(r));
    (void)SDL_StartTextInput(w);
    int keys = 0;
    int mouse = 0;
    const Uint64 end = SDL_GetTicks() + RUN_MS;
    while (SDL_GetTicks() < end)
    {
        SDL_Event ev;
        while (SDL_PollEvent(&ev))
        {
            log_event(&ev);
            keys += (ev.type == SDL_EVENT_KEY_DOWN) ? 1 : 0;
            mouse += (ev.type == SDL_EVENT_MOUSE_MOTION ||
                      ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) ? 1 : 0;
        }
        const Uint8 shade = (Uint8)((SDL_GetTicks() / 8u) % 256u);
        (void)SDL_SetRenderDrawColor(r, shade, 64, (Uint8)(255u - shade), 255);
        (void)SDL_RenderClear(r);
        (void)SDL_RenderPresent(r);
        SDL_Delay(16);
    }
    printf("RESULT: drew for %u s, key events %d, mouse events %d\n", RUN_MS / 1000u, keys,
           mouse);
    SDL_Quit();
    return 0;
}
