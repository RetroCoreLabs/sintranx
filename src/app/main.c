/*
 * main.c - the sintranx program: one console window.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The SDL thread (this one) reads keys into the console and draws its grid. The sintranx
 * shell for the window runs on a thread of its own and talks to the console only. The text uses
 * SDL's own 8x8 debug font (SDL_RenderDebugText), drawn at twice its size; a TDV font comes
 * with the TDV terminal (plan section 7).
 */
#include "console.h"
#include "shell.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#define CELL 16 /* pixels per character cell: the 8x8 font drawn at scale 2 */

/* Turn one SDL key event into the byte a terminal sends. Returns -1 for keys that send
 * nothing here (printable keys come as SDL_EVENT_TEXT_INPUT instead). */
static int key_byte(const SDL_KeyboardEvent *k)
{
    switch (k->key)
    {
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return 015;
    case SDLK_BACKSPACE:
        return 010;
    case SDLK_ESCAPE:
        return 033;
    case SDLK_TAB:
        return 011;
    default:
        break;
    }
    /* Ctrl + letter sends the control byte (Ctrl-A 001 .. Ctrl-Z 032). */
    if ((k->mod & SDL_KMOD_CTRL) != 0 && k->key >= SDLK_A && k->key <= SDLK_Z)
    {
        return (int)(k->key - SDLK_A) + 1;
    }
    return -1;
}

static int SDLCALL shell_thread(void *arg)
{
    return sx_shell_run((SxConsole *)arg);
}

static void draw(SDL_Renderer *r, SxConsole *c, bool cursor_on)
{
    static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    int cur_col = 0;
    int cur_row = 0;
    (void)sx_console_snapshot(c, grid, &cur_col, &cur_row);

    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    SDL_SetRenderScale(r, 2.0f, 2.0f);
    SDL_SetRenderDrawColor(r, 0, 230, 0, 255);
    char line[SX_CONSOLE_COLS + 1];
    for (int row = 0; row < SX_CONSOLE_ROWS; row++)
    {
        SDL_memcpy(line, grid[row], SX_CONSOLE_COLS);
        line[SX_CONSOLE_COLS] = '\0';
        SDL_RenderDebugText(r, 0.0f, (float)(row * 8), line);
    }
    if (cursor_on)
    {
        SDL_FRect box = {(float)(cur_col * 8), (float)(cur_row * 8 + 7), 8.0f, 1.0f};
        SDL_RenderFillRect(r, &box);
    }
    SDL_SetRenderScale(r, 1.0f, 1.0f);
    SDL_RenderPresent(r);
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    if (!SDL_CreateWindowAndRenderer("sintranx", SX_CONSOLE_COLS * CELL, SX_CONSOLE_ROWS * CELL, 0,
                                     &win, &ren))
    {
        SDL_Log("window: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SxConsole *con = sx_console_create();
    if (con == NULL)
    {
        SDL_Log("console: out of memory");
        SDL_Quit();
        return 1;
    }
    SDL_Thread *shell = SDL_CreateThread(shell_thread, "shell", con);
    if (shell == NULL)
    {
        SDL_Log("shell thread: %s", SDL_GetError());
        sx_console_destroy(con);
        SDL_Quit();
        return 1;
    }
    SDL_StartTextInput(win);

    bool running = true;
    while (running)
    {
        SDL_Event ev;
        if (SDL_WaitEventTimeout(&ev, 250))
        {
            do
            {
                if (ev.type == SDL_EVENT_QUIT)
                {
                    running = false;
                }
                else if (ev.type == SDL_EVENT_KEY_DOWN)
                {
                    int b = key_byte(&ev.key);
                    if (b >= 0)
                    {
                        (void)sx_console_put_key(con, (uint8_t)b);
                    }
                }
                else if (ev.type == SDL_EVENT_TEXT_INPUT)
                {
                    /* 7-bit terminal: only ASCII characters go through. */
                    for (const char *p = ev.text.text; *p != '\0'; p++)
                    {
                        if ((unsigned char)*p < 0200)
                        {
                            (void)sx_console_put_key(con, (uint8_t)*p);
                        }
                    }
                }
            } while (SDL_PollEvent(&ev));
        }
        draw(ren, con, (SDL_GetTicks() / 500) % 2 == 0);
    }

    sx_console_close(con); /* the shell's key read returns -1 and the shell ends */
    SDL_WaitThread(shell, NULL);
    sx_console_destroy(con);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
