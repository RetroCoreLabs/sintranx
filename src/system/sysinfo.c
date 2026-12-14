/*
 * sysinfo.c - the About window's and system_info's text (sysinfo.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "sysinfo.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "build_info.h"
#include "sx_host.h"
#include "sx_md5.h"

#if !defined(_WIN32)
#include <sys/utsname.h>
#endif

static void (*s_fill)(void *ctx, SxSysinfoLive *live);
static void *s_fill_ctx;
static char s_md5[SX_MD5_HEX];  /* "" until sx_sysinfo_program_md5 */
static char s_path[1024];       /* the program file it was worked out from */
static int s_md5_state;         /* 0 not tried, 1 done, -1 could not be read */

void sx_sysinfo_set_live(void (*fill)(void *ctx, SxSysinfoLive *live), void *ctx)
{
    s_fill = fill;
    s_fill_ctx = ctx;
}

void sx_sysinfo_program_md5(void)
{
    if (sx_program_path(s_path, sizeof s_path) != 0)
    {
        s_md5_state = -1;
        return;
    }
    s_md5_state = (sx_md5_file(s_path, s_md5) == 0) ? 1 : -1;
}

void sx_sysinfo_short(char *out, size_t n)
{
    (void)snprintf(out, n, "sintranx %s  %s", sx_build_version, sx_build_time);
}

/* A text being written: out, its room and how much is used. */
typedef struct
{
    char *out;
    size_t n;
    size_t used;
} Text;

static void SX_PRINTF_FUNC(2, 3) put(Text *t, const char *format, ...)
{
    if (t->used + 1 >= t->n)
    {
        return;
    }
    va_list ap;
    va_start(ap, format);
    const int got = vsnprintf(t->out + t->used, t->n - t->used, format, ap);
    va_end(ap);
    if (got > 0)
    {
        t->used += ((size_t)got < t->n - t->used) ? (size_t)got : t->n - t->used - 1;
    }
}

/* The host's processor name: "model name" of /proc/cpuinfo on Linux; "" elsewhere. */
static void cpu_name(char *out, size_t n)
{
    out[0] = 0;
#if defined(__linux__)
    FILE *f = fopen("/proc/cpuinfo", "r");
    if (f == NULL)
    {
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, f) != NULL)
    {
        if (strncmp(line, "model name", 10) == 0)
        {
            const char *colon = strchr(line, ':');
            if (colon != NULL)
            {
                colon++;
                while (*colon == ' ' || *colon == '\t')
                {
                    colon++;
                }
                (void)snprintf(out, n, "%s", colon);
                out[strcspn(out, "\r\n")] = 0;
            }
            break;
        }
    }
    (void)fclose(f);
#else
    (void)n;
#endif
}

/* The host's system and its version: uname on POSIX; SDL's platform name on Windows. */
static void host_system(char *out, size_t n)
{
#if defined(_WIN32)
    (void)snprintf(out, n, "%s (version not read on this host)", SDL_GetPlatform());
#else
    struct utsname u;
    if (uname(&u) == 0)
    {
        (void)snprintf(out, n, "%s %s %s", u.sysname, u.release, u.machine);
    }
    else
    {
        (void)snprintf(out, n, "%s", SDL_GetPlatform());
    }
#endif
}

size_t sx_sysinfo_text(char *out, size_t n)
{
    if (out == NULL || n == 0)
    {
        return 0;
    }
    out[0] = 0;
    /* The MD5 is worked out the first time the text is asked for, once, whichever thread asks first
     * (SDL_ShouldInit makes the others wait for it). At start it held every start up: 6 s for the
     * 146 MB sanitizer build before the MCP server listened (BUGS S102). */
    static SDL_InitState md5_once;
    if (SDL_ShouldInit(&md5_once))
    {
        sx_sysinfo_program_md5();
        SDL_SetInitialized(&md5_once, true);
    }
    Text t = {out, n, 0};
    put(&t, "sintranx\n");
    put(&t, "  Version:      %s\n", sx_build_version);
    put(&t, "  Commit:       %s (%s)\n", sx_build_commit, sx_build_dirty ? "dirty" : "clean");
    put(&t, "  Built:        %s\n", sx_build_time);
    put(&t, "  Build type:   %s\n", sx_build_type[0] != 0 ? sx_build_type : "not given");
    put(&t, "  Compiler:     %s\n", sx_build_compiler);
    put(&t, "  Built on:     %s\n", sx_build_host);
    put(&t, "\nSubmodules (git commit)\n");
    if (sx_build_module_count == 0)
    {
        put(&t, "  none found (git gave no list at build time)\n");
    }
    for (size_t i = 0; i < sx_build_module_count; i++)
    {
        const SxBuildModule *m = &sx_build_modules[i];
        put(&t, "  %s\n    commit %s%s%s%s%s\n", m->path, m->commit,
            m->describe[0] != 0 ? "  " : "", m->describe, m->note[0] != 0 ? "  " : "",
            m->note);
    }
    put(&t, "\nProgram\n");
    if (s_md5_state == 1)
    {
        put(&t, "  File:         %s\n  MD5:          %s\n", s_path, s_md5);
    }
    else
    {
        put(&t, "  MD5:          %s\n",
            s_md5_state == 0 ? "not worked out" : "the program file could not be read");
    }
    put(&t, "\nNow\n");
    char text[256];
    host_system(text, sizeof text);
    put(&t, "  Host:         %s\n", text);
    cpu_name(text, sizeof text);
    put(&t, "  CPU:          %s, %d logical cores\n", text[0] != 0 ? text : "name not known",
        SDL_GetNumLogicalCPUCores());
    put(&t, "  Memory:       %d MiB\n", SDL_GetSystemRAM());
    const int v = SDL_GetVersion();
    put(&t, "  SDL:          %d.%d.%d\n", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v),
        SDL_VERSIONNUM_MICRO(v));
    const uint64_t s = SDL_GetTicks() / 1000u;
    put(&t, "  Up:           %llu:%02u:%02u\n", (unsigned long long)(s / 3600u),
        (unsigned)((s / 60u) % 60u), (unsigned)(s % 60u));
    SxSysinfoLive live;
    memset(&live, 0, sizeof live);
    if (s_fill != NULL)
    {
        s_fill(s_fill_ctx, &live);
    }
    if (!live.filled)
    {
        put(&t, "  The SINTRAN part is not known here.\n");
        return t.used;
    }
    put(&t, "  SINTRAN root: %s\n", live.root);
    if (live.xmsg_number != 0u)
    {
        put(&t, "  XMSG system:  %u, name %s\n", live.xmsg_number,
            live.xmsg_name[0] != 0 ? live.xmsg_name : "none");
    }
    else
    {
        put(&t, "  XMSG system:  number not given, name %s\n",
            live.xmsg_name[0] != 0 ? live.xmsg_name : "none");
    }
    put(&t, "  Terminals:    %zu, %zu logged in\n", live.terminals, live.logged_in);
    put(&t, "  Windows:      %zu\n", live.windows);
    put(&t, "  Tasks:        %zu user, %zu RT, %zu services, %zu system\n",
        live.tasks[SX_TASK_USER], live.tasks[SX_TASK_RT], live.tasks[SX_TASK_SERVICE],
        live.tasks[SX_TASK_SYSTEM]);
    return t.used;
}
